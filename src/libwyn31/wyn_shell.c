#define _GNU_SOURCE
#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700

#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#include "wyn_compat.h"
#include "shellapi.h"
#include "wyn_internal.h"
#include "mmsystem.h"

/* ---- Atoms (separate global and local tables, case-insensitive) ---- */
typedef struct WynAtomTable {
    char names[64][128];
    int  used[64];
    int  refs[64];
} WynAtomTable;

static WynAtomTable g_global_atoms;
static WynAtomTable g_local_atoms;

static ATOM atom_find_in(const WynAtomTable *t, LPCSTR lpString) {
    if (!lpString || !lpString[0]) return 0;
    for (int i = 0; i < 64; ++i) {
        if (t->used[i] && strcasecmp(t->names[i], lpString) == 0) {
            return (ATOM)(0xC000 + i);
        }
    }
    return 0;
}

static ATOM atom_add_in(WynAtomTable *t, LPCSTR lpString) {
    if (!lpString || !lpString[0]) return 0;
    ATOM existing = atom_find_in(t, lpString);
    if (existing) {
        t->refs[(int)existing - 0xC000]++;
        return existing;
    }
    for (int i = 0; i < 64; ++i) {
        if (!t->used[i]) {
            t->used[i] = 1;
            t->refs[i] = 1;
            snprintf(t->names[i], sizeof(t->names[i]), "%s", lpString);
            return (ATOM)(0xC000 + i);
        }
    }
    return 0;
}

static ATOM atom_delete_in(WynAtomTable *t, ATOM nAtom) {
    int idx = (int)nAtom - 0xC000;
    if (idx >= 0 && idx < 64 && t->used[idx]) {
        if (--t->refs[idx] <= 0) {
            t->used[idx] = 0;
            t->refs[idx] = 0;
            t->names[idx][0] = '\0';
        }
    }
    return 0;
}

static UINT atom_get_name_in(const WynAtomTable *t, ATOM nAtom, LPSTR lpBuffer, int nSize) {
    int idx = (int)nAtom - 0xC000;
    if (!lpBuffer || nSize <= 0 || idx < 0 || idx >= 64 || !t->used[idx]) {
        if (lpBuffer && nSize > 0) lpBuffer[0] = '\0';
        return 0;
    }
    int len = (int)strlen(t->names[idx]);
    if (len >= nSize) len = nSize - 1;
    memcpy(lpBuffer, t->names[idx], (size_t)len);
    lpBuffer[len] = '\0';
    return (UINT)len;
}

ATOM GlobalFindAtom(LPCSTR lpString) { return atom_find_in(&g_global_atoms, lpString); }
ATOM GlobalAddAtom(LPCSTR lpString) { return atom_add_in(&g_global_atoms, lpString); }
ATOM GlobalDeleteAtom(ATOM nAtom) { return atom_delete_in(&g_global_atoms, nAtom); }
UINT GlobalGetAtomName(ATOM nAtom, LPSTR lpBuffer, int nSize) {
    return atom_get_name_in(&g_global_atoms, nAtom, lpBuffer, nSize);
}

ATOM FindAtom(LPCSTR lpString) { return atom_find_in(&g_local_atoms, lpString); }
ATOM AddAtom(LPCSTR lpString) { return atom_add_in(&g_local_atoms, lpString); }
ATOM DeleteAtom(ATOM nAtom) { return atom_delete_in(&g_local_atoms, nAtom); }
UINT GetAtomName(ATOM nAtom, LPSTR lpBuffer, int nSize) {
    return atom_get_name_in(&g_local_atoms, nAtom, lpBuffer, nSize);
}

/* ---- Shell execution (real fork/exec inheriting WAYLAND_DISPLAY / DISPLAY) ---- */
static int is_regular_exec(const char *path) {
    struct stat st;
    return path && path[0] && stat(path, &st) == 0 && S_ISREG(st.st_mode) &&
           (st.st_mode & 0111) && access(path, X_OK) == 0;
}

static int find_executable_in_path(const char *name, char *out, size_t out_sz) {
    if (!name || !name[0] || !out || out_sz == 0) return 0;
    if (strchr(name, '/')) {
        if (!is_regular_exec(name)) return 0;
        snprintf(out, out_sz, "%s", name);
        return 1;
    }
    const char *path_env = getenv("PATH");
    if (!path_env || !path_env[0]) return 0;
    const char *p = path_env;
    while (*p) {
        const char *colon = strchr(p, ':');
        size_t len = colon ? (size_t)(colon - p) : strlen(p);
        char dir[PATH_MAX];
        if (len == 0) {
            snprintf(dir, sizeof(dir), ".");
        } else if (len < sizeof(dir)) {
            memcpy(dir, p, len);
            dir[len] = '\0';
        } else {
            dir[0] = '\0';
        }
        if (dir[0]) {
            char cand[PATH_MAX];
            int n = snprintf(cand, sizeof(cand), "%s/%s", dir, name);
            if (n > 0 && (size_t)n < sizeof(cand) && is_regular_exec(cand)) {
                snprintf(out, out_sz, "%s", cand);
                return 1;
            }
        }
        if (!colon) break;
        p = colon + 1;
    }
    return 0;
}

static int resolve_wyn_sibling(const char *name, char *out, size_t out_sz) {
    if (!name || !name[0] || !out || out_sz == 0) return 0;
    const char *self = wyn_get_app_exe_path();
    if (!self || !self[0]) return 0;
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", self);
    char *sl = strrchr(dir, '/');
    if (!sl) return 0;
    *sl = '\0';

    /* Strip optional trailing .exe and lowercase the base name. */
    char base[256];
    snprintf(base, sizeof(base), "%s", name);
    size_t bl = strlen(base);
    if (bl > 4 && strcasecmp(base + bl - 4, ".exe") == 0) {
        base[bl - 4] = '\0';
    }
    char cand[PATH_MAX];
    int n = snprintf(cand, sizeof(cand), "%s/%s", dir, base);
    if (n > 0 && (size_t)n < sizeof(cand) && is_regular_exec(cand)) {
        snprintf(out, out_sz, "%s", cand);
        return 1;
    }
    for (char *q = base; *q; ++q) *q = (char)tolower((unsigned char)*q);
    n = snprintf(cand, sizeof(cand), "%s/%s", dir, base);
    if (n > 0 && (size_t)n < sizeof(cand) && is_regular_exec(cand)) {
        snprintf(out, out_sz, "%s", cand);
        return 1;
    }
    return 0;
}

