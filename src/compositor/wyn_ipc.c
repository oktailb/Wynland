#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wlr/util/log.h>

#include "wyn_compositor.h"

static void ipc_send_all(int fd, const char *s) {
    size_t len = strlen(s);
    while (len > 0) {
        ssize_t n = send(fd, s, len, MSG_NOSIGNAL);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        s += n;
        len -= (size_t)n;
    }
}

static void handle_ipc_command(WynServer *server, int cfd, char *line) {
    /* Strip trailing CR/LF */
    size_t n = strlen(line);
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
        line[--n] = '\0';
    }

    if (strcmp(line, "LIST") == 0) {
        char buf[1024];
        WynView *v;
        wl_list_for_each(v, &server->views, link) {
            if (!v->mapped) continue;
            if (v->kind == WYN_VIEW_XWAYLAND && v->xwayland_surface &&
                v->xwayland_surface->override_redirect) {
                continue;
            }
            const char *title = v->title[0] ? v->title : "(untitled)";
            snprintf(buf, sizeof(buf), "%u\t%d\t%d\t%s\n",
                     v->id, v->minimized ? 1 : 0, v->active ? 1 : 0, title);
            ipc_send_all(cfd, buf);
        }
        ipc_send_all(cfd, "END\n");
        return;
    }

    if (strncmp(line, "FOCUS ", 6) == 0) {
        uint32_t id = (uint32_t)strtoul(line + 6, NULL, 10);
        WynView *v = wyn_find_view_by_id(server, id);
        if (v) {
            if (v->minimized) wyn_set_view_minimized(v, false);
            wyn_focus_view(v, NULL);
            ipc_send_all(cfd, "OK\n");
        } else {
            ipc_send_all(cfd, "ERR not found\n");
        }
        return;
    }

    if (strncmp(line, "MINIMIZE ", 9) == 0) {
        uint32_t id = (uint32_t)strtoul(line + 9, NULL, 10);
        WynView *v = wyn_find_view_by_id(server, id);
        if (v) {
            wyn_set_view_minimized(v, true);
            ipc_send_all(cfd, "OK\n");
        } else {
            ipc_send_all(cfd, "ERR not found\n");
        }
        return;
    }

    if (strncmp(line, "CLOSE ", 6) == 0) {
        uint32_t id = (uint32_t)strtoul(line + 6, NULL, 10);
        WynView *v = wyn_find_view_by_id(server, id);
        if (v) {
            wyn_close_view(v);
            ipc_send_all(cfd, "OK\n");
        } else {
            ipc_send_all(cfd, "ERR not found\n");
        }
        return;
    }

    if (strcmp(line, "TILE") == 0) {
        wyn_tile_views(server);
        ipc_send_all(cfd, "OK\n");
        return;
    }

    if (strcmp(line, "CASCADE") == 0) {
        wyn_cascade_views(server);
        ipc_send_all(cfd, "OK\n");
        return;
    }

    if (strcmp(line, "ARRANGE") == 0) {
        wyn_arrange_icons(server);
        ipc_send_all(cfd, "OK\n");
        return;
    }

    if (strncmp(line, "WALLPAPER ", 10) == 0) {
        char *arg = line + 10;
        bool tile = true;
        char *sp = strrchr(arg, ' ');
        if (sp && (strcmp(sp + 1, "center") == 0 || strcmp(sp + 1, "tile") == 0)) {
            tile = (strcmp(sp + 1, "tile") == 0);
            *sp = '\0';
        }
        server->wallpaper_env_override = false;
        snprintf(server->wallpaper_path, sizeof(server->wallpaper_path), "%.511s", arg);
        server->wallpaper_tile = tile;
        wyn_desktop_apply(server);
        ipc_send_all(cfd, "OK\n");
        return;
    }

    if (strncmp(line, "PATTERN ", 8) == 0) {
        const char *arg = line + 8;
        if (!arg[0] || strcasecmp(arg, "(none)") == 0 || strcasecmp(arg, "none") == 0) {
            server->has_pattern = false;
        } else {
            int vals[8] = {0};
            int nvals = 0;
            const char *p = arg;
            while (*p && nvals < 8) {
                while (*p && (*p < '0' || *p > '9')) p++;
                if (!*p) break;
                int v = 0;
                while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); p++; }
                vals[nvals++] = v & 0xFF;
            }
            if (nvals > 0) {
                for (int i = 0; i < 8; ++i) server->pattern_bits[i] = (uint8_t)vals[i];
                server->has_pattern = true;
            } else {
                server->has_pattern = false;
            }
        }
        wyn_desktop_apply(server);
        ipc_send_all(cfd, "OK\n");
        return;
    }

    if (strcmp(line, "DESKTOP") == 0) {
        server->wallpaper_env_override = false;
        wyn_desktop_load(server);
        wyn_screensaver_load(server);
        wyn_desktop_apply(server);
        ipc_send_all(cfd, "OK\n");
        return;
    }

    if (strcmp(line, "COLORS") == 0) {
        wyn_colors_init(server);
        wyn_colors_apply(server);
        ipc_send_all(cfd, "OK\n");
        return;
    }

    if (strncmp(line, "COLORS ", 7) == 0) {
        char *save = NULL;
        char *tok = strtok_r(line + 7, " ", &save);
        while (tok) {
            char *eq = strchr(tok, '=');
            if (eq) {
                *eq++ = '\0';
                unsigned int rgb = 0;
                if (sscanf(eq, "%x", &rgb) == 1) {
                    wyn_colors_set_by_name(server, tok, rgb & 0x00FFFFFFU);
                }
            }
            tok = strtok_r(NULL, " ", &save);
        }
        wyn_colors_apply(server);
        ipc_send_all(cfd, "OK\n");
        return;
    }

    if (strcmp(line, "QUIT") == 0) {
        ipc_send_all(cfd, "OK\n");
        wl_display_terminate(server->wl_display);
        return;
    }

    ipc_send_all(cfd, "ERR unknown command\n");
}

