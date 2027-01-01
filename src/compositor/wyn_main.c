#define _POSIX_C_SOURCE 200809L

#include <cairo.h>
#include <drm_fourcc.h>
#include <getopt.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_xdg_activation_v1.h>
#include <wlr/util/log.h>

#include "wyn_compositor.h"

static struct wlr_surface *view_wlr_surface(const WynView *view) {
    if (!view) return NULL;
    if (view->kind == WYN_VIEW_XDG && view->xdg_toplevel && view->xdg_toplevel->base) {
        return view->xdg_toplevel->base->surface;
    }
    if (view->kind == WYN_VIEW_XWAYLAND && view->xwayland_surface) {
        return view->xwayland_surface->surface;
    }
    return NULL;
}

static void view_set_activated(WynView *view, bool active) {
    if (!view) return;
    if (view->active != active) {
        view->active = active;
        wyn_deco_update(view);
    }
    if (view->kind == WYN_VIEW_XDG && view->xdg_toplevel && view->xdg_toplevel->base->initialized) {
        wlr_xdg_toplevel_set_activated(view->xdg_toplevel, active);
    } else if (view->kind == WYN_VIEW_XWAYLAND && view->xwayland_surface) {
        wlr_xwayland_surface_activate(view->xwayland_surface, active);
    }
}

static void view_send_close(WynView *view) {
    if (!view) return;
    if (view->kind == WYN_VIEW_XDG && view->xdg_toplevel) {
        wlr_xdg_toplevel_send_close(view->xdg_toplevel);
    } else if (view->kind == WYN_VIEW_XWAYLAND && view->xwayland_surface) {
        wlr_xwayland_surface_close(view->xwayland_surface);
    }
}

void wyn_close_view(WynView *view) {
    view_send_close(view);
}

WynView *wyn_find_view_by_id(WynServer *server, uint32_t id) {
    WynView *v;
    wl_list_for_each(v, &server->views, link) {
        if (v->id == id && v->mapped) return v;
    }
    return NULL;
}

static WynOutput *get_primary_output(WynServer *server) {
    if (!server || wl_list_empty(&server->outputs)) return NULL;
    const char *pref = getenv("WYN_OUTPUT");
    if (pref && pref[0]) {
        WynOutput *wo;
        wl_list_for_each(wo, &server->outputs, link) {
            if (wo->wlr_output && wo->wlr_output->name &&
                strcmp(wo->wlr_output->name, pref) == 0) {
                return wo;
            }
        }
    }
    WynOutput *first = NULL;
    first = wl_container_of(server->outputs.next, first, link);
    return first;
}

void wyn_get_primary_output_box(WynServer *server, struct wlr_box *out_box) {
    struct wlr_box box = { .x = 0, .y = 0, .width = 1280, .height = 720 };
    WynOutput *wo = get_primary_output(server);
    if (wo) {
        struct wlr_box ob;
        wlr_output_layout_get_box(server->output_layout, wo->wlr_output, &ob);
        if (ob.width > 0 && ob.height > 0) box = ob;
    }
    if (out_box) *out_box = box;
}

void wyn_get_primary_output_size(WynServer *server, int *w, int *h) {
    struct wlr_box box;
    wyn_get_primary_output_box(server, &box);
    if (w) *w = box.width;
    if (h) *h = box.height;
}

static void update_bg_rect(WynServer *server) {
    if (!server || !server->bg_rect) return;
    struct wlr_box full;
    wlr_output_layout_get_box(server->output_layout, NULL, &full);
    if (full.width > 0 && full.height > 0) {
        wlr_scene_node_set_position(&server->bg_rect->node, full.x, full.y);
        wlr_scene_rect_set_size(server->bg_rect, full.width, full.height);
    }
}

void wyn_arrange_icons(WynServer *server) {
    struct wlr_box box;
    wyn_get_primary_output_box(server, &box);
    int idx = 0;
    WynView *v;
    wl_list_for_each(v, &server->views, link) {
        if (!v->mapped || !v->minimized) {
            if (v->icon_node) wlr_scene_node_set_enabled(&v->icon_node->node, false);
            continue;
        }
        wyn_render_minimized_icon(v);
        int per_row = (box.width - 24) / 108;
        if (per_row < 1) per_row = 1;
        int col = idx % per_row;
        int row = idx / per_row;
        v->icon_x = box.x + 12 + col * 108;
        v->icon_y = box.y + box.height - 58 - row * 56;
        if (v->icon_node) {
            wlr_scene_node_set_position(&v->icon_node->node, v->icon_x, v->icon_y);
            wlr_scene_node_set_enabled(&v->icon_node->node, true);
        }
        idx++;
    }
}

static void launch_taskman(WynServer *server) {
    if (fork() == 0) {
        if (server->self_dir[0]) {
            char bin[1024];
            snprintf(bin, sizeof(bin), "%s/taskman", server->self_dir);
            if (access(bin, X_OK) == 0) {
                setenv("SDL_VIDEODRIVER", "wayland", 1);
                execl(bin, bin, (char *)NULL);
                _exit(127);
            }
        }
        setenv("SDL_VIDEODRIVER", "wayland", 1);
        execlp("taskman", "taskman", (char *)NULL);
        _exit(127);
    }
}

static bool view_is_resizable(const WynView *view) {
    if (!view) return false;
    if (view->kind == WYN_VIEW_XDG && view->xdg_toplevel) {
        int min_w = view->xdg_toplevel->current.min_width;
        int max_w = view->xdg_toplevel->current.max_width;
        int min_h = view->xdg_toplevel->current.min_height;
        int max_h = view->xdg_toplevel->current.max_height;
        if (min_w > 0 && max_w > 0 && min_w == max_w &&
            min_h > 0 && max_h > 0 && min_h == max_h) {
            return false;
        }
    }
    return true;
}

static void clamp_view_size(const WynView *view, int *cw, int *ch) {
    int w = *cw < 80 ? 80 : *cw;
    int h = *ch < 40 ? 40 : *ch;
    if (view && view->kind == WYN_VIEW_XDG && view->xdg_toplevel) {
        int min_w = view->xdg_toplevel->current.min_width;
        int max_w = view->xdg_toplevel->current.max_width;
        int min_h = view->xdg_toplevel->current.min_height;
        int max_h = view->xdg_toplevel->current.max_height;
        if (min_w > 0 && w < min_w) w = min_w;
        if (max_w > 0 && w > max_w) w = max_w;
        if (min_h > 0 && h < min_h) h = min_h;
        if (max_h > 0 && h > max_h) h = max_h;
    }
    *cw = w;
    *ch = h;
}

static void view_set_size(WynView *view, int cw, int ch) {
    clamp_view_size(view, &cw, &ch);
    if (view->kind == WYN_VIEW_XDG && view->xdg_toplevel && view->xdg_toplevel->base->initialized) {
        /* Frame size updates in xdg_commit once the client commits its matching geometry. */
        wlr_xdg_toplevel_set_size(view->xdg_toplevel, cw, ch);
    } else if (view->kind == WYN_VIEW_XWAYLAND && view->xwayland_surface) {
        view->content_w = cw;
        view->content_h = ch;
        wlr_xwayland_surface_configure(
            view->xwayland_surface,
            (int16_t)(view->x + (view->decorated ? WYN_FRAME_BORDER : 0)),
            (int16_t)(view->y + (view->decorated ? WYN_FRAME_TOP_H : 0)),
            (uint16_t)cw, (uint16_t)ch
        );
        wyn_deco_update(view);
    }
}

