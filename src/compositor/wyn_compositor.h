#ifndef WYN_COMPOSITOR_H
#define WYN_COMPOSITOR_H

#ifndef WLR_USE_UNSTABLE
#define WLR_USE_UNSTABLE
#endif

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>
#include <time.h>
#include <wayland-server-core.h>
#include <wlr/backend.h>
#include <wlr/backend/session.h>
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
    uint32_t       id;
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
    /* Minimized desktop icon node (placed along bottom edge of output). */
    struct wlr_scene_buffer *icon_node;
    int                      icon_x, icon_y, icon_w, icon_h;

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
    struct wlr_scene_buffer *bg_wallpaper;
    struct wl_listener      frame;
    struct wl_listener      request_state;
    struct wl_listener      destroy;
    struct wl_event_source *retry_timer;
    int                     retry_pending;
} WynOutput;

typedef struct WynKeyboard {
    struct wl_list           link;
    WynServer               *server;
    struct wlr_keyboard     *wlr_keyboard;
    struct wl_listener       modifiers;
    struct wl_listener       key;
    struct wl_listener       destroy;
} WynKeyboard;

typedef struct WynColors {
    uint32_t bg;
    uint32_t active_title;
    uint32_t inactive_title;
    uint32_t title_text;
    uint32_t inactive_title_text;
    uint32_t active_border;
    uint32_t inactive_border;
    uint32_t window_frame;
    uint32_t btn_face;
    uint32_t btn_shadow;
    uint32_t btn_hilight;
    uint32_t btn_text;
    uint32_t window;
    uint32_t window_text;
} WynColors;

struct WynServer {
    struct wl_display              *wl_display;
    struct wlr_backend             *backend;
    struct wlr_session             *session;
    struct wlr_renderer            *renderer;
    struct wlr_allocator           *allocator;
    struct wlr_compositor          *compositor;
    struct wlr_scene               *scene;
    struct wlr_scene_rect          *bg_rect;
    struct wlr_scene_tree          *bg_layer;
    struct wlr_scene_tree          *icon_layer;
    struct wlr_scene_tree          *view_layer;
    struct wlr_scene_output_layout *scene_layout;
    uint32_t                        next_view_id;
    int                             ipc_fd;
    char                            ipc_path[128];
    struct wl_event_source         *ipc_source;
    char                            wallpaper_path[512];
    bool                            wallpaper_tile;
    bool                            wallpaper_env_override;
    uint8_t                         pattern_bits[8];
    bool                            has_pattern;
    bool                            ss_active;
    int                             ss_timeout_sec;
    char                            ss_exe[512];
    pid_t                           ss_pid;
    struct timespec                 last_input_time;
    struct wl_event_source         *idle_timer;
    WynColors                       colors;
    char                            self_dir[512];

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

    /* For double-click on Win3.1 system menu box (close window) or empty desktop (taskman). */
    uint32_t        last_sysmenu_time;
    WynView        *last_sysmenu_view;
    uint32_t        last_bg_click_time;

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

/* Decoration & wallpaper helpers (src/compositor/wyn_deco.c) */
void       wyn_deco_create(WynView *view);
void       wyn_deco_set_enabled(WynView *view, bool enabled);
void       wyn_deco_update(WynView *view);
void       wyn_deco_destroy(WynView *view);
WynDecoHit wyn_deco_hit_test(const WynView *view, double lx, double ly);
uint32_t   wyn_deco_hit_to_edges(WynDecoHit hit);
const char *wyn_deco_hit_to_cursor(WynDecoHit hit);
void       wyn_render_minimized_icon(WynView *view);
void       wyn_desktop_load(WynServer *server);
void       wyn_screensaver_load(WynServer *server);
void       wyn_desktop_apply(WynServer *server);
void       wyn_colors_init(WynServer *server);
bool       wyn_colors_set_by_name(WynServer *server, const char *name, uint32_t rgb);
void       wyn_colors_apply(WynServer *server);

/* Compositor view actions & IPC (src/compositor/wyn_main.c & wyn_ipc.c) */
WynView *wyn_find_view_by_id(WynServer *server, uint32_t id);
void     wyn_focus_view(WynView *view, struct wlr_surface *surface);
void     wyn_set_view_minimized(WynView *view, bool minimized);
void     wyn_close_view(WynView *view);
void     wyn_tile_views(WynServer *server);
void     wyn_cascade_views(WynServer *server);
void     wyn_arrange_icons(WynServer *server);
void     wyn_get_primary_output_box(WynServer *server, struct wlr_box *out_box);
void     wyn_get_primary_output_size(WynServer *server, int *w, int *h);
void     wyn_ipc_init(WynServer *server);
void     wyn_ipc_destroy(WynServer *server);

#endif /* WYN_COMPOSITOR_H */
