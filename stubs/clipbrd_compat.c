#include <unistd.h>
#include "windows.h"

int SetCurrentDrive(int drive) {
    (void)drive;
    return 1;
}

int SetCurrentDirectory(LPSTR path) {
    if (!path) return -1;
    return chdir(path);
}
