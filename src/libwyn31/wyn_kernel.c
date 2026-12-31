#define _GNU_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fnmatch.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "wyn_internal.h"
#include "wyn_backend.h"
#include "commdlg.h"

static const WynResourceTable *g_resources = NULL;
typedef struct WynModRes {
    HINSTANCE               hinst;
    const WynResourceTable *table;
} WynModRes;
static WynModRes               g_mod_resources[16];
static size_t                  g_mod_resources_count = 0;
static const WynRawResource   *g_extra_raw[16];
static size_t                  g_extra_raw_count = 0;
static char g_exe_path[512] = "wynapp.exe";

void wyn_register_resources(const WynResourceTable *table) {
    g_resources = table;
}

void wyn_register_module_resources(HINSTANCE hinst, const WynResourceTable *table) {
    if (!table) return;
    for (size_t i = 0; i < g_mod_resources_count; ++i) {
        if (g_mod_resources[i].hinst == hinst) {
            g_mod_resources[i].table = table;
            return;
        }
    }
    if (g_mod_resources_count < 16) {
        g_mod_resources[g_mod_resources_count].hinst = hinst;
        g_mod_resources[g_mod_resources_count].table = table;
        g_mod_resources_count++;
    }
}

void wyn_register_extra_raw(const WynRawResource *raw) {
    if (raw && g_extra_raw_count < 16) {
        g_extra_raw[g_extra_raw_count++] = raw;
    }
}

const WynResourceTable *wyn_get_resources(void) {
    return g_resources;
}

const WynResourceTable *wyn_get_module_resources(HINSTANCE hinst) {
    if (hinst) {
        for (size_t i = 0; i < g_mod_resources_count; ++i) {
            if (g_mod_resources[i].hinst == hinst) {
                return g_mod_resources[i].table;
            }
        }
    }
    return g_resources;
}

void wyn_set_app_name(const char *argv0) {
    if (!argv0 || !argv0[0]) {
        return;
    }
    if (!realpath(argv0, g_exe_path)) {
        snprintf(g_exe_path, sizeof(g_exe_path), "%s", argv0);
    }
}

const char *wyn_get_app_exe_path(void) {
    return g_exe_path;
}

/* ---- Memory ----
 * Win16 apps routinely cast LMEM_FIXED / GMEM_FIXED (LPTR / GPTR) handles
 * straight to pointers without calling LocalLock/GlobalLock. Back fixed
 * allocations from a 32-bit-addressable mmap arena so handles fit in uint32_t. */
#define WYN_FIXED_ARENA_SIZE (32U * 1024U * 1024U)
#define WYN_FIXED_MAGIC      0x57594E46U

typedef struct WynFixedHdr {
    uint32_t magic;
    uint32_t size;
    uint32_t pad[2];
} WynFixedHdr;

static uint8_t *g_fixed_arena = NULL;
static size_t   g_fixed_off = 0;

static void *fixed_arena_alloc(size_t sz, int zero_init) {
    if (!g_fixed_arena) {
        void *p = mmap(NULL, WYN_FIXED_ARENA_SIZE, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_32BIT, -1, 0);
        if (p == MAP_FAILED) return NULL;
        g_fixed_arena = (uint8_t *)p;
        g_fixed_off = 0;
    }
    size_t align_sz = (sz + 15U) & ~15U;
    size_t total = sizeof(WynFixedHdr) + align_sz;
    if (g_fixed_off + total > WYN_FIXED_ARENA_SIZE) return NULL;
    WynFixedHdr *hdr = (WynFixedHdr *)(g_fixed_arena + g_fixed_off);
    g_fixed_off += total;
    hdr->magic = WYN_FIXED_MAGIC;
    hdr->size = (uint32_t)sz;
    void *payload = (void *)(hdr + 1);
    if (zero_init) memset(payload, 0, sz);
    return payload;
}

static int is_fixed_ptr(HANDLE h) {
    if (!g_fixed_arena) return 0;
    uintptr_t lo = (uintptr_t)g_fixed_arena;
    uintptr_t hi = lo + WYN_FIXED_ARENA_SIZE;
    uintptr_t v = (uintptr_t)h;
    return (v >= lo + sizeof(WynFixedHdr) && v < hi);
}

static WynFixedHdr *fixed_hdr(HANDLE h) {
    WynFixedHdr *hdr = ((WynFixedHdr *)(uintptr_t)h) - 1;
    return (hdr->magic == WYN_FIXED_MAGIC) ? hdr : NULL;
}

HGLOBAL GlobalAlloc(UINT uFlags, DWORD dwBytes) {
    size_t sz = dwBytes ? (size_t)dwBytes : 1;
    if (!(uFlags & GMEM_MOVEABLE)) {
        void *p = fixed_arena_alloc(sz, (uFlags & GMEM_ZEROINIT) != 0);
        return (HGLOBAL)(uintptr_t)p;
    }
    WynMemObj *obj = calloc(1, sizeof(*obj));
    if (!obj) return 0;
    void *aligned = NULL;
    size_t alloc_sz = (sz + 15U) & ~15U;
    if (posix_memalign(&aligned, 65536, alloc_sz ? alloc_sz : 16) != 0 || !aligned) {
        free(obj);
        return 0;
    }
    if (uFlags & GMEM_ZEROINIT) memset(aligned, 0, sz);
    obj->ptr = aligned;
    obj->size = sz;
    obj->flags = uFlags;
    return wyn_handle_alloc(WYN_OBJ_MEM, obj);
}

HGLOBAL GlobalReAlloc(HGLOBAL hMem, DWORD dwBytes, UINT uFlags) {
    if (is_fixed_ptr(hMem)) {
        WynFixedHdr *hdr = fixed_hdr(hMem);
        if (!hdr) return 0;
        size_t sz = dwBytes ? (size_t)dwBytes : 1;
        if (sz <= hdr->size) return hMem;
        void *np = fixed_arena_alloc(sz, (uFlags & GMEM_ZEROINIT) != 0);
        if (!np) return 0;
        memcpy(np, (void *)(uintptr_t)hMem, hdr->size);
        return (HGLOBAL)(uintptr_t)np;
    }
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    if (!obj) return GlobalAlloc(uFlags, dwBytes);
    if (uFlags & GMEM_MODIFY) {
        obj->flags = uFlags;
        return hMem;
    }
    size_t sz = dwBytes ? (size_t)dwBytes : 1;
    void *np = NULL;
    size_t alloc_sz = (sz + 15U) & ~15U;
    if (posix_memalign(&np, 65536, alloc_sz ? alloc_sz : 16) != 0 || !np) return 0;
    size_t copy_sz = obj->size < sz ? obj->size : sz;
    if (obj->ptr && copy_sz > 0) memcpy(np, obj->ptr, copy_sz);
    if ((uFlags & GMEM_ZEROINIT) && sz > obj->size) {
        memset((uint8_t *)np + obj->size, 0, sz - obj->size);
    }
    free(obj->ptr);
    obj->ptr = np;
    obj->size = sz;
    return hMem;
}

