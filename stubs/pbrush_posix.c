/*
 * stubs/pbrush_posix.c - Minimal qutil.asm/stub.asm, real-GDI V* bitmap bridge
 * (replaces 1992 EMS/XMS bank-switching scoolvm.c), and OLE 1.0 server stubs
 * for the real compiled Windows 3.1 Paintbrush (apps/pbrush).
 */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "windows.h"
#include "ole.h"

void RepeatMove(void *dst, const void *src, UINT n) { if (dst && src && n) memmove(dst, src, n); }
void RepeatFill(void *dst, BYTE val, UINT n) { if (dst && n) memset(dst, val, n); }
int DeleteFile(LPCSTR path) { return (path && unlink(path) == 0) ? 0 : -1; }
int _lunlink(LPCSTR path) { return (path && unlink(path) == 0) ? 0 : -1; }
int SetCurrentDrive(int d) { (void)d; return 0; }
int GetTime(LPINT h, LPINT m, LPINT s, LPINT ms) {
    time_t now = time(NULL); struct tm *lt = localtime(&now);
    if (h) *h = lt ? lt->tm_hour : 0;
    if (m) *m = lt ? lt->tm_min : 0;
    if (s) *s = lt ? lt->tm_sec : 0;
    if (ms) *ms = 0;
    return 0;
}
int GetDate(LPINT y, LPINT m, LPINT d) {
    time_t now = time(NULL); struct tm *lt = localtime(&now);
    if (y) *y = lt ? lt->tm_year + 1900 : 1992;
    if (m) *m = lt ? lt->tm_mon + 1 : 1;
    if (d) *d = lt ? lt->tm_mday : 1;
    return 0;
}

/* ---- Real-GDI V* virtual bitmap bridge (replaces scoolvm.c disk/EMS paging) ---- */
typedef struct {
    HDC     hdc;
    HBITMAP hbm;
    HBITMAP hold;
} WynVBM;

static WynVBM g_vbms[32];

static int vbm_find(HANDLE h) {
    for (int i = 0; i < 32; ++i) {
        if (g_vbms[i].hdc && g_vbms[i].hdc == (HDC)h) return i;
    }
    return -1;
}

DWORD VCreateBitmap(int w, int h, BYTE planes, BYTE bpp, DWORD dwBkgd) {
    (void)planes; (void)bpp;
    int slot = -1;
    for (int i = 0; i < 32; ++i) if (!g_vbms[i].hdc) { slot = i; break; }
    if (slot < 0) return MAKELONG(0, 1); /* VBM_NOMEMSPACE */
    if (w <= 0) w = 1;
    if (h <= 0) h = 1;
    HDC hdc = CreateCompatibleDC(0);
    HBITMAP hbm = CreateCompatibleBitmap(0, w, h);
    if (!hdc || !hbm) {
        if (hdc) DeleteDC(hdc);
        if (hbm) DeleteObject(hbm);
        return MAKELONG(0, 1);
    }
    HBITMAP hold = SelectObject(hdc, hbm);
    HBRUSH br = CreateSolidBrush((COLORREF)dwBkgd);
    if (br) {
        HBRUSH obr = SelectObject(hdc, br);
        PatBlt(hdc, 0, 0, w, h, PATCOPY);
        SelectObject(hdc, obr);
        DeleteObject(br);
    }
    g_vbms[slot].hdc = hdc;
    g_vbms[slot].hbm = hbm;
    g_vbms[slot].hold = hold;
    return MAKELONG((WORD)hdc, 0);
}

HDC GetVCacheDC(HANDLE hVBM) {
    int i = vbm_find(hVBM);
    return (i >= 0) ? g_vbms[i].hdc : 0;
}

BOOL VPatBlt(HANDLE hVBM, int x, int y, int w, int h, DWORD rop) {
    HDC hdc = GetVCacheDC(hVBM);
    return hdc ? PatBlt(hdc, x, y, w, h, rop) : FALSE;
}

BOOL VBitBlt(HANDLE hDst, int x, int y, int w, int h, HANDLE hSrc, int sx, int sy, DWORD rop) {
    return BitBlt((HDC)hDst, x, y, w, h, (HDC)hSrc, sx, sy, rop);
}

