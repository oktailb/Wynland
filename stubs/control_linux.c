/*
 * stubs/control_linux.c - Minimal Win16 compat & Linux system hooks for the
 * real compiled Windows 3.1 Control Panel (cpl + lb + control applets).
 *
 * Linux hooks:
 *   - doscall() 0x2A/0x2C/0x2B/0x2D -> localtime() / timedatectl
 *   - FontDlg()                     -> fc-list (Fontconfig)
 *   - PrinterDlg()                  -> lpstat -p (CUPS)
 *   - WNet* / Network               -> nmcli (NetworkManager)
 *   - Sound beep / volume           -> wpctl (PipeWire)
 *   - Desktop wallpaper             -> handled in libwyn31 SPI_SETDESKWALLPAPER -> wynland IPC
 */
#define _POSIX_C_SOURCE 200809L
#define _GNU_SOURCE

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "windows.h"

/* Real Win3.1 main.cpl and sonic snd.cpl entry points */
extern LRESULT CplApplet(HWND hWnd, UINT Msg, LPARAM lParam1, LPARAM lParam2);
extern BOOL snd_LibMain(HINSTANCE hLibrary, UINT uHeapSize, LPCSTR lszCmdLine);
extern LRESULT snd_CPlApplet(HWND hwnd, UINT uMessage, LPARAM lParam1, LPARAM lParam2);
static int g_snd_inited = 0;

/* Globals expected by control applets */
HANDLE hAutoInstall = 0;
BOOL   fDoUpgrade = FALSE;
HWND   hwndTimeout = 0;
int    nDisk = 0;
char   szDirOfSrc[260] = "";
char   szDrv[32] = "";
char   szYes[8] = "Yes";
char   szNo[8] = "No";
char   szCONTROLINF[32] = "control.inf";

/* DOS register globals used by original cpdate.c */
BYTE dosah = 0, dosAH = 0, dosAL = 0;
BYTE dosch = 0, dosCH = 0, doscl = 0, dosCL = 0;
BYTE dosdh = 0, dosDH = 0, dosdl = 0, dosDL = 0;
int  doscx = 0, dosCX = 0;

static void *g_cur_dta = NULL;

static void run_cmd_to_listbox(HWND lb, const char *cmd, int max_items) {
    if (!lb || !cmd) return;
    FILE *fp = popen(cmd, "r");
    if (!fp) return;
    char line[256];
    int n = 0;
    while (n < max_items && fgets(line, sizeof(line), fp)) {
        size_t l = strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
        if (line[0]) {
            SendMessage(lb, LB_ADDSTRING, 0, (LPARAM)(uintptr_t)line);
            n++;
        }
    }
    pclose(fp);
}

/* ---- LoadLibrary / GetProcAddress bridge for built-in MAIN.CPL ---- */
HINSTANCE LoadLibrary(LPCSTR lpLibFileName) {
    if (!lpLibFileName) return 0;
    const char *base = strrchr(lpLibFileName, '\\');
    if (!base) base = strrchr(lpLibFileName, '/');
    base = base ? base + 1 : lpLibFileName;
    if (strcasecmp(base, "MAIN.CPL") == 0) {
        return 33;
    }
    if (strcasecmp(base, "SND.CPL") == 0) {
        if (!g_snd_inited) {
            g_snd_inited = 1;
            snd_LibMain(34, 0, "");
        }
        return 34;
    }
    return 0;
}

void FreeLibrary(HINSTANCE hLibModule) {
    (void)hLibModule;
}

FARPROC GetProcAddress(HMODULE hModule, LPCSTR lpProcName) {
    if (hModule == 33 && lpProcName &&
        (strcasecmp(lpProcName, "CPlApplet") == 0 || strcasecmp(lpProcName, "CplApplet") == 0)) {
        return (FARPROC)(void *)CplApplet;
    }
    if (hModule == 34 && lpProcName &&
        (strcasecmp(lpProcName, "CPlApplet") == 0 || strcasecmp(lpProcName, "CplApplet") == 0)) {
        return (FARPROC)(void *)snd_CPlApplet;
    }
    return NULL;
}