static int handle_ipc_accept(int fd, uint32_t mask, void *data) {
    (void)mask;
    WynServer *server = data;
    for (;;) {
        int cfd = accept(fd, NULL, NULL);
        if (cfd < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            break;
        }
        char buf[1024];
        ssize_t n = read(cfd, buf, sizeof(buf) - 1);
        if (n > 0) {
            buf[n] = '\0';
            char *nl = strchr(buf, '\n');
            if (nl) *nl = '\0';
            handle_ipc_command(server, cfd, buf);
        }
        close(cfd);
    }
    return 0;
}

void wyn_ipc_init(WynServer *server) {
    server->ipc_fd = -1;
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && rt[0]) {
        snprintf(server->ipc_path, sizeof(server->ipc_path), "%s/wynland-%ld.sock", rt, (long)getpid());
    } else {
        snprintf(server->ipc_path, sizeof(server->ipc_path), "/tmp/wynland-%ld-%ld.sock",
                 (long)getuid(), (long)getpid());
    }
    unlink(server->ipc_path);

    int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        wlr_log(WLR_ERROR, "IPC socket() failed: %s", strerror(errno));
        return;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", server->ipc_path);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(fd, 16) < 0) {
        wlr_log(WLR_ERROR, "IPC bind/listen(%s) failed: %s", server->ipc_path, strerror(errno));
        close(fd);
        return;
    }

    server->ipc_fd = fd;
    server->ipc_source = wl_event_loop_add_fd(
        wl_display_get_event_loop(server->wl_display),
        fd, WL_EVENT_READABLE, handle_ipc_accept, server);
    setenv("WYNLAND_SOCK", server->ipc_path, 1);
    wlr_log(WLR_INFO, "Wynland IPC listening on %s", server->ipc_path);
}

void wyn_ipc_destroy(WynServer *server) {
    if (server->ipc_source) {
        wl_event_source_remove(server->ipc_source);
        server->ipc_source = NULL;
    }
    if (server->ipc_fd >= 0) {
        close(server->ipc_fd);
        server->ipc_fd = -1;
    }
    if (server->ipc_path[0]) {
        unlink(server->ipc_path);
        server->ipc_path[0] = '\0';
    }
}
