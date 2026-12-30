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

/* Tiny window-property table for sysedit SaveAs/Open dialogs. */
static struct { HWND hwnd; char key[64]; HANDLE val; } g_props[64];
static int g_nprops = 0;

BOOL SetProp(HWND hWnd, LPCSTR lpString, HANDLE hData) {
    if (!lpString) return FALSE;
    for (int i = 0; i < g_nprops; ++i) {
        if (g_props[i].hwnd == hWnd && strcasecmp(g_props[i].key, lpString) == 0) {
            g_props[i].val = hData;
            return TRUE;
        }
    }
    if (g_nprops >= 64) return FALSE;
    g_props[g_nprops].hwnd = hWnd;
    snprintf(g_props[g_nprops].key, sizeof(g_props[g_nprops].key), "%s", lpString);
    g_props[g_nprops].val = hData;
    g_nprops++;
    return TRUE;
}

HANDLE GetProp(HWND hWnd, LPCSTR lpString) {
    if (!lpString) return 0;
    for (int i = 0; i < g_nprops; ++i) {
        if (g_props[i].hwnd == hWnd && strcasecmp(g_props[i].key, lpString) == 0) {
            return g_props[i].val;
        }
    }
    return 0;
}

HANDLE RemoveProp(HWND hWnd, LPCSTR lpString) {
    if (!lpString) return 0;
    for (int i = 0; i < g_nprops; ++i) {
        if (g_props[i].hwnd == hWnd && strcasecmp(g_props[i].key, lpString) == 0) {
            HANDLE v = g_props[i].val;
            g_props[i] = g_props[--g_nprops];
            return v;
        }
    }
    return 0;
}

int DlgDirList(HWND hDlg, LPSTR lpPathSpec, int nIDListBox, int nIDStaticPath, UINT uFileType) {
    (void)hDlg; (void)lpPathSpec; (void)nIDListBox; (void)nIDStaticPath; (void)uFileType;
    return 1;
}

BOOL DlgDirSelect(HWND hDlg, LPSTR lpString, int nIDListBox) {
    (void)hDlg; (void)lpString; (void)nIDListBox;
    return FALSE;
}

UINT GetTempFileName(BYTE cDriveLetter, LPCSTR lpszPrefix, UINT uUnique, LPSTR lpTempFileName) {
    (void)cDriveLetter;
    static UINT seq = 1;
    UINT id = uUnique ? uUnique : seq++;
    if (lpTempFileName) {
        snprintf(lpTempFileName, 256, "/tmp/%s%04x.tmp", lpszPrefix ? lpszPrefix : "syd", id & 0xFFFFU);
    }
    return id;
}

int DialogBoxParam(HINSTANCE hInst, LPCSTR tmpl, HWND hwndParent, FARPROC lpfn, LPARAM lp) {
    (void)lp;
    return DialogBox(hInst, tmpl, hwndParent, lpfn);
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
