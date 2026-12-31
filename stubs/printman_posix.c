/*
 * stubs/printman_posix.c - Minimal spstart.asm/spoolaux.asm + WNet/Comm stubs
 * for the real compiled Windows 3.1 Print Manager (core/shell/printman).
 */
#define _POSIX_C_SOURCE 200809L
#include <fcntl.h>
#include <pwd.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "windows.h"

extern int MainInit(HANDLE hInstance, short cmdShow);
extern int PrintManMain(void);

int PASCAL WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmd, int nCmdShow) {
    (void)hPrev; (void)lpCmd;
    if (!MainInit(hInst, (short)(nCmdShow ? nCmdShow : SW_SHOWNORMAL))) return 1;
    return PrintManMain();
}

int multiply(int a, int b) { return a * b; }
int divide(int a, int b) { return b ? (a / b) : 0; }
int lpercent(long a, long b) { return b ? (int)((a * 100L) / b) : 0; }
DWORD ReadSystemClock(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (DWORD)(ts.tv_sec * 1000UL + (unsigned long)(ts.tv_nsec / 1000000L));
}
long GetUnixTime(void) { return (long)time(NULL); }

void *_fmemmove(void *dst, const void *src, size_t n) { return memmove(dst, src, n); }
int DeletePathname(LPCSTR path) { return (path && unlink(path) == 0) ? 0 : -1; }
/* wvsprintf is provided by libwyn31 (wyn_kernel.c). */
DWORD GlobalHandle(WORD seg) { return MAKELONG(seg, seg); }
/* LocalShrink is provided by libwyn31 (wyn_kernel.c). */
/* GetCapture is provided by libwyn31 (wyn_user.c). */
/* FlashWindow is provided by libwyn31 (wyn_user.c). */
void ReplyMessage(LRESULT r) { (void)r; }
int OKToClose(int flags) { (void)flags; return 1; }
LONG GetSpoolJob(int op, long arg) {
    if (op == 20 /* SP_PRINTERNAME */ && arg) {
        char *buf = (char *)(uintptr_t)arg;
        int cap = *(short *)buf;
        if (cap < 4) return 0;
        memset(buf, 0, (size_t)cap);
        int pos = 0;
        FILE *fp = popen("lpstat -p 2>/dev/null", "r");
        if (fp) {
            char line[256];
            while (fgets(line, sizeof(line), fp)) {
                char name[128] = "";
                if (sscanf(line, "printer %127s", name) == 1 && name[0]) {
                    const char *port = "CUPS";
                    int need = (int)(strlen(port) + 1 + strlen(name) + 2);
                    if (pos + need <= cap) {
                        strcpy(buf + pos, port); pos += (int)strlen(port) + 1;
                        strcpy(buf + pos, name); pos += (int)strlen(name) + 1;
                    }
                }
            }
            pclose(fp);
        }
        if (pos == 0) {
            const char *port = "LPT1:";
            const char *name = "No CUPS Printers";
            int need = (int)(strlen(port) + 1 + strlen(name) + 2);
            if (need <= cap) {
                strcpy(buf + pos, port); pos += (int)strlen(port) + 1;
                strcpy(buf + pos, name); pos += (int)strlen(name) + 1;
            }
        }
        buf[pos] = '\0';
        return 1;
    }
    if (op == 21 /* SP_REGISTER */) return 1;
    if (op == 25 /* SP_CONNECTEDPORTCNT */) return 1;
    return 0;
}

/* Comm (termios) APIs are provided by libwyn31 (wyn_comm.c). */

/* WNet queue APIs backed by CUPS CLI (lpstat / lp / cancel). */
#define PRT_MAX_JOBS 8
typedef struct WynPrintJob {
    int  in_use;
    int  fd;
    char path[64];
    char queue[128];
    char title[128];
} WynPrintJob;
static WynPrintJob g_jobs[PRT_MAX_JOBS];
static WORD g_last_wnet_err = 0;

static int run_cups_cmd(const char *prog, char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int devnull = open("/dev/null", O_WRONLY);
        if (devnull >= 0) {
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            close(devnull);
        }
        execvp(prog, argv);
        _exit(127);
    }
    int st = 0;
    if (waitpid(pid, &st, 0) < 0) return -1;
    return (WIFEXITED(st) && WEXITSTATUS(st) == 0) ? 0 : -1;
}

static void format_cups_job_id(LPCSTR q, WORD id, char *out, size_t out_sz) {
    if (q && q[0]) snprintf(out, out_sz, "%s-%u", q, (unsigned)id);
    else snprintf(out, out_sz, "%u", (unsigned)id);
}

