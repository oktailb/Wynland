#define _POSIX_C_SOURCE 200809L

#include <cairo.h>
#include <drm_fourcc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <wlr/interfaces/wlr_buffer.h>

#include "wyn_compositor.h"

/* Cairo image surface wrapped as a wlr_buffer for wlr_scene_buffer nodes. */
typedef struct WynCairoBuffer {
    struct wlr_buffer base;
    cairo_surface_t  *surface;
    uint32_t         *data;
    size_t            stride;
} WynCairoBuffer;

static void cairo_buf_destroy(struct wlr_buffer *wlr_buf) {
    WynCairoBuffer *buf = wl_container_of(wlr_buf, buf, base);
    if (buf->surface) {
        cairo_surface_destroy(buf->surface);
    }
    free(buf);
}

static bool cairo_buf_begin_data_ptr_access(struct wlr_buffer *wlr_buf, uint32_t flags,
                                            void **data, uint32_t *format, size_t *stride) {
    WynCairoBuffer *buf = wl_container_of(wlr_buf, buf, base);
    if (flags & WLR_BUFFER_DATA_PTR_ACCESS_WRITE) {
        return false;
    }
    cairo_surface_flush(buf->surface);
    *data = buf->data;
    *format = DRM_FORMAT_ARGB8888;
    *stride = buf->stride;
    return true;
}

static void cairo_buf_end_data_ptr_access(struct wlr_buffer *wlr_buf) {
    (void)wlr_buf;
}

static const struct wlr_buffer_impl cairo_buf_impl = {
    .destroy = cairo_buf_destroy,
    .begin_data_ptr_access = cairo_buf_begin_data_ptr_access,
    .end_data_ptr_access = cairo_buf_end_data_ptr_access,
};

static struct wlr_buffer *create_cairo_buffer(int width, int height, cairo_t **out_cr) {
    if (width < 1) width = 1;
    if (height < 1) height = 1;

    WynCairoBuffer *buf = calloc(1, sizeof(*buf));
    if (!buf) return NULL;
    buf->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    if (cairo_surface_status(buf->surface) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(buf->surface);
        free(buf);
        return NULL;
    }
    buf->data = (uint32_t *)cairo_image_surface_get_data(buf->surface);
    buf->stride = (size_t)cairo_image_surface_get_stride(buf->surface);
    wlr_buffer_init(&buf->base, &cairo_buf_impl, width, height);

    cairo_t *cr = cairo_create(buf->surface);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    *out_cr = cr;
    return &buf->base;
}

static void set_hex_rgb(cairo_t *cr, uint32_t rgb) {
    cairo_set_source_rgb(cr,
                         ((rgb >> 16) & 0xFFU) / 255.0,
                         ((rgb >> 8) & 0xFFU) / 255.0,
                         (rgb & 0xFFU) / 255.0);
}

static uint32_t parse_rgb_triple(const char *s, uint32_t fallback) {
    int r = 0, g = 0, b = 0;
    if (sscanf(s, "%d %d %d", &r, &g, &b) == 3 || sscanf(s, "%d,%d,%d", &r, &g, &b) == 3) {
        if (r < 0) r = 0;
        if (r > 255) r = 255;
        if (g < 0) g = 0;
        if (g > 255) g = 255;
        if (b < 0) b = 0;
        if (b > 255) b = 255;
        return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
    return fallback;
}

bool wyn_colors_set_by_name(WynServer *server, const char *name, uint32_t rgb) {
    if (!server || !name) return false;
    WynColors *c = &server->colors;
    if (strcasecmp(name, "Background") == 0)             c->bg = rgb;
    else if (strcasecmp(name, "ActiveTitle") == 0)       c->active_title = rgb;
    else if (strcasecmp(name, "InactiveTitle") == 0)     c->inactive_title = rgb;
    else if (strcasecmp(name, "TitleText") == 0)         c->title_text = rgb;
    else if (strcasecmp(name, "InactiveTitleText") == 0) c->inactive_title_text = rgb;
    else if (strcasecmp(name, "ActiveBorder") == 0)      c->active_border = rgb;
    else if (strcasecmp(name, "InactiveBorder") == 0)    c->inactive_border = rgb;
    else if (strcasecmp(name, "WindowFrame") == 0)       c->window_frame = rgb;
    else if (strcasecmp(name, "ButtonFace") == 0)        c->btn_face = rgb;
    else if (strcasecmp(name, "ButtonShadow") == 0)      c->btn_shadow = rgb;
    else if (strcasecmp(name, "ButtonHilight") == 0)     c->btn_hilight = rgb;
    else if (strcasecmp(name, "ButtonText") == 0)        c->btn_text = rgb;
    else if (strcasecmp(name, "Window") == 0)            c->window = rgb;
    else if (strcasecmp(name, "WindowText") == 0)        c->window_text = rgb;
    else return false;
    return true;
}

static bool get_win_ini_path(char *out, size_t out_sz) {
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) {
        snprintf(out, out_sz, "%s/wynland/win.ini", xdg);
        return true;
    }
    if (home && home[0]) {
        snprintf(out, out_sz, "%s/.config/wynland/win.ini", home);
        return true;
    }
    return false;
}

