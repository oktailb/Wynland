/* Minimal initialization and qutil.asm POSIX glue for original sdk/commdlg sources. */
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fnmatch.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "windows.h"
#include "commdlg.h"
#include "print.h"

extern HANDLE  hinsCur;
extern DWORD   dwExtError;
extern DWORD   rgbClient;
extern HBITMAP hRainbowBitmap;
extern short   cyCaption, cyBorder, cyVScroll;
extern short   cxVScroll, cxBorder, cxSize;
extern BOOL    bMouse, bCursorLock, bWLO, bDBCS;
extern WORD    wWinVer, wDOSVer, msgHELP;
extern WORD    msgCOLOROK, msgSETRGB;
extern WORD    msgLBCHANGE, msgSHAREVIOLATION, msgFILEOK;
extern HDC     hdcMemory;
extern HBITMAP hbmpOrigMemBmp;

extern UINT RegisterWindowMessage(LPCSTR lpString);

char szmsgLBCHANGE[]       = "commdlg_LBSelChangedNotify";
char szmsgSHAREVIOLATION[] = "commdlg_ShareViolation";
char szmsgFILEOK[]         = "commdlg_FileNameOK";
char szmsgCOLOROK[]        = "commdlg_ColorOK";
char szmsgSETRGB[]         = "commdlg_SetRGBColor";
char szCommdlgHelp[]       = HELPMSGSTRING;

void wyn_commdlg_init(void) {
    hinsCur = 35;
    dwExtError = 0;
    bMouse = 1;
    bCursorLock = 0;
    bWLO = 0;
    bDBCS = 0;
    wWinVer = 0x030A;
    wDOSVer = 0x0500;
    cyCaption = GetSystemMetrics(SM_CYCAPTION);
    cyBorder  = GetSystemMetrics(SM_CYBORDER);
    cxBorder  = GetSystemMetrics(SM_CXBORDER);
    cyVScroll = GetSystemMetrics(SM_CYVSCROLL);
    cxVScroll = GetSystemMetrics(SM_CXVSCROLL);
    cxSize    = GetSystemMetrics(SM_CXSIZE);
    rgbClient = GetSysColor(COLOR_WINDOW);
    hRainbowBitmap = 0;
    msgLBCHANGE       = RegisterWindowMessage(szmsgLBCHANGE);
    msgSHAREVIOLATION = RegisterWindowMessage(szmsgSHAREVIOLATION);
    msgFILEOK         = RegisterWindowMessage(szmsgFILEOK);
    msgCOLOROK        = RegisterWindowMessage(szmsgCOLOROK);
    msgSETRGB         = RegisterWindowMessage(szmsgSETRGB);
    msgHELP           = RegisterWindowMessage(szCommdlgHelp);
    if (!hdcMemory) {
        HDC hdcScreen = GetDC(0);
        if (hdcScreen) {
            hdcMemory = CreateCompatibleDC(hdcScreen);
            if (hdcMemory) {
                HBITMAP hb = CreateCompatibleBitmap(hdcMemory, 1, 1);
                if (hb) {
                    hbmpOrigMemBmp = SelectObject(hdcMemory, hb);
                    SelectObject(hdcMemory, hbmpOrigMemBmp);
                    DeleteObject(hb);
                }
            }
            ReleaseDC(0, hdcScreen);
        }
    }
}

/* TermPrint is provided by compiled sdk/commdlg/prnsetup.c. */
BOOL IsValidMetaFile(HANDLE h) { (void)h; return FALSE; }
void MoveToEx_unused(void) {}

/* Built-in POSIX fallback printer driver for commdlg/prnsetup.c when no .DRV exists. */
static UINT CALLBACK wyn_ps_extdevmode(HWND hWnd, HMODULE hInst, LPDEVMODE lpDMOut,
                                       LPSTR lpszDevice, LPSTR lpszPort,
                                       LPDEVMODE lpDMIn, LPSTR lpszProfile, UINT wMode) {
    (void)hWnd; (void)hInst; (void)lpszPort; (void)lpszProfile;
    if (!lpDMOut || wMode == 0) return (UINT)sizeof(DEVMODE);
    if (lpDMIn) {
        *lpDMOut = *lpDMIn;
    } else {
        memset(lpDMOut, 0, sizeof(DEVMODE));
        if (lpszDevice) snprintf((char *)lpDMOut->dmDeviceName, sizeof(lpDMOut->dmDeviceName), "%s", lpszDevice);
        lpDMOut->dmSpecVersion = 0x030A;
        lpDMOut->dmDriverVersion = 0x030A;
        lpDMOut->dmSize = sizeof(DEVMODE);
        lpDMOut->dmFields = DM_ORIENTATION | DM_PAPERSIZE | DM_COPIES;
        lpDMOut->dmOrientation = DMORIENT_PORTRAIT;
        lpDMOut->dmPaperSize = DMPAPER_A4;
        lpDMOut->dmCopies = 1;
        lpDMOut->dmScale = 100;
        lpDMOut->dmDefaultSource = DMBIN_AUTO;
        lpDMOut->dmColor = DMCOLOR_COLOR;
    }
    return IDOK;
}