static void view_move(WynView *view, int x, int y) {
    view->x = x;
    view->y = y;
    wlr_scene_node_set_position(&view->scene_tree->node, x, y);
    if (view->kind == WYN_VIEW_XWAYLAND && view->xwayland_surface) {
        wlr_xwayland_surface_configure(
            view->xwayland_surface,
            (int16_t)(x + (view->decorated ? WYN_FRAME_BORDER : 0)),
            (int16_t)(y + (view->decorated ? WYN_FRAME_TOP_H : 0)),
            (uint16_t)(view->content_w > 0 ? view->content_w : 100),
            (uint16_t)(view->content_h > 0 ? view->content_h : 60)
        );
    }
}

static void view_toggle_maximize(WynView *view) {
    WynServer *server = view->server;
    struct wlr_output *out = wlr_output_layout_output_at(
        server->output_layout, server->cursor->x, server->cursor->y);
    if (!out && !wl_list_empty(&server->outputs)) {
        WynOutput *wo = wl_container_of(server->outputs.next, wo, link);
        out = wo->wlr_output;
    }
    if (!out) return;

    struct wlr_box box;
    wlr_output_layout_get_box(server->output_layout, out, &box);
    if (view->maximized) {
        view->maximized = false;
        view_move(view, view->saved_x, view->saved_y);
        view_set_size(view, view->saved_w, view->saved_h);
    } else {
        if (!view_is_resizable(view)) return;
        view->saved_x = view->x;
        view->saved_y = view->y;
        view->saved_w = view->content_w;
        view->saved_h = view->content_h;
        view->maximized = true;
        view_move(view, box.x, box.y);
        view_set_size(view, box.width - 2 * WYN_FRAME_BORDER,
                      box.height - WYN_FRAME_TOP_H - WYN_FRAME_BORDER);
    }
    if (view->kind == WYN_VIEW_XDG && view->xdg_toplevel && view->xdg_toplevel->base->initialized) {
        wlr_xdg_toplevel_set_maximized(view->xdg_toplevel, view->maximized);
    }
}

static void view_toggle_minimize(WynView *view) {
    wyn_set_view_minimized(view, !view->minimized);
}

void wyn_set_view_minimized(WynView *view, bool minimized) {
    if (!view) return;
    view->minimized = minimized;
    wlr_scene_node_set_enabled(&view->scene_tree->node, !view->minimized);
    wyn_arrange_icons(view->server);
}

void wyn_tile_views(WynServer *server) {
    struct wlr_box box;
    wyn_get_primary_output_box(server, &box);
    int count = 0;
    WynView *v;
    wl_list_for_each(v, &server->views, link) {
        if (v->mapped && !v->minimized) count++;
    }
    if (count == 0) return;
    int cols = 1;
    while (cols * cols < count) cols++;
    int rows = (count + cols - 1) / cols;
    int cell_w = box.width / cols;
    int cell_h = (box.height - 60) / rows;
    if (cell_h < 80) cell_h = box.height / rows;

    int i = 0;
    wl_list_for_each(v, &server->views, link) {
        if (!v->mapped || v->minimized) continue;
        int r = i / cols;
        int c = i % cols;
        v->maximized = false;
        view_move(v, box.x + c * cell_w, box.y + r * cell_h);
        if (view_is_resizable(v)) {
            view_set_size(v, cell_w - 2 * WYN_FRAME_BORDER,
                          cell_h - WYN_FRAME_TOP_H - WYN_FRAME_BORDER);
        }
        i++;
    }
}

void wyn_cascade_views(WynServer *server) {
    struct wlr_box box;
    wyn_get_primary_output_box(server, &box);
    int i = 0;
    WynView *v;
    wl_list_for_each(v, &server->views, link) {
        if (!v->mapped || v->minimized) continue;
        v->maximized = false;
        view_move(v, box.x + 24 + (i % 8) * 32, box.y + 24 + (i % 8) * 32);
        i++;
    }
}

static void focus_view(WynView *view, struct wlr_surface *surface) {
    if (!view) return;
    WynServer *server = view->server;
    struct wlr_seat *seat = server->seat;
    struct wlr_surface *prev_surface = seat->keyboard_state.focused_surface;
    if (prev_surface == surface && view->active) {
        return;
    }

    /* Deactivate previously active views. */
    WynView *v;
    wl_list_for_each(v, &server->views, link) {
        if (v != view && v->active) {
            view_set_activated(v, false);
        }
    }

    if (view->minimized) {
        view_toggle_minimize(view);
    }
    wlr_scene_node_raise_to_top(&view->scene_tree->node);
    wl_list_remove(&view->link);
    wl_list_insert(&server->views, &view->link);

    view_set_activated(view, true);

    if (!surface) surface = view_wlr_surface(view);
    struct wlr_keyboard *kb = wlr_seat_get_keyboard(seat);
    if (kb && surface) {
        wlr_seat_keyboard_notify_enter(seat, surface,
                                       kb->keycodes, kb->num_keycodes, &kb->modifiers);
    }
}

void wyn_focus_view(WynView *view, struct wlr_surface *surface) {
    focus_view(view, surface);
}

static WynView *focused_view(WynServer *server) {
    WynView *v;
    wl_list_for_each(v, &server->views, link) {
        if (v->mapped && v->active) return v;
    }
    return NULL;
}

static WynView *view_at(WynServer *server, double lx, double ly,
                        struct wlr_surface **surface, double *sx, double *sy,
                        WynDecoHit *out_hit) {
    *surface = NULL;
    *out_hit = WYN_HIT_NONE;

    WynView *v;
    wl_list_for_each(v, &server->views, link) {
        if (!v->mapped || v->minimized) continue;
        if (!v->decorated) {
            if (!v->content_tree) continue;
            struct wlr_scene_node *node = wlr_scene_node_at(&v->content_tree->node, lx, ly, sx, sy);
            if (!node || node->type != WLR_SCENE_NODE_BUFFER) continue;
            struct wlr_scene_buffer *sb = wlr_scene_buffer_from_node(node);
            struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(sb);
            if (!ss) continue;
            *surface = ss->surface;
            *out_hit = WYN_HIT_CLIENT;
            return v;
        }
        WynDecoHit hit = wyn_deco_hit_test(v, lx, ly);
        if (hit == WYN_HIT_NONE) continue;
        *out_hit = hit;
        if (hit == WYN_HIT_CLIENT && v->content_tree) {
            struct wlr_scene_node *node = wlr_scene_node_at(&v->content_tree->node, lx, ly, sx, sy);
            if (node && node->type == WLR_SCENE_NODE_BUFFER) {
                struct wlr_scene_buffer *sb = wlr_scene_buffer_from_node(node);
                struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(sb);
                if (ss) *surface = ss->surface;
            }
        }
        return v;
    }
    return NULL;
}

static void begin_interactive(WynView *view, WynCursorMode mode, uint32_t edges) {
    WynServer *server = view->server;
    if (mode == WYN_CURSOR_RESIZE && !view_is_resizable(view)) return;
    if (mode == WYN_CURSOR_MOVE || mode == WYN_CURSOR_RESIZE) {
        server->grabbed_view = view;
        server->cursor_mode = mode;
        server->grab_x = server->cursor->x - view->x;
        server->grab_y = server->cursor->y - view->y;
        server->grab_geobox.x = view->x;
        server->grab_geobox.y = view->y;
        server->grab_geobox.width = view->content_w;
        server->grab_geobox.height = view->content_h;
        server->resize_edges = edges;
        server->resize_right = view->x + view->content_w;
        server->resize_bottom = view->y + view->content_h;
    }
}

