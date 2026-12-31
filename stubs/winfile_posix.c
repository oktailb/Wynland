/*
 * stubs/winfile_posix.c - Native POSIX filesystem backend for original Win3.1 winfile.
 *
 * Replaces Win16 DOS/FAT assembly modules (wfdos.asm, wfdisk.asm, wffile.asm,
 * wffsc.asm, lmemcpy.asm) and inline DOS int 21h calls with real POSIX calls
 * (opendir/readdir/stat/fnmatch/statvfs/rename/unlink/mkdir/rmdir).
 *
 * Drive mapping:
 *   C:\...  <->  /...   (real Linux root filesystem, starting in $HOME)
 */
#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include "windows.h"
#include "winnet.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#define WF_ATTR_READONLY  0x01
#define WF_ATTR_HIDDEN    0x02
#define WF_ATTR_SYSTEM    0x04
#define WF_ATTR_VOLUME    0x08
#define WF_ATTR_DIR       0x10
#define WF_ATTR_ARCHIVE   0x20

#define WF_DE_FILENOTFOUND 2
#define WF_DE_PATHNOTFOUND 3
#define WF_DE_ACCESSDENIED 5
#define WF_DE_NOMOREFILES  18

typedef struct {
    BYTE  Reserved[21];
    BYTE  Attrib;
    WORD  Time;
    WORD  Date;
    DWORD Length;
    char  szName[13];
    char  dummy[1];
} WF_DOSDTA;

typedef struct {
    int   active;
    DIR  *dir;
    char  dirpath[PATH_MAX];
    char  pattern[260];
    WORD  attr_mask;
} WF_FindSlot;

extern int wyn_drive_get_info(int drive_idx, char *mount_out, size_t mount_sz,
                              char *label_out, size_t label_sz,
                              UINT *type_out, int *is_cdrom_out);
extern int wyn_drive_get_source(int drive_idx, char *src_out, size_t src_sz);
extern int wyn_drive_count(void);

#define WF_MAX_FINDS 16
static WF_FindSlot g_finds[WF_MAX_FINDS];
static DWORD g_last_dos_err = 0;
static int g_cur_drive = 2; /* C: */
static char g_drive_cur_dir[26][PATH_MAX];

static void init_drive_dir(int drv) {
    if (drv < 0 || drv >= 26) drv = 2;
    if (g_drive_cur_dir[drv][0]) return;
    char mnt[256] = "";
    if (!wyn_drive_get_info(drv, mnt, sizeof(mnt), NULL, 0, NULL, NULL)) {
        strcpy(mnt, "/");
    }
    if (drv == 2) {
        const char *home = getenv("HOME");
        if (home && home[0] == '/' && access(home, R_OK | X_OK) == 0) {
            snprintf(g_drive_cur_dir[drv], sizeof(g_drive_cur_dir[drv]), "%s", home);
            return;
        }
    }
    snprintf(g_drive_cur_dir[drv], sizeof(g_drive_cur_dir[drv]), "%s", mnt);
}

static void init_cur_dir(void) {
    init_drive_dir(g_cur_drive);
}

static DWORD errno_to_dos(int e) {
    switch (e) {
        case 0:      return 0;
        case ENOENT: return WF_DE_FILENOTFOUND;
        case ENOTDIR:return WF_DE_PATHNOTFOUND;
        case EACCES:
        case EPERM:
        case EROFS:  return WF_DE_ACCESSDENIED;
        case ENOSPC: return 39;
        case EEXIST: return 80;
        default:     return 31;
    }
}