WORD WNetGetCaps(WORD idx) { (void)idx; return 0; }
WORD WNetGetConnection(LPCSTR loc, LPSTR rem, LPWORD cb) {
    (void)loc;
    if (!rem || !cb || *cb == 0) return 1;
    char queue[128] = "";
    FILE *fp = popen("lpstat -d 2>/dev/null", "r");
    if (fp) {
        char line[256];
        if (fgets(line, sizeof(line), fp)) {
            char *colon = strchr(line, ':');
            if (colon) {
                while (*++colon == ' ' || *colon == '\t') {}
                size_t l = strlen(colon);
                while (l > 0 && (colon[l - 1] == '\n' || colon[l - 1] == '\r')) colon[--l] = '\0';
                snprintf(queue, sizeof(queue), "%s", colon);
            }
        }
        pclose(fp);
    }
    if (!queue[0]) { *cb = 0; return 1; }
    char url[160];
    snprintf(url, sizeof(url), "cups://%s", queue);
    WORD need = (WORD)(strlen(url) + 1);
    if (*cb < need) { *cb = need; return 1; }
    memcpy(rem, url, need);
    return 0;
}
WORD WNetGetError(LPWORD err) { if (err) *err = g_last_wnet_err; return 0; }
WORD WNetGetErrorText(WORD err, LPSTR b, LPWORD cb) {
    if (!b || !cb || *cb == 0) return 0;
    const char *msg = (err == 0) ? "" : "CUPS print spooler error";
    snprintf(b, *cb, "%s", msg);
    return 0;
}
WORD WNetGetUser(LPSTR b, LPWORD cb) {
    if (!b || !cb || *cb == 0) return 1;
    const char *u = getenv("USER");
    if (!u || !u[0]) {
        struct passwd *pw = getpwuid(getuid());
        u = pw ? pw->pw_name : "user";
    }
    WORD need = (WORD)(strlen(u) + 1);
    if (*cb < need) { *cb = need; return 1; }
    memcpy(b, u, need);
    return 0;
}
WORD WNetCancelJob(LPSTR q, WORD id) {
    char job[160];
    format_cups_job_id(q, id, job, sizeof(job));
    char *const argv[] = { "cancel", job, NULL };
    int rc = run_cups_cmd("cancel", argv);
    g_last_wnet_err = (rc == 0) ? 0 : 1;
    return g_last_wnet_err;
}
WORD WNetOpenJob(LPSTR q, LPSTR t, WORD o, LPWORD fh) {
    (void)o;
    if (!fh) return 1;
    int slot = -1;
    for (int i = 0; i < PRT_MAX_JOBS; ++i) {
        if (!g_jobs[i].in_use) { slot = i; break; }
    }
    if (slot < 0) { g_last_wnet_err = 1; return 1; }
    char tmpl[] = "/tmp/wyn_prt_XXXXXX";
    int fd = mkstemp(tmpl);
    if (fd < 0) { g_last_wnet_err = 1; return 1; }
    memset(&g_jobs[slot], 0, sizeof(g_jobs[slot]));
    g_jobs[slot].in_use = 1;
    g_jobs[slot].fd = fd;
    snprintf(g_jobs[slot].path, sizeof(g_jobs[slot].path), "%s", tmpl);
    snprintf(g_jobs[slot].queue, sizeof(g_jobs[slot].queue), "%s", q ? q : "");
    snprintf(g_jobs[slot].title, sizeof(g_jobs[slot].title), "%s", t ? t : "Wynland Job");
    *fh = (WORD)fd;
    g_last_wnet_err = 0;
    return 0;
}
WORD WNetCloseJob(WORD fh, LPWORD id, LPSTR q) {
    int slot = -1;
    for (int i = 0; i < PRT_MAX_JOBS; ++i) {
        if (g_jobs[i].in_use && g_jobs[i].fd == (int)fh) { slot = i; break; }
    }
    if (slot < 0) { g_last_wnet_err = 1; return 1; }
    WynPrintJob *j = &g_jobs[slot];
    close(j->fd);
    const char *queue = (q && q[0]) ? q : (j->queue[0] ? j->queue : NULL);
    int rc;
    if (queue) {
        char *const argv[] = { "lp", "-d", (char *)queue, "-t", j->title, j->path, NULL };
        rc = run_cups_cmd("lp", argv);
    } else {
        char *const argv[] = { "lp", "-t", j->title, j->path, NULL };
        rc = run_cups_cmd("lp", argv);
    }
    unlink(j->path);
    memset(j, 0, sizeof(*j));
    if (id) *id = (rc == 0) ? 1 : 0;
    g_last_wnet_err = (rc == 0) ? 0 : 1;
    return g_last_wnet_err;
}
WORD WNetHoldJob(LPSTR q, WORD id) {
    char job[160];
    format_cups_job_id(q, id, job, sizeof(job));
    char *const argv[] = { "lp", "-i", job, "-H", "hold", NULL };
    int rc = run_cups_cmd("lp", argv);
    g_last_wnet_err = (rc == 0) ? 0 : 1;
    return g_last_wnet_err;
}
WORD WNetReleaseJob(LPSTR q, WORD id) {
    char job[160];
    format_cups_job_id(q, id, job, sizeof(job));
    char *const argv[] = { "lp", "-i", job, "-H", "resume", NULL };
    int rc = run_cups_cmd("lp", argv);
    g_last_wnet_err = (rc == 0) ? 0 : 1;
    return g_last_wnet_err;
}
WORD WNetRestoreConnection(HWND h, LPSTR d) { (void)h;(void)d; return 0; }
WORD WNetLockQueueData(LPSTR q, LPSTR u, void **out) { (void)q;(void)u; if (out) *out = NULL; return 1; }
WORD WNetUnlockQueueData(LPSTR q) { (void)q; return 0; }
WORD WNetWatchQueue(HWND h, LPSTR loc, LPSTR u, WORD n) { (void)h;(void)loc;(void)u;(void)n; return 1; }
WORD WNetUnwatchQueue(LPSTR q) { (void)q; return 0; }
WORD WNetViewQueueDialog(HWND h, LPSTR q) { (void)h;(void)q; return 1; }