static void process_cursor_move(WynServer *server) {
    WynView *view = server->grabbed_view;
    if (!view) return;
    if (view->maximized) {
        view_toggle_maximize(view);
    }
    view_move(view, (int)(server->cursor->x - server->grab_x),
              (int)(server->cursor->y - server->grab_y));
}

static void process_cursor_resize(WynServer *server) {
    WynView *view = server->grabbed_view;
    if (!view) return;
    int dx = (int)(server->cursor->x - (server->grab_geobox.x + server->grab_x));
    int dy = (int)(server->cursor->y - (server->grab_geobox.y + server->grab_y));

    int nw = server->grab_geobox.width;
    int nh = server->grab_geobox.height;

    if (server->resize_edges & WLR_EDGE_LEFT) {
        nw -= dx;
    } else if (server->resize_edges & WLR_EDGE_RIGHT) {
        nw += dx;
    }
    if (server->resize_edges & WLR_EDGE_TOP) {
        nh -= dy;
    } else if (server->resize_edges & WLR_EDGE_BOTTOM) {
        nh += dy;
    }

    clamp_view_size(view, &nw, &nh);
    if (view->kind == WYN_VIEW_XWAYLAND) {
        int nx = (server->resize_edges & WLR_EDGE_LEFT)
               ? (server->resize_right - nw) : server->grab_geobox.x;
        int ny = (server->resize_edges & WLR_EDGE_TOP)
               ? (server->resize_bottom - nh) : server->grab_geobox.y;
        view_move(view, nx, ny);
    }
    view_set_size(view, nw, nh);
}

static void process_cursor_motion(WynServer *server, uint32_t time) {
    if (server->cursor_mode == WYN_CURSOR_MOVE) {
        process_cursor_move(server);
        return;
    }
    if (server->cursor_mode == WYN_CURSOR_RESIZE) {
        process_cursor_resize(server);
        return;
    }

    double sx = 0, sy = 0;
    struct wlr_surface *surface = NULL;
    WynDecoHit hit = WYN_HIT_NONE;
    WynView *view = view_at(server, server->cursor->x, server->cursor->y, &surface, &sx, &sy, &hit);
    if (!view || hit != WYN_HIT_CLIENT) {
        const char *cursor_name = wyn_deco_hit_to_cursor(hit);
        if (view && wyn_deco_hit_to_edges(hit) != WLR_EDGE_NONE && !view_is_resizable(view)) {
            cursor_name = "default";
        }
        wlr_cursor_set_xcursor(server->cursor, server->cursor_mgr, cursor_name);
        wlr_seat_pointer_clear_focus(server->seat);
        return;
    }
    if (surface) {
        wlr_seat_pointer_notify_enter(server->seat, surface, sx, sy);
        wlr_seat_pointer_notify_motion(server->seat, time, sx, sy);
    } else {
        wlr_seat_pointer_clear_focus(server->seat);
    }
}

static void note_user_activity(WynServer *server) {
    if (server) clock_gettime(CLOCK_MONOTONIC, &server->last_input_time);
}

static int resolve_screensaver_exe(const WynServer *server, char *out, size_t out_sz) {
    if (!server || !server->ss_exe[0]) return 0;
    if (access(server->ss_exe, X_OK) == 0) {
        snprintf(out, out_sz, "%s", server->ss_exe);
        return 1;
    }
    const char *base = strrchr(server->ss_exe, '/');
    base = base ? base + 1 : server->ss_exe;
    if (server->self_dir[0] && base[0]) {
        char cand[1024];
        snprintf(cand, sizeof(cand), "%s/%s", server->self_dir, base);
        if (access(cand, X_OK) == 0) {
            snprintf(out, out_sz, "%s", cand);
            return 1;
        }
    }
    return 0;
}

static int idle_timer_cb(void *data) {
    WynServer *server = data;
    if (server->ss_pid > 0) {
        int st = 0;
        pid_t r = waitpid(server->ss_pid, &st, WNOHANG);
        if (r == server->ss_pid || r < 0) {
            server->ss_pid = 0;
            note_user_activity(server);
        }
    }
    if (server->ss_pid == 0 && server->ss_active && server->ss_timeout_sec > 0) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        long idle = (long)(now.tv_sec - server->last_input_time.tv_sec);
        if (idle >= server->ss_timeout_sec) {
            wyn_screensaver_load(server);
            if (server->ss_active && server->ss_timeout_sec > 0 && idle >= server->ss_timeout_sec) {
                char exe[1024];
                if (resolve_screensaver_exe(server, exe, sizeof(exe))) {
                    wlr_log(WLR_INFO, "Idle %lds >= %ds, launching screen saver: %s /s",
                            idle, server->ss_timeout_sec, exe);
                    pid_t pid = fork();
                    if (pid == 0) {
                        setenv("SDL_VIDEODRIVER", "wayland", 0);
                        execl(exe, exe, "/s", (char *)NULL);
                        _exit(127);
                    } else if (pid > 0) {
                        server->ss_pid = pid;
                    }
                    note_user_activity(server);
                }
            }
        }
    }
    if (server->idle_timer) {
        wl_event_source_timer_update(server->idle_timer, 1000);
    }
    return 0;
}

static void handle_cursor_motion(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, cursor_motion);
    struct wlr_pointer_motion_event *ev = data;
    note_user_activity(server);
    wlr_cursor_move(server->cursor, &ev->pointer->base, ev->delta_x, ev->delta_y);
    process_cursor_motion(server, ev->time_msec);
}

static void handle_cursor_motion_absolute(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, cursor_motion_absolute);
    struct wlr_pointer_motion_absolute_event *ev = data;
    note_user_activity(server);
    wlr_cursor_warp_absolute(server->cursor, &ev->pointer->base, ev->x, ev->y);
    process_cursor_motion(server, ev->time_msec);
}

