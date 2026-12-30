#ifndef WYN_COMPAT_H
#define WYN_COMPAT_H

/* Neutralize 16-bit segmented x86 Microsoft C keywords so original Win3.1
 * sources compile unmodified on x86_64 Linux. */
#ifndef FAR
#define FAR
#endif
#ifndef NEAR
#define NEAR
#endif
#ifndef HUGE
#define HUGE
#endif
#ifndef PASCAL
#define PASCAL
#endif
#ifndef CDECL
#define CDECL
#endif
#ifndef EXPORT
#define EXPORT
#endif
#ifndef CALLBACK
#define CALLBACK
#endif
#ifndef WINAPI
#define WINAPI
#endif
#ifndef API
#define API
#endif
#ifndef APIENTRY
#define APIENTRY
#endif

#define far
#define near
#define huge
#define pascal
#define cdecl
#define _far
#define _near
#define _huge
#define _pascal
#define _cdecl
#define _export
#define _loadds
#define _saveregs
#define _fastcall
#define __fastcall
#define _fortran
#define _interrupt
#define __far
#define __near
#define __huge
#define __pascal
#define __cdecl
#define __export
#define __loadds
#define __saveregs
#define __based(x)
#define _based(x)

/* Neutralize MSVC 16-bit pragmas when needed. */
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif

/* Legacy SVID/MSVC matherr() support (removed in glibc >= 2.27). */
#ifndef RC_INVOKED
#ifndef _EXCEPTION_DEFINED
#define _EXCEPTION_DEFINED
struct exception {
    int    type;
    char  *name;
    double arg1;
    double arg2;
    double retval;
};
#endif
#ifndef DOMAIN
#define DOMAIN    1
#endif
#ifndef SING
#define SING      2
#endif
#ifndef OVERFLOW
#define OVERFLOW  3
#endif
#ifndef UNDERFLOW
#define UNDERFLOW 4
#endif
#ifndef TLOSS
#define TLOSS     5
#endif
#ifndef PLOSS
#define PLOSS     6
#endif
#ifndef FPE_ZERODIVIDE
#define FPE_ZERODIVIDE 0x83
#endif
#ifndef FPE_OVERFLOW
#define FPE_OVERFLOW   0x84
#endif
#ifndef FPE_UNDERFLOW
#define FPE_UNDERFLOW  0x85
#endif
#endif /* !RC_INVOKED */

#endif /* WYN_COMPAT_H */
