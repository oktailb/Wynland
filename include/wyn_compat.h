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

#endif /* WYN_COMPAT_H */