static void handle_cursor_button(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, cursor_button);
    struct wlr_pointer_button_event *ev = data;
    note_user_activity(server);

    if (ev->state == WL_POINTER_BUTTON_STATE_RELEASED) {
        server->cursor_mode = WYN_CURSOR_PASSTHROUGH;
        server->grabbed_view = NULL;
        wlr_seat_pointer_notify_button(server->seat, ev->time_msec, ev->button, ev->state);
        return;
    }

    double sx = 0, sy = 0;
    struct wlr_surface *surface = NULL;
    WynDecoHit hit = WYN_HIT_NONE;
    WynView *view = view_at(server, server->cursor->x, server->cursor->y, &surface, &sx, &sy, &hit);

    if (view) {
        focus_view(view, surface ? surface : view_wlr_surface(view));
        if (hit == WYN_HIT_TITLE) {
            begin_interactive(view, WYN_CURSOR_MOVE, WLR_EDGE_NONE);
            return;
        }
        if (hit == WYN_HIT_MINIMIZE) {
            view_toggle_minimize(view);
            return;
        }
        if (hit == WYN_HIT_MAXIMIZE) {
            view_toggle_maximize(view);
            return;
        }
        if (hit == WYN_HIT_SYS_MENU) {
            /* Double-click system menu dash closes the window (classic Win3.1). */
            if (server->last_sysmenu_view == view &&
                ev->time_msec - server->last_sysmenu_time < 500) {
                view_send_close(view);
                server->last_sysmenu_view = NULL;
            } else {
                server->last_sysmenu_view = view;
                server->last_sysmenu_time = ev->time_msec;
            }
            return;
        }
        uint32_t edges = wyn_deco_hit_to_edges(hit);
        if (edges != WLR_EDGE_NONE) {
            begin_interactive(view, WYN_CURSOR_RESIZE, edges);
            return;
        }
    } else {
        /* Check minimized desktop icon bar before treating click as empty background. */
        WynView *mv;
        wl_list_for_each(mv, &server->views, link) {
            if (!mv->mapped || !mv->minimized || !mv->icon_node) continue;
            if (server->cursor->x >= mv->icon_x && server->cursor->x < mv->icon_x + mv->icon_w &&
                server->cursor->y >= mv->icon_y && server->cursor->y < mv->icon_y + mv->icon_h) {
                wyn_set_view_minimized(mv, false);
                focus_view(mv, NULL);
                return;
            }
        }
        /* Classic Win3.1: double-click empty desktop background launches Task List. */
        if (ev->time_msec - server->last_bg_click_time < 400) {
            server->last_bg_click_time = 0;
            launch_taskman(server);
            return;
        }
        server->last_bg_click_time = ev->time_msec;
    }

    wlr_seat_pointer_notify_button(server->seat, ev->time_msec, ev->button, ev->state);
}

static void handle_cursor_axis(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, cursor_axis);
    struct wlr_pointer_axis_event *ev = data;
    note_user_activity(server);
    wlr_seat_pointer_notify_axis(server->seat, ev->time_msec, ev->orientation,
                                 ev->delta, ev->delta_discrete, ev->source,
                                 ev->relative_direction);
}

static void handle_cursor_frame(struct wl_listener *listener, void *data) {
    (void)data;
    WynServer *server = wl_container_of(listener, server, cursor_frame);
    wlr_seat_pointer_notify_frame(server->seat);
}

static void handle_request_cursor(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, request_cursor);
    struct wlr_seat_pointer_request_set_cursor_event *ev = data;
    if (server->seat->pointer_state.focused_client == ev->seat_client) {
        wlr_cursor_set_surface(server->cursor, ev->surface, ev->hotspot_x, ev->hotspot_y);
    }
}

static void handle_request_set_selection(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, request_set_selection);
    struct wlr_seat_request_set_selection_event *ev = data;
    wlr_seat_set_selection(server->seat, ev->source, ev->serial);
}

/* ---- Keyboard ---- */
static bool handle_compositor_keybinding(WynServer *server, uint32_t mods, xkb_keysym_t sym) {
    if (sym >= XKB_KEY_XF86Switch_VT_1 && sym <= XKB_KEY_XF86Switch_VT_12) {
        if (server->session) {
            wlr_session_change_vt(server->session,
                                  (unsigned)(sym - XKB_KEY_XF86Switch_VT_1 + 1));
        }
        return true;
    }
    if ((mods & WLR_MODIFIER_CTRL) && (mods & WLR_MODIFIER_ALT) &&
        sym >= XKB_KEY_F1 && sym <= XKB_KEY_F12) {
        if (server->session) {
            wlr_session_change_vt(server->session, (unsigned)(sym - XKB_KEY_F1 + 1));
        }
        return true;
    }
    if ((mods & WLR_MODIFIER_CTRL) && (mods & WLR_MODIFIER_ALT) && sym == XKB_KEY_BackSpace) {
        wl_display_terminate(server->wl_display);
        return true;
    }
    if ((mods & WLR_MODIFIER_ALT) && sym == XKB_KEY_F4) {
        WynView *fv = focused_view(server);
        if (fv) view_send_close(fv);
        return true;
    }
    if ((mods & WLR_MODIFIER_ALT) && sym == XKB_KEY_Tab) {
        if (wl_list_length(&server->views) >= 2) {
            WynView *last = wl_container_of(server->views.prev, last, link);
            focus_view(last, view_wlr_surface(last));
        }
        return true;
    }
    if ((mods & WLR_MODIFIER_LOGO) && sym == XKB_KEY_Escape) {
        wl_display_terminate(server->wl_display);
        return true;
    }
    if ((mods & WLR_MODIFIER_CTRL) && sym == XKB_KEY_Escape) {
        launch_taskman(server);
        return true;
    }
    return false;
}

static void handle_keyboard_modifiers(struct wl_listener *listener, void *data) {
    (void)data;
    WynKeyboard *kb = wl_container_of(listener, kb, modifiers);
    wlr_seat_set_keyboard(kb->server->seat, kb->wlr_keyboard);
    wlr_seat_keyboard_notify_modifiers(kb->server->seat, &kb->wlr_keyboard->modifiers);
}

static void handle_keyboard_key(struct wl_listener *listener, void *data) {
    WynKeyboard *kb = wl_container_of(listener, kb, key);
    WynServer *server = kb->server;
    struct wlr_keyboard_key_event *ev = data;
    note_user_activity(server);

    uint32_t keycode = ev->keycode + 8;
    const xkb_keysym_t *syms;
    int nsyms = xkb_state_key_get_syms(kb->wlr_keyboard->xkb_state, keycode, &syms);

    bool handled = false;
    uint32_t mods = wlr_keyboard_get_modifiers(kb->wlr_keyboard);
    if (ev->state == WL_KEYBOARD_KEY_STATE_PRESSED) {
        for (int i = 0; i < nsyms; ++i) {
            if (handle_compositor_keybinding(server, mods, syms[i])) {
                handled = true;
                break;
            }
        }
    }

    if (!handled) {
        wlr_seat_set_keyboard(server->seat, kb->wlr_keyboard);
        wlr_seat_keyboard_notify_key(server->seat, ev->time_msec, ev->keycode, ev->state);
    }
}

static void handle_keyboard_destroy(struct wl_listener *listener, void *data) {
    (void)data;
    WynKeyboard *kb = wl_container_of(listener, kb, destroy);
    wl_list_remove(&kb->modifiers.link);
    wl_list_remove(&kb->key.link);
    wl_list_remove(&kb->destroy.link);
    wl_list_remove(&kb->link);
    free(kb);
}

static void handle_new_input(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, new_input);
    struct wlr_input_device *dev = data;

    if (dev->type == WLR_INPUT_DEVICE_POINTER) {
        wlr_cursor_attach_input_device(server->cursor, dev);
    } else if (dev->type == WLR_INPUT_DEVICE_KEYBOARD) {
        struct wlr_keyboard *wlr_kb = wlr_keyboard_from_input_device(dev);
        WynKeyboard *kb = calloc(1, sizeof(*kb));
        kb->server = server;
        kb->wlr_keyboard = wlr_kb;

        struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
        struct xkb_keymap *keymap = xkb_keymap_new_from_names(ctx, NULL, XKB_KEYMAP_COMPILE_NO_FLAGS);
        wlr_keyboard_set_keymap(wlr_kb, keymap);
        xkb_keymap_unref(keymap);
        xkb_context_unref(ctx);
        wlr_keyboard_set_repeat_info(wlr_kb, 25, 600);

        kb->modifiers.notify = handle_keyboard_modifiers;
        wl_signal_add(&wlr_kb->events.modifiers, &kb->modifiers);
        kb->key.notify = handle_keyboard_key;
        wl_signal_add(&wlr_kb->events.key, &kb->key);
        kb->destroy.notify = handle_keyboard_destroy;
        wl_signal_add(&dev->events.destroy, &kb->destroy);

        wlr_seat_set_keyboard(server->seat, wlr_kb);
        wl_list_insert(&server->keyboards, &kb->link);
    }

    uint32_t caps = WL_SEAT_CAPABILITY_POINTER;
    if (!wl_list_empty(&server->keyboards)) caps |= WL_SEAT_CAPABILITY_KEYBOARD;
    wlr_seat_set_capabilities(server->seat, caps);
}

