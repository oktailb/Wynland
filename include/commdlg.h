#ifndef WYN_COMMDLG_H
#define WYN_COMMDLG_H

#include "windows.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef RC_INVOKED

#define CF_SCREENFONTS        0x00000001L
#define CF_PRINTERFONTS       0x00000002L
#define CF_BOTH               (CF_SCREENFONTS | CF_PRINTERFONTS)
#define CF_SHOWHELP           0x00000004L
#define CF_ENABLEHOOK         0x00000008L
#define CF_ENABLETEMPLATE     0x00000010L
#define CF_INITTOLOGFONTSTRUCT 0x00000040L
#define CF_USESTYLE           0x00000080L
#define CF_EFFECTS            0x00000100L
#define CF_APPLY              0x00000200L
#define CF_ANSIONLY           0x00000400L
#define CF_NOVECTORFONTS      0x00000800L
#define CF_NOSIMULATIONS      0x00001000L
#define CF_LIMITSIZE          0x00002000L
#define CF_FIXEDPITCHONLY     0x00004000L
#define CF_SCALABLEONLY       0x00020000L
#define CF_TTONLY             0x00040000L
#define CF_FORCEFONTEXIST     0x00010000L
#define CF_NOFACESEL          0x00080000L

typedef struct tagCHOOSEFONT {
    DWORD     lStructSize;
    HWND      hwndOwner;
    HDC       hDC;
    LPLOGFONT lpLogFont;
    INT       iPointSize;
    DWORD     Flags;
    COLORREF  rgbColors;
    LPARAM    lCustData;
    UINT      (*lpfnHook)(HWND, UINT, WPARAM, LPARAM);
    LPCSTR    lpTemplateName;
    HINSTANCE hInstance;
    LPSTR     lpszStyle;
    WORD      nFontType;
    INT       nSizeMin;
    INT       nSizeMax;
} CHOOSEFONT, *LPCHOOSEFONT;

BOOL ChooseFont(LPCHOOSEFONT lpcf);

#endif /* !RC_INVOKED */

#ifdef __cplusplus
}
#endif

#endif /* WYN_COMMDLG_H */
