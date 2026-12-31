#ifndef WYN_WINDOWS_H
#define WYN_WINDOWS_H

#ifndef RC_INVOKED
#include <stdint.h>
#include <stddef.h>
#include <stdarg.h>
#endif
#include "wyn_compat.h"

#ifdef __cplusplus
extern "C" {
#endif

/* In Win16 C, NULL is 0 so integer HANDLE/HWND/HMENU comparisons compile cleanly. */
#ifdef NULL
#undef NULL
#endif
#define NULL 0

#ifndef FALSE
#define FALSE 0
#endif
#ifndef TRUE
#define TRUE 1
#endif

#ifndef CONST
#define CONST const
#endif
#ifndef VOID
#define VOID void
#endif

#ifndef RC_INVOKED
/* Core scalar types matching Win16 ABI widths for binary structures (DIB/ICO/etc.). */
typedef uint8_t   BYTE;
typedef uint16_t  WORD;
typedef uint32_t  DWORD;
typedef int32_t   LONG;
typedef int16_t   SHORT;
typedef int       INT;
typedef unsigned int UINT;
typedef int       BOOL;
typedef char      CHAR;
typedef unsigned char UCHAR;
typedef uint16_t  ATOM;
typedef float     FLOAT;
typedef double    DOUBLE;

typedef BYTE     *PBYTE;
typedef BYTE     *LPBYTE;
typedef WORD     *PWORD;
typedef WORD     *LPWORD;
typedef DWORD    *PDWORD;
typedef DWORD    *LPDWORD;
typedef LONG     *PLONG;
typedef LONG     *LPLONG;
typedef INT      *PINT;
typedef INT      *LPINT;
typedef UINT     *PUINT;
typedef UINT     *LPUINT;
typedef BOOL     *PBOOL;
typedef BOOL     *LPBOOL;
typedef CHAR     *PSTR;
typedef CHAR     *LPSTR;
typedef const CHAR *LPCSTR;
typedef CHAR     *NPSTR;
typedef void     *PVOID;
typedef void     *LPVOID;
typedef const void *LPCVOID;

/* Compact integer handles (never raw 64-bit pointers) managed by libwyn31. */
typedef uint32_t  HANDLE;
typedef HANDLE   *PHANDLE;
typedef HANDLE   *LPHANDLE;
typedef HANDLE    HINSTANCE;
typedef HANDLE    HMODULE;
typedef HANDLE    HWND;
typedef HANDLE    HDC;
typedef HANDLE    HGDIOBJ;
typedef HANDLE    HBITMAP;
typedef HANDLE    HPEN;
typedef HANDLE    HBRUSH;
typedef HANDLE    HFONT;
typedef HANDLE    HPALETTE;
typedef HANDLE    HRGN;
typedef HANDLE    HICON;
typedef HANDLE    HCURSOR;
typedef HANDLE    HMETAFILE;
typedef HANDLE    HMENU;
typedef HANDLE    HACCEL;
typedef HANDLE    HRSRC;
typedef HANDLE    HGLOBAL;
typedef HANDLE    HLOCAL;
typedef HANDLE    HTASK;
typedef HANDLE    HFILE;
typedef HGLOBAL   GLOBALHANDLE;
typedef HLOCAL    LOCALHANDLE;

typedef WORD      WPARAM;
typedef intptr_t  LPARAM;
typedef long      LRESULT;
typedef DWORD     COLORREF;

typedef long      (*WNDPROC)(HWND, unsigned int, WORD, LPARAM);
typedef BOOL      (*DLGPROC)(HWND, unsigned int, WORD, LPARAM);
typedef long      (*HOOKPROC)(int, WPARAM, LPARAM);
typedef long      (*FARPROC)(void);
typedef void      (*TIMERPROC)(HWND, unsigned int, UINT, DWORD);

/* Bit/word/resource helper macros. */
#define MAKEWORD(a, b)      ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b))) << 8))
#define MAKELONG(a, b)      ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#define LOWORD(l)           ((WORD)((DWORD)(l) & 0xffffU))
#define HIWORD(l)           ((WORD)(((DWORD)(l) >> 16) & 0xffffU))
#define LOBYTE(w)           ((BYTE)((WORD)(w) & 0xffU))
#define HIBYTE(w)           ((BYTE)(((WORD)(w) >> 8) & 0xffU))
#ifndef RC_INVOKED
#define MAKEPOINT(l)        ((POINT){ (short)LOWORD(l), (short)HIWORD(l) })
#endif
#define RGB(r, g, b)        ((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define PALETTERGB(r, g, b) (0x02000000UL | RGB(r, g, b))
#define GetRValue(rgb)      ((BYTE)(rgb))
#define GetGValue(rgb)      ((BYTE)(((WORD)(rgb)) >> 8))
#define GetBValue(rgb)      ((BYTE)((rgb) >> 16))
#define MAKEINTRESOURCE(i)  ((LPSTR)((uintptr_t)(WORD)(i)))
#define MAKEINTATOM(i)      ((LPSTR)((uintptr_t)(WORD)(i)))
#define IS_INTRESOURCE(p)   (((uintptr_t)(p) >> 16) == 0)

#define DECLARE_HANDLE(name) typedef HANDLE name
#endif /* !RC_INVOKED */

/* Standard resource types. */
#define RT_CURSOR       MAKEINTRESOURCE(1)
#define RT_BITMAP       MAKEINTRESOURCE(2)
#define RT_ICON         MAKEINTRESOURCE(3)
#define RT_MENU         MAKEINTRESOURCE(4)
#define RT_DIALOG       MAKEINTRESOURCE(5)
#define RT_STRING       MAKEINTRESOURCE(6)
#define RT_FONTDIR      MAKEINTRESOURCE(7)
#define RT_FONT         MAKEINTRESOURCE(8)
#define RT_ACCELERATOR  MAKEINTRESOURCE(9)
#define RT_RCDATA       MAKEINTRESOURCE(10)
#define RT_GROUP_CURSOR MAKEINTRESOURCE(12)
#define RT_GROUP_ICON   MAKEINTRESOURCE(14)
#define RT_VERSION      MAKEINTRESOURCE(16)

#ifndef RC_INVOKED
/* Geometry & message structures. */
typedef struct tagPOINT {
    int x;
    int y;
} POINT, *PPOINT, *NPPOINT, *LPPOINT;

typedef struct tagSIZE {
    int cx;
    int cy;
} SIZE, *PSIZE, *LPSIZE;

typedef struct tagRECT {
    int left;
    int top;
    int right;
    int bottom;
} RECT, *PRECT, *NPRECT, *LPRECT;

typedef struct tagMSG {
    HWND     hwnd;
    UINT     message;
    WPARAM   wParam;
    LPARAM   lParam;
    DWORD    time;
    POINT    pt;
} MSG, *PMSG, *LPMSG;

typedef struct tagWNDCLASS {
    UINT     style;
    WNDPROC  lpfnWndProc;
    int      cbClsExtra;
    int      cbWndExtra;
    HINSTANCE hInstance;
    HICON    hIcon;
    HCURSOR  hCursor;
    HBRUSH   hbrBackground;
    LPCSTR   lpszMenuName;
    LPCSTR   lpszClassName;
} WNDCLASS, *PWNDCLASS, *LPWNDCLASS;

typedef struct tagPAINTSTRUCT {
    HDC      hdc;
    BOOL     fErase;
    RECT     rcPaint;
    BOOL     fRestore;
    BOOL     fIncUpdate;
    BYTE     rgbReserved[16];
} PAINTSTRUCT, *PPAINTSTRUCT, *LPPAINTSTRUCT;

typedef struct tagCREATESTRUCT {
    LPVOID    lpCreateParams;
    HINSTANCE hInstance;
    HMENU     hMenu;
    HWND      hwndParent;
    int       cy;
    int       cx;
    int       y;
    int       x;
    LONG      style;
    LPCSTR    lpszName;
    LPCSTR    lpszClass;
    DWORD     dwExStyle;
} CREATESTRUCT, *LPCREATESTRUCT;

typedef struct tagACCEL {
    BYTE fVirt;
    WORD key;
    WORD cmd;
} ACCEL, *LPACCEL;

/* Packed Win16 DIB / bitmap structures matching exact on-disc byte layout. */
typedef struct __attribute__((packed)) tagRGBQUAD {
    BYTE rgbBlue;
    BYTE rgbGreen;
    BYTE rgbRed;
    BYTE rgbReserved;
} RGBQUAD, *LPRGBQUAD;

typedef struct __attribute__((packed)) tagBITMAPFILEHEADER {
    WORD  bfType;
    DWORD bfSize;
    WORD  bfReserved1;
    WORD  bfReserved2;
    DWORD bfOffBits;
} BITMAPFILEHEADER, *LPBITMAPFILEHEADER;

typedef struct __attribute__((packed)) tagBITMAPINFOHEADER {
    DWORD biSize;
    LONG  biWidth;
    LONG  biHeight;
    WORD  biPlanes;
    WORD  biBitCount;
    DWORD biCompression;
    DWORD biSizeImage;
    LONG  biXPelsPerMeter;
    LONG  biYPelsPerMeter;
    DWORD biClrUsed;
    DWORD biClrImportant;
} BITMAPINFOHEADER, *LPBITMAPINFOHEADER;

typedef struct __attribute__((packed)) tagBITMAPINFO {
    BITMAPINFOHEADER bmiHeader;
    RGBQUAD          bmiColors[1];
} BITMAPINFO, *LPBITMAPINFO;

typedef struct tagBITMAP {
    int    bmType;
    int    bmWidth;
    int    bmHeight;
    int    bmWidthBytes;
    BYTE   bmPlanes;
    BYTE   bmBitsPixel;
    LPVOID bmBits;
} BITMAP, *PBITMAP, *LPBITMAP;

typedef struct tagLOGBRUSH {
    UINT     lbStyle;
    COLORREF lbColor;
    int      lbHatch;
} LOGBRUSH, *PLOGBRUSH, *LPLOGBRUSH;

typedef struct tagLOGPEN {
    UINT     lopnStyle;
    POINT    lopnWidth;
    COLORREF lopnColor;
} LOGPEN, *PLOGPEN, *LPLOGPEN;

typedef struct tagTEXTMETRIC {
    int  tmHeight;
    int  tmAscent;
    int  tmDescent;
    int  tmInternalLeading;
    int  tmExternalLeading;
    int  tmAveCharWidth;
    int  tmMaxCharWidth;
    int  tmWeight;
    BYTE tmItalic;
    BYTE tmUnderlined;
    BYTE tmStruckOut;
    BYTE tmFirstChar;
    BYTE tmLastChar;
    BYTE tmDefaultChar;
    BYTE tmBreakChar;
    BYTE tmPitchAndFamily;
    BYTE tmCharSet;
    int  tmOverhang;
    int  tmDigitizedAspectX;
    int  tmDigitizedAspectY;
} TEXTMETRIC, *PTEXTMETRIC, *LPTEXTMETRIC;

typedef struct tagLOGFONT {
    int  lfHeight;
    int  lfWidth;
    int  lfEscapement;
    int  lfOrientation;
    int  lfWeight;
    BYTE lfItalic;
    BYTE lfUnderline;
    BYTE lfStrikeOut;
    BYTE lfCharSet;
    BYTE lfOutPrecision;
    BYTE lfClipPrecision;
    BYTE lfQuality;
    BYTE lfPitchAndFamily;
    CHAR lfFaceName[32];
} LOGFONT, *PLOGFONT, *LPLOGFONT;

typedef struct tagOUTLINETEXTMETRIC {
    UINT       otmSize;
    TEXTMETRIC otmTextMetrics;
    BYTE       otmFiller;
    BYTE       otmPanoseNumber[10];
    UINT       otmfsSelection;
    UINT       otmfsType;
    int        otmsCharSlopeRise;
    int        otmsCharSlopeRun;
    int        otmItalicAngle;
    UINT       otmEMSquare;
    int        otmAscent;
    int        otmDescent;
    UINT       otmLineGap;
    UINT       otmsCapEmHeight;
    UINT       otmsXHeight;
    RECT       otmrcFontBox;
    int        otmMacAscent;
    int        otmMacDescent;
    UINT       otmMacLineGap;
    UINT       otmusMinimumPPEM;
    POINT      otmptSubscriptSize;
    POINT      otmptSubscriptOffset;
    POINT      otmptSuperscriptSize;
    POINT      otmptSuperscriptOffset;
    UINT       otmsStrikeoutSize;
    int        otmsStrikeoutPosition;
    int        otmsUnderscorePosition;
    int        otmsUnderscoreSize;
    PSTR       otmpFamilyName;
    PSTR       otmpFaceName;
    PSTR       otmpStyleName;
    PSTR       otmpFullName;
} OUTLINETEXTMETRIC, *POUTLINETEXTMETRIC, *LPOUTLINETEXTMETRIC;
#endif /* !RC_INVOKED */

#define BI_RGB        0UL
#define BI_RLE8       1UL
#define BI_RLE4       2UL
#define DIB_RGB_COLORS 0
#define DIB_PAL_COLORS 1
#define CBM_INIT      0x0004L

/* Raster ops & ROP2. */
#define SRCCOPY       0x00CC0020L
#define SRCPAINT      0x00EE0086L
#define SRCAND        0x008800C6L
#define SRCINVERT     0x00660046L
#define SRCERASE      0x00440328L
#define NOTSRCCOPY    0x00330008L
#define PATCOPY       0x00F00021L
#define PATINVERT     0x005A0049L
#define DSTINVERT     0x00550009L
#define BLACKNESS     0x00000042L
#define WHITENESS     0x00FF0062L

#define R2_BLACK        1
#define R2_NOTMERGEPEN  2
#define R2_MASKNOTPEN   3
#define R2_NOTCOPYPEN   4
#define R2_MASKPENNOT   5
#define R2_NOT          6
#define R2_XORPEN       7
#define R2_NOTMASKPEN   8
#define R2_MASKPEN      9
#define R2_NOTXORPEN    10
#define R2_NOP          11
#define R2_MERGENOTPEN  12
#define R2_COPYPEN      13
#define R2_MERGEPENNOT  14
#define R2_MERGEPEN     15
#define R2_WHITE        16

/* Stock objects. */
#define WHITE_BRUSH         0
#define LTGRAY_BRUSH        1
#define GRAY_BRUSH          2
#define DKGRAY_BRUSH        3
#define BLACK_BRUSH         4
#define NULL_BRUSH          5
#define HOLLOW_BRUSH        NULL_BRUSH
#define WHITE_PEN           6
#define BLACK_PEN           7
#define NULL_PEN            8
#define OEM_FIXED_FONT      10
#define ANSI_FIXED_FONT     11
#define ANSI_VAR_FONT       12
#define SYSTEM_FONT         13
#define DEVICE_DEFAULT_FONT 14
#define DEFAULT_PALETTE     15
#define SYSTEM_FIXED_FONT   16

/* Pen & brush styles. */
#define PS_SOLID       0
#define PS_DASH        1
#define PS_DOT         2
#define PS_DASHDOT     3
#define PS_DASHDOTDOT  4
#define PS_NULL        5
#define PS_INSIDEFRAME 6

#define BS_SOLID       0
#define BS_NULL        1
#define BS_HOLLOW      BS_NULL
#define BS_HATCHED     2
#define BS_PATTERN     3

/* Font weights / charsets / families. */
#define FW_DONTCARE         0
#define FW_THIN             100
#define FW_EXTRALIGHT       200
#define FW_LIGHT            300
#define FW_NORMAL           400
#define FW_MEDIUM           500
#define FW_SEMIBOLD         600
#define FW_BOLD             700
#define FW_EXTRABOLD        800
#define FW_HEAVY            900
#define ANSI_CHARSET        0
#define DEFAULT_CHARSET     1
#define SYMBOL_CHARSET      2
#define OEM_CHARSET         255
#define OUT_DEFAULT_PRECIS  0
#define CLIP_DEFAULT_PRECIS 0
#define DEFAULT_QUALITY     0
#define DRAFT_QUALITY       1
#define PROOF_QUALITY       2
#define DEFAULT_PITCH       0
#define FIXED_PITCH         1
#define VARIABLE_PITCH      2
#define FF_DONTCARE         (0<<4)
#define FF_ROMAN            (1<<4)
#define FF_SWISS            (2<<4)
#define FF_MODERN           (3<<4)
#define FF_SCRIPT           (4<<4)
#define FF_DECORATIVE       (5<<4)

/* Background modes & DrawText flags. */
#define TRANSPARENT 1
#define OPAQUE      2

#define DT_TOP             0x0000
#define DT_LEFT            0x0000
#define DT_CENTER          0x0001
#define DT_RIGHT           0x0002
#define DT_VCENTER         0x0004
#define DT_BOTTOM          0x0008
#define DT_WORDBREAK       0x0010
#define DT_SINGLELINE      0x0020
#define DT_EXPANDTABS      0x0040
#define DT_NOCLIP          0x0100
#define DT_NOPREFIX        0x0800

#define TA_LEFT            0
#define TA_RIGHT           2
#define TA_CENTER          6
#define TA_TOP             0
#define TA_BOTTOM          8
#define TA_BASELINE        24

/* DeviceCaps indices. */
#define HORZSIZE      4
#define VERTSIZE      6
#define HORZRES       8
#define VERTRES       10
#define BITSPIXEL     12
#define PLANES        14
#define NUMCOLORS     24
#define LOGPIXELSX    88
#define LOGPIXELSY    90
#define SIZEPALETTE   104
#define RASTERCAPS    38

/* Class styles. */
#define CS_VREDRAW     0x0001
#define CS_HREDRAW     0x0002
#define CS_DBLCLKS     0x0008
#define CS_OWNDC       0x0020
#define CS_CLASSDC     0x0040
#define CS_PARENTDC    0x0080
#define CS_NOCLOSE     0x0200
#define CS_SAVEBITS    0x0800
#define CS_BYTEALIGNCLIENT 0x1000
#define CS_BYTEALIGNWINDOW 0x2000

/* Window styles. */
#define WS_OVERLAPPED   0x00000000L
#define WS_POPUP        0x80000000L
#define WS_CHILD        0x40000000L
#define WS_MINIMIZE     0x20000000L
#define WS_VISIBLE      0x10000000L
#define WS_DISABLED     0x08000000L
#define WS_CLIPSIBLINGS 0x04000000L
#define WS_CLIPCHILDREN 0x02000000L
#define WS_MAXIMIZE     0x01000000L
#define WS_CAPTION      0x00C00000L
#define WS_BORDER       0x00800000L
#define WS_DLGFRAME     0x00400000L
#define WS_VSCROLL      0x00200000L
#define WS_HSCROLL      0x00100000L
#define WS_SYSMENU      0x00080000L
#define WS_THICKFRAME   0x00040000L
#define WS_GROUP        0x00020000L
#define WS_TABSTOP      0x00010000L
#define WS_MINIMIZEBOX  0x00020000L
#define WS_MAXIMIZEBOX  0x00010000L
#define WS_TILED        WS_OVERLAPPED
#define WS_ICONIC       WS_MINIMIZE
#define WS_SIZEBOX      WS_THICKFRAME
#define WS_OVERLAPPEDWINDOW (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)
#define WS_TILEDWINDOW      WS_OVERLAPPEDWINDOW
#define WS_POPUPWINDOW  (WS_POPUP | WS_BORDER | WS_SYSMENU)
#define WS_CHILDWINDOW  WS_CHILD

#define CW_USEDEFAULT   ((int)0x8000)

/* Control styles. */
#define BS_PUSHBUTTON      0x0000L
#define BS_DEFPUSHBUTTON   0x0001L
#define BS_CHECKBOX        0x0002L
#define BS_AUTOCHECKBOX    0x0003L
#define BS_RADIOBUTTON     0x0004L
#define BS_3STATE          0x0005L
#define BS_AUTO3STATE      0x0006L
#define BS_GROUPBOX        0x0007L
#define BS_USERBUTTON      0x0008L
#define BS_AUTORADIOBUTTON 0x0009L
#define BS_OWNERDRAW       0x000BL
#define BS_LEFTTEXT        0x0020L

#define SS_LEFT            0x0000L
#define SS_CENTER          0x0001L
#define SS_RIGHT           0x0002L
#define SS_ICON            0x0003L
#define SS_BLACKRECT       0x0004L
#define SS_GRAYRECT        0x0005L
#define SS_WHITERECT       0x0006L
#define SS_BLACKFRAME      0x0007L
#define SS_GRAYFRAME       0x0008L
#define SS_WHITEFRAME      0x0009L
#define SS_SIMPLE          0x000BL
#define SS_LEFTNOWORDWRAP  0x000CL
#define SS_NOPREFIX        0x0080L

#define ES_LEFT            0x0000L
#define ES_CENTER          0x0001L
#define ES_RIGHT           0x0002L
#define ES_MULTILINE       0x0004L
#define ES_UPPERCASE       0x0008L
#define ES_LOWERCASE       0x0010L
#define ES_PASSWORD        0x0020L
#define ES_AUTOVSCROLL     0x0040L
#define ES_AUTOHSCROLL     0x0080L
#define ES_NOHIDESEL       0x0100L
#define ES_OEMCONVERT      0x0400L
#define ES_READONLY        0x0800L

#define LBS_NOTIFY         0x0001L
#define LBS_SORT           0x0002L
#define LBS_NOREDRAW       0x0004L
#define LBS_MULTIPLESEL    0x0008L
#define LBS_OWNERDRAWFIXED 0x0010L
#define LBS_OWNERDRAWVARIABLE 0x0020L
#define LBS_HASSTRINGS     0x0040L
#define LBS_USETABSTOPS    0x0080L
#define LBS_NOINTEGRALHEIGHT 0x0100L
#define LBS_MULTICOLUMN    0x0200L
#define LBS_WANTKEYBOARDINPUT 0x0400L
#define LBS_EXTENDEDSEL    0x0800L
#define LBS_DISABLENOSCROLL 0x1000L
#define LBS_STANDARD       (LBS_NOTIFY | LBS_SORT | WS_VSCROLL | WS_BORDER)

#define DS_MODALFRAME      0x0080L
#define DS_SETFONT         0x0040L
#define DS_SYSMODAL        0x0002L
#define DS_ABSALIGN        0x0001L

/* Window messages. */
#define WM_NULL            0x0000
#define WM_CREATE          0x0001
#define WM_DESTROY         0x0002
#define WM_MOVE            0x0003
#define WM_SIZE            0x0005
#define WM_ACTIVATE        0x0006
#define WM_SETFOCUS        0x0007
#define WM_KILLFOCUS       0x0008
#define WM_ENABLE          0x000A
#define WM_SETREDRAW       0x000B
#define WM_SETTEXT         0x000C
#define WM_GETTEXT         0x000D
#define WM_GETTEXTLENGTH   0x000E
#define WM_PAINT           0x000F
#define WM_CLOSE           0x0010
#define WM_QUERYENDSESSION 0x0011
#define WM_QUIT            0x0012
#define WM_QUERYOPEN       0x0013
#define WM_ERASEBKGND      0x0014
#define WM_SYSCOLORCHANGE  0x0015
#define WM_ENDSESSION      0x0016
#define WM_SHOWWINDOW      0x0018
#define WM_CTLCOLOR        0x0019
#define WM_CTLCOLOR_MSGBOX 0
#define CTLCOLOR_MSGBOX    0
#define CTLCOLOR_EDIT      1
#define CTLCOLOR_LISTBOX   2
#define CTLCOLOR_BTN       3
#define CTLCOLOR_DLG       4
#define CTLCOLOR_SCROLLBAR 5
#define CTLCOLOR_STATIC    6
#define WM_WININICHANGE    0x001A
#define WM_NCDESTROY       0x0082
#define WM_DEVMODECHANGE   0x001B
#define WM_TIMECHANGE      0x001E
#define WM_ICONERASEBKGND  0x0027
#define WM_COMPAREITEM     0x0039
#define WM_CHARTOITEM      0x002F
#define WM_VKEYTOITEM      0x002E
#define WM_LBTRACKPOINT    0x0131
#define WM_DRAGLOOP        0x022D
#define WM_DRAGSELECT      0x022E
#define WM_DRAGMOVE        0x022F
#define WM_FILESYSCHANGE   0x0034
#define WM_MOUSEACTIVATE   0x0021
#define WM_PARENTNOTIFY    0x0210
#define WM_QUERYDRAGICON   0x0037
#define WM_NCHITTEST       0x0084
#define WM_NCLBUTTONDOWN   0x00A1
#define WM_NCLBUTTONDBLCLK 0x00A3
#define WM_NCRBUTTONDOWN   0x00A4
#define WM_NCRBUTTONUP     0x00A5
#define WM_NCMBUTTONDOWN   0x00A7
#define MA_ACTIVATE        1
#define MA_NOACTIVATE      3
#define HTCLIENT           1
#define HTCAPTION          2
#define WM_ACTIVATEAPP     0x001C
#define WM_SETFONT         0x0030
#define WM_GETFONT         0x0031
#define WM_GETMINMAXINFO   0x0024
#define WM_COMMAND         0x0111
#define WM_SYSCOMMAND      0x0112
#define WM_TIMER           0x0113
#define WM_HSCROLL         0x0114
#define WM_VSCROLL         0x0115
#define WM_INITMENU        0x0116
#define WM_INITMENUPOPUP   0x0117
#define WM_MENUSELECT      0x011F
#define WM_MENUCHAR        0x0120
#define WM_ENTERIDLE       0x0121
#define WM_ENTERMENULOOP   0x0211
#define WM_EXITMENULOOP    0x0212
#define WM_KEYDOWN         0x0100
#define WM_KEYUP           0x0101
#define WM_CHAR            0x0102
#define WM_DEADCHAR        0x0103
#define WM_SYSKEYDOWN      0x0104
#define WM_SYSKEYUP        0x0105
#define WM_SYSCHAR         0x0106
#define WM_INITDIALOG      0x0110
#define WM_CUT             0x0300
#define WM_COPY            0x0301
#define WM_PASTE           0x0302
#define WM_CLEAR           0x0303
#define WM_UNDO            0x0304
#define WM_RENDERFORMAT    0x0305
#define WM_RENDERALLFORMATS 0x0306
#define WM_DESTROYCLIPBOARD 0x0307
#define WM_DRAWCLIPBOARD   0x0308
#define WM_PAINTCLIPBOARD  0x0309
#define WM_VSCROLLCLIPBOARD 0x030A
#define WM_SIZECLIPBOARD   0x030B
#define WM_ASKCBFORMATNAME 0x030C
#define WM_CHANGECBCHAIN   0x030D
#define WM_HSCROLLCLIPBOARD 0x030E
#define WM_QUERYNEWPALETTE 0x030F
#define WM_PALETTEISCHANGING 0x0310
#define WM_PALETTECHANGED  0x0311
#define WM_DROPFILES       0x0233
#define WM_KEYFIRST        0x0100
#define WM_KEYLAST         0x0108
#define WM_SPOOLERSTATUS   0x002A
#define WM_TESTING         0x0040
#define WM_NCCREATE        0x0081
#define WM_NCPAINT         0x0085
#define WM_NCMOUSEMOVE     0x00A0
#define WM_NCLBUTTONUP     0x00A2
#define WM_NCRBUTTONDBLCLK 0x00A6
#define WM_NCMBUTTONUP     0x00A8
#define WM_NCMBUTTONDBLCLK 0x00A9
#define HTNOWHERE          0
#define HTSYSMENU          3
#define HTGROWBOX          4
#define HTLEFT             10
#define HTRIGHT            11
#define HTTOP              12
#define HTTOPLEFT          13
#define HTTOPRIGHT         14
#define HTBOTTOM           15
#define HTBOTTOMLEFT       16
#define HTBOTTOMRIGHT      17
#define SC_MOUSEMENU       0xF090
#define SC_ICON            0xF020
#define WM_MOUSEFIRST      0x0200
#define WM_MOUSEMOVE       0x0200
#define WM_LBUTTONDOWN     0x0201
#define WM_LBUTTONUP       0x0202
#define WM_LBUTTONDBLCLK   0x0203
#define WM_RBUTTONDOWN     0x0204
#define WM_RBUTTONUP       0x0205
#define WM_RBUTTONDBLCLK   0x0206
#define WM_MBUTTONDOWN     0x0207
#define WM_MBUTTONUP       0x0208
#define WM_MBUTTONDBLCLK   0x0209
#define WM_MOUSELAST       0x0209
#define WS_EX_TOPMOST      0x00000008L
#define SC_SCREENSAVE      0xF140
#define SC_HOTKEY          0xF150
#define OUT_TT_PRECIS      4
#define CLIP_TT_ALWAYS     32
#define LF_FACESIZE        32
#define TT_ENABLED         0x0002
#define WM_SETCURSOR       0x0020
#define WM_MDICREATE       0x0220
#define WM_MDIDESTROY      0x0221
#define WM_MDIACTIVATE     0x0222
#define WM_MDIRESTORE      0x0223
#define WM_MDINEXT         0x0224
#define WM_MDIMAXIMIZE     0x0225
#define WM_MDITILE         0x0226
#define WM_MDICASCADE      0x0227
#define WM_MDIICONARRANGE  0x0228
#define WM_MDIGETACTIVE    0x0229
#define WM_MDISETMENU      0x0230
#define WM_DROPOBJECT      0x022A
#define WM_QUERYDROPOBJECT 0x022B
#define WM_CANCELMODE      0x001F
#define WM_MEASUREITEM     0x002C
#define WM_DELETEITEM      0x002D
#define WM_DRAWITEM        0x002B
#define WM_GETDLGCODE      0x0087
#define WM_NCACTIVATE      0x0086
#define WM_NCCALCSIZE      0x0083
#define WM_NEXTDLGCTL      0x0028
#define WM_SETHOTKEY       0x0032
#define WM_GETHOTKEY       0x0033
#define DM_GETDEFID        (WM_USER + 0)
#define DM_SETDEFID        (WM_USER + 1)
#define STM_SETICON        0x0400
#define CB_GETCURSEL       0x0407
#define CB_SETCURSEL       0x040E
#define CB_ADDSTRING       0x0403
#define CB_INSERTSTRING    0x040A
#define CB_RESETCONTENT    0x040B
#define CB_GETITEMDATA     0x0410
#define CB_SETITEMDATA     0x0411
#define CB_ERR             (-1)
#define CB_ERRSPACE        (-2)
#define CB_GETCOUNT        0x0406
#define CB_GETLBTEXT       0x0408
#define CB_GETLBTEXTLEN    0x0409
#define CB_DELETESTRING    0x0404
#define CB_FINDSTRING      0x040C
#define CB_LIMITTEXT       0x0401
#define CB_DIR             0x0405
#define CB_SELECTSTRING    0x040D
#define CB_SHOWDROPDOWN    0x040F
#define CBN_SELCHANGE      1
#define CBN_SETFOCUS       3
#define CBN_EDITCHANGE     5
#define CBN_ERRSPACE       (-1)
#define SM_CYVSCROLL       20
#define SM_CYVTHUMB        9
#define DLGC_WANTALLKEYS   0x0004
#define DLGC_HASSETSEL     0x0008
#define RGN_DIFF           4
#define OBM_UPARROW        32753
#define OBM_DNARROW        32752
#define ODT_LISTBOX        2
#define GND_FIRSTINSTANCEONLY 1
#define FILEOKSTRING       "commdlg_FileNameOK"
#define WM_FONTCHANGE      0x001D
#define BN_DOUBLECLICKED   5
#define MOUSETRAILS        39
#define GETBASEIRQ         4
#define SHOW_OPENWINDOW    1
#define LB_SETTABSTOPS     0x0413
#define SPI_GETBEEP        1
#define SPI_SETBEEP        2
#define SPI_GETMOUSE       3
#define SPI_SETMOUSE       4
#define SPI_GETBORDER      5
#define SPI_SETBORDER      6
#define SPI_GETKEYBOARDSPEED 10
#define SPI_SETKEYBOARDSPEED 11
#define SPI_LANGDRIVER     12
#define SPI_ICONHORIZONTALSPACING 13
#define SPI_GETSCREENSAVETIMEOUT 14
#define SPI_SETSCREENSAVETIMEOUT 15
#define SPI_GETSCREENSAVEACTIVE 16
#define SPI_SETSCREENSAVEACTIVE 17
#define SPI_GETGRIDGRANULARITY 18
#define SPI_SETGRIDGRANULARITY 19
#define SPI_SETDESKWALLPAPER 20
#define SPI_SETDESKPATTERN 21
#define SPI_GETKEYBOARDDELAY 22
#define SPI_SETKEYBOARDDELAY 23
#define SPI_ICONVERTICALSPACING 24
#define SPI_GETICONTITLEWRAP 25
#define SPI_SETICONTITLEWRAP 26
#define SPI_GETICONTITLELOGFONT 31
#define SPI_GETFASTTASKSWITCH 35
#define SPI_SETFASTTASKSWITCH 36
#define SPIF_UPDATEINIFILE 0x0001
#define SPIF_SENDWININICHANGE 0x0002
#define DLGC_WANTARROWS    0x0001
#define DLGC_WANTCHARS     0x0080
#define TRUETYPE_FONTTYPE  0x0004
#define ODT_MENU           1
#define ODT_LISTBOX        2
#define ODT_COMBOBOX       3
#define ODT_BUTTON         4
#define ODA_DRAWENTIRE     0x0001
#define ODA_SELECT         0x0002
#define ODA_FOCUS          0x0004
#define ODS_SELECTED       0x0001
#define ODS_GRAYED         0x0002
#define ODS_DISABLED       0x0004
#define ODS_FOCUS          0x0010
#define PC_RESERVED        0x01
#define PC_EXPLICIT        0x02
#define PC_NOCOLLAPSE      0x04
#define SCREEN_FONTTYPE    0x2000
#define ODS_FOCUS          0x0010
#define MF_SYSMENU         0x2000
#define MSGF_DIALOGBOX     0
#define MSGF_MENU          2
#define WH_MSGFILTER       (-1)
#define GCW_HICON          (-14)
#define GCW_HCURSOR        (-12)
#define GCW_HBRBACKGROUND  (-10)
#define WF_PMODE           0x0001
#define WF_LARGEFRAME      0x0100
#define WF_SMALLFRAME      0x0200
#define NUMPENS            10
#define OBJ_PEN            1
#define ALTERNATE          1
#define WINDING            2
#define HS_DIAGCROSS       5
#define BLACKONWHITE       1
#define COLORONCOLOR       3
#define FLOODFILLBORDER    0
#define FLOODFILLSURFACE   1
#define RC_BITBLT          0x0001
#define RC_BANDING         0x0002
#define RC_SCALING         0x0004
#define RC_BITMAP64        0x0008
#define RC_PALETTE         0x0100
#define RC_STRETCHDIB      0x2000
#define GETSCALINGFACTOR   14
#define SETCOPYCOUNT       17
#define GETPRINTINGOFFSET  13
#define BANDINFO           24
#define TA_NOUPDATECP      0
#define RASTER_FONTTYPE    0x0001
#define DEVICE_FONTTYPE    0x0002
#define CF_NOSIZESEL       0x00200000L
#define CF_NOSTYLESEL      0x00100000L
#define SHAREVISTRING      "commdlg_ShareViolation"
#define LBSELCHSTRING      "commdlg_LBSelChangedNotify"
#define OFN_SHAREFALLTHROUGH 2
#define OFN_SHAREWARN        0
#define LB_GETSELITEMS     0x0191
#define _MAX_PATH          260
#define IDC_ICON           ((LPCSTR)32641)
typedef struct tagABC {
    int  abcA;
    UINT abcB;
    int  abcC;
} ABC, *LPABC;
#define DN_DEFAULTPRN      0x0001
#define FR_ENABLETEMPLATE  0x00000200L
#define NOPARITY           0
#define ODDPARITY          1
#define EVENPARITY         2
#define MARKPARITY         3
#define SPACEPARITY        4
#define ONESTOPBIT         0
#define ONE5STOPBITS       1
#define TWOSTOPBITS        2
#define SETXOFF            1
#define SETXON             2
#define SETRTS             3
#define CLRRTS             4
#define SETDTR             5
#define CLRDTR             6
#define CSTF_CTSHOLD       0x01
#define CSTF_DSRHOLD       0x02
#define CSTF_XOFFHOLD      0x08
#define CSTF_XOFFSENT      0x10
#define BN_PAINT           1
#define WM_SYSDEADCHAR     0x0107
#define WM_SYSTIMER        0x0118
#define WM_SETVISIBLE      0x0009
#define VK_CANCEL          0x03
#define VK_CLEAR           0x0C
#define VK_SELECT          0x29
#define VK_NUMPAD1         0x61
#define VK_NUMPAD2         0x62
#define VK_NUMPAD3         0x63
#define VK_NUMPAD4         0x64
#define VK_NUMPAD5         0x65
#define VK_NUMPAD6         0x66
#define VK_NUMPAD7         0x67
#define VK_NUMPAD8         0x68
#define VK_SEPARATOR       0x6C
#define VK_F13             0x7C
#define VK_F14             0x7D
#define VK_F15             0x7E
#define VK_F16             0x7F
typedef LRESULT (*NEARPROC)();
#define IGNORE             0
#define RESETDEV           7
#define IE_BADID           (-1)
#define IE_OPEN            (-2)
#define IE_HARDWARE        (-10)
#define IE_MEMORY          (-11)
#define CE_RXOVER          0x0001
#define CE_OVERRUN         0x0002
#define CE_RXPARITY        0x0004
#define CE_FRAME           0x0008
#define CE_BREAK           0x0010
#define CE_CTSTO           0x0020
#define CE_DSRTO           0x0040
#define CE_RLSDTO          0x0080
#define CE_TXFULL          0x0100
#define CE_PTO             0x0200
#define CE_IOE             0x0400
#define CE_DNS             0x0800
#define CE_OOP             0x1000
#define CE_MODE            0x8000

typedef struct tagCOMSTAT {
    BYTE status;
    UINT cbInQue;
    UINT cbOutQue;
} COMSTAT, *LPCOMSTAT;

typedef struct tagDCB {
    BYTE Id;
    UINT BaudRate;
    BYTE ByteSize;
    BYTE Parity;
    BYTE StopBits;
    UINT RlsTimeout;
    UINT CtsTimeout;
    UINT DsrTimeout;
    BYTE fBinary;
    BYTE fRtsDisable;
    BYTE fParity;
    BYTE fOutxCtsFlow;
    BYTE fOutxDsrFlow;
    BYTE fDtrDisable;
    BYTE fOutX;
    BYTE fInX;
    BYTE fPeChar;
    BYTE fNull;
    BYTE fChEvt;
    BYTE fDtrflow;
    BYTE fRtsflow;
    UINT XonLim;
    UINT XoffLim;
    char XonChar;
    char XoffChar;
    char PeChar;
    char EofChar;
    char EvtChar;
    UINT TxDelay;
} DCB, *LPDCB;
#define RGN_OR             2
#define DT_CALCRECT        0x0400
#define SWP_DRAWFRAME      0x0020
#define SM_CXDOUBLECLK     36
#define SM_CYDOUBLECLK     37
#define DRIVE_REMOVABLE    2
#define DRIVE_FIXED        3
#define DRIVE_REMOTE       4
#define GMEM_DISCARDABLE   0x0100
#define GMEM_NOT_BANKED    0x1000
#define GMEM_MODIFY        0x0080
#define WPF_SETMINPOSITION 0x0001
#define WM_USER            0x0400

/* Control notifications & messages. */
#define BN_CLICKED         0
#define EN_SETFOCUS        0x0100
#define EN_KILLFOCUS       0x0200
#define EN_CHANGE          0x0300
#define EN_UPDATE          0x0400
#define EN_ERRSPACE        0x0500
#define EN_MAXTEXT         0x0501
#define EN_HSCROLL         0x0601
#define EN_VSCROLL         0x0602
#define EM_GETSEL          0x0400
#define EM_SETSEL          0x0401
#define EM_GETRECT         0x0402
#define EM_SETRECT         0x0403
#define EM_SETRECTNP       0x0404
#define EM_SCROLL          0x0405
#define EM_LINESCROLL      0x0406
#define EM_GETMODIFY       0x0408
#define EM_SETMODIFY       0x0409
#define EM_GETLINECOUNT    0x040A
#define EM_LINEINDEX       0x040B
#define EM_SETHANDLE       0x040C
#define EM_GETHANDLE       0x040D
#define EM_GETTHUMB        0x040E
#define EM_LINELENGTH      0x0411
#define EM_REPLACESEL      0x0412
#define EM_GETLINE         0x0414
#define EM_LIMITTEXT       0x0415
#define EM_CANUNDO         0x0416
#define EM_UNDO            0x0417
#define EM_FMTLINES        0x0418
#define EM_LINEFROMCHAR    0x0419
#define EM_SETTABSTOPS     0x041B

#define BM_GETCHECK        0x0400
#define BM_SETCHECK        0x0401
#define BM_GETSTATE        0x0402
#define BM_SETSTATE        0x0403
#define BM_SETSTYLE        0x0404

#define LB_ADDSTRING       0x0401
#define LB_INSERTSTRING    0x0402
#define LB_DELETESTRING    0x0403
#define LB_RESETCONTENT    0x0405
#define LB_SETSEL          0x0406
#define LB_SETCURSEL       0x0407
#define LB_GETSEL          0x0408
#define LB_GETCURSEL       0x0409
#define LB_GETTEXT         0x040A
#define LB_GETTEXTLEN      0x040B
#define LB_GETCOUNT        0x040C
#define LB_SELECTSTRING    0x040D
#define LB_FINDSTRING      0x0410
#define LB_GETTOPINDEX     0x040F
#define LB_SETTOPINDEX     0x0418
#define LB_GETITEMDATA     0x041A
#define LB_SETITEMDATA     0x041B
#define LB_SETCOLUMNWIDTH  0x0416
#define LB_GETSELCOUNT     0x0411
#define LB_GETITEMRECT     0x0419
#define LB_SELITEMRANGE    0x041C
#define LB_SETANCHORINDEX  0x041D
#define LB_GETANCHORINDEX  0x041E
#define LB_SETCARETINDEX   0x041F
#define LB_GETCARETINDEX   0x0420
#define LB_SETITEMHEIGHT   0x0421
#define LB_SETHORIZONTALEXTENT 0x0415
#define LB_GETHORIZONTALEXTENT 0x0414
#define LB_ERR             (-1)
#define LB_ERRSPACE        (-2)
#define LB_OKAY            0

/* Registry & drag/drop & owner-draw types (Win3.1 winfile) */
typedef DWORD HKEY;
#define HKEY_CLASSES_ROOT   ((HKEY)1)
#define REG_SZ              1
#define ERROR_SUCCESS       0L
#define ERROR_FILE_NOT_FOUND 2L
#define ERROR_NO_MORE_ITEMS 259L
#define SEM_FAILCRITICALERRORS 0x0001
#define SEM_NOOPENFILEERRORBOX 0x8000

typedef struct tagCOMPAREITEMSTRUCT {
    UINT  CtlType;
    UINT  CtlID;
    HWND  hwndItem;
    UINT  itemID1;
    DWORD itemData1;
    UINT  itemID2;
    DWORD itemData2;
} COMPAREITEMSTRUCT, *PCOMPAREITEMSTRUCT, *LPCOMPAREITEMSTRUCT;

typedef struct tagDROPFILESTRUCT {
    WORD  pFiles;
    POINT pt;
    BOOL  fNC;
    BOOL  fWide;
} DROPFILESTRUCT, *PDROPFILESTRUCT, *LPDROPFILESTRUCT;
#define LBN_ERRSPACE       (-2)
#define LBN_SELCHANGE      1
#define LBN_DBLCLK         2
#define LBN_SELCANCEL      3
#define LBN_SETFOCUS       4
#define LBN_KILLFOCUS      5

#define CF_TEXT            1
#define CF_BITMAP          2
#define CF_METAFILEPICT    3
#define CF_SYLK            4
#define CF_DIF             5
#define CF_TIFF            6
#define CF_OEMTEXT         7
#define CF_DIB             8
#define CF_PALETTE         9
#define CF_PENDATA         10
#define CF_RIFF            11
#define CF_WAVE            12
#define CF_OWNERDISPLAY    0x0080
#define CF_DSPTEXT         0x0081
#define CF_DSPBITMAP       0x0082
#define CF_DSPMETAFILEPICT 0x0083
#define CF_PRIVATEFIRST    0x0200
#define CF_PRIVATELAST     0x02FF
#define CF_GDIOBJFIRST     0x0300
#define CF_GDIOBJLAST      0x03FF

/* Mapping modes */
#define MM_TEXT            1
#define MM_LOMETRIC        2
#define MM_HIMETRIC        3
#define MM_LOENGLISH       4
#define MM_HIENGLISH       5
#define MM_TWIPS           6
#define MM_ISOTROPIC       7
#define MM_ANISOTROPIC     8

/* OpenFile flags & _lopen modes */
#define TF_FORCEDRIVE      0x80
#define OF_READ            0x0000
#define OF_WRITE           0x0001
#define OF_READWRITE       0x0002
#define OF_SHARE_COMPAT    0x0000
#define OF_SHARE_EXCLUSIVE 0x0010
#define OF_SHARE_DENY_WRITE 0x0020
#define OF_SHARE_DENY_READ 0x0030
#define OF_SHARE_DENY_NONE 0x0040
#define OF_PARSE           0x0100
#define OF_DELETE          0x0200
#define OF_VERIFY          0x0400
#define OF_CANCEL          0x0800
#define OF_CREATE          0x1000
#define OF_PROMPT          0x2000
#define OF_EXIST           0x4000
#define OF_REOPEN          0x8000
#define READ               0
#define WRITE              1
#define READ_WRITE         2

/* Spooler / Escape constants */
#define NEWFRAME           1
#define ABORTDOC           2
#define NEXTBAND           3
#define SETCOLORTABLE      4
#define GETCOLORTABLE      5
#define FLUSHOUTPUT        6
#define DRAFTMODE          7
#define QUERYESCSUPPORT    8
#define SETABORTPROC       9
#define STARTDOC           10
#define ENDDOC             11
#define GETPHYSPAGESIZE    12
#define SP_NOTREPORTED     0x4000
#define SP_ERROR           (-1)
#define SP_APPABORT        (-2)
#define SP_USERABORT       (-3)
#define SP_OUTOFDISK       (-4)
#define SP_OUTOFMEMORY     (-5)

#define GMEM_LOWER         0x1000
#define OFS_MAXPATHNAME    128

/* WM_SIZE wParam values. */
#define SIZENORMAL         0
#define SIZEICONIC         1
#define SIZEFULLSCREEN     2
#define SIZEZOOMSHOW       3
#define SIZEZOOMHIDE       4

/* GetWindow / GetWindowLong / SetWindowPos constants. */
#define GW_HWNDFIRST       0
#define GW_HWNDLAST        1
#define GW_HWNDNEXT        2
#define GW_HWNDPREV        3
#define GW_OWNER           4
#define GW_CHILD           5

#define GWL_WNDPROC        (-4)
#define GWL_STYLE          (-16)
#define GWL_EXSTYLE        (-20)
#define GWW_HINSTANCE      (-6)
#define GWW_HWNDPARENT     (-8)
#define GWW_ID             (-12)

#define SWP_NOSIZE         0x0001
#define SWP_NOMOVE         0x0002
#define SWP_NOZORDER       0x0004
#define SWP_NOREDRAW       0x0008
#define SWP_NOACTIVATE     0x0010
#define SWP_FRAMECHANGED   0x0020
#define SWP_SHOWWINDOW     0x0040
#define SWP_HIDEWINDOW     0x0080
#define SWP_NOCOPYBITS     0x0100
#define SWP_NOOWNERZORDER  0x0200
#define HWND_DESKTOP       ((HWND)0)
#define HWND_TOP           ((HWND)0)
#define HWND_BOTTOM        ((HWND)1)
#define HWND_TOPMOST       ((HWND)0xFFFF)
#define HWND_NOTOPMOST     ((HWND)0xFFFE)

#define MDITILE_VERTICAL   0x0000
#define MDITILE_HORIZONTAL 0x0001
#define DLGWINDOWEXTRA     30

#define ETO_GRAYED         0x0001
#define ETO_OPAQUE         0x0002
#define ETO_CLIPPED        0x0004

/* System commands. */
#define SC_SIZE       0xF000
#define SC_MOVE       0xF010
#define SC_MINIMIZE   0xF020
#define SC_MAXIMIZE   0xF030
#define SC_NEXTWINDOW 0xF040
#define SC_PREVWINDOW 0xF050
#define SC_CLOSE      0xF060
#define SC_VSCROLL    0xF070
#define SC_HSCROLL    0xF080
#define SC_KEYMENU    0xF100
#define SC_RESTORE    0xF120
#define SC_TASKLIST   0xF130
#define SC_CLOSE_MASK 0xFFF0

/* ShowWindow commands. */
#define SB_HORZ       0
#define SB_VERT       1
#define SB_CTL        2
#define SB_BOTH       3
#define SB_LINEUP     0
#define SB_LINEDOWN   1
#define SB_PAGEUP     2
#define SB_PAGEDOWN   3
#define SB_THUMBPOSITION 4
#define SB_THUMBTRACK 5
#define SB_TOP        6
#define SB_BOTTOM     7
#define SB_ENDSCROLL  8

#define SBS_HORZ           0x0000L
#define SBS_VERT           0x0001L
#define SW_HIDE            0
#define HIDE_WINDOW        0
#define SW_SHOWNORMAL      1
#define SW_NORMAL          1
#define SW_SHOWMINIMIZED   2
#define SW_SHOWMAXIMIZED   3
#define SW_MAXIMIZE        3
#define SW_SHOWNOACTIVATE  4
#define SW_SHOW            5
#define SW_MINIMIZE        6
#define SW_SHOWMINNOACTIVE 7
#define SW_SHOWNA          8
#define SW_RESTORE         9

/* PeekMessage flags. */
#define PM_NOREMOVE 0x0000
#define PM_REMOVE   0x0001
#define PM_NOYIELD  0x0002

/* Menu flags. */
#define MF_INSERT          0x0000
#define MF_CHANGE          0x0080
#define MF_APPEND          0x0100
#define MF_DELETE          0x0200
#define MF_REMOVE          0x1000
#define MF_HILITE          0x0080
#define MF_BYCOMMAND       0x0000
#define MF_BYPOSITION      0x0400
#define MF_SEPARATOR       0x0800
#define MF_ENABLED         0x0000
#define MF_GRAYED          0x0001
#define MF_DISABLED        0x0002
#define MF_UNCHECKED       0x0000
#define MF_CHECKED         0x0008
#define MF_POPUP           0x0010
#define MF_MENUBARBREAK    0x0020
#define MF_MENUBREAK       0x0040
#define MF_STRING          0x0000
#define MF_BITMAP          0x0004
#define MF_END             0x0080

/* TrackPopupMenu flags. */
#define TPM_LEFTBUTTON     0x0000
#define TPM_RIGHTBUTTON    0x0002
#define TPM_LEFTALIGN      0x0000
#define TPM_CENTERALIGN    0x0004
#define TPM_RIGHTALIGN     0x0008
#define TPM_RETURNCMD      0x0100

/* Accelerator flags. */
#define FVIRTKEY  0x01
#define FNOINVERT 0x02
#define FSHIFT    0x04
#define FCONTROL  0x08
#define FALT      0x10

/* MessageBox flags & dialog IDs. */
#define MB_OK               0x0000
#define MB_OKCANCEL         0x0001
#define MB_ABORTRETRYIGNORE 0x0002
#define MB_YESNOCANCEL      0x0003
#define MB_YESNO            0x0004
#define MB_RETRYCANCEL      0x0005
#define MB_ICONHAND         0x0010
#define MB_ICONSTOP         MB_ICONHAND
#define MB_ICONQUESTION     0x0020
#define MB_ICONEXCLAMATION  0x0030
#define MB_ICONWARNING      MB_ICONEXCLAMATION
#define MB_ICONASTERISK     0x0040
#define MB_ICONINFORMATION  MB_ICONASTERISK
#define MB_DEFBUTTON1       0x0000
#define MB_DEFBUTTON2       0x0100
#define MB_DEFBUTTON3       0x0200
#define MB_APPLMODAL        0x0000
#define MB_SYSTEMMODAL      0x1000
#define MB_TASKMODAL        0x2000

#define IDOK     1
#define IDCANCEL 2
#define IDABORT  3
#define IDRETRY  4
#define IDIGNORE 5
#define IDYES    6
#define IDNO     7

/* System metrics. */
#define SM_CXSCREEN      0
#define SM_CYSCREEN      1
#define SM_CXVSCROLL     2
#define SM_CYHSCROLL     3
#define SM_CXHSCROLL     21
#define SM_CYCAPTION     4
#define SM_CXBORDER      5
#define SM_CYBORDER      6
#define SM_CXDLGFRAME    7
#define SM_CYDLGFRAME    8
#define SM_CXICON        11
#define SM_CYICON        12
#define SM_CXCURSOR      13
#define SM_CYCURSOR      14
#define SM_CYMENU        15
#define SM_CXFULLSCREEN  16
#define SM_CYFULLSCREEN  17
#define SM_CXFRAME       32
#define SM_CYFRAME       33
#define SM_CXSIZE        30
#define SM_CYSIZE        31
#define SM_CXMIN         28
#define SM_CYMIN         29
#define SM_CXMINTRACK    34
#define SM_CYMINTRACK    35
#define SM_CYKANJIWINDOW 18
#define SM_MOUSEPRESENT  19
#define SM_SWAPBUTTON    23
#define SM_PENWINDOWS    41

/* System colors. */
#define COLOR_SCROLLBAR       0
#define COLOR_BACKGROUND      1
#define COLOR_ACTIVECAPTION   2
#define COLOR_INACTIVECAPTION 3
#define COLOR_MENU            4
#define COLOR_WINDOW          5
#define COLOR_WINDOWFRAME     6
#define COLOR_MENUTEXT        7
#define COLOR_WINDOWTEXT      8
#define COLOR_CAPTIONTEXT     9
#define COLOR_ACTIVEBORDER    10
#define COLOR_INACTIVEBORDER  11
#define COLOR_APPWORKSPACE    12
#define COLOR_HIGHLIGHT       13
#define COLOR_HIGHLIGHTTEXT   14
#define COLOR_BTNFACE         15
#define COLOR_BTNSHADOW       16
#define COLOR_GRAYTEXT        17
#define COLOR_BTNTEXT         18
#define COLOR_INACTIVECAPTIONTEXT 19
#define COLOR_BTNHIGHLIGHT    20

/* Mouse key flags. */
#define MK_LBUTTON  0x0001
#define MK_RBUTTON  0x0002
#define MK_SHIFT    0x0004
#define MK_CONTROL  0x0008
#define MK_MBUTTON  0x0010

/* Virtual keys. */
#define VK_BACK    0x08
#define VK_TAB     0x09
#define VK_RETURN  0x0D
#define VK_SHIFT   0x10
#define VK_CONTROL 0x11
#define VK_MENU    0x12
#define VK_PAUSE   0x13
#define VK_ESCAPE  0x1B
#define VK_SPACE   0x20
#define VK_PRIOR   0x21
#define VK_NEXT    0x22
#define VK_END     0x23
#define VK_HOME    0x24
#define VK_LEFT    0x25
#define VK_UP      0x26
#define VK_RIGHT   0x27
#define VK_DOWN    0x28
#define VK_INSERT  0x2D
#define VK_DELETE  0x2E
#define VK_F1      0x70
#define VK_F2      0x71
#define VK_F3      0x72
#define VK_F4      0x73
#define VK_F5      0x74
#define VK_F6      0x75
#define VK_F7      0x76
#define VK_F8      0x77
#define VK_F9      0x78
#define VK_F10     0x79
#define VK_F11     0x7A
#define VK_F12     0x7B
#define VK_NUMLOCK 0x90
#define VK_CAPITAL 0x14
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_MBUTTON 0x04
#define VK_NUMPAD0 0x60
#define VK_NUMPAD9 0x69
#define VK_DECIMAL 0x6E
#define VK_DIVIDE  0x6F
#define VK_MULTIPLY 0x6A
#define VK_SUBTRACT 0x6D
#define VK_ADD     0x6B

/* Standard cursors & icons. */
#define IDC_ARROW     MAKEINTRESOURCE(32512)
#define IDC_IBEAM     MAKEINTRESOURCE(32513)
#define IDC_WAIT      MAKEINTRESOURCE(32514)
#define IDC_CROSS     MAKEINTRESOURCE(32515)
#define IDC_UPARROW   MAKEINTRESOURCE(32516)
#define IDC_SIZENWSE  MAKEINTRESOURCE(32642)
#define IDC_SIZENESW  MAKEINTRESOURCE(32643)
#define IDC_SIZEWE    MAKEINTRESOURCE(32644)
#define IDC_SIZENS    MAKEINTRESOURCE(32645)

#define IDI_APPLICATION MAKEINTRESOURCE(32512)
#define IDI_HAND        MAKEINTRESOURCE(32513)
#define IDI_QUESTION    MAKEINTRESOURCE(32514)
#define IDI_EXCLAMATION MAKEINTRESOURCE(32515)
#define IDI_ASTERISK    MAKEINTRESOURCE(32516)

/* Memory allocation flags. */
#define GMEM_FIXED    0x0000
#define GMEM_MOVEABLE 0x0002
#define GMEM_ZEROINIT 0x0040
#define GMEM_SHARE    0x2000
#define GMEM_DDESHARE 0x2000
#define GHND          (GMEM_MOVEABLE | GMEM_ZEROINIT)
#define GPTR          (GMEM_FIXED | GMEM_ZEROINIT)
#define LMEM_FIXED    0x0000
#define LMEM_MOVEABLE 0x0002
#define LMEM_ZEROINIT 0x0040
#define LHND          (LMEM_MOVEABLE | LMEM_ZEROINIT)
#define LPTR          (LMEM_FIXED | LMEM_ZEROINIT)

/* WinHelp commands. */
#define HELP_CONTEXT    0x0001
#define HELP_QUIT       0x0002
#define HELP_INDEX      0x0003
#define HELP_HELPONHELP 0x0004
#define HELP_PARTIALKEY 0x0105

/* Sound API constants. */
#define S_NORMAL   0
#define S_STACCATO 1
#define S_LEGATO   2

#ifndef RC_INVOKED
/* ---- KERNEL / Utility API ---- */
HGLOBAL GlobalAlloc(UINT uFlags, DWORD dwBytes);
HGLOBAL GlobalReAlloc(HGLOBAL hMem, DWORD dwBytes, UINT uFlags);
DWORD   GlobalSize(HGLOBAL hMem);
LPVOID  GlobalLock(HGLOBAL hMem);
BOOL    GlobalUnlock(HGLOBAL hMem);
HGLOBAL GlobalFree(HGLOBAL hMem);
LPSTR   MAKELP(WORD sel, WORD off);

HLOCAL  LocalAlloc(UINT uFlags, UINT uBytes);
LPVOID  LocalLock(HLOCAL hMem);
BOOL    LocalUnlock(HLOCAL hMem);
HLOCAL  LocalFree(HLOCAL hMem);

FARPROC MakeProcInstance(void *lpProc, HINSTANCE hInstance);
void    FreeProcInstance(FARPROC lpProc);

int     GetModuleFileName(HINSTANCE hInstance, LPSTR lpFilename, int nSize);
DWORD   GetTickCount(void);
DWORD   GetCurrentTime(void);

HRSRC   FindResource(HINSTANCE hInstance, LPCSTR lpName, LPCSTR lpType);
HGLOBAL LoadResource(HINSTANCE hInstance, HRSRC hResInfo);
LPVOID  LockResource(HGLOBAL hResData);
BOOL    UnlockResource(HGLOBAL hResData);
BOOL    FreeResource(HGLOBAL hResData);
DWORD   SizeofResource(HINSTANCE hInstance, HRSRC hResInfo);

int     LoadString(HINSTANCE hInstance, UINT uID, LPSTR lpBuffer, int nBufferMax);

UINT    GetPrivateProfileInt(LPCSTR lpAppName, LPCSTR lpKeyName, INT nDefault, LPCSTR lpFileName);
int     GetPrivateProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpDefault,
                                LPSTR lpReturnedString, int nSize, LPCSTR lpFileName);