static bool parse_pattern_bits(const char *s, uint8_t out[8]) {
    if (!s) return false;
    int vals[8] = {0};
    int count = 0;
    const char *p = s;
    while (*p && count < 8) {
        while (*p && (*p < '0' || *p > '9')) p++;
        if (!*p) break;
        int v = 0;
        while (*p >= '0' && *p <= '9') {
            v = v * 10 + (*p - '0');
            p++;
        }
        vals[count++] = v & 0xFF;
    }
    if (count == 0) return false;
    for (int i = 0; i < 8; ++i) out[i] = (uint8_t)vals[i];
    return true;
}

void wyn_colors_init(WynServer *server) {
    if (!server) return;
    WynColors *c = &server->colors;
    c->bg                  = 0x008080U;
    c->active_title        = 0x000080U;
    c->inactive_title      = 0xFFFFFFU;
    c->title_text          = 0xFFFFFFU;
    c->inactive_title_text = 0x000000U;
    c->active_border       = 0xC0C0C0U;
    c->inactive_border     = 0xC0C0C0U;
    c->window_frame        = 0x000000U;
    c->btn_face            = 0xC0C0C0U;
    c->btn_shadow          = 0x808080U;
    c->btn_hilight         = 0xFFFFFFU;
    c->btn_text            = 0x000000U;
    c->window              = 0xFFFFFFU;
    c->window_text         = 0x000000U;

    char path[512];
    if (!get_win_ini_path(path, sizeof(path))) return;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[512];
    bool in_colors = false;
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (line[0] == '[') {
            char *end = strchr(line + 1, ']');
            if (end) {
                *end = '\0';
                in_colors = (strcasecmp(line + 1, "colors") == 0);
            }
            continue;
        }
        if (!in_colors || line[0] == ';' || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq++ = '\0';
        wyn_colors_set_by_name(server, line, parse_rgb_triple(eq, 0));
    }
    fclose(fp);
}

void wyn_desktop_load(WynServer *server) {
    if (!server) return;
    if (!server->wallpaper_env_override) {
        server->wallpaper_path[0] = '\0';
        server->wallpaper_tile = true;
    }
    server->has_pattern = false;
    memset(server->pattern_bits, 0, sizeof(server->pattern_bits));

    char path[512];
    if (!get_win_ini_path(path, sizeof(path))) return;
    FILE *fp = fopen(path, "r");
    if (!fp) return;
    char line[512];
    bool in_desktop = false;
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (line[0] == '[') {
            char *end = strchr(line + 1, ']');
            if (end) {
                *end = '\0';
                in_desktop = (strcasecmp(line + 1, "Desktop") == 0);
            }
            continue;
        }
        if (!in_desktop || line[0] == ';' || line[0] == '#') continue;
        if (!server->wallpaper_env_override && strncasecmp(line, "Wallpaper=", 10) == 0) {
            snprintf(server->wallpaper_path, sizeof(server->wallpaper_path), "%s", line + 10);
        } else if (strncasecmp(line, "TileWallpaper=", 14) == 0) {
            server->wallpaper_tile = (atoi(line + 14) != 0);
        } else if (strncasecmp(line, "Pattern=", 8) == 0) {
            const char *val = line + 8;
            if (val[0] && strcasecmp(val, "(none)") != 0 && strcasecmp(val, "none") != 0) {
                server->has_pattern = parse_pattern_bits(val, server->pattern_bits);
            }
        }
    }
    fclose(fp);
}

void wyn_screensaver_load(WynServer *server) {
    if (!server) return;
    server->ss_active = false;
    server->ss_timeout_sec = 300;
    server->ss_exe[0] = '\0';

    char win_path[512];
    if (get_win_ini_path(win_path, sizeof(win_path))) {
        FILE *fp = fopen(win_path, "r");
        if (fp) {
            char line[512];
            bool in_win = false;
            while (fgets(line, sizeof(line), fp)) {
                size_t len = strlen(line);
                while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
                if (line[0] == '[') {
                    char *end = strchr(line + 1, ']');
                    if (end) {
                        *end = '\0';
                        in_win = (strcasecmp(line + 1, "windows") == 0);
                    }
                    continue;
                }
                if (!in_win || line[0] == ';' || line[0] == '#') continue;
                if (strncasecmp(line, "ScreenSaveActive=", 17) == 0) {
                    server->ss_active = (atoi(line + 17) != 0);
                } else if (strncasecmp(line, "ScreenSaveTimeOut=", 18) == 0) {
                    int t = atoi(line + 18);
                    if (t > 0) server->ss_timeout_sec = t;
                }
            }
            fclose(fp);
        }
        char *slash = strrchr(win_path, '/');
        if (slash) {
            *slash = '\0';
            char sys_path[540];
            snprintf(sys_path, sizeof(sys_path), "%s/system.ini", win_path);
            FILE *sfp = fopen(sys_path, "r");
            if (sfp) {
                char line[512];
                bool in_boot = false;
                while (fgets(line, sizeof(line), sfp)) {
                    size_t len = strlen(line);
                    while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
                    if (line[0] == '[') {
                        char *end = strchr(line + 1, ']');
                        if (end) {
                            *end = '\0';
                            in_boot = (strcasecmp(line + 1, "boot") == 0);
                        }
                        continue;
                    }
                    if (!in_boot || line[0] == ';' || line[0] == '#') continue;
                    if (strncasecmp(line, "SCRNSAVE.EXE=", 13) == 0) {
                        const char *v = line + 13;
                        if (v[0] && strcasecmp(v, "(None)") != 0 && strcasecmp(v, "none") != 0) {
                            snprintf(server->ss_exe, sizeof(server->ss_exe), "%s", v);
                        }
                    }
                }
                fclose(sfp);
            }
        }
    }
}

