/*
 * stubs/cardfile_posix.c - OLE 1.0 + indos.asm stubs for Windows 3.1 Cardfile.
 * Cardfile itself runs natively from its real 1992 C sources.
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include "ole.h"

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
OLESTATUS OleQueryType(LPOLEOBJECT o, LONG *t) { (void)o; if (t) *t = OT_STATIC; return OLE_ERROR_STATIC; }
OLESTATUS OleReconnect(LPOLEOBJECT o) { (void)o; return OLE_ERROR_NOT_LINK; }
OLESTATUS OleRegisterClientDoc(LPCSTR cls, LPCSTR doc, LONG res, LHCLIENTDOC *out) { (void)cls;(void)doc;(void)res; if (out) *out = 1; return OLE_OK; }
OLESTATUS OleRelease(LPOLEOBJECT o) { (void)o; return OLE_OK; }
OLESTATUS OleRename(LPOLEOBJECT o, LPCSTR n) { (void)o;(void)n; return OLE_OK; }
OLESTATUS OleRenameClientDoc(LHCLIENTDOC d, LPCSTR n) { (void)d;(void)n; return OLE_OK; }
OLESTATUS OleRevertClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleRevokeClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleSavedClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleSaveToStream(LPOLEOBJECT o, LPOLESTREAM s) { (void)o;(void)s; return OLE_ERROR_STREAM; }
OLESTATUS OleSetData(LPOLEOBJECT o, OLECLIPFORMAT f, HANDLE h) { (void)o;(void)f;(void)h; return OLE_ERROR_FORMAT; }
OLESTATUS OleSetHostNames(LPOLEOBJECT o, LPCSTR c, LPCSTR d) { (void)o;(void)c;(void)d; return OLE_OK; }
OLESTATUS OleSetLinkUpdateOptions(LPOLEOBJECT o, OLEOPT_UPDATE u) { (void)o;(void)u; return OLE_OK; }
OLESTATUS OleUpdate(LPOLEOBJECT o) { (void)o; return OLE_ERROR_UPDATE; }

/* Cardfile indos.asm / indos2.asm helpers */
BYTE dosah, dosal, dosbh, dosbl, dosch, doscl, dosdh, dosdl;
WORD doscx;

int GetCurDrive(void) { return 'C'; }
int Fdelete(LPCSTR path) { return (path && unlink(path) == 0) ? 0 : -1; }
int Frename(LPCSTR src, LPCSTR dst) { return (src && dst && rename(src, dst) == 0) ? 0 : -1; }
UINT myread(int fh, void *buf, UINT cnt) { ssize_t n = read(fh, buf, cnt); return n > 0 ? (UINT)n : 0; }
UINT mylread(int fh, void *buf, UINT cnt) { return myread(fh, buf, cnt); }
UINT mywrite(int fh, const void *buf, UINT cnt) { ssize_t n = write(fh, buf, cnt); return n > 0 ? (UINT)n : 0; }
UINT mylwrite(int fh, const void *buf, UINT cnt) { return mywrite(fh, buf, cnt); }
unsigned long mylmul(unsigned int a, unsigned int b) { return (unsigned long)(WORD)a * (unsigned long)(WORD)b; }
void RepMov(void *dst, const void *src, UINT cnt) { if (dst && src && cnt) memmove(dst, src, cnt); }
void RepMovDown(void *dst, const void *src, UINT cnt) { if (dst && src && cnt) memmove(dst, src, cnt); }

int DosCall(void) {
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (!lt) return -1;
    if (dosah == 0x2A) {
        doscx = (WORD)(lt->tm_year + 1900);
        dosdh = (BYTE)(lt->tm_mon + 1);
        dosdl = (BYTE)lt->tm_mday;
        dosal = (BYTE)lt->tm_wday;
    } else if (dosah == 0x2C) {
        dosch = (BYTE)lt->tm_hour;
        doscl = (BYTE)lt->tm_min;
        dosdh = (BYTE)lt->tm_sec;
        dosdl = 0;
    }
    return 0;
}