static void resolve_posix_ci(char *path, size_t out_sz) {
    if (!path || path[0] != '/') return;
    struct stat st;
    if (stat(path, &st) == 0) return;
    char resolved[PATH_MAX] = "/";
    char copy[PATH_MAX];
    snprintf(copy, sizeof(copy), "%s", path);
    char *save = NULL;
    char *tok = strtok_r(copy, "/", &save);
    while (tok) {
        char cand[PATH_MAX];
        if (strcmp(resolved, "/") == 0) {
            snprintf(cand, sizeof(cand), "/%s", tok);
        } else {
            snprintf(cand, sizeof(cand), "%s/%s", resolved, tok);
        }
        if (stat(cand, &st) == 0) {
            snprintf(resolved, sizeof(resolved), "%s", cand);
        } else {
            DIR *d = opendir(resolved);
            int matched = 0;
            if (d) {
                struct dirent *de;
                while ((de = readdir(d)) != NULL) {
                    if (strcasecmp(de->d_name, tok) == 0) {
                        if (strcmp(resolved, "/") == 0) {
                            snprintf(resolved, sizeof(resolved), "/%s", de->d_name);
                        } else {
                            size_t rl = strlen(resolved);
                            snprintf(resolved + rl, sizeof(resolved) - rl, "/%s", de->d_name);
                        }
                        matched = 1;
                        break;
                    }
                }
                /* Fallback for Win3.1 8.3/12-char DOSDTA truncated directory names. */
                if (!matched && strlen(tok) == 12) {
                    rewinddir(d);
                    while ((de = readdir(d)) != NULL) {
                        if (strncasecmp(de->d_name, tok, 12) == 0) {
                            if (strcmp(resolved, "/") == 0) {
                                snprintf(resolved, sizeof(resolved), "/%s", de->d_name);
                            } else {
                                size_t rl = strlen(resolved);
                                snprintf(resolved + rl, sizeof(resolved) - rl, "/%s", de->d_name);
                            }
                            matched = 1;
                            break;
                        }
                    }
                }
                closedir(d);
            }
            if (!matched) {
                snprintf(resolved, sizeof(resolved), "%s", cand);
            }
        }
        tok = strtok_r(NULL, "/", &save);
    }
    snprintf(path, out_sz, "%s", resolved);
}

static void wf_win_to_posix(const char *win, char *out, size_t out_sz) {
    int drv = g_cur_drive;
    if (!win || !win[0]) {
        init_drive_dir(drv);
        snprintf(out, out_sz, "%s", g_drive_cur_dir[drv]);
        return;
    }
    const char *p = win;
    int absolute = 0;
    if (isalpha((unsigned char)p[0]) && p[1] == ':') {
        drv = toupper((unsigned char)p[0]) - 'A';
        if (drv < 0 || drv >= 26) drv = g_cur_drive;
        p += 2;
        if (*p == '\\' || *p == '/') {
            absolute = 1;
            p++;
        }
    } else if (*p == '\\' || *p == '/') {
        absolute = 1;
        p++;
    }
    init_drive_dir(drv);
    char root[256] = "/";
    if (!wyn_drive_get_info(drv, root, sizeof(root), NULL, 0, NULL, NULL)) {
        strcpy(root, "/");
    }
    char tmp[PATH_MAX];
    size_t len = 0;
    if (absolute) {
        size_t rl = strlen(root);
        if (rl >= sizeof(tmp) - 2) rl = sizeof(tmp) - 2;
        memcpy(tmp, root, rl);
        len = rl;
        if (len == 0 || tmp[len - 1] != '/') tmp[len++] = '/';
    } else {
        size_t bl = strlen(g_drive_cur_dir[drv]);
        if (bl >= sizeof(tmp) - 2) bl = sizeof(tmp) - 2;
        memcpy(tmp, g_drive_cur_dir[drv], bl);
        len = bl;
        if (len > 0 && tmp[len - 1] != '/') tmp[len++] = '/';
    }
    while (*p && len < sizeof(tmp) - 1) {
        char c = (*p == '\\') ? '/' : *p;
        if (c == '/' && len > 0 && tmp[len - 1] == '/') {
            p++;
            continue;
        }
        tmp[len++] = c;
        p++;
    }
    while (len > 1 && tmp[len - 1] == '/') len--;
    tmp[len] = '\0';
    snprintf(out, out_sz, "%s", tmp);
    /* Resolve uppercased DOS paths (FixAnsiPathForDos) back to real Linux case. */
    if (!strchr(out, '*') && !strchr(out, '?')) {
        resolve_posix_ci(out, out_sz);
    }
}