static DWORD CALLBACK wyn_ps_devcaps(LPSTR lpszDevice, LPSTR lpszPort, UINT fwCap,
                                     LPSTR lpOutput, LPDEVMODE lpDM) {
    (void)lpszDevice; (void)lpszPort; (void)lpDM;
    static const WORD papers[] = { DMPAPER_A4, DMPAPER_LETTER, DMPAPER_LEGAL };
    static const char *pnames[] = { "A4 210 x 297 mm", "Letter 8 1/2 x 11 in", "Legal 8 1/2 x 14 in" };
    switch (fwCap) {
        case DC_PAPERS:
            if (lpOutput) memcpy(lpOutput, papers, sizeof(papers));
            return (DWORD)(sizeof(papers) / sizeof(papers[0]));
        case DC_PAPERNAMES:
            if (lpOutput) {
                for (int i = 0; i < 3; ++i) {
                    memset(lpOutput + i * 64, 0, 64);
                    snprintf(lpOutput + i * 64, 64, "%s", pnames[i]);
                }
            }
            return 3;
        case DC_COPIES:
            return 999;
        case DC_ORIENTATION:
            return 90;
        default:
            return (DWORD)-1;
    }
}

FARPROC wyn_ps_getproc(HANDLE hDrv, LPCSTR lpProcName) {
    if (hDrv == (HANDLE)33 && lpProcName && !IS_INTRESOURCE(lpProcName)) {
        if (strcasecmp(lpProcName, "ExtDeviceMode") == 0) return (FARPROC)(void *)wyn_ps_extdevmode;
        if (strcasecmp(lpProcName, "DeviceCapabilities") == 0) return (FARPROC)(void *)wyn_ps_devcaps;
        return NULL;
    }
    return GetProcAddress((HINSTANCE)hDrv, lpProcName);
}

/* ---- POSIX replacements for commdlg/qutil.asm (localized inside commdlg_dll.o) ---- */

static void dos_to_posix(const char *src, char *out, size_t out_sz) {
    if (!src || !out || out_sz == 0) return;
    const char *p = src;
    if (isalpha((unsigned char)p[0]) && p[1] == ':') p += 2;
    size_t i = 0;
    if (*p && *p != '/' && *p != '\\') {
        /* Relative path stays relative; convert separators. */
        while (*p && i + 1 < out_sz) {
            out[i++] = (*p == '\\') ? '/' : *p;
            p++;
        }
    } else {
        while (*p && i + 1 < out_sz) {
            out[i++] = (*p == '\\') ? '/' : *p;
            p++;
        }
    }
    out[i] = '\0';
}

void RepeatMove(LPSTR dst, LPSTR src, WORD cb) {
    if (dst && src && cb) memmove(dst, src, cb);
}

void RepeatFill(LPSTR dst, BYTE ch, WORD cb) {
    if (dst && cb) memset(dst, ch, cb);
}

WORD GetCurrentDrive(void) { return 2; /* C: */ }
WORD SetCurrentDrive(WORD wDrive) { (void)wDrive; return 2; /* C: */ }

WORD mychdir(LPSTR lpDir) {
    if (!lpDir || !lpDir[0]) return 1;
    char pbuf[PATH_MAX];
    dos_to_posix(lpDir, pbuf, sizeof(pbuf));
    if (!pbuf[0]) strcpy(pbuf, "/");
    return (chdir(pbuf) == 0) ? 0 : 1;
}

WORD mygetcwd(LPSTR lpBuf, WORD cbMax) {
    if (!lpBuf || cbMax < 4) return 1;
    char cwd[PATH_MAX];
    if (!getcwd(cwd, sizeof(cwd))) return 1;
    /* Format as C:\path\... for original Win3.1 fileopen.c. */
    size_t i = 0;
    if (i + 2 < cbMax) { lpBuf[i++] = 'C'; lpBuf[i++] = ':'; }
    for (const char *p = cwd; *p && i + 1 < cbMax; ++p) {
        lpBuf[i++] = (*p == '/') ? '\\' : *p;
    }
    lpBuf[i] = '\0';
    return 0;
}

int myatoi(LPSTR s) { return s ? atoi(s) : 0; }

/* DOS FindFirst/FindNext DTA layout matching privcomd.h tagDOSDTA. */
static BYTE *g_dta = NULL;
static DIR  *g_find_dir = NULL;
static char  g_find_dir_path[PATH_MAX];
static char  g_find_pat[256];
static WORD  g_find_attr = 0;
static WORD  g_last_err = 0;

void MySetDTAAddress(BYTE *lpDta) { g_dta = lpDta; }
void ResetDTAAddress(void) {}

