#ifndef WYN_INTERNAL_H
#define WYN_INTERNAL_H

#include <cairo.h>
#include <stdint.h>
#include <stddef.h>
#include "windows.h"
#include "wyn_resources.h"

typedef enum WynObjType {
    WYN_OBJ_NONE = 0,
    WYN_OBJ_MEM,
    WYN_OBJ_RES,
    WYN_OBJ_WINDOW,
    WYN_OBJ_DC,
    WYN_OBJ_BITMAP,
    WYN_OBJ_PEN,
    WYN_OBJ_BRUSH,
    WYN_OBJ_FONT,
    WYN_OBJ_ICON,
    WYN_OBJ_CURSOR,
    WYN_OBJ_MENU,
    WYN_OBJ_ACCEL,
    WYN_OBJ_RGN,
    WYN_OBJ_PALETTE,
} WynObjType;

/* Handle table (IDs 1..65534). */
HANDLE      wyn_handle_alloc(WynObjType type, void *ptr);
void       *wyn_handle_get(HANDLE h, WynObjType expected_type);
WynObjType  wyn_handle_type(HANDLE h);
void        wyn_handle_free(HANDLE h);

typedef struct WynMemObj {
    void  *ptr;
    size_t size;
    UINT   flags;
    int    lock_count;
} WynMemObj;

typedef struct WynResObj {
    const WynRawResource *raw;
} WynResObj;

typedef struct WynBitmapObj {
    int              width;
    int              height;
    int              bpp;
    int              dim_w;
    int              dim_h;
    cairo_surface_t *surface; /* CAIRO_FORMAT_ARGB32 */
    int              is_stock;
} WynBitmapObj;

typedef struct WynPenObj {
    int      style;
    int      width;
    COLORREF color;
    int      is_stock;
} WynPenObj;

typedef struct WynBrushObj {
    int              style;
    COLORREF         color;
    cairo_pattern_t *pattern;
    int              is_stock;
} WynBrushObj;

typedef struct WynRegionObj {
    cairo_region_t  *rgn;
} WynRegionObj;

typedef struct WynPaletteObj {
    int           count;
    PALETTEENTRY *entries;
} WynPaletteObj;

typedef struct WynFontObj {
    char family[64];
    int  pixel_size;
    int  bold;
    int  italic;
    int  is_stock;
} WynFontObj;

typedef struct WynIconObj {
    int              width;
    int              height;
    cairo_surface_t *surface;
} WynIconObj;

typedef struct WynMenuNode {
    char               *text;
    UINT                id;
    UINT                flags;
    HMENU               submenu;
    struct WynMenuNode *next;
} WynMenuNode;

typedef struct WynMenuObj {
    WynMenuNode *items;
    int          is_popup;
} WynMenuObj;

typedef struct WynDCObj {
    cairo_surface_t *surface;
    cairo_t         *cr;
    int              owns_surface;
    int              width;
    int              height;
    int              origin_x;
    int              origin_y;
    HBITMAP          selected_bmp;
    HPEN             selected_pen;
    HBRUSH           selected_brush;
    HFONT            selected_font;
    COLORREF         text_color;
    COLORREF         bk_color;
    int              bk_mode;
    int              rop2;
    int              cur_x;
    int              cur_y;
    int              map_mode;
    int              win_org_x, win_org_y;
    int              win_ext_x, win_ext_y;
    int              vp_org_x, vp_org_y;
    int              vp_ext_x, vp_ext_y;
    int              brush_org_x, brush_org_y;
    int              stretch_mode;
    int              poly_fill_mode;
    HPALETTE         selected_palette;
    HWND             hwnd;
    int              client_only;
    cairo_region_t  *clip_rgn;
    struct WynDCObj *next_win_dc;
} WynDCObj;

typedef struct WynWndClass {
    char                name[64];
    UINT                style;
    WNDPROC             proc;
    int                 cls_extra;
    int                 wnd_extra;
    HINSTANCE           hinst;
    HICON               hicon;
    HCURSOR             hcursor;
    HBRUSH              hbr_bg;
    char               *menu_name;
    WORD                menu_id;
    struct WynWndClass *next;
} WynWndClass;

typedef struct WynListBoxItem {
    char *text;
    DWORD data;
} WynListBoxItem;

