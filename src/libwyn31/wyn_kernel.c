#define _XOPEN_SOURCE 700

#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "wyn_internal.h"
#include "wyn_backend.h"
#include "commdlg.h"

static const WynResourceTable *g_resources = NULL;
static char g_exe_path[512] = "wynapp.exe";

void wyn_register_resources(const WynResourceTable *table) {
    g_resources = table;
}

const WynResourceTable *wyn_get_resources(void) {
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

/* ---- Memory ---- */
HGLOBAL GlobalAlloc(UINT uFlags, DWORD dwBytes) {
    WynMemObj *obj = calloc(1, sizeof(*obj));
    if (!obj) return 0;
    size_t sz = dwBytes ? (size_t)dwBytes : 1;
    obj->ptr = (uFlags & GMEM_ZEROINIT) ? calloc(1, sz) : malloc(sz);
    if (!obj->ptr) {
        free(obj);
        return 0;
    }
    obj->size = sz;
    obj->flags = uFlags;
    return wyn_handle_alloc(WYN_OBJ_MEM, obj);
}

HGLOBAL GlobalReAlloc(HGLOBAL hMem, DWORD dwBytes, UINT uFlags) {
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    if (!obj) return GlobalAlloc(uFlags, dwBytes);
    size_t sz = dwBytes ? (size_t)dwBytes : 1;
    void *np = realloc(obj->ptr, sz);
    if (!np) return 0;
    if ((uFlags & GMEM_ZEROINIT) && sz > obj->size) {
        memset((uint8_t *)np + obj->size, 0, sz - obj->size);
    }
    obj->ptr = np;
    obj->size = sz;
    return hMem;
}

DWORD GlobalSize(HGLOBAL hMem) {
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    return obj ? (DWORD)obj->size : 0;
}

LPVOID GlobalLock(HGLOBAL hMem) {
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    if (!obj) return NULL;
    obj->lock_count++;
    return obj->ptr;
}

BOOL GlobalUnlock(HGLOBAL hMem) {
    WynMemObj *obj = wyn_handle_get(hMem, WYN_OBJ_MEM);
    if (!obj) return FALSE;
    if (obj->lock_count > 0) obj->lock_count--;
    return obj->lock_count > 0;
}

HGLOBAL GlobalFree(HGLOBAL hMem) {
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

HRSRC FindResource(HINSTANCE hInstance, LPCSTR lpName, LPCSTR lpType) {
    (void)hInstance;
    if (!g_resources || !IS_INTRESOURCE(lpType)) return 0;
    WORD type_id = (WORD)(uintptr_t)lpType;
    for (size_t i = 0; i < g_resources->raw_count; ++i) {
        const WynRawResource *rr = &g_resources->raw[i];
        if (rr->type == type_id && match_res_key(rr->id, rr->name, lpName)) {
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
    (void)hInstance;
    if (!lpBuffer || nBufferMax <= 0) return 0;
    lpBuffer[0] = '\0';
    if (!g_resources) return 0;
    for (size_t i = 0; i < g_resources->string_count; ++i) {
        if (g_resources->strings[i].id == uID) {
            int n = snprintf(lpBuffer, (size_t)nBufferMax, "%s", g_resources->strings[i].text);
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
    int n = snprintf(lpReturnedString, (size_t)nSize, "%s", def);
    return (n < 0) ? 0 : (n >= nSize ? nSize - 1 : n);
}

UINT GetPrivateProfileInt(LPCSTR lpAppName, LPCSTR lpKeyName, INT nDefault, LPCSTR lpFileName) {
    char buf[64];
    char def[32];
    snprintf(def, sizeof(def), "%d", nDefault);
    GetPrivateProfileString(lpAppName, lpKeyName, def, buf, (int)sizeof(buf), lpFileName);
    return (UINT)atoi(buf);
}

BOOL WritePrivateProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString, LPCSTR lpFileName) {
    if (!lpAppName || !lpKeyName) return FALSE;
    char path[512];
    resolve_ini_path(lpFileName, path, sizeof(path));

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

FARPROC GetProcAddress(HINSTANCE hModule, LPCSTR lpProcName) {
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

BOOL ChooseFont(LPCHOOSEFONT lpcf) {
    (void)lpcf;
    return FALSE;
}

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

int wsprintf(LPSTR lpOut, LPCSTR lpFmt, ...) {
    va_list ap;
    va_start(ap, lpFmt);
    int n = vsprintf(lpOut, lpFmt, ap);
    va_end(ap);
    return n;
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