DWORD GlobalSize(HGLOBAL hMem) {
    if (is_fixed_ptr(hMem)) {
        WynFixedHdr *hdr = fixed_hdr(hMem);
        return hdr ? hdr->size : 0;
    }
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    return obj ? (DWORD)obj->size : 0;
}

LPVOID GlobalLock(HGLOBAL hMem) {
    if (is_fixed_ptr(hMem)) return (LPVOID)(uintptr_t)hMem;
    WynResObj *robj = wyn_handle_get(hMem, WYN_OBJ_RES);
    if (robj) return robj->raw->data;
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    if (!obj) return NULL;
    obj->lock_count++;
    return obj->ptr;
}

BOOL GlobalUnlock(HGLOBAL hMem) {
    if (is_fixed_ptr(hMem)) return FALSE;
    if (wyn_handle_get(hMem, WYN_OBJ_RES)) return FALSE;
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    if (!obj) return FALSE;
    if (obj->lock_count > 0) obj->lock_count--;
    return obj->lock_count > 0;
}

HGLOBAL GlobalFree(HGLOBAL hMem) {
    if (is_fixed_ptr(hMem)) return 0;
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    if (!obj) return hMem;
    free(obj->ptr);
    free(obj);
    wyn_handle_free(hMem);
    return 0;
}

HLOCAL LocalAlloc(UINT uFlags, UINT uBytes) {
    return GlobalAlloc(uFlags, uBytes);
}

LPVOID LocalLock(HLOCAL hMem) {
    return GlobalLock(hMem);
}

BOOL LocalUnlock(HLOCAL hMem) {
    return GlobalUnlock(hMem);
}

HLOCAL LocalReAlloc(HLOCAL hMem, UINT uBytes, UINT uFlags) {
    return GlobalReAlloc(hMem, uBytes, uFlags);
}

DWORD GlobalCompact(DWORD dwMinFree) {
    (void)dwMinFree;
    return 16U * 1024U * 1024U;
}

UINT LocalShrink(HLOCAL hMem, UINT cbNewSize) {
    (void)hMem; (void)cbNewSize;
    return 0;
}

void OutputDebugString(LPCSTR lpOutputString) {
    (void)lpOutputString;
}

int GetInstanceData(HINSTANCE hInstance, BYTE *pData, int nCount) {
    (void)hInstance; (void)pData; (void)nCount;
    return 0;
}

/* Provide linkable min()/max() symbols for Win16 sources that call them after #undef. */
#undef min
#undef max
int min(int a, int b) {
    return a < b ? a : b;
}
int max(int a, int b) {
    return a > b ? a : b;
}

static char *int_to_base(unsigned long val, int neg, char *buf, int radix) {
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char tmp[68];
    int i = 0;
    if (radix < 2 || radix > 36) radix = 10;
    if (val == 0) {
        buf[0] = '0';
        buf[1] = '\0';
        return buf;
    }
    while (val > 0) {
        tmp[i++] = digits[val % (unsigned long)radix];
        val /= (unsigned long)radix;
    }
    int pos = 0;
    if (neg && radix == 10) buf[pos++] = '-';
    while (i > 0) buf[pos++] = tmp[--i];
    buf[pos] = '\0';
    return buf;
}

char *itoa(int value, char *str, int radix) {
    if (!str) return NULL;
    if (radix == 10 && value < 0) return int_to_base((unsigned long)(-(long)value), 1, str, radix);
    return int_to_base((unsigned long)(unsigned int)value, 0, str, radix);
}

char *ltoa(long value, char *str, int radix) {
    if (!str) return NULL;
    if (radix == 10 && value < 0) return int_to_base((unsigned long)(-(value + 1)) + 1UL, 1, str, radix);
    return int_to_base((unsigned long)value, 0, str, radix);
}

HLOCAL LocalFree(HLOCAL hMem) {
    return GlobalFree(hMem);
}

FARPROC MakeProcInstance(void *lpProc, HINSTANCE hInstance) {
    (void)hInstance;
    return (FARPROC)lpProc;
}

void FreeProcInstance(FARPROC lpProc) {
    (void)lpProc;
}

int GetModuleFileName(HINSTANCE hInstance, LPSTR lpFilename, int nSize) {
    (void)hInstance;
    if (!lpFilename || nSize <= 0) return 0;
    int len = snprintf(lpFilename, (size_t)nSize, "%s", g_exe_path);
    if (len < 0) return 0;
    return (len >= nSize) ? (nSize - 1) : len;
}

