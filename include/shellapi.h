#ifndef WYN_SHELLAPI_H
#define WYN_SHELLAPI_H

#include "windows.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SE_ERR_SHARE           26
#define SE_ERR_ASSOCINCOMPLETE 27
#define SE_ERR_DDETIMEOUT      28
#define SE_ERR_DDEFAIL         29
#define SE_ERR_DDEBUSY         30
#define SE_ERR_NOASSOC         31

int    ShellAbout(HWND hWnd, LPSTR szApp, LPSTR szOtherStuff, HICON hIcon);
HICON  ExtractIcon(HINSTANCE hInst, LPCSTR lpszExeFileName, UINT nIconIndex);
HINSTANCE ShellExecute(HWND hwnd, LPCSTR lpOperation, LPCSTR lpFile,
                       LPCSTR lpParameters, LPCSTR lpDirectory, int nShowCmd);

#ifdef __cplusplus
}
#endif

#endif /* WYN_SHELLAPI_H */
