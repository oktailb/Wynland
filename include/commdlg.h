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
    UINT      nFontType;
    INT       nSizeMin;
    INT       nSizeMax;
} CHOOSEFONT, *LPCHOOSEFONT;

BOOL ChooseFont(LPCHOOSEFONT lpcf);

#define OFN_READONLY          0x00000001L
#define OFN_OVERWRITEPROMPT   0x00000002L
#define OFN_HIDEREADONLY      0x00000004L
#define OFN_NOCHANGEDIR       0x00000008L
#define OFN_SHOWHELP          0x00000010L
#define OFN_ENABLEHOOK        0x00000020L
#define OFN_ENABLETEMPLATE    0x00000040L
#define OFN_NOVALIDATE        0x00000100L
#define OFN_ALLOWMULTISELECT  0x00000200L
#define OFN_EXTENSIONDIFFERENT 0x00000400L
#define OFN_PATHMUSTEXIST     0x00000800L
#define OFN_FILEMUSTEXIST     0x00001000L
#define OFN_CREATEPROMPT      0x00002000L
#define OFN_SHAREAWARE        0x00004000L
#define OFN_NOREADONLYRETURN  0x00008000L
#define OFN_NOTESTFILECREATE  0x00010000L

typedef struct tagOFN {
    DWORD     lStructSize;
    HWND      hwndOwner;
    HINSTANCE hInstance;
    LPCSTR    lpstrFilter;
    LPSTR     lpstrCustomFilter;
    DWORD     nMaxCustFilter;
    DWORD     nFilterIndex;
    LPSTR     lpstrFile;
    DWORD     nMaxFile;
    LPSTR     lpstrFileTitle;
    DWORD     nMaxFileTitle;
    LPCSTR    lpstrInitialDir;
    LPCSTR    lpstrTitle;
    DWORD     Flags;
    UINT      nFileOffset;
    UINT      nFileExtension;
    LPCSTR    lpstrDefExt;
    LPARAM    lCustData;
    UINT      (*lpfnHook)(HWND, UINT, WPARAM, LPARAM);
    LPCSTR    lpTemplateName;
} OPENFILENAME, *LPOPENFILENAME;

BOOL  GetOpenFileName(LPOPENFILENAME lpofn);
BOOL  GetSaveFileName(LPOPENFILENAME lpofn);
int   GetFileTitle(LPCSTR lpszFile, LPSTR lpszTitle, UINT cbBuf);
DWORD CommDlgExtendedError(void);

#define FR_DOWN               0x00000001L
#define FR_WHOLEWORD          0x00000002L
#define FR_MATCHCASE          0x00000004L
#define FR_FINDNEXT           0x00000008L
#define FR_REPLACE            0x00000010L
#define FR_REPLACEALL         0x00000020L
#define FR_DIALOGTERM         0x00000040L
#define FR_SHOWHELP           0x00000080L
#define FR_ENABLEHOOK         0x00000100L
#define FR_ENABLETEMPLATE     0x00000200L
#define FR_NOUPDOWN           0x00000400L
#define FR_NOMATCHCASE        0x00000800L
#define FR_NOWHOLEWORD        0x00001000L
#define FR_ENABLETEMPLATEHANDLE 0x00002000L
#define FR_HIDEUPDOWN         0x00004000L
#define FR_HIDEMATCHCASE      0x00008000L
#define FR_HIDEWHOLEWORD      0x00010000L

#define FINDMSGSTRING "commdlg_FindReplace"
#define HELPMSGSTRING "commdlg_help"

typedef struct tagFINDREPLACE {
    DWORD     lStructSize;
    HWND      hwndOwner;
    HINSTANCE hInstance;
    DWORD     Flags;
    LPSTR     lpstrFindWhat;
    LPSTR     lpstrReplaceWith;
    UINT      wFindWhatLen;
    UINT      wReplaceWithLen;
    LPARAM    lCustData;
    UINT      (*lpfnHook)(HWND, UINT, WPARAM, LPARAM);
    LPCSTR    lpTemplateName;
} FINDREPLACE, *LPFINDREPLACE;

HWND FindText(LPFINDREPLACE lpfr);
HWND ReplaceText(LPFINDREPLACE lpfr);

#define PD_ALLPAGES           0x00000000L
#define PD_SELECTION          0x00000001L
#define PD_PAGENUMS           0x00000002L
#define PD_NOSELECTION        0x00000004L
#define PD_NOPAGENUMS         0x00000008L
#define PD_COLLATE            0x00000010L
#define PD_PRINTTOFILE        0x00000020L
#define PD_PRINTSETUP         0x00000040L
#define PD_NOWARNING          0x00000080L
#define PD_RETURNDC           0x00000100L
#define PD_RETURNIC           0x00000200L
#define PD_RETURNDEFAULT      0x00000400L
#define PD_SHOWHELP           0x00000800L
#define PD_ENABLEPRINTHOOK    0x00001000L
#define PD_ENABLESETUPHOOK    0x00002000L
#define PD_ENABLEPRINTTEMPLATE 0x00004000L
#define PD_ENABLESETUPTEMPLATE 0x00008000L

typedef struct tagPD {
    DWORD     lStructSize;
    HWND      hwndOwner;
    HGLOBAL   hDevMode;
    HGLOBAL   hDevNames;
    HDC       hDC;
    DWORD     Flags;
    UINT      nFromPage;
    UINT      nToPage;
    UINT      nMinPage;
    UINT      nMaxPage;
    UINT      nCopies;
    HINSTANCE hInstance;
    LPARAM    lCustData;
    UINT      (*lpfnPrintHook)(HWND, UINT, WPARAM, LPARAM);
    UINT      (*lpfnSetupHook)(HWND, UINT, WPARAM, LPARAM);
    LPCSTR    lpPrintTemplateName;
    LPCSTR    lpSetupTemplateName;
    HGLOBAL   hPrintTemplate;
    HGLOBAL   hSetupTemplate;
} PRINTDLG, *LPPRINTDLG;

typedef struct tagDEVNAMES {
    WORD wDriverOffset;
    WORD wDeviceOffset;
    WORD wOutputOffset;
    WORD wDefault;
} DEVNAMES, *LPDEVNAMES;

BOOL PrintDlg(LPPRINTDLG lppd);

#endif /* !RC_INVOKED */

#ifdef __cplusplus
}
#endif

#endif /* WYN_COMMDLG_H */