DWORD GetTickCount(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (DWORD)((uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL);
}

DWORD GetCurrentTime(void) {
    return GetTickCount();
}

/* ---- Resources ---- */
static int match_res_key(WORD id, const char *name, LPCSTR key) {
    if (IS_INTRESOURCE(key)) {
        return name == NULL && id == (WORD)(uintptr_t)key;
    }
    return name != NULL && strcasecmp(name, key) == 0;
}

static int match_res_type(const WynRawResource *rr, LPCSTR lpType) {
    if (IS_INTRESOURCE(lpType)) {
        return rr->type_name == NULL && rr->type == (WORD)(uintptr_t)lpType;
    }
    return rr->type_name != NULL && strcasecmp(rr->type_name, lpType) == 0;
}

HRSRC FindResource(HINSTANCE hInstance, LPCSTR lpName, LPCSTR lpType) {
    for (size_t i = 0; i < g_extra_raw_count; ++i) {
        const WynRawResource *rr = g_extra_raw[i];
        if (match_res_type(rr, lpType) && match_res_key(rr->id, rr->name, lpName)) {
            WynResObj *obj = calloc(1, sizeof(*obj));
            if (!obj) return 0;
            obj->raw = rr;
            return wyn_handle_alloc(WYN_OBJ_RES, obj);
        }
    }
    const WynResourceTable *rt = wyn_get_module_resources(hInstance);
    if (!rt) return 0;
    for (size_t i = 0; i < rt->raw_count; ++i) {
        const WynRawResource *rr = &rt->raw[i];
        if (match_res_type(rr, lpType) && match_res_key(rr->id, rr->name, lpName)) {
            WynResObj *obj = calloc(1, sizeof(*obj));
            if (!obj) return 0;
            obj->raw = rr;
            return wyn_handle_alloc(WYN_OBJ_RES, obj);
        }
    }
    return 0;
}

HGLOBAL LoadResource(HINSTANCE hInstance, HRSRC hResInfo) {
    (void)hInstance;
    WynResObj *obj = wyn_handle_get(hResInfo, WYN_OBJ_RES);
    if (!obj) return 0;
    return hResInfo;
}

LPVOID LockResource(HGLOBAL hResData) {
    WynResObj *obj = wyn_handle_get(hResData, WYN_OBJ_RES);
    if (obj) return obj->raw->data;
    return GlobalLock(hResData);
}

BOOL UnlockResource(HGLOBAL hResData) {
    (void)hResData;
    return TRUE;
}

BOOL FreeResource(HGLOBAL hResData) {
    WynResObj *obj = wyn_handle_get(hResData, WYN_OBJ_RES);
    if (!obj) return FALSE;
    free(obj);
    wyn_handle_free(hResData);
    return TRUE;
}

DWORD SizeofResource(HINSTANCE hInstance, HRSRC hResInfo) {
    (void)hInstance;
    WynResObj *obj = wyn_handle_get(hResInfo, WYN_OBJ_RES);
    return obj ? (DWORD)obj->raw->size : 0;
}

int LoadString(HINSTANCE hInstance, UINT uID, LPSTR lpBuffer, int nBufferMax) {
    if (!lpBuffer || nBufferMax <= 0) return 0;
    lpBuffer[0] = '\0';
    const WynResourceTable *rt = wyn_get_module_resources(hInstance);
    if (!rt) return 0;
    for (size_t i = 0; i < rt->string_count; ++i) {
        if (rt->strings[i].id == uID) {
            int n = snprintf(lpBuffer, (size_t)nBufferMax, "%s", rt->strings[i].text);
            return (n < 0) ? 0 : (n >= nBufferMax ? nBufferMax - 1 : n);
        }
    }
    return 0;
}

/* ---- INI persistence under ~/.config/wynland/ ---- */
static void resolve_ini_path(LPCSTR filename, char *out, size_t out_sz) {
    const char *base = filename ? filename : "win.ini";
    const char *slash = strrchr(base, '/');
    const char *bslash = strrchr(base, '\\');
    const char *leaf = base;
    if (slash && slash + 1 > leaf) leaf = slash + 1;
    if (bslash && bslash + 1 > leaf) leaf = bslash + 1;

    char lower[128];
    size_t i = 0;
    for (; leaf[i] && i + 1 < sizeof(lower); ++i) {
        lower[i] = (char)tolower((unsigned char)leaf[i]);
    }
    lower[i] = '\0';

    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char dir[384];
    if (xdg && xdg[0]) {
        snprintf(dir, sizeof(dir), "%s/wynland", xdg);
        mkdir(xdg, 0755);
    } else if (home && home[0]) {
        char cfg[320];
        snprintf(cfg, sizeof(cfg), "%s/.config", home);
        mkdir(cfg, 0755);
        snprintf(dir, sizeof(dir), "%s/wynland", cfg);
    } else {
        snprintf(dir, sizeof(dir), "/tmp/wynland");
    }
    mkdir(dir, 0755);
    snprintf(out, out_sz, "%s/%s", dir, lower);
}

static void trim_crlf(char *s) {
    size_t len = strlen(s);
    while (len > 0 && (s[len - 1] == '\n' || s[len - 1] == '\r')) {
        s[--len] = '\0';
    }
}

int GetPrivateProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpDefault,
                            LPSTR lpReturnedString, int nSize, LPCSTR lpFileName) {
    if (!lpReturnedString || nSize <= 0) return 0;
    const char *def = lpDefault ? lpDefault : "";
    char path[512];
    resolve_ini_path(lpFileName, path, sizeof(path));

    FILE *fp = fopen(path, "r");
    if (fp && lpAppName && !lpKeyName) {
        /* Enumerate all key names in section (double-NUL terminated). */
        char line[1024];
        int in_section = 0;
        int pos = 0;
        while (fgets(line, sizeof(line), fp) && pos + 2 < nSize) {
            trim_crlf(line);
            if (line[0] == '[') {
                char *end = strchr(line + 1, ']');
                if (end) {
                    *end = '\0';
                    in_section = (strcasecmp(line + 1, lpAppName) == 0);
                }
                continue;
            }
            if (!in_section || line[0] == ';' || line[0] == '#') continue;
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            char *k = line;
            while (*k == ' ' || *k == '\t') k++;
            char *kend = eq - 1;
            while (kend >= k && (*kend == ' ' || *kend == '\t')) *kend-- = '\0';
            size_t kl = strlen(k);
            if (kl > 0 && pos + (int)kl + 2 < nSize) {
                memcpy(lpReturnedString + pos, k, kl + 1);
                pos += (int)kl + 1;
            }
        }
        fclose(fp);
        fp = NULL;
        if (pos > 0) {
            lpReturnedString[pos] = '\0';
            if (pos + 1 < nSize) lpReturnedString[pos + 1] = '\0';
            return pos;
        }
    }
    if (fp && lpAppName && lpKeyName) {
        char line[1024];
        int in_section = 0;
        while (fgets(line, sizeof(line), fp)) {
            trim_crlf(line);
            if (line[0] == '[') {
                char *end = strchr(line + 1, ']');
                if (end) {
                    *end = '\0';
                    in_section = (strcasecmp(line + 1, lpAppName) == 0);
                }
                continue;
            }
            if (!in_section || line[0] == ';' || line[0] == '#') continue;
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            char *k = line;
            while (*k == ' ' || *k == '\t') k++;
            char *kend = eq - 1;
            while (kend >= k && (*kend == ' ' || *kend == '\t')) *kend-- = '\0';
            if (strcasecmp(k, lpKeyName) == 0) {
                char *v = eq + 1;
                while (*v == ' ' || *v == '\t') v++;
                int n = snprintf(lpReturnedString, (size_t)nSize, "%s", v);
                fclose(fp);
                return (n < 0) ? 0 : (n >= nSize ? nSize - 1 : n);
            }
        }
        fclose(fp);
    } else if (fp) {
        fclose(fp);
    }
    /* Default virtual PostScript/FILE printer when win.ini has none configured. */
    const char *leaf = lpFileName ? lpFileName : "win.ini";
    const char *sl = strrchr(leaf, '/');
    const char *bsl = strrchr(leaf, '\\');
    if (sl && sl + 1 > leaf) leaf = sl + 1;
    if (bsl && bsl + 1 > leaf) leaf = bsl + 1;
    if (strcasecmp(leaf, "win.ini") == 0 && lpAppName) {
        if (strcasecmp(lpAppName, "windows") == 0 && lpKeyName && strcasecmp(lpKeyName, "device") == 0) {
            def = "PostScript Printer,PSCRIPT,FILE:";
        } else if (strcasecmp(lpAppName, "devices") == 0) {
            if (!lpKeyName) {
                const char entry[] = "PostScript Printer";
                if (nSize > (int)sizeof(entry) + 1) {
                    memcpy(lpReturnedString, entry, sizeof(entry));
                    lpReturnedString[sizeof(entry)] = '\0';
                    return (int)sizeof(entry);
                }
            } else if (strcasecmp(lpKeyName, "PostScript Printer") == 0) {
                def = "PSCRIPT,FILE:";
            }
        }
    }
    /* lpDefault and lpReturnedString may alias (e.g. Win3.1 clock.c); copy safely. */
    size_t dlen = strlen(def);
    if (dlen >= (size_t)nSize) dlen = (size_t)nSize - 1;
    memmove(lpReturnedString, def, dlen);
    lpReturnedString[dlen] = '\0';
    return (int)dlen;
}