static void wf_posix_to_win_drv(int drv, const char *posix, char *out, size_t out_sz) {
    if (out_sz < 4) {
        if (out_sz) out[0] = '\0';
        return;
    }
    char root[256] = "/";
    if (!wyn_drive_get_info(drv, root, sizeof(root), NULL, 0, NULL, NULL)) {
        strcpy(root, "/");
        drv = 2;
    }
    const char *rel = posix ? posix : "/";
    if (strcmp(root, "/") != 0) {
        size_t rl = strlen(root);
        if (strncmp(rel, root, rl) == 0 && (rel[rl] == '\0' || rel[rl] == '/')) {
            rel += rl;
        }
    }
    if (!rel[0] || strcmp(rel, "/") == 0) {
        snprintf(out, out_sz, "%c:\\", (char)('A' + drv));
        return;
    }
    size_t o = 0;
    out[o++] = (char)('A' + drv);
    out[o++] = ':';
    if (rel[0] != '/') out[o++] = '\\';
    for (const char *p = rel; *p && o < out_sz - 1; ++p) {
        out[o++] = (*p == '/') ? '\\' : *p;
    }
    out[o] = '\0';
}

static void time_to_dos(time_t t, WORD *wDate, WORD *wTime) {
    struct tm lt;
    if (!localtime_r(&t, &lt)) {
        *wDate = 0;
        *wTime = 0;
        return;
    }
    int yr = lt.tm_year + 1900 - 1980;
    if (yr < 0) yr = 0;
    if (yr > 127) yr = 127;
    *wDate = (WORD)((yr << 9) | ((lt.tm_mon + 1) << 5) | lt.tm_mday);
    *wTime = (WORD)((lt.tm_hour << 11) | (lt.tm_min << 5) | (lt.tm_sec >> 1));
}

static BYTE stat_to_dos_attr(const struct stat *st, const char *base) {
    BYTE a = 0;
    if (S_ISDIR(st->st_mode)) a |= WF_ATTR_DIR;
    else a |= WF_ATTR_ARCHIVE;
    if (!(st->st_mode & S_IWUSR)) a |= WF_ATTR_READONLY;
    if (base && base[0] == '.' && strcmp(base, ".") != 0 && strcmp(base, "..") != 0) {
        a |= WF_ATTR_HIDDEN;
    }
    return a;
}

static int match_dos_pattern(const char *pat, const char *name) {
    if (!pat || !pat[0] || strcmp(pat, "*.*") == 0 || strcmp(pat, "*") == 0) return 1;
    if (fnmatch(pat, name, FNM_CASEFOLD) == 0) return 1;
    /* Match DOS "*.*" semantics against names without dots. */
    if (strcasecmp(pat, "*.*") == 0) return 1;
    return 0;
}

int g_last_sel_dir = 0;

/* ---- Find slot helpers ---- */
static int find_fill_next(WF_FindSlot *fs, WF_DOSDTA *dta) {
    struct dirent *de;
    while ((de = readdir(fs->dir)) != NULL) {
        if (strcmp(de->d_name, ".") == 0) continue;
        if (strcmp(fs->dirpath, "/") == 0 && strcmp(de->d_name, "..") == 0) continue;
        if (!match_dos_pattern(fs->pattern, de->d_name)) continue;

        char full[PATH_MAX];
        if (strcmp(fs->dirpath, "/") == 0) {
            snprintf(full, sizeof(full), "/%s", de->d_name);
        } else {
            snprintf(full, sizeof(full), "%s/%s", fs->dirpath, de->d_name);
        }
        struct stat st;
        if (lstat(full, &st) != 0) continue;
        if (S_ISLNK(st.st_mode)) {
            struct stat st2;
            if (stat(full, &st2) == 0) st = st2;
        }
        BYTE attr = stat_to_dos_attr(&st, de->d_name);
        if ((attr & WF_ATTR_DIR) && !(fs->attr_mask & WF_ATTR_DIR)) continue;
        if ((attr & WF_ATTR_HIDDEN) && !(fs->attr_mask & WF_ATTR_HIDDEN)) continue;

        dta->Attrib = attr;
        time_to_dos(st.st_mtime, &dta->Date, &dta->Time);
        dta->Length = S_ISDIR(st.st_mode) ? 0 : (DWORD)(st.st_size > 0xFFFFFFFFLL ? 0xFFFFFFFFU : st.st_size);
        /* Note: winfile uses 8.3 DOSDTA without -DLFN; copy up to 12 chars cleanly. */
        snprintf(dta->szName, sizeof(dta->szName), "%s", de->d_name);
        g_last_dos_err = 0;
        return 0;
    }
    closedir(fs->dir);
    fs->dir = NULL;
    fs->active = 0;
    g_last_dos_err = WF_DE_NOMOREFILES;
    return WF_DE_NOMOREFILES;
}