int DosCwd(LPSTR lszDir) {
    if (!lszDir) return -1;
    return getcwd(lszDir, 128) ? 0 : -1;
}

int DosChDir(LPCSTR lszDir) {
    if (!lszDir || !lszDir[0]) return -1;
    return chdir(lszDir);
}

HANDLE GetNextDriver(HANDLE hdrv, DWORD dwFlags) { (void)hdrv; (void)dwFlags; return 0; }
HMODULE GetDriverModuleHandle(HANDLE hdrv) { (void)hdrv; return 0; }

/* ---- Real DOS date/time hook -> POSIX localtime() / timedatectl ---- */
void doscall(void) {
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    int ah = dosah ? dosah : dosAH;
    if (ah == 0x2A && lt) {
        doscx = dosCX = (WORD)(lt->tm_year + 1900);
        dosdh = dosDH = (BYTE)(lt->tm_mon + 1);
        dosdl = dosDL = (BYTE)lt->tm_mday;
        dosAL = (BYTE)lt->tm_wday;
    } else if (ah == 0x2C && lt) {
        dosch = dosCH = (BYTE)lt->tm_hour;
        doscl = dosCL = (BYTE)lt->tm_min;
        dosdh = dosDH = (BYTE)lt->tm_sec;
        dosdl = dosDL = 0;
    } else if (ah == 0x2B) {
        int y = doscx ? doscx : dosCX;
        int m = dosdh ? dosdh : dosDH;
        int d = dosdl ? dosdl : dosDL;
        if (y >= 1970 && m >= 1 && m <= 12 && d >= 1 && d <= 31 && lt) {
            char cmd[128];
            snprintf(cmd, sizeof(cmd),
                     "timedatectl set-time '%04d-%02d-%02d %02d:%02d:%02d' 2>/dev/null || true",
                     y, m, d, lt->tm_hour, lt->tm_min, lt->tm_sec);
            (void)system(cmd);
        }
        dosAL = 0;
    } else if (ah == 0x2D) {
        int H = dosch ? dosch : dosCH;
        int M = doscl ? doscl : dosCL;
        int S = dosdh ? dosdh : dosDH;
        if (H <= 23 && M <= 59 && S <= 59 && lt) {
            char cmd[128];
            snprintf(cmd, sizeof(cmd),
                     "timedatectl set-time '%04d-%02d-%02d %02d:%02d:%02d' 2>/dev/null || true",
                     lt->tm_year + 1900, lt->tm_mon + 1, lt->tm_mday, H, M, S);
            (void)system(cmd);
        }
        dosAL = 0;
    }
    dosah = dosAH = 0;
}

void DosSetDTAAddress(LPVOID dta) { g_cur_dta = dta; }
LPVOID DosGetDTAAddress(void) { return g_cur_dta; }
int DosFindFirst(LPVOID fcb, LPCSTR spec, WORD attr) { (void)fcb; (void)spec; (void)attr; return 0; }
int DosFindNext(LPVOID fcb) { (void)fcb; return 0; }

/* ---- Linux-backed Fonts dialog (uses original DLG_FONT template + fc-list) ---- */
BOOL CALLBACK FontDlg(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam) {
    (void)lParam;
    if (wMsg == WM_INITDIALOG) {
        HWND lb = GetDlgItem(hDlg, 100); /* ID_LISTBOX / LBOX_INSTALLED */
        if (!lb) lb = GetDlgItem(hDlg, 101);
        if (!lb) {
            /* Populate first listbox child found in DLG_FONT */
            for (HWND c = GetWindow(hDlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
                char cls[32] = "";
                GetClassName(c, cls, sizeof(cls));
                if (strcasecmp(cls, "listbox") == 0) { lb = c; break; }
            }
        }
        if (lb) {
            run_cmd_to_listbox(lb, "fc-list : family 2>/dev/null | sort -u", 128);
            SendMessage(lb, LB_SETCURSEL, 0, 0);
        }
        return TRUE;
    }
    if (wMsg == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)) {
        EndDialog(hDlg, LOWORD(wParam) == IDOK);
        return TRUE;
    }
    return FALSE;
}