static void render_desktop_pattern_into(cairo_t *cr, const WynServer *server, int out_w, int out_h) {
    cairo_surface_t *pat_s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 8, 8);
    if (cairo_surface_status(pat_s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(pat_s);
        return;
    }
    uint32_t bg = 0xFF000000U | (server->colors.bg & 0x00FFFFFFU);
    uint32_t fg = 0xFF000000U | (server->colors.window_text & 0x00FFFFFFU);
    uint32_t *px = (uint32_t *)cairo_image_surface_get_data(pat_s);
    int stride = cairo_image_surface_get_stride(pat_s) / 4;
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            int bit = (server->pattern_bits[y] >> (7 - x)) & 1;
            px[y * stride + x] = bit ? fg : bg;
        }
    }
    cairo_surface_mark_dirty(pat_s);
    cairo_pattern_t *pat = cairo_pattern_create_for_surface(pat_s);
    cairo_surface_destroy(pat_s);
    cairo_pattern_set_extend(pat, CAIRO_EXTEND_REPEAT);
    cairo_pattern_set_filter(pat, CAIRO_FILTER_NEAREST);
    cairo_set_source(cr, pat);
    cairo_rectangle(cr, 0, 0, out_w, out_h);
    cairo_fill(cr);
    cairo_pattern_destroy(pat);
}

static cairo_surface_t *load_bmp_surface(const char *path, int *out_w, int *out_h);

static bool resolve_wallpaper_path(const WynServer *server, const char *path,
                                   char *resolved, size_t resolved_sz) {
    resolved[0] = '\0';
    if (!path || !path[0]) return false;
    if (strchr(path, '/')) {
        snprintf(resolved, resolved_sz, "%s", path);
        FILE *t = fopen(resolved, "rb");
        if (t) { fclose(t); return true; }
        resolved[0] = '\0';
        return false;
    }

    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    char user_dir1[540] = "";
    char user_dir2[540] = "";
    char self_wp[640] = "";
    if (xdg && xdg[0]) {
        snprintf(user_dir1, sizeof(user_dir1), "%s/wynland", xdg);
    } else if (home && home[0]) {
        snprintf(user_dir1, sizeof(user_dir1), "%s/.config/wynland", home);
    }
    if (user_dir1[0]) {
        snprintf(user_dir2, sizeof(user_dir2), "%s/wallpapers", user_dir1);
    }
    if (server->self_dir[0]) {
        snprintf(self_wp, sizeof(self_wp), "%s/../../build/extracted/win31/apps/wallpape",
                 server->self_dir);
    }
    const char *candidates[] = {
        user_dir1[0] ? user_dir1 : NULL,
        user_dir2[0] ? user_dir2 : NULL,
        "build/extracted/win31/apps/wallpape",
        "/usr/local/share/wynland/wallpapers",
        "/usr/share/wynland/wallpapers",
        self_wp[0] ? self_wp : NULL,
        NULL
    };
    for (int i = 0; i < (int)(sizeof(candidates) / sizeof(candidates[0])) - 1; ++i) {
        if (!candidates[i]) continue;
        snprintf(resolved, resolved_sz, "%s/%s", candidates[i], path);
        FILE *t = fopen(resolved, "rb");
        if (t) { fclose(t); return true; }
        resolved[0] = '\0';
    }
    return false;
}

static void render_desktop_output(WynServer *server, WynOutput *wo,
                                  cairo_surface_t *bmp, int bw, int bh, bool tile) {
    struct wlr_box box;
    wlr_output_layout_get_box(server->output_layout, wo->wlr_output, &box);
    if (box.width <= 0 || box.height <= 0) return;

    if (!bmp && !server->has_pattern) {
        if (wo->bg_wallpaper) {
            wlr_scene_node_set_enabled(&wo->bg_wallpaper->node, false);
        }
        return;
    }

    cairo_t *cr = NULL;
    struct wlr_buffer *buf = create_cairo_buffer(box.width, box.height, &cr);
    if (!buf) return;

    if (server->has_pattern) {
        render_desktop_pattern_into(cr, server, box.width, box.height);
    } else {
        set_hex_rgb(cr, server->colors.bg);
        cairo_paint(cr);
    }
    if (bmp && bw > 0 && bh > 0) {
        if (tile) {
            for (int y = 0; y < box.height; y += bh) {
                for (int x = 0; x < box.width; x += bw) {
                    cairo_set_source_surface(cr, bmp, (double)x, (double)y);
                    cairo_paint(cr);
                }
            }
        } else {
            cairo_set_source_surface(cr, bmp, (double)((box.width - bw) / 2),
                                     (double)((box.height - bh) / 2));
            cairo_paint(cr);
        }
    }
    cairo_destroy(cr);

    if (!wo->bg_wallpaper) {
        wo->bg_wallpaper = wlr_scene_buffer_create(server->bg_layer, NULL);
    }
    wlr_scene_buffer_set_buffer(wo->bg_wallpaper, buf);
    wlr_scene_node_set_position(&wo->bg_wallpaper->node, box.x, box.y);
    wlr_scene_node_set_enabled(&wo->bg_wallpaper->node, true);
    wlr_buffer_drop(buf);
}