UINT GetPrivateProfileInt(LPCSTR lpAppName, LPCSTR lpKeyName, INT nDefault, LPCSTR lpFileName) {
    char buf[64];
    char def[32];
    snprintf(def, sizeof(def), "%d", nDefault);
    GetPrivateProfileString(lpAppName, lpKeyName, def, buf, (int)sizeof(buf), lpFileName);
    return (UINT)atoi(buf);
}

BOOL WritePrivateProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString, LPCSTR lpFileName) {
    if (!lpAppName) return FALSE;
    char path[512];
    resolve_ini_path(lpFileName, path, sizeof(path));
    if (!lpKeyName) {
        FILE *t = fopen(path, "a");
        if (!t) return FALSE;
        fclose(t);
        return TRUE;
    }

    char *lines[512];
    int count = 0;
    FILE *fp = fopen(path, "r");
    if (fp) {
        char buf[1024];
        while (count < 510 && fgets(buf, sizeof(buf), fp)) {
            trim_crlf(buf);
            lines[count++] = strdup(buf);
        }
        fclose(fp);
    }

    int sec_start = -1;
    int sec_end = count;
    int found_line = -1;
    for (int i = 0; i < count; ++i) {
        if (lines[i][0] == '[') {
            char tmp[256];
            snprintf(tmp, sizeof(tmp), "%s", lines[i] + 1);
            char *end = strchr(tmp, ']');
            if (end) *end = '\0';
            if (sec_start >= 0 && sec_end == count) {
                sec_end = i;
                break;
            }
            if (strcasecmp(tmp, lpAppName) == 0) {
                sec_start = i;
            }
        } else if (sec_start >= 0 && sec_end == count) {
            char *eq = strchr(lines[i], '=');
            if (eq) {
                size_t klen = (size_t)(eq - lines[i]);
                if (klen == strlen(lpKeyName) && strncasecmp(lines[i], lpKeyName, klen) == 0) {
                    found_line = i;
                }
            }
        }
    }

    FILE *out = fopen(path, "w");
    if (!out) {
        for (int i = 0; i < count; ++i) free(lines[i]);
        return FALSE;
    }

    for (int i = 0; i < count; ++i) {
        if (i == found_line) {
            if (lpString) fprintf(out, "%s=%s\n", lpKeyName, lpString);
        } else {
            fprintf(out, "%s\n", lines[i]);
        }
        if (sec_start >= 0 && found_line < 0 && i == sec_end - 1 && lpString) {
            fprintf(out, "%s=%s\n", lpKeyName, lpString);
        }
    }
    if (sec_start < 0 && lpString) {
        if (count > 0) fputc('\n', out);
        fprintf(out, "[%s]\n%s=%s\n", lpAppName, lpKeyName, lpString);
    }
    fclose(out);
    for (int i = 0; i < count; ++i) free(lines[i]);
    return TRUE;
}

UINT GetProfileInt(LPCSTR lpAppName, LPCSTR lpKeyName, INT nDefault) {
    return GetPrivateProfileInt(lpAppName, lpKeyName, nDefault, "win.ini");
}

int GetProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpDefault,
                     LPSTR lpReturnedString, int nSize) {
    return GetPrivateProfileString(lpAppName, lpKeyName, lpDefault, lpReturnedString, nSize, "win.ini");
}

BOOL WriteProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString) {
    return WritePrivateProfileString(lpAppName, lpKeyName, lpString, "win.ini");
}

int MulDiv(int nNumber, int nNumerator, int nDenominator) {
    if (nDenominator == 0) return -1;
    return (int)(((int64_t)nNumber * (int64_t)nNumerator) / (int64_t)nDenominator);
}

__attribute__((weak)) FARPROC GetProcAddress(HINSTANCE hModule, LPCSTR lpProcName) {
    (void)hModule; (void)lpProcName;
    return NULL;
}

HMODULE GetModuleHandle(LPCSTR lpModuleName) {
    (void)lpModuleName;
    return 1;
}

LPSTR AnsiNext(LPCSTR lpch) {
    return (LPSTR)((lpch && *lpch) ? (lpch + 1) : lpch);
}

LPSTR AnsiUpper(LPSTR lpStr) {
    if (!lpStr) return NULL;
    if (IS_INTRESOURCE(lpStr)) {
        return (LPSTR)(uintptr_t)toupper((unsigned char)(uintptr_t)lpStr);
    }
    for (char *p = lpStr; *p; ++p) *p = (char)toupper((unsigned char)*p);
    return lpStr;
}

LPSTR AnsiLower(LPSTR lpStr) {
    if (!lpStr) return NULL;
    if (IS_INTRESOURCE(lpStr)) {
        return (LPSTR)(uintptr_t)tolower((unsigned char)(uintptr_t)lpStr);
    }
    for (char *p = lpStr; *p; ++p) *p = (char)tolower((unsigned char)*p);
    return lpStr;
}

BOOL IsDBCSLeadByte(BYTE TestChar) {
    (void)TestChar;
    return FALSE;
}

BOOL WINNLSEnableIME(HWND hwnd, BOOL bEnable) {
    (void)hwnd; (void)bEnable;
    return FALSE;
}

BOOL ChooseFont(LPCHOOSEFONT lpcf); /* provided by compiled sdk/commdlg/font.c */

/* ---- Strings ---- */
LPSTR lstrcpy(LPSTR lpDst, LPCSTR lpSrc) {
    return strcpy(lpDst, lpSrc ? lpSrc : "");
}

LPSTR lstrcat(LPSTR lpDst, LPCSTR lpSrc) {
    return strcat(lpDst, lpSrc ? lpSrc : "");
}

int lstrlen(LPCSTR lpStr) {
    return lpStr ? (int)strlen(lpStr) : 0;
}

int lstrcmp(LPCSTR lpStr1, LPCSTR lpStr2) {
    return strcmp(lpStr1 ? lpStr1 : "", lpStr2 ? lpStr2 : "");
}

int lstrcmpi(LPCSTR lpStr1, LPCSTR lpStr2) {
    return strcasecmp(lpStr1 ? lpStr1 : "", lpStr2 ? lpStr2 : "");
}