static int resolve_win_path_to_posix(const char *in, char *out, size_t out_sz) {
    if (!in || !in[0] || !out || out_sz == 0) return 0;
    char norm[PATH_MAX];
    snprintf(norm, sizeof(norm), "%s", in);
    const char *src = norm;
    if (isalpha((unsigned char)norm[0]) && norm[1] == ':' &&
        (norm[2] == '\\' || norm[2] == '/')) {
        src = norm + 2;
    }
    for (char *p = norm; *p; ++p) {
        if (*p == '\\') *p = '/';
    }

    struct stat st;
    if (stat(src, &st) == 0) {
        snprintf(out, out_sz, "%s", src);
        return 1;
    }

    char cur[PATH_MAX];
    const char *p = src;
    if (*p == '/') {
        snprintf(cur, sizeof(cur), "/");
        while (*p == '/') p++;
    } else {
        snprintf(cur, sizeof(cur), ".");
    }

    while (*p) {
        const char *sl = strchr(p, '/');
        size_t seglen = sl ? (size_t)(sl - p) : strlen(p);
        if (seglen == 0) break;
        char seg[NAME_MAX + 1];
        if (seglen >= sizeof(seg)) return 0;
        memcpy(seg, p, seglen);
        seg[seglen] = '\0';

        char cand[PATH_MAX];
        int is_root = (strcmp(cur, "/") == 0);
        int is_dot = (strcmp(cur, ".") == 0);
        int n;
        if (is_root) n = snprintf(cand, sizeof(cand), "/%s", seg);
        else if (is_dot) n = snprintf(cand, sizeof(cand), "%s", seg);
        else n = snprintf(cand, sizeof(cand), "%s/%s", cur, seg);
        if (n <= 0 || (size_t)n >= sizeof(cand)) return 0;

        if (stat(cand, &st) == 0) {
            snprintf(cur, sizeof(cur), "%s", cand);
        } else {
            DIR *dp = opendir(cur);
            if (!dp) return 0;
            int found = 0;
            struct dirent *de;
            while ((de = readdir(dp)) != NULL) {
                if (strcasecmp(de->d_name, seg) == 0) {
                    if (is_root) n = snprintf(cand, sizeof(cand), "/%s", de->d_name);
                    else if (is_dot) n = snprintf(cand, sizeof(cand), "%s", de->d_name);
                    else n = snprintf(cand, sizeof(cand), "%s/%s", cur, de->d_name);
                    if (n > 0 && (size_t)n < sizeof(cand)) {
                        snprintf(cur, sizeof(cur), "%s", cand);
                        found = 1;
                    }
                    break;
                }
            }
            closedir(dp);
            if (!found) return 0;
        }

        p = sl ? sl + 1 : "";
        while (*p == '/') p++;
    }

    if (stat(cur, &st) != 0) return 0;
    snprintf(out, out_sz, "%s", cur);
    return 1;
}

static const char *file_ext_lower(const char *path, char *buf, size_t buf_sz) {
    if (!path || !buf || buf_sz == 0) return "";
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base || !dot[1]) {
        buf[0] = '\0';
        return buf;
    }
    size_t i = 0;
    for (const char *p = dot + 1; *p && i + 1 < buf_sz; ++p) {
        buf[i++] = (char)tolower((unsigned char)*p);
    }
    buf[i] = '\0';
    return buf;
}

static const char *builtin_assoc_for_ext(const char *ext) {
    static const char *const k_notepad_exts[] = {
        "txt", "ini", "log", "cfg", "conf", "md", "c", "h", "cpp", "hpp",
        "py", "js", "ts", "json", "xml", "yaml", "yml", "toml", "patch",
        "diff", "csv", "inf", "reg", "rc", "def", "asm", "sh", "rst", "lst",
        NULL
    };
    if (!ext || !ext[0]) return NULL;
    for (int i = 0; k_notepad_exts[i]; ++i) {
        if (strcmp(ext, k_notepad_exts[i]) == 0) return "notepad";
    }
    if (strcmp(ext, "wri") == 0) return "write";
    if (strcmp(ext, "bmp") == 0 || strcmp(ext, "dib") == 0 || strcmp(ext, "pcx") == 0) {
        return "pbrush";
    }
    if (strcmp(ext, "crd") == 0) return "cardfile";
    if (strcmp(ext, "cal") == 0) return "calendar";
    if (strcmp(ext, "trm") == 0) return "terminal";
    return NULL;
}

void wyn_seed_default_extensions(void) {
    static const struct { const char *ext; const char *cmd; } k_defaults[] = {
        { "txt", "notepad.exe ^.txt" },
        { "ini", "notepad.exe ^.ini" },
        { "log", "notepad.exe ^.log" },
        { "wri", "write.exe ^.wri" },
        { "crd", "cardfile.exe ^.crd" },
        { "cal", "calendar.exe ^.cal" },
        { "bmp", "pbrush.exe ^.bmp" },
        { "pcx", "pbrush.exe ^.pcx" },
        { "trm", "terminal.exe ^.trm" },
        { NULL, NULL }
    };
    char existing[128];
    for (int i = 0; k_defaults[i].ext; ++i) {
        if (GetProfileString("extensions", k_defaults[i].ext, "", existing, (int)sizeof(existing)) == 0) {
            WriteProfileString("extensions", k_defaults[i].ext, k_defaults[i].cmd);
        }
    }
}

static int split_simple_args(const char *params, char *buf, size_t buf_sz,
                             const char **argv, int max_args, int argc) {
    if (!params || !params[0] || !buf || buf_sz == 0) return argc;
    size_t pos = 0;
    const char *p = params;
    while (*p && argc + 1 < max_args) {
        while (*p == ' ' || *p == '\t') p++;
        if (!*p) break;
        if (pos + 1 >= buf_sz) break;
        argv[argc++] = buf + pos;
        int quoted = 0;
        if (*p == '"' || *p == '\'') {
            quoted = *p++;
        }
        while (*p && pos + 1 < buf_sz) {
            if (quoted) {
                if (*p == quoted) {
                    p++;
                    break;
                }
            } else if (*p == ' ' || *p == '\t') {
                break;
            }
            buf[pos++] = *p++;
        }
        buf[pos++] = '\0';
    }
    return argc;
}

static void launch_argv(const char *const *argv, const char *cwd, int is_wyn) {
    if (!argv || !argv[0] || !argv[0][0]) return;
    if (fork() == 0) {
        setsid();
        if (cwd && cwd[0]) {
            (void)chdir(cwd);
        }
        if (is_wyn) {
            if (!getenv("SDL_VIDEODRIVER")) setenv("SDL_VIDEODRIVER", "wayland", 1);
        } else {
            if (!getenv("QT_WAYLAND_DISABLE_WINDOWDECORATION")) {
                setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);
            }
            if (!getenv("GTK_CSD")) {
                setenv("GTK_CSD", "0", 1);
            }
        }
        execvp(argv[0], (char *const *)argv);
        _exit(127);
    }
}