void wyn_desktop_apply(WynServer *server) {
    if (!server || !server->bg_layer) return;

    cairo_surface_t *bmp = NULL;
    int bw = 0, bh = 0;
    if (server->wallpaper_path[0] &&
        strcasecmp(server->wallpaper_path, "(none)") != 0 &&
        strcasecmp(server->wallpaper_path, "none") != 0) {
        char resolved[1024];
        if (resolve_wallpaper_path(server, server->wallpaper_path, resolved, sizeof(resolved))) {
            bmp = load_bmp_surface(resolved, &bw, &bh);
        }
    }

    WynOutput *wo;
    wl_list_for_each(wo, &server->outputs, link) {
        render_desktop_output(server, wo, bmp, bw, bh, server->wallpaper_tile);
    }
    if (bmp) {
        cairo_surface_destroy(bmp);
    }
}

void wyn_colors_apply(WynServer *server) {
    if (!server) return;
    if (server->bg_rect) {
        uint32_t bg = server->colors.bg;
        const float rgba[4] = {
            ((bg >> 16) & 0xFFU) / 255.0f,
            ((bg >> 8) & 0xFFU) / 255.0f,
            (bg & 0xFFU) / 255.0f,
            1.0f,
        };
        wlr_scene_rect_set_color(server->bg_rect, rgba);
    }
    /* Re-tint centered wallpaper backdrop or active desktop pattern. */
    if (server->has_pattern || (server->wallpaper_path[0] && !server->wallpaper_tile)) {
        wyn_desktop_apply(server);
    }
    WynView *v;
    wl_list_for_each(v, &server->views, link) {
        if (v->mapped) wyn_deco_update(v);
        if (v->minimized && v->icon_node) wyn_render_minimized_icon(v);
    }
}

static struct wlr_buffer *render_top_bar(const WynView *view, int total_w) {
    cairo_t *cr = NULL;
    struct wlr_buffer *buf = create_cairo_buffer(total_w, WYN_FRAME_TOP_H, &cr);
    if (!buf) return NULL;
    const WynColors *col = &view->server->colors;

    /* Outer frame band (ActiveBorder / InactiveBorder) & WindowFrame outline. */
    set_hex_rgb(cr, view->active ? col->active_border : col->inactive_border);
    cairo_paint(cr);