static void win16_fmt_to_c(const char *src, char *dst, size_t dst_sz) {
    size_t j = 0;
    if (!src || dst_sz == 0) return;
    for (size_t i = 0; src[i] && j + 1 < dst_sz; ++i) {
        if (src[i] == '%' && src[i + 1] == 'l' && src[i + 2] == 's') {
            dst[j++] = '%';
            dst[j++] = 's';
            i += 2;
        } else if (src[i] == '%' && src[i + 1] == 'l' && src[i + 2] == 'c') {
            dst[j++] = '%';
            dst[j++] = 'c';
            i += 2;
        } else {
            dst[j++] = src[i];
        }
    }
    dst[j] = '\0';
}

int wsprintf(LPSTR lpOut, LPCSTR lpFmt, ...) {
    char fmt[1024];
    win16_fmt_to_c(lpFmt, fmt, sizeof(fmt));
    va_list ap;
    va_start(ap, lpFmt);
    int n = vsprintf(lpOut, fmt, ap);
    va_end(ap);
    return n;
}

int wvsprintf(LPSTR lpOut, LPCSTR lpFmt, va_list ap) {
    char fmt[1024];
    win16_fmt_to_c(lpFmt, fmt, sizeof(fmt));
    return vsprintf(lpOut, fmt, ap);
}

/* ---- Sound & Help stubs ---- */
int OpenSound(void) { return 1; }
void CloseSound(void) {}
int SetVoiceAccent(int voice, int tempo, int volume, int mode, int pitch) {
    (void)voice; (void)tempo; (void)volume; (void)mode; (void)pitch;
    return 0;
}
int SetVoiceNote(int voice, int note, int duration, int dots) {
    (void)voice; (void)note; (void)duration; (void)dots;
    return 0;
}
int StartSound(void) { wyn_be_beep(); return 0; }
int StopSound(void) { return 0; }

BOOL WinHelp(HWND hWndMain, LPCSTR lpszHelp, UINT uCommand, DWORD dwData) {
    (void)dwData;
    if (uCommand == HELP_QUIT) return TRUE;
    char msg[256];
    snprintf(msg, sizeof(msg), "Help file not yet integrated: %s", lpszHelp ? lpszHelp : "(none)");
    MessageBox(hWndMain, msg, "Wynland Help", MB_OK | MB_ICONINFORMATION);
    return TRUE;
}

int ShellAbout(HWND hWnd, LPSTR szApp, LPSTR szOtherStuff, HICON hIcon) {
    return wyn_show_about_dialog(hWnd, szApp, szOtherStuff, hIcon);
}

/* ---- Win16 File I/O shims backed by POSIX ---- */
#include <fcntl.h>
#include <unistd.h>

HFILE _lopen(LPCSTR lpPathName, int iReadWrite) {
    if (!lpPathName) return (HFILE)-1;
    int flags = O_RDONLY;
    if ((iReadWrite & 3) == WRITE) flags = O_WRONLY;
    else if ((iReadWrite & 3) == READ_WRITE) flags = O_RDWR;
    return (HFILE)open(lpPathName, flags);
}

HFILE _lcreat(LPCSTR lpPathName, int iAttribute) {
    (void)iAttribute;
    if (!lpPathName) return (HFILE)-1;
    return (HFILE)open(lpPathName, O_CREAT | O_TRUNC | O_RDWR, 0644);
}

int _lclose(HFILE hFile) {
    return close((int)hFile);
}

UINT _lread(HFILE hFile, void *lpBuffer, UINT uBytes) {
    ssize_t n = read((int)hFile, lpBuffer, (size_t)uBytes);
    return (n < 0) ? (UINT)-1 : (UINT)n;
}

UINT _lwrite(HFILE hFile, const char *lpBuffer, UINT uBytes) {
    ssize_t n = write((int)hFile, lpBuffer, (size_t)uBytes);
    return (n < 0) ? (UINT)-1 : (UINT)n;
}

LONG _llseek(HFILE hFile, LONG lOffset, int iOrigin) {
    return (LONG)lseek((int)hFile, (off_t)lOffset, iOrigin);
}

HFILE OpenFile(LPCSTR lpFileName, LPOFSTRUCT lpReOpenBuff, UINT uStyle) {
    char raw[sizeof(((OFSTRUCT *)0)->szPathName)];
    char target[sizeof(((OFSTRUCT *)0)->szPathName)];
    if ((uStyle & OF_REOPEN) && lpReOpenBuff && lpReOpenBuff->szPathName[0]) {
        snprintf(raw, sizeof(raw), "%s", lpReOpenBuff->szPathName);
    } else if (lpFileName) {
        snprintf(raw, sizeof(raw), "%s", lpFileName);
    } else {
        return (HFILE)-1;
    }
    /* Normalize Win3.1 DOS drive prefix and backslashes for POSIX paths (e.g. ".\\foo"). */
    const char *rp = raw;
    if (isalpha((unsigned char)rp[0]) && rp[1] == ':') rp += 2;
    size_t ti = 0;
    while (*rp && ti + 1 < sizeof(target)) {
        target[ti++] = (*rp == '\\') ? '/' : *rp;
        rp++;
    }
    target[ti] = '\0';
    if (!target[0]) snprintf(target, sizeof(target), "/");
    if (lpReOpenBuff) {
        char full[PATH_MAX];
        char joined[PATH_MAX];
        const char *stored = target;
        if (!(uStyle & (OF_PARSE | OF_DELETE))) {
            if (realpath(target, full) && strlen(full) < sizeof(lpReOpenBuff->szPathName)) {
                stored = full;
            } else {
                const char *sl = strrchr(target, '/');
                char pdir[PATH_MAX];
                const char *base = target;
                if (sl) {
                    size_t dl = (size_t)(sl - target);
                    if (dl == 0) strcpy(pdir, "/");
                    else {
                        if (dl >= sizeof(pdir)) dl = sizeof(pdir) - 1;
                        memcpy(pdir, target, dl);
                        pdir[dl] = '\0';
                    }
                    base = sl + 1;
                } else {
                    strcpy(pdir, ".");
                }
                if (realpath(pdir, full) && base[0]) {
                    int n = (strcmp(full, "/") == 0)
                        ? snprintf(joined, sizeof(joined), "/%s", base)
                        : snprintf(joined, sizeof(joined), "%s/%s", full, base);
                    if (n > 0 && (size_t)n < sizeof(lpReOpenBuff->szPathName)) {
                        stored = joined;
                    }
                }
            }
        }
        memset(lpReOpenBuff, 0, sizeof(*lpReOpenBuff));
        lpReOpenBuff->cBytes = (BYTE)sizeof(*lpReOpenBuff);
        snprintf(lpReOpenBuff->szPathName, sizeof(lpReOpenBuff->szPathName), "%s", stored);
    }
    if (uStyle & OF_DELETE) {
        return (unlink(target) == 0) ? 0 : (HFILE)-1;
    }
    if (uStyle & OF_PARSE) {
        return 0;
    }
    if (uStyle & OF_EXIST) {
        return (access(target, F_OK) == 0) ? 0 : (HFILE)-1;
    }
    int flags = O_RDONLY;
    if (uStyle & OF_CREATE) {
        flags = O_CREAT | O_TRUNC | O_RDWR;
    } else if ((uStyle & 3) == OF_WRITE) {
        flags = O_WRONLY;
    } else if ((uStyle & 3) == OF_READWRITE) {
        flags = O_RDWR;
    }
    int fd = open(target, flags, 0644);
    if (fd < 0 && lpReOpenBuff) lpReOpenBuff->nErrCode = 2;
    return (HFILE)fd;
}