static void launch_command_line(const char *cmd) {
    if (!cmd || !cmd[0]) return;
    if (fork() == 0) {
        setsid();
        /* Prefer sibling binary in same directory as running Wynland app (e.g. build/bin/). */
        char base[256];
        const char *cmd_sp = strchr(cmd, ' ');
        snprintf(base, sizeof(base), "%s", cmd);
        char *sp = strchr(base, ' ');
        if (sp) *sp = '\0';
        char sib[PATH_MAX];
        if (resolve_wyn_sibling(base, sib, sizeof(sib))) {
            if (!getenv("SDL_VIDEODRIVER")) setenv("SDL_VIDEODRIVER", "wayland", 1);
            const char *argv[32];
            char argbuf[1024];
            int argc = 0;
            argv[argc++] = sib;
            if (cmd_sp) {
                argc = split_simple_args(cmd_sp + 1, argbuf, sizeof(argbuf), argv, 32, argc);
            }
            argv[argc] = NULL;
            execvp(sib, (char *const *)argv);
        }
        if (!getenv("QT_WAYLAND_DISABLE_WINDOWDECORATION")) {
            setenv("QT_WAYLAND_DISABLE_WINDOWDECORATION", "1", 1);
        }
        if (!getenv("GTK_CSD")) {
            setenv("GTK_CSD", "0", 1);
        }
        execl("/bin/sh", "/bin/sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
}

UINT WinExec(LPCSTR lpCmdLine, UINT uCmdShow) {
    (void)uCmdShow;
    if (!lpCmdLine || !lpCmdLine[0]) return 0;
    launch_command_line(lpCmdLine);
    return 32; /* > 31 indicates success in Win16 */
}

HINSTANCE ShellExecute(HWND hwnd, LPCSTR lpOperation, LPCSTR lpFile,
                       LPCSTR lpParameters, LPCSTR lpDirectory, int nShowCmd) {
    (void)hwnd; (void)lpOperation; (void)nShowCmd;
    if (!lpFile || !lpFile[0]) return 2;

    char cwd_buf[PATH_MAX];
    const char *cwd = NULL;
    if (lpDirectory && lpDirectory[0]) {
        if (resolve_win_path_to_posix(lpDirectory, cwd_buf, sizeof(cwd_buf))) {
            struct stat dst;
            if (stat(cwd_buf, &dst) == 0 && S_ISDIR(dst.st_mode)) {
                cwd = cwd_buf;
            }
        }
    }

    int has_sep = (strchr(lpFile, '/') != NULL || strchr(lpFile, '\\') != NULL);
    const char *argv[32];
    char argbuf[1024];
    char sib[PATH_MAX];

    /* 1. Bare Wynland app name (e.g. "notepad.exe", "pbrush"). */
    if (!has_sep && resolve_wyn_sibling(lpFile, sib, sizeof(sib))) {
        int argc = 0;
        argv[argc++] = sib;
        argc = split_simple_args(lpParameters, argbuf, sizeof(argbuf), argv, 32, argc);
        argv[argc] = NULL;
        launch_argv(argv, cwd, 1);
        return 33;
    }

    /* 2. Resolve DOS or POSIX path against the filesystem. */
    char resolved[PATH_MAX];
    struct stat st;
    if (!resolve_win_path_to_posix(lpFile, resolved, sizeof(resolved)) ||
        stat(resolved, &st) != 0) {
        if (!has_sep) {
            /* Bare command name for progman Linux launchers (e.g. "firefox"). */
            char cmd[1024];
            if (lpParameters && lpParameters[0]) {
                snprintf(cmd, sizeof(cmd), "%s %s", lpFile, lpParameters);
            } else {
                snprintf(cmd, sizeof(cmd), "%s", lpFile);
            }
            launch_command_line(cmd);
            return 33;
        }
        return 2; /* SE_ERR_FNF */
    }
    if (!S_ISREG(st.st_mode)) {
        return SE_ERR_NOASSOC;
    }

    /* 3. Inspect extension and executable bits. */
    char ext[32];
    file_ext_lower(resolved, ext, sizeof(ext));

    /* 3a. DOS/Windows executables via wine when available. */
    if (strcmp(ext, "exe") == 0 || strcmp(ext, "com") == 0 || strcmp(ext, "bat") == 0) {
        char wine_path[PATH_MAX];
        if (!find_executable_in_path("wine", wine_path, sizeof(wine_path))) {
            return SE_ERR_NOASSOC;
        }
        int argc = 0;
        argv[argc++] = wine_path;
        argv[argc++] = resolved;
        argc = split_simple_args(lpParameters, argbuf, sizeof(argbuf), argv, 32, argc);
        argv[argc] = NULL;
        launch_argv(argv, cwd, 0);
        return 33;
    }

    /* 3b. Native Unix executable. */
    if ((st.st_mode & 0111) && access(resolved, X_OK) == 0) {
        int argc = 0;
        argv[argc++] = resolved;
        argc = split_simple_args(lpParameters, argbuf, sizeof(argbuf), argv, 32, argc);
        argv[argc] = NULL;
        launch_argv(argv, cwd, 0);
        return 33;
    }

    /* 3c. win.ini [extensions] mapping. */
    if (ext[0]) {
        char assoc[256];
        if (GetProfileString("extensions", ext, "", assoc, (int)sizeof(assoc)) > 0) {
            char prog_tok[256];
            snprintf(prog_tok, sizeof(prog_tok), "%s", assoc);
            char *sp = strpbrk(prog_tok, " \t");
            if (sp) *sp = '\0';
            char prog_path[PATH_MAX];
            if (resolve_wyn_sibling(prog_tok, prog_path, sizeof(prog_path))) {
                argv[0] = prog_path;
                argv[1] = resolved;
                argv[2] = NULL;
                launch_argv(argv, cwd, 1);
                return 33;
            }
            if (find_executable_in_path(prog_tok, prog_path, sizeof(prog_path))) {
                argv[0] = prog_path;
                argv[1] = resolved;
                argv[2] = NULL;
                launch_argv(argv, cwd, 0);
                return 33;
            }
        }
    }

    /* 3d. Built-in Wynland app defaults. */
    const char *builtin = builtin_assoc_for_ext(ext);
    if (builtin && resolve_wyn_sibling(builtin, sib, sizeof(sib))) {
        argv[0] = sib;
        argv[1] = resolved;
        argv[2] = NULL;
        launch_argv(argv, cwd, 1);
        return 33;
    }

    /* 3e. System fallback via xdg-open if available. */
    char xdg_path[PATH_MAX];
    if (find_executable_in_path("xdg-open", xdg_path, sizeof(xdg_path))) {
        argv[0] = xdg_path;
        argv[1] = resolved;
        argv[2] = NULL;
        launch_argv(argv, cwd, 0);
        return 33;
    }

    return SE_ERR_NOASSOC;
}

BOOL ExitWindows(DWORD dwReserved, UINT Code) {
    (void)dwReserved; (void)Code;
    (void)sndPlaySound("SystemExit", SND_SYNC | SND_NODEFAULT);
    wyn_remote_quit();
    PostQuitMessage(0);
    return TRUE;
}

/* ---- Directories & system info ---- */
UINT GetWindowsDirectory(LPSTR lpBuffer, UINT uSize) {
    if (!lpBuffer || uSize == 0) return 0;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char dir[512];
    if (xdg && xdg[0]) {
        mkdir(xdg, 0755);
        snprintf(dir, sizeof(dir), "%s/wynland", xdg);
    } else if (home && home[0]) {
        char cfg[384];
        snprintf(cfg, sizeof(cfg), "%s/.config", home);
        mkdir(cfg, 0755);
        snprintf(dir, sizeof(dir), "%s/wynland", cfg);
    } else {
        snprintf(dir, sizeof(dir), "/tmp/wynland");
    }
    mkdir(dir, 0755);
    int n = snprintf(lpBuffer, (size_t)uSize, "%s", dir);
    return (n < 0) ? 0 : (UINT)n;
}

UINT GetSystemDirectory(LPSTR lpBuffer, UINT uSize) {
    return GetWindowsDirectory(lpBuffer, uSize);
}

/* ---- Real Linux mount table mapped to Win3.1 drive letters (A:..Z:) ---- */
#include <time.h>

typedef struct WynDriveInfo {
    int  present;
    char mount[256];
    char source[256];
    char label[64];
    UINT type;
    int  is_cdrom;
} WynDriveInfo;

static WynDriveInfo g_drives[26];
static time_t       g_drives_ts = 0;

static int is_pseudo_fs(const char *fs) {
    static const char *const k_skip[] = {
        "proc", "sysfs", "devtmpfs", "devpts", "tmpfs", "cgroup", "cgroup2",
        "overlay", "squashfs", "debugfs", "tracefs", "securityfs", "pstore",
        "bpf", "mqueue", "hugetlbfs", "fusectl", "configfs", "efivarfs",
        "autofs", "nsfs", "binfmt_misc", "ramfs", "rpc_pipefs",
        "fuse.portal", "fuse.gvfsd-fuse", NULL
    };
    for (int i = 0; k_skip[i]; ++i) {
        if (strcmp(fs, k_skip[i]) == 0) return 1;
    }
    return 0;
}

static void unescape_mount_path(const char *in, char *out, size_t out_sz) {
    size_t o = 0;
    for (size_t i = 0; in[i] && o + 1 < out_sz; ) {
        if (in[i] == '\\' && in[i + 1] >= '0' && in[i + 1] <= '7' &&
            in[i + 2] >= '0' && in[i + 2] <= '7' && in[i + 3] >= '0' && in[i + 3] <= '7') {
            int val = ((in[i + 1] - '0') << 6) | ((in[i + 2] - '0') << 3) | (in[i + 3] - '0');
            out[o++] = (char)val;
            i += 4;
        } else {
            out[o++] = in[i++];
        }
    }
    out[o] = '\0';
}

static int dev_is_removable(const char *dev) {
    if (!dev || strncmp(dev, "/dev/", 5) != 0) return 0;
    const char *base = dev + 5;
    char blk[64];
    snprintf(blk, sizeof(blk), "%.63s", base);
    size_t len = strlen(blk);
    /* Strip partition suffix (e.g. sdb2 -> sdb, nvme0n1p1 -> nvme0n1). */
    if (strncmp(blk, "nvme", 4) == 0 || strncmp(blk, "mmcblk", 6) == 0) {
        char *p = strrchr(blk, 'p');
        if (p && p > blk && isdigit((unsigned char)p[1])) *p = '\0';
    } else {
        while (len > 0 && isdigit((unsigned char)blk[len - 1])) blk[--len] = '\0';
    }
    char sys_path[128];
    snprintf(sys_path, sizeof(sys_path), "/sys/block/%s/removable", blk);
    FILE *fp = fopen(sys_path, "r");
    if (!fp) return 0;
    int ch = fgetc(fp);
    fclose(fp);
    return (ch == '1');
}

typedef struct DevLabel {
    char dev[128];
    char label[64];
} DevLabel;

static void refresh_drives(void) {
    time_t now = time(NULL);
    if (g_drives_ts && (now - g_drives_ts) < 2) return;
    g_drives_ts = now;
    memset(g_drives, 0, sizeof(g_drives));

    DevLabel labels[64];
    int nlabels = 0;
    DIR *ld = opendir("/dev/disk/by-label");
    if (ld) {
        struct dirent *de;
        while ((de = readdir(ld)) != NULL && nlabels < 64) {
            if (de->d_name[0] == '.') continue;
            char linkp[PATH_MAX], realp[PATH_MAX];
            snprintf(linkp, sizeof(linkp), "/dev/disk/by-label/%s", de->d_name);
            if (realpath(linkp, realp)) {
                snprintf(labels[nlabels].dev, sizeof(labels[nlabels].dev), "%.127s", realp);
                snprintf(labels[nlabels].label, sizeof(labels[nlabels].label), "%.63s", de->d_name);
                nlabels++;
            }
        }
        closedir(ld);
    }

    FILE *fp = fopen("/proc/mounts", "r");
    int next_fixed = 3; /* D:..Z: */
    int next_floppy = 0; /* A:..B: */
    if (fp) {
        char line[1024];
        while (fgets(line, sizeof(line), fp)) {
            char src_raw[256], mnt_raw[256], fs[128];
            if (sscanf(line, "%255s %255s %127s", src_raw, mnt_raw, fs) != 3) continue;
            if (is_pseudo_fs(fs)) continue;
            char mnt[256], src[256];
            unescape_mount_path(mnt_raw, mnt, sizeof(mnt));
            unescape_mount_path(src_raw, src, sizeof(src));
            if (strncmp(mnt, "/proc", 5) == 0 || strncmp(mnt, "/sys", 4) == 0 ||
                strncmp(mnt, "/dev", 4) == 0 || strncmp(mnt, "/run/user/", 10) == 0 ||
                strncmp(mnt, "/tmp/.mount_", 12) == 0 || strstr(mnt, "/.cache/") != NULL) {
                continue;
            }
            /* Skip duplicate mountpoints */
            int dup = 0;
            for (int i = 0; i < 26; ++i) {
                if (g_drives[i].present && strcmp(g_drives[i].mount, mnt) == 0) { dup = 1; break; }
            }
            if (dup) continue;

            int slot = -1;
            int is_cd = (strcmp(fs, "iso9660") == 0 || strcmp(fs, "udf") == 0);
            int is_net = (strncmp(fs, "nfs", 3) == 0 || strcmp(fs, "cifs") == 0 ||
                          strcmp(fs, "smbfs") == 0 || strcmp(fs, "fuse.sshfs") == 0);
            int is_rem = is_cd || dev_is_removable(src) ||
                         strncmp(mnt, "/media/", 7) == 0 ||
                         strncmp(mnt, "/run/media/", 11) == 0;
            if (strcmp(mnt, "/") == 0) {
                slot = 2; /* C: */
            } else if (strncmp(src, "/dev/fd", 7) == 0 && next_floppy < 2) {
                slot = next_floppy++;
            } else if (next_fixed < 26) {
                slot = next_fixed++;
            }
            if (slot < 0) continue;

            WynDriveInfo *d = &g_drives[slot];
            d->present = 1;
            snprintf(d->mount, sizeof(d->mount), "%s", mnt);
            snprintf(d->source, sizeof(d->source), "%s", src);
            d->is_cdrom = is_cd;
            d->type = is_net ? DRIVE_REMOTE : (is_rem ? DRIVE_REMOVABLE : DRIVE_FIXED);

            const char *lbl = NULL;
            for (int i = 0; i < nlabels; ++i) {
                if (strcmp(labels[i].dev, src) == 0) { lbl = labels[i].label; break; }
            }
            if (!lbl) {
                if (strcmp(mnt, "/") == 0) lbl = "LINUX";
                else {
                    const char *base = strrchr(mnt, '/');
                    lbl = (base && base[1]) ? base + 1 : "VOLUME";
                }
            }
            snprintf(d->label, sizeof(d->label), "%s", lbl);
        }
        fclose(fp);
    }

    if (!g_drives[2].present) {
        g_drives[2].present = 1;
        strcpy(g_drives[2].mount, "/");
        strcpy(g_drives[2].source, "/");
        strcpy(g_drives[2].label, "LINUX");
        g_drives[2].type = DRIVE_FIXED;
    }
}

int wyn_drive_get_info(int drive_idx, char *mount_out, size_t mount_sz,
                       char *label_out, size_t label_sz,
                       UINT *type_out, int *is_cdrom_out) {
    if (drive_idx < 0 || drive_idx >= 26) return 0;
    refresh_drives();
    const WynDriveInfo *d = &g_drives[drive_idx];
    if (!d->present) return 0;
    if (mount_out && mount_sz) snprintf(mount_out, mount_sz, "%s", d->mount);
    if (label_out && label_sz) snprintf(label_out, label_sz, "%s", d->label);
    if (type_out) *type_out = d->type;
    if (is_cdrom_out) *is_cdrom_out = d->is_cdrom;
    return 1;
}

int wyn_drive_get_source(int drive_idx, char *src_out, size_t src_sz) {
    if (drive_idx < 0 || drive_idx >= 26 || !src_out || src_sz == 0) return 0;
    refresh_drives();
    if (!g_drives[drive_idx].present) return 0;
    snprintf(src_out, src_sz, "%s", g_drives[drive_idx].source);
    return 1;
}

int wyn_drive_count(void) {
    refresh_drives();
    int n = 0;
    for (int i = 0; i < 26; ++i) if (g_drives[i].present) n++;
    return n > 0 ? n : 1;
}

UINT GetDriveType(int nDrive) {
    UINT type = 0;
    if (!wyn_drive_get_info(nDrive, NULL, 0, NULL, 0, &type, NULL)) return 0;
    return type;
}
DWORD GetFreeSpace(UINT wFlags) {
    (void)wFlags;
    struct sysinfo si;
    if (sysinfo(&si) == 0) {
        unsigned long long free_bytes =
            ((unsigned long long)si.freeram + (unsigned long long)si.bufferram) *
            (unsigned long long)si.mem_unit;
        if (free_bytes > 0x7FFFFFFFULL) free_bytes = 0x7FFFFFFFULL;
        return (DWORD)free_bytes;
    }
    return 64U * 1024U * 1024U;
}
UINT GetDoubleClickTime(void) {
    UINT v = GetProfileInt("windows", "DoubleClickSpeed", 400);
    return (v >= 100 && v <= 5000) ? v : 400;
}
void SetDoubleClickTime(UINT ms) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%u", (unsigned)ms);
    WriteProfileString("windows", "DoubleClickSpeed", buf);
}
UINT GetCaretBlinkTime(void) {
    UINT v = GetProfileInt("windows", "CursorBlinkRate", 530);
    return (v >= 100 && v <= 2000) ? v : 530;
}
void SetCaretBlinkTime(UINT ms) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%u", (unsigned)ms);
    WriteProfileString("windows", "CursorBlinkRate", buf);
}
BOOL SwapMouseButton(BOOL fSwap) {
    BOOL prev = (GetProfileInt("windows", "SwapMouseButtons", 0) != 0);
    WriteProfileString("windows", "SwapMouseButtons", fSwap ? "1" : "0");
    return prev;
}
int GetNumTasks(void) {
    if (!wyn_ipc_available()) return 1;
    char buf[4096];
    if (!wyn_ipc_send_cmd("LIST", buf, sizeof(buf))) return 1;
    int count = 0;
    const char *p = buf;
    while (*p) {
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        if (len > 0 && !(len == 3 && strncmp(p, "END", 3) == 0)) count++;
        if (!nl) break;
        p = nl + 1;
    }
    extern HWND wyn_get_active_window(void);
    /* Before our own top-level window is mapped, LIST holds only other tasks. */
    if (!wyn_get_active_window()) return count + 1;
    return count > 0 ? count : 1;
}
UINT SetErrorMode(UINT uMode) { (void)uMode; return 0; }
BOOL RegisterShellHook(HWND hwnd, BOOL fInstall) { (void)hwnd; (void)fInstall; return TRUE; }
__attribute__((weak)) HINSTANCE LoadLibrary(LPCSTR lpLibFileName) { (void)lpLibFileName; return 0; }
__attribute__((weak)) void FreeLibrary(HINSTANCE hLibModule) { (void)hLibModule; }
BOOL IsROMModule(LPCSTR lpName, BOOL fFile) { (void)lpName; (void)fFile; return FALSE; }
DWORD DoEnvironmentSubst(LPSTR szString, UINT cbString) {
    (void)cbString;
    if (!szString) return 0;
    return MAKELONG((WORD)strlen(szString), 1);
}
HINSTANCE FindExecutable(LPCSTR lpFile, LPCSTR lpDir, LPSTR lpResult) {
    (void)lpDir;
    if (lpResult && lpFile) strcpy(lpResult, lpFile);
    return 33;
}
BOOL SystemParametersInfo(UINT uiAction, UINT uiParam, void *pvParam, UINT fWinIni) {
    static int s_loaded = 0;
    static int s_beep = 1, s_grid = 0, s_border = 3, s_fast = 1, s_kbd_speed = 31, s_kbd_delay = 1;
    static int s_mouse[3] = { 6, 10, 1 };
    static int s_ss_timeout = 300, s_ss_active = 0;
    static int s_wrap = 1, s_hsp = 75, s_vsp = 75;
    if (!s_loaded) {
        s_loaded = 1;
        s_beep = (int)GetProfileInt("windows", "Beep", 1);
        s_grid = (int)GetProfileInt("Desktop", "GridGranularity", 0);
        s_border = (int)GetProfileInt("windows", "BorderWidth", 3);
        s_fast = (int)GetProfileInt("windows", "CoolSwitch", 1);
        s_kbd_speed = (int)GetProfileInt("windows", "KeyboardSpeed", 31);
        s_kbd_delay = (int)GetProfileInt("windows", "KeyboardDelay", 1);
        s_ss_timeout = (int)GetProfileInt("windows", "ScreenSaveTimeOut", 300);
        s_ss_active = (int)GetProfileInt("windows", "ScreenSaveActive", 0);
        s_wrap = (int)GetProfileInt("Desktop", "IconTitleWrap", 1);
        s_hsp = (int)GetProfileInt("Desktop", "IconSpacing", 75);
        s_vsp = (int)GetProfileInt("Desktop", "IconVerticalSpacing", 75);
    }
    char num[32];
    switch (uiAction) {
        case SPI_GETBORDER: if (pvParam) *(int *)pvParam = s_border; return TRUE;
        case SPI_SETBORDER:
            s_border = (int)uiParam;
            if (fWinIni) { snprintf(num, sizeof(num), "%d", s_border); WriteProfileString("windows", "BorderWidth", num); }
            return TRUE;
        case SPI_GETICONTITLEWRAP: if (pvParam) *(int *)pvParam = s_wrap; return TRUE;
        case SPI_SETICONTITLEWRAP:
            s_wrap = (int)uiParam;
            if (fWinIni) { snprintf(num, sizeof(num), "%d", s_wrap); WriteProfileString("Desktop", "IconTitleWrap", num); }
            return TRUE;
        case SPI_ICONHORIZONTALSPACING:
            if (pvParam) *(int *)pvParam = s_hsp;
            else if (uiParam > 0) {
                s_hsp = (int)uiParam;
                if (fWinIni) { snprintf(num, sizeof(num), "%d", s_hsp); WriteProfileString("Desktop", "IconSpacing", num); }
            }
            return TRUE;
        case SPI_ICONVERTICALSPACING:
            if (pvParam) *(int *)pvParam = s_vsp;
            else if (uiParam > 0) {
                s_vsp = (int)uiParam;
                if (fWinIni) { snprintf(num, sizeof(num), "%d", s_vsp); WriteProfileString("Desktop", "IconVerticalSpacing", num); }
            }
            return TRUE;
        case SPI_GETBEEP: if (pvParam) *(int *)pvParam = s_beep; return TRUE;
        case SPI_SETBEEP:
            s_beep = (int)uiParam;
            if (fWinIni) { WriteProfileString("windows", "Beep", s_beep ? "yes" : "no"); }
            return TRUE;
        case SPI_GETGRIDGRANULARITY: if (pvParam) *(int *)pvParam = s_grid; return TRUE;
        case SPI_SETGRIDGRANULARITY:
            s_grid = (int)uiParam;
            if (fWinIni) { snprintf(num, sizeof(num), "%d", s_grid); WriteProfileString("Desktop", "GridGranularity", num); }
            return TRUE;
        case SPI_GETFASTTASKSWITCH: if (pvParam) *(int *)pvParam = s_fast; return TRUE;
        case SPI_SETFASTTASKSWITCH:
            s_fast = (int)uiParam;
            if (fWinIni) { snprintf(num, sizeof(num), "%d", s_fast); WriteProfileString("windows", "CoolSwitch", num); }
            return TRUE;
        case SPI_GETKEYBOARDSPEED: if (pvParam) *(int *)pvParam = s_kbd_speed; return TRUE;
        case SPI_SETKEYBOARDSPEED:
            s_kbd_speed = (int)uiParam;
            if (fWinIni) { snprintf(num, sizeof(num), "%d", s_kbd_speed); WriteProfileString("windows", "KeyboardSpeed", num); }
            return TRUE;
        case SPI_GETKEYBOARDDELAY: if (pvParam) *(int *)pvParam = s_kbd_delay; return TRUE;
        case SPI_SETKEYBOARDDELAY:
            s_kbd_delay = (int)uiParam;
            if (fWinIni) { snprintf(num, sizeof(num), "%d", s_kbd_delay); WriteProfileString("windows", "KeyboardDelay", num); }
            return TRUE;
        case SPI_GETMOUSE:
            if (pvParam) memcpy(pvParam, s_mouse, sizeof(s_mouse));
            return TRUE;
        case SPI_SETMOUSE:
            if (pvParam) {
                memcpy(s_mouse, pvParam, sizeof(s_mouse));
                if (fWinIni) {
                    snprintf(num, sizeof(num), "%d", s_mouse[0]); WriteProfileString("windows", "MouseThreshold1", num);
                    snprintf(num, sizeof(num), "%d", s_mouse[1]); WriteProfileString("windows", "MouseThreshold2", num);
                    snprintf(num, sizeof(num), "%d", s_mouse[2]); WriteProfileString("windows", "MouseSpeed", num);
                }
            }
            return TRUE;
        case SPI_GETSCREENSAVETIMEOUT: if (pvParam) *(int *)pvParam = s_ss_timeout; return TRUE;
        case SPI_SETSCREENSAVETIMEOUT:
            s_ss_timeout = (int)uiParam;
            if (fWinIni) {
                snprintf(num, sizeof(num), "%d", s_ss_timeout);
                WriteProfileString("windows", "ScreenSaveTimeOut", num);
                if (wyn_ipc_available()) wyn_ipc_send_cmd("DESKTOP", NULL, 0);
            }
            return TRUE;
        case SPI_GETSCREENSAVEACTIVE: if (pvParam) *(int *)pvParam = s_ss_active; return TRUE;
        case SPI_SETSCREENSAVEACTIVE:
            s_ss_active = (int)uiParam;
            if (fWinIni) {
                snprintf(num, sizeof(num), "%d", s_ss_active);
                WriteProfileString("windows", "ScreenSaveActive", num);
                if (wyn_ipc_available()) wyn_ipc_send_cmd("DESKTOP", NULL, 0);
            }
            return TRUE;
        case SPI_SETDESKPATTERN: {
            char pat[128] = {0};
            if (pvParam && ((const char *)pvParam)[0]) {
                snprintf(pat, sizeof(pat), "%s", (const char *)pvParam);
                WriteProfileString("Desktop", "Pattern", pat);
            } else {
                GetProfileString("Desktop", "Pattern", "", pat, (int)sizeof(pat));
            }
            if (wyn_ipc_available()) {
                char cmd[256], rep[64];
                snprintf(cmd, sizeof(cmd), "PATTERN %s", pat[0] ? pat : "none");
                wyn_ipc_send_cmd(cmd, rep, sizeof(rep));
            }
            return TRUE;
        }
        case SPI_SETDESKWALLPAPER: {
            const char *wp = pvParam ? (const char *)pvParam : "";
            int tile = (int)GetProfileInt("Desktop", "TileWallpaper", 1);
            WriteProfileString("Desktop", "Wallpaper", wp);
            if (wyn_ipc_available()) {
                char cmd[1024], rep[64];
                snprintf(cmd, sizeof(cmd), "WALLPAPER %s %s", wp[0] ? wp : "(none)", tile ? "tile" : "center");
                wyn_ipc_send_cmd(cmd, rep, sizeof(rep));
            }
            return TRUE;
        }
        case SPI_GETICONTITLELOGFONT:
            if (pvParam && uiParam >= sizeof(LOGFONT)) {
                LOGFONT *lf = (LOGFONT *)pvParam;
                memset(lf, 0, sizeof(*lf));
                lf->lfHeight = -11;
                lf->lfWeight = FW_NORMAL;
                strcpy(lf->lfFaceName, "Helv");
                return TRUE;
            }
            return FALSE;
        default:
            return FALSE;
    }
}

