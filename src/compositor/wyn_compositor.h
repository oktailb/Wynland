#ifndef WYN_COMPOSITOR_H
#define WYN_COMPOSITOR_H

#ifndef WLR_USE_UNSTABLE
#define WLR_USE_UNSTABLE
#endif

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/render/allocator.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_pointer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_seat.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_decoration_v1.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wlr/util/edges.h>
#include <wlr/xwayland/xwayland.h>
#include <xkbcommon/xkbcommon.h>

/* Classic Windows 3.1 server-side frame dimensions (pixels). */
#define WYN_FRAME_BORDER  4
#define WYN_FRAME_TITLE_H 20
#define WYN_FRAME_BTN_W   18
#define WYN_FRAME_TOP_H   (WYN_FRAME_BORDER + WYN_FRAME_TITLE_H)

typedef enum WynCursorMode {
    WYN_CURSOR_PASSTHROUGH = 0,
    WYN_CURSOR_MOVE,
    WYN_CURSOR_RESIZE,
} WynCursorMode;

typedef enum WynDecoHit {
    WYN_HIT_NONE = 0,
    WYN_HIT_CLIENT,
    WYN_HIT_TITLE,
    WYN_HIT_SYS_MENU,
    WYN_HIT_MINIMIZE,
    WYN_HIT_MAXIMIZE,
    WYN_HIT_RESIZE_TOP,
    WYN_HIT_RESIZE_BOTTOM,
    WYN_HIT_RESIZE_LEFT,
    WYN_HIT_RESIZE_RIGHT,
    WYN_HIT_RESIZE_TL,
    WYN_HIT_RESIZE_TR,
    WYN_HIT_RESIZE_BL,
    WYN_HIT_RESIZE_BR,
} WynDecoHit;

typedef enum WynViewKind {
    WYN_VIEW_XDG = 0,
    WYN_VIEW_XWAYLAND,
} WynViewKind;

typedef struct WynServer WynServer;

typedef struct WynView {
    struct wl_list link;
    WynServer     *server;
    WynViewKind    kind;

    struct wlr_xdg_toplevel      *xdg_toplevel;
    struct wlr_xdg_toplevel_decoration_v1 *xdg_deco;
    struct wlr_xwayland_surface  *xwayland_surface;

    /* Root container for frame + client surface. */
    struct wlr_scene_tree   *scene_tree;
    /* Client subtree placed at (WYN_FRAME_BORDER, WYN_FRAME_TOP_H). */
    struct wlr_scene_tree   *content_tree;
    /* Cairo-rendered Win3.1 frame buffers (top title bar + left/right/bottom borders). */
    struct wlr_scene_buffer *deco_top;
    struct wlr_scene_buffer *deco_left;
    struct wlr_scene_buffer *deco_right;
    struct wlr_scene_buffer *deco_bottom;

    int  x, y;
    int  content_w, content_h;
    int  saved_x, saved_y, saved_w, saved_h;
    bool maximized;
    bool minimized;
    bool mapped;
    bool active;
    bool decorated;

    char title[256];

    /* Listeners */
    struct wl_listener map;
    struct wl_listener unmap;
    struct wl_listener commit;
    struct wl_listener destroy;
    struct wl_listener request_move;
    struct wl_listener request_resize;
    struct wl_listener request_maximize;
    struct wl_listener request_minimize;
    struct wl_listener set_title;
    struct wl_listener associate;
    struct wl_listener dissociate;
    struct wl_listener request_configure;
    struct wl_listener deco_request_mode;
    struct wl_listener deco_destroy;
} WynView;

typedef struct WynOutput {
    struct wl_list          link;
    WynServer              *server;
    struct wlr_output      *wlr_output;
    struct wlr_scene_output *scene_output;
    struct wl_listener      frame;
    struct wl_listener      request_state;
    struct wl_listener      destroy;
} WynOutput;

typedef struct WynKeyboard {
    struct wl_list           link;
    WynServer               *server;
    struct wlr_keyboard     *wlr_keyboard;
    struct wl_listener       modifiers;
    struct wl_listener       key;
    struct wl_listener       destroy;
} WynKeyboard;

struct WynServer {
    struct wl_display              *wl_display;
    struct wlr_backend             *backend;
    struct wlr_renderer            *renderer;
    struct wlr_allocator           *allocator;
    struct wlr_compositor          *compositor;
    struct wlr_scene               *scene;
    struct wlr_scene_rect          *bg_rect;
    struct wlr_scene_tree          *bg_layer;
    struct wlr_scene_tree          *view_layer;
    struct wlr_scene_output_layout *scene_layout;

    struct wlr_xdg_shell                 *xdg_shell;
    struct wlr_xdg_decoration_manager_v1 *deco_mgr;
    struct wlr_xwayland                  *xwayland;

    struct wl_list views;
    struct wl_list outputs;
    struct wl_list keyboards;

    struct wlr_output_layout   *output_layout;
    struct wlr_cursor          *cursor;
    struct wlr_xcursor_manager *cursor_mgr;
    struct wlr_seat            *seat;

    WynCursorMode   cursor_mode;
    WynView        *grabbed_view;
    double          grab_x, grab_y;
    struct wlr_box  grab_geobox;
    uint32_t        resize_edges;
    int             resize_right;
    int             resize_bottom;

    /* For double-click on Win3.1 system menu box (close window). */
    uint32_t        last_sysmenu_time;
    WynView        *last_sysmenu_view;

    /* Listeners */
    struct wl_listener new_output;
    struct wl_listener new_xdg_toplevel;
    struct wl_listener new_xdg_popup;
    struct wl_listener new_decoration;
    struct wl_listener new_xwayland_surface;
    struct wl_listener xwayland_ready;
    struct wl_listener new_input;
    struct wl_listener cursor_motion;
    struct wl_listener cursor_motion_absolute;
    struct wl_listener cursor_button;
    struct wl_listener cursor_axis;
    struct wl_listener cursor_frame;
    struct wl_listener request_cursor;
    struct wl_listener request_set_selection;
};

/* Decoration helpers (src/compositor/wyn_deco.c) */
void       wyn_deco_create(WynView *view);
void       wyn_deco_update(WynView *view);
void       wyn_deco_destroy(WynView *view);
WynDecoHit wyn_deco_hit_test(const WynView *view, double lx, double ly);
uint32_t   wyn_deco_hit_to_edges(WynDecoHit hit);
const char *wyn_deco_hit_to_cursor(WynDecoHit hit);

#endif /* WYN_COMPOSITOR_H */
