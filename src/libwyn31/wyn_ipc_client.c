#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "wyn_internal.h"

#define WYN_REMOTE_BASE 0xF000U
#define WYN_REMOTE_MAX  128

typedef struct WynRemoteWin {
    uint32_t id;
    int      minimized;
    int      active;
    char     title[256];
} WynRemoteWin;

static WynRemoteWin g_remote[WYN_REMOTE_MAX];
static int          g_remote_count = 0;

static int ipc_connect(void) {
    const char *sock = getenv("WYNLAND_SOCK");
    if (!sock || !sock[0]) return -1;
    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", sock);
    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int wyn_ipc_send_cmd(const char *cmd, char *reply, size_t reply_sz) {
    int fd = ipc_connect();
    if (fd < 0) return 0;
    size_t len = strlen(cmd);
    if (write(fd, cmd, len) < 0 || write(fd, "\n", 1) < 0) {
        close(fd);
        return 0;
    }
    if (reply && reply_sz > 0) {
        size_t pos = 0;
        while (pos + 1 < reply_sz) {
            ssize_t n = read(fd, reply + pos, reply_sz - 1 - pos);
            if (n <= 0) {
                if (n < 0 && errno == EINTR) continue;
                break;
            }
            pos += (size_t)n;
        }
        reply[pos] = '\0';
    }
    close(fd);
    return 1;
}

int wyn_ipc_available(void) {
    const char *sock = getenv("WYNLAND_SOCK");
    return (sock && sock[0] && access(sock, F_OK) == 0) ? 1 : 0;
}

int wyn_remote_is_hwnd(HWND hwnd) {
    return (hwnd >= WYN_REMOTE_BASE && hwnd < WYN_REMOTE_BASE + WYN_REMOTE_MAX) ? 1 : 0;
}

static uint32_t remote_hwnd_to_id(HWND hwnd) {
    int idx = (int)(hwnd - WYN_REMOTE_BASE);
    if (idx < 0 || idx >= g_remote_count) return 0;
    return g_remote[idx].id;
}

int wyn_remote_refresh(void) {
    g_remote_count = 0;
    char buf[8192];
    if (!wyn_ipc_send_cmd("LIST", buf, sizeof(buf))) return 0;
    char *save = NULL;
    char *line = strtok_r(buf, "\n", &save);
    while (line && g_remote_count < WYN_REMOTE_MAX) {
        if (strcmp(line, "END") == 0) break;
        char *t1 = strchr(line, '\t');
        if (!t1) { line = strtok_r(NULL, "\n", &save); continue; }
        *t1++ = '\0';
        char *t2 = strchr(t1, '\t');
        if (!t2) { line = strtok_r(NULL, "\n", &save); continue; }
        *t2++ = '\0';
        char *t3 = strchr(t2, '\t');
        if (!t3) { line = strtok_r(NULL, "\n", &save); continue; }
        *t3++ = '\0';
        WynRemoteWin *rw = &g_remote[g_remote_count++];
        rw->id = (uint32_t)strtoul(line, NULL, 10);
        rw->minimized = atoi(t1);
        rw->active = atoi(t2);
        snprintf(rw->title, sizeof(rw->title), "%s", t3);
        line = strtok_r(NULL, "\n", &save);
    }
    return g_remote_count;
}

HWND wyn_remote_first_hwnd(void) {
    if (wyn_remote_refresh() <= 0) return 0;
    return WYN_REMOTE_BASE;
}

HWND wyn_remote_next_hwnd(HWND hwnd) {
    int idx = (int)(hwnd - WYN_REMOTE_BASE);
    if (idx < 0 || idx + 1 >= g_remote_count) return 0;
    return (HWND)(WYN_REMOTE_BASE + (uint32_t)(idx + 1));
}

int wyn_remote_exists(HWND hwnd) {
    return remote_hwnd_to_id(hwnd) != 0;
}

int wyn_remote_get_title(HWND hwnd, char *buf, int max_count) {
    int idx = (int)(hwnd - WYN_REMOTE_BASE);
    if (idx < 0 || idx >= g_remote_count || !buf || max_count <= 0) return 0;
    int n = snprintf(buf, (size_t)max_count, "%s", g_remote[idx].title);
    return (n < 0) ? 0 : (n >= max_count ? max_count - 1 : n);
}

void wyn_remote_focus(HWND hwnd) {
    uint32_t id = remote_hwnd_to_id(hwnd);
    if (!id) return;
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "FOCUS %u", id);
    wyn_ipc_send_cmd(cmd, NULL, 0);
}

void wyn_remote_close(HWND hwnd) {
    uint32_t id = remote_hwnd_to_id(hwnd);
    if (!id) return;
    char cmd[64];
    snprintf(cmd, sizeof(cmd), "CLOSE %u", id);
    wyn_ipc_send_cmd(cmd, NULL, 0);
}

void wyn_remote_quit(void) {
    char reply[16];
    wyn_ipc_send_cmd("QUIT", reply, sizeof(reply));
}