/* ---- Icon & drag helpers ---- */
HICON ExtractIcon(HINSTANCE hInst, LPCSTR lpszExeFileName, UINT nIconIndex) {
    (void)hInst; (void)nIconIndex;
    if (lpszExeFileName && lpszExeFileName[0]) {
        FILE *fp = fopen(lpszExeFileName, "rb");
        if (fp) {
            fseek(fp, 0, SEEK_END);
            long sz = ftell(fp);
            fseek(fp, 0, SEEK_SET);
            if (sz > 22 && sz < 256 * 1024) {
                uint8_t *buf = malloc((size_t)sz);
                if (buf && fread(buf, 1, (size_t)sz, fp) == (size_t)sz) {
                    int w = 0, h = 0;
                    cairo_surface_t *s = wyn_decode_ico_to_surface(buf, (size_t)sz, 32, &w, &h);
                    free(buf);
                    fclose(fp);
                    if (s) {
                        WynIconObj *ic = calloc(1, sizeof(*ic));
                        ic->surface = s;
                        ic->width = w;
                        ic->height = h;
                        return wyn_handle_alloc(WYN_OBJ_ICON, ic);
                    }
                } else {
                    free(buf);
                }
            }
            fclose(fp);
        }
    }
    return LoadIcon(hInst, MAKEINTRESOURCE(1));
}

