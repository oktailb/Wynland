#ifndef WYN_SHELLAPI_H
#define WYN_SHELLAPI_H

#include "windows.h"

#ifdef __cplusplus
extern "C" {
#endif

int ShellAbout(HWND hWnd, LPCSTR szApp, LPCSTR szOtherStuff, HICON hIcon);

#ifdef __cplusplus
}
#endif

#endif /* WYN_SHELLAPI_H */