/* ---- Linux-backed Printers dialog (uses original DLG_PRINTER template + lpstat) ---- */
BOOL CALLBACK PrinterDlg(HWND hDlg, UINT wMsg, WPARAM wParam, LPARAM lParam) {
    (void)lParam;
    if (wMsg == WM_INITDIALOG) {
        HWND lb = 0;
        for (HWND c = GetWindow(hDlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) {
            char cls[32] = "";
            GetClassName(c, cls, sizeof(cls));
            if (strcasecmp(cls, "listbox") == 0) { lb = c; break; }
        }
        if (lb) {
            run_cmd_to_listbox(lb, "lpstat -p 2>/dev/null || echo 'No CUPS printers configured'", 64);
            SendMessage(lb, LB_SETCURSEL, 0, 0);
        }
        return TRUE;
    }
    if (wMsg == WM_COMMAND && (LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)) {
        EndDialog(hDlg, LOWORD(wParam) == IDOK);
        return TRUE;
    }
    return FALSE;
}

/* ---- NetworkManager hooks (WNet* -> nmcli) ---- */
WORD WNetGetCaps(WORD nIndex) {
    if (nIndex == 2 /* WNNC_NET_TYPE */) return 0x0001;
    if (nIndex == 13 /* WNNC_DIALOG */) return 0x0001;
    return 0;
}

WORD WNetGetConnection(LPCSTR lpszLocalName, LPSTR lpszRemoteName, LPWORD lpcbRemoteName) {
    (void)lpszLocalName;
    if (!lpszRemoteName || !lpcbRemoteName) return 1;
    FILE *fp = popen("nmcli -t -f DEVICE,CONNECTION dev status 2>/dev/null | head -n 1", "r");
    if (!fp) return 1;
    char buf[128] = "";
    if (!fgets(buf, sizeof(buf), fp)) { pclose(fp); return 1; }
    pclose(fp);
    size_t l = strlen(buf);
    while (l > 0 && (buf[l - 1] == '\n' || buf[l - 1] == '\r')) buf[--l] = '\0';
    snprintf(lpszRemoteName, *lpcbRemoteName, "%s", buf);
    return 0;
}

WORD WNetAddConnection(LPCSTR net, LPCSTR pass, LPCSTR local) { (void)net; (void)pass; (void)local; return 0; }
WORD WNetCancelConnection(LPCSTR name, BOOL force) { (void)name; (void)force; return 0; }
WORD WNetConnectionDialog(HWND hWnd, WORD wType) {
    (void)wType;
    char info[1024] = "";
    FILE *fp = popen("nmcli -t -f DEVICE,TYPE,STATE,CONNECTION dev status 2>/dev/null || echo 'NetworkManager unavailable'", "r");
    if (fp) {
        size_t n = fread(info, 1, sizeof(info) - 1, fp);
        info[n] = '\0';
        pclose(fp);
    }
    MessageBox(hWnd, info[0] ? info : "No network devices", "Network Connections (nmcli)", MB_OK | MB_ICONINFORMATION);
    return 0;
}
WORD WNetBrowseDialog(HWND hWnd, WORD wType, LPSTR buf) { (void)hWnd; (void)wType; (void)buf; return 0; }
WORD WNetDeviceMode(HWND hWnd) { (void)hWnd; return 0; }
WORD WNetGetError(LPWORD nErr) { if (nErr) *nErr = 0; return 0; }
WORD WNetGetErrorText(WORD nErr, LPSTR buf, LPWORD cb) {
    (void)nErr;
    if (buf && cb && *cb > 0) buf[0] = '\0';
    return 0;
}

/* ---- Minimal Win16 UI / string / setup helpers required by control applets ---- */
/* CallWindowProc, DialogBoxParam, and wvsprintf are provided by libwyn31. */

UINT LocalSize(HLOCAL hMem) {
    (void)hMem;
    return 4096;
}

LPSTR BackslashTerm(LPSTR p) {
    if (!p) return p;
    size_t l = strlen(p);
    if (l > 0 && p[l - 1] != '/' && p[l - 1] != '\\') {
        p[l] = '/';
        p[l + 1] = '\0';
    }
    return p;
}

LPSTR ChangeFilePart(LPSTR path, LPCSTR name) {
    if (!path || !name) return path;
    char *s = strrchr(path, '/');
    char *b = strrchr(path, '\\');
    if (b && (!s || b > s)) s = b;
    if (s) strcpy(s + 1, name);
    else strcpy(path, name);
    return path;
}

LPSTR StrCpyN(LPSTR dst, LPCSTR src, int n) {
    if (!dst || !src || n <= 0) return dst;
    strncpy(dst, src, (size_t)n - 1);
    dst[n - 1] = '\0';
    return dst;
}

LPSTR StrRChr(LPCSTR s, LPCSTR end, char ch) {
    if (!s) return NULL;
    size_t len = end ? (size_t)(end - s) : strlen(s);
    for (size_t i = len; i > 0; --i) {
        if (s[i - 1] == ch) return (LPSTR)(s + i - 1);
    }
    return NULL;
}

LPSTR StrStr(LPCSTR s, LPCSTR sub) { return (s && sub) ? strstr((char *)s, sub) : NULL; }
LPSTR StrStrI(LPCSTR s, LPCSTR sub) { return (s && sub) ? strcasestr((char *)s, sub) : NULL; }

/* EqualRect, ChildWindowFromPoint, ClipCursor are provided by libwyn31. */
/* CreateBitmap is provided by libwyn31 (wyn_gdi.c). */
HBRUSH CreatePatternBrush(HBITMAP hbmp) { (void)hbmp; return GetStockObject(LTGRAY_BRUSH); }
HRGN CreateRectRgnIndirect(const RECT *rc) { (void)rc; return 0; }
int ExcludeClipRect(HDC hdc, int l, int t, int r, int b) { (void)hdc; (void)l; (void)t; (void)r; (void)b; return 1; }
BOOL FillRgn(HDC hdc, HRGN rgn, HBRUSH br) { (void)hdc; (void)rgn; (void)br; return TRUE; }
BOOL PtInRegion(HRGN rgn, int x, int y) { (void)rgn; (void)x; (void)y; return FALSE; }
int SelectClipRgn(HDC hdc, HRGN rgn) { (void)hdc; (void)rgn; return 1; }
BOOL IsMinimized(HWND hWnd) { return IsIconic(hWnd); }
void SetCaretBlinkTime(UINT ms) { (void)ms; }
void SetDoubleClickTime(UINT ms) { (void)ms; }
void SetSysColors(int n, const int *elems, const COLORREF *colors) { (void)n; (void)elems; (void)colors; }
BOOL SwapMouseButton(BOOL fSwap) { (void)fSwap; return FALSE; }
LONG EscapeCommFunction(int id, int func) { (void)id; (void)func; return 0; }
BOOL SetCurrentDirectory(LPCSTR p) { return p ? (chdir(p) == 0) : FALSE; }
DWORD VerFindFile(DWORD flags, LPSTR fn, LPSTR wd, LPSTR ad, LPSTR cd, PUINT cl, LPSTR dd, PUINT dl) {
    (void)flags; (void)fn; (void)wd; (void)ad;
    if (cd && cl && *cl > 0) cd[0] = '\0';
    if (dd && dl && *dl > 0) dd[0] = '\0';
    return 0;
}
void MySetDefID(HWND hDlg, int id) { (void)hDlg; (void)id; }
int MyOpenSystemFile(LPSTR name, LPOFSTRUCT of, WORD mode) { (void)name; (void)of; (void)mode; return -1; }
int GetDiskAndFile(LPSTR path, LPSTR buf) { (void)path; if (buf) buf[0] = '\0'; return 0; }
int InstallFiles(HWND hWnd, void *list, int n) { (void)hWnd; (void)list; (void)n; return 0; }
BOOL ReadSetupInf(LPCSTR path) { (void)path; return TRUE; }
int ReadSetupInfIntoLBs(HWND hLBName, HWND hLBDBase, WORD wAddMsg, LPSTR pszSection,
                        WORD (*lpfnGetName)(LPSTR, LPSTR)) {
    (void)lpfnGetName;
    if (!pszSection || !hLBName || !hLBDBase) return 0;
    static const struct { const char *name; const char *data; } k_countries[] = {
        { "United States",  "\"United States\"!\"1!0!0!2!0!1!1!2!0!0!AM!PM!$!,!.!/!:!,!M/d/yy!dddd, MMMM dd, yyyy!enu" },
        { "France",         "\"France\"!\"33!1!3!2!1!1!0!2!8!1! ! !F! !,!/!:!;!dd/MM/yy!dddd d MMMM yyyy!fra" },
        { "United Kingdom", "\"United Kingdom\"!\"44!1!0!2!1!1!0!2!1!1! ! !\xa3!,!.!/!:!,!dd/MM/yy!dd MMMM yyyy!eng" },
        { "Germany",        "\"Germany\"!\"49!1!3!2!1!1!0!2!8!1! ! !DM!.!,!.!:!;!dd.MM.yy!dddd, d. MMMM yyyy!deu" },
        { "Japan",          "\"Japan\"!\"81!2!0!2!0!1!0!0!1!0!AM!PM!\\!,!.!/!:!,!yy/MM/dd!yyyy/MM/dd!jpn" },
    };
    static const struct { const char *name; const char *data; } k_langs[] = {
        { "English (American)", "enu" },
        { "English (International)", "eng" },
        { "French", "fra" },
        { "German", "deu" },
    };
    static const struct { const char *name; const char *data; } k_kbds[] = {
        { "US", "usadll" },
        { "French", "kbdfr.dll" },
        { "British", "kbduk.dll" },
        { "German", "kbdgr.dll" },
    };
    int count = 0;
    if (strcasecmp(pszSection, "country") == 0) {
        count = (int)(sizeof(k_countries) / sizeof(k_countries[0]));
        for (int i = 0; i < count; ++i) {
            SendMessage(hLBName, wAddMsg, (WPARAM)-1, (LPARAM)(uintptr_t)k_countries[i].name);
            SendMessage(hLBDBase, LB_INSERTSTRING, (WPARAM)-1, (LPARAM)(uintptr_t)k_countries[i].data);
        }
    } else if (strcasecmp(pszSection, "language") == 0) {
        count = (int)(sizeof(k_langs) / sizeof(k_langs[0]));
        for (int i = 0; i < count; ++i) {
            SendMessage(hLBName, wAddMsg, (WPARAM)-1, (LPARAM)(uintptr_t)k_langs[i].name);
            SendMessage(hLBDBase, LB_INSERTSTRING, (WPARAM)-1, (LPARAM)(uintptr_t)k_langs[i].data);
        }
    } else if (strncasecmp(pszSection, "keyboard", 8) == 0) {
        count = (int)(sizeof(k_kbds) / sizeof(k_kbds[0]));
        for (int i = 0; i < count; ++i) {
            SendMessage(hLBName, wAddMsg, (WPARAM)-1, (LPARAM)(uintptr_t)k_kbds[i].name);
            SendMessage(hLBDBase, LB_INSERTSTRING, (WPARAM)-1, (LPARAM)(uintptr_t)k_kbds[i].data);
        }
    }
    return count;
}
int FillFromControlIni(HWND hWnd, LPCSTR sec, int msg) { (void)hWnd; (void)sec; (void)msg; return 0; }
int FillLBWithPorts(HWND lb) {
    if (!lb) return 0;
    SendMessage(lb, LB_ADDSTRING, 0, (LPARAM)(uintptr_t)"/dev/ttyS0");
    SendMessage(lb, LB_ADDSTRING, 0, (LPARAM)(uintptr_t)"/dev/ttyUSB0");
    return 2;
}
BOOL CALLBACK ConflictDlg(HWND h, UINT m, WPARAM w, LPARAM l) { (void)h; (void)m; (void)w; (void)l; return FALSE; }
BOOL CALLBACK RestartDlg(HWND h, UINT m, WPARAM w, LPARAM l) { (void)h; (void)m; (void)w; (void)l; return FALSE; }
