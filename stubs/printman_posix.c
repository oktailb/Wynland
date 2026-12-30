/*
 * stubs/printman_posix.c - Minimal spstart.asm/spoolaux.asm + WNet/Comm stubs
 * for the real compiled Windows 3.1 Print Manager (core/shell/printman).
 */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "windows.h"

extern int MainInit(HANDLE hInstance, short cmdShow);
extern int PrintManMain(void);

int PASCAL WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nCmdShow) {
    (void)hPrev; (void)lpCmd;
    if (!MainInit(hInst, (short)(nCmdShow ? nCmdShow : SW_SHOWNORMAL))) return 1;
    return PrintManMain();
}

int multiply(int a, int b) { return a * b; }
int divide(int a, int b) { return b ? (a / b) : 0; }
int lpercent(long a, long b) { return b ? (int)((a * 100L) / b) : 0; }
DWORD ReadSystemClock(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (DWORD)(ts.tv_sec * 1000UL + (unsigned long)(ts.tv_nsec / 1000000L));
}
long GetUnixTime(void) { return (long)time(NULL); }

void *_fmemmove(void *dst, const void *src, size_t n) { return memmove(dst, src, n); }
int DeletePathname(LPCSTR path) { return (path && unlink(path) == 0) ? 0 : -1; }
int wvsprintf(LPSTR out, LPCSTR fmt, va_list ap) { return vsprintf(out, fmt, ap); }
DWORD GlobalHandle(WORD seg) { return MAKELONG(seg, seg); }
UINT LocalShrink(HLOCAL h, UINT cb) { (void)h; (void)cb; return 0; }
HWND GetCapture(void) { return 0; }
BOOL FlashWindow(HWND h, BOOL inv) { (void)h; (void)inv; return FALSE; }
void ReplyMessage(LRESULT r) { (void)r; }
int OKToClose(int flags) { (void)flags; return 1; }
LONG GetSpoolJob(int op, long arg) {
    if (op == 20 /* SP_PRINTERNAME */ && arg) {
        char *buf = (char *)(uintptr_t)arg;
        int cap = *(short *)buf;
        if (cap < 4) return 0;
        memset(buf, 0, (size_t)cap);
        int pos = 0;
        FILE *fp = popen("lpstat -p 2>/dev/null", "r");
        if (fp) {
            char line[256];
            while (fgets(line, sizeof(line), fp)) {
                char name[128] = "";
                if (sscanf(line, "printer %127s", name) == 1 && name[0]) {
                    const char *port = "CUPS";
                    int need = (int)(strlen(port) + 1 + strlen(name) + 2);
                    if (pos + need <= cap) {
                        strcpy(buf + pos, port); pos += (int)strlen(port) + 1;
                        strcpy(buf + pos, name); pos += (int)strlen(name) + 1;
                    }
                }
            }
            pclose(fp);
        }
        if (pos == 0) {
            const char *port = "LPT1:";
            const char *name = "No CUPS Printers";
            int need = (int)(strlen(port) + 1 + strlen(name) + 2);
            if (need <= cap) {
                strcpy(buf + pos, port); pos += (int)strlen(port) + 1;
                strcpy(buf + pos, name); pos += (int)strlen(name) + 1;
            }
        }
        buf[pos] = '\0';
        return 1;
    }
    if (op == 21 /* SP_REGISTER */) return 1;
    if (op == 25 /* SP_CONNECTEDPORTCNT */) return 1;
    return 0;
}

/* Comm stubs */
int OpenComm(LPCSTR d, UINT iq, UINT oq) { (void)d;(void)iq;(void)oq; return -1; }
int CloseComm(int cid) { (void)cid; return 0; }
int FlushComm(int cid, int q) { (void)cid;(void)q; return 0; }
int WriteComm(int cid, const void *b, int n) { (void)cid;(void)b;(void)n; return 0; }
int GetCommError(int cid, COMSTAT *cs) { (void)cid; if (cs) memset(cs, 0, sizeof(*cs)); return 0; }
int GetCommState(int cid, DCB *dcb) { (void)cid; if (dcb) memset(dcb, 0, sizeof(*dcb)); return -1; }
int SetCommState(const DCB *dcb) { (void)dcb; return -1; }
LONG EscapeCommFunction(int cid, int fn) { (void)cid;(void)fn; return 0; }

/* WNet stubs (0 = no network spooler) */
WORD WNetGetCaps(WORD idx) { (void)idx; return 0; }
WORD WNetGetConnection(LPCSTR loc, LPSTR rem, LPWORD cb) { (void)loc;(void)rem; if (cb) *cb = 0; return 1; }
WORD WNetGetError(LPWORD err) { if (err) *err = 0; return 0; }
WORD WNetGetErrorText(WORD err, LPSTR b, LPWORD cb) { (void)err; if (b && cb && *cb) b[0] = '\0'; return 0; }
WORD WNetGetUser(LPSTR b, LPWORD cb) { (void)b; if (cb) *cb = 0; return 1; }
WORD WNetCancelJob(LPSTR q, WORD id) { (void)q;(void)id; return 1; }
WORD WNetCloseJob(WORD fh, LPWORD id, LPSTR q) { (void)fh;(void)id;(void)q; return 1; }
WORD WNetHoldJob(LPSTR q, WORD id) { (void)q;(void)id; return 1; }
WORD WNetOpenJob(LPSTR q, LPSTR t, WORD o, LPWORD fh) { (void)q;(void)t;(void)o;(void)fh; return 1; }
WORD WNetReleaseJob(LPSTR q, WORD id) { (void)q;(void)id; return 1; }
WORD WNetRestoreConnection(HWND h, LPSTR d) { (void)h;(void)d; return 1; }
WORD WNetLockQueueData(LPSTR q, LPSTR u, void **out) { (void)q;(void)u; if (out) *out = NULL; return 1; }
WORD WNetUnlockQueueData(LPSTR q) { (void)q; return 0; }
WORD WNetWatchQueue(HWND h, LPSTR loc, LPSTR u, WORD n) { (void)h;(void)loc;(void)u;(void)n; return 1; }
WORD WNetUnwatchQueue(LPSTR q) { (void)q; return 0; }
WORD WNetViewQueueDialog(HWND h, LPSTR q) { (void)h;(void)q; return 1; }
