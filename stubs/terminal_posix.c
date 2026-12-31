/*
 * stubs/terminal_posix.c - Minimal _dcutil0.asm POSIX replacements + Comm/Win16
 * stubs for the real compiled Windows 3.1 Terminal (apps/terminal).
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>
#include "windows.h"

void lmovmem(const void *src, void *dst, WORD n) { if (dst && src && n) memmove(dst, src, n); }
void lsetmem(void *dst, BYTE val, WORD n) { if (dst && n) memset(dst, val, n); }
int setdrive(int d) { (void)d; return 0; }
BOOL fileExist(LPCSTR path) { return (path && access(path, F_OK) == 0) ? TRUE : FALSE; }
int setFileMode(LPCSTR path, int mode) { (void)path;(void)mode; return 0; }
extern int wyn_dos_find_first(void *lpDTA, const char *szFileSpec, unsigned short attrib);
extern int wyn_dos_find_next(void *lpDTA);

typedef struct TermDosTime {
    int hour;
    int minute;
    int second;
    int dayOfWeek;
    int mm;
    int dd;
    int yy;
} TermDosTime;

static BYTE g_default_dta[44];
static void *g_dta = g_default_dta;
void *getDTA(void) { return g_dta; }
void setDTA(void *p) { g_dta = p ? p : g_default_dta; }

BOOL getDirFirst(LPCSTR pat, WORD attr, LPSTR buf, void **extra) {
    if (wyn_dos_find_first(g_dta, pat, attr) != 0) return FALSE;
    if (extra) *extra = g_dta;
    if (buf) strcpy(buf, (const char *)g_dta + 30);
    return TRUE;
}
BOOL getDirNext(LPSTR buf, void **extra) {
    if (wyn_dos_find_next(g_dta) != 0) return FALSE;
    if (extra) *extra = g_dta;
    if (buf) strcpy(buf, (const char *)g_dta + 30);
    return TRUE;
}
BOOL getDiskSpace(BYTE drv, LONG *total, LONG *free_bytes) {
    (void)drv;
    struct statvfs sv;
    if (statvfs(".", &sv) != 0) return FALSE;
    unsigned long long tot = (unsigned long long)sv.f_blocks * (unsigned long long)sv.f_frsize;
    unsigned long long fr  = (unsigned long long)sv.f_bavail * (unsigned long long)sv.f_frsize;
    if (tot > 0x7FFFFFFFULL) tot = 0x7FFFFFFFULL;
    if (fr  > 0x7FFFFFFFULL) fr  = 0x7FFFFFFFULL;
    if (total) *total = (LONG)tot;
    if (free_bytes) *free_bytes = (LONG)fr;
    return TRUE;
}
void readDateTime(void *p) {
    TermDosTime *dt = (TermDosTime *)p;
    if (!dt) return;
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (!lt) return;
    dt->hour = lt->tm_hour;
    dt->minute = lt->tm_min;
    dt->second = lt->tm_sec;
    dt->dayOfWeek = lt->tm_wday;
    dt->mm = lt->tm_mon + 1;
    dt->dd = lt->tm_mday;
    dt->yy = lt->tm_year + 1900;
}
BOOL setDateTime(void *p) {
    TermDosTime *dt = (TermDosTime *)p;
    if (!dt) return FALSE;
    char cmd[128];
    snprintf(cmd, sizeof(cmd),
             "timedatectl set-time '%04d-%02d-%02d %02d:%02d:%02d' 2>/dev/null",
             dt->yy, dt->mm, dt->dd, dt->hour, dt->minute, dt->second);
    return (system(cmd) == 0) ? TRUE : FALSE;
}
BOOL getFileDate(void *p, int fh) {
    TermDosTime *dt = (TermDosTime *)p;
    if (!dt || fh < 0) return FALSE;
    struct stat st;
    if (fstat(fh, &st) != 0) return FALSE;
    struct tm *lt = localtime(&st.st_mtime);
    if (!lt) return FALSE;
    dt->hour = lt->tm_hour;
    dt->minute = lt->tm_min;
    dt->second = lt->tm_sec;
    dt->dayOfWeek = 0xFF;
    dt->mm = lt->tm_mon + 1;
    dt->dd = lt->tm_mday;
    dt->yy = lt->tm_year + 1900;
    return TRUE;
}
BOOL setFileDate(void *p, int fh) {
    TermDosTime *dt = (TermDosTime *)p;
    if (!dt || fh < 0) return FALSE;
    struct tm tmval;
    memset(&tmval, 0, sizeof(tmval));
    tmval.tm_year = dt->yy - 1900;
    tmval.tm_mon = dt->mm - 1;
    tmval.tm_mday = dt->dd;
    tmval.tm_hour = dt->hour;
    tmval.tm_min = dt->minute;
    tmval.tm_sec = dt->second;
    tmval.tm_isdst = -1;
    time_t t = mktime(&tmval);
    if (t == (time_t)-1) return FALSE;
    struct timespec ts[2];
    ts[0].tv_sec = t; ts[0].tv_nsec = 0;
    ts[1].tv_sec = t; ts[1].tv_nsec = 0;
    return (futimens(fh, ts) == 0) ? TRUE : FALSE;
}
WORD swapBytes(WORD w) { return (WORD)((w >> 8) | (w << 8)); }
DWORD swapWords(DWORD d) { return (d >> 16) | (d << 16); }
int getRandom(void) { return rand(); }
void pushAppStackLong(LONG l) { (void)l; }
LONG popAppStackData(void) { return 0; }

/* Missing CRT / Win16 helpers */
int strcmpi(const char *a, const char *b) { return strcasecmp(a ? a : "", b ? b : ""); }
long filelength(int fd) { struct stat st; return (fstat(fd, &st) == 0) ? (long)st.st_size : 0L; }
void _searchenv(const char *fn, const char *var, char *out) {
    (void)fn; (void)var; if (out) out[0] = '\0';
}
int AccessResource(HINSTANCE hi, HRSRC hr) { (void)hi;(void)hr; return -1; }
BOOL FlashWindow(HWND h, BOOL inv) { (void)h;(void)inv; return FALSE; }
/* GetCaretBlinkTime, GetClipBox are provided by libwyn31. */
/* CreateRectRgn, CreateRectRgnIndirect, SelectClipRgn are provided by libwyn31 (wyn_gdi.c). */
/* DlgDirList, DlgDirSelect, EnumFonts are provided by libwyn31. */
void GetKeyboardState(BYTE *ks) { if (ks) memset(ks, 0, 256); }
void SetKeyboardState(const BYTE *ks) { (void)ks; }
HWND GetTopWindow(HWND h) { return h ? GetWindow(h, GW_CHILD) : 0; }
HWND GetNextWindow(HWND h, UINT cmd) { return GetWindow(h, cmd); }
LPVOID GlobalWire(HGLOBAL h) { return GlobalLock(h); }
BOOL GlobalUnWire(HGLOBAL h) { return GlobalUnlock(h); }
/* IsChild is provided by libwyn31 (wyn_user.c). */
DWORD SetSwapAreaSize(WORD sz) { return MAKELONG(sz, sz); }

/* Terminal internal optional refs */
BOOL bSetup = FALSE;
void hpageScroll(void) {}
void keyBoardToMouse(void) {}
void nextFKeyLevel(void) {}
void testFKeyLevel(void) {}
void sndBPre(void) {}

/* Comm (termios) APIs are provided by libwyn31 (wyn_comm.c). */