HICON ExtractAssociatedIcon(HINSTANCE hInst, LPSTR lpIconPath, LPWORD lpiIcon) {
    (void)lpiIcon;
    return ExtractIcon(hInst, lpIconPath, 0);
}

HGLOBAL InternalExtractIcon(HINSTANCE hInst, LPCSTR lpszFile, UINT nIconIndex, UINT nIcons) {
    (void)hInst; (void)lpszFile; (void)nIconIndex; (void)nIcons;
    return 0;
}

HICON CopyIcon(HINSTANCE hInst, HICON hIcon) { (void)hInst; return hIcon; }
BOOL DestroyIcon(HICON hIcon) { (void)hIcon; return TRUE; }
DWORD DumpIcon(LPSTR lpstr, WORD *pw, void *lp1, void *lp2) { (void)lpstr; (void)pw; (void)lp1; (void)lp2; return 0; }
void *GetInternalIconHeader(LPSTR lp, DWORD dw) { (void)lp; (void)dw; return NULL; }
DWORD DragObject(HWND hwndParent, HWND hwndFrom, WORD wFmt, DWORD dwData, HCURSOR hcur) {
    (void)hwndParent; (void)hwndFrom; (void)wFmt; (void)dwData; (void)hcur;
    return 0;
}
static HWND g_drop_hwnds[64];

