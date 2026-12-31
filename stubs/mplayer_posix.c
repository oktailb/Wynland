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

/* Registry (reg.ini) APIs are provided by libwyn31 (wyn_kernel.c). */

int SetStretchBltMode(HDC hdc, int nStretchMode) {
    (void)hdc; (void)nStretchMode;
    return 1;
}

/* CreatePatternBrush is provided by libwyn31 (wyn_gdi.c). */
