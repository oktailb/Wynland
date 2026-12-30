#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "shellapi.h"
#include "wyn_internal.h"

/* ---- Atoms ---- */
static char g_atoms[64][128];
static int  g_atom_used[64];

ATOM GlobalFindAtom(LPCSTR lpString) {
    if (!lpString) return 0;
    for (int i = 0; i < 64; ++i) {
        if (g_atom_used[i] && strcasecmp(g_atoms[i], lpString) == 0) {
            return (ATOM)(0xC000 + i);
        }
    }
    return 0;
}

ATOM GlobalAddAtom(LPCSTR lpString) {
    if (!lpString) return 0;
    ATOM existing = GlobalFindAtom(lpString);
    if (existing) return existing;
    for (int i = 0; i < 64; ++i) {
        if (!g_atom_used[i]) {
            g_atom_used[i] = 1;
            snprintf(g_atoms[i], sizeof(g_atoms[i]), "%s", lpString);
            return (ATOM)(0xC000 + i);
        }
    }
    return 0;
}

ATOM GlobalDeleteAtom(ATOM nAtom) {
    int idx = (int)nAtom - 0xC000;
    if (idx >= 0 && idx < 64) g_atom_used[idx] = 0;
    return 0;
}

UINT GlobalGetAtomName(ATOM nAtom, LPSTR lpBuffer, int nSize) {
    int idx = (int)nAtom - 0xC000;
    if (!lpBuffer || nSize <= 0 || idx < 0 || idx >= 64 || !g_atom_used[idx]) return 0;
    return (UINT)snprintf(lpBuffer, (size_t)nSize, "%s", g_atoms[idx]);
}