extern BOOL StretchBlt(HDC hdcDest, int xDest, int yDest, int wDest, int hDest,
                       HDC hdcSrc, int xSrc, int ySrc, int wSrc, int hSrc, DWORD rop);
BOOL VStretchBlt(HANDLE hDst, int x, int y, int w, int h,
                 HANDLE hSrc, int sx, int sy, int sw, int sh, DWORD rop) {
    return StretchBlt((HDC)hDst, x, y, w, h, (HDC)hSrc, sx, sy, sw, sh, rop);
}

BOOL VDeleteObject(HANDLE hVBM) {
    int i = vbm_find(hVBM);
    if (i < 0) return FALSE;
    SelectObject(g_vbms[i].hdc, g_vbms[i].hold);
    DeleteObject(g_vbms[i].hbm);
    DeleteDC(g_vbms[i].hdc);
    memset(&g_vbms[i], 0, sizeof(g_vbms[i]));
    return TRUE;
}

void DiscardBand(void) {}

/* ---- Minimal Win16/GDI/OLE stubs needed to link Paintbrush ---- */
ATOM AddAtom(LPCSTR s) { (void)s; return 1; }
BOOL ClipCursor(const RECT *r) { (void)r; return TRUE; }
HDC CreateMetaFile(LPCSTR fn) { (void)fn; return 0; }
HANDLE CloseMetaFile(HDC hdc) { (void)hdc; return 0; }
HBRUSH CreateHatchBrush(int st, COLORREF cr) { (void)st; return CreateSolidBrush(cr); }
HBRUSH CreatePatternBrush(HBITMAP hbm) { (void)hbm; return GetStockObject(LTGRAY_BRUSH); }
HRGN CreatePolygonRgn(const POINT *pts, int n, int mode) { (void)pts;(void)n;(void)mode; return 0; }
BOOL DPtoLP(HDC hdc, POINT *pts, int n) { (void)hdc;(void)pts;(void)n; return TRUE; }
BOOL LPtoDP(HDC hdc, POINT *pts, int n) { (void)hdc;(void)pts;(void)n; return TRUE; }
int EnumObjects(HDC hdc, int type, FARPROC cb, LPARAM lp) { (void)hdc;(void)type;(void)cb;(void)lp; return 0; }
BOOL EqualRect(const RECT *a, const RECT *b) {
    return a && b && a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}
