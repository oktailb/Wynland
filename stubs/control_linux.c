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
extern int wyn_dos_find_first(void *lpDTA, const char *szFileSpec, unsigned short attrib);
extern int wyn_dos_find_next(void *lpDTA);
static void unpack_dos_dta(const BYTE packed[44], BYTE *dst) {
    memcpy(dst, packed, 26);           /* Reserved[21], Attrib, Time, Date */
    memcpy(dst + 28, packed + 26, 17); /* DWORD Length + char szName[13] */
}
int DosFindFirst(LPVOID fcb, LPCSTR spec, WORD attr) {
    BYTE packed[44];
    memset(packed, 0, sizeof(packed));
    int rc = wyn_dos_find_first(packed, spec, attr);
    if (fcb) unpack_dos_dta(packed, (BYTE *)fcb);
    return rc == 0 ? 1 : 0;
}
int DosFindNext(LPVOID fcb) {
    BYTE packed[44];
    if (!fcb) return 0;
    memset(packed, 0, sizeof(packed));
    memcpy(packed, fcb, 26);
    int rc = wyn_dos_find_next(packed);
    unpack_dos_dta(packed, (BYTE *)fcb);
    return rc == 0 ? 1 : 0;
}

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
/* CreateBitmap, CreatePatternBrush are provided by libwyn31 (wyn_gdi.c). */
/* Region APIs (CreateRectRgnIndirect, ExcludeClipRect, FillRgn, PtInRegion, SelectClipRgn) are provided by libwyn31. */
BOOL IsMinimized(HWND hWnd) { return IsIconic(hWnd); }
/* SetCaretBlinkTime, SetDoubleClickTime, SwapMouseButton are provided by libwyn31 (wyn_shell.c). */
/* SetSysColors is provided by libwyn31 (wyn_user.c). */
/* EscapeCommFunction is provided by libwyn31 (wyn_comm.c). */
BOOL SetCurrentDirectory(LPCSTR p) { return p ? (chdir(p) == 0) : FALSE; }
DWORD VerFindFile(DWORD flags, LPSTR fn, LPSTR wd, LPSTR ad, LPSTR cd, PUINT cl, LPSTR dd, PUINT dl) {
    (void)flags; (void)fn; (void)wd; (void)ad;
    if (cd && cl && *cl > 0) cd[0] = '\0';
    if (dd && dl && *dl > 0) dd[0] = '\0';
    return 0;
}
void MySetDefID(HWND hDlg, int id) { (void)hDlg; (void)id; }
int MyOpenSystemFile(LPSTR name, LPOFSTRUCT of, WORD mode) {
    if (!name || !name[0]) return -1;
    char windir[512] = {0};
    GetWindowsDirectory(windir, (UINT)sizeof(windir));
    const char *dirs[4] = {
        windir[0] ? windir : NULL,
        "build/extracted/win31/apps/wallpape",
        "/usr/share/wynland/wallpapers",
        NULL
    };
    char cand[1024];
    for (int i = 0; i < 3; ++i) {
        if (!dirs[i]) continue;
        snprintf(cand, sizeof(cand), "%s/%s", dirs[i], name);
        if (access(cand, R_OK) == 0) {
            if (of) {
                memset(of, 0, sizeof(*of));
                of->cBytes = sizeof(*of);
                snprintf(of->szPathName, sizeof(of->szPathName), "%s", name);
            }
            if (mode == OF_EXIST) return 0;
            return OpenFile(cand, of, mode);
        }
    }
    if (access(name, R_OK) == 0) {
        if (of) {
            memset(of, 0, sizeof(*of));
            of->cBytes = sizeof(*of);
            snprintf(of->szPathName, sizeof(of->szPathName), "%s", name);
        }
        if (mode == OF_EXIST) return 0;
        return OpenFile(name, of, mode);
    }
    return -1;
}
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
static int ini_has_section(LPCSTR file, LPCSTR section) {
    char path[512];
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) {
        snprintf(path, sizeof(path), "%s/wynland/%s", xdg, file);
    } else if (home && home[0]) {
        snprintf(path, sizeof(path), "%s/.config/wynland/%s", home, file);
    } else {
        snprintf(path, sizeof(path), "/tmp/wynland/%s", file);
    }
    FILE *fp = fopen(path, "r");
    if (!fp) return 0;
    char line[512];
    int found = 0;
    while (fgets(line, sizeof(line), fp)) {
        if (line[0] == '[') {
            char *end = strchr(line + 1, ']');
            if (end) {
                *end = '\0';
                if (strcasecmp(line + 1, section) == 0) {
                    found = 1;
                    break;
                }
            }
        }
    }
    fclose(fp);
    return found;
}