/* ---- Outputs ---- */
static void maybe_dump_output(struct wlr_output *out, struct wlr_buffer *buf) {
    static int dumped = 0;
    static uint64_t start_ms = 0;
    const char *path = getenv("WYN_DUMP_COMPOSITOR");
    if (!path || !path[0] || dumped || !buf) return;

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    uint64_t now_ms = (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
    if (start_ms == 0) start_ms = now_ms;
    const char *delay_env = getenv("WYN_DUMP_DELAY_MS");
    uint64_t delay_ms = delay_env ? (uint64_t)strtoul(delay_env, NULL, 10) : 800;
    if (now_ms - start_ms < delay_ms) return;

    void *data = NULL;
    uint32_t fmt = 0;
    size_t stride = 0;
    if (!wlr_buffer_begin_data_ptr_access(buf, WLR_BUFFER_DATA_PTR_ACCESS_READ, &data, &fmt, &stride)) {
        return;
    }
    if (fmt == DRM_FORMAT_XRGB8888 || fmt == DRM_FORMAT_ARGB8888 ||
        fmt == DRM_FORMAT_XBGR8888 || fmt == DRM_FORMAT_ABGR8888) {
        cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, out->width, out->height);
        cairo_surface_flush(s);
        uint8_t *dst = cairo_image_surface_get_data(s);
        int dst_stride = cairo_image_surface_get_stride(s);
        int swap_rb = (fmt == DRM_FORMAT_XBGR8888 || fmt == DRM_FORMAT_ABGR8888);
        for (int y = 0; y < out->height; ++y) {
            const uint32_t *sr = (const uint32_t *)((const uint8_t *)data + (size_t)y * stride);
            uint32_t *dr = (uint32_t *)(dst + (size_t)y * (size_t)dst_stride);
            for (int x = 0; x < out->width; ++x) {
                uint32_t p = sr[x];
                if (swap_rb) {
                    uint32_t r = p & 0xFFU;
                    uint32_t g = (p >> 8) & 0xFFU;
                    uint32_t b = (p >> 16) & 0xFFU;
                    dr[x] = 0xFF000000U | (r << 16) | (g << 8) | b;
                } else {
                    dr[x] = 0xFF000000U | (p & 0x00FFFFFFU);
                }
            }
        }
        cairo_surface_mark_dirty(s);
        cairo_surface_write_to_png(s, path);
        cairo_surface_destroy(s);
        dumped = 1;
        wlr_log(WLR_INFO, "Dumped compositor output %dx%d to %s", out->width, out->height, path);
    }
    wlr_buffer_end_data_ptr_access(buf);
}

static int handle_output_retry(void *data) {
    WynOutput *wo = data;
    if (!wo) return 0;
    wo->retry_pending = 0;
    if (wo->wlr_output && wo->wlr_output->enabled) {
        wlr_output_schedule_frame(wo->wlr_output);
    }
    return 0;
}

static void handle_output_frame(struct wl_listener *listener, void *data) {
    (void)data;
    WynOutput *wo = wl_container_of(listener, wo, frame);
    if (!wo->wlr_output->enabled || wo->retry_pending) return;

    bool committed = false;
    if (!wlr_scene_output_needs_frame(wo->scene_output)) {
        committed = true;
    } else if (getenv("WYN_DUMP_COMPOSITOR")) {
        struct wlr_output_state state;
        wlr_output_state_init(&state);
        if (wlr_scene_output_build_state(wo->scene_output, &state, NULL)) {
            if (state.committed & WLR_OUTPUT_STATE_BUFFER) {
                maybe_dump_output(wo->wlr_output, state.buffer);
            }
            committed = wlr_output_commit_state(wo->wlr_output, &state);
        }
        wlr_output_state_finish(&state);
    } else {
        committed = wlr_scene_output_commit(wo->scene_output, NULL);
    }

    if (committed) {
        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        wlr_scene_output_send_frame_done(wo->scene_output, &now);
    } else if (wo->retry_timer) {
        /* Back off when the swapchain is temporarily full (e.g. nested Wayland)
         * and ignore further frame events until the timer fires. */
        wo->retry_pending = 1;
        wl_event_source_timer_update(wo->retry_timer, 33);
    }
}

static void handle_output_request_state(struct wl_listener *listener, void *data) {
    WynOutput *wo = wl_container_of(listener, wo, request_state);
    const struct wlr_output_event_request_state *ev = data;
    if (!ev->state || ev->state->committed == 0) return;
    wlr_output_commit_state(wo->wlr_output, ev->state);
    update_bg_rect(wo->server);
    wyn_desktop_apply(wo->server);
    wyn_arrange_icons(wo->server);
}

static void handle_output_destroy(struct wl_listener *listener, void *data) {
    (void)data;
    WynOutput *wo = wl_container_of(listener, wo, destroy);
    if (wo->bg_wallpaper) {
        wlr_scene_node_destroy(&wo->bg_wallpaper->node);
        wo->bg_wallpaper = NULL;
    }
    if (wo->retry_timer) {
        wl_event_source_remove(wo->retry_timer);
        wo->retry_timer = NULL;
    }
    wl_list_remove(&wo->frame.link);
    wl_list_remove(&wo->request_state.link);
    wl_list_remove(&wo->destroy.link);
    wl_list_remove(&wo->link);
    free(wo);
}

static void handle_new_output(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, new_output);
    struct wlr_output *wlr_output = data;

    wlr_output_init_render(wlr_output, server->allocator, server->renderer);
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    struct wlr_output_mode *mode = wlr_output_preferred_mode(wlr_output);
    if (mode) {
        wlr_output_state_set_mode(&state, mode);
    }
    wlr_output_commit_state(wlr_output, &state);
    wlr_output_state_finish(&state);

    WynOutput *wo = calloc(1, sizeof(*wo));
    wo->server = server;
    wo->wlr_output = wlr_output;
    wo->retry_timer = wl_event_loop_add_timer(
        wl_display_get_event_loop(server->wl_display), handle_output_retry, wo);
    wo->frame.notify = handle_output_frame;
    wl_signal_add(&wlr_output->events.frame, &wo->frame);
    wo->request_state.notify = handle_output_request_state;
    wl_signal_add(&wlr_output->events.request_state, &wo->request_state);
    wo->destroy.notify = handle_output_destroy;
    wl_signal_add(&wlr_output->events.destroy, &wo->destroy);

    wl_list_insert(&server->outputs, &wo->link);
    struct wlr_output_layout_output *lo = wlr_output_layout_add_auto(server->output_layout, wlr_output);
    wo->scene_output = wlr_scene_output_create(server->scene, wlr_output);
    wlr_scene_output_layout_add_output(server->scene_layout, lo, wo->scene_output);

    update_bg_rect(server);
    wyn_desktop_apply(server);
}

