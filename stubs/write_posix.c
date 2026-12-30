/*
 * stubs/write_posix.c - Minimal doslib.asm/lib.asm POSIX replacements +
 * OLE 1.0 client stubs + Win16 helpers for real Windows 3.1 Write (apps/write).
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "windows.h"
#include "ole.h"

void *bltbyte(const void *src, void *dst, WORD cb) {
    if (dst && src && cb) memmove(dst, src, cb);
    return dst ? (char *)dst + cb : NULL;
}
void *bltbx(const void *src, void *dst, WORD cb) { return bltbyte(src, dst, cb); }
void *blt(const void *src, void *dst, WORD cw) {
    if (dst && src && cw) memmove(dst, src, (size_t)cw * 2);
    return dst ? (WORD *)dst + cw : NULL;
}
void *bltx(const void *src, void *dst, WORD cw) { return blt(src, dst, cw); }
void *bltc(void *dst, WORD val, WORD cw) {
    WORD *p = (WORD *)dst;
    if (p) for (WORD i = 0; i < cw; ++i) p[i] = val;
    return p ? p + cw : NULL;
}
void *bltcx(void *dst, WORD val, WORD cw) { return bltc(dst, val, cw); }
void *bltbc(void *dst, BYTE val, WORD cb) {
    if (dst && cb) memset(dst, val, cb);
    return dst ? (char *)dst + cb : NULL;
}
void *bltbcx(void *dst, BYTE val, WORD cb) { return bltbc(dst, val, cb); }
int MultDiv(int a, int b, int c) { return c ? (int)((long long)a * b / c) : 0; }
int FSzSame(const char *a, const char *b) { return (a && b && strcmp(a, b) == 0); }
int CchDiffer(const char *a, const char *b, int n) {
    for (int i = 0; i < n; ++i) if (a[i] != b[i]) return i;
    return n;
}
void toggleProf(void) {}
long OsTime(void) { return (long)time(NULL); }
int IchIndexLp(const char *lp, char ch, int cch) {
    for (int i = 0; i < cch; ++i) if (lp[i] == ch) return i;
    return -1;
}
void wyn_free_h(void *h) {
    if (!h || (intptr_t)h == -1) return;
    void **pp = (void **)h;
    free(*pp);
    free(pp);
}
void _CheckPointer(void *p) { (void)p; }
BOOL CheckPointer(void *p, int t) { (void)t; return p != NULL; }
void CommSz(const char *s) { (void)s; }
int CchCurSzPath(char *sz, int d) { (void)d; if (sz && getcwd(sz, 256)) return (int)strlen(sz); return 0; }
WORD WDosVersion(void) { return 0x0500; }
int DosxError(void) { return 0; }
int DaGetFileModeSz(const char *sz) { return (sz && access(sz, F_OK) == 0) ? 0 : -1; }
int WOpenSzFfname(const char *sz, int mode) { return sz ? open(sz, mode == 0 ? O_RDONLY : O_RDWR) : -1; }
int WCreateSzFfname(const char *sz, int attr) { (void)attr; return sz ? open(sz, O_CREAT | O_TRUNC | O_RDWR, 0644) : -1; }
int WCreateNewSzFfname(const char *sz, int attr) { (void)attr; return sz ? open(sz, O_CREAT | O_EXCL | O_RDWR, 0644) : -1; }
int FCloseDoshnd(int fh) { return fh >= 0 ? close(fh) : -1; }
int FpeDeleteSzFfname(const char *sz) { return (sz && unlink(sz) == 0) ? 0 : -1; }
int FpeRenameSzFfname(const char *a, const char *b) { return (a && b && rename(a, b) == 0) ? 0 : -1; }
int CchReadDoshnd(int fh, void *buf, int cb) { ssize_t n = read(fh, buf, (size_t)cb); return n > 0 ? (int)n : 0; }
int CchWriteDoshnd(int fh, const void *buf, int cb) { ssize_t n = write(fh, buf, (size_t)cb); return n > 0 ? (int)n : 0; }
long DwSeekDw(int fh, long pos, int whence) { return (long)lseek(fh, pos, whence); }
int FFirst(void *dta, const char *pat, int attr) { (void)dta;(void)pat;(void)attr; return -1; }
int FNext(void *dta) { (void)dta; return -1; }

/* Missing Win16 / Write helpers */
BOOL fError = FALSE;
char szDeviceMode[] = "DeviceMode";
void MdocHscrollClipboard(void) {}
void MdocVscrollClipboard(void) {}
ATOM AddAtom(LPCSTR s) { (void)s; return 1; }
ATOM DeleteAtom(ATOM a) { (void)a; return 0; }
UINT GetAtomName(ATOM a, LPSTR b, int n) { (void)a; if (b && n > 0) b[0] = '\0'; return 0; }
/* CreateDC/CreateIC provided by libwyn31 (wyn_gdi.c). */
HMENU CreatePopupMenu(void) { return 0; }
int DialogBoxParam(HINSTANCE hi, LPCSTR t, HWND p, FARPROC f, LPARAM lp) { (void)lp; return DialogBox(hi, t, p, f); }
BOOL DPtoLP(HDC h, POINT *pts, int n) { (void)h;(void)pts;(void)n; return TRUE; }
BOOL LPtoDP(HDC h, POINT *pts, int n) { (void)h;(void)pts;(void)n; return TRUE; }
BOOL EnumChildWindows(HWND p, FARPROC cb, LPARAM lp) { (void)p;(void)cb;(void)lp; return TRUE; }
BOOL EnumWindows(FARPROC cb, LPARAM lp) { (void)cb;(void)lp; return TRUE; }
int EnumFonts(HDC h, LPCSTR f, FARPROC cb, LPARAM lp) { (void)h;(void)f;(void)cb;(void)lp; return 0; }
BOOL FlashWindow(HWND h, BOOL inv) { (void)h;(void)inv; return FALSE; }
UINT GetCaretBlinkTime(void) { return 530; }
UINT GetMenuState(HMENU m, UINT id, UINT f) { (void)m;(void)id;(void)f; return 0; }
UINT GetTempFileName(BYTE d, LPCSTR pfx, UINT u, LPSTR out) {
    (void)d;
    static UINT seq = 1;
    UINT id = u ? u : (seq++ + ((UINT)getpid() & 0x0FFFU));
    if (out) {
        snprintf(out, 256, "/tmp/%s%04x.tmp", pfx ? pfx : "wrt", id & 0xFFFFU);
        if (u == 0) {
            int fd = open(out, O_CREAT | O_RDWR, 0600);
            if (fd < 0) return 0;
            close(fd);
        }
    }
    return id ? id : 1;
}
DWORD GetWinFlags(void) { return 0x0010 | 0x0020 | 0x0001; }
DWORD GlobalHandle(WORD seg) { return MAKELONG(seg, seg); }
HGLOBAL GlobalRealloc(HGLOBAL h, DWORD sz, UINT f) { return GlobalReAlloc(h, sz, f); }
BOOL HiliteMenuItem(HWND h, HMENU m, UINT i, UINT f) { (void)h;(void)m;(void)i;(void)f; return TRUE; }
BOOL InSendMessage(void) { return FALSE; }
UINT LocalCompact(UINT minfree) { (void)minfree; return 65535; }
UINT LocalFreeze(UINT d) { (void)d; return 0; }
UINT LocalMelt(UINT d) { (void)d; return 0; }
void OutputDebugString(LPCSTR s) { (void)s; }
BOOL ScrollDC(HDC h, int dx, int dy, const RECT *s, const RECT *c, HRGN u, LPRECT rc) {
    (void)h;(void)dx;(void)dy;(void)s;(void)c;(void)u;
    if (rc) SetRect(rc, 0, 0, 0, 0);
    return TRUE;
}
int SelectClipRgn(HDC h, HRGN r) { (void)h;(void)r; return 1; }
DWORD SetBitmapDimension(HBITMAP h, int w, int hgt) { (void)h; return MAKELONG(w, hgt); }
int SetStretchBltMode(HDC h, int m) { (void)h; return m; }
int SetTextJustification(HDC h, int be, int bc) { (void)h;(void)be;(void)bc; return 1; }

