/*
 * stubs/terminal_posix.c - Minimal _dcutil0.asm POSIX replacements + Comm/Win16
 * stubs for the real compiled Windows 3.1 Terminal (apps/terminal).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "windows.h"

void lmovmem(const void *src, void *dst, WORD n) { if (dst && src && n) memmove(dst, src, n); }
void lsetmem(void *dst, BYTE val, WORD n) { if (dst && n) memset(dst, val, n); }
int setdrive(int d) { (void)d; return 0; }
BOOL fileExist(LPCSTR path) { return (path && access(path, F_OK) == 0) ? TRUE : FALSE; }
int setFileMode(LPCSTR path, int mode) { (void)path;(void)mode; return 0; }
static void *g_dta = NULL;
void *getDTA(void) { return g_dta; }
void setDTA(void *p) { g_dta = p; }
int getDirFirst(LPCSTR pat, int attr) { (void)pat;(void)attr; return -1; }
int getDirNext(void) { return -1; }
DWORD getDiskSpace(int drv) { (void)drv; return 100UL * 1024UL * 1024UL; }
void readDateTime(void *p) { (void)p; }
void setDateTime(void *p) { (void)p; }
void getFileDate(int fh, void *p) { (void)fh;(void)p; }
void setFileDate(int fh, void *p) { (void)fh;(void)p; }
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