static int find_fill_next(void) {
    if (!g_find_dir || !g_dta) return 18; /* ERROR_NO_MORE_FILES */
    struct dirent *de;
    while ((de = readdir(g_find_dir)) != NULL) {
        if (strcmp(de->d_name, ".") == 0) continue;
        if (strcmp(de->d_name, "..") == 0 && strcmp(g_find_dir_path, "/") == 0) continue;
        if (fnmatch(g_find_pat, de->d_name, FNM_CASEFOLD) != 0) continue;
        char full[PATH_MAX];
        if (strcmp(g_find_dir_path, "/") == 0) snprintf(full, sizeof(full), "/%s", de->d_name);
        else snprintf(full, sizeof(full), "%s/%s", g_find_dir_path, de->d_name);
        struct stat st;
        if (stat(full, &st) != 0) continue;
        BYTE attr = 0;
        if (S_ISDIR(st.st_mode)) attr |= 0x10;
        if (!(st.st_mode & S_IWUSR)) attr |= 0x01;
        /* DOS semantics: mskDirectory includes dirs (and files unless exclusive). */
        if (S_ISDIR(st.st_mode) && !(g_find_attr & 0x10)) continue;
        if (!S_ISDIR(st.st_mode) && (g_find_attr & 0x10) && (g_find_attr & 0x8000)) continue;
        /* Write DOSDTA fields (offsets match privcomd.h with natural alignment):
         * Reserved[21] (0), Attrib (21), Time (22), Date (24), Length (28), szName[13] (32).
         * Wait: commdlg.h has natural alignment removed, check offsetof in fileopen! */
        memset(g_dta, 0, 48);
        g_dta[21] = attr;
        /* szName starts right after DWORD Length at byte 32 (4-byte aligned) OR 30 (packed).
         * Use the real tagDOSDTA layout from privcomd.h via direct include? No, privcomd.h
         * defines DOSDTA without pack(1) once commdlg.h.patch drops pack(1). */
        DWORD sz = S_ISREG(st.st_mode) ? (DWORD)st.st_size : 0;
        memcpy(g_dta + 28, &sz, 4);
        /* Match commdlg fileopen.c: pass name cleanly (fileopen expects szName at offset 32). */
        snprintf((char *)(g_dta + 32), 256, "%s", de->d_name);
        g_last_err = 0;
        return 0;
    }
    g_last_err = 18;
    return 18;
}

WORD FindFirst4E(LPSTR lpSpec, WORD wAttr) {
    if (g_find_dir) { closedir(g_find_dir); g_find_dir = NULL; }
    char pbuf[PATH_MAX];
    dos_to_posix(lpSpec ? lpSpec : "*.*", pbuf, sizeof(pbuf));
    char *slash = strrchr(pbuf, '/');
    if (slash) {
        size_t dl = (size_t)(slash - pbuf);
        if (dl == 0) strcpy(g_find_dir_path, "/");
        else {
            if (dl >= sizeof(g_find_dir_path)) dl = sizeof(g_find_dir_path) - 1;
            memcpy(g_find_dir_path, pbuf, dl);
            g_find_dir_path[dl] = '\0';
        }
        snprintf(g_find_pat, sizeof(g_find_pat), "%s", slash + 1);
    } else {
        if (!getcwd(g_find_dir_path, sizeof(g_find_dir_path))) strcpy(g_find_dir_path, ".");
        snprintf(g_find_pat, sizeof(g_find_pat), "%s", pbuf);
    }
    if (!g_find_pat[0] || strcmp(g_find_pat, "*.*") == 0) strcpy(g_find_pat, "*");
    g_find_attr = wAttr;
    g_find_dir = opendir(g_find_dir_path);
    if (!g_find_dir) { g_last_err = 3; return 3; }
    return (WORD)find_fill_next();
}

WORD FindNext4F(void) { return (WORD)find_fill_next(); }

WORD GetVolumeLabel(WORD wDrive, LPSTR lpBuf) {
    (void)wDrive;
    if (lpBuf) strcpy(lpBuf, "LINUX");
    return 0;
}

WORD GetFileAttributes(LPSTR lpPath) {
    if (!lpPath) return 0xFFFF;
    char pbuf[PATH_MAX];
    dos_to_posix(lpPath, pbuf, sizeof(pbuf));
    struct stat st;
    if (stat(pbuf, &st) != 0) { g_last_err = 2; return 0xFFFF; }
    WORD attr = 0;
    if (S_ISDIR(st.st_mode)) attr |= 0x10;
    if (!(st.st_mode & S_IWUSR)) attr |= 0x01;
    return attr;
}

WORD GetExtendedErr(void) { return g_last_err; }

WORD CreateTempFile(LPSTR lpDir) {
    char pbuf[PATH_MAX];
    dos_to_posix(lpDir ? lpDir : "/tmp", pbuf, sizeof(pbuf));
    char tmpl[PATH_MAX];
    snprintf(tmpl, sizeof(tmpl), "%s/.wynXXXXXX", pbuf);
    int fd = mkstemp(tmpl);
    if (fd < 0) { g_last_err = (WORD)errno; return 0xFFFF; }
    close(fd);
    unlink(tmpl);
    return 0;
}

WORD WNetGetConnection(LPSTR lpLocal, LPSTR lpRemote, WORD *pcbBuf) {
    (void)lpLocal;
    if (lpRemote && pcbBuf && *pcbBuf > 0) lpRemote[0] = '\0';
    return 2250; /* WN_NOT_CONNECTED */
}