    /* Top and side outer 1px border lines. */
    set_hex_rgb(cr, col->window_frame);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, 0.5, WYN_FRAME_TOP_H);
    cairo_line_to(cr, 0.5, 0.5);
    cairo_line_to(cr, total_w - 0.5, 0.5);
    cairo_line_to(cr, total_w - 0.5, WYN_FRAME_TOP_H);
    cairo_stroke(cr);

    int bx = WYN_FRAME_BORDER;
    int by = WYN_FRAME_BORDER;
    int bw = total_w - 2 * WYN_FRAME_BORDER;
    int bh = WYN_FRAME_TITLE_H;
    if (bw < 1) bw = 1;

    /* Classic Win3.1 title bar background (ActiveTitle / InactiveTitle). */
    set_hex_rgb(cr, view->active ? col->active_title : col->inactive_title);
    cairo_rectangle(cr, bx, by, bw, bh);
    cairo_fill(cr);

    /* Inner frame around the title bar. */
    set_hex_rgb(cr, col->window_frame);
    cairo_rectangle(cr, bx - 0.5, by - 0.5, bw + 1, bh + 1);
    cairo_stroke(cr);

    /* System menu box on the left. */
    int sx = bx;
    int sy = by;
    set_hex_rgb(cr, col->btn_face);
    cairo_rectangle(cr, sx, sy, WYN_FRAME_BTN_W, bh);
    cairo_fill(cr);
    set_hex_rgb(cr, col->window_frame);
    cairo_move_to(cr, sx + WYN_FRAME_BTN_W - 0.5, sy);
    cairo_line_to(cr, sx + WYN_FRAME_BTN_W - 0.5, sy + bh);
    cairo_stroke(cr);
    /* Horizontal dash icon with drop shadow. */
    set_hex_rgb(cr, col->btn_shadow);
    cairo_rectangle(cr, sx + 4, sy + 10, 11, 3);
    cairo_fill(cr);
    set_hex_rgb(cr, col->btn_hilight);
    cairo_rectangle(cr, sx + 3, sy + 9, 11, 3);
    cairo_fill(cr);
    set_hex_rgb(cr, col->window_frame);
    cairo_rectangle(cr, sx + 3.5, sy + 9.5, 10, 2);
    cairo_stroke(cr);

    /* Right-hand Minimize and Maximize/Restore buttons. */
    int max_x = bx + bw - WYN_FRAME_BTN_W;
    int min_x = max_x - WYN_FRAME_BTN_W;
    if (min_x > sx + WYN_FRAME_BTN_W + 4) {
        for (int i = 0; i < 2; ++i) {
            int ux = (i == 0) ? min_x : max_x;
            set_hex_rgb(cr, col->btn_face);
            cairo_rectangle(cr, ux, sy, WYN_FRAME_BTN_W, bh);
            cairo_fill(cr);
            /* Raised 1px bevel */
            set_hex_rgb(cr, col->btn_hilight);
            cairo_move_to(cr, ux + 1.5, sy + bh - 1.5);
            cairo_line_to(cr, ux + 1.5, sy + 1.5);
            cairo_line_to(cr, ux + WYN_FRAME_BTN_W - 1.5, sy + 1.5);
            cairo_stroke(cr);
            set_hex_rgb(cr, col->btn_shadow);
            cairo_move_to(cr, ux + WYN_FRAME_BTN_W - 1.5, sy + 1.5);
            cairo_line_to(cr, ux + WYN_FRAME_BTN_W - 1.5, sy + bh - 1.5);
            cairo_line_to(cr, ux + 1.5, sy + bh - 1.5);
            cairo_stroke(cr);
            set_hex_rgb(cr, col->window_frame);
            cairo_move_to(cr, ux - 0.5, sy);
            cairo_line_to(cr, ux - 0.5, sy + bh);
            cairo_stroke(cr);

            /* Glyph: down triangle (minimize) or up / double triangle (maximize/restore). */
            set_hex_rgb(cr, col->btn_text);
            if (i == 0) {
                cairo_move_to(cr, ux + 6, sy + 9);
                cairo_line_to(cr, ux + 12, sy + 9);
                cairo_line_to(cr, ux + 9, sy + 13);
                cairo_close_path(cr);
                cairo_fill(cr);
            } else if (!view->maximized) {
                cairo_move_to(cr, ux + 9, sy + 7);
                cairo_line_to(cr, ux + 13, sy + 12);
                cairo_line_to(cr, ux + 5, sy + 12);
                cairo_close_path(cr);
                cairo_fill(cr);
            } else {
                cairo_move_to(cr, ux + 9, sy + 5);
                cairo_line_to(cr, ux + 12, sy + 9);
                cairo_line_to(cr, ux + 6, sy + 9);
                cairo_close_path(cr);
                cairo_fill(cr);
                cairo_move_to(cr, ux + 6, sy + 11);
                cairo_line_to(cr, ux + 12, sy + 11);
                cairo_line_to(cr, ux + 9, sy + 15);
                cairo_close_path(cr);
                cairo_fill(cr);
            }
        }
    }

    /* Title text centered between system menu and minimize button. */
    int tx0 = sx + WYN_FRAME_BTN_W + 4;
    int tx1 = (min_x > tx0) ? (min_x - 4) : (bx + bw - 4);
    if (tx1 > tx0 && view->title[0]) {
        cairo_save(cr);
        cairo_rectangle(cr, tx0, by, tx1 - tx0, bh);
        cairo_clip(cr);
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
        cairo_set_font_size(cr, 12.0);
        cairo_text_extents_t te;
        cairo_font_extents_t fe;
        cairo_text_extents(cr, view->title, &te);
        cairo_font_extents(cr, &fe);
        set_hex_rgb(cr, view->active ? col->title_text : col->inactive_title_text);
        double tx = tx0 + ((tx1 - tx0) - te.x_advance) / 2.0;
        if (tx < tx0) tx = tx0;
        double ty = by + fe.ascent + (bh - fe.height) / 2.0;
        cairo_move_to(cr, tx, ty);
        cairo_show_text(cr, view->title);
        cairo_restore(cr);
    }

    /* Classic corner resize notches on top border. */
    set_hex_rgb(cr, col->window_frame);
    cairo_move_to(cr, WYN_FRAME_TOP_H + 0.5, 0);
    cairo_line_to(cr, WYN_FRAME_TOP_H + 0.5, WYN_FRAME_BORDER);
    cairo_move_to(cr, total_w - WYN_FRAME_TOP_H - 0.5, 0);
    cairo_line_to(cr, total_w - WYN_FRAME_TOP_H - 0.5, WYN_FRAME_BORDER);
    cairo_stroke(cr);

    cairo_destroy(cr);
    return buf;
}

static struct wlr_buffer *render_side_border(const WynView *view, int h) {
    cairo_t *cr = NULL;
    struct wlr_buffer *buf = create_cairo_buffer(WYN_FRAME_BORDER, h, &cr);
    if (!buf) return NULL;
    const WynColors *col = &view->server->colors;
    set_hex_rgb(cr, view->active ? col->active_border : col->inactive_border);
    cairo_paint(cr);
    set_hex_rgb(cr, col->window_frame);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, 0.5, 0);
    cairo_line_to(cr, 0.5, h);
    cairo_move_to(cr, WYN_FRAME_BORDER - 0.5, 0);
    cairo_line_to(cr, WYN_FRAME_BORDER - 0.5, h);
    cairo_stroke(cr);
    cairo_destroy(cr);
    return buf;
}