/* ---- Shell execution (real fork/exec inheriting WAYLAND_DISPLAY / DISPLAY) ---- */
static void launch_command_line(const char *cmd) {
    if (!cmd || !cmd[0]) return;
    if (fork() == 0) {
        setsid();
        /* Prefer sibling binary in same directory as running Wynland app (e.g. build/bin/). */
        char exe_copy[512];
        const char *self = wyn_get_app_exe_path();
        if (self && self[0]) {
            snprintf(exe_copy, sizeof(exe_copy), "%s", self);
            char *sl = strrchr(exe_copy, '/');
            if (sl) {
                *sl = '\0';
                char base[256];
                snprintf(base, sizeof(base), "%s", cmd);
                char *sp = strchr(base, ' ');
                if (sp) *sp = '\0';
                size_t bl = strlen(base);
                if (bl > 4 && strcasecmp(base + bl - 4, ".exe") == 0) base[bl - 4] = '\0';
                char cand[1024];
                snprintf(cand, sizeof(cand), "%s/%s", exe_copy, base);
                if (access(cand, X_OK) == 0) {
                    if (!getenv("SDL_VIDEODRIVER")) setenv("SDL_VIDEODRIVER", "wayland", 1);
                    execl(cand, cand, (char *)NULL);
                }
            }
        }
        if (!getenv("QT_WAYLAND_DISABLE_WINDOWDECORATION")) {
            setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);
        }
        if (!getenv("GTK_CSD")) {
            setenv("GTK_CSD", "0", 1);
        }
        execl("/bin/sh", "/bin/sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
}

UINT WinExec(LPCSTR lpCmdLine, UINT uCmdShow) {
    (void)uCmdShow;
    if (!lpCmdLine || !lpCmdLine[0]) return 0;
    launch_command_line(lpCmdLine);
    return 32; /* > 31 indicates success in Win16 */
}

HINSTANCE ShellExecute(HWND hwnd, LPCSTR lpOperation, LPCSTR lpFile,
                       LPCSTR lpParameters, LPCSTR lpDirectory, int nShowCmd) {
    (void)hwnd; (void)lpOperation; (void)lpDirectory; (void)nShowCmd;
    if (!lpFile || !lpFile[0]) return 2;
    char cmd[1024];
    if (lpParameters && lpParameters[0]) {
        snprintf(cmd, sizeof(cmd), "%s %s", lpFile, lpParameters);
    } else {
        snprintf(cmd, sizeof(cmd), "%s", lpFile);
    }
    launch_command_line(cmd);
    return 33;
}

BOOL ExitWindows(DWORD dwReserved, UINT Code) {
    (void)dwReserved; (void)Code;
    wyn_remote_quit();
    PostQuitMessage(0);
    return TRUE;
}

/* ---- Directories & system info ---- */
UINT GetWindowsDirectory(LPSTR lpBuffer, UINT uSize) {
    if (!lpBuffer || uSize == 0) return 0;
    const char *home = getenv("HOME");
    char dir[512];
    snprintf(dir, sizeof(dir), "%s/.config/wynland", home ? home : "/tmp");
    mkdir(dir, 0755);
    int n = snprintf(lpBuffer, (size_t)uSize, "%s", dir);
    return (n < 0) ? 0 : (UINT)n;
}

UINT GetSystemDirectory(LPSTR lpBuffer, UINT uSize) {
    return GetWindowsDirectory(lpBuffer, uSize);
}

UINT GetDriveType(int nDrive) { return (nDrive == 2) ? DRIVE_FIXED : 0; }
DWORD GetFreeSpace(UINT wFlags) { (void)wFlags; return 64U * 1024U * 1024U; }
int GetNumTasks(void) { return 1; }
UINT SetErrorMode(UINT uMode) { (void)uMode; return 0; }
BOOL RegisterShellHook(HWND hwnd, BOOL fInstall) { (void)hwnd; (void)fInstall; return TRUE; }
__attribute__((weak)) HINSTANCE LoadLibrary(LPCSTR lpLibFileName) { (void)lpLibFileName; return 0; }
__attribute__((weak)) void FreeLibrary(HINSTANCE hLibModule) { (void)hLibModule; }
BOOL IsROMModule(LPCSTR lpName, BOOL fFile) { (void)lpName; (void)fFile; return FALSE; }
DWORD DoEnvironmentSubst(LPSTR szString, UINT cbString) {
    (void)cbString;
    if (!szString) return 0;
    return MAKELONG((WORD)strlen(szString), 1);
}
HINSTANCE FindExecutable(LPCSTR lpFile, LPCSTR lpDir, LPSTR lpResult) {
    (void)lpDir;
    if (lpResult && lpFile) strcpy(lpResult, lpFile);
    return 33;
}
BOOL SystemParametersInfo(UINT uiAction, UINT uiParam, void *pvParam, UINT fWinIni) {
    static int s_beep = 1, s_grid = 0, s_border = 3, s_fast = 1, s_kbd_speed = 31, s_kbd_delay = 1;
    static int s_mouse[3] = { 6, 10, 1 };
    static int s_ss_timeout = 300, s_ss_active = 0;
    static int s_wrap = 1, s_hsp = 75, s_vsp = 75;
    (void)fWinIni;
    switch (uiAction) {
        case SPI_GETBORDER: if (pvParam) *(int *)pvParam = s_border; return TRUE;
        case SPI_SETBORDER: s_border = (int)uiParam; return TRUE;
        case SPI_GETICONTITLEWRAP: if (pvParam) *(int *)pvParam = s_wrap; return TRUE;
        case SPI_SETICONTITLEWRAP: s_wrap = (int)uiParam; return TRUE;
        case SPI_ICONHORIZONTALSPACING:
            if (pvParam) *(int *)pvParam = s_hsp;
            else if (uiParam > 0) s_hsp = (int)uiParam;
            return TRUE;
        case SPI_ICONVERTICALSPACING:
            if (pvParam) *(int *)pvParam = s_vsp;
            else if (uiParam > 0) s_vsp = (int)uiParam;
            return TRUE;
        case SPI_GETBEEP: if (pvParam) *(int *)pvParam = s_beep; return TRUE;
        case SPI_SETBEEP: s_beep = (int)uiParam; return TRUE;
        case SPI_GETGRIDGRANULARITY: if (pvParam) *(int *)pvParam = s_grid; return TRUE;
        case SPI_SETGRIDGRANULARITY: s_grid = (int)uiParam; return TRUE;
        case SPI_GETFASTTASKSWITCH: if (pvParam) *(int *)pvParam = s_fast; return TRUE;
        case SPI_SETFASTTASKSWITCH: s_fast = (int)uiParam; return TRUE;
        case SPI_GETKEYBOARDSPEED: if (pvParam) *(int *)pvParam = s_kbd_speed; return TRUE;
        case SPI_SETKEYBOARDSPEED: s_kbd_speed = (int)uiParam; return TRUE;
        case SPI_GETKEYBOARDDELAY: if (pvParam) *(int *)pvParam = s_kbd_delay; return TRUE;
        case SPI_SETKEYBOARDDELAY: s_kbd_delay = (int)uiParam; return TRUE;
        case SPI_GETMOUSE:
            if (pvParam) memcpy(pvParam, s_mouse, sizeof(s_mouse));
            return TRUE;
        case SPI_SETMOUSE:
            if (pvParam) memcpy(s_mouse, pvParam, sizeof(s_mouse));
            return TRUE;
        case SPI_GETSCREENSAVETIMEOUT: if (pvParam) *(int *)pvParam = s_ss_timeout; return TRUE;
        case SPI_SETSCREENSAVETIMEOUT: s_ss_timeout = (int)uiParam; return TRUE;
        case SPI_GETSCREENSAVEACTIVE: if (pvParam) *(int *)pvParam = s_ss_active; return TRUE;
        case SPI_SETSCREENSAVEACTIVE: s_ss_active = (int)uiParam; return TRUE;
        case SPI_SETDESKWALLPAPER: {
            const char *wp = pvParam ? (const char *)pvParam : "";
            char ini[512];
            const char *home = getenv("HOME");
            int tile = 1;
            if (home) {
                snprintf(ini, sizeof(ini), "%s/.config/wynland/win.ini", home);
                tile = GetPrivateProfileInt("Desktop", "TileWallpaper", 1, ini);
                WritePrivateProfileString("Desktop", "Wallpaper", wp, ini);
            }
            if (wyn_ipc_available()) {
                char cmd[1024], rep[64];
                snprintf(cmd, sizeof(cmd), "WALLPAPER %s %s", wp[0] ? wp : "(none)", tile ? "tile" : "center");
                wyn_ipc_send_cmd(cmd, rep, sizeof(rep));
            }
            return TRUE;
        }
        case SPI_GETICONTITLELOGFONT:
            if (pvParam && uiParam >= sizeof(LOGFONT)) {
                LOGFONT *lf = (LOGFONT *)pvParam;
                memset(lf, 0, sizeof(*lf));
                lf->lfHeight = -11;
                lf->lfWeight = FW_NORMAL;
                strcpy(lf->lfFaceName, "Helv");
                return TRUE;
            }
            return FALSE;
        default:
            return FALSE;
    }
}

/* ---- Icon & drag helpers ---- */
HICON ExtractIcon(HINSTANCE hInst, LPCSTR lpszExeFileName, UINT nIconIndex) {
    (void)hInst; (void)nIconIndex;
    if (lpszExeFileName && lpszExeFileName[0]) {
        FILE *fp = fopen(lpszExeFileName, "rb");
        if (fp) {
            fseek(fp, 0, SEEK_END);
            long sz = ftell(fp);
            fseek(fp, 0, SEEK_SET);
            if (sz > 22 && sz < 256 * 1024) {
                uint8_t *buf = malloc((size_t)sz);
                if (buf && fread(buf, 1, (size_t)sz, fp) == (size_t)sz) {
                    int w = 0, h = 0;
                    cairo_surface_t *s = wyn_decode_ico_to_surface(buf, (size_t)sz, 32, &w, &h);
                    free(buf);
                    fclose(fp);
                    if (s) {
                        WynIconObj *ic = calloc(1, sizeof(*ic));
                        ic->surface = s;
                        ic->width = w;
                        ic->height = h;
                        return wyn_handle_alloc(WYN_OBJ_ICON, ic);
                    }
                } else {
                    free(buf);
                }
            }
            fclose(fp);
        }
    }
    return LoadIcon(hInst, MAKEINTRESOURCE(1));
}

HICON ExtractAssociatedIcon(HINSTANCE hInst, LPSTR lpIconPath, LPWORD lpiIcon) {
    (void)lpiIcon;
    return ExtractIcon(hInst, lpIconPath, 0);
}

HGLOBAL InternalExtractIcon(HINSTANCE hInst, LPCSTR lpszFile, UINT nIconIndex, UINT nIcons) {
    (void)hInst; (void)lpszFile; (void)nIconIndex; (void)nIcons;
    return 0;
}

HICON CopyIcon(HINSTANCE hInst, HICON hIcon) { (void)hInst; return hIcon; }
BOOL DestroyIcon(HICON hIcon) { (void)hIcon; return TRUE; }
DWORD DumpIcon(LPSTR lpstr, WORD *pw, void *lp1, void *lp2) { (void)lpstr; (void)pw; (void)lp1; (void)lp2; return 0; }
void *GetInternalIconHeader(LPSTR lp, DWORD dw) { (void)lp; (void)dw; return NULL; }
DWORD DragObject(HWND hwndParent, HWND hwndFrom, WORD wFmt, DWORD dwData, HCURSOR hcur) {
    (void)hwndParent; (void)hwndFrom; (void)wFmt; (void)dwData; (void)hcur;
    return 0;
}
BOOL DragQueryPoint(HANDLE hDrop, LPPOINT lppt) { (void)hDrop; (void)lppt; return FALSE; }

/* ---- Rect / Region / Caret / Draw stubs ---- */
BOOL IsRectEmpty(const RECT *lprc) {
    return (!lprc || lprc->right <= lprc->left || lprc->bottom <= lprc->top) ? TRUE : FALSE;
}

BOOL SetRectEmpty(LPRECT lprc) {
    if (!lprc) return FALSE;
    lprc->left = lprc->top = lprc->right = lprc->bottom = 0;
    return TRUE;
}

BOOL UnionRect(LPRECT lprcDst, const RECT *lprcSrc1, const RECT *lprcSrc2) {
    if (!lprcDst || !lprcSrc1 || !lprcSrc2) return FALSE;
    if (IsRectEmpty(lprcSrc1)) { *lprcDst = *lprcSrc2; return !IsRectEmpty(lprcDst); }
    if (IsRectEmpty(lprcSrc2)) { *lprcDst = *lprcSrc1; return !IsRectEmpty(lprcDst); }
    lprcDst->left   = lprcSrc1->left   < lprcSrc2->left   ? lprcSrc1->left   : lprcSrc2->left;
    lprcDst->top    = lprcSrc1->top    < lprcSrc2->top    ? lprcSrc1->top    : lprcSrc2->top;
    lprcDst->right  = lprcSrc1->right  > lprcSrc2->right  ? lprcSrc1->right  : lprcSrc2->right;
    lprcDst->bottom = lprcSrc1->bottom > lprcSrc2->bottom ? lprcSrc1->bottom : lprcSrc2->bottom;
    return TRUE;
}

HANDLE CreateRectRgn(int x1, int y1, int x2, int y2) { (void)x1; (void)y1; (void)x2; (void)y2; return 1; }
void SetRectRgn(HANDLE hrgn, int x1, int y1, int x2, int y2) { (void)hrgn; (void)x1; (void)y1; (void)x2; (void)y2; }
int  CombineRgn(HANDLE dst, HANDLE s1, HANDLE s2, int mode) { (void)dst; (void)s1; (void)s2; (void)mode; return 2; }
void InvalidateRgn(HWND hwnd, HANDLE hrgn, BOOL bErase) { (void)hrgn; InvalidateRect(hwnd, NULL, bErase); }

void CreateCaret(HWND hwnd, HBITMAP hbmp, int w, int h) { (void)hwnd; (void)hbmp; (void)w; (void)h; }
void DestroyCaret(void) {}
void ShowCaret(HWND hwnd) { (void)hwnd; }
void HideCaret(HWND hwnd) { (void)hwnd; }
void SetCaretPos(int x, int y) { (void)x; (void)y; }

void DrawFocusRect(HDC hdc, const RECT *lprc) {
    if (!lprc) return;
    HBRUSH hbr = GetStockObject(GRAY_BRUSH);
    FrameRect(hdc, lprc, hbr);
}

BOOL GrayString(HDC hdc, HBRUSH hbr, FARPROC lpFunc, LPARAM lpData, int nCount,
                int X, int Y, int nWidth, int nHeight) {
    (void)hbr; (void)lpFunc; (void)nWidth; (void)nHeight;
    if (!lpData) return FALSE;
    const char *s = (const char *)(uintptr_t)lpData;
    TextOut(hdc, X, Y, s, nCount > 0 ? nCount : (int)strlen(s));
    return TRUE;
}

/* ---- Misc Win16 User / Kernel / MDI shims ---- */
UINT AnsiUpperBuff(LPSTR lpsz, UINT cchLength) {
    if (!lpsz) return 0;
    for (UINT i = 0; i < cchLength; ++i) lpsz[i] = (char)toupper((unsigned char)lpsz[i]);
    return cchLength;
}
BOOL IsCharAlpha(char ch) { return isalpha((unsigned char)ch) ? TRUE : FALSE; }
BOOL IsCharAlphaNumeric(char ch) { return isalnum((unsigned char)ch) ? TRUE : FALSE; }
LPSTR StrChr(LPSTR lpStart, WORD wMatch) { return lpStart ? strchr(lpStart, (int)wMatch) : NULL; }
LPSTR MAKELP(WORD sel, WORD off) {
    BYTE *base = (BYTE *)GlobalLock((HGLOBAL)sel);
    return base ? (LPSTR)(base + off) : NULL;
}
HGLOBAL GlobalDiscard(HGLOBAL hMem) { (void)hMem; return 0; }
extern HWND wyn_get_active_window(void);
HWND GetActiveWindow(void) { return wyn_get_active_window(); }
WORD GetClassWord(HWND hWnd, int nIndex) { (void)hWnd; (void)nIndex; return 0; }
WORD SetClassWord(HWND hWnd, int nIndex, WORD wNewWord) { (void)hWnd; (void)nIndex; (void)wNewWord; return 0; }
BOOL GetWindowPlacement(HWND hWnd, LPWINDOWPLACEMENT lpwndpl) {
    if (!lpwndpl) return FALSE;
    memset(lpwndpl, 0, sizeof(*lpwndpl));
    lpwndpl->length = sizeof(*lpwndpl);
    GetWindowRect(hWnd, &lpwndpl->rcNormalPosition);
    lpwndpl->showCmd = SW_SHOWNORMAL;
    return TRUE;
}
BOOL SetWindowPlacement(HWND hWnd, const WINDOWPLACEMENT *lpwndpl) {
    if (!lpwndpl) return FALSE;
    const RECT *r = &lpwndpl->rcNormalPosition;
    MoveWindow(hWnd, r->left, r->top, r->right - r->left, r->bottom - r->top, TRUE);
    if (lpwndpl->showCmd) ShowWindow(hWnd, (int)lpwndpl->showCmd);
    return TRUE;
}
int GetKeyNameText(LONG lParam, LPSTR lpString, int nSize) {
    (void)lParam;
    if (lpString && nSize > 0) lpString[0] = '\0';
    return 0;
}
UINT MapVirtualKey(UINT uCode, UINT uMapType) { (void)uMapType; return uCode; }
HWND SetSysModalWindow(HWND hWnd) { (void)hWnd; return 0; }
FARPROC SetWindowsHook(int nFilterType, FARPROC lpfnFilterProc) { (void)nFilterType; (void)lpfnFilterProc; return NULL; }
BOOL UnhookWindowsHook(int nCode, FARPROC lpfnFilterProc) { (void)nCode; (void)lpfnFilterProc; return TRUE; }
void GetCursorPos(LPPOINT lpPoint) {
    if (lpPoint) { lpPoint->x = 0; lpPoint->y = 0; }
}
void SetCursorPos(int X, int Y) { (void)X; (void)Y; }
DWORD GetMessagePos(void) { return 0; }
DWORD DefHookProc(int nCode, WPARAM wParam, LPARAM lParam, FARPROC *lpfnNextHook) {
    (void)nCode; (void)wParam; (void)lParam; (void)lpfnNextHook;
    return 0;
}
LRESULT DefFrameProc(HWND hwnd, HWND hwndMDIClient, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == WM_SIZE && hwndMDIClient) {
        RECT rc;
        GetClientRect(hwnd, &rc);
        MoveWindow(hwndMDIClient, 0, 0, rc.right, rc.bottom, TRUE);
        return 0;
    }
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}
LRESULT DefMDIChildProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}
BOOL TranslateMDISysAccel(HWND hwndClient, LPMSG lpMsg) {
    (void)hwndClient; (void)lpMsg;
    return FALSE;
}