BOOL AnyPopup(void) { return FALSE; }
BOOL HiliteMenuItem(HWND h, HMENU m, UINT i, UINT f) { (void)h;(void)m;(void)i;(void)f; return TRUE; }
DWORD GetWinFlags(void) { return 0x0010 | 0x0020 | 0x0001; } /* WF_PMODE | WF_ENHANCED */
extern HRGN CreateRectRgn(int l, int t, int r, int b);
HMENU CreatePopupMenu(void) { return 0; }
HRGN CreateRectRgnIndirect(const RECT *rc) { return rc ? CreateRectRgn(rc->left, rc->top, rc->right, rc->bottom) : 0; }
void ShowScrollBar(HWND h, int bar, BOOL show) { (void)h;(void)bar;(void)show; }
UINT GetTempFileName(BYTE d, LPCSTR pfx, UINT u, LPSTR out) {
    (void)d;
    static UINT seq = 1;
    UINT id = u ? u : (seq++ + ((UINT)getpid() & 0x0FFFU));
    if (out) {
        snprintf(out, 256, "/tmp/%s%04x.tmp", pfx ? pfx : "crd", id & 0xFFFFU);
        if (u == 0) {
            int fd = open(out, O_CREAT | O_RDWR, 0600);
            if (fd < 0) return 0;
            close(fd);
        }
    }
    return id ? id : 1;
}

/* Registry / Comm stubs (no modem/Win16 registry on Linux) */
LONG RegOpenKey(DWORD k, LPCSTR sub, DWORD *out) { (void)k;(void)sub; if (out) *out = 0; return 1; }
LONG RegCloseKey(DWORD k) { (void)k; return 0; }
LONG RegEnumKey(DWORD k, DWORD i, LPSTR b, DWORD cb) { (void)k;(void)i;(void)b;(void)cb; return 1; }
LONG RegQueryValue(DWORD k, LPCSTR sub, LPSTR b, LONG *cb) { (void)k;(void)sub;(void)b;(void)cb; return 1; }
int OpenComm(LPCSTR d, UINT iq, UINT oq) { (void)d;(void)iq;(void)oq; return -1; }
int CloseComm(int cid) { (void)cid; return 0; }
int FlushComm(int cid, int q) { (void)cid;(void)q; return 0; }
int WriteComm(int cid, const void *b, int n) { (void)cid;(void)b;(void)n; return 0; }
int GetCommError(int cid, COMSTAT *cs) { (void)cid; if (cs) memset(cs, 0, sizeof(*cs)); return 0; }
int GetCommState(int cid, DCB *dcb) { (void)cid; if (dcb) memset(dcb, 0, sizeof(*dcb)); return -1; }
int SetCommState(const DCB *dcb) { (void)dcb; return -1; }

/* Common string helpers (lstrfns.c) */
LPSTR StrCpyN(LPSTR dst, LPCSTR src, int n) {
    if (!dst || n <= 0) return dst;
    if (!src) { dst[0] = '\0'; return dst; }
    strncpy(dst, src, (size_t)n - 1);
    dst[n - 1] = '\0';
    return dst;
}
LPSTR StrRChr(LPCSTR start, LPCSTR end, WORD ch) {
    if (!start) return NULL;
    LPCSTR p = end ? end : start + strlen(start);
    while (p > start) { --p; if ((unsigned char)*p == (unsigned char)ch) return (LPSTR)p; }
    return NULL;
}
LPSTR StrStr(LPSTR a, LPSTR b) { return (a && b) ? strstr(a, b) : NULL; }
LPSTR StrStrI(LPSTR a, LPSTR b) {
    if (!a || !b) return NULL;
    size_t n = strlen(b);
    for (char *p = a; *p; ++p) if (strncasecmp(p, b, n) == 0) return p;
    return NULL;
}
LPSTR StrRStr(LPSTR s, LPSTR last, LPSTR srch) {
    if (!s || !srch) return NULL;
    size_t n = strlen(srch);
    LPSTR end = last ? last : s + strlen(s);
    LPSTR best = NULL;
    for (char *p = s; p < end; ++p) if (strncmp(p, srch, n) == 0) best = p;
    return best;
}
LPSTR StrRStrI(LPSTR s, LPSTR last, LPSTR srch) {
    if (!s || !srch) return NULL;
    size_t n = strlen(srch);
    LPSTR end = last ? last : s + strlen(s);
    LPSTR best = NULL;
    for (char *p = s; p < end; ++p) if (strncasecmp(p, srch, n) == 0) best = p;
    return best;
}