static void wyn_seed_default_control_ini(LPCSTR ini_path) {
    LPCSTR target = (ini_path && ini_path[0]) ? ini_path : "control.ini";
    if (!ini_has_section("control.ini", "Patterns")) {
        static const struct { const char *name; const char *bits; } k_patterns[] = {
            { "Boxes",    "127 65 65 65 65 65 127 0" },
            { "Bricks",   "187 187 187 0 238 238 238 0" },
            { "Critters", "0 80 114 32 0 5 39 2" },
            { "Diamonds", "130 68 40 16 40 68 130 0" },
            { "Paisley",  "2 7 7 2 32 80 80 32" },
            { "Scottie",  "64 192 200 120 120 72 0 0" },
            { "Spinner",  "20 12 200 121 158 19 48 40" },
            { "Thatches", "248 116 34 71 143 23 34 113" },
            { "Tulip",    "0 0 84 124 124 56 146 124" },
            { "Waffle",   "0 0 0 0 128 128 128 240" },
            { "Weave",    "136 84 34 69 136 21 34 81" },
        };
        for (size_t i = 0; i < sizeof(k_patterns) / sizeof(k_patterns[0]); ++i) {
            WritePrivateProfileString("Patterns", k_patterns[i].name, k_patterns[i].bits, target);
        }
    }
    if (!ini_has_section("control.ini", "color schemes")) {
        static const struct { const char *name; const char *colors; } k_schemes[] = {
            { "Windows Default",      "808000,C0C0C0,FFFFFF,0,FFFFFF,0,800000,FFFFFF,FFFFFF,C0C0C0,C0C0C0,0,C0C0C0,C0C0C0,808080,0,808080,800000,FFFFFF,0,FFFFFF" },
            { "Arizona",              "808040,FFFFFF,FFFFFF,0,FFFFFF,0,808000,FFFFFF,FFFFFF,408080,C0C0C0,0,C0C0C0,C0C0C0,808080,0,808080,808000,FFFFFF,0,FFFFFF" },
            { "Black Leather Jacket", "0,404040,FFFFFF,0,FFFFFF,0,800040,808080,FFFFFF,400080,808080,0,C0C0C0,C0C0C0,808080,0,808080,800040,FFFFFF,0,FFFFFF" },
            { "Bordeaux",             "400080,FFFFFF,FFFFFF,0,FFFFFF,0,800080,FFFFFF,FFFFFF,800080,C0C0C0,0,C0C0C0,C0C0C0,808080,0,808080,800080,FFFFFF,0,FFFFFF" },
            { "Emerald City",         "404000,FFFFFF,FFFFFF,0,FFFFFF,0,8000,FFFFFF,FFFFFF,408000,C0C0C0,0,C0C0C0,C0C0C0,808080,0,808080,8000,FFFFFF,0,FFFFFF" },
            { "Hotdog Stand",         "FFFF,FFFF,FF,FFFFFF,FFFFFF,0,0,FF,FFFFFF,FF,FF,0,C0C0C0,C0C0C0,808080,0,808080,0,FFFFFF,0,FFFFFF" },
            { "Ocean",                "808000,408000,FFFFFF,0,FFFFFF,0,804000,C0C0C0,FFFFFF,808000,C0C0C0,0,C0C0C0,C0C0C0,808080,0,808080,804000,FFFFFF,0,FFFFFF" },
            { "Pastel",               "C0FF80,FFFFFF,FFFFFF,0,FFFFFF,0,FF8080,C0FFFF,0,FFFF80,FFFFFF,0,C0C0C0,C0C0C0,808080,0,808080,FF8080,0,0,FFFFFF" },
            { "The Blues",            "804000,FFFFFF,FFFFFF,0,FFFFFF,0,800000,FF8080,FFFFFF,FF0000,C0C0C0,0,C0C0C0,C0C0C0,808080,0,808080,800000,FFFFFF,0,FFFFFF" },
        };
        for (size_t i = 0; i < sizeof(k_schemes) / sizeof(k_schemes[0]); ++i) {
            WritePrivateProfileString("color schemes", k_schemes[i].name, k_schemes[i].colors, target);
        }
        if (!ini_has_section("control.ini", "current")) {
            WritePrivateProfileString("current", "color schemes", "Windows Default", target);
        }
    }
}

