#ifndef WYN_WINEXP_H
#define WYN_WINEXP_H

#include "windows.h"

#ifdef __cplusplus
extern "C" {
#endif

#ifndef RC_INVOKED
LPSTR   lstrbscan(LPSTR, LPSTR);
LPSTR   lstrbskip(LPSTR, LPSTR);
int     OpenPathName(LPSTR, int);
int     DeletePathName(LPSTR);
WORD    _ldup(int);
BOOL    WaitEvent(HANDLE);
BOOL    PostEvent(HANDLE);
BOOL    KillTask(HANDLE);
BOOL    SetPrtScHook(FARPROC);
FARPROC GetPrtScHook(void);
HANDLE  GetDSModule(WORD);
HANDLE  GetDSInstance(WORD);
#endif /* !RC_INVOKED */

#ifdef __cplusplus
}
#endif

#endif /* WYN_WINEXP_H */