/* Registry stubs */
LONG RegOpenKey(DWORD k, LPCSTR sub, DWORD *out) { (void)k;(void)sub; if (out) *out = 0; return 1; }
LONG RegCloseKey(DWORD k) { (void)k; return 0; }
LONG RegEnumKey(DWORD k, DWORD i, LPSTR b, DWORD cb) { (void)k;(void)i;(void)b;(void)cb; return 1; }
LONG RegQueryValue(DWORD k, LPCSTR sub, LPSTR b, LONG *cb) { (void)k;(void)sub;(void)b;(void)cb; return 1; }

/* OLE 1.0 client stubs */
OLESTATUS OleActivate(LPOLEOBJECT o, UINT v, BOOL s, BOOL t, HWND h, const RECT *r) { (void)o;(void)v;(void)s;(void)t;(void)h;(void)r; return OLE_ERROR_STATIC; }
OLESTATUS OleClone(LPOLEOBJECT o, LPOLECLIENT c, LHCLIENTDOC d, LPCSTR n, LPOLEOBJECT *out) { (void)o;(void)c;(void)d;(void)n; if (out) *out = NULL; return OLE_ERROR_GENERIC; }
OLESTATUS OleClose(LPOLEOBJECT o) { (void)o; return OLE_OK; }
OLESTATUS OleCopyToClipboard(LPOLEOBJECT o) { (void)o; return OLE_ERROR_CLIPBOARD; }
OLESTATUS OleCreate(LPCSTR p, LPOLECLIENT c, LPCSTR cls, LHCLIENTDOC d, LPCSTR n, LPOLEOBJECT *out, OLEOPT_RENDER r, OLECLIPFORMAT f) { (void)p;(void)c;(void)cls;(void)d;(void)n;(void)r;(void)f; if (out) *out = NULL; return OLE_ERROR_GENERIC; }
OLESTATUS OleCreateFromClip(LPCSTR p, LPOLECLIENT c, LHCLIENTDOC d, LPCSTR n, LPOLEOBJECT *out, OLEOPT_RENDER r, OLECLIPFORMAT f) { (void)p;(void)c;(void)d;(void)n;(void)r;(void)f; if (out) *out = NULL; return OLE_ERROR_CLIPBOARD; }
OLESTATUS OleCreateFromFile(LPCSTR p, LPOLECLIENT c, LPCSTR cls, LPCSTR fn, LHCLIENTDOC d, LPCSTR n, LPOLEOBJECT *out, OLEOPT_RENDER r, OLECLIPFORMAT f) { (void)p;(void)c;(void)cls;(void)fn;(void)d;(void)n;(void)r;(void)f; if (out) *out = NULL; return OLE_ERROR_OPEN; }
OLESTATUS OleCreateLinkFromClip(LPCSTR p, LPOLECLIENT c, LHCLIENTDOC d, LPCSTR n, LPOLEOBJECT *out, OLEOPT_RENDER r, OLECLIPFORMAT f) { (void)p;(void)c;(void)d;(void)n;(void)r;(void)f; if (out) *out = NULL; return OLE_ERROR_CLIPBOARD; }
OLESTATUS OleCreateLinkFromFile(LPCSTR p, LPOLECLIENT c, LPCSTR cls, LPCSTR fn, LPCSTR it, LHCLIENTDOC d, LPCSTR n, LPOLEOBJECT *out, OLEOPT_RENDER r, OLECLIPFORMAT f) { (void)p;(void)c;(void)cls;(void)fn;(void)it;(void)d;(void)n;(void)r;(void)f; if (out) *out = NULL; return OLE_ERROR_OPEN; }
OLESTATUS OleDelete(LPOLEOBJECT o) { (void)o; return OLE_OK; }
OLESTATUS OleDraw(LPOLEOBJECT o, HDC hdc, const RECT *rc, const RECT *wrc, HDC td) { (void)o;(void)hdc;(void)rc;(void)wrc;(void)td; return OLE_ERROR_DRAW; }
OLECLIPFORMAT OleEnumFormats(LPOLEOBJECT o, OLECLIPFORMAT f) { (void)o;(void)f; return 0; }
OLESTATUS OleEnumObjects(LHCLIENTDOC d, LPOLEOBJECT *out) { (void)d; if (out) *out = NULL; return OLE_OK; }
OLESTATUS OleGetData(LPOLEOBJECT o, OLECLIPFORMAT f, HANDLE *h) { (void)o;(void)f; if (h) *h = 0; return OLE_ERROR_FORMAT; }
OLESTATUS OleGetLinkUpdateOptions(LPOLEOBJECT o, OLEOPT_UPDATE *u) { (void)o; if (u) *u = oleupdate_oncall; return OLE_ERROR_NOT_LINK; }
OLESTATUS OleLoadFromStream(LPOLESTREAM s, LPCSTR p, LPOLECLIENT c, LHCLIENTDOC d, LPCSTR n, LPOLEOBJECT *out) { (void)s;(void)p;(void)c;(void)d;(void)n; if (out) *out = NULL; return OLE_ERROR_STREAM; }
OLESTATUS OleObjectConvert(LPOLEOBJECT o, LPCSTR p, LPOLECLIENT c, LHCLIENTDOC d, LPCSTR n, LPOLEOBJECT *out) { (void)o;(void)p;(void)c;(void)d;(void)n; if (out) *out = NULL; return OLE_ERROR_GENERIC; }
OLESTATUS OleQueryBounds(LPOLEOBJECT o, RECT *r) { (void)o; if (r) SetRect(r, 0, 0, 0, 0); return OLE_ERROR_BLANK; }
OLESTATUS OleQueryCreateFromClip(LPCSTR p, OLEOPT_RENDER r, OLECLIPFORMAT f) { (void)p;(void)r;(void)f; return OLE_ERROR_CLIPBOARD; }
OLESTATUS OleQueryLinkFromClip(LPCSTR p, OLEOPT_RENDER r, OLECLIPFORMAT f) { (void)p;(void)r;(void)f; return OLE_ERROR_CLIPBOARD; }
OLESTATUS OleQueryOpen(LPOLEOBJECT o) { (void)o; return OLE_ERROR_NOT_OPEN; }
OLESTATUS OleQueryReleaseError(LPOLEOBJECT o) { (void)o; return OLE_OK; }
OLE_RELEASE_METHOD OleQueryReleaseMethod(LPOLEOBJECT o) { (void)o; return OLE_NONE; }
OLESTATUS OleQueryReleaseStatus(LPOLEOBJECT o) { (void)o; return OLE_OK; }
OLESTATUS OleQuerySize(LPOLEOBJECT o, DWORD *sz) { (void)o; if (sz) *sz = 0; return OLE_ERROR_BLANK; }
OLESTATUS OleQueryType(LPOLEOBJECT o, LONG *t) { (void)o; if (t) *t = OT_STATIC; return OLE_ERROR_STATIC; }
OLESTATUS OleReconnect(LPOLEOBJECT o) { (void)o; return OLE_ERROR_NOT_LINK; }
OLESTATUS OleRegisterClientDoc(LPCSTR cls, LPCSTR doc, LONG res, LHCLIENTDOC *out) { (void)cls;(void)doc;(void)res; if (out) *out = 1; return OLE_OK; }
OLESTATUS OleRelease(LPOLEOBJECT o) { (void)o; return OLE_OK; }
OLESTATUS OleRenameClientDoc(LHCLIENTDOC d, LPCSTR n) { (void)d;(void)n; return OLE_OK; }
OLESTATUS OleRevertClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleRevokeClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleSavedClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleSaveToStream(LPOLEOBJECT o, LPOLESTREAM s) { (void)o;(void)s; return OLE_ERROR_STREAM; }
OLESTATUS OleSetData(LPOLEOBJECT o, OLECLIPFORMAT f, HANDLE h) { (void)o;(void)f;(void)h; return OLE_ERROR_FORMAT; }
OLESTATUS OleSetHostNames(LPOLEOBJECT o, LPCSTR c, LPCSTR d) { (void)o;(void)c;(void)d; return OLE_OK; }
OLESTATUS OleSetLinkUpdateOptions(LPOLEOBJECT o, OLEOPT_UPDATE u) { (void)o;(void)u; return OLE_OK; }
OLESTATUS OleSetTargetDevice(LPOLEOBJECT o, HANDLE h) { (void)o;(void)h; return OLE_OK; }
OLESTATUS OleUpdate(LPOLEOBJECT o) { (void)o; return OLE_ERROR_UPDATE; }