BOOL    WritePrivateProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString, LPCSTR lpFileName);
UINT    GetProfileInt(LPCSTR lpAppName, LPCSTR lpKeyName, INT nDefault);
int     GetProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpDefault,
                         LPSTR lpReturnedString, int nSize);
BOOL    WriteProfileString(LPCSTR lpAppName, LPCSTR lpKeyName, LPCSTR lpString);
int     MulDiv(int nNumber, int nNumerator, int nDenominator);
FARPROC GetProcAddress(HINSTANCE hModule, LPCSTR lpProcName);
HMODULE GetModuleHandle(LPCSTR lpModuleName);
LPSTR   AnsiNext(LPCSTR lpch);
LPSTR   AnsiPrev(LPCSTR lpStart, LPCSTR lpCurrentChar);
LPSTR   AnsiUpper(LPSTR lpStr);
LPSTR   AnsiLower(LPSTR lpStr);
BOOL    IsDBCSLeadByte(BYTE TestChar);
BOOL    WINNLSEnableIME(HWND hwnd, BOOL bEnable);

LPSTR   lstrcpy(LPSTR lpDst, LPCSTR lpSrc);
LPSTR   lstrcat(LPSTR lpDst, LPCSTR lpSrc);
int     lstrlen(LPCSTR lpStr);
int     lstrcmp(LPCSTR lpStr1, LPCSTR lpStr2);
int     lstrcmpi(LPCSTR lpStr1, LPCSTR lpStr2);
int     wsprintf(LPSTR lpOut, LPCSTR lpFmt, ...);