int ExcludeClipRect(HDC hdc, int l, int t, int r, int b) { (void)hdc;(void)l;(void)t;(void)r;(void)b; return 1; }
BOOL ExtFloodFill(HDC hdc, int x, int y, COLORREF cr, UINT type) { (void)hdc;(void)x;(void)y;(void)cr;(void)type; return TRUE; }
void FastWindowFrame(HDC hdc, const RECT *rc, int x, int y, DWORD rop) { (void)hdc;(void)rc;(void)x;(void)y;(void)rop; }
DWORD GetBrushOrg(HDC hdc) { (void)hdc; return 0; }
BOOL GetCharABCWidths(HDC hdc, UINT first, UINT last, LPABC abc) {
    (void)hdc;
    if (!abc) return FALSE;
    for (UINT i = first; i <= last; ++i) {
        abc[i - first].abcA = 0;
        abc[i - first].abcB = 7;
        abc[i - first].abcC = 0;
    }
    return TRUE;
}
int GetClipBox(HDC hdc, LPRECT rc) {
    if (rc) SetRect(rc, 0, 0, 1280, 720);
    (void)hdc;
    return 1;
}
int GetDIBits(HDC hdc, HBITMAP hbm, UINT start, UINT lines, void *bits, LPBITMAPINFO bmi, UINT usage) {
    (void)hdc;(void)hbm;(void)start;(void)lines;(void)bits;(void)bmi;(void)usage;
    return 0;
}
int SetDIBits(HDC hdc, HBITMAP hbm, UINT start, UINT lines, const void *bits, const BITMAPINFO *bmi, UINT usage) {
    (void)hdc;(void)hbm;(void)start;(void)lines;(void)bits;(void)bmi;(void)usage;
    return 0;
}
int StretchDIBits(HDC hdc, int x, int y, int w, int h, int sx, int sy, int sw, int sh,
                  const void *bits, const BITMAPINFO *bmi, UINT usage, DWORD rop) {
    (void)hdc;(void)x;(void)y;(void)w;(void)h;(void)sx;(void)sy;(void)sw;(void)sh;
    (void)bits;(void)bmi;(void)usage;(void)rop;
    return 0;
}
UINT GetMenuState(HMENU m, UINT id, UINT flags) { (void)m;(void)id;(void)flags; return 0; }
UINT GetTempFileName(BYTE d, LPCSTR pfx, UINT u, LPSTR out) {
    (void)d;
    static UINT seq = 1;
    UINT id = u ? u : (seq++ + ((UINT)getpid() & 0x0FFFU));
    if (out) {
        snprintf(out, 256, "/tmp/%s%04x.tmp", pfx ? pfx : "pbr", id & 0xFFFFU);
        if (u == 0) {
            int fd = open(out, O_CREAT | O_RDWR, 0600);
            if (fd < 0) return 0;
            close(fd);
        }
    }
    return id ? id : 1;
}
DWORD GetWinFlags(void) { return 0x0010 | 0x0020 | 0x0001; }
void GlobalNotify(FARPROC p) { (void)p; }
LPVOID LockSegment(UINT s) { (void)s; return NULL; }
void UnlockSegment(UINT s) { (void)s; }
int SelectClipRgn(HDC hdc, HRGN rgn) { (void)hdc;(void)rgn; return 1; }
LONG SetBitmapBits(HBITMAP hbm, DWORD cb, const void *bits) { (void)hbm;(void)cb;(void)bits; return 0; }
DWORD SetBitmapDimension(HBITMAP hbm, int w, int h) { (void)hbm; return MAKELONG(w, h); }
int SetPolyFillMode(HDC hdc, int mode) { (void)hdc; return mode; }
int SetStretchBltMode(HDC hdc, int mode) { (void)hdc; return mode; }
BOOL TrackPopupMenu(HMENU m, UINT f, int x, int y, int r, HWND h, const RECT *rc) {
    (void)m;(void)f;(void)x;(void)y;(void)r;(void)h;(void)rc;
    return FALSE;
}

/* OLE 1.0 server + Registry stubs */
OLESTATUS OleRegisterServer(LPCSTR cls, LPOLESERVER s, LHSERVER *lh, HINSTANCE hi, UINT use) {
    (void)cls;(void)s;(void)hi;(void)use; if (lh) *lh = 1; return OLE_OK;
}
OLESTATUS OleRegisterServerDoc(LHSERVER s, LPCSTR n, LPOLESERVERDOC d, LHSERVERDOC *lh) {
    (void)s;(void)n;(void)d; if (lh) *lh = 1; return OLE_OK;
}
OLESTATUS OleRenameServerDoc(LHSERVERDOC d, LPCSTR n) { (void)d;(void)n; return OLE_OK; }
OLESTATUS OleRevokeServer(LHSERVER s) { (void)s; return OLE_OK; }
OLESTATUS OleRevokeServerDoc(LHSERVERDOC d) { (void)d; return OLE_OK; }
OLESTATUS OleSavedServerDoc(LHSERVERDOC d) { (void)d; return OLE_OK; }
LONG RegCreateKey(DWORD k, LPCSTR sub, DWORD *out) { (void)k;(void)sub; if (out) *out = 0; return 1; }
LONG RegCloseKey(DWORD k) { (void)k; return 0; }
LONG RegQueryValue(DWORD k, LPCSTR sub, LPSTR b, LONG *cb) { (void)k;(void)sub;(void)b;(void)cb; return 1; }
LONG RegSetValue(DWORD k, LPCSTR sub, DWORD t, LPCSTR d, DWORD cb) { (void)k;(void)sub;(void)t;(void)d;(void)cb; return 1; }