/* ---- XDG Shell & Server-Side Decorations ---- */
static void place_new_view(WynView *view) {
    static int cascade = 0;
    struct wlr_box box;
    wyn_get_primary_output_box(view->server, &box);
    int slot = cascade++;
    int x = box.x + 24 + (slot % 3) * 320;
    int y = box.y + 24 + (slot % 3) * 36;
    if (x + view->content_w > box.x + box.width) x = box.x + 24;
    if (y + view->content_h > box.y + box.height) y = box.y + 24;
    view_move(view, x, y);
}

static void xdg_map(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, map);
    view->mapped = true;
    struct wlr_box geo = view->xdg_toplevel->base->geometry;
    view->content_w = geo.width > 0 ? geo.width : 400;
    view->content_h = geo.height > 0 ? geo.height : 300;
    if (view->xdg_toplevel->title) {
        snprintf(view->title, sizeof(view->title), "%s", view->xdg_toplevel->title);
    }
    place_new_view(view);
    wl_list_insert(&view->server->views, &view->link);
    /* Wayland clients that never bind xdg-decoration (e.g. GTK4/libadwaita) draw CSD;
     * avoid doubling their titlebar with a redundant Win3.1 SSD frame. */
    if (!view->xwayland_surface && !view->xdg_deco) {
        wyn_deco_set_enabled(view, false);
    } else {
        wyn_deco_update(view);
    }
    focus_view(view, view->xdg_toplevel->base->surface);
}

static void xdg_unmap(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, unmap);
    WynServer *server = view->server;
    if (server->last_sysmenu_view == view) server->last_sysmenu_view = NULL;
    view->mapped = false;
    view->minimized = false;
    wl_list_remove(&view->link);
    wl_list_init(&view->link);
    wyn_arrange_icons(server);
}

static void xdg_commit(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, commit);
    if (view->xdg_toplevel->base->initial_commit) {
        wlr_xdg_toplevel_set_size(view->xdg_toplevel, 0, 0);
        if (view->xdg_deco) {
            wlr_xdg_toplevel_decoration_v1_set_mode(
                view->xdg_deco, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        }
        return;
    }
    if (!view->mapped) return;
    struct wlr_box geo = view->xdg_toplevel->base->geometry;
    if (geo.width > 0 && geo.height > 0 &&
        (geo.width != view->content_w || geo.height != view->content_h)) {
        WynServer *server = view->server;
        if (server->cursor_mode == WYN_CURSOR_RESIZE && server->grabbed_view == view) {
            int nx = (server->resize_edges & WLR_EDGE_LEFT)
                   ? (server->resize_right - geo.width) : view->x;
            int ny = (server->resize_edges & WLR_EDGE_TOP)
                   ? (server->resize_bottom - geo.height) : view->y;
            if (nx != view->x || ny != view->y) {
                view_move(view, nx, ny);
            }
        }
        view->content_w = geo.width;
        view->content_h = geo.height;
        wyn_deco_update(view);
    }
}

static void xdg_set_title(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, set_title);
    snprintf(view->title, sizeof(view->title), "%s",
             view->xdg_toplevel->title ? view->xdg_toplevel->title : "");
    wyn_deco_update(view);
    if (view->minimized) wyn_render_minimized_icon(view);
}

static void xdg_request_move(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, request_move);
    begin_interactive(view, WYN_CURSOR_MOVE, WLR_EDGE_NONE);
}

static void xdg_request_resize(struct wl_listener *listener, void *data) {
    WynView *view = wl_container_of(listener, view, request_resize);
    struct wlr_xdg_toplevel_resize_event *ev = data;
    begin_interactive(view, WYN_CURSOR_RESIZE, ev->edges);
}

static void xdg_request_maximize(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, request_maximize);
    if (!view->xdg_toplevel || !view->xdg_toplevel->base->initialized) return;
    view_toggle_maximize(view);
    wlr_xdg_surface_schedule_configure(view->xdg_toplevel->base);
}

static void xdg_request_minimize(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, request_minimize);
    view_toggle_minimize(view);
}

static void xdg_destroy(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, destroy);
    wl_list_remove(&view->map.link);
    wl_list_remove(&view->unmap.link);
    wl_list_remove(&view->commit.link);
    wl_list_remove(&view->destroy.link);
    wl_list_remove(&view->request_move.link);
    wl_list_remove(&view->request_resize.link);
    wl_list_remove(&view->request_maximize.link);
    wl_list_remove(&view->request_minimize.link);
    wl_list_remove(&view->set_title.link);
    if (!wl_list_empty(&view->link)) wl_list_remove(&view->link);
    if (view->xdg_deco) {
        wl_list_remove(&view->deco_request_mode.link);
        wl_list_remove(&view->deco_destroy.link);
        view->xdg_deco = NULL;
    }
    wyn_deco_destroy(view);
    free(view);
}

static void handle_new_xdg_toplevel(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, new_xdg_toplevel);
    struct wlr_xdg_toplevel *toplevel = data;

    WynView *view = calloc(1, sizeof(*view));
    view->id = ++server->next_view_id;
    view->server = server;
    view->kind = WYN_VIEW_XDG;
    view->xdg_toplevel = toplevel;
    wl_list_init(&view->link);

    view->scene_tree = wlr_scene_tree_create(server->view_layer);
    view->content_tree = wlr_scene_xdg_surface_create(view->scene_tree, toplevel->base);
    toplevel->base->data = view->content_tree;
    toplevel->base->surface->data = view;
    wyn_deco_create(view);

    view->map.notify = xdg_map;
    wl_signal_add(&toplevel->base->surface->events.map, &view->map);
    view->unmap.notify = xdg_unmap;
    wl_signal_add(&toplevel->base->surface->events.unmap, &view->unmap);
    view->commit.notify = xdg_commit;
    wl_signal_add(&toplevel->base->surface->events.commit, &view->commit);
    view->destroy.notify = xdg_destroy;
    wl_signal_add(&toplevel->events.destroy, &view->destroy);
    view->request_move.notify = xdg_request_move;
    wl_signal_add(&toplevel->events.request_move, &view->request_move);
    view->request_resize.notify = xdg_request_resize;
    wl_signal_add(&toplevel->events.request_resize, &view->request_resize);
    view->request_maximize.notify = xdg_request_maximize;
    wl_signal_add(&toplevel->events.request_maximize, &view->request_maximize);
    view->request_minimize.notify = xdg_request_minimize;
    wl_signal_add(&toplevel->events.request_minimize, &view->request_minimize);
    view->set_title.notify = xdg_set_title;
    wl_signal_add(&toplevel->events.set_title, &view->set_title);
}

static void handle_new_xdg_popup(struct wl_listener *listener, void *data) {
    (void)listener;
    struct wlr_xdg_popup *popup = data;
    struct wlr_xdg_surface *parent = wlr_xdg_surface_try_from_wlr_surface(popup->parent);
    if (parent && parent->data) {
        popup->base->data = wlr_scene_xdg_surface_create(parent->data, popup->base);
    }
}

static void handle_deco_request_mode(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, deco_request_mode);
    if (view->xdg_deco && view->xdg_toplevel && view->xdg_toplevel->base->initialized) {
        wlr_xdg_toplevel_decoration_v1_set_mode(
            view->xdg_deco, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
}

static void handle_deco_destroy(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, deco_destroy);
    wl_list_remove(&view->deco_request_mode.link);
    wl_list_remove(&view->deco_destroy.link);
    view->xdg_deco = NULL;
}

