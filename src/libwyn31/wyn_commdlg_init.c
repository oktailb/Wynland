/* Minimal initialization glue for original Microsoft sdk/commdlg sources. */
#include "windows.h"
#include "commdlg.h"

extern HANDLE  hinsCur;
extern DWORD   dwExtError;
extern DWORD   rgbClient;
extern HBITMAP hRainbowBitmap;
extern short   cyCaption, cyBorder, cyVScroll;
extern short   cxVScroll, cxBorder, cxSize;
extern BOOL    bMouse, bCursorLock, bWLO, bDBCS;
extern WORD    wWinVer, wDOSVer, msgHELP;
extern WORD    msgCOLOROK, msgSETRGB;

extern UINT RegisterWindowMessage(LPCSTR lpString);

char szmsgCOLOROK[]   = "commdlg_ColorOK";
char szmsgSETRGB[]    = "commdlg_SetRGBColor";
char szCommdlgHelp[]  = HELPMSGSTRING;

void wyn_commdlg_init(void) {
    hinsCur = 35;
    dwExtError = 0;
    bMouse = 1;
    bCursorLock = 0;
    bWLO = 0;
    bDBCS = 0;
    wWinVer = 0x030A;
    wDOSVer = 0x0500;
    cyCaption = GetSystemMetrics(SM_CYCAPTION);
    cyBorder  = GetSystemMetrics(SM_CYBORDER);
    cxBorder  = GetSystemMetrics(SM_CXBORDER);
    cyVScroll = GetSystemMetrics(SM_CYVSCROLL);
    cxVScroll = GetSystemMetrics(SM_CXVSCROLL);
    cxSize    = GetSystemMetrics(SM_CXSIZE);
    rgbClient = GetSysColor(COLOR_WINDOW);
    hRainbowBitmap = 0;
    msgCOLOROK = RegisterWindowMessage(szmsgCOLOROK);
    msgSETRGB  = RegisterWindowMessage(szmsgSETRGB);
    msgHELP    = RegisterWindowMessage(szCommdlgHelp);
}

void HourGlass(BOOL bOn) {
    SetCursor(LoadCursor(0, bOn ? IDC_WAIT : IDC_ARROW));
}

void TermFile(void) {}
void TermPrint(void) {}

BOOL IsValidMetaFile(HANDLE h) { (void)h; return FALSE; }
void MoveToEx_unused(void) {}