static struct wlr_buffer *render_bottom_border(const WynView *view, int total_w) {
    cairo_t *cr = NULL;
    struct wlr_buffer *buf = create_cairo_buffer(total_w, WYN_FRAME_BORDER, &cr);
    if (!buf) return NULL;
    const WynColors *col = &view->server->colors;
    set_hex_rgb(cr, view->active ? col->active_border : col->inactive_border);
    cairo_paint(cr);
    set_hex_rgb(cr, col->window_frame);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, 0.5, 0);
    cairo_line_to(cr, 0.5, WYN_FRAME_BORDER - 0.5);
    cairo_line_to(cr, total_w - 0.5, WYN_FRAME_BORDER - 0.5);
    cairo_line_to(cr, total_w - 0.5, 0);
    cairo_move_to(cr, WYN_FRAME_BORDER, 0.5);
    cairo_line_to(cr, total_w - WYN_FRAME_BORDER, 0.5);
    cairo_stroke(cr);
    cairo_destroy(cr);
    return buf;
}

void wyn_deco_create(WynView *view) {
    view->decorated = true;
    view->deco_top = wlr_scene_buffer_create(view->scene_tree, NULL);
    view->deco_left = wlr_scene_buffer_create(view->scene_tree, NULL);
    view->deco_right = wlr_scene_buffer_create(view->scene_tree, NULL);
    view->deco_bottom = wlr_scene_buffer_create(view->scene_tree, NULL);
    wlr_scene_node_set_position(&view->deco_top->node, 0, 0);
    wlr_scene_node_set_position(&view->deco_left->node, 0, WYN_FRAME_TOP_H);
    wlr_scene_node_set_position(&view->content_tree->node, WYN_FRAME_BORDER, WYN_FRAME_TOP_H);
}

void wyn_deco_set_enabled(WynView *view, bool enabled) {
    if (!view || view->decorated == enabled) return;
    view->decorated = enabled;
    if (view->deco_top)    wlr_scene_node_set_enabled(&view->deco_top->node, enabled);
    if (view->deco_left)   wlr_scene_node_set_enabled(&view->deco_left->node, enabled);
    if (view->deco_right)  wlr_scene_node_set_enabled(&view->deco_right->node, enabled);
    if (view->deco_bottom) wlr_scene_node_set_enabled(&view->deco_bottom->node, enabled);
    if (view->content_tree) {
        wlr_scene_node_set_position(&view->content_tree->node,
                                    enabled ? WYN_FRAME_BORDER : 0,
                                    enabled ? WYN_FRAME_TOP_H : 0);
    }
    if (enabled && view->mapped) wyn_deco_update(view);
}

void wyn_deco_update(WynView *view) {
    if (!view->decorated || !view->deco_top || !view->mapped) return;
    int cw = view->content_w > 0 ? view->content_w : 100;
    int ch = view->content_h > 0 ? view->content_h : 60;
    int total_w = cw + 2 * WYN_FRAME_BORDER;

    struct wlr_buffer *bt = render_top_bar(view, total_w);
    struct wlr_buffer *bl = render_side_border(view, ch);
    struct wlr_buffer *br = render_side_border(view, ch);
    struct wlr_buffer *bb = render_bottom_border(view, total_w);

    if (bt) {
        wlr_scene_buffer_set_buffer(view->deco_top, bt);
        wlr_buffer_drop(bt);
    }
    if (bl) {
        wlr_scene_buffer_set_buffer(view->deco_left, bl);
        wlr_buffer_drop(bl);
    }
    if (br) {
        wlr_scene_buffer_set_buffer(view->deco_right, br);
        wlr_scene_node_set_position(&view->deco_right->node, WYN_FRAME_BORDER + cw, WYN_FRAME_TOP_H);
        wlr_buffer_drop(br);
    }
    if (bb) {
        wlr_scene_buffer_set_buffer(view->deco_bottom, bb);
        wlr_scene_node_set_position(&view->deco_bottom->node, 0, WYN_FRAME_TOP_H + ch);
        wlr_buffer_drop(bb);
    }
}

void wyn_deco_destroy(WynView *view) {
    if (view->deco_top)    wlr_scene_node_destroy(&view->deco_top->node);
    if (view->deco_left)   wlr_scene_node_destroy(&view->deco_left->node);
    if (view->deco_right)  wlr_scene_node_destroy(&view->deco_right->node);
    if (view->deco_bottom) wlr_scene_node_destroy(&view->deco_bottom->node);
    if (view->icon_node)   wlr_scene_node_destroy(&view->icon_node->node);
    view->deco_top = view->deco_left = view->deco_right = view->deco_bottom = NULL;
    view->icon_node = NULL;
}