static void handle_new_decoration(struct wl_listener *listener, void *data) {
    (void)listener;
    struct wlr_xdg_toplevel_decoration_v1 *deco = data;
    WynView *view = deco->toplevel->base->surface->data;
    if (!view) {
        if (deco->toplevel->base->initialized) {
            wlr_xdg_toplevel_decoration_v1_set_mode(
                deco, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
        }
        return;
    }
    view->xdg_deco = deco;
    view->deco_request_mode.notify = handle_deco_request_mode;
    wl_signal_add(&deco->events.request_mode, &view->deco_request_mode);
    view->deco_destroy.notify = handle_deco_destroy;
    wl_signal_add(&deco->events.destroy, &view->deco_destroy);
    if (deco->toplevel->base->initialized) {
        wlr_xdg_toplevel_decoration_v1_set_mode(
            deco, WLR_XDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE);
    }
    if (view->mapped) {
        wyn_deco_set_enabled(view, true);
    }
}

/* ---- XWayland ---- */
static void xw_map(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, map);
    struct wlr_xwayland_surface *xs = view->xwayland_surface;
    view->mapped = true;
    view->content_w = xs->width > 0 ? xs->width : 300;
    view->content_h = xs->height > 0 ? xs->height : 200;
    if (xs->title) snprintf(view->title, sizeof(view->title), "%s", xs->title);
    if (!xs->override_redirect) {
        place_new_view(view);
        wyn_deco_update(view);
    } else {
        view->decorated = false;
        wlr_scene_node_set_position(&view->content_tree->node, 0, 0);
        view_move(view, xs->x, xs->y);
    }
    wl_list_insert(&view->server->views, &view->link);
    focus_view(view, xs->surface);
}

static void xw_unmap(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, unmap);
    WynServer *server = view->server;
    if (server->last_sysmenu_view == view) server->last_sysmenu_view = NULL;
    view->mapped = false;
    view->minimized = false;
    wl_list_remove(&view->link);
    wl_list_init(&view->link);
    wyn_arrange_icons(server);
}

static void xw_associate(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, associate);
    struct wlr_xwayland_surface *xs = view->xwayland_surface;
    view->content_tree = wlr_scene_subsurface_tree_create(view->scene_tree, xs->surface);
    if (!xs->override_redirect) {
        wyn_deco_create(view);
    }
    view->map.notify = xw_map;
    wl_signal_add(&xs->surface->events.map, &view->map);
    view->unmap.notify = xw_unmap;
    wl_signal_add(&xs->surface->events.unmap, &view->unmap);
}

static void xw_dissociate(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, dissociate);
    wl_list_remove(&view->map.link);
    wl_list_remove(&view->unmap.link);
    if (view->content_tree) {
        wlr_scene_node_destroy(&view->content_tree->node);
        view->content_tree = NULL;
    }
    wyn_deco_destroy(view);
}

static void xw_set_title(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, set_title);
    snprintf(view->title, sizeof(view->title), "%s",
             view->xwayland_surface->title ? view->xwayland_surface->title : "");
    wyn_deco_update(view);
    if (view->minimized) wyn_render_minimized_icon(view);
}

static void xw_request_configure(struct wl_listener *listener, void *data) {
    WynView *view = wl_container_of(listener, view, request_configure);
    struct wlr_xwayland_surface_configure_event *ev = data;
    wlr_xwayland_surface_configure(view->xwayland_surface, ev->x, ev->y, ev->width, ev->height);
    if (view->mapped) {
        view->content_w = ev->width;
        view->content_h = ev->height;
        wyn_deco_update(view);
    }
}

static void xw_destroy(struct wl_listener *listener, void *data) {
    (void)data;
    WynView *view = wl_container_of(listener, view, destroy);
    wl_list_remove(&view->associate.link);
    wl_list_remove(&view->dissociate.link);
    wl_list_remove(&view->request_configure.link);
    wl_list_remove(&view->set_title.link);
    wl_list_remove(&view->destroy.link);
    if (!wl_list_empty(&view->link)) wl_list_remove(&view->link);
    if (view->scene_tree) wlr_scene_node_destroy(&view->scene_tree->node);
    free(view);
}

static void handle_new_xwayland_surface(struct wl_listener *listener, void *data) {
    WynServer *server = wl_container_of(listener, server, new_xwayland_surface);
    struct wlr_xwayland_surface *xs = data;

    WynView *view = calloc(1, sizeof(*view));
    view->id = ++server->next_view_id;
    view->server = server;
    view->kind = WYN_VIEW_XWAYLAND;
    view->xwayland_surface = xs;
    wl_list_init(&view->link);
    view->scene_tree = wlr_scene_tree_create(server->view_layer);

    view->associate.notify = xw_associate;
    wl_signal_add(&xs->events.associate, &view->associate);
    view->dissociate.notify = xw_dissociate;
    wl_signal_add(&xs->events.dissociate, &view->dissociate);
    view->request_configure.notify = xw_request_configure;
    wl_signal_add(&xs->events.request_configure, &view->request_configure);
    view->set_title.notify = xw_set_title;
    wl_signal_add(&xs->events.set_title, &view->set_title);
    view->destroy.notify = xw_destroy;
    wl_signal_add(&xs->events.destroy, &view->destroy);
}

static void handle_xwayland_ready(struct wl_listener *listener, void *data) {
    (void)data;
    WynServer *server = wl_container_of(listener, server, xwayland_ready);
    wlr_xwayland_set_seat(server->xwayland, server->seat);
}

static void load_wallpaper_config(WynServer *server) {
    server->wallpaper_tile = true;
    const char *env_wp = getenv("WYN_WALLPAPER");
    if (env_wp && env_wp[0]) {
        server->wallpaper_env_override = true;
        snprintf(server->wallpaper_path, sizeof(server->wallpaper_path), "%s", env_wp);
    }
    wyn_desktop_load(server);
}

