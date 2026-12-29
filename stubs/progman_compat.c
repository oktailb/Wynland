#define _POSIX_C_SOURCE 200809L

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "windows.h"

static int g_dos_err = 0;

void *lmemcpy(void *dst, const void *src, unsigned int cb) {
    return memcpy(dst, src, (size_t)cb);
}

void *lmemmove(void *dst, const void *src, unsigned int cb) {
    return memmove(dst, src, (size_t)cb);
}

int PathType(LPSTR path) {
    struct stat st;
    if (!path || stat(path, &st) != 0) {
        g_dos_err = errno;
        return 0;
    }
    if (S_ISDIR(st.st_mode)) return 2;
    return 1;
}

DWORD FileTime(int fh) {
    struct stat st;
    if (fstat(fh, &st) != 0) return 0;
    return (DWORD)st.st_mtime;
}

int IsReadOnly(LPSTR path) {
    if (!path) return 0;
    char buf[512];
    snprintf(buf, sizeof(buf), "%s", path);
    for (char *p = buf; *p; ++p) if (*p == '\\') *p = '/';
    if (access(buf, W_OK) == 0) return 0;
    char *base = strrchr(buf, '/');
    if (base) {
        for (char *p = base + 1; *p; ++p) *p = (char)tolower((unsigned char)*p);
    }
    return (access(buf, W_OK) != 0) ? 1 : 0;
}

int GetDOSErrorCode(void) { return g_dos_err; }
int GetCurrentDrive(void) { return 0; }
int SetCurrentDrive(int drive) { (void)drive; return 1; }

int GetCurrentDirectory(int drive, LPSTR buf) {
    (void)drive;
    if (!buf) return -1;
    if (!getcwd(buf, 256)) { g_dos_err = errno; return -1; }
    return 0;
}

int SetCurrentDirectory(LPSTR path) {
    if (!path) return -1;
    if (chdir(path) != 0) { g_dos_err = errno; return -1; }
    return 0;
}

int DosDelete(LPSTR path) {
    if (!path) return -1;
    if (unlink(path) != 0) { g_dos_err = errno; return -1; }
    return 0;
}

int DosRename(LPSTR oldpath, LPSTR newpath) {
    if (!oldpath || !newpath) return -1;
    if (rename(oldpath, newpath) != 0) { g_dos_err = errno; return -1; }
    return 0;
}

HANDLE SimpleFindResource(HINSTANCE hInst, LPCSTR name, LPCSTR type) {
    return (HANDLE)FindResource(hInst, name, type);
}

void CalcChildScroll(HWND hwnd, int sb) {
    (void)hwnd; (void)sb;
}