void wyn_render_minimized_icon(WynView *view) {
    if (!view || !view->server || !view->server->icon_layer) return;
    if (!view->icon_node) {
        view->icon_node = wlr_scene_buffer_create(view->server->icon_layer, NULL);
    }
    const int iw = 96;
    const int ih = 50;
    view->icon_w = iw;
    view->icon_h = ih;

    cairo_t *cr = NULL;
    struct wlr_buffer *buf = create_cairo_buffer(iw, ih, &cr);
    if (!buf) return;

    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);

    /* Mini classic Win3.1 window icon tile (32x32 centered at top). */
    const WynColors *col = &view->server->colors;
    int tx = (iw - 32) / 2;
    int ty = 1;
    set_hex_rgb(cr, col->btn_face);
    cairo_rectangle(cr, tx, ty, 32, 28);
    cairo_fill(cr);
    set_hex_rgb(cr, col->active_title);
    cairo_rectangle(cr, tx + 3, ty + 3, 26, 6);
    cairo_fill(cr);
    set_hex_rgb(cr, col->window);
    cairo_rectangle(cr, tx + 3, ty + 9, 26, 16);
    cairo_fill(cr);
    set_hex_rgb(cr, col->window_frame);
    cairo_set_line_width(cr, 1.0);
    cairo_rectangle(cr, tx + 0.5, ty + 0.5, 31, 27);
    cairo_stroke(cr);
    cairo_rectangle(cr, tx + 3.5, ty + 3.5, 25, 21);
    cairo_stroke(cr);

    /* Title badge with subtle dark backdrop for readability over any wallpaper. */
    const char *label = view->title[0] ? view->title : "App";
    char short_label[24];
    snprintf(short_label, sizeof(short_label), "%.23s", label);
    cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 11.0);
    cairo_text_extents_t te;
    cairo_font_extents_t fe;
    cairo_text_extents(cr, short_label, &te);
    cairo_font_extents(cr, &fe);
    int bw = (int)te.x_advance + 8;
    if (bw > iw - 2) bw = iw - 2;
    int bx = (iw - bw) / 2;
    int by = 32;
    set_hex_rgb(cr, col->active_title);
    cairo_rectangle(cr, bx, by, bw, 16);
    cairo_fill(cr);
    cairo_save(cr);
    cairo_rectangle(cr, bx + 2, by, bw - 4, 16);
    cairo_clip(cr);
    set_hex_rgb(cr, col->title_text);
    double lx = bx + (bw - te.x_advance) / 2.0;
    if (lx < bx + 3) lx = bx + 3;
    cairo_move_to(cr, lx, by + fe.ascent + (16 - fe.height) / 2.0);
    cairo_show_text(cr, short_label);
    cairo_restore(cr);

    cairo_destroy(cr);
    wlr_scene_buffer_set_buffer(view->icon_node, buf);
    wlr_buffer_drop(buf);
}

static uint32_t read_u16le(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
static uint32_t read_u32le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static cairo_surface_t *load_bmp_surface(const char *path, int *out_w, int *out_h) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (sz < 54 || sz > 16 * 1024 * 1024) { fclose(fp); return NULL; }
    uint8_t *buf = malloc((size_t)sz);
    if (!buf) { fclose(fp); return NULL; }
    if (fread(buf, 1, (size_t)sz, fp) != (size_t)sz) { free(buf); fclose(fp); return NULL; }
    fclose(fp);

    if (buf[0] != 'B' || buf[1] != 'M') { free(buf); return NULL; }
    uint32_t pixel_off = read_u32le(buf + 10);
    uint32_t dib_sz = read_u32le(buf + 14);
    if (dib_sz < 40 || pixel_off >= (uint32_t)sz) { free(buf); return NULL; }
    int w = (int32_t)read_u32le(buf + 18);
    int raw_h = (int32_t)read_u32le(buf + 22);
    int h = raw_h < 0 ? -raw_h : raw_h;
    int bpp = (int)read_u16le(buf + 28);
    uint32_t comp = read_u32le(buf + 30);
    uint32_t clr_used = read_u32le(buf + 46);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || comp != 0) { free(buf); return NULL; }
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) { free(buf); return NULL; }

    int ncolors = (bpp <= 8) ? (clr_used ? (int)clr_used : (1 << bpp)) : 0;
    const uint8_t *pal = buf + 14 + dib_sz;
    const uint8_t *bits = buf + pixel_off;
    int row_bytes = ((w * bpp + 31) / 32) * 4;
    if ((size_t)pixel_off + (size_t)row_bytes * (size_t)h > (size_t)sz) { free(buf); return NULL; }

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_surface_flush(surf);
    uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(surf);
    int stride_px = cairo_image_surface_get_stride(surf) / 4;
    int flip = (raw_h > 0);

    for (int y = 0; y < h; ++y) {
        int srow = flip ? (h - 1 - y) : y;
        const uint8_t *sr = bits + (size_t)srow * (size_t)row_bytes;
        uint32_t *dr = dst + (size_t)y * (size_t)stride_px;
        for (int x = 0; x < w; ++x) {
            uint32_t px = 0xFF000000U;
            if (bpp == 1 || bpp == 4 || bpp == 8) {
                int idx = 0;
                if (bpp == 1) idx = (sr[x >> 3] >> (7 - (x & 7))) & 1;
                else if (bpp == 4) idx = (x & 1) ? (sr[x >> 1] & 0x0F) : ((sr[x >> 1] >> 4) & 0x0F);
                else idx = sr[x];
                if (idx >= 0 && idx < ncolors && pal + idx * 4 + 3 <= buf + sz) {
                    const uint8_t *q = pal + idx * 4;
                    px = 0xFF000000U | ((uint32_t)q[2] << 16) | ((uint32_t)q[1] << 8) | q[0];
                }
            } else if (bpp == 24) {
                const uint8_t *p = sr + x * 3;
                px = 0xFF000000U | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
            } else if (bpp == 32) {
                const uint8_t *p = sr + x * 4;
                px = 0xFF000000U | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
            }
            dr[x] = px;
        }
    }
    cairo_surface_mark_dirty(surf);
    free(buf);
    if (out_w) *out_w = w;
    if (out_h) *out_h = h;
    return surf;
}

