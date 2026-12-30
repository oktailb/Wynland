/* Minimal Win16/OLE compat stubs for original sonic/soundrec (replaces math.asm & hmemcpy.asm). */
#include <stdint.h>
#include <string.h>
#include "windows.h"
#include "ole.h"

LONG muldiv32(LONG lNumber, LONG lNumerator, LONG lDenominator) {
    if (lDenominator == 0) return 0;
    int64_t num = (int64_t)lNumber * (int64_t)lNumerator;
    int64_t den = (int64_t)lDenominator;
    if ((num >= 0 && den > 0) || (num <= 0 && den < 0)) {
        return (LONG)((num + den / 2) / den);
    }
    return (LONG)((num - den / 2) / den);
}

void MemCopy(void *dst, const void *src, DWORD cb) {
    if (dst && src && cb > 0) memmove(dst, src, (size_t)cb);
}

LPARAM MAKELPARAM(WORD l, WORD h) {
    return (LPARAM)(((DWORD)l & 0xFFFFU) | (((DWORD)h & 0xFFFFU) << 16));
}

int SetStretchBltMode(HDC hdc, int nStretchMode) { (void)hdc; (void)nStretchMode; return 1; }
HBRUSH CreatePatternBrush(HBITMAP hbmp) { (void)hbmp; return GetStockObject(LTGRAY_BRUSH); }
LONG RegQueryValue(DWORD h, LPCSTR k, LPSTR v, LONG *n) { (void)h; (void)k; if (v && n && *n > 0) v[0] = 0; return 2; }
LONG RegSetValue(DWORD h, LPCSTR k, DWORD t, LPCSTR d, DWORD c) { (void)h; (void)k; (void)t; (void)d; (void)c; return 0; }
LONG RegCloseKey(DWORD h) { (void)h; return 0; }
LONG RegCreateKey(DWORD h, LPCSTR k, DWORD *out) { (void)h; (void)k; if (out) *out = 1; return 0; }
LONG RegOpenKey(DWORD h, LPCSTR k, DWORD *out) { (void)h; (void)k; (void)out; return 2; }

OLESTATUS OleRegisterServer(LPCSTR a, LPOLESERVER s, LHSERVER *lh, HINSTANCE hi, UINT u) {
    (void)a; (void)s; (void)hi; (void)u;
    if (lh) *lh = 1;
    return OLE_OK;
}
OLESTATUS OleRevokeServer(LHSERVER lh) { (void)lh; return OLE_OK; }
OLESTATUS OleRegisterServerDoc(LHSERVER lh, LPCSTR n, LPOLESERVERDOC d, LHSERVERDOC *lhd) {
    (void)lh; (void)n; (void)d;
    if (lhd) *lhd = 1;
    return OLE_OK;
}
OLESTATUS OleRevokeServerDoc(LHSERVERDOC lhd) { (void)lhd; return OLE_OK; }
OLESTATUS OleRenameServerDoc(LHSERVERDOC lhd, LPCSTR n) { (void)lhd; (void)n; return OLE_OK; }
OLESTATUS OleSavedServerDoc(LHSERVERDOC lhd) { (void)lhd; return OLE_OK; }
OLESTATUS OleRevertServerDoc(LHSERVERDOC lhd) { (void)lhd; return OLE_OK; }
OLESTATUS OleBlockServer(LHSERVER lh) { (void)lh; return OLE_OK; }
OLESTATUS OleUnblockServer(LHSERVER lh, BOOL *f) { (void)lh; if (f) *f = FALSE; return OLE_OK; }
OLESTATUS OleRegisterClientDoc(LPCSTR a, LPCSTR b, LONG c, LHCLIENTDOC *d) { (void)a; (void)b; (void)c; if (d) *d = 0; return OLE_OK; }
OLESTATUS OleRevokeClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleRenameClientDoc(LHCLIENTDOC d, LPCSTR n) { (void)d; (void)n; return OLE_OK; }
OLESTATUS OleSavedClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleRevertClientDoc(LHCLIENTDOC d) { (void)d; return OLE_OK; }
BOOL      OleIsDcMeta(HDC hdc) { (void)hdc; return FALSE; }
char aszNull[] = "";
HDC CreateMetaFile(LPCSTR fn) { (void)fn; return 0; }
HGLOBAL CloseMetaFile(HDC hdc) { (void)hdc; return 0; }
BOOL SetMessageQueue(int n) { (void)n; return TRUE; }
OLESTATUS OleRequestData(LPOLEOBJECT o, OLECLIPFORMAT cf) { (void)o; (void)cf; return OLE_OK; }