/* ---- USER API ---- */
ATOM    RegisterClass(const WNDCLASS *lpWndClass);
HWND    CreateWindow(LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle,
                     int x, int y, int nWidth, int nHeight,
                     HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam);
HWND    CreateWindowEx(DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle,
                       int x, int y, int nWidth, int nHeight,
                       HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam);
BOOL    DestroyWindow(HWND hWnd);
BOOL    ShowWindow(HWND hWnd, int nCmdShow);
BOOL    UpdateWindow(HWND hWnd);
BOOL    MoveWindow(HWND hWnd, int x, int y, int nWidth, int nHeight, BOOL bRepaint);
BOOL    SetWindowPos(HWND hWnd, HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags);
HWND    GetWindow(HWND hWnd, UINT uCmd);
LONG    GetWindowLong(HWND hWnd, int nIndex);
LONG    SetWindowLong(HWND hWnd, int nIndex, LONG dwNewLong);
WNDPROC WynSetWindowProc(HWND hWnd, WNDPROC lpNewProc);
LRESULT CallWindowProc(FARPROC lpPrevWndFunc, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
WORD    GetWindowWord(HWND hWnd, int nIndex);
WORD    SetWindowWord(HWND hWnd, int nIndex, WORD wNewWord);
HTASK   GetWindowTask(HWND hWnd);
int     GetKeyState(int nVirtKey);
int     GetAsyncKeyState(int vKey);
BOOL    BringWindowToTop(HWND hWnd);
void    SwitchToThisWindow(HWND hWnd, BOOL fAltTab);
UINT    ArrangeIconicWindows(HWND hWnd);
void    TileChildWindows(HWND hwndParent, WORD wAction);
void    CascadeChildWindows(HWND hwndParent, WORD wAction);
BOOL    IsWinoldapTask(HTASK hTask);
HWND    SetActiveWindow(HWND hWnd);
int     GetInstanceData(HINSTANCE hInstance, BYTE *pData, int nCount);
int     ShowCursor(BOOL bShow);
BOOL    MapDialogRect(HWND hDlg, LPRECT lpRect);
DWORD   GlobalCompact(DWORD dwMinFree);
HLOCAL  LocalReAlloc(HLOCAL hMem, UINT uBytes, UINT uFlags);
char   *itoa(int value, char *str, int radix);
char   *ltoa(long value, char *str, int radix);
BOOL    IsIconic(HWND hWnd);
BOOL    IsZoomed(HWND hWnd);
BOOL    IsChild(HWND hWndParent, HWND hWnd);
BOOL    IsWindow(HWND hWnd);
BOOL    IsWindowVisible(HWND hWnd);
BOOL    IsWindowEnabled(HWND hWnd);
BOOL    EnableWindow(HWND hWnd, BOOL bEnable);
HWND    FindWindow(LPCSTR lpClassName, LPCSTR lpWindowName);
HWND    GetDesktopWindow(void);
HWND    GetLastActivePopup(HWND hWnd);
HWND    GetParent(HWND hWnd);
HWND    GetFocus(void);
HWND    SetFocus(HWND hWnd);
HWND    SetCapture(HWND hWnd);
BOOL    ReleaseCapture(void);

BOOL    SetWindowText(HWND hWnd, LPCSTR lpString);
int     GetWindowText(HWND hWnd, LPSTR lpString, int nMaxCount);
int     GetWindowTextLength(HWND hWnd);
int     GetClassName(HWND hWnd, LPSTR lpClassName, int nMaxCount);

BOOL    GetClientRect(HWND hWnd, LPRECT lpRect);
BOOL    GetWindowRect(HWND hWnd, LPRECT lpRect);
BOOL    ClientToScreen(HWND hWnd, LPPOINT lpPoint);
BOOL    ScreenToClient(HWND hWnd, LPPOINT lpPoint);
BOOL    InvalidateRect(HWND hWnd, const RECT *lpRect, BOOL bErase);
BOOL    ValidateRect(HWND hWnd, const RECT *lpRect);

HDC     BeginPaint(HWND hWnd, LPPAINTSTRUCT lpPaint);
BOOL    EndPaint(HWND hWnd, const PAINTSTRUCT *lpPaint);
HDC     GetDC(HWND hWnd);
int     ReleaseDC(HWND hWnd, HDC hDC);

BOOL    GetMessage(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax);
BOOL    PeekMessage(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg);
BOOL    TranslateMessage(const MSG *lpMsg);
LRESULT DispatchMessage(const MSG *lpMsg);
LRESULT SendMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
BOOL    PostMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
void    PostQuitMessage(int nExitCode);
LRESULT DefWindowProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LRESULT DefDlgProc(HWND hDlg, UINT Msg, WPARAM wParam, LPARAM lParam);

UINT    SetTimer(HWND hWnd, UINT nIDEvent, UINT uElapse, TIMERPROC lpTimerFunc);
BOOL    KillTimer(HWND hWnd, UINT nIDEvent);

int     GetSystemMetrics(int nIndex);
DWORD   GetSysColor(int nIndex);
BOOL    SetSysColors(int cElements, const int *lpaElements, const COLORREF *lpaRgbValues);
UINT    GetWindowsDirectory(LPSTR lpBuffer, UINT uSize);

HMENU   LoadMenu(HINSTANCE hInstance, LPCSTR lpMenuName);
HMENU   CreatePopupMenu(void);
BOOL    TrackPopupMenu(HMENU hMenu, UINT uFlags, int x, int y, int nReserved, HWND hWnd, const RECT *prcRect);
BOOL    SetMenu(HWND hWnd, HMENU hMenu);
HMENU   GetMenu(HWND hWnd);
HMENU   GetSubMenu(HMENU hMenu, int nPos);
HMENU   GetSystemMenu(HWND hWnd, BOOL bRevert);
BOOL    AppendMenu(HMENU hMenu, UINT uFlags, UINT uIDNewItem, LPCSTR lpNewItem);
BOOL    ModifyMenu(HMENU hMenu, UINT uPosition, UINT uFlags, UINT uIDNewItem, LPCSTR lpNewItem);
BOOL    DeleteMenu(HMENU hMenu, UINT uPosition, UINT uFlags);
BOOL    DestroyMenu(HMENU hMenu);
DWORD   CheckMenuItem(HMENU hMenu, UINT uIDCheckItem, UINT uCheck);
BOOL    EnableMenuItem(HMENU hMenu, UINT uIDEnableItem, UINT uEnable);
UINT    GetMenuState(HMENU hMenu, UINT uId, UINT uFlags);
UINT    GetMenuItemID(HMENU hMenu, int nPos);
int     GetMenuString(HMENU hMenu, UINT uIDItem, LPSTR lpString, int nMaxCount, UINT uFlag);
BOOL    DrawMenuBar(HWND hWnd);
void    ShowScrollBar(HWND hWnd, int wBar, BOOL bShow);

HACCEL  LoadAccelerators(HINSTANCE hInstance, LPCSTR lpTableName);
int     TranslateAccelerator(HWND hWnd, HACCEL hAccTable, LPMSG lpMsg);

HICON   LoadIcon(HINSTANCE hInstance, LPCSTR lpIconName);
HCURSOR LoadCursor(HINSTANCE hInstance, LPCSTR lpCursorName);
HCURSOR SetCursor(HCURSOR hCursor);
HBITMAP LoadBitmap(HINSTANCE hInstance, LPCSTR lpBitmapName);

int     DialogBox(HINSTANCE hInstance, LPCSTR lpTemplate, HWND hWndParent, FARPROC lpDialogFunc);
HWND    CreateDialog(HINSTANCE hInstance, LPCSTR lpTemplate, HWND hWndParent, FARPROC lpDialogFunc);
BOOL    IsDialogMessage(HWND hDlg, LPMSG lpMsg);
LONG    GetDialogBaseUnits(void);
BOOL    EndDialog(HWND hDlg, int nResult);
HWND    GetDlgItem(HWND hDlg, int nIDDlgItem);
BOOL    SetDlgItemText(HWND hDlg, int nIDDlgItem, LPCSTR lpString);
UINT    GetDlgItemText(HWND hDlg, int nIDDlgItem, LPSTR lpString, int nMaxCount);
BOOL    SetDlgItemInt(HWND hDlg, int nIDDlgItem, UINT uValue, BOOL bSigned);
UINT    GetDlgItemInt(HWND hDlg, int nIDDlgItem, BOOL *lpTranslated, BOOL bSigned);
LRESULT SendDlgItemMessage(HWND hDlg, int nIDDlgItem, UINT Msg, WPARAM wParam, LPARAM lParam);
BOOL    CheckDlgButton(HWND hDlg, int nIDButton, UINT uCheck);
UINT    IsDlgButtonChecked(HWND hDlg, int nIDButton);
BOOL    CheckRadioButton(HWND hDlg, int nIDFirstButton, int nIDLastButton, int nIDCheckButton);

BOOL    OpenClipboard(HWND hWndNewOwner);
BOOL    CloseClipboard(void);
BOOL    EmptyClipboard(void);
HANDLE  GetClipboardData(UINT uFormat);
HANDLE  SetClipboardData(UINT uFormat, HANDLE hMem);
BOOL    IsClipboardFormatAvailable(UINT format);

int     MessageBox(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType);
void    MessageBeep(UINT uType);
BOOL    WinHelp(HWND hWndMain, LPCSTR lpszHelp, UINT uCommand, DWORD dwData);

/* Rect / Point helpers. */
void    SetRect(LPRECT lprc, int xLeft, int yTop, int xRight, int yBottom);
BOOL    PtInRect(const RECT *lprc, POINT pt);
BOOL    IntersectRect(LPRECT lprcDst, const RECT *lprcSrc1, const RECT *lprcSrc2);
BOOL    InflateRect(LPRECT lprc, int dx, int dy);
BOOL    OffsetRect(LPRECT lprc, int dx, int dy);

/* ---- GDI API ---- */
HDC     CreateDC(LPCSTR lpszDriver, LPCSTR lpszDevice, LPCSTR lpszOutput, const void *lpInitData);
HDC     CreateIC(LPCSTR lpszDriver, LPCSTR lpszDevice, LPCSTR lpszOutput, const void *lpInitData);
HDC     CreateCompatibleDC(HDC hdc);
BOOL    DeleteDC(HDC hdc);
HBITMAP CreateCompatibleBitmap(HDC hdc, int nWidth, int nHeight);
HBITMAP CreateDiscardableBitmap(HDC hdc, int nWidth, int nHeight);
HBITMAP CreateDIBitmap(HDC hdc, const BITMAPINFOHEADER *lpbmih, DWORD fdwInit,
                       const void *lpbInit, const BITMAPINFO *lpbmi, UINT fuUsage);
HPEN    CreatePen(int fnPenStyle, int nWidth, COLORREF crColor);
HBRUSH  CreateSolidBrush(COLORREF crColor);
HBRUSH  CreatePatternBrush(HBITMAP hbmp);
HFONT   CreateFontIndirect(const LOGFONT *lplf);
COLORREF GetNearestColor(HDC hdc, COLORREF crColor);
BOOL    RectVisible(HDC hdc, const RECT *lprc);
HGDIOBJ GetStockObject(int fnObject);
HGDIOBJ SelectObject(HDC hdc, HGDIOBJ hgdiobj);
BOOL    DeleteObject(HGDIOBJ hObject);
int     GetObject(HGDIOBJ hgdiobj, int cbBuffer, LPVOID lpvObject);
int     GetDeviceCaps(HDC hdc, int nIndex);

BOOL    BitBlt(HDC hdcDest, int nXDest, int nYDest, int nWidth, int nHeight,
               HDC hdcSrc, int nXSrc, int nYSrc, DWORD dwRop);
BOOL    PatBlt(HDC hdc, int nXLeft, int nYLeft, int nWidth, int nHeight, DWORD dwRop);
int     SetDIBitsToDevice(HDC hdc, int XDest, int YDest, DWORD dwWidth, DWORD dwHeight,
                          int XSrc, int YSrc, UINT uStartScan, UINT cScanLines,
                          const void *lpvBits, const BITMAPINFO *lpbmi, UINT fuColorUse);
int     GetDIBits(HDC hdc, HBITMAP hbm, UINT uStartScan, UINT cScanLines,
                  void *lpvBits, LPBITMAPINFO lpbmi, UINT fuColorUse);
int     SetDIBits(HDC hdc, HBITMAP hbm, UINT uStartScan, UINT cScanLines,
                  const void *lpvBits, const BITMAPINFO *lpbmi, UINT fuColorUse);
COLORREF SetPixel(HDC hdc, int X, int Y, COLORREF crColor);
COLORREF GetPixel(HDC hdc, int X, int Y);
int     SetROP2(HDC hdc, int fnDrawMode);
BOOL    MoveTo(HDC hdc, int X, int Y);
BOOL    LineTo(HDC hdc, int XEnd, int YEnd);
BOOL    Rectangle(HDC hdc, int nLeftRect, int nTopRect, int nRightRect, int nBottomRect);
BOOL    RoundRect(HDC hdc, int nLeftRect, int nTopRect, int nRightRect, int nBottomRect, int nWidth, int nHeight);
BOOL    Ellipse(HDC hdc, int nLeftRect, int nTopRect, int nRightRect, int nBottomRect);
int     FillRect(HDC hDC, const RECT *lprc, HBRUSH hbr);
int     FrameRect(HDC hDC, const RECT *lprc, HBRUSH hbr);
BOOL    InvertRect(HDC hDC, const RECT *lprc);
BOOL    TextOut(HDC hdc, int nXStart, int nYStart, LPCSTR lpString, int cbString);
BOOL    ExtTextOut(HDC hdc, int X, int Y, UINT fuOptions, const RECT *lprc,
                   LPCSTR lpString, UINT cbCount, const INT *lpDx);
int     DrawText(HDC hDC, LPCSTR lpString, int nCount, LPRECT lpRect, UINT uFormat);
COLORREF SetTextColor(HDC hdc, COLORREF crColor);
COLORREF SetBkColor(HDC hdc, COLORREF crColor);
int     SetBkMode(HDC hdc, int iBkMode);
UINT    SetTextAlign(HDC hdc, UINT fMode);
DWORD   GetTextExtent(HDC hdc, LPCSTR lpString, int cbString);
BOOL    GetTextMetrics(HDC hdc, LPTEXTMETRIC lptm);
BOOL    DrawIcon(HDC hDC, int X, int Y, HICON hIcon);

/* ---- Win16 structs for file I/O, DIB core, palettes, metafiles ---- */
typedef struct tagOFSTRUCT {
    BYTE cBytes;
    BYTE fFixedDisk;
    WORD nErrCode;
    BYTE reserved[4];
    char szPathName[OFS_MAXPATHNAME];
} OFSTRUCT, *POFSTRUCT, *LPOFSTRUCT;

typedef struct tagRGBTRIPLE {
    BYTE rgbtBlue;
    BYTE rgbtGreen;
    BYTE rgbtRed;
} RGBTRIPLE, *LPRGBTRIPLE;

typedef struct tagBITMAPCOREHEADER {
    DWORD bcSize;
    WORD  bcWidth;
    WORD  bcHeight;
    WORD  bcPlanes;
    WORD  bcBitCount;
} BITMAPCOREHEADER, *LPBITMAPCOREHEADER;

typedef struct tagPALETTEENTRY {
    BYTE peRed;
    BYTE peGreen;
    BYTE peBlue;
    BYTE peFlags;
} PALETTEENTRY, *PPALETTEENTRY, *LPPALETTEENTRY;

typedef struct tagLOGPALETTE {
    WORD         palVersion;
    WORD         palNumEntries;
    PALETTEENTRY palPalEntry[1];
} LOGPALETTE, *PLOGPALETTE, *LPLOGPALETTE;

typedef struct tagMETAFILEPICT {
    int       mm;
    int       xExt;
    int       yExt;
    HMETAFILE hMF;
} METAFILEPICT, *LPMETAFILEPICT;

typedef HANDLE HPALETTE;

typedef struct tagCLIENTCREATESTRUCT {
    HANDLE hWindowMenu;
    UINT   idFirstChild;
} CLIENTCREATESTRUCT, *LPCLIENTCREATESTRUCT;

typedef struct tagMDICREATESTRUCT {
    LPCSTR szClass;
    LPCSTR szTitle;
    HANDLE hOwner;
    int    x, y, cx, cy;
    DWORD  style;
    LPARAM lParam;
} MDICREATESTRUCT, *LPMDICREATESTRUCT;

typedef struct tagWINDOWPLACEMENT {
    UINT  length;
    UINT  flags;
    UINT  showCmd;
    POINT ptMinPosition;
    POINT ptMaxPosition;
    RECT  rcNormalPosition;
} WINDOWPLACEMENT, *LPWINDOWPLACEMENT;

typedef struct tagDRAWITEMSTRUCT {
    UINT   CtlType;
    UINT   CtlID;
    UINT   itemID;
    UINT   itemAction;
    UINT   itemState;
    HWND   hwndItem;
    HDC    hDC;
    RECT   rcItem;
    DWORD  itemData;
} DRAWITEMSTRUCT, *LPDRAWITEMSTRUCT;

typedef struct tagMEASUREITEMSTRUCT {
    UINT  CtlType;
    UINT  CtlID;
    UINT  itemID;
    UINT  itemWidth;
    UINT  itemHeight;
    DWORD itemData;
} MEASUREITEMSTRUCT, *LPMEASUREITEMSTRUCT;

typedef struct tagDELETEITEMSTRUCT {
    UINT  CtlType;
    UINT  CtlID;
    UINT  itemID;
    HWND  hwndItem;
    DWORD itemData;
} DELETEITEMSTRUCT, *LPDELETEITEMSTRUCT;

typedef struct tagRASTERIZER_STATUS {
    short nSize;
    short wFlags;
    short nLanguageID;
} RASTERIZER_STATUS, *LPRASTERIZER_STATUS;

BOOL    GetRasterizerCaps(LPRASTERIZER_STATUS lprs, int cb);

/* ---- Win16 File I/O API ---- */
HFILE   OpenFile(LPCSTR lpFileName, LPOFSTRUCT lpReOpenBuff, UINT uStyle);
HFILE   _lopen(LPCSTR lpPathName, int iReadWrite);
HFILE   _lcreat(LPCSTR lpPathName, int iAttribute);
int     _lclose(HFILE hFile);
UINT    _lread(HFILE hFile, void *lpBuffer, UINT uBytes);
UINT    _lwrite(HFILE hFile, const char *lpBuffer, UINT uBytes);
LONG    _llseek(HFILE hFile, LONG lOffset, int iOrigin);

/* ---- Win16 Clipboard viewer & metafile/palette stubs ---- */
HWND    SetClipboardViewer(HWND hWndNewViewer);
BOOL    ChangeClipboardChain(HWND hWndRemove, HWND hWndNewNext);
HWND    GetClipboardOwner(void);
HWND    GetClipboardViewer(void);
UINT    EnumClipboardFormats(UINT format);
int     GetClipboardFormatName(UINT format, LPSTR lpszFormatName, int cchMaxCount);
UINT    RegisterClipboardFormat(LPCSTR lpszFormat);
UINT    CountClipboardFormats(void);
BOOL    SetWindowOrg(HDC hdc, int X, int Y);
BOOL    SetWindowExt(HDC hdc, int nXExtent, int nYExtent);
BOOL    SetViewportOrg(HDC hdc, int X, int Y);
BOOL    SetViewportExt(HDC hdc, int nXExtent, int nYExtent);
BOOL    SetMapMode(HDC hdc, int fnMapMode);
DWORD   GetBrushOrg(HDC hdc);
DWORD   SetBrushOrg(HDC hdc, int nXOrg, int nYOrg);
HBRUSH  CreateHatchBrush(int fnStyle, COLORREF clrref);
HRGN    CreatePolygonRgn(const POINT *lppt, int cPoints, int fnPolyFillMode);
BOOL    PtInRegion(HRGN hrgn, int X, int Y);
BOOL    LPtoDP(HDC hdc, LPPOINT lpPoints, int nCount);
BOOL    DPtoLP(HDC hdc, LPPOINT lpPoints, int nCount);

/* ---- Caret API ---- */
void    CreateCaret(HWND hWnd, HBITMAP hBitmap, int nWidth, int nHeight);
void    DestroyCaret(void);
void    ShowCaret(HWND hWnd);
void    HideCaret(HWND hWnd);
void    SetCaretPos(int X, int Y);
UINT    GetCaretBlinkTime(void);
void    SetCaretBlinkTime(UINT ms);

/* ---- Win3.1 Registry API (reg.ini) ---- */
LONG    RegOpenKey(HKEY hKey, LPCSTR lpSubKey, HKEY *phkResult);
LONG    RegCreateKey(HKEY hKey, LPCSTR lpSubKey, HKEY *phkResult);
LONG    RegCloseKey(HKEY hKey);
LONG    RegDeleteKey(HKEY hKey, LPCSTR lpSubKey);
LONG    RegEnumKey(HKEY hKey, DWORD dwIndex, LPSTR lpName, DWORD cbName);
LONG    RegQueryValue(HKEY hKey, LPCSTR lpSubKey, LPSTR lpValue, LONG *lpcbValue);
LONG    RegSetValue(HKEY hKey, LPCSTR lpSubKey, DWORD dwType, LPCSTR lpData, DWORD cbData);

/* ---- Win3.1 Serial Comm API (POSIX termios) ---- */
int     OpenComm(LPCSTR lpszDevControl, UINT cbInQueue, UINT cbOutQueue);
int     CloseComm(int idComDev);
int     ReadComm(int idComDev, void *lpvBuf, int cbRead);
int     WriteComm(int idComDev, const void *lpvBuf, int cbWrite);
int     FlushComm(int idComDev, int fnQueue);
int     GetCommState(int idComDev, DCB *lpdcb);
int     SetCommState(const DCB *lpdcb);
int     GetCommError(int idComDev, COMSTAT *lpStat);
int     SetCommBreak(int idComDev);
int     ClearCommBreak(int idComDev);
UINT   *SetCommEventMask(int idComDev, UINT fuEvtMask);
LONG    EscapeCommFunction(int idComDev, int nFunction);

/* ---- Atoms, Window Enumeration, and Shell Drag-and-Drop ---- */
ATOM    GlobalFindAtom(LPCSTR lpString);
ATOM    GlobalAddAtom(LPCSTR lpString);
ATOM    GlobalDeleteAtom(ATOM nAtom);
UINT    GlobalGetAtomName(ATOM nAtom, LPSTR lpBuffer, int nSize);
ATOM    FindAtom(LPCSTR lpString);
ATOM    AddAtom(LPCSTR lpString);
ATOM    DeleteAtom(ATOM nAtom);
UINT    GetAtomName(ATOM nAtom, LPSTR lpBuffer, int nSize);
BOOL    EnumWindows(FARPROC lpEnumFunc, LPARAM lParam);
BOOL    EnumChildWindows(HWND hWndParent, FARPROC lpEnumFunc, LPARAM lParam);
void    DragAcceptFiles(HWND hWnd, BOOL fAccept);
void    DragFinish(HANDLE hDrop);
UINT    DragQueryFile(HANDLE hDrop, UINT iFile, LPSTR lpszFile, UINT cch);
BOOL    DragQueryPoint(HANDLE hDrop, LPPOINT lppt);
HPALETTE CreatePalette(const LOGPALETTE *lplgpl);
HPALETTE SelectPalette(HDC hdc, HPALETTE hpal, BOOL bForceBackground);
UINT    RealizePalette(HDC hdc);
UINT    GetPaletteEntries(HPALETTE hpal, UINT iStart, UINT cEntries, LPPALETTEENTRY lppe);
UINT    SetPaletteEntries(HPALETTE hpal, UINT iStart, UINT cEntries, const PALETTEENTRY *lppe);
int     StretchDIBits(HDC hdc, int XDest, int YDest, int nDestWidth, int nDestHeight,
                      int XSrc, int YSrc, int nSrcWidth, int nSrcHeight,
                      const void *lpBits, const BITMAPINFO *lpBitsInfo, UINT iUsage, DWORD dwRop);
LONG    SetBitmapBits(HBITMAP hbmp, DWORD cbBuffer, const void *lpvBits);
LONG    GetBitmapBits(HBITMAP hbmp, LONG cbBuffer, void *lpvBits);
DWORD   SetBitmapDimension(HBITMAP hbmp, int nWidth, int nHeight);
DWORD   GetBitmapDimension(HBITMAP hbmp);
int     SetStretchBltMode(HDC hdc, int nStretchMode);
int     GetStretchBltMode(HDC hdc);
int     SetPolyFillMode(HDC hdc, int nPolyFillMode);
int     GetPolyFillMode(HDC hdc);
void    GetKeyboardState(BYTE *lpKeyState);
void    SetKeyboardState(const BYTE *lpKeyState);
int     GetKeyNameText(LONG lParam, LPSTR lpString, int nSize);
BOOL    FlashWindow(HWND hWnd, BOOL bInvert);
int     Escape(HDC hdc, int nEscape, int cbInput, LPCSTR lpvInData, void *lpvOutData);
BOOL    PlayMetaFile(HDC hdc, HMETAFILE hmf);
HMETAFILE CopyMetaFile(HMETAFILE hmfSrc, LPCSTR lpszFile);
BOOL    DeleteMetaFile(HMETAFILE hmf);

/* ---- Win16 Sound API (MMSound) ---- */
int     OpenSound(void);
void    CloseSound(void);
int     SetVoiceAccent(int voice, int tempo, int volume, int mode, int pitch);
int     SetVoiceNote(int voice, int note, int duration, int dots);
int     StartSound(void);
int     StopSound(void);
#endif /* !RC_INVOKED */

#ifdef __cplusplus
}
#endif

#endif /* WYN_WINDOWS_H */
