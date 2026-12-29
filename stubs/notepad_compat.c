#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include "windows.h"

BYTE dosal, dosah, dosbl, dosbh, doscl, dosch, dosdl, dosdh;
WORD dosax, dosbx, doscx, dosdx;

int DosCall(void) {
    /* Legacy DOS int 21h stub (file ops go through POSIX shims in libwyn31). */
    return 0;
}

int Remove(LPSTR pch) {
    if (!pch) return -1;
    return unlink(pch);
}

/* Portable C replacements for apps/common/lstrfns.c (uses inline x86 _asm). */
LPSTR StrStr(LPSTR lpFirst, LPSTR lpSrch) {
    if (!lpFirst || !lpSrch) return NULL;
    return strstr(lpFirst, lpSrch);
}

LPSTR StrStrI(LPSTR lpFirst, LPSTR lpSrch) {
    if (!lpFirst || !lpSrch) return NULL;
    size_t n = strlen(lpSrch);
    if (n == 0) return lpFirst;
    for (LPSTR p = lpFirst; *p; ++p) {
        if (strncasecmp(p, lpSrch, n) == 0) return p;
    }
    return NULL;
}

LPSTR StrRStr(LPSTR lpSource, LPSTR lpLast, LPSTR lpSrch) {
    if (!lpSource || !lpSrch) return NULL;
    size_t n = strlen(lpSrch);
    if (n == 0) return lpLast ? lpLast : lpSource + strlen(lpSource);
    LPSTR end = lpLast ? lpLast : lpSource + strlen(lpSource);
    LPSTR best = NULL;
    for (LPSTR p = lpSource; p + n <= end && *p; ++p) {
        if (strncmp(p, lpSrch, n) == 0) best = p;
    }
    return best;
}

LPSTR StrRStrI(LPSTR lpSource, LPSTR lpLast, LPSTR lpSrch) {
    if (!lpSource || !lpSrch) return NULL;
    size_t n = strlen(lpSrch);
    if (n == 0) return lpLast ? lpLast : lpSource + strlen(lpSource);
    LPSTR end = lpLast ? lpLast : lpSource + strlen(lpSource);
    LPSTR best = NULL;
    for (LPSTR p = lpSource; p + n <= end && *p; ++p) {
        if (strncasecmp(p, lpSrch, n) == 0) best = p;
    }
    return best;
}