LPSTR lstrbscan(LPSTR lpString, LPSTR lpChars) {
    if (!lpString || !lpChars) return NULL;
    return strpbrk(lpString, lpChars);
}

LPSTR lstrbskip(LPSTR lpString, LPSTR lpChars) {
    if (!lpString || !lpChars) return lpString;
    return lpString + strspn(lpString, lpChars);
}

/* ---- Misc Win16 kernel/shell shims (version, OEM, drag-drop, data lock) ---- */
DWORD GetVersion(void) { return 0x00000A03U; /* Windows 3.10: LOBYTE=major(3), HIBYTE=minor(10) */ }
HANDLE LockData(int dummy) { (void)dummy; return 1; }
HANDLE UnlockData(int dummy) { (void)dummy; return 1; }

LPSTR AnsiPrev(LPCSTR lpStart, LPCSTR lpCurrentChar) {
    if (!lpStart || !lpCurrentChar || lpCurrentChar <= lpStart) return (LPSTR)lpStart;
    return (LPSTR)(lpCurrentChar - 1);
}

BOOL AnsiToOem(LPCSTR lpszSrc, LPSTR lpszDst) {
    if (!lpszSrc || !lpszDst) return FALSE;
    if (lpszDst != lpszSrc) memmove(lpszDst, lpszSrc, strlen(lpszSrc) + 1);
    return TRUE;
}

BOOL OemToAnsi(LPCSTR lpszSrc, LPSTR lpszDst) {
    if (!lpszSrc || !lpszDst) return FALSE;
    if (lpszDst != lpszSrc) memmove(lpszDst, lpszSrc, strlen(lpszSrc) + 1);
    return TRUE;
}

void DragAcceptFiles(HWND hWnd, BOOL fAccept) { (void)hWnd; (void)fAccept; }
void DragFinish(HANDLE hDrop) { (void)hDrop; }
UINT DragQueryFile(HANDLE hDrop, UINT iFile, LPSTR lpszFile, UINT cch) {
    (void)hDrop; (void)iFile; (void)lpszFile; (void)cch;
    return 0;
}

/* ---- Unified Win3.1 Registry API (persisted in <windir>/reg.ini) ---- */
#define WYN_REG_MAX_HANDLES 64
#define WYN_REG_HANDLE_BASE 0x1000U

typedef struct WynRegEntry {
    char *key;
    char *val;
    struct WynRegEntry *next;
} WynRegEntry;

typedef struct WynRegHandle {
    int  in_use;
    char path[256];
} WynRegHandle;

static WynRegHandle g_reg_handles[WYN_REG_MAX_HANDLES];
static WynRegEntry *g_reg_entries = NULL;

static void reg_get_file_path(char *out, size_t out_sz) {
    char dir[512] = {0};
    GetWindowsDirectory(dir, (UINT)sizeof(dir));
    snprintf(out, out_sz, "%s/reg.ini", dir[0] ? dir : "/tmp/wynland");
}

static void reg_free_entries(void) {
    WynRegEntry *e = g_reg_entries;
    while (e) {
        WynRegEntry *next = e->next;
        free(e->key);
        free(e->val);
        free(e);
        e = next;
    }
    g_reg_entries = NULL;
}

static void reg_normalize_key(const char *in, char *out, size_t out_sz) {
    size_t o = 0;
    int prev_sep = 1;
    if (!in) {
        out[0] = '\0';
        return;
    }
    for (const char *p = in; *p && o + 1 < out_sz; ++p) {
        char c = (*p == '/') ? '\\' : *p;
        if (c == '\\') {
            if (!prev_sep) {
                out[o++] = '\\';
                prev_sep = 1;
            }
        } else {
            out[o++] = c;
            prev_sep = 0;
        }
    }
    while (o > 0 && out[o - 1] == '\\') o--;
    out[o] = '\0';
}

static void reg_combine_path(HKEY hKey, LPCSTR lpSubKey, char *out, size_t out_sz) {
    const char *base = "";
    if (hKey >= WYN_REG_HANDLE_BASE && hKey < WYN_REG_HANDLE_BASE + WYN_REG_MAX_HANDLES) {
        WynRegHandle *h = &g_reg_handles[hKey - WYN_REG_HANDLE_BASE];
        if (h->in_use) base = h->path;
    }
    char nb[256], ns[256];
    reg_normalize_key(base, nb, sizeof(nb));
    reg_normalize_key(lpSubKey, ns, sizeof(ns));
    if (nb[0] && ns[0]) {
        size_t bl = strlen(nb);
        if (bl >= out_sz - 1) bl = out_sz - 1;
        memcpy(out, nb, bl);
        if (bl + 1 < out_sz) {
            out[bl++] = '\\';
            size_t sl = strlen(ns);
            if (sl > out_sz - 1 - bl) sl = out_sz - 1 - bl;
            memcpy(out + bl, ns, sl);
            bl += sl;
        }
        out[bl] = '\0';
    } else if (nb[0]) snprintf(out, out_sz, "%s", nb);
    else snprintf(out, out_sz, "%s", ns);
}

static WynRegEntry *reg_find_entry(const char *key) {
    for (WynRegEntry *e = g_reg_entries; e; e = e->next) {
        if (strcasecmp(e->key, key) == 0) return e;
    }
    return NULL;
}

static void reg_set_entry_mem(const char *key, const char *val) {
    WynRegEntry *e = reg_find_entry(key);
    if (e) {
        free(e->val);
        e->val = strdup(val ? val : "");
        return;
    }
    e = calloc(1, sizeof(*e));
    if (!e) return;
    e->key = strdup(key);
    e->val = strdup(val ? val : "");
    WynRegEntry **tail = &g_reg_entries;
    while (*tail) tail = &(*tail)->next;
    *tail = e;
}

static void reg_load(void) {
    reg_free_entries();
    char path[600];
    reg_get_file_path(path, sizeof(path));
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[1024];
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (len == 0 || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        char norm[256];
        reg_normalize_key(line, norm, sizeof(norm));
        if (norm[0]) reg_set_entry_mem(norm, eq + 1);
    }
    fclose(fp);
}

