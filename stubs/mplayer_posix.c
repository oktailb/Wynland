/* Minimal Win16 compat stubs for original sonic/mplayer (replaces math.asm). */
#include <stdint.h>
#include "windows.h"

LONG muldiv32(LONG lNumber, LONG lNumerator, LONG lDenominator) {
    if (lDenominator == 0) return 0;
    int64_t num = (int64_t)lNumber * (int64_t)lNumerator;
    int64_t den = (int64_t)lDenominator;
    if ((num >= 0 && den > 0) || (num <= 0 && den < 0)) {
        return (LONG)((num + den / 2) / den);
    }
    return (LONG)((num - den / 2) / den);
}

LPARAM MAKELPARAM(WORD l, WORD h) {
    return (LPARAM)(((DWORD)l & 0xFFFFU) | (((DWORD)h & 0xFFFFU) << 16));
}

UINT LocalCompact(UINT uMinFree) {
    (void)uMinFree;
    return 65536;
}

LONG RegQueryValue(DWORD hKey, LPCSTR lpSubKey, LPSTR lpValue, LONG *lpcbValue) {
    (void)hKey; (void)lpSubKey;
    if (lpValue && lpcbValue && *lpcbValue > 0) lpValue[0] = '\0';
    return 2; /* ERROR_FILE_NOT_FOUND */
}

LONG RegSetValue(DWORD hKey, LPCSTR lpSubKey, DWORD dwType, LPCSTR lpData, DWORD cbData) {
    (void)hKey; (void)lpSubKey; (void)dwType; (void)lpData; (void)cbData;
    return 0;
}

int SetStretchBltMode(HDC hdc, int nStretchMode) {
    (void)hdc; (void)nStretchMode;
    return 1;
}

HBRUSH CreatePatternBrush(HBITMAP hbmp) {
    (void)hbmp;
    return GetStockObject(LTGRAY_BRUSH);
}
