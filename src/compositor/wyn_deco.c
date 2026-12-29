#define _POSIX_C_SOURCE 200809L

#include <cairo.h>
#include <drm_fourcc.h>
#include <stdlib.h>
#include <string.h>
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

static struct wlr_buffer *render_top_bar(const WynView *view, int total_w) {
    cairo_t *cr = NULL;
    struct wlr_buffer *buf = create_cairo_buffer(total_w, WYN_FRAME_TOP_H, &cr);
    if (!buf) return NULL;

    /* Outer black border & silver (0xC0C0C0) frame band. */
    cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
    cairo_paint(cr);

    /* Top and side outer 1px black border lines. */
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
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

    /* Classic Win3.1 title bar background: navy (active) / white (inactive). */
    if (view->active) {
        cairo_set_source_rgb(cr, 0.0, 0.0, 0.502);
    } else {
        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    }
    cairo_rectangle(cr, bx, by, bw, bh);
    cairo_fill(cr);

    /* Inner frame around the title bar. */
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_rectangle(cr, bx - 0.5, by - 0.5, bw + 1, bh + 1);
    cairo_stroke(cr);

    /* System menu box on the left (classic silver square with dark dash). */
    int sx = bx;
    int sy = by;
    cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
    cairo_rectangle(cr, sx, sy, WYN_FRAME_BTN_W, bh);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_move_to(cr, sx + WYN_FRAME_BTN_W - 0.5, sy);
    cairo_line_to(cr, sx + WYN_FRAME_BTN_W - 0.5, sy + bh);
    cairo_stroke(cr);
    /* Horizontal dash icon with drop shadow. */
    cairo_set_source_rgb(cr, 0.502, 0.502, 0.502);
    cairo_rectangle(cr, sx + 4, sy + 10, 11, 3);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_rectangle(cr, sx + 3, sy + 9, 11, 3);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_rectangle(cr, sx + 3.5, sy + 9.5, 10, 2);
    cairo_stroke(cr);

    /* Right-hand Minimize and Maximize/Restore buttons. */
    int max_x = bx + bw - WYN_FRAME_BTN_W;
    int min_x = max_x - WYN_FRAME_BTN_W;
    if (min_x > sx + WYN_FRAME_BTN_W + 4) {
        for (int i = 0; i < 2; ++i) {
            int ux = (i == 0) ? min_x : max_x;
            cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
            cairo_rectangle(cr, ux, sy, WYN_FRAME_BTN_W, bh);
            cairo_fill(cr);
            /* Raised 1px bevel */
            cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
            cairo_move_to(cr, ux + 1.5, sy + bh - 1.5);
            cairo_line_to(cr, ux + 1.5, sy + 1.5);
            cairo_line_to(cr, ux + WYN_FRAME_BTN_W - 1.5, sy + 1.5);
            cairo_stroke(cr);
            cairo_set_source_rgb(cr, 0.502, 0.502, 0.502);
            cairo_move_to(cr, ux + WYN_FRAME_BTN_W - 1.5, sy + 1.5);
            cairo_line_to(cr, ux + WYN_FRAME_BTN_W - 1.5, sy + bh - 1.5);
            cairo_line_to(cr, ux + 1.5, sy + bh - 1.5);
            cairo_stroke(cr);
            cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
            cairo_move_to(cr, ux - 0.5, sy);
            cairo_line_to(cr, ux - 0.5, sy + bh);
            cairo_stroke(cr);

            /* Glyph: down triangle (minimize) or up / double triangle (maximize/restore). */
            cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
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
        if (view->active) {
            cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        } else {
            cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
        }
        double tx = tx0 + ((tx1 - tx0) - te.x_advance) / 2.0;
        if (tx < tx0) tx = tx0;
        double ty = by + fe.ascent + (bh - fe.height) / 2.0;
        cairo_move_to(cr, tx, ty);
        cairo_show_text(cr, view->title);
        cairo_restore(cr);
    }

    /* Classic corner resize notches on top border. */
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_move_to(cr, WYN_FRAME_TOP_H + 0.5, 0);
    cairo_line_to(cr, WYN_FRAME_TOP_H + 0.5, WYN_FRAME_BORDER);
    cairo_move_to(cr, total_w - WYN_FRAME_TOP_H - 0.5, 0);
    cairo_line_to(cr, total_w - WYN_FRAME_TOP_H - 0.5, WYN_FRAME_BORDER);
    cairo_stroke(cr);

    cairo_destroy(cr);
    return buf;
}

static struct wlr_buffer *render_side_border(int h) {
    cairo_t *cr = NULL;
    struct wlr_buffer *buf = create_cairo_buffer(WYN_FRAME_BORDER, h, &cr);
    if (!buf) return NULL;
    cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, 0.5, 0);
    cairo_line_to(cr, 0.5, h);
    cairo_move_to(cr, WYN_FRAME_BORDER - 0.5, 0);
    cairo_line_to(cr, WYN_FRAME_BORDER - 0.5, h);
    cairo_stroke(cr);
    cairo_destroy(cr);
    return buf;
}

static struct wlr_buffer *render_bottom_border(int total_w) {
    cairo_t *cr = NULL;
    struct wlr_buffer *buf = create_cairo_buffer(total_w, WYN_FRAME_BORDER, &cr);
    if (!buf) return NULL;
    cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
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

void wyn_deco_update(WynView *view) {
    if (!view->decorated || !view->deco_top || !view->mapped) return;
    int cw = view->content_w > 0 ? view->content_w : 100;
    int ch = view->content_h > 0 ? view->content_h : 60;
    int total_w = cw + 2 * WYN_FRAME_BORDER;

    struct wlr_buffer *bt = render_top_bar(view, total_w);
    struct wlr_buffer *bl = render_side_border(ch);
    struct wlr_buffer *br = render_side_border(ch);
    struct wlr_buffer *bb = render_bottom_border(total_w);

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
    view->deco_top = view->deco_left = view->deco_right = view->deco_bottom = NULL;
}

WynDecoHit wyn_deco_hit_test(const WynView *view, double lx, double ly) {
    if (!view->decorated) return WYN_HIT_CLIENT;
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
