/*
 * stubs/calendar_posix.c - Minimal POSIX replacements for calendar's
 * caldt.asm and callib.asm (real localtime() + POSIX file ops).
 */
#include <fcntl.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>
#include "windows.h"

typedef struct {
    WORD wMonth; /* 0..11 */
    WORD wDay;   /* 0..30 */
    WORD wYear;  /* year - 1980 */
} CAL_D3;

void ReadClock(CAL_D3 *pd3, WORD *ptm) {
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (!lt) return;
    if (pd3) {
        pd3->wMonth = (WORD)lt->tm_mon;
        pd3->wDay = (WORD)(lt->tm_mday - 1);
        pd3->wYear = (WORD)((lt->tm_year + 1900) >= 1980 ? (lt->tm_year + 1900 - 1980) : 0);
    }
    if (ptm) {
        *ptm = (WORD)(lt->tm_hour * 60 + lt->tm_min);
    }
}

unsigned long mylmul(unsigned int a, unsigned int b) {
    return (unsigned long)(WORD)a * (unsigned long)(WORD)b;
}

BOOL FDosDelete(LPCSTR path) {
    return (path && unlink(path) == 0) ? TRUE : FALSE;
}

BOOL FDosRename(LPCSTR old_path, LPCSTR new_path) {
    return (old_path && new_path && rename(old_path, new_path) == 0) ? TRUE : FALSE;
}

int GetCurDrive(void) {
    return 'C';
}

void GetDosDate(BYTE *pdd) {
    if (!pdd) return;
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (!lt) return;
    WORD yr = (WORD)(lt->tm_year + 1900);
    pdd[0] = (BYTE)lt->tm_wday;
    pdd[1] = (BYTE)lt->tm_mday;
    pdd[2] = (BYTE)(lt->tm_mon + 1);
    pdd[3] = (BYTE)(yr & 0xFF);
    pdd[4] = (BYTE)((yr >> 8) & 0xFF);
}

void GetDosTime(BYTE *pdt) {
    if (!pdt) return;
    time_t now = time(NULL);
    struct tm *lt = localtime(&now);
    if (!lt) return;
    pdt[0] = 0;
    pdt[1] = (BYTE)lt->tm_sec;
    pdt[2] = (BYTE)lt->tm_min;
    pdt[3] = (BYTE)lt->tm_hour;
}

BOOL AnyPopup(void) { return FALSE; }
BOOL FlashWindow(HWND hWnd, BOOL bInvert) { (void)hWnd; (void)bInvert; return FALSE; }
BOOL HiliteMenuItem(HWND hWnd, HMENU hMenu, UINT uItem, UINT uHilite) {
    (void)hWnd; (void)hMenu; (void)uItem; (void)uHilite;
    return TRUE;
}
UINT GetTempFileName(BYTE cDriveLetter, LPCSTR lpszPrefix, UINT uUnique, LPSTR lpTempFileName) {
    (void)cDriveLetter;
    static UINT seq = 1;
    UINT id = uUnique ? uUnique : (seq++ + ((UINT)getpid() & 0x0FFFU));
    if (lpTempFileName) {
        snprintf(lpTempFileName, 256, "/tmp/%s%04x.tmp", lpszPrefix ? lpszPrefix : "cal", id & 0xFFFFU);
        if (uUnique == 0) {
            int fd = open(lpTempFileName, O_CREAT | O_RDWR, 0600);
            if (fd < 0) return 0;
            close(fd);
        }
    }
    return id ? id : 1;
}