void DragAcceptFiles(HWND hWnd, BOOL fAccept) {
    if (!hWnd) return;
    int empty = -1;
    for (int i = 0; i < 64; ++i) {
        if (g_drop_hwnds[i] == hWnd) {
            if (!fAccept) g_drop_hwnds[i] = 0;
            return;
        }
        if (empty < 0 && g_drop_hwnds[i] == 0) empty = i;
    }
    if (fAccept && empty >= 0) g_drop_hwnds[empty] = hWnd;
}

HANDLE wyn_create_drop_handle(const char *const *files, int count, int x, int y, BOOL fNC) {
    if (!files || count <= 0) return 0;
    size_t list_bytes = 1; /* final NUL terminator */
    for (int i = 0; i < count; ++i) {
        if (files[i]) list_bytes += strlen(files[i]) + 1;
    }
    size_t total = sizeof(DROPFILESTRUCT) + list_bytes;
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, (DWORD)total);
    if (!hMem) return 0;
    DROPFILESTRUCT *dfs = (DROPFILESTRUCT *)GlobalLock(hMem);
    if (!dfs) {
        GlobalFree(hMem);
        return 0;
    }
    dfs->pFiles = (WORD)sizeof(DROPFILESTRUCT);
    dfs->pt.x = x;
    dfs->pt.y = y;
    dfs->fNC = fNC ? TRUE : FALSE;
    dfs->fWide = FALSE;
    char *dst = (char *)dfs + dfs->pFiles;
    for (int i = 0; i < count; ++i) {
        if (!files[i]) continue;
        size_t len = strlen(files[i]) + 1;
        memcpy(dst, files[i], len);
        dst += len;
    }
    *dst = '\0';
    GlobalUnlock(hMem);
    return (HANDLE)hMem;
}

