/*
 * stubs/sysedit_posix.c - Minimal POSIX replacements for sysedit/mpasm.asm.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "windows.h"

int _lrename(LPCSTR old_path, LPCSTR new_path) {
    if (!old_path || !new_path) return -1;
    return rename(old_path, new_path) == 0 ? 0 : -1;
}

int GetFileAttributes(LPCSTR path) {
    if (!path) return -1;
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    int attr = 0;
    if (S_ISDIR(st.st_mode)) attr |= 0x10;
    if (!(st.st_mode & S_IWUSR)) attr |= 0x01;
    return attr;
}

/* SetProp / GetProp / RemoveProp / DlgDirList / DlgDirSelect / DialogBoxParam are provided by libwyn31 (wyn_user.c). */

UINT GetTempFileName(BYTE cDriveLetter, LPCSTR lpszPrefix, UINT uUnique, LPSTR lpTempFileName) {
    (void)cDriveLetter;
    static UINT seq = 1;
    UINT id = uUnique ? uUnique : seq++;
    if (lpTempFileName) {
        snprintf(lpTempFileName, 256, "/tmp/%s%04x.tmp", lpszPrefix ? lpszPrefix : "syd", id & 0xFFFFU);
    }
    return id;
}

LPSTR StrStr(LPSTR lpFirst, LPSTR lpSrch) {
    return (lpFirst && lpSrch) ? strstr(lpFirst, lpSrch) : NULL;
}

LPSTR StrStrI(LPSTR lpFirst, LPSTR lpSrch) {
    if (!lpFirst || !lpSrch) return NULL;
    size_t n = strlen(lpSrch);
    for (char *p = lpFirst; *p; ++p) {
        if (strncasecmp(p, lpSrch, n) == 0) return p;
    }
    return NULL;
}

LPSTR StrRStr(LPSTR lpSource, LPSTR lpLast, LPSTR lpSrch) {
    if (!lpSource || !lpSrch) return NULL;
    size_t n = strlen(lpSrch);
    LPSTR end = lpLast ? lpLast : lpSource + strlen(lpSource);
    LPSTR best = NULL;
    for (char *p = lpSource; p < end; ++p) {
        if (strncmp(p, lpSrch, n) == 0) best = p;
    }
    return best;
}

LPSTR StrRStrI(LPSTR lpSource, LPSTR lpLast, LPSTR lpSrch) {
    if (!lpSource || !lpSrch) return NULL;
    size_t n = strlen(lpSrch);
    LPSTR end = lpLast ? lpLast : lpSource + strlen(lpSource);
    LPSTR best = NULL;
    for (char *p = lpSource; p < end; ++p) {
        if (strncasecmp(p, lpSrch, n) == 0) best = p;
    }
    return best;
}