WynDecoHit wyn_deco_hit_test(const WynView *view, double lx, double ly) {
    if (!view->decorated) {
        int cw = view->content_w > 0 ? view->content_w : 0;
        int ch = view->content_h > 0 ? view->content_h : 0;
        if (lx >= view->x && ly >= view->y && lx < view->x + cw && ly < view->y + ch) {
            return WYN_HIT_CLIENT;
        }
        return WYN_HIT_NONE;
    }
    int rx = (int)(lx - view->x);
    int ry = (int)(ly - view->y);
    int cw = view->content_w > 0 ? view->content_w : 100;
    int ch = view->content_h > 0 ? view->content_h : 60;
    int tw = cw + 2 * WYN_FRAME_BORDER;
    int th = ch + WYN_FRAME_TOP_H + WYN_FRAME_BORDER;

    if (rx < 0 || ry < 0 || rx >= tw || ry >= th) return WYN_HIT_NONE;

    int corner = 16;
    if (ry < WYN_FRAME_BORDER) {
        if (rx < corner) return WYN_HIT_RESIZE_TL;
        if (rx >= tw - corner) return WYN_HIT_RESIZE_TR;
        return WYN_HIT_RESIZE_TOP;
    }
    if (ry >= th - WYN_FRAME_BORDER) {
        if (rx < corner) return WYN_HIT_RESIZE_BL;
        if (rx >= tw - corner) return WYN_HIT_RESIZE_BR;
        return WYN_HIT_RESIZE_BOTTOM;
    }
    if (rx < WYN_FRAME_BORDER) {
        if (ry >= th - corner) return WYN_HIT_RESIZE_BL;
        return WYN_HIT_RESIZE_LEFT;
    }
    if (rx >= tw - WYN_FRAME_BORDER) {
        if (ry >= th - corner) return WYN_HIT_RESIZE_BR;
        return WYN_HIT_RESIZE_RIGHT;
    }
    if (ry < WYN_FRAME_TOP_H) {
        if (rx < WYN_FRAME_BORDER + WYN_FRAME_BTN_W) return WYN_HIT_SYS_MENU;
        if (rx >= tw - WYN_FRAME_BORDER - WYN_FRAME_BTN_W) return WYN_HIT_MAXIMIZE;
        if (rx >= tw - WYN_FRAME_BORDER - 2 * WYN_FRAME_BTN_W) return WYN_HIT_MINIMIZE;
        return WYN_HIT_TITLE;
    }
    return WYN_HIT_CLIENT;
}

uint32_t wyn_deco_hit_to_edges(WynDecoHit hit) {
    switch (hit) {
        case WYN_HIT_RESIZE_TOP:    return WLR_EDGE_TOP;
        case WYN_HIT_RESIZE_BOTTOM: return WLR_EDGE_BOTTOM;
        case WYN_HIT_RESIZE_LEFT:   return WLR_EDGE_LEFT;
        case WYN_HIT_RESIZE_RIGHT:  return WLR_EDGE_RIGHT;
        case WYN_HIT_RESIZE_TL:     return WLR_EDGE_TOP | WLR_EDGE_LEFT;
        case WYN_HIT_RESIZE_TR:     return WLR_EDGE_TOP | WLR_EDGE_RIGHT;
        case WYN_HIT_RESIZE_BL:     return WLR_EDGE_BOTTOM | WLR_EDGE_LEFT;
        case WYN_HIT_RESIZE_BR:     return WLR_EDGE_BOTTOM | WLR_EDGE_RIGHT;
        default:                    return WLR_EDGE_NONE;
    }
}

const char *wyn_deco_hit_to_cursor(WynDecoHit hit) {
    switch (hit) {
        case WYN_HIT_RESIZE_TOP:    return "top_side";
        case WYN_HIT_RESIZE_BOTTOM: return "bottom_side";
        case WYN_HIT_RESIZE_LEFT:   return "left_side";
        case WYN_HIT_RESIZE_RIGHT:  return "right_side";
        case WYN_HIT_RESIZE_TL:     return "top_left_corner";
        case WYN_HIT_RESIZE_TR:     return "top_right_corner";
        case WYN_HIT_RESIZE_BL:     return "bottom_left_corner";
        case WYN_HIT_RESIZE_BR:     return "bottom_right_corner";
        default:                    return "default";
    }
}