UINT DragQueryFile(HANDLE hDrop, UINT iFile, LPSTR lpszFile, UINT cch) {
    if (!hDrop) return 0;
    const DROPFILESTRUCT *dfs = (const DROPFILESTRUCT *)GlobalLock((HGLOBAL)hDrop);
    if (!dfs) return 0;
    const char *p = (const char *)dfs + dfs->pFiles;
    UINT count = 0;
    const char *target = NULL;
    while (*p) {
        if (count == iFile) target = p;
        p += strlen(p) + 1;
        count++;
    }
    UINT ret = 0;
    if (iFile == 0xFFFFU || iFile == 0xFFFFFFFFU) {
        ret = count;
    } else if (target) {
        UINT len = (UINT)strlen(target);
        if (!lpszFile || cch == 0) {
            ret = len;
        } else {
            UINT cp = len < cch - 1 ? len : cch - 1;
            memcpy(lpszFile, target, cp);
            lpszFile[cp] = '\0';
            ret = cp;
        }
    }
    GlobalUnlock((HGLOBAL)hDrop);
    return ret;
}

BOOL DragQueryPoint(HANDLE hDrop, LPPOINT lppt) {
    if (!hDrop) return FALSE;
    const DROPFILESTRUCT *dfs = (const DROPFILESTRUCT *)GlobalLock((HGLOBAL)hDrop);
    if (!dfs) return FALSE;
    if (lppt) *lppt = dfs->pt;
    BOOL in_client = dfs->fNC ? FALSE : TRUE;
    GlobalUnlock((HGLOBAL)hDrop);
    return in_client;
}

void DragFinish(HANDLE hDrop) {
    if (hDrop) GlobalFree((HGLOBAL)hDrop);
}

/* ---- Rect / Region / Caret / Draw stubs ---- */
BOOL IsRectEmpty(const RECT *lprc) {
    return (!lprc || lprc->right <= lprc->left || lprc->bottom <= lprc->top) ? TRUE : FALSE;
}

BOOL SetRectEmpty(LPRECT lprc) {
    if (!lprc) return FALSE;
    lprc->left = lprc->top = lprc->right = lprc->bottom = 0;
    return TRUE;
}

BOOL UnionRect(LPRECT lprcDst, const RECT *lprcSrc1, const RECT *lprcSrc2) {
    if (!lprcDst || !lprcSrc1 || !lprcSrc2) return FALSE;
    if (IsRectEmpty(lprcSrc1)) { *lprcDst = *lprcSrc2; return !IsRectEmpty(lprcDst); }
    if (IsRectEmpty(lprcSrc2)) { *lprcDst = *lprcSrc1; return !IsRectEmpty(lprcDst); }
    lprcDst->left   = lprcSrc1->left   < lprcSrc2->left   ? lprcSrc1->left   : lprcSrc2->left;
    lprcDst->top    = lprcSrc1->top    < lprcSrc2->top    ? lprcSrc1->top    : lprcSrc2->top;
    lprcDst->right  = lprcSrc1->right  > lprcSrc2->right  ? lprcSrc1->right  : lprcSrc2->right;
    lprcDst->bottom = lprcSrc1->bottom > lprcSrc2->bottom ? lprcSrc1->bottom : lprcSrc2->bottom;
    return TRUE;
}

/* CreateRectRgn, SetRectRgn, CombineRgn are provided by libwyn31 (wyn_gdi.c). */
void InvalidateRgn(HWND hwnd, HANDLE hrgn, BOOL bErase) { (void)hrgn; InvalidateRect(hwnd, NULL, bErase); }

/* CreateCaret, DestroyCaret, ShowCaret, HideCaret, SetCaretPos are provided by libwyn31 (wyn_user.c). */

void DrawFocusRect(HDC hdc, const RECT *lprc) {
    if (!lprc) return;
    HBRUSH hbr = GetStockObject(GRAY_BRUSH);
    FrameRect(hdc, lprc, hbr);
}

BOOL GrayString(HDC hdc, HBRUSH hbr, FARPROC lpFunc, LPARAM lpData, int nCount,
                int X, int Y, int nWidth, int nHeight) {
    (void)hbr; (void)nWidth; (void)nHeight;
    if (lpFunc) {
        typedef BOOL (*GrayOutProc)(HDC, LPARAM, int);
        return ((GrayOutProc)(void *)lpFunc)(hdc, lpData, nCount);
    }
    if (!lpData) return FALSE;
    const char *s = (const char *)(uintptr_t)lpData;
    TextOut(hdc, X, Y, s, nCount > 0 ? nCount : (int)strlen(s));
    return TRUE;
}