static void reg_save(void) {
    char dir[512] = {0};
    GetWindowsDirectory(dir, (UINT)sizeof(dir));
    if (dir[0]) mkdir(dir, 0755);
    char path[600];
    reg_get_file_path(path, sizeof(path));
    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fputs("[HKEY_CLASSES_ROOT]\n", fp);
    for (WynRegEntry *e = g_reg_entries; e; e = e->next) {
        fprintf(fp, "%s=%s\n", e->key, e->val ? e->val : "");
    }
    fclose(fp);
}

static int reg_key_or_child_exists(const char *path) {
    if (!path[0]) return 1;
    size_t plen = strlen(path);
    for (WynRegEntry *e = g_reg_entries; e; e = e->next) {
        if (strcasecmp(e->key, path) == 0) return 1;
        if (strncasecmp(e->key, path, plen) == 0 && e->key[plen] == '\\') return 1;
    }
    return 0;
}

static HKEY reg_alloc_handle(const char *path) {
    if (!path[0]) return HKEY_CLASSES_ROOT;
    for (int i = 0; i < WYN_REG_MAX_HANDLES; ++i) {
        if (!g_reg_handles[i].in_use) {
            g_reg_handles[i].in_use = 1;
            snprintf(g_reg_handles[i].path, sizeof(g_reg_handles[i].path), "%s", path);
            return (HKEY)(WYN_REG_HANDLE_BASE + (UINT)i);
        }
    }
    return 0;
}

LONG RegOpenKey(HKEY hKey, LPCSTR lpSubKey, HKEY *phkResult) {
    char path[256];
    reg_combine_path(hKey, lpSubKey, path, sizeof(path));
    reg_load();
    if (!reg_key_or_child_exists(path)) {
        if (phkResult) *phkResult = 0;
        return ERROR_FILE_NOT_FOUND;
    }
    HKEY h = reg_alloc_handle(path);
    if (!h) {
        if (phkResult) *phkResult = 0;
        return ERROR_FILE_NOT_FOUND;
    }
    if (phkResult) *phkResult = h;
    return ERROR_SUCCESS;
}