__attribute__((constructor))
static void control_seed_ini_ctor(void) {
    wyn_seed_default_control_ini("control.ini");
}

/* Matches original Win3.1 cpsetup.c FillFromControlIni(), returning -1 if empty. */
int FillFromControlIni(HWND hLBox, LPCSTR lpszSection, int nAddMsg) {
    extern PSTR pszCtlIni;
    if (!hLBox || !lpszSection) return -1;
    LPCSTR ini = (pszCtlIni && pszCtlIni[0]) ? pszCtlIni : "control.ini";
    wyn_seed_default_control_ini(ini);

    int nSize = 4096;
    char *keys = malloc((size_t)nSize);
    if (!keys) return -2;
    int got;
    for (;;) {
        got = GetPrivateProfileString(lpszSection, NULL, "", keys, nSize, ini);
        if (got < nSize - 2) break;
        nSize += 4096;
        char *bigger = realloc(keys, (size_t)nSize);
        if (!bigger) { free(keys); return -2; }
        keys = bigger;
    }

    int last_ret = -1;
    char szItem[512];
    const char *p = keys;
    while (*p) {
        size_t klen = strlen(p);
        if (klen + 2 < sizeof(szItem)) {
            char val[256] = {0};
            GetPrivateProfileString(lpszSection, p, "", val, (int)sizeof(val), ini);
            if (val[0]) {
                snprintf(szItem, sizeof(szItem), "%s=%s", p, val);
                last_ret = (int)SendMessage(hLBox, (UINT)nAddMsg, 0, (LPARAM)(uintptr_t)szItem);
                if (last_ret < 0) break;
            }
        }
        p += klen + 1;
    }
    free(keys);
    return last_ret;
}
int FillLBWithPorts(HWND lb) {
    if (!lb) return 0;
    SendMessage(lb, LB_ADDSTRING, 0, (LPARAM)(uintptr_t)"/dev/ttyS0");
    SendMessage(lb, LB_ADDSTRING, 0, (LPARAM)(uintptr_t)"/dev/ttyUSB0");
    return 2;
}
void wyn_add_native_savers(HWND hCombo) {
    static const struct { const char *exe; const char *desc; } k_savers[] = {
        { "ssflywin",  "Flying Windows" },
        { "ssmarquee", "Marquee" },
        { "ssmystify", "Mystify" },
        { "ssstars",   "Starfield Simulation" },
    };
    char self_dir[512] = {0};
    ssize_t len = readlink("/proc/self/exe", self_dir, sizeof(self_dir) - 1);
    if (len > 0) {
        self_dir[len] = '\0';
        char *sl = strrchr(self_dir, '/');
        if (sl) *sl = '\0';
    }
    const char *dirs[4] = {
        self_dir[0] ? self_dir : NULL,
        "build/bin",
        "/usr/libexec/wynland",
        NULL
    };
    for (size_t i = 0; i < sizeof(k_savers) / sizeof(k_savers[0]); ++i) {
        char path[1024];
        int found = 0;
        for (int d = 0; dirs[d]; ++d) {
            snprintf(path, sizeof(path), "%s/%s", dirs[d], k_savers[i].exe);
            if (access(path, X_OK) == 0) { found = 1; break; }
        }
        if (!found) continue;
        HLOCAL hMem = LocalAlloc(LMEM_MOVEABLE, (UINT)(strlen(path) + 1));
        if (!hMem) continue;
        char *dst = (char *)LocalLock(hMem);
        if (dst) {
            strcpy(dst, path);
            LocalUnlock(hMem);
            int idx = (int)SendMessage(hCombo, CB_ADDSTRING, 0, (LPARAM)(uintptr_t)k_savers[i].desc);
            if (idx >= 0) SendMessage(hCombo, CB_SETITEMDATA, (WPARAM)idx, MAKELONG(hMem, 0));
            else LocalFree(hMem);
        } else {
            LocalFree(hMem);
        }
    }
}

BOOL CALLBACK ConflictDlg(HWND h, UINT m, WPARAM w, LPARAM l) { (void)h; (void)m; (void)w; (void)l; return FALSE; }
BOOL CALLBACK RestartDlg(HWND h, UINT m, WPARAM w, LPARAM l) { (void)h; (void)m; (void)w; (void)l; return FALSE; }