int main(int argc, char **argv) {
    const char *startup_cmd = NULL;
    int opt;
    while ((opt = getopt(argc, argv, "s:h")) != -1) {
        switch (opt) {
            case 's':
                startup_cmd = optarg;
                break;
            case 'h':
            default:
                fprintf(stderr, "Usage: %s [-s startup_command]\n", argv[0]);
                return (opt == 'h') ? 0 : 1;
        }
    }

    wlr_log_init(WLR_INFO, NULL);

    WynServer server;
    memset(&server, 0, sizeof(server));
    wl_list_init(&server.views);
    wl_list_init(&server.outputs);
    wl_list_init(&server.keyboards);
    server.ipc_fd = -1;
    {
        char exe_copy[512];
        ssize_t len = readlink("/proc/self/exe", exe_copy, sizeof(exe_copy) - 1);
        if (len > 0) {
            exe_copy[len] = '\0';
            snprintf(server.self_dir, sizeof(server.self_dir), "%s", dirname(exe_copy));
        }
    }
    load_wallpaper_config(&server);

    server.wl_display = wl_display_create();
    server.backend = wlr_backend_autocreate(wl_display_get_event_loop(server.wl_display), &server.session);
    if (!server.backend) {
        fprintf(stderr, "[wynland] failed to create wlroots backend\n");
        return 1;
    }

    server.renderer = wlr_renderer_autocreate(server.backend);
    wlr_renderer_init_wl_display(server.renderer, server.wl_display);
    server.allocator = wlr_allocator_autocreate(server.backend, server.renderer);

    server.compositor = wlr_compositor_create(server.wl_display, 5, server.renderer);
    wlr_subcompositor_create(server.wl_display);
    wlr_data_device_manager_create(server.wl_display);

    server.output_layout = wlr_output_layout_create(server.wl_display);
    server.scene = wlr_scene_create();
    server.scene_layout = wlr_scene_attach_output_layout(server.scene, server.output_layout);

    /* Classic Windows 3.1 desktop background (loaded from win.ini [colors]) + optional BMP wallpaper + icon bar. */
    wyn_colors_init(&server);
    server.bg_layer = wlr_scene_tree_create(&server.scene->tree);
    server.icon_layer = wlr_scene_tree_create(&server.scene->tree);
    server.view_layer = wlr_scene_tree_create(&server.scene->tree);
    const float bg_rgba[4] = {
        ((server.colors.bg >> 16) & 0xFFU) / 255.0f,
        ((server.colors.bg >> 8) & 0xFFU) / 255.0f,
        (server.colors.bg & 0xFFU) / 255.0f,
        1.0f,
    };
    server.bg_rect = wlr_scene_rect_create(server.bg_layer, 1920, 1080, bg_rgba);

    server.new_output.notify = handle_new_output;
    wl_signal_add(&server.backend->events.new_output, &server.new_output);

    server.xdg_shell = wlr_xdg_shell_create(server.wl_display, 3);
    server.new_xdg_toplevel.notify = handle_new_xdg_toplevel;
    wl_signal_add(&server.xdg_shell->events.new_toplevel, &server.new_xdg_toplevel);
    server.new_xdg_popup.notify = handle_new_xdg_popup;
    wl_signal_add(&server.xdg_shell->events.new_popup, &server.new_xdg_popup);

    server.deco_mgr = wlr_xdg_decoration_manager_v1_create(server.wl_display);
    server.new_decoration.notify = handle_new_decoration;
    wl_signal_add(&server.deco_mgr->events.new_toplevel_decoration, &server.new_decoration);

    server.cursor = wlr_cursor_create();
    wlr_cursor_attach_output_layout(server.cursor, server.output_layout);
    server.cursor_mgr = wlr_xcursor_manager_create(NULL, 24);
    server.cursor_motion.notify = handle_cursor_motion;
    wl_signal_add(&server.cursor->events.motion, &server.cursor_motion);
    server.cursor_motion_absolute.notify = handle_cursor_motion_absolute;
    wl_signal_add(&server.cursor->events.motion_absolute, &server.cursor_motion_absolute);
    server.cursor_button.notify = handle_cursor_button;
    wl_signal_add(&server.cursor->events.button, &server.cursor_button);
    server.cursor_axis.notify = handle_cursor_axis;
    wl_signal_add(&server.cursor->events.axis, &server.cursor_axis);
    server.cursor_frame.notify = handle_cursor_frame;
    wl_signal_add(&server.cursor->events.frame, &server.cursor_frame);

    server.seat = wlr_seat_create(server.wl_display, "seat0");
    server.request_cursor.notify = handle_request_cursor;
    wl_signal_add(&server.seat->events.request_set_cursor, &server.request_cursor);
    server.request_set_selection.notify = handle_request_set_selection;
    wl_signal_add(&server.seat->events.request_set_selection, &server.request_set_selection);

    server.new_input.notify = handle_new_input;
    wl_signal_add(&server.backend->events.new_input, &server.new_input);

    server.xwayland = wlr_xwayland_create(server.wl_display, server.compositor, true);
    if (server.xwayland) {
        server.new_xwayland_surface.notify = handle_new_xwayland_surface;
        wl_signal_add(&server.xwayland->events.new_surface, &server.new_xwayland_surface);
        server.xwayland_ready.notify = handle_xwayland_ready;
        wl_signal_add(&server.xwayland->events.ready, &server.xwayland_ready);
        setenv("DISPLAY", server.xwayland->display_name, 1);
    }

    const char *socket = wl_display_add_socket_auto(server.wl_display);
    if (!socket) {
        fprintf(stderr, "[wynland] failed to open Wayland socket\n");
        wlr_backend_destroy(server.backend);
        return 1;
    }

    if (!wlr_backend_start(server.backend)) {
        fprintf(stderr, "[wynland] failed to start wlroots backend\n");
        wlr_backend_destroy(server.backend);
        return 1;
    }

    setenv("WAYLAND_DISPLAY", socket, 1);
    wyn_ipc_init(&server);
    wyn_screensaver_load(&server);
    note_user_activity(&server);
    server.idle_timer = wl_event_loop_add_timer(
        wl_display_get_event_loop(server.wl_display), idle_timer_cb, &server);
    if (server.idle_timer) wl_event_source_timer_update(server.idle_timer, 1000);
    wlr_log(WLR_INFO, "Wynland compositor running on WAYLAND_DISPLAY=%s", socket);
    {
        WynOutput *po = get_primary_output(&server);
        struct wlr_box pbox;
        wyn_get_primary_output_box(&server, &pbox);
        wlr_log(WLR_INFO, "Primary output: %s (%dx%d at %d,%d)",
                (po && po->wlr_output && po->wlr_output->name) ? po->wlr_output->name : "none",
                pbox.width, pbox.height, pbox.x, pbox.y);
        wlr_cursor_warp(server.cursor, NULL,
                        pbox.x + pbox.width / 2.0, pbox.y + pbox.height / 2.0);
    }

    if (startup_cmd && startup_cmd[0]) {
        wlr_log(WLR_INFO, "Launching startup command: %s", startup_cmd);
        if (fork() == 0) {
            execl("/bin/sh", "/bin/sh", "-c", startup_cmd, (char *)NULL);
            _exit(127);
        }
    }

    wl_display_run(server.wl_display);

    if (server.idle_timer) {
        wl_event_source_remove(server.idle_timer);
        server.idle_timer = NULL;
    }
    wyn_ipc_destroy(&server);
    if (server.xwayland) {
        wl_list_remove(&server.new_xwayland_surface.link);
        wl_list_remove(&server.xwayland_ready.link);
        wlr_xwayland_destroy(server.xwayland);
        server.xwayland = NULL;
    }
    wl_display_destroy_clients(server.wl_display);
    wl_list_remove(&server.new_xdg_toplevel.link);
    wl_list_remove(&server.new_xdg_popup.link);
    wl_list_remove(&server.new_decoration.link);
    wl_list_remove(&server.new_output.link);
    wl_list_remove(&server.new_input.link);
    wl_list_remove(&server.cursor_motion.link);
    wl_list_remove(&server.cursor_motion_absolute.link);
    wl_list_remove(&server.cursor_button.link);
    wl_list_remove(&server.cursor_axis.link);
    wl_list_remove(&server.cursor_frame.link);
    wl_list_remove(&server.request_cursor.link);
    wl_list_remove(&server.request_set_selection.link);
    wlr_scene_node_destroy(&server.scene->tree.node);
    wlr_xcursor_manager_destroy(server.cursor_mgr);
    wlr_cursor_destroy(server.cursor);
    wlr_allocator_destroy(server.allocator);
    wlr_renderer_destroy(server.renderer);
    wlr_backend_destroy(server.backend);
    wl_display_destroy(server.wl_display);
    return 0;
}