LONG RegCreateKey(HKEY hKey, LPCSTR lpSubKey, HKEY *phkResult) {
    char path[256];
    reg_combine_path(hKey, lpSubKey, path, sizeof(path));
    reg_load();
    if (path[0] && !reg_find_entry(path)) {
        reg_set_entry_mem(path, "");
        reg_save();
    }
    HKEY h = reg_alloc_handle(path);
    if (phkResult) *phkResult = h;
    return h ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

LONG RegCloseKey(HKEY hKey) {
    if (hKey >= WYN_REG_HANDLE_BASE && hKey < WYN_REG_HANDLE_BASE + WYN_REG_MAX_HANDLES) {
        g_reg_handles[hKey - WYN_REG_HANDLE_BASE].in_use = 0;
        g_reg_handles[hKey - WYN_REG_HANDLE_BASE].path[0] = '\0';
    }
    return ERROR_SUCCESS;
}

LONG RegDeleteKey(HKEY hKey, LPCSTR lpSubKey) {
    char path[256];
    reg_combine_path(hKey, lpSubKey, path, sizeof(path));
    if (!path[0]) return ERROR_FILE_NOT_FOUND;
    reg_load();
    size_t plen = strlen(path);
    int removed = 0;
    WynRegEntry **pp = &g_reg_entries;
    while (*pp) {
        WynRegEntry *e = *pp;
        int match = (strcasecmp(e->key, path) == 0) ||
                    (strncasecmp(e->key, path, plen) == 0 && e->key[plen] == '\\');
        if (match) {
            *pp = e->next;
            free(e->key);
            free(e->val);
            free(e);
            removed = 1;
        } else {
            pp = &e->next;
        }
    }
    if (removed) reg_save();
    return removed ? ERROR_SUCCESS : ERROR_FILE_NOT_FOUND;
}

LONG RegEnumKey(HKEY hKey, DWORD dwIndex, LPSTR lpName, DWORD cbName) {
    char base[256];
    reg_combine_path(hKey, NULL, base, sizeof(base));
    size_t blen = strlen(base);
    reg_load();
    char seen[256][128];
    int seen_count = 0;
    for (WynRegEntry *e = g_reg_entries; e; e = e->next) {
        const char *rel = NULL;
        if (blen == 0) {
            rel = e->key;
        } else if (strncasecmp(e->key, base, blen) == 0 && e->key[blen] == '\\') {
            rel = e->key + blen + 1;
        }
        if (!rel || !rel[0]) continue;
        const char *sep = strchr(rel, '\\');
        size_t slen = sep ? (size_t)(sep - rel) : strlen(rel);
        if (slen == 0 || slen >= 128) continue;
        char child[128];
        memcpy(child, rel, slen);
        child[slen] = '\0';
        int dup = 0;
        for (int i = 0; i < seen_count; ++i) {
            if (strcasecmp(seen[i], child) == 0) { dup = 1; break; }
        }
        if (dup) continue;
        if ((DWORD)seen_count == dwIndex) {
            if (lpName && cbName > 0) {
                size_t cp = slen < (size_t)cbName - 1 ? slen : (size_t)cbName - 1;
                memcpy(lpName, child, cp);
                lpName[cp] = '\0';
            }
            return ERROR_SUCCESS;
        }
        if (seen_count < 256) {
            snprintf(seen[seen_count], sizeof(seen[seen_count]), "%s", child);
            seen_count++;
        }
    }
    return ERROR_NO_MORE_ITEMS;
}

LONG RegQueryValue(HKEY hKey, LPCSTR lpSubKey, LPSTR lpValue, LONG *lpcbValue) {
    char path[256];
    reg_combine_path(hKey, lpSubKey, path, sizeof(path));
    reg_load();
    WynRegEntry *e = reg_find_entry(path);
    if (!e) return ERROR_FILE_NOT_FOUND;
    const char *v = e->val ? e->val : "";
    LONG need = (LONG)strlen(v) + 1;
    if (!lpValue || !lpcbValue || *lpcbValue <= 0) {
        if (lpcbValue) *lpcbValue = need;
        return ERROR_SUCCESS;
    }
    LONG avail = *lpcbValue;
    LONG cp = need - 1 < avail - 1 ? need - 1 : avail - 1;
    memcpy(lpValue, v, (size_t)cp);
    lpValue[cp] = '\0';
    *lpcbValue = cp + 1;
    return ERROR_SUCCESS;
}

LONG RegSetValue(HKEY hKey, LPCSTR lpSubKey, DWORD dwType, LPCSTR lpData, DWORD cbData) {
    (void)dwType;
    char path[256];
    reg_combine_path(hKey, lpSubKey, path, sizeof(path));
    if (!path[0]) return ERROR_FILE_NOT_FOUND;
    reg_load();
    char buf[768];
    if (!lpData) {
        buf[0] = '\0';
    } else if (cbData > 0 && cbData < sizeof(buf)) {
        size_t len = strnlen(lpData, cbData);
        memcpy(buf, lpData, len);
        buf[len] = '\0';
    } else {
        snprintf(buf, sizeof(buf), "%s", lpData);
    }
    reg_set_entry_mem(path, buf);
    reg_save();
    return ERROR_SUCCESS;
}

/* ---- Shared DOS DTA directory enumeration helper (used by write/terminal/control) ---- */
typedef struct __attribute__((packed)) WynDosDta {
    BYTE  Reserved[21];
    BYTE  Attrib;
    WORD  Time;
    WORD  Date;
    DWORD Length;
    char  szName[13];
    char  dummy[1];
} WynDosDta;

typedef struct WynDosFindSlot {
    int  active;
    DIR *dir;
    char dirpath[PATH_MAX];
    char pattern[260];
    WORD attr_mask;
} WynDosFindSlot;

#define WYN_MAX_DOS_FINDS 8
static WynDosFindSlot g_dos_finds[WYN_MAX_DOS_FINDS];

static void dos_time_pack(time_t t, WORD *wDate, WORD *wTime) {
    struct tm *lt = localtime(&t);
    if (!lt) {
        if (wDate) *wDate = 0;
        if (wTime) *wTime = 0;
        return;
    }
    int yr = lt->tm_year + 1900;
    if (yr < 1980) yr = 1980;
    if (wDate) *wDate = (WORD)(((yr - 1980) << 9) | ((lt->tm_mon + 1) << 5) | lt->tm_mday);
    if (wTime) *wTime = (WORD)((lt->tm_hour << 11) | (lt->tm_min << 5) | (lt->tm_sec / 2));
}

static BYTE dos_stat_attr(const struct stat *st, const char *name) {
    BYTE a = 0;
    if (S_ISDIR(st->st_mode)) a |= 0x10;
    else a |= 0x20;
    if (!(st->st_mode & 0222)) a |= 0x01;
    if (name && name[0] == '.' && strcmp(name, ".") != 0 && strcmp(name, "..") != 0) a |= 0x02;
    return a;
}

static void dos_spec_to_posix(const char *in, char *out, size_t out_sz) {
    const char *p = in;
    if (p[0] && p[1] == ':') p += 2;
    size_t o = 0;
    for (; *p && o + 1 < out_sz; ++p) {
        out[o++] = (*p == '\\') ? '/' : *p;
    }
    out[o] = '\0';
}

static int dos_find_fill(WynDosFindSlot *fs, WynDosDta *dta) {
    struct dirent *de;
    while ((de = readdir(fs->dir)) != NULL) {
        if (strcmp(fs->pattern, "*.*") != 0 && strcmp(fs->pattern, "*") != 0 &&
            fnmatch(fs->pattern, de->d_name, FNM_CASEFOLD) != 0) {
            continue;
        }
        char full[PATH_MAX + 260];
        size_t dl = strlen(fs->dirpath);
        if (dl == 1 && fs->dirpath[0] == '/') snprintf(full, sizeof(full), "/%s", de->d_name);
        else snprintf(full, sizeof(full), "%s/%s", fs->dirpath, de->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        BYTE attr = dos_stat_attr(&st, de->d_name);
        if ((attr & 0x10) && !(fs->attr_mask & 0x10)) continue;
        if ((attr & 0x02) && !(fs->attr_mask & 0x02)) continue;
        WORD ddate = 0, dtime = 0;
        dos_time_pack(st.st_mtime, &ddate, &dtime);
        dta->Attrib = attr;
        dta->Date = ddate;
        dta->Time = dtime;
        dta->Length = S_ISDIR(st.st_mode) ? 0 : (DWORD)st.st_size;
        snprintf(dta->szName, sizeof(dta->szName), "%.12s", de->d_name);
        return 0;
    }
    closedir(fs->dir);
    fs->dir = NULL;
    fs->active = 0;
    return 18; /* ERROR_NO_MORE_FILES */
}

int wyn_dos_find_first(void *lpDTA, const char *szFileSpec, unsigned short attrib) {
    WynDosDta *dta = (WynDosDta *)lpDTA;
    if (!dta || !szFileSpec || !szFileSpec[0]) return 2;
    memset(dta, 0, sizeof(*dta));

    char spec[PATH_MAX];
    dos_spec_to_posix(szFileSpec, spec, sizeof(spec));
    char dirpath[PATH_MAX];
    char pat[260];
    char *slash = strrchr(spec, '/');
    if (slash) {
        if (slash == spec) {
            strcpy(dirpath, "/");
        } else {
            size_t dl = (size_t)(slash - spec);
            if (dl >= sizeof(dirpath)) dl = sizeof(dirpath) - 1;
            memcpy(dirpath, spec, dl);
            dirpath[dl] = '\0';
        }
        snprintf(pat, sizeof(pat), "%.259s", slash + 1);
    } else {
        strcpy(dirpath, ".");
        snprintf(pat, sizeof(pat), "%.259s", spec);
    }
    if (!pat[0]) strcpy(pat, "*");

    if (!strchr(pat, '*') && !strchr(pat, '?')) {
        struct stat st;
        if (stat(spec, &st) != 0) return 2;
        const char *base = slash ? slash + 1 : spec;
        WORD ddate = 0, dtime = 0;
        dos_time_pack(st.st_mtime, &ddate, &dtime);
        dta->Attrib = dos_stat_attr(&st, base);
        dta->Date = ddate;
        dta->Time = dtime;
        dta->Length = S_ISDIR(st.st_mode) ? 0 : (DWORD)st.st_size;
        snprintf(dta->szName, sizeof(dta->szName), "%.12s", base);
        dta->Reserved[0] = 0xFF;
        return 0;
    }

    DIR *d = opendir(dirpath);
    if (!d) return 3;
    int slot = -1;
    for (int i = 0; i < WYN_MAX_DOS_FINDS; ++i) {
        if (!g_dos_finds[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        if (g_dos_finds[0].dir) closedir(g_dos_finds[0].dir);
    }
    g_dos_finds[slot].active = 1;
    g_dos_finds[slot].dir = d;
    snprintf(g_dos_finds[slot].dirpath, sizeof(g_dos_finds[slot].dirpath), "%s", dirpath);
    snprintf(g_dos_finds[slot].pattern, sizeof(g_dos_finds[slot].pattern), "%s", pat);
    g_dos_finds[slot].attr_mask = attrib;
    dta->Reserved[0] = (BYTE)slot;
    return dos_find_fill(&g_dos_finds[slot], dta);
}

int wyn_dos_find_next(void *lpDTA) {
    WynDosDta *dta = (WynDosDta *)lpDTA;
    if (!dta) return 18;
    int slot = (int)dta->Reserved[0];
    if (slot < 0 || slot >= WYN_MAX_DOS_FINDS || !g_dos_finds[slot].active || !g_dos_finds[slot].dir) {
        return 18;
    }
    return dos_find_fill(&g_dos_finds[slot], dta);
}