typedef struct WynWindow {
    HWND              hwnd;
    WynWndClass      *wndclass;
    char              text[512];
    DWORD             style;
    DWORD             ex_style;
    int               x, y, w, h;        /* relative to parent (or screen for top-level) */
    int               client_x, client_y, client_w, client_h;
    HWND              parent;
    HMENU             hmenu;
    HMENU             hsysmenu;
    HFONT             hfont;
    int               ctrl_id;
    HINSTANCE         hinst;
    int               visible;
    int               enabled;
    int               iconic;
    int               needs_paint;
    int               is_top_level;
    int               is_dialog;
    int               dlg_done;
    int               dlg_result;
    DLGPROC           dlg_proc;
    LPARAM            dlg_init_param;
    int               modeless_slot;     /* 0 = none, 1..8 = floating modeless dialog slot + 1 */
    HWND              dlg_focus_hwnd;
    WNDPROC           proc_override;     /* per-window GWL_WNDPROC subclass */
    int               checked;           /* for buttons/checkboxes/radios */
    int               pressed;           /* for button visuals */
    WynListBoxItem   *lb_items;
    int               lb_count;
    int               lb_cap;
    int               lb_sel;
    int               lb_top;
    int               lb_item_h;         /* owner-draw row height (0 = default 16) */
    int               lb_col_w;          /* LBS_MULTICOLUMN column width (0 = default 120) */
    int               lb_hext;           /* LB_SETHORIZONTALEXTENT width in pixels */
    int               lb_hpos;           /* horizontal scroll offset (pixels, or cols for multicol) */
    int               cb_dropped;        /* 1 when CBS_DROPDOWN/LIST popup is open */
    int               cb_top;            /* scroll offset of open combobox popup */
    int               cb_hover;          /* hovered row index in open popup (-1 = none) */
    char             *edit_buf;          /* dynamic multiline edit buffer */
    size_t            edit_len;
    size_t            edit_cap;
    size_t            edit_caret;
    int               edit_modified;
    HLOCAL            edit_hmem;
    int               sb_hmin, sb_hmax, sb_hpos;
    int               sb_vmin, sb_vmax, sb_vpos;
    LONG              extra[16];         /* cbWndExtra storage */
    cairo_surface_t  *fb;                /* top-level framebuffer (client + menu bar) */
    struct WynWindow *first_child;
    struct WynWindow *next_sibling;
    struct WynWindow *prev_sibling;
} WynWindow;

/* GDI internal helpers. */
void             wyn_gdi_init(void);
void             wyn_gdi_shutdown(void);
void             wyn_set_message_pos(int x, int y);
HDC              wyn_gdi_create_window_dc(WynWindow *win, int client_only);
void             wyn_gdi_sync_window_dcs(void);
int              wyn_gdi_consume_fb_dirty(void);
cairo_surface_t *wyn_decode_dib_to_surface(const uint8_t *dib, size_t max_len, int *out_w, int *out_h);
cairo_surface_t *wyn_decode_ico_to_surface(const uint8_t *ico, size_t len, int desired_size, int *out_w, int *out_h);
void             wyn_colorref_to_rgb(COLORREF cr, double *r, double *g, double *b);
void             wyn_draw_bevel(cairo_t *cr, int x, int y, int w, int h, int raised, int thick);
void             wyn_draw_text_with_mnemonic(cairo_t *cr, const char *text, int x, int y, COLORREF color, int bold);
void             wyn_measure_multiline_text(const char *text, int max_w, int font_px, int *out_w, int *out_h);
void             wyn_draw_multiline_text(cairo_t *cr, const char *text, int x, int y, int w, int h,
                                         COLORREF color, int font_px, int center, int bold);
void             wyn_draw_icon_at(cairo_t *cr, HICON hIcon, int x, int y);

/* Menu internal helpers. */
WynMenuObj      *wyn_get_menu_obj(HMENU hmenu);
int              wyn_menu_bar_height(WynWindow *win);
void             wyn_menu_draw_bar(cairo_t *cr, WynWindow *win, int active_idx);
int              wyn_menu_hit_bar(WynWindow *win, int mx, int my);

/* User internal helpers. */
void             wyn_user_init(HINSTANCE hinst);
void             wyn_user_shutdown(void);
void             wyn_seed_default_extensions(void);
void             wyn_audio_message_beep(UINT uType);
void             wyn_audio_maybe_play_startup(void);
void             wyn_audio_shutdown(void);
int              wyn_audio_resolve_sound_file(const char *name, char *out, size_t out_sz);
DWORD            wyn_mci_send_command(UINT uDeviceID, UINT uMessage, DWORD dwParam1, uintptr_t dwParam2);
WynWindow       *wyn_get_window(HWND hwnd);
void             wyn_draw_window_tree(WynWindow *top);
void             wyn_present_top_window(WynWindow *top);
int              wyn_is_top_level(HWND hwnd);
void             wyn_set_app_name(const char *argv0);
const char      *wyn_get_app_exe_path(void);
int              wyn_show_about_dialog(HWND hWnd, LPCSTR szApp, LPCSTR szOtherStuff, HICON hIcon);

/* Compositor IPC client helpers (src/libwyn31/wyn_ipc_client.c). */
int              wyn_ipc_available(void);
int              wyn_ipc_send_cmd(const char *cmd, char *reply, size_t reply_sz);
int              wyn_remote_is_hwnd(HWND hwnd);
HWND             wyn_remote_first_hwnd(void);
HWND             wyn_remote_next_hwnd(HWND hwnd);
int              wyn_remote_exists(HWND hwnd);
int              wyn_remote_get_title(HWND hwnd, char *buf, int max_count);
void             wyn_remote_focus(HWND hwnd);
void             wyn_remote_close(HWND hwnd);
void             wyn_remote_quit(void);

#endif /* WYN_INTERNAL_H */