/* ---- Misc Win16 User / Kernel / MDI shims ---- */
UINT AnsiUpperBuff(LPSTR lpsz, UINT cchLength) {
    if (!lpsz) return 0;
    for (UINT i = 0; i < cchLength; ++i) lpsz[i] = (char)toupper((unsigned char)lpsz[i]);
    return cchLength;
}
BOOL IsCharAlpha(char ch) { return isalpha((unsigned char)ch) ? TRUE : FALSE; }
BOOL IsCharAlphaNumeric(char ch) { return isalnum((unsigned char)ch) ? TRUE : FALSE; }
LPSTR StrChr(LPSTR lpStart, WORD wMatch) { return lpStart ? strchr(lpStart, (int)wMatch) : NULL; }
LPSTR MAKELP(WORD sel, WORD off) {
    BYTE *base = (BYTE *)GlobalLock((HGLOBAL)sel);
    return base ? (LPSTR)(base + off) : NULL;
}
HGLOBAL GlobalDiscard(HGLOBAL hMem) { (void)hMem; return 0; }
extern HWND wyn_get_active_window(void);
HWND GetActiveWindow(void) { return wyn_get_active_window(); }
WORD GetClassWord(HWND hWnd, int nIndex) { (void)hWnd; (void)nIndex; return 0; }
WORD SetClassWord(HWND hWnd, int nIndex, WORD wNewWord) { (void)hWnd; (void)nIndex; (void)wNewWord; return 0; }
BOOL GetWindowPlacement(HWND hWnd, LPWINDOWPLACEMENT lpwndpl) {
    if (!lpwndpl) return FALSE;
    memset(lpwndpl, 0, sizeof(*lpwndpl));
    lpwndpl->length = sizeof(*lpwndpl);
    GetWindowRect(hWnd, &lpwndpl->rcNormalPosition);
    lpwndpl->showCmd = SW_SHOWNORMAL;
    return TRUE;
}
BOOL SetWindowPlacement(HWND hWnd, const WINDOWPLACEMENT *lpwndpl) {
    if (!lpwndpl) return FALSE;
    const RECT *r = &lpwndpl->rcNormalPosition;
    MoveWindow(hWnd, r->left, r->top, r->right - r->left, r->bottom - r->top, TRUE);
    if (lpwndpl->showCmd) ShowWindow(hWnd, (int)lpwndpl->showCmd);
    return TRUE;
}
int GetKeyNameText(LONG lParam, LPSTR lpString, int nSize) {
    if (!lpString || nSize <= 0) return 0;
    unsigned int sc = ((unsigned int)lParam >> 16) & 0xFFU;
    int ext = ((unsigned int)lParam >> 24) & 1U;
    const char *name = NULL;
    char single[2] = {0, 0};
    switch (sc) {
        case 0x01: name = "Esc"; break;
        case 0x0E: name = "Backspace"; break;
        case 0x0F: name = "Tab"; break;
        case 0x1C: name = ext ? "Num Enter" : "Enter"; break;
        case 0x1D: name = ext ? "Right Ctrl" : "Ctrl"; break;
        case 0x2A: name = "Shift"; break;
        case 0x36: name = "Right Shift"; break;
        case 0x38: name = ext ? "Right Alt" : "Alt"; break;
        case 0x39: name = "Space"; break;
        case 0x3A: name = "Caps Lock"; break;
        case 0x3B: name = "F1"; break;
        case 0x3C: name = "F2"; break;
        case 0x3D: name = "F3"; break;
        case 0x3E: name = "F4"; break;
        case 0x3F: name = "F5"; break;
        case 0x40: name = "F6"; break;
        case 0x41: name = "F7"; break;
        case 0x42: name = "F8"; break;
        case 0x43: name = "F9"; break;
        case 0x44: name = "F10"; break;
        case 0x45: name = "Num Lock"; break;
        case 0x46: name = "Scroll Lock"; break;
        case 0x47: name = ext ? "Home" : "Num 7"; break;
        case 0x48: name = ext ? "Up" : "Num 8"; break;
        case 0x49: name = ext ? "Page Up" : "Num 9"; break;
        case 0x4B: name = ext ? "Left" : "Num 4"; break;
        case 0x4D: name = ext ? "Right" : "Num 6"; break;
        case 0x4F: name = ext ? "End" : "Num 1"; break;
        case 0x50: name = ext ? "Down" : "Num 2"; break;
        case 0x51: name = ext ? "Page Down" : "Num 3"; break;
        case 0x52: name = ext ? "Insert" : "Num 0"; break;
        case 0x53: name = ext ? "Delete" : "Num Del"; break;
        case 0x57: name = "F11"; break;
        case 0x58: name = "F12"; break;
        default: {
            static const char k_row1[] = "1234567890-=";
            static const char k_row2[] = "QWERTYUIOP[]";
            static const char k_row3[] = "ASDFGHJKL;'`";
            static const char k_row4[] = "\\ZXCVBNM,./";
            if (sc >= 0x02 && sc <= 0x0D) single[0] = k_row1[sc - 0x02];
            else if (sc >= 0x10 && sc <= 0x1B) single[0] = k_row2[sc - 0x10];
            else if (sc >= 0x1E && sc <= 0x29) single[0] = k_row3[sc - 0x1E];
            else if (sc >= 0x2B && sc <= 0x35) single[0] = k_row4[sc - 0x2B];
            if (single[0]) name = single;
            break;
        }
    }
    if (!name) {
        lpString[0] = '\0';
        return 0;
    }
    int len = (int)strlen(name);
    if (len >= nSize) len = nSize - 1;
    memcpy(lpString, name, (size_t)len);
    lpString[len] = '\0';
    return len;
}
UINT MapVirtualKey(UINT uCode, UINT uMapType) { (void)uMapType; return uCode; }
HWND SetSysModalWindow(HWND hWnd) { (void)hWnd; return 0; }
FARPROC SetWindowsHook(int nFilterType, FARPROC lpfnFilterProc) { (void)nFilterType; (void)lpfnFilterProc; return NULL; }
BOOL UnhookWindowsHook(int nCode, FARPROC lpfnFilterProc) { (void)nCode; (void)lpfnFilterProc; return TRUE; }
void GetCursorPos(LPPOINT lpPoint) {
    if (lpPoint) { lpPoint->x = 0; lpPoint->y = 0; }
}
void SetCursorPos(int X, int Y) { (void)X; (void)Y; }
static DWORD g_last_msg_pos = 0;
void wyn_set_message_pos(int x, int y) {
    g_last_msg_pos = (DWORD)MAKELONG((WORD)(short)x, (WORD)(short)y);
}
DWORD GetMessagePos(void) { return g_last_msg_pos; }
DWORD DefHookProc(int nCode, WPARAM wParam, LPARAM lParam, FARPROC *lpfnNextHook) {
    (void)nCode; (void)wParam; (void)lParam; (void)lpfnNextHook;
    return 0;
}
LRESULT DefFrameProc(HWND hwnd, HWND hwndMDIClient, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == WM_SIZE && hwndMDIClient) {
        RECT rc;
        GetClientRect(hwnd, &rc);
        MoveWindow(hwndMDIClient, 0, 0, rc.right, rc.bottom, TRUE);
        return 0;
    }
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}
LRESULT DefMDIChildProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    return DefWindowProc(hwnd, uMsg, wParam, lParam);
}
BOOL TranslateMDISysAccel(HWND hwndClient, LPMSG lpMsg) {
    (void)hwndClient; (void)lpMsg;
    return FALSE;
}