/* ---- wfdos.asm replacements ---- */
void DosResetDTAAddress(void) {}
void DosGetDTAAddress(void) {}

WORD DosFindFirst(LPVOID lpDTA, LPSTR szFileSpec, WORD attrib) {
    WF_DOSDTA *dta = (WF_DOSDTA *)lpDTA;
    if (!dta || !szFileSpec) return WF_DE_FILENOTFOUND;
    memset(dta, 0, sizeof(*dta));

    char spec[PATH_MAX];
    wf_win_to_posix(szFileSpec, spec, sizeof(spec));

    char dirpath[PATH_MAX];
    char pat[260];
    char *slash = strrchr(spec, '/');
    if (slash) {
        if (slash == spec) strcpy(dirpath, "/");
        else {
            size_t dl = (size_t)(slash - spec);
            memcpy(dirpath, spec, dl);
            dirpath[dl] = '\0';
        }
        snprintf(pat, sizeof(pat), "%s", slash + 1);
    } else {
        strcpy(dirpath, ".");
        snprintf(pat, sizeof(pat), "%s", spec);
    }
    /* If exact path is a directory and has no wildcard, stat it directly. */
    if (!strchr(pat, '*') && !strchr(pat, '?')) {
        struct stat st;
        if (stat(spec, &st) == 0) {
            const char *base = slash ? slash + 1 : spec;
            dta->Attrib = stat_to_dos_attr(&st, base);
            time_to_dos(st.st_mtime, &dta->Date, &dta->Time);
            dta->Length = S_ISDIR(st.st_mode) ? 0 : (DWORD)st.st_size;
            snprintf(dta->szName, sizeof(dta->szName), "%s", base);
            dta->Reserved[0] = 0xFF; /* invalid slot */
            g_last_dos_err = 0;
            return 0;
        }
        g_last_dos_err = errno_to_dos(errno);
        return (WORD)g_last_dos_err;
    }

    resolve_posix_ci(dirpath, sizeof(dirpath));
    DIR *d = opendir(dirpath);
    if (!d) {
        g_last_dos_err = errno_to_dos(errno);
        return (WORD)g_last_dos_err;
    }
    int slot = -1;
    for (int i = 0; i < WF_MAX_FINDS; ++i) {
        if (!g_finds[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        if (g_finds[0].dir) closedir(g_finds[0].dir);
    }
    g_finds[slot].active = 1;
    g_finds[slot].dir = d;
    snprintf(g_finds[slot].dirpath, sizeof(g_finds[slot].dirpath), "%s", dirpath);
    snprintf(g_finds[slot].pattern, sizeof(g_finds[slot].pattern), "%s", pat);
    g_finds[slot].attr_mask = attrib;
    dta->Reserved[0] = (BYTE)slot;
    return (WORD)find_fill_next(&g_finds[slot], dta);
}

WORD DosFindNext(LPVOID lpDTA) {
    WF_DOSDTA *dta = (WF_DOSDTA *)lpDTA;
    if (!dta) return WF_DE_NOMOREFILES;
    int slot = (int)dta->Reserved[0];
    if (slot < 0 || slot >= WF_MAX_FINDS || !g_finds[slot].active || !g_finds[slot].dir) {
        g_last_dos_err = WF_DE_NOMOREFILES;
        return WF_DE_NOMOREFILES;
    }
    return (WORD)find_fill_next(&g_finds[slot], dta);
}

DWORD GetExtendedError(void) {
    return g_last_dos_err;
}

int GetCurrentDrive(void) {
    return g_cur_drive;
}

int SetCurrentDrive(int Drive) {
    if (Drive >= 0 && Drive < 26 && wyn_drive_get_info(Drive, NULL, 0, NULL, 0, NULL, NULL)) {
        g_cur_drive = Drive;
        init_drive_dir(Drive);
    }
    return wyn_drive_count();
}

int GetCurrentDirectory(int iDrive, LPSTR lpDest) {
    int drv = (iDrive == 0) ? g_cur_drive : (iDrive - 1);
    if (drv < 0 || drv >= 26) drv = g_cur_drive;
    init_drive_dir(drv);
    if (!lpDest) return 1;
    wf_posix_to_win_drv(drv, g_drive_cur_dir[drv], lpDest, 260);
    return 0;
}

int SetCurrentDirectory(LPSTR lpDirName) {
    if (!lpDirName) return 1;
    int drv = g_cur_drive;
    if (isalpha((unsigned char)lpDirName[0]) && lpDirName[1] == ':') {
        int nd = toupper((unsigned char)lpDirName[0]) - 'A';
        if (nd >= 0 && nd < 26 && wyn_drive_get_info(nd, NULL, 0, NULL, 0, NULL, NULL)) {
            drv = nd;
        }
    }
    char p[PATH_MAX];
    wf_win_to_posix(lpDirName, p, sizeof(p));
    if (chdir(p) != 0) {
        g_last_dos_err = errno_to_dos(errno);
        return (int)g_last_dos_err;
    }
    snprintf(g_drive_cur_dir[drv], sizeof(g_drive_cur_dir[drv]), "%s", p);
    g_cur_drive = drv;
    g_last_dos_err = 0;
    return 0;
}

int GetVolumeLabel(int nDrive, LPSTR lpVol, BOOL bBrackets) {
    char lbl[64] = "LINUX";
    wyn_drive_get_info(nDrive, NULL, 0, lbl, sizeof(lbl), NULL, NULL);
    if (lpVol) {
        if (bBrackets) snprintf(lpVol, 64, "[%s]", lbl);
        else snprintf(lpVol, 64, "%s", lbl);
    }
    return 0;
}

int wyn_drive_is_cdrom(int nDrive) {
    int cd = 0;
    if (!wyn_drive_get_info(nDrive, NULL, 0, NULL, 0, NULL, &cd)) return 0;
    return cd;
}

WORD GetFirstCDROMDrive(void) {
    for (int i = 0; i < 26; ++i) {
        if (wyn_drive_is_cdrom(i)) return (WORD)i;
    }
    return 0;
}

DWORD GetFreeDiskSpace(WORD wDrive) {
    char mnt[256] = "/";
    wyn_drive_get_info((int)wDrive, mnt, sizeof(mnt), NULL, 0, NULL, NULL);
    struct statvfs sv;
    if (statvfs(mnt, &sv) != 0) return 0;
    unsigned long long bytes = (unsigned long long)sv.f_bavail * (unsigned long long)sv.f_frsize;
    return (bytes > 0x7FFFFFFFULL) ? 0x7FFFFFFFU : (DWORD)bytes;
}

DWORD GetTotalDiskSpace(WORD wDrive) {
    char mnt[256] = "/";
    wyn_drive_get_info((int)wDrive, mnt, sizeof(mnt), NULL, 0, NULL, NULL);
    struct statvfs sv;
    if (statvfs(mnt, &sv) != 0) return 0;
    unsigned long long bytes = (unsigned long long)sv.f_blocks * (unsigned long long)sv.f_frsize;
    return (bytes > 0x7FFFFFFFULL) ? 0x7FFFFFFFU : (DWORD)bytes;
}

BOOL DosDelete(LPSTR lpSource) {
    if (!lpSource) return WF_DE_FILENOTFOUND;
    char p[PATH_MAX];
    wf_win_to_posix(lpSource, p, sizeof(p));
    if (unlink(p) != 0) {
        g_last_dos_err = errno_to_dos(errno);
        return (BOOL)g_last_dos_err;
    }
    g_last_dos_err = 0;
    return 0;
}

/* CreateDirectory is implemented in wfcopy.c using MKDir(). */

WORD GetFileAttributes(LPSTR lpszPath) {
    if (!lpszPath) return 0x8000;
    char p[PATH_MAX];
    wf_win_to_posix(lpszPath, p, sizeof(p));
    struct stat st;
    if (stat(p, &st) != 0) {
        g_last_dos_err = errno_to_dos(errno);
        return 0x8000;
    }
    const char *base = strrchr(p, '/');
    base = base ? base + 1 : p;
    return stat_to_dos_attr(&st, base);
}

WORD SetFileAttributes(LPSTR lpszPath, WORD wAttrib) {
    if (!lpszPath) return 1;
    char p[PATH_MAX];
    wf_win_to_posix(lpszPath, p, sizeof(p));
    struct stat st;
    if (stat(p, &st) != 0) return 1;
    mode_t m = st.st_mode;
    if (wAttrib & WF_ATTR_READONLY) m &= ~(S_IWUSR | S_IWGRP | S_IWOTH);
    else m |= S_IWUSR;
    return (chmod(p, m) == 0) ? 0 : 1;
}

int CreateVolumeFile(LPSTR lpVol) { (void)lpVol; return 0; }
int DeleteVolumeLabel(int nDrive) { (void)nDrive; return 0; }
int ChangeVolumeLabel(int nDrive, LPSTR lpVol) { (void)nDrive; (void)lpVol; return 0; }
int GetDriveCount(void) { return wyn_drive_count(); }

/* ---- wffile.asm / wffsc.asm / lmemcpy.asm replacements ---- */
int IsSerialDevice(int hFile) { (void)hFile; return 0; }

WORD MKDir(PSTR pName) {
    char p[PATH_MAX];
    wf_win_to_posix(pName, p, sizeof(p));
    if (mkdir(p, 0755) != 0) {
        g_last_dos_err = errno_to_dos(errno);
        return (WORD)g_last_dos_err;
    }
    return 0;
}

WORD RMDir(PSTR pName) {
    char p[PATH_MAX];
    wf_win_to_posix(pName, p, sizeof(p));
    if (rmdir(p) != 0) {
        g_last_dos_err = errno_to_dos(errno);
        return (WORD)g_last_dos_err;
    }
    return 0;
}

void KernelChangeFileSystem(LPSTR lpPath, WORD wOper) { (void)lpPath; (void)wOper; }
void lmemcpy(void *dst, void *src, WORD count) { if (dst && src && count) memmove(dst, src, count); }
void lmemset(void *buf, WORD val, WORD count) { if (buf && count) memset(buf, val & 0xFF, count); }

/* ---- wfdisk.asm replacements (safe stubs for raw FAT/int25/int26 ops) ---- */
DWORD LongMult(WORD a, WORD b) { return (DWORD)a * (DWORD)b; }
DWORD LongDiv(DWORD a, WORD b) { return b ? a / b : 0; }
DWORD LongShift(DWORD v, WORD c) { return v >> c; }
void SetDASD(WORD a, BYTE b) { (void)a; (void)b; }
LPVOID GetDBT(void) { return NULL; }
WORD GetDOSVersion(void) { return 0x0500; }
int DeviceParameters(WORD a, void *b, WORD c) { (void)a; (void)b; (void)c; return 1; }
void DiskReset(void) { sync(); }
WORD GetDPB(WORD a, void *b) { (void)a; (void)b; return 1; }
void SetDPB(WORD a, void *b, void *c) { (void)a; (void)b; (void)c; }
int ModifyDPB(WORD a) { (void)a; return 1; }
int MyInt25(WORD a, LPSTR b, WORD c, WORD d) { (void)a; (void)b; (void)c; (void)d; return 1; }
int MyInt26(WORD a, LPSTR b, WORD c, WORD d) { (void)a; (void)b; (void)c; (void)d; return 1; }
int IOCTL_Functions(LPSTR a, WORD b, WORD c) { (void)a; (void)b; (void)c; return 1; }
int MyReadWriteSector(LPSTR a, WORD b, WORD c, WORD d, WORD e, WORD f) {
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return 1;
}
int FormatTrackHead(WORD a, WORD b, WORD c, WORD d, LPSTR e) {
    (void)a; (void)b; (void)c; (void)d; (void)e; return 1;
}
extern UINT GetDriveType(int nDrive);
int MyGetDriveType(WORD drive) { return (int)GetDriveType((int)drive); }
DWORD ReadSerialNumber(int d, LPSTR buf) { (void)d; (void)buf; return 0x19920310U; }
int ModifyVolLabelInBootSec(int a, LPSTR b, DWORD c, LPSTR d) { (void)a; (void)b; (void)c; (void)d; return 1; }
int WriteBootSector(WORD a, WORD b, void *c, LPSTR d) { (void)a; (void)b; (void)c; (void)d; return 1; }
void OpenFAT(WORD a) { (void)a; }
int FlushFAT(void *a, LPSTR b) { (void)a; (void)b; return 1; }
int PackFAT(void *a, LPSTR b, WORD c, WORD d) { (void)a; (void)b; (void)c; (void)d; return 1; }
int UnpackFAT(void *a, LPSTR b, WORD c) { (void)a; (void)b; (void)c; return 1; }
BOOL IsHPMachine(void) { return FALSE; }
/* GetDriveCapacity is implemented in wfformat.c. */
DWORD DreamUpSerialNumber(void) { return 0x19920310U; }
BOOL IsHighCapacityDrive(WORD a) { (void)a; return FALSE; }

/* ---- POSIX helpers for inline _asm replacements in wfcopy.c / wfutil.c / wfdir.c ---- */
int wf_posix_open_read(const char *winpath) {
    char p[PATH_MAX];
    wf_win_to_posix(winpath, p, sizeof(p));
    int fd = open(p, O_RDONLY);
    if (fd < 0) {
        g_last_dos_err = errno_to_dos(errno);
        return -(int)g_last_dos_err;
    }
    return fd;
}

int wf_posix_create_rw(const char *winpath, WORD mode_unused) {
    (void)mode_unused;
    char p[PATH_MAX];
    wf_win_to_posix(winpath, p, sizeof(p));
    int fd = open(p, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        g_last_dos_err = errno_to_dos(errno);
        return -(int)g_last_dos_err;
    }
    return fd;
}

int wf_posix_read_fd(int fd, void *buf, unsigned int n) {
    ssize_t r = read(fd, buf, n);
    if (r < 0) { g_last_dos_err = errno_to_dos(errno); return -1; }
    return (int)r;
}

int wf_posix_write_fd(int fd, const void *buf, unsigned int n) {
    ssize_t w = write(fd, buf, n);
    if (w < 0) { g_last_dos_err = errno_to_dos(errno); return -1; }
    return (int)w;
}

int wf_posix_rename(const char *from_win, const char *to_win) {
    char f[PATH_MAX], t[PATH_MAX];
    wf_win_to_posix(from_win, f, sizeof(f));
    wf_win_to_posix(to_win, t, sizeof(t));
    if (rename(f, t) != 0) {
        g_last_dos_err = errno_to_dos(errno);
        return (int)g_last_dos_err;
    }
    return 0;
}

int wf_posix_get_mtime(int fd, WORD *wDate, WORD *wTime) {
    struct stat st;
    if (fstat(fd, &st) != 0) return -1;
    time_to_dos(st.st_mtime, wDate, wTime);
    return 0;
}

int wf_posix_set_mtime(int fd, WORD wDate, WORD wTime) {
    (void)fd; (void)wDate; (void)wTime;
    return 0;
}

/* ---- Misc Win16 API stubs specific to winfile ---- */
/* Registry (reg.ini) APIs are provided by libwyn31 (wyn_kernel.c). */
BOOL FileCDR(FARPROC lpfn) { (void)lpfn; return FALSE; }
WORD WNetGetConnection(LPSTR lpLocalName, LPSTR lpRemoteName, LPWORD lpnLength) {
    if (!lpLocalName || !isalpha((unsigned char)lpLocalName[0]) || !lpRemoteName || !lpnLength) {
        return WN_NOT_CONNECTED;
    }
    int drv = toupper((unsigned char)lpLocalName[0]) - 'A';
    UINT type = 0;
    if (!wyn_drive_get_info(drv, NULL, 0, NULL, 0, &type, NULL) || type != DRIVE_REMOTE) {
        return WN_NOT_CONNECTED;
    }
    char src[256] = "";
    if (!wyn_drive_get_source(drv, src, sizeof(src)) || !src[0]) return WN_NOT_CONNECTED;
    WORD need = (WORD)(strlen(src) + 1);
    if (*lpnLength < need) {
        *lpnLength = need;
        return 1;
    }
    memcpy(lpRemoteName, src, need);
    return 0; /* WN_SUCCESS */
}
WORD WNetGetCaps(WORD nIndex) { (void)nIndex; return 0; }
WORD WNetConnectionDialog(HWND hwnd, WORD wType) { (void)hwnd; (void)wType; return 0; }
WORD WNetConnectDialog(HWND hwnd, WORD wType) { (void)hwnd; (void)wType; return 0; }
WORD WNetDisconnectDialog(HWND hwnd, WORD wType) { (void)hwnd; (void)wType; return 0; }
WORD WNetAddConnection(LPSTR a, LPSTR b, LPSTR c) { (void)a; (void)b; (void)c; return 1; }
WORD WNetCancelConnection(LPSTR a, BOOL b) { (void)a; (void)b; return 1; }
WORD WNetRestoreConnection(HWND hwnd, LPSTR a) { (void)hwnd; (void)a; return WN_NOT_CONNECTED; }
WORD WNetGetDirectoryType(LPSTR a, LPINT b) { (void)a; if (b) *b = 0; return 0; }
WORD WNetErrorText(WORD a, LPSTR b, WORD c) {
    (void)a; if (b && c) b[0] = '\0'; return 0;
}
WORD WNetDirectoryNotify(HWND a, LPSTR b, WORD c) { (void)a; (void)b; (void)c; return 0; }
WORD WNetBrowseDialog(HWND a, WORD b, LPSTR c) { (void)a; (void)b; (void)c; return 1; }
WORD WNetGetPropertyText(WORD a, WORD b, LPSTR c, LPSTR d, WORD e, WORD f) {
    (void)a; (void)b; (void)c; (void)e; (void)f; if (d) d[0] = '\0'; return 0;
}
WORD WNetPropertyDialog(HWND a, WORD b, WORD c, LPSTR d, WORD e) {
    (void)a; (void)b; (void)c; (void)d; (void)e; return 0;
}
UINT SetHandleCount(UINT uNumber) { return uNumber; }
int LoadModule(LPCSTR lpModuleName, LPVOID lpParameterBlock) {
    (void)lpModuleName; (void)lpParameterBlock; return 0;
}
LPVOID GlobalAllocPtr(UINT flags, DWORD bytes) {
    HGLOBAL h = GlobalAlloc(flags, bytes);
    return h ? GlobalLock(h) : NULL;
}
BOOL GlobalFreePtr(LPVOID ptr) {
    (void)ptr;
    return TRUE;
}
DWORD GlobalDosAlloc(DWORD cb) { (void)cb; return 0; }
WORD GlobalDosFree(WORD sel) { (void)sel; return 0; }
WORD AllocSelector(WORD sel) { return sel; }
WORD FreeSelector(WORD sel) { (void)sel; return 0; }
LPVOID LongPtrAdd(LPVOID p, DWORD off) { return (char *)p + off; }
/* DialogBoxParam, GetCapture, GetDoubleClickTime, and Atom APIs are provided by libwyn31. */
LPSTR StrCpyN(LPSTR dst, LPCSTR src, int n) {
    if (!dst || n <= 0) return dst;
    if (!src) { dst[0] = '\0'; return dst; }
    int i = 0;
    while (i < n - 1 && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = '\0';
    return dst;
}
LPSTR StrRChr(LPCSTR start, LPCSTR end, char match) {
    if (!start) return NULL;
    if (!end) end = start + strlen(start);
    for (const char *p = end - 1; p >= start; --p) {
        if (*p == match) return (LPSTR)p;
    }
    return NULL;
}
int StrCSpn(LPCSTR str, LPCSTR chars) {
    if (!str || !chars) return 0;
    return (int)strcspn(str, chars);
}
LPSTR FindEnvironmentString(LPCSTR name) {
    return name ? getenv(name) : NULL;
}
