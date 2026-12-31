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
#include <time.h>
#include <unistd.h>

#include "wyn_internal.h"
#include "wyn_backend.h"

extern int PASCAL WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow);

/* Classic Windows 3.1 metrics & palette. */
#define WYN_MENU_HEIGHT    19
#define WYN_CAPTION_HEIGHT 20
#define WYN_BORDER_WIDTH   1
#define WYN_MAX_TIMERS     32
#define WYN_MAX_QUEUE      256

typedef struct WynTimer {
    int       active;
    HWND      hwnd;
    UINT      id;
    UINT      interval_ms;
    DWORD     next_fire;
    TIMERPROC proc;
} WynTimer;

typedef struct WynAccelObj {
    const WynAccelResource *res;
} WynAccelObj;

static HINSTANCE    g_hinst = 1;
static WynWndClass *g_classes = NULL;
static WynWindow   *g_top_window = NULL;
static WynWindow   *g_modal_dialog = NULL;
static HWND         g_capture_hwnd = 0;
static HWND         g_focus_hwnd = 0;
static int          g_quit_posted = 0;
static int          g_quit_code = 0;
static int          g_active_menu_idx = -1;
static int          g_menu_hover_idx = -1;
static int          g_menu_popup_x = 0;
static int          g_menu_popup_y = 0;
static int          g_menu_popup_w = 140;
static int          g_menu_popup_h = 0;
static int          g_cursor_sx = 0;
static int          g_cursor_sy = 0;
static HICON        g_dlg_icon = 0;
static HGLOBAL      g_clipboard_mem = 0;
static int          g_clipboard_open = 0;

static MSG          g_queue[WYN_MAX_QUEUE];
static int          g_q_head = 0;
static int          g_q_tail = 0;
static WynTimer     g_timers[WYN_MAX_TIMERS];

/* ---- System colors & metrics ---- */
static DWORD g_sys_colors[21] = {
    RGB(192, 192, 192), /* 0  COLOR_SCROLLBAR */
    RGB(0, 128, 128),   /* 1  COLOR_BACKGROUND */
    RGB(0, 0, 128),     /* 2  COLOR_ACTIVECAPTION */
    RGB(255, 255, 255), /* 3  COLOR_INACTIVECAPTION */
    RGB(255, 255, 255), /* 4  COLOR_MENU */
    RGB(255, 255, 255), /* 5  COLOR_WINDOW */
    RGB(0, 0, 0),       /* 6  COLOR_WINDOWFRAME */
    RGB(0, 0, 0),       /* 7  COLOR_MENUTEXT */
    RGB(0, 0, 0),       /* 8  COLOR_WINDOWTEXT */
    RGB(255, 255, 255), /* 9  COLOR_CAPTIONTEXT */
    RGB(192, 192, 192), /* 10 COLOR_ACTIVEBORDER */
    RGB(192, 192, 192), /* 11 COLOR_INACTIVEBORDER */
    RGB(255, 255, 255), /* 12 COLOR_APPWORKSPACE */
    RGB(0, 0, 128),     /* 13 COLOR_HIGHLIGHT */
    RGB(255, 255, 255), /* 14 COLOR_HIGHLIGHTTEXT */
    RGB(192, 192, 192), /* 15 COLOR_BTNFACE */
    RGB(128, 128, 128), /* 16 COLOR_BTNSHADOW */
    RGB(128, 128, 128), /* 17 COLOR_GRAYTEXT */
    RGB(0, 0, 0),       /* 18 COLOR_BTNTEXT */
    RGB(0, 0, 0),       /* 19 COLOR_INACTIVECAPTIONTEXT */
    RGB(255, 255, 255), /* 20 COLOR_BTNHIGHLIGHT */
};

static const char *const k_sys_color_names[21] = {
    "Scrollbar", "Background", "ActiveTitle", "InactiveTitle", "Menu",
    "Window", "WindowFrame", "MenuText", "WindowText", "TitleText",
    "ActiveBorder", "InactiveBorder", "AppWorkspace", "Hilight", "HilightText",
    "ButtonFace", "ButtonShadow", "GrayText", "ButtonText", "InactiveTitleText",
    "ButtonHilight",
};

static time_t g_last_win_ini_mtime = 0;
static time_t g_last_win_ini_check = 0;

static void get_win_ini_path(char *out, size_t out_sz) {
    char dir[512] = {0};
    GetWindowsDirectory(dir, (UINT)sizeof(dir));
    snprintf(out, out_sz, "%s/win.ini", dir[0] ? dir : "/tmp/wynland");
}

static int load_sys_colors_from_ini(void) {
    int changed = 0;
    char buf[64];
    for (int i = 0; i < 21; ++i) {
        buf[0] = '\0';
        GetProfileString("colors", k_sys_color_names[i], "", buf, (int)sizeof(buf));
        int r = 0, g = 0, b = 0;
        if (sscanf(buf, "%d %d %d", &r, &g, &b) == 3) {
            if (r < 0) r = 0;
            if (r > 255) r = 255;
            if (g < 0) g = 0;
            if (g > 255) g = 255;
            if (b < 0) b = 0;
            if (b > 255) b = 255;
            COLORREF c = RGB(r, g, b);
            if (g_sys_colors[i] != c) {
                g_sys_colors[i] = c;
                changed = 1;
            }
        }
    }
    char path[512];
    get_win_ini_path(path, sizeof(path));
    struct stat st;
    if (stat(path, &st) == 0) g_last_win_ini_mtime = st.st_mtime;
    return changed;
}

static void set_syscol(cairo_t *cr, int idx) {
    double r, g, b;
    wyn_colorref_to_rgb(GetSysColor(idx), &r, &g, &b);
    cairo_set_source_rgb(cr, r, g, b);
}

DWORD GetSysColor(int nIndex) {
    if (nIndex >= 0 && nIndex < 21) return g_sys_colors[nIndex];
    return RGB(192, 192, 192);
}

int GetSystemMetrics(int nIndex) {
    int sw = 1024, sh = 768;
    wyn_be_get_screen_size(&sw, &sh);
    switch (nIndex) {
        case SM_CXSCREEN:     return sw;
        case SM_CYSCREEN:     return sh;
        case SM_CXVSCROLL:    return 16;
        case SM_CYVSCROLL:    return 16;
        case SM_CXHSCROLL:    return 16;
        case SM_CYHSCROLL:    return 16;
        case SM_CYCAPTION:    return 0; /* Host WM draws caption in standalone mode */
        case SM_CXBORDER:     return 1;
        case SM_CYBORDER:     return 1;
        case SM_CXDLGFRAME:   return 3;
        case SM_CYDLGFRAME:   return 3;
        case SM_CXFRAME:      return 4;
        case SM_CYFRAME:      return 4;
        case SM_CXSIZE:       return 18;
        case SM_CYSIZE:       return 18;
        case SM_CXICON:       return 32;
        case SM_CYICON:       return 32;
        case SM_CXCURSOR:     return 32;
        case SM_CYCURSOR:     return 32;
        case SM_CYMENU:       return WYN_MENU_HEIGHT;
        case SM_CXFULLSCREEN: return sw;
        case SM_CYFULLSCREEN: return sh;
        case SM_MOUSEPRESENT: return 1;
        default:              return 0;
    }
}

/* ---- Rect helpers ---- */
void SetRect(LPRECT lprc, int xLeft, int yTop, int xRight, int yBottom) {
    if (!lprc) return;
    lprc->left = xLeft;
    lprc->top = yTop;
    lprc->right = xRight;
    lprc->bottom = yBottom;
}

BOOL PtInRect(const RECT *lprc, POINT pt) {
    if (!lprc) return FALSE;
    return pt.x >= lprc->left && pt.x < lprc->right && pt.y >= lprc->top && pt.y < lprc->bottom;
}

BOOL IntersectRect(LPRECT lprcDst, const RECT *lprcSrc1, const RECT *lprcSrc2) {
    if (!lprcDst || !lprcSrc1 || !lprcSrc2) return FALSE;
    int l = lprcSrc1->left > lprcSrc2->left ? lprcSrc1->left : lprcSrc2->left;
    int t = lprcSrc1->top > lprcSrc2->top ? lprcSrc1->top : lprcSrc2->top;
    int r = lprcSrc1->right < lprcSrc2->right ? lprcSrc1->right : lprcSrc2->right;
    int b = lprcSrc1->bottom < lprcSrc2->bottom ? lprcSrc1->bottom : lprcSrc2->bottom;
    if (l >= r || t >= b) {
        SetRect(lprcDst, 0, 0, 0, 0);
        return FALSE;
    }
    SetRect(lprcDst, l, t, r, b);
    return TRUE;
}

BOOL InflateRect(LPRECT lprc, int dx, int dy) {
    if (!lprc) return FALSE;
    lprc->left -= dx;
    lprc->right += dx;
    lprc->top -= dy;
    lprc->bottom += dy;
    return TRUE;
}

BOOL OffsetRect(LPRECT lprc, int dx, int dy) {
    if (!lprc) return FALSE;
    lprc->left += dx;
    lprc->right += dx;
    lprc->top += dy;
    lprc->bottom += dy;
    return TRUE;
}

BOOL AdjustWindowRect(LPRECT lprc, DWORD dwStyle, BOOL bMenu) {
    if (!lprc) return FALSE;
    int bx = (dwStyle & WS_THICKFRAME) ? 4 : ((dwStyle & WS_BORDER) ? 1 : 0);
    int top = bx;
    if ((dwStyle & WS_CAPTION) == WS_CAPTION) top += 20;
    if (bMenu) top += 18;
    lprc->left -= bx;
    lprc->right += bx;
    lprc->top -= top;
    lprc->bottom += bx;
    return TRUE;
}

/* ---- Window helpers ---- */
WynWindow *wyn_get_window(HWND hwnd) {
    return wyn_handle_get(hwnd, WYN_OBJ_WINDOW);
}

int wyn_is_top_level(HWND hwnd) {
    WynWindow *w = wyn_get_window(hwnd);
    return w ? w->is_top_level : 0;
}

static WynWndClass *find_class(const char *name) {
    for (WynWndClass *c = g_classes; c; c = c->next) {
        if (strcasecmp(c->name, name) == 0) return c;
    }
    return NULL;
}

static void update_client_metrics(WynWindow *win) {
    int mh = wyn_menu_bar_height(win);
    if (win->is_top_level) {
        /* Host WM draws the title bar/frame; our framebuffer holds menu bar + client. */
        win->client_x = 0;
        win->client_y = mh;
        win->client_w = win->w > 0 ? win->w : 1;
        win->client_h = (win->h - mh) > 0 ? (win->h - mh) : 1;
    } else if (win->is_dialog) {
        /* Modal dialogs use their own host window; client starts at (0,0). */
        win->client_x = 0;
        win->client_y = 0;
        win->client_w = win->w > 0 ? win->w : 1;
        win->client_h = win->h > 0 ? win->h : 1;
    } else {
        WynWindow *par = win->parent ? wyn_get_window(win->parent) : NULL;
        if (par && par->wndclass && strcasecmp(par->wndclass->name, "mdiclient") == 0) {
            int has_v = (win->sb_vmax > win->sb_vmin);
            int has_h = (win->sb_hmax > win->sb_hmin);
            win->client_x = 4;
            win->client_y = 23;
            win->client_w = win->w - 8 - (has_v ? 16 : 0);
            win->client_h = win->h - 27 - (has_h ? 16 : 0);
            if (win->client_w < 1) win->client_w = 1;
            if (win->client_h < 1) win->client_h = 1;
        } else {
            win->client_x = 0;
            win->client_y = 0;
            win->client_w = win->w;
            win->client_h = win->h;
        }
    }
}

static void fill_fb_background(WynWindow *top) {
    if (!top || !top->fb) return;
    COLORREF col = RGB(192, 192, 192);
    if (top->wndclass && top->wndclass->hbr_bg) {
        HBRUSH hb = top->wndclass->hbr_bg;
        WynBrushObj *bo = wyn_handle_get(hb, WYN_OBJ_BRUSH);
        if (bo && bo->style == BS_SOLID) {
            col = bo->color;
        } else if (hb > 0 && hb < 32 && !bo) {
            col = GetSysColor((int)(hb - 1));
        }
    }
    double r, g, b;
    wyn_colorref_to_rgb(col, &r, &g, &b);
    cairo_t *cr = cairo_create(top->fb);
    cairo_set_source_rgb(cr, r, g, b);
    cairo_paint(cr);
    cairo_destroy(cr);
}

static void ensure_top_fb(WynWindow *top) {
    if (!top || !top->is_top_level) return;
    int w = top->w > 0 ? top->w : 1;
    int h = top->h > 0 ? top->h : 1;
    if (top->fb) {
        if (cairo_image_surface_get_width(top->fb) == w &&
            cairo_image_surface_get_height(top->fb) == h) {
            return;
        }
        cairo_surface_destroy(top->fb);
    }
    top->fb = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    fill_fb_background(top);
    wyn_gdi_sync_window_dcs();
}

/* ---- Message queue ---- */
static void queue_push(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    int next = (g_q_tail + 1) % WYN_MAX_QUEUE;
    if (next == g_q_head) return;
    g_queue[g_q_tail].hwnd = hwnd;
    g_queue[g_q_tail].message = msg;
    g_queue[g_q_tail].wParam = wp;
    g_queue[g_q_tail].lParam = lp;
    g_queue[g_q_tail].time = GetTickCount();
    g_queue[g_q_tail].pt.x = g_cursor_sx;
    g_queue[g_q_tail].pt.y = g_cursor_sy;
    g_q_tail = next;
}

static int queue_pop(LPMSG out, int remove) {
    if (g_q_head == g_q_tail) return 0;
    *out = g_queue[g_q_head];
    if (remove) g_q_head = (g_q_head + 1) % WYN_MAX_QUEUE;
    return 1;
}

/* ---- Menu implementation ---- */
WynMenuObj *wyn_get_menu_obj(HMENU hmenu) {
    return wyn_handle_get(hmenu, WYN_OBJ_MENU);
}

static HMENU build_menu_recursive(const WynMenuResource *res, size_t start, size_t count, int is_popup) {
    WynMenuObj *m = calloc(1, sizeof(*m));
    m->is_popup = is_popup;
    WynMenuNode **tail = &m->items;
    for (size_t i = 0; i < count; ++i) {
        const WynMenuItemDef *def = &res->items[start + i];
        WynMenuNode *node = calloc(1, sizeof(*node));
        node->text = def->text ? strdup(def->text) : NULL;
        node->id = def->id;
        node->flags = def->flags;
        if ((def->flags & MF_POPUP) && def->child_count > 0) {
            node->submenu = build_menu_recursive(res, def->child_start, def->child_count, 1);
        }
        *tail = node;
        tail = &node->next;
    }
    return wyn_handle_alloc(WYN_OBJ_MENU, m);
}

HMENU LoadMenu(HINSTANCE hInstance, LPCSTR lpMenuName) {
    const WynResourceTable *rt = wyn_get_module_resources(hInstance);
    if (!rt) return 0;
    for (size_t i = 0; i < rt->menu_count; ++i) {
        const WynMenuResource *mr = &rt->menus[i];
        int match = IS_INTRESOURCE(lpMenuName)
            ? (mr->name == NULL && mr->id == (WORD)(uintptr_t)lpMenuName)
            : (mr->name != NULL && strcasecmp(mr->name, lpMenuName) == 0);
        if (match) {
            return build_menu_recursive(mr, mr->root_start, mr->root_count, 0);
        }
    }
    return 0;
}

BOOL SetMenu(HWND hWnd, HMENU hMenu) {
    WynWindow *win = wyn_get_window(hWnd);
    if (!win) return FALSE;
    win->hmenu = hMenu;
    update_client_metrics(win);
    InvalidateRect(hWnd, NULL, TRUE);
    return TRUE;
}

HMENU GetMenu(HWND hWnd) {
    WynWindow *win = wyn_get_window(hWnd);
    return win ? win->hmenu : 0;
}

static WynMenuNode *find_menu_item_by_id(WynMenuObj *m, UINT id);
static WynMenuNode *get_menu_node_at(WynMenuObj *m, int index);

HMENU GetSubMenu(HMENU hMenu, int nPos) {
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    WynMenuNode *n = get_menu_node_at(m, nPos);
    return (n && n->submenu) ? n->submenu : 0;
}

HMENU GetSystemMenu(HWND hWnd, BOOL bRevert) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    if (bRevert && w->hsysmenu) {
        DestroyMenu(w->hsysmenu);
        w->hsysmenu = 0;
    }
    if (!w->hsysmenu) {
        WynMenuObj *m = calloc(1, sizeof(*m));
        m->is_popup = 1;
        w->hsysmenu = wyn_handle_alloc(WYN_OBJ_MENU, m);
    }
    return w->hsysmenu;
}

BOOL InsertMenu(HMENU hMenu, UINT uPosition, UINT uFlags, UINT uIDNewItem, LPCSTR lpNewItem) {
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    if (!m) return FALSE;
    WynMenuNode *node = calloc(1, sizeof(*node));
    node->flags = uFlags;
    node->id = (uFlags & MF_POPUP) ? 0 : uIDNewItem;
    if (uFlags & MF_POPUP) node->submenu = (HMENU)uIDNewItem;
    if (lpNewItem && !(uFlags & MF_SEPARATOR)) node->text = strdup(lpNewItem);
    if (uFlags & MF_BYPOSITION) {
        if (uPosition == 0 || !m->items) {
            node->next = m->items;
            m->items = node;
            return TRUE;
        }
        WynMenuNode *cur = m->items;
        for (UINT i = 1; i < uPosition && cur->next; ++i) cur = cur->next;
        node->next = cur->next;
        cur->next = node;
        return TRUE;
    }
    WynMenuNode **pp = &m->items;
    while (*pp && (*pp)->id != uPosition) pp = &(*pp)->next;
    node->next = *pp;
    *pp = node;
    return TRUE;
}

BOOL AppendMenu(HMENU hMenu, UINT uFlags, UINT uIDNewItem, LPCSTR lpNewItem) {
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    if (!m) return FALSE;
    WynMenuNode *node = calloc(1, sizeof(*node));
    node->flags = uFlags;
    node->id = (uFlags & MF_POPUP) ? 0 : uIDNewItem;
    node->submenu = (uFlags & MF_POPUP) ? (HMENU)uIDNewItem : 0;
    node->text = (!(uFlags & MF_SEPARATOR) && lpNewItem) ? strdup(lpNewItem) : NULL;
    WynMenuNode **tail = &m->items;
    while (*tail) tail = &(*tail)->next;
    *tail = node;
    return TRUE;
}

BOOL ModifyMenu(HMENU hMenu, UINT uPosition, UINT uFlags, UINT uIDNewItem, LPCSTR lpNewItem) {
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    if (!m) return FALSE;
    WynMenuNode *n = (uFlags & MF_BYPOSITION)
        ? get_menu_node_at(m, (int)uPosition)
        : find_menu_item_by_id(m, uPosition);
    if (!n) return FALSE;
    n->id = uIDNewItem;
    n->flags = uFlags & ~(MF_BYPOSITION | MF_BYCOMMAND);
    free(n->text);
    n->text = lpNewItem ? strdup(lpNewItem) : NULL;
    return TRUE;
}

BOOL DeleteMenu(HMENU hMenu, UINT uPosition, UINT uFlags) {
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    if (!m) return FALSE;
    WynMenuNode **pp = &m->items;
    int idx = 0;
    while (*pp) {
        WynMenuNode *cur = *pp;
        int match = (uFlags & MF_BYPOSITION) ? (idx == (int)uPosition) : (cur->id == uPosition);
        if (match) {
            *pp = cur->next;
            free(cur->text);
            free(cur);
            return TRUE;
        }
        pp = &cur->next;
        idx++;
    }
    return FALSE;
}

static void free_menu_nodes(WynMenuNode *n) {
    while (n) {
        WynMenuNode *next = n->next;
        if (n->submenu) DestroyMenu(n->submenu);
        free(n->text);
        free(n);
        n = next;
    }
}

BOOL DestroyMenu(HMENU hMenu) {
    WynMenuObj *m = wyn_handle_get(hMenu, WYN_OBJ_MENU);
    if (!m) return FALSE;
    free_menu_nodes(m->items);
    free(m);
    wyn_handle_free(hMenu);
    return TRUE;
}

static WynMenuNode *find_menu_item_by_id(WynMenuObj *m, UINT id) {
    if (!m) return NULL;
    for (WynMenuNode *n = m->items; n; n = n->next) {
        if (!(n->flags & MF_POPUP) && n->id == id) return n;
        if (n->submenu) {
            WynMenuNode *sub = find_menu_item_by_id(wyn_get_menu_obj(n->submenu), id);
            if (sub) return sub;
        }
    }
    return NULL;
}

DWORD CheckMenuItem(HMENU hMenu, UINT uIDCheckItem, UINT uCheck) {
    WynMenuNode *n = find_menu_item_by_id(wyn_get_menu_obj(hMenu), uIDCheckItem);
    if (!n) return 0xFFFFFFFFU;
    DWORD prev = (n->flags & MF_CHECKED) ? MF_CHECKED : MF_UNCHECKED;
    if (uCheck & MF_CHECKED) n->flags |= MF_CHECKED;
    else n->flags &= ~MF_CHECKED;
    return prev;
}

BOOL EnableMenuItem(HMENU hMenu, UINT uIDEnableItem, UINT uEnable) {
    WynMenuNode *n = find_menu_item_by_id(wyn_get_menu_obj(hMenu), uIDEnableItem);
    if (!n) return FALSE;
    if (uEnable & (MF_GRAYED | MF_DISABLED)) n->flags |= MF_GRAYED;
    else n->flags &= ~(MF_GRAYED | MF_DISABLED);
    return TRUE;
}

HMENU CreatePopupMenu(void) {
    WynMenuObj *m = calloc(1, sizeof(*m));
    if (!m) return 0;
    m->is_popup = 1;
    return wyn_handle_alloc(WYN_OBJ_MENU, m);
}

BOOL DrawMenuBar(HWND hWnd) {
    InvalidateRect(hWnd, NULL, FALSE);
    return TRUE;
}

UINT GetMenuState(HMENU hMenu, UINT uId, UINT uFlags) {
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    if (!m) return (UINT)-1;
    WynMenuNode *n = (uFlags & MF_BYPOSITION)
        ? get_menu_node_at(m, (int)uId)
        : find_menu_item_by_id(m, uId);
    if (!n) return (UINT)-1;
    if ((n->flags & MF_POPUP) || n->submenu) {
        int cnt = 0;
        WynMenuObj *sub = wyn_get_menu_obj(n->submenu);
        for (WynMenuNode *sn = sub ? sub->items : NULL; sn; sn = sn->next) cnt++;
        if (cnt > 255) cnt = 255;
        return (UINT)(((UINT)cnt << 8) | (n->flags & 0xFFU));
    }
    return n->flags & ~(MF_BYPOSITION | MF_BYCOMMAND);
}

UINT GetMenuItemID(HMENU hMenu, int nPos) {
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    WynMenuNode *n = get_menu_node_at(m, nPos);
    if (!n || (n->flags & MF_POPUP) || n->submenu) return (UINT)-1;
    return n->id;
}

int GetMenuString(HMENU hMenu, UINT uIDItem, LPSTR lpString, int nMaxCount, UINT uFlag) {
    if (!lpString || nMaxCount <= 0) return 0;
    lpString[0] = '\0';
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    if (!m) return 0;
    WynMenuNode *n = (uFlag & MF_BYPOSITION)
        ? get_menu_node_at(m, (int)uIDItem)
        : find_menu_item_by_id(m, uIDItem);
    if (!n || !n->text) return 0;
    int len = (int)strlen(n->text);
    if (len >= nMaxCount) len = nMaxCount - 1;
    memcpy(lpString, n->text, (size_t)len);
    lpString[len] = '\0';
    return len;
}

int wyn_menu_bar_height(WynWindow *win) {
    return (win && win->is_top_level && win->hmenu) ? WYN_MENU_HEIGHT : 0;
}

static int menu_item_label_width(const char *txt) {
    if (!txt) return 12;
    int len = 0;
    for (const char *p = txt; *p; ++p) {
        if (*p != '&') len++;
    }
    return len * 8 + 14;
}

int wyn_menu_hit_bar(WynWindow *win, int mx, int my) {
    if (!win || !win->hmenu || my < 0 || my >= WYN_MENU_HEIGHT) return -1;
    WynMenuObj *m = wyn_get_menu_obj(win->hmenu);
    if (!m) return -1;
    int x = 2;
    int idx = 0;
    for (WynMenuNode *n = m->items; n; n = n->next, ++idx) {
        int iw = menu_item_label_width(n->text);
        if (mx >= x && mx < x + iw) return idx;
        x += iw;
    }
    return -1;
}

static WynMenuNode *get_menu_node_at(WynMenuObj *m, int index) {
    int i = 0;
    for (WynMenuNode *n = m ? m->items : NULL; n; n = n->next, ++i) {
        if (i == index) return n;
    }
    return NULL;
}

static void measure_menu_popup(WynMenuObj *sub, int *out_w, int *out_h) {
    int max_w = 100;
    int h = 4;
    for (WynMenuNode *n = sub ? sub->items : NULL; n; n = n->next) {
        if (n->flags & MF_SEPARATOR) {
            h += 7;
        } else {
            int lw = menu_item_label_width(n->text) + 28;
            const char *tab = n->text ? strchr(n->text, '\t') : NULL;
            if (tab) lw += 24;
            if (lw > max_w) max_w = lw;
            h += 18;
        }
    }
    if (out_w) *out_w = max_w;
    if (out_h) *out_h = h;
}

static void draw_menu_popup_list(cairo_t *cr, WynMenuObj *sub, int px, int py, int pw, int ph, int hover_idx) {
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_rectangle(cr, px, py, pw, ph);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_rectangle(cr, px + 0.5, py + 0.5, pw - 1, ph - 1);
    cairo_stroke(cr);

    int iy = py + 2;
    int sidx = 0;
    for (WynMenuNode *sn = sub ? sub->items : NULL; sn; sn = sn->next, ++sidx) {
        if (sn->flags & MF_SEPARATOR) {
            cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
            cairo_move_to(cr, px + 1, iy + 3.5);
            cairo_line_to(cr, px + pw - 1, iy + 3.5);
            cairo_stroke(cr);
            iy += 7;
        } else {
            int hov = (sidx == hover_idx && !(sn->flags & MF_GRAYED));
            if (hov) {
                cairo_set_source_rgb(cr, 0.0, 0.0, 0.5);
                cairo_rectangle(cr, px + 1, iy, pw - 2, 18);
                cairo_fill(cr);
            }
            COLORREF col = (sn->flags & MF_GRAYED) ? RGB(128, 128, 128)
                         : (hov ? RGB(255, 255, 255) : RGB(0, 0, 0));
            if (sn->flags & MF_CHECKED) {
                double r, g, b;
                wyn_colorref_to_rgb(col, &r, &g, &b);
                cairo_set_source_rgb(cr, r, g, b);
                cairo_set_line_width(cr, 1.5);
                cairo_move_to(cr, px + 5, iy + 9);
                cairo_line_to(cr, px + 8, iy + 13);
                cairo_line_to(cr, px + 13, iy + 5);
                cairo_stroke(cr);
                cairo_set_line_width(cr, 1.0);
            }
            char left[128], right[64];
            right[0] = '\0';
            const char *tab = sn->text ? strchr(sn->text, '\t') : NULL;
            if (tab) {
                size_t ll = (size_t)(tab - sn->text);
                if (ll >= sizeof(left)) ll = sizeof(left) - 1;
                memcpy(left, sn->text, ll);
                left[ll] = '\0';
                snprintf(right, sizeof(right), "%s", tab + 1);
            } else {
                snprintf(left, sizeof(left), "%s", sn->text ? sn->text : "");
            }
            wyn_draw_text_with_mnemonic(cr, left, px + 18, iy + 2, col, 0);
            if (right[0]) {
                int rw = (int)strlen(right) * 7;
                wyn_draw_text_with_mnemonic(cr, right, px + pw - rw - 10, iy + 2, col, 0);
            }
            iy += 18;
        }
    }
}

static int hit_menu_popup_list(WynMenuObj *sub, int px, int py, int pw, int ph,
                               int mx, int my, UINT *out_cmd, int *out_grayed) {
    if (!sub || ph <= 0) return -1;
    if (mx < px || mx >= px + pw || my < py || my >= py + ph) return -1;
    int iy = py + 2;
    int sidx = 0;
    for (WynMenuNode *sn = sub->items; sn; sn = sn->next, ++sidx) {
        int ih = (sn->flags & MF_SEPARATOR) ? 7 : 18;
        if (my >= iy && my < iy + ih) {
            if (sn->flags & MF_SEPARATOR) return -1;
            if (out_cmd) *out_cmd = sn->id;
            if (out_grayed) *out_grayed = (sn->flags & MF_GRAYED) ? 1 : 0;
            return sidx;
        }
        iy += ih;
    }
    return -1;
}

static void compute_popup_geom(WynWindow *win, int active_idx) {
    WynMenuObj *m = wyn_get_menu_obj(win->hmenu);
    int x = 2;
    int idx = 0;
    WynMenuNode *top = NULL;
    for (WynMenuNode *n = m ? m->items : NULL; n; n = n->next, ++idx) {
        if (idx == active_idx) {
            top = n;
            break;
        }
        x += menu_item_label_width(n->text);
    }
    if (!top || !top->submenu) {
        g_menu_popup_h = 0;
        return;
    }
    WynMenuObj *sub = wyn_get_menu_obj(top->submenu);
    int max_w = 100, h = 0;
    measure_menu_popup(sub, &max_w, &h);
    if (x + max_w > win->w) x = win->w - max_w;
    if (x < 0) x = 0;
    g_menu_popup_x = x;
    g_menu_popup_y = WYN_MENU_HEIGHT - 1;
    g_menu_popup_w = max_w;
    g_menu_popup_h = h;
}

void wyn_menu_draw_bar(cairo_t *cr, WynWindow *win, int active_idx) {
    if (!win || !win->hmenu) return;
    WynMenuObj *m = wyn_get_menu_obj(win->hmenu);
    if (!m) return;

    cairo_save(cr);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_rectangle(cr, 0, 0, win->w, WYN_MENU_HEIGHT);
    cairo_fill(cr);

    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, 0, WYN_MENU_HEIGHT - 0.5);
    cairo_line_to(cr, win->w, WYN_MENU_HEIGHT - 0.5);
    cairo_stroke(cr);

    int x = 2;
    int idx = 0;
    for (WynMenuNode *n = m->items; n; n = n->next, ++idx) {
        int iw = menu_item_label_width(n->text);
        int selected = (idx == active_idx);
        if (selected) {
            cairo_set_source_rgb(cr, 0.0, 0.0, 0.5);
            cairo_rectangle(cr, x, 0, iw, WYN_MENU_HEIGHT - 1);
            cairo_fill(cr);
        }
        wyn_draw_text_with_mnemonic(cr, n->text ? n->text : "", x + 7, 2,
                                    selected ? RGB(255, 255, 255) : RGB(0, 0, 0), 0);
        x += iw;
    }

    if (active_idx >= 0) {
        compute_popup_geom(win, active_idx);
        WynMenuNode *top = get_menu_node_at(m, active_idx);
        if (top && top->submenu && g_menu_popup_h > 0) {
            WynMenuObj *sub = wyn_get_menu_obj(top->submenu);
            draw_menu_popup_list(cr, sub, g_menu_popup_x, g_menu_popup_y,
                                 g_menu_popup_w, g_menu_popup_h, g_menu_hover_idx);
        }
    }
    cairo_restore(cr);
}

static int hit_popup_item(WynWindow *win, int mx, int my, UINT *out_cmd, int *out_grayed) {
    if (g_active_menu_idx < 0 || g_menu_popup_h <= 0) return -1;
    WynMenuObj *m = wyn_get_menu_obj(win->hmenu);
    WynMenuNode *top = get_menu_node_at(m, g_active_menu_idx);
    if (!top || !top->submenu) return -1;
    WynMenuObj *sub = wyn_get_menu_obj(top->submenu);
    return hit_menu_popup_list(sub, g_menu_popup_x, g_menu_popup_y,
                               g_menu_popup_w, g_menu_popup_h, mx, my, out_cmd, out_grayed);
}

static void present_popup_surface(WynWindow *host, cairo_surface_t *surf) {
    if (!host || !surf) return;
    cairo_surface_flush(surf);
    const uint32_t *px = (const uint32_t *)cairo_image_surface_get_data(surf);
    int w = cairo_image_surface_get_width(surf);
    int h = cairo_image_surface_get_height(surf);
    int stride = cairo_image_surface_get_stride(surf);
    if (host->is_dialog) {
        if (host->modeless_slot > 0) wyn_be_present_modeless_dialog(host->modeless_slot - 1, px, w, h, stride);
        else wyn_be_present_dialog(px, w, h, stride);
    } else {
        wyn_be_present(px, w, h, stride);
    }
}

static void draw_builtin_control(cairo_t *cr, WynWindow *win, int ox, int oy);
static void render_dialog_window(WynWindow *dlg);
HWND wyn_get_active_window(void);

BOOL TrackPopupMenu(HMENU hMenu, UINT uFlags, int x, int y, int nReserved,
                    HWND hWnd, const RECT *prcRect) {
    (void)nReserved; (void)prcRect;
    WynMenuObj *sub = wyn_get_menu_obj(hMenu);
    if (!sub || !sub->items) return FALSE;

    WynWindow *host = hWnd ? wyn_get_window(hWnd) : NULL;
    while (host && !host->is_top_level && !host->is_dialog && host->parent) {
        host = wyn_get_window(host->parent);
    }
    if (!host) host = g_modal_dialog ? g_modal_dialog : g_top_window;
    if (!host || !host->fb) return FALSE;

    if (hWnd) SendMessage(hWnd, WM_INITMENUPOPUP, (WPARAM)hMenu, 0);

    int pw = 100, ph = 0;
    measure_menu_popup(sub, &pw, &ph);
    if (ph <= 4) return FALSE;

    int fw = cairo_image_surface_get_width(host->fb);
    int fh = cairo_image_surface_get_height(host->fb);
    POINT pt = { x, y };
    ScreenToClient(host->hwnd, &pt);
    int px = pt.x + host->client_x;
    int py = pt.y + host->client_y;
    if (uFlags & TPM_CENTERALIGN) px -= pw / 2;
    else if (uFlags & TPM_RIGHTALIGN) px -= pw;
    if (px + pw > fw) px = fw - pw;
    if (py + ph > fh) py = fh - ph;
    if (px < 0) px = 0;
    if (py < 0) py = 0;

    cairo_surface_t *snap = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, fw, fh);
    cairo_t *scr = cairo_create(snap);
    cairo_surface_flush(host->fb);
    cairo_set_source_surface(scr, host->fb, 0, 0);
    cairo_paint(scr);
    if (host->is_top_level) {
        for (WynWindow *c = host->first_child; c; c = c->next_sibling) {
            if (c->visible) draw_builtin_control(scr, c, host->client_x, host->client_y);
        }
        if (host->hmenu) wyn_menu_draw_bar(scr, host, -1);
    }
    cairo_destroy(scr);

    cairo_surface_t *comp = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, fw, fh);
    int hover = -1;
    int count = 0;
    for (WynMenuNode *n = sub->items; n; n = n->next) count++;

    #define REDRAW_POPUP() do { \
        cairo_t *_pcr = cairo_create(comp); \
        cairo_set_source_surface(_pcr, snap, 0, 0); \
        cairo_paint(_pcr); \
        draw_menu_popup_list(_pcr, sub, px, py, pw, ph, hover); \
        cairo_destroy(_pcr); \
        present_popup_surface(host, comp); \
    } while (0)

    REDRAW_POPUP();
    int done = 0;
    int selected = 0;
    UINT chosen_cmd = 0;
    int dragged = 0;

    while (!done) {
        WynBackendEvent ev;
        if (!wyn_be_wait_event(&ev, 16)) continue;
        int match = host->is_dialog
            ? ((host->modeless_slot > 0) ? (ev.modeless_slot == host->modeless_slot - 1)
                                         : (ev.is_dialog && ev.modeless_slot < 0))
            : (!ev.is_dialog && ev.modeless_slot < 0);
        if (ev.type == WYN_BE_QUIT) {
            done = 1;
            PostQuitMessage(0);
            break;
        }
        if (!match) continue;
        if (ev.type == WYN_BE_MOUSE_MOVE) {
            int nh = hit_menu_popup_list(sub, px, py, pw, ph, ev.x, ev.y, NULL, NULL);
            if (nh != hover) {
                hover = nh;
                if (hover >= 0) dragged = 1;
                REDRAW_POPUP();
            }
        } else if (ev.type == WYN_BE_MOUSE_DOWN) {
            UINT cmd = 0;
            int grayed = 0;
            int hit = hit_menu_popup_list(sub, px, py, pw, ph, ev.x, ev.y, &cmd, &grayed);
            if (hit >= 0 && !grayed && cmd != 0) {
                chosen_cmd = cmd;
                selected = 1;
            }
            done = 1;
        } else if (ev.type == WYN_BE_MOUSE_UP && dragged) {
            UINT cmd = 0;
            int grayed = 0;
            int hit = hit_menu_popup_list(sub, px, py, pw, ph, ev.x, ev.y, &cmd, &grayed);
            if (hit >= 0 && !grayed && cmd != 0) {
                chosen_cmd = cmd;
                selected = 1;
            }
            done = 1;
        } else if (ev.type == WYN_BE_KEY_DOWN) {
            if (ev.vk == VK_ESCAPE) {
                done = 1;
            } else if (ev.vk == VK_DOWN || ev.vk == VK_UP) {
                int dir = (ev.vk == VK_DOWN) ? 1 : -1;
                int cur = (hover < 0) ? (dir > 0 ? -1 : count) : hover;
                for (int step = 0; step < count; ++step) {
                    cur = (cur + dir + count) % count;
                    WynMenuNode *cand = get_menu_node_at(sub, cur);
                    if (cand && !(cand->flags & (MF_SEPARATOR | MF_GRAYED))) {
                        hover = cur;
                        REDRAW_POPUP();
                        break;
                    }
                }
            } else if (ev.vk == VK_RETURN && hover >= 0) {
                WynMenuNode *cand = get_menu_node_at(sub, hover);
                if (cand && !(cand->flags & (MF_SEPARATOR | MF_GRAYED)) && cand->id != 0) {
                    chosen_cmd = cand->id;
                    selected = 1;
                }
                done = 1;
            }
        }
    }

    #undef REDRAW_POPUP
    present_popup_surface(host, snap);
    cairo_surface_destroy(comp);
    cairo_surface_destroy(snap);
    if (host->is_top_level) wyn_present_top_window(host);
    else if (host->is_dialog) render_dialog_window(host);

    if (selected && chosen_cmd != 0) {
        if (uFlags & TPM_RETURNCMD) return (BOOL)chosen_cmd;
        queue_push(hWnd ? hWnd : host->hwnd, WM_COMMAND, (WPARAM)chosen_cmd, 0);
        return TRUE;
    }
    return FALSE;
}

void ShowScrollBar(HWND hWnd, int wBar, BOOL bShow) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return;
    DWORD bits = 0;
    if (wBar == SB_HORZ) bits = WS_HSCROLL;
    else if (wBar == SB_VERT) bits = WS_VSCROLL;
    else if (wBar == SB_BOTH) bits = WS_HSCROLL | WS_VSCROLL;
    if (!bits) return;
    if (bShow) w->style |= bits;
    else w->style &= ~bits;
    update_client_metrics(w);
    InvalidateRect(hWnd, NULL, TRUE);
}

/* ---- Standard controls & dialogs ---- */
/* ---- Interactive MDI drag / resize / restore state (never touches app cbWndExtra) ---- */
static HWND g_mdi_drag_hwnd = 0;
static HWND g_mdi_drag_client = 0;
static int  g_mdi_drag_mode = 0; /* 1=move, bitmask: 2=R, 4=B, 8=L, 16=T */
static int  g_mdi_drag_sx = 0, g_mdi_drag_sy = 0;
static int  g_mdi_drag_ox = 0, g_mdi_drag_oy = 0, g_mdi_drag_ow = 0, g_mdi_drag_oh = 0;

typedef struct WynLbLayout {
    int is_multi;
    int has_vsb;
    int has_hsb;
    int inner_w;
    int inner_h;
    int row_h;
    int col_w;
    int rows_per_col;
    int vis_cols;
    int total_cols;
    int max_top;
    int max_hpos;
    int vsb_track_len, vsb_thumb_len, vsb_thumb_y, vsb_travel;
    int hsb_track_len, hsb_thumb_len, hsb_thumb_x, hsb_travel;
} WynLbLayout;

static void lb_compute_layout(const WynWindow *lb, WynLbLayout *out) {
    memset(out, 0, sizeof(*out));
    if (!lb) return;
    int row_h = (lb->lb_item_h > 0) ? lb->lb_item_h : 16;
    int col_w = (lb->lb_col_w > 0) ? lb->lb_col_w : 120;
    int is_multi = (lb->style & LBS_MULTICOLUMN) != 0;
    int has_vsb = 0, has_hsb = 0;
    int inner_w = lb->w - 2;
    int inner_h = lb->h - 2;
    int rows_per_col = 1, vis_cols = 1, total_cols = 1, max_top = 0, max_hpos = 0;

    for (int pass = 0; pass < 2; ++pass) {
        inner_w = lb->w - (has_vsb ? 17 : 2);
        inner_h = lb->h - (has_hsb ? 17 : 2);
        if (inner_w < 1) inner_w = 1;
        if (inner_h < 1) inner_h = 1;
        rows_per_col = (inner_h - 2) / row_h;
        if (rows_per_col < 1) rows_per_col = 1;
        if (is_multi) {
            has_vsb = 0;
            total_cols = (lb->lb_count + rows_per_col - 1) / rows_per_col;
            if (total_cols < 1) total_cols = 1;
            vis_cols = inner_w / col_w;
            if (vis_cols < 1) vis_cols = 1;
            has_hsb = ((lb->style & WS_HSCROLL) && total_cols > vis_cols && lb->w >= 34 && lb->h >= 20);
            max_top = 0;
            max_hpos = total_cols - vis_cols;
            if (max_hpos < 0) max_hpos = 0;
        } else {
            has_vsb = ((lb->style & WS_VSCROLL) && lb->lb_count > rows_per_col && lb->h >= 34);
            has_hsb = ((lb->style & WS_HSCROLL) && lb->lb_hext > inner_w && lb->w >= 34 && lb->h >= 20);
            max_top = lb->lb_count - rows_per_col;
            if (max_top < 0) max_top = 0;
            max_hpos = lb->lb_hext - inner_w;
            if (max_hpos < 0) max_hpos = 0;
        }
    }

    inner_w = lb->w - (has_vsb ? 17 : 2);
    inner_h = lb->h - (has_hsb ? 17 : 2);
    if (inner_w < 1) inner_w = 1;
    if (inner_h < 1) inner_h = 1;

    out->is_multi = is_multi;
    out->has_vsb = has_vsb;
    out->has_hsb = has_hsb;
    out->inner_w = inner_w;
    out->inner_h = inner_h;
    out->row_h = row_h;
    out->col_w = col_w;
    out->rows_per_col = rows_per_col;
    out->vis_cols = vis_cols;
    out->total_cols = total_cols;
    out->max_top = max_top;
    out->max_hpos = max_hpos;

    if (has_vsb) {
        int bar_h = has_hsb ? (lb->h - 17) : (lb->h - 2);
        int track_len = bar_h - 32;
        if (track_len < 0) track_len = 0;
        int thumb_len = (track_len >= 14 && lb->lb_count > 0) ? (track_len * rows_per_col) / lb->lb_count : 0;
        if (track_len >= 14) {
            if (thumb_len < 14) thumb_len = 14;
            if (thumb_len > track_len) thumb_len = track_len;
        }
        int travel = track_len - thumb_len;
        int top = lb->lb_top;
        if (top < 0) top = 0;
        if (top > max_top) top = max_top;
        int off = (travel > 0 && max_top > 0) ? (top * travel) / max_top : 0;
        out->vsb_track_len = track_len;
        out->vsb_thumb_len = thumb_len;
        out->vsb_thumb_y = 1 + 16 + off;
        out->vsb_travel = travel;
    }

    if (has_hsb) {
        int bar_w = has_vsb ? (lb->w - 17) : (lb->w - 2);
        int track_len = bar_w - 32;
        if (track_len < 0) track_len = 0;
        int denom = is_multi ? total_cols : lb->lb_hext;
        int span = is_multi ? vis_cols : inner_w;
        int thumb_len = (track_len >= 14 && denom > 0) ? (track_len * span) / denom : 0;
        if (track_len >= 14) {
            if (thumb_len < 14) thumb_len = 14;
            if (thumb_len > track_len) thumb_len = track_len;
        }
        int travel = track_len - thumb_len;
        int hp = lb->lb_hpos;
        if (hp < 0) hp = 0;
        if (hp > max_hpos) hp = max_hpos;
        int off = (travel > 0 && max_hpos > 0) ? (hp * travel) / max_hpos : 0;
        out->hsb_track_len = track_len;
        out->hsb_thumb_len = thumb_len;
        out->hsb_thumb_x = 1 + 16 + off;
        out->hsb_travel = travel;
    }
}

static int lb_hit_row(const WynWindow *lb, int tx, int ty) {
    if (!lb || lb->lb_count <= 0) return -1;
    WynLbLayout l;
    lb_compute_layout(lb, &l);
    if (tx < 1 || tx >= 1 + l.inner_w || ty < 1 || ty >= 1 + l.inner_h) return -1;
    int row = (ty - 2) / l.row_h;
    if (row < 0 || row >= l.rows_per_col) return -1;
    int idx;
    if (l.is_multi) {
        int col = (tx - 1) / l.col_w + lb->lb_hpos;
        idx = col * l.rows_per_col + row;
    } else {
        idx = lb->lb_top + row;
    }
    return (idx >= 0 && idx < lb->lb_count) ? idx : -1;
}

static void lb_ensure_visible(WynWindow *lb, int idx) {
    if (!lb || idx < 0 || idx >= lb->lb_count) return;
    WynLbLayout l;
    lb_compute_layout(lb, &l);
    if (l.is_multi) {
        int col = idx / l.rows_per_col;
        if (col < lb->lb_hpos) lb->lb_hpos = col;
        else if (col >= lb->lb_hpos + l.vis_cols) lb->lb_hpos = col - l.vis_cols + 1;
        if (lb->lb_hpos < 0) lb->lb_hpos = 0;
        if (lb->lb_hpos > l.max_hpos) lb->lb_hpos = l.max_hpos;
    } else {
        if (idx < lb->lb_top) lb->lb_top = idx;
        else if (idx >= lb->lb_top + l.rows_per_col) lb->lb_top = idx - l.rows_per_col + 1;
        if (lb->lb_top < 0) lb->lb_top = 0;
        if (lb->lb_top > l.max_top) lb->lb_top = l.max_top;
    }
}

/* Interactive scrollbar thumb drag state (Win3.1 MDI child & listbox scrollbars). */
static HWND g_sb_drag_hwnd = 0;
static int  g_sb_drag_bar = -1; /* SB_HORZ or SB_VERT */
static int  g_sb_drag_start_px = 0;
static int  g_sb_drag_start_pos = 0;
static int  g_sb_drag_travel = 0;
static int  g_sb_drag_min = 0;
static int  g_sb_drag_max = 0;

static int mdi_has_vscroll(const WynWindow *mc) {
    return mc && (mc->sb_vmax > mc->sb_vmin);
}

static int mdi_has_hscroll(const WynWindow *mc) {
    return mc && (mc->sb_hmax > mc->sb_hmin);
}

static void mdi_update_client_rect(WynWindow *mc) {
    if (!mc) return;
    int has_v = mdi_has_vscroll(mc);
    int has_h = mdi_has_hscroll(mc);
    mc->client_x = 4;
    mc->client_y = 23;
    mc->client_w = mc->w - 8 - (has_v ? 16 : 0);
    mc->client_h = mc->h - 27 - (has_h ? 16 : 0);
    if (mc->client_w < 1) mc->client_w = 1;
    if (mc->client_h < 1) mc->client_h = 1;
}

typedef struct {
    int bx, by, bw, bh;
    int track_start, track_len;
    int thumb_start, thumb_len;
    int travel;
} MdiSbGeom;

static int mdi_sb_geom(const WynWindow *mc, int bar, MdiSbGeom *g) {
    int has_v = mdi_has_vscroll(mc);
    int has_h = mdi_has_hscroll(mc);
    if (bar == SB_VERT && !has_v) return 0;
    if (bar == SB_HORZ && !has_h) return 0;
    memset(g, 0, sizeof(*g));
    if (bar == SB_VERT) {
        g->bx = mc->w - 4 - 16;
        g->by = 23;
        g->bw = 16;
        g->bh = mc->h - 27 - (has_h ? 16 : 0);
        if (g->bh < 32) return 0;
        g->track_start = g->by + 16;
        g->track_len = g->bh - 32;
        int range = mc->sb_vmax - mc->sb_vmin;
        int page = mc->client_h > 0 ? mc->client_h : 1;
        g->thumb_len = (g->track_len >= 14) ? (g->track_len * page) / (range + page) : 0;
        if (g->track_len >= 14) {
            if (g->thumb_len < 14) g->thumb_len = 14;
            if (g->thumb_len > g->track_len) g->thumb_len = g->track_len;
        }
        g->travel = g->track_len - g->thumb_len;
        int off = (g->travel > 0 && range > 0) ? ((mc->sb_vpos - mc->sb_vmin) * g->travel) / range : 0;
        if (off < 0) off = 0;
        if (off > g->travel) off = g->travel;
        g->thumb_start = g->track_start + off;
    } else {
        g->bx = 4;
        g->by = mc->h - 4 - 16;
        g->bw = mc->w - 8 - (has_v ? 16 : 0);
        g->bh = 16;
        if (g->bw < 32) return 0;
        g->track_start = g->bx + 16;
        g->track_len = g->bw - 32;
        int range = mc->sb_hmax - mc->sb_hmin;
        int page = mc->client_w > 0 ? mc->client_w : 1;
        g->thumb_len = (g->track_len >= 14) ? (g->track_len * page) / (range + page) : 0;
        if (g->track_len >= 14) {
            if (g->thumb_len < 14) g->thumb_len = 14;
            if (g->thumb_len > g->track_len) g->thumb_len = g->track_len;
        }
        g->travel = g->track_len - g->thumb_len;
        int off = (g->travel > 0 && range > 0) ? ((mc->sb_hpos - mc->sb_hmin) * g->travel) / range : 0;
        if (off < 0) off = 0;
        if (off > g->travel) off = g->travel;
        g->thumb_start = g->track_start + off;
    }
    return 1;
}

static void mdi_draw_sb_arrow(cairo_t *cr, int ax, int ay, int dir) {
    /* dir: 0=up, 1=down, 2=left, 3=right */
    cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
    cairo_rectangle(cr, ax, ay, 16, 16);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_set_line_width(cr, 1.0);
    cairo_rectangle(cr, ax + 0.5, ay + 0.5, 15, 15);
    cairo_stroke(cr);
    wyn_draw_bevel(cr, ax + 1, ay + 1, 14, 14, 1, 1);
    cairo_set_source_rgb(cr, 0, 0, 0);
    if (dir == 0) {
        cairo_move_to(cr, ax + 8, ay + 5);
        cairo_line_to(cr, ax + 12, ay + 10);
        cairo_line_to(cr, ax + 4, ay + 10);
    } else if (dir == 1) {
        cairo_move_to(cr, ax + 4, ay + 6);
        cairo_line_to(cr, ax + 12, ay + 6);
        cairo_line_to(cr, ax + 8, ay + 11);
    } else if (dir == 2) {
        cairo_move_to(cr, ax + 5, ay + 8);
        cairo_line_to(cr, ax + 10, ay + 4);
        cairo_line_to(cr, ax + 10, ay + 12);
    } else {
        cairo_move_to(cr, ax + 11, ay + 8);
        cairo_line_to(cr, ax + 6, ay + 4);
        cairo_line_to(cr, ax + 6, ay + 12);
    }
    cairo_close_path(cr);
    cairo_fill(cr);
}

static void mdi_draw_scrollbars(cairo_t *cr, const WynWindow *mc, int mx, int my) {
    int has_v = mdi_has_vscroll(mc);
    int has_h = mdi_has_hscroll(mc);
    if (!has_v && !has_h) return;
    MdiSbGeom g;
    cairo_save(cr);
    cairo_set_line_width(cr, 1.0);
    if (has_v && mdi_sb_geom(mc, SB_VERT, &g)) {
        int sx = mx + g.bx, sy = my + g.by;
        cairo_set_source_rgb(cr, 0.878, 0.878, 0.878);
        cairo_rectangle(cr, sx, sy, g.bw, g.bh);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_rectangle(cr, sx + 0.5, sy + 0.5, g.bw - 1, g.bh - 1);
        cairo_stroke(cr);
        mdi_draw_sb_arrow(cr, sx, sy, 0);
        mdi_draw_sb_arrow(cr, sx, sy + g.bh - 16, 1);
        if (g.thumb_len > 0) {
            int ty = my + g.thumb_start;
            cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
            cairo_rectangle(cr, sx + 1, ty, g.bw - 2, g.thumb_len);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_rectangle(cr, sx + 0.5, ty + 0.5, g.bw - 1, g.thumb_len - 1);
            cairo_stroke(cr);
            wyn_draw_bevel(cr, sx + 1, ty + 1, g.bw - 2, g.thumb_len - 2, 1, 1);
        }
    }
    if (has_h && mdi_sb_geom(mc, SB_HORZ, &g)) {
        int sx = mx + g.bx, sy = my + g.by;
        cairo_set_source_rgb(cr, 0.878, 0.878, 0.878);
        cairo_rectangle(cr, sx, sy, g.bw, g.bh);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_rectangle(cr, sx + 0.5, sy + 0.5, g.bw - 1, g.bh - 1);
        cairo_stroke(cr);
        mdi_draw_sb_arrow(cr, sx, sy, 2);
        mdi_draw_sb_arrow(cr, sx + g.bw - 16, sy, 3);
        if (g.thumb_len > 0) {
            int tx = mx + g.thumb_start;
            cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
            cairo_rectangle(cr, tx, sy + 1, g.thumb_len, g.bh - 2);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_rectangle(cr, tx + 0.5, sy + 0.5, g.thumb_len - 1, g.bh - 1);
            cairo_stroke(cr);
            wyn_draw_bevel(cr, tx + 1, sy + 1, g.thumb_len - 2, g.bh - 2, 1, 1);
        }
    }
    if (has_v && has_h && mc->w > 26 && mc->h > 46) {
        int kx = mx + mc->w - 4 - 16;
        int ky = my + mc->h - 4 - 16;
        cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
        cairo_rectangle(cr, kx, ky, 16, 16);
        cairo_fill(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_rectangle(cr, kx + 0.5, ky + 0.5, 15, 15);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}

typedef struct {
    HWND hwnd;
    int  nx, ny, nw, nh;
} MdiSavedRect;
static MdiSavedRect g_mdi_saved[64];

static void mdi_save_rect(WynWindow *mc) {
    for (int i = 0; i < 64; ++i) {
        if (g_mdi_saved[i].hwnd == mc->hwnd || g_mdi_saved[i].hwnd == 0) {
            g_mdi_saved[i].hwnd = mc->hwnd;
            g_mdi_saved[i].nx = mc->x;
            g_mdi_saved[i].ny = mc->y;
            g_mdi_saved[i].nw = mc->w;
            g_mdi_saved[i].nh = mc->h;
            return;
        }
    }
}

static int mdi_load_rect(WynWindow *mc, int *x, int *y, int *w, int *h) {
    for (int i = 0; i < 64; ++i) {
        if (g_mdi_saved[i].hwnd == mc->hwnd) {
            *x = g_mdi_saved[i].nx;
            *y = g_mdi_saved[i].ny;
            *w = g_mdi_saved[i].nw;
            *h = g_mdi_saved[i].nh;
            return 1;
        }
    }
    return 0;
}

static int g_in_mdi_activate = 0;

static void mdi_raise_child(WynWindow *client, WynWindow *mc) {
    if (!client || !mc) return;
    HWND prev = client->extra[0] ? (HWND)client->extra[0] : 0;
    client->extra[0] = (LONG)mc->hwnd;
    if (mc->next_sibling) {
        if (mc->prev_sibling) mc->prev_sibling->next_sibling = mc->next_sibling;
        else client->first_child = mc->next_sibling;
        mc->next_sibling->prev_sibling = mc->prev_sibling;
        mc->next_sibling = NULL;
        WynWindow *tail = client->first_child;
        if (!tail) {
            client->first_child = mc;
            mc->prev_sibling = NULL;
        } else {
            while (tail->next_sibling) tail = tail->next_sibling;
            tail->next_sibling = mc;
            mc->prev_sibling = tail;
        }
    }
    /* Notify both old and new MDI children so apps (progman/winfile) update pCurrentGroup. */
    if (!g_in_mdi_activate && prev != mc->hwnd) {
        g_in_mdi_activate = 1;
        LPARAM act_lp = MAKELONG(mc->hwnd, prev);
        if (prev && wyn_get_window(prev)) {
            SendMessage(prev, WM_MDIACTIVATE, FALSE, act_lp);
        }
        SendMessage(mc->hwnd, WM_MDIACTIVATE, TRUE, act_lp);
        g_in_mdi_activate = 0;
    }
}

static void mdi_layout_icons(WynWindow *client) {
    int ix = 8;
    int iy = client->h > 62 ? client->h - 56 : 6;
    for (WynWindow *k = client->first_child; k; k = k->next_sibling) {
        if (!k->visible || !(k->style & WS_MINIMIZE)) continue;
        if (ix + 84 > client->w && ix > 8) {
            ix = 8;
            iy -= 58;
            if (iy < 6) iy = 6;
        }
        k->x = ix;
        k->y = iy;
        ix += 88;
    }
}

static void mdi_toggle_maximize(WynWindow *client, WynWindow *mc) {
    if (mc->style & WS_MAXIMIZE) {
        mc->style &= ~WS_MAXIMIZE;
        int rx = 12, ry = 12, rw = 380, rh = 200;
        mdi_load_rect(mc, &rx, &ry, &rw, &rh);
        mc->x = rx; mc->y = ry; mc->w = rw; mc->h = rh;
    } else {
        if (!(mc->style & WS_MINIMIZE)) mdi_save_rect(mc);
        mc->style &= ~WS_MINIMIZE;
        mc->iconic = 0;
        mc->style |= WS_MAXIMIZE;
        mc->x = 0; mc->y = 0;
        mc->w = client->w > 4 ? client->w : 320;
        mc->h = client->h > 24 ? client->h : 200;
    }
    mdi_update_client_rect(mc);
    SendMessage(mc->hwnd, WM_SIZE, (mc->style & WS_MAXIMIZE) ? SIZEFULLSCREEN : SIZENORMAL,
                MAKELONG(mc->client_w, mc->client_h));
    mdi_raise_child(client, mc);
}

static void mdi_minimize_child(WynWindow *client, WynWindow *mc) {
    if (!(mc->style & (WS_MINIMIZE | WS_MAXIMIZE))) mdi_save_rect(mc);
    mc->style &= ~WS_MAXIMIZE;
    mc->style |= WS_MINIMIZE;
    mc->iconic = 1;
    mdi_layout_icons(client);
}

static void mdi_restore_child(WynWindow *client, WynWindow *mc) {
    if (mc->style & WS_MINIMIZE) {
        mc->style &= ~WS_MINIMIZE;
        mc->iconic = 0;
        int rx = 12, ry = 12, rw = 380, rh = 200;
        mdi_load_rect(mc, &rx, &ry, &rw, &rh);
        mc->x = rx; mc->y = ry; mc->w = rw; mc->h = rh;
        mdi_update_client_rect(mc);
        SendMessage(mc->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(mc->client_w, mc->client_h));
    }
    mdi_raise_child(client, mc);
}

static int mdi_hit_resize_mode(WynWindow *mc, int lx, int ly) {
    if (!mc || (mc->style & (WS_MINIMIZE | WS_MAXIMIZE))) return 0;
    int r_zone = mdi_has_vscroll(mc) ? 3 : 6;
    int b_zone = mdi_has_hscroll(mc) ? 3 : 6;
    int rmode = 0;
    if (lx < 6) rmode |= 8;
    else if (lx >= mc->w - r_zone) rmode |= 2;
    if (ly < 5) rmode |= 16;
    else if (ly >= mc->h - b_zone) rmode |= 4;
    return rmode;
}

static int mdi_rmode_to_cursor(int rmode) {
    int h = (rmode & (2 | 8)) != 0;
    int v = (rmode & (4 | 16)) != 0;
    if (h && v) {
        return ((rmode == (2 | 4)) || (rmode == (8 | 16))) ? 3 : 4;
    }
    if (h) return 1;
    if (v) return 2;
    return 0;
}

static void mdi_draw_caption_btn(cairo_t *cr, int bx, int by, int kind) {
    /* kind: 0=up (max), 1=down (min), 2=up+down (restore) */
    cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
    cairo_rectangle(cr, bx, by, 16, 16);
    cairo_fill(cr);
    wyn_draw_bevel(cr, bx, by, 16, 16, 1, 1);
    cairo_set_source_rgb(cr, 0, 0, 0);
    if (kind == 1) {
        cairo_move_to(cr, bx + 4, by + 6);
        cairo_line_to(cr, bx + 12, by + 6);
        cairo_line_to(cr, bx + 8, by + 11);
        cairo_close_path(cr);
        cairo_fill(cr);
    } else if (kind == 0) {
        cairo_move_to(cr, bx + 4, by + 10);
        cairo_line_to(cr, bx + 12, by + 10);
        cairo_line_to(cr, bx + 8, by + 5);
        cairo_close_path(cr);
        cairo_fill(cr);
    } else {
        cairo_move_to(cr, bx + 5, by + 7);
        cairo_line_to(cr, bx + 11, by + 7);
        cairo_line_to(cr, bx + 8, by + 3);
        cairo_close_path(cr);
        cairo_fill(cr);
        cairo_move_to(cr, bx + 5, by + 9);
        cairo_line_to(cr, bx + 11, by + 9);
        cairo_line_to(cr, bx + 8, by + 13);
        cairo_close_path(cr);
        cairo_fill(cr);
    }
}

static void draw_builtin_control(cairo_t *cr, WynWindow *win, int ox, int oy) {
    const char *cls = win->wndclass ? win->wndclass->name : "";
    int x = ox + win->x;
    int y = oy + win->y;
    int w = win->w;
    int h = win->h;
    if (strcasecmp(cls, "button") == 0) {
        DWORD bs = win->style & 0x0FL;
        COLORREF btn_fg = win->enabled ? GetSysColor(COLOR_BTNTEXT) : GetSysColor(COLOR_GRAYTEXT);
        cairo_save(cr);
        if (bs == BS_GROUPBOX) {
            set_syscol(cr, COLOR_BTNSHADOW);
            cairo_rectangle(cr, x + 0.5, y + 6.5, w - 1, h - 7);
            cairo_stroke(cr);
            set_syscol(cr, COLOR_BTNFACE);
            cairo_rectangle(cr, x + 6, y, (int)strlen(win->text) * 7 + 8, 14);
            cairo_fill(cr);
            wyn_draw_text_with_mnemonic(cr, win->text, x + 10, y, btn_fg, 0);
        } else if (bs == BS_CHECKBOX || bs == BS_AUTOCHECKBOX || bs == BS_3STATE || bs == BS_AUTO3STATE) {
            int by = y + (h - 12) / 2;
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_rectangle(cr, x + 1, by, 12, 12);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_rectangle(cr, x + 1.5, by + 0.5, 11, 11);
            cairo_stroke(cr);
            if (win->checked) {
                cairo_set_line_width(cr, 1.5);
                cairo_move_to(cr, x + 3, by + 3);
                cairo_line_to(cr, x + 11, by + 11);
                cairo_move_to(cr, x + 11, by + 3);
                cairo_line_to(cr, x + 3, by + 11);
                cairo_stroke(cr);
            }
            wyn_draw_text_with_mnemonic(cr, win->text, x + 17, y + (h - 14) / 2, btn_fg, 0);
        } else if (bs == BS_RADIOBUTTON || bs == BS_AUTORADIOBUTTON) {
            int cy = y + h / 2;
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_arc(cr, x + 7, cy, 5.5, 0, 6.2831853);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_arc(cr, x + 7, cy, 5.5, 0, 6.2831853);
            cairo_stroke(cr);
            if (win->checked) {
                cairo_arc(cr, x + 7, cy, 2.5, 0, 6.2831853);
                cairo_fill(cr);
            }
            wyn_draw_text_with_mnemonic(cr, win->text, x + 17, y + (h - 14) / 2, btn_fg, 0);
        } else {
            set_syscol(cr, COLOR_BTNFACE);
            cairo_rectangle(cr, x, y, w, h);
            cairo_fill(cr);
            if (bs == BS_DEFPUSHBUTTON) {
                set_syscol(cr, COLOR_WINDOWFRAME);
                cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, h - 1);
                cairo_stroke(cr);
                wyn_draw_bevel(cr, x + 1, y + 1, w - 2, h - 2, !win->pressed, 2);
            } else {
                set_syscol(cr, COLOR_WINDOWFRAME);
                cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, h - 1);
                cairo_stroke(cr);
                wyn_draw_bevel(cr, x + 1, y + 1, w - 2, h - 2, !win->pressed, 1);
            }
            cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, 11.0);
            char clean[128];
            size_t cj = 0;
            for (size_t ci = 0; win->text[ci] && cj + 1 < sizeof(clean); ++ci) {
                if (win->text[ci] == '&' && win->text[ci + 1] != '&') continue;
                clean[cj++] = win->text[ci];
            }
            clean[cj] = '\0';
            cairo_text_extents_t te;
            cairo_text_extents(cr, clean, &te);
            wyn_draw_text_with_mnemonic(cr, win->text, x + (w - (int)te.x_advance) / 2, y + (h - 14) / 2, btn_fg, 0);
        }
        cairo_restore(cr);
    } else if (strcasecmp(cls, "scrollbar") == 0) {
        int is_vert = (win->style & SBS_VERT) != 0;
        cairo_save(cr);
        cairo_set_line_width(cr, 1.0);
        if (!is_vert) {
            int ay = y + (h > 16 ? (h - 16) / 2 : 0);
            int ah = h < 16 ? h : 16;
            if (w >= 32) {
                if (w > 32) {
                    cairo_set_source_rgb(cr, 0.878, 0.878, 0.878);
                    cairo_rectangle(cr, x, ay, w, ah);
                    cairo_fill(cr);
                    cairo_set_source_rgb(cr, 0, 0, 0);
                    cairo_rectangle(cr, x + 0.5, ay + 0.5, w - 1, ah - 1);
                    cairo_stroke(cr);
                    if (win->sb_hmax > win->sb_hmin && w > 48) {
                        int track = w - 32;
                        int range = win->sb_hmax - win->sb_hmin;
                        int trav = track - 16;
                        if (trav < 0) trav = 0;
                        int tx = x + 16 + (range > 0 ? (win->sb_hpos - win->sb_hmin) * trav / range : 0);
                        cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
                        cairo_rectangle(cr, tx + 1, ay + 1, 14, 14);
                        cairo_fill(cr);
                        cairo_set_source_rgb(cr, 0, 0, 0);
                        cairo_rectangle(cr, tx + 0.5, ay + 0.5, 15, 15);
                        cairo_stroke(cr);
                        wyn_draw_bevel(cr, tx + 1, ay + 1, 14, 14, 1, 1);
                    }
                }
                mdi_draw_sb_arrow(cr, x, ay, 2);
                mdi_draw_sb_arrow(cr, x + w - 16, ay, 3);
            } else {
                /* Compact horizontal arrow pair (e.g. Calendar day stepper < 32px wide). */
                int bw = w / 2;
                for (int side = 0; side < 2; ++side) {
                    int bx = x + (side ? bw : 0);
                    int bwi = side ? (w - bw) : bw;
                    int midy = ay + ah / 2;
                    cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
                    cairo_rectangle(cr, bx, ay, bwi, ah);
                    cairo_fill(cr);
                    cairo_set_source_rgb(cr, 0, 0, 0);
                    cairo_rectangle(cr, bx + 0.5, ay + 0.5, bwi - 1, ah - 1);
                    cairo_stroke(cr);
                    wyn_draw_bevel(cr, bx + 1, ay + 1, bwi - 2, ah - 2, 1, 1);
                    cairo_set_source_rgb(cr, 0, 0, 0);
                    if (side == 0) {
                        cairo_move_to(cr, bx + bwi / 2 - 2, midy);
                        cairo_line_to(cr, bx + bwi / 2 + 2, midy - 4);
                        cairo_line_to(cr, bx + bwi / 2 + 2, midy + 4);
                    } else {
                        cairo_move_to(cr, bx + bwi / 2 + 2, midy);
                        cairo_line_to(cr, bx + bwi / 2 - 2, midy - 4);
                        cairo_line_to(cr, bx + bwi / 2 - 2, midy + 4);
                    }
                    cairo_close_path(cr);
                    cairo_fill(cr);
                }
            }
        } else {
            int ax = x + (w > 16 ? (w - 16) / 2 : 0);
            if (h > 32) {
                cairo_set_source_rgb(cr, 0.878, 0.878, 0.878);
                cairo_rectangle(cr, ax, y, 16, h);
                cairo_fill(cr);
                cairo_set_source_rgb(cr, 0, 0, 0);
                cairo_rectangle(cr, ax + 0.5, y + 0.5, 15, h - 1);
                cairo_stroke(cr);
                if (win->sb_vmax > win->sb_vmin && h > 48) {
                    int track = h - 32;
                    int range = win->sb_vmax - win->sb_vmin;
                    int trav = track - 16;
                    if (trav < 0) trav = 0;
                    int ty = y + 16 + (range > 0 ? (win->sb_vpos - win->sb_vmin) * trav / range : 0);
                    cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
                    cairo_rectangle(cr, ax + 1, ty + 1, 14, 14);
                    cairo_fill(cr);
                    cairo_set_source_rgb(cr, 0, 0, 0);
                    cairo_rectangle(cr, ax + 0.5, ty + 0.5, 15, 15);
                    cairo_stroke(cr);
                    wyn_draw_bevel(cr, ax + 1, ty + 1, 14, 14, 1, 1);
                }
            }
            mdi_draw_sb_arrow(cr, ax, y, 0);
            mdi_draw_sb_arrow(cr, ax, y + (h > 16 ? h - 16 : 0), 1);
        }
        cairo_restore(cr);
    } else if (strcasecmp(cls, "combobox") == 0) {
        int cb_style = (int)(win->style & 0x0FL);
        int cb_simple = (cb_style == 1) && h > 24;
        int cb_owner = (win->style & (0x0010L | 0x0020L)) != 0;
        int edit_h = h < 22 ? h : 20;
        cairo_save(cr);
        set_syscol(cr, COLOR_WINDOW);
        cairo_rectangle(cr, x, y, w, edit_h);
        cairo_fill(cr);
        set_syscol(cr, COLOR_WINDOWFRAME);
        cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, edit_h - 1);
        cairo_stroke(cr);
        if (cb_style == 2 && g_focus_hwnd == win->hwnd) {
            set_syscol(cr, COLOR_HIGHLIGHT);
            cairo_rectangle(cr, x + 1.5, y + 1.5, w - (cb_simple ? 3 : 20), edit_h - 3);
            cairo_stroke(cr);
        }
        if (cb_owner && win->parent && win->lb_sel >= 0 && win->lb_sel < win->lb_count) {
            HDC hdc_cb = wyn_gdi_create_window_dc(win, 1);
            if (hdc_cb) {
                SetBkColor(hdc_cb, GetSysColor(COLOR_WINDOW));
                SetTextColor(hdc_cb, GetSysColor(COLOR_WINDOWTEXT));
                DRAWITEMSTRUCT dis;
                memset(&dis, 0, sizeof(dis));
                dis.CtlType = ODT_COMBOBOX;
                dis.CtlID = (UINT)win->ctrl_id;
                dis.itemID = (UINT)win->lb_sel;
                dis.itemAction = ODA_DRAWENTIRE;
                dis.itemState = (g_focus_hwnd == win->hwnd ? ODS_FOCUS : 0);
                dis.hwndItem = win->hwnd;
                dis.hDC = hdc_cb;
                SetRect(&dis.rcItem, 2, 2, w - (cb_simple ? 2 : 19), edit_h - 2);
                dis.itemData = win->lb_items[win->lb_sel].data;
                SendMessage(win->parent, WM_DRAWITEM, (WPARAM)win->ctrl_id, (LPARAM)&dis);
                DeleteDC(hdc_cb);
            }
        } else {
            const char *cur = (cb_style != 2 && win->lb_sel >= 0 && win->lb_sel < win->lb_count && win->lb_items[win->lb_sel].text)
                              ? win->lb_items[win->lb_sel].text : win->text;
            wyn_draw_multiline_text(cr, cur, x + 4, y + 3, w - (cb_simple ? 8 : 24), 14, GetSysColor(COLOR_WINDOWTEXT), 11, 0, 0);
        }
        if (!cb_simple) {
            mdi_draw_sb_arrow(cr, x + w - 17, y + 2, 1);
        } else {
            int ly = y + edit_h;
            int lh = h - edit_h;
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_rectangle(cr, x, ly, w, lh);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_rectangle(cr, x + 0.5, ly + 0.5, w - 1, lh - 1);
            cairo_stroke(cr);
            int row_h = 15;
            int vis = lh > 2 ? (lh - 2) / row_h : 0;
            int text_w = (win->style & WS_VSCROLL) ? w - 20 : w - 6;
            cairo_save(cr);
            cairo_rectangle(cr, x + 1, ly + 1, text_w + 4, lh - 2);
            cairo_clip(cr);
            for (int r = 0; r < vis; ++r) {
                int idx = win->lb_top + r;
                if (idx >= win->lb_count) break;
                int ry = ly + 1 + r * row_h;
                int sel = (idx == win->lb_sel);
                if (sel) {
                    cairo_set_source_rgb(cr, 0.0, 0.0, 0.5);
                    cairo_rectangle(cr, x + 1, ry, w - 2, row_h);
                    cairo_fill(cr);
                }
                const char *it = win->lb_items[idx].text ? win->lb_items[idx].text : "";
                wyn_draw_multiline_text(cr, it, x + 4, ry + 1, text_w, row_h,
                                        sel ? RGB(255, 255, 255) : RGB(0, 0, 0), 11, 0, 0);
            }
            cairo_restore(cr);
            if (win->style & WS_VSCROLL) {
                int ax = x + w - 16;
                cairo_set_source_rgb(cr, 0.82, 0.82, 0.82);
                cairo_rectangle(cr, ax, ly + 1, 15, lh - 2);
                cairo_fill(cr);
                mdi_draw_sb_arrow(cr, ax, ly, 0);
                mdi_draw_sb_arrow(cr, ax, ly + (lh > 16 ? lh - 16 : 0), 1);
            }
        }
        cairo_restore(cr);
    } else if (strcasecmp(cls, "static") == 0) {
        DWORD ss = win->style & 0x0FL;
        if (ss == SS_ICON) {
            HICON hi = win->extra[0] ? (HICON)win->extra[0] : g_dlg_icon;
            if (hi) wyn_draw_icon_at(cr, hi, x, y);
        } else if (ss == SS_RIGHT && !strchr(win->text, '\n')) {
            char plain[512];
            size_t pi = 0;
            for (const char *s = win->text; *s && pi + 1 < sizeof(plain); ++s) {
                if (*s == '&' && !(win->style & SS_NOPREFIX)) {
                    if (s[1] == '&') plain[pi++] = *++s;
                    continue;
                }
                plain[pi++] = *s;
            }
            plain[pi] = '\0';
            cairo_save(cr);
            cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, 11.0);
            cairo_text_extents_t te;
            cairo_text_extents(cr, plain, &te);
            int is_scicalc = 0;
            if (win->parent) {
                WynWindow *pw = wyn_get_window(win->parent);
                if (pw && strcasecmp(pw->wndclass->name, "SciCalc") == 0) is_scicalc = 1;
            }
            cairo_rectangle(cr, x - (is_scicalc ? 0 : 8), y, w + (is_scicalc ? 0 : 8), h);
            cairo_clip(cr);
            if (is_scicalc) {
                cairo_set_source_rgb(cr, 1, 1, 1);
                cairo_rectangle(cr, x, y, w, h);
                cairo_fill(cr);
            }
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_font_extents_t fe;
            cairo_font_extents(cr, &fe);
            cairo_move_to(cr, x + w - te.x_advance - 2, y + fe.ascent + (h - fe.height) / 2);
            cairo_show_text(cr, plain);
            cairo_restore(cr);
        } else if (!strchr(win->text, '\n') && strchr(win->text, '&') && !(win->style & SS_NOPREFIX)) {
            wyn_draw_text_with_mnemonic(cr, win->text, x, y + (h - 14) / 2, RGB(0, 0, 0), 0);
        } else {
            int center = (ss == SS_CENTER);
            int bold = (win->ex_style == 1);
            int fpx = (win->ex_style == 2) ? 12 : 11;
            wyn_draw_multiline_text(cr, win->text, x, y, w, h, RGB(0, 0, 0), fpx, center, bold);
        }
    } else if (strcasecmp(cls, "edit") == 0) {
        int multi = (win->style & ES_MULTILINE) != 0;
        int has_border = (win->style & WS_BORDER) != 0 || !multi;
        cairo_save(cr);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_rectangle(cr, x, y, w, h);
        cairo_fill(cr);
        if (has_border) {
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, h - 1);
            cairo_stroke(cr);
            if (g_focus_hwnd == win->hwnd) {
                cairo_set_source_rgb(cr, 0, 0, 0.5);
                cairo_rectangle(cr, x + 1.5, y + 1.5, w - 3, h - 3);
                cairo_stroke(cr);
            }
        }
        cairo_rectangle(cr, x + 2, y + 2, w - 4, h - 4);
        cairo_clip(cr);
        if (multi && h >= 22) {
            const char *txt = win->edit_buf ? win->edit_buf : win->text;
            size_t len = win->edit_buf ? win->edit_len : strlen(win->text);
            size_t caret = win->edit_caret <= len ? win->edit_caret : len;
            cairo_select_font_face(cr, "DejaVu Sans Mono", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
            cairo_set_font_size(cr, 13.0);
            cairo_font_extents_t fe;
            cairo_font_extents(cr, &fe);
            double line_h = fe.height > 15.0 ? fe.height : 15.0;
            cairo_set_source_rgb(cr, 0, 0, 0);
            size_t pos = 0;
            int row = 0;
            int caret_x = x + 4, caret_y = y + 3;
            int caret_drawn = 0;
            while (pos <= len) {
                size_t lstart = pos;
                while (pos < len && txt[pos] != '\n') pos++;
                size_t lend = pos;
                if (lend > lstart && txt[lend - 1] == '\r') lend--;
                char line[1024];
                size_t clen = lend - lstart;
                if (clen >= sizeof(line)) clen = sizeof(line) - 1;
                memcpy(line, txt + lstart, clen);
                line[clen] = '\0';
                double ly = (double)(y + 3) + (double)row * line_h;
                if (ly > (double)(y + h)) break;
                cairo_move_to(cr, (double)(x + 4), ly + fe.ascent);
                cairo_show_text(cr, line);
                if (!caret_drawn && caret >= lstart && caret <= pos) {
                    char pre[1024];
                    size_t plen = caret - lstart;
                    if (plen > clen) plen = clen;
                    memcpy(pre, line, plen);
                    pre[plen] = '\0';
                    cairo_text_extents_t te;
                    cairo_text_extents(cr, pre, &te);
                    caret_x = x + 4 + (int)te.x_advance;
                    caret_y = (int)ly;
                    caret_drawn = 1;
                }
                row++;
                if (pos >= len) break;
                pos++;
            }
            if (g_focus_hwnd == win->hwnd) {
                cairo_set_line_width(cr, 1.0);
                cairo_move_to(cr, (double)caret_x + 0.5, (double)caret_y);
                cairo_line_to(cr, (double)caret_x + 0.5, (double)caret_y + line_h);
                cairo_stroke(cr);
            }
        } else {
            const char *txt = win->edit_buf ? win->edit_buf : win->text;
            int pad = (w < 36) ? 1 : 4;
            int align = (int)(win->style & 3);
            int tw = w - 2 * pad;
            if (tw < 1) tw = 1;
            int ty = y + (h - 13) / 2;
            if (ty < y + 1) ty = y + 1;
            if (align == 2) {
                cairo_save(cr);
                cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
                cairo_set_font_size(cr, 11.0);
                cairo_text_extents_t te;
                cairo_text_extents(cr, txt, &te);
                int lx = x + w - pad - (int)te.x_advance;
                if (lx < x + pad) lx = x + pad;
                wyn_draw_multiline_text(cr, txt, lx, ty, tw, h - 2, RGB(0, 0, 0), 11, 0, 0);
                cairo_restore(cr);
            } else {
                wyn_draw_multiline_text(cr, txt, x + pad, ty, tw, h - 2, RGB(0, 0, 0), 11, align == 1, 0);
            }
        }
        cairo_restore(cr);
    } else if (strcasecmp(cls, "listbox") == 0) {
        WynLbLayout l;
        lb_compute_layout(win, &l);
        if (win->lb_top < 0) win->lb_top = 0;
        if (win->lb_top > l.max_top) win->lb_top = l.max_top;
        if (win->lb_hpos < 0) win->lb_hpos = 0;
        if (win->lb_hpos > l.max_hpos) win->lb_hpos = l.max_hpos;
        int owner_draw = (win->style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) != 0;

        cairo_save(cr);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_rectangle(cr, x, y, w, h);
        cairo_fill(cr);
        cairo_rectangle(cr, x + 1, y + 1, l.inner_w, l.inner_h);
        cairo_clip(cr);

        if (l.is_multi) {
            int start_idx = win->lb_hpos * l.rows_per_col;
            int end_col = win->lb_hpos + l.vis_cols + 1;
            int end_idx = end_col * l.rows_per_col;
            if (end_idx > win->lb_count) end_idx = win->lb_count;
            for (int i = start_idx; i < end_idx; ++i) {
                int col = i / l.rows_per_col - win->lb_hpos;
                int row = i % l.rows_per_col;
                int rx = x + 1 + col * l.col_w;
                int ry = y + 2 + row * l.row_h;
                int sel = (i == win->lb_sel);
                if (owner_draw && win->parent) {
                    HDC hdc_lb = wyn_gdi_create_window_dc(win, 1);
                    if (hdc_lb) {
                        WynDCObj *dco = wyn_handle_get(hdc_lb, WYN_OBJ_DC);
                        if (dco && dco->cr) {
                            cairo_rectangle(dco->cr, 0, 0, l.inner_w, l.inner_h);
                            cairo_clip(dco->cr);
                        }
                        DRAWITEMSTRUCT dis;
                        memset(&dis, 0, sizeof(dis));
                        dis.CtlType = 2; /* ODT_LISTBOX */
                        dis.CtlID = (UINT)win->ctrl_id;
                        dis.itemID = (UINT)i;
                        dis.itemAction = ODA_DRAWENTIRE;
                        dis.itemState = sel ? (ODS_SELECTED | (g_focus_hwnd == win->hwnd ? ODS_FOCUS : 0)) : 0;
                        dis.hwndItem = win->hwnd;
                        dis.hDC = hdc_lb;
                        SetRect(&dis.rcItem, col * l.col_w, row * l.row_h,
                                (col + 1) * l.col_w, (row + 1) * l.row_h);
                        dis.itemData = win->lb_items[i].data;
                        SendMessage(win->parent, WM_DRAWITEM, (WPARAM)win->ctrl_id, (LPARAM)&dis);
                        DeleteDC(hdc_lb);
                    }
                    continue;
                }
                if (sel) {
                    cairo_set_source_rgb(cr, 0.0, 0.0, 0.5);
                    cairo_rectangle(cr, rx, ry, l.col_w, l.row_h);
                    cairo_fill(cr);
                }
                wyn_draw_multiline_text(cr, win->lb_items[i].text, rx + 3, ry + 1,
                                        l.col_w - 6, l.row_h,
                                        sel ? RGB(255, 255, 255) : RGB(0, 0, 0), 11, 0, 0);
            }
        } else {
            int full_w = (win->lb_hext > l.inner_w) ? win->lb_hext : l.inner_w;
            for (int i = win->lb_top; i < win->lb_count; ++i) {
                int ry = y + 2 + (i - win->lb_top) * l.row_h;
                if (ry >= y + 1 + l.inner_h) break;
                int sel = (i == win->lb_sel);
                if (owner_draw && win->parent) {
                    HDC hdc_lb = wyn_gdi_create_window_dc(win, 1);
                    if (hdc_lb) {
                        WynDCObj *dco = wyn_handle_get(hdc_lb, WYN_OBJ_DC);
                        if (dco && dco->cr) {
                            cairo_rectangle(dco->cr, 0, 0, l.inner_w, l.inner_h);
                            cairo_clip(dco->cr);
                        }
                        DRAWITEMSTRUCT dis;
                        memset(&dis, 0, sizeof(dis));
                        dis.CtlType = 2; /* ODT_LISTBOX */
                        dis.CtlID = (UINT)win->ctrl_id;
                        dis.itemID = (UINT)i;
                        dis.itemAction = ODA_DRAWENTIRE;
                        dis.itemState = sel ? (ODS_SELECTED | (g_focus_hwnd == win->hwnd ? ODS_FOCUS : 0)) : 0;
                        dis.hwndItem = win->hwnd;
                        dis.hDC = hdc_lb;
                        SetRect(&dis.rcItem, -win->lb_hpos, (i - win->lb_top) * l.row_h,
                                full_w - win->lb_hpos, (i - win->lb_top + 1) * l.row_h);
                        dis.itemData = win->lb_items[i].data;
                        SendMessage(win->parent, WM_DRAWITEM, (WPARAM)win->ctrl_id, (LPARAM)&dis);
                        DeleteDC(hdc_lb);
                    }
                    continue;
                }
                if (sel) {
                    cairo_set_source_rgb(cr, 0.0, 0.0, 0.5);
                    cairo_rectangle(cr, x + 1, ry, l.inner_w, l.row_h);
                    cairo_fill(cr);
                }
                int lpad = (l.inner_w < 36) ? 1 : 4;
                wyn_draw_multiline_text(cr, win->lb_items[i].text, x + lpad - win->lb_hpos, ry + 1,
                                        full_w - 2 * lpad, l.row_h,
                                        sel ? RGB(255, 255, 255) : RGB(0, 0, 0), 11, 0, 0);
            }
        }
        cairo_restore(cr);

        cairo_save(cr);
        cairo_set_source_rgb(cr, 0, 0, 0);
        cairo_set_line_width(cr, 1.0);
        cairo_rectangle(cr, x + 0.5, y + 0.5, w - 1, h - 1);
        cairo_stroke(cr);
        cairo_restore(cr);

        if (l.has_vsb) {
            int sx = x + w - 16;
            int sy = y + 1;
            int sh = l.has_hsb ? (h - 17) : (h - 2);
            cairo_save(cr);
            cairo_set_line_width(cr, 1.0);
            cairo_set_source_rgb(cr, 0.878, 0.878, 0.878);
            cairo_rectangle(cr, sx, sy, 16, sh);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_rectangle(cr, sx + 0.5, sy + 0.5, 15, sh - 1);
            cairo_stroke(cr);
            mdi_draw_sb_arrow(cr, sx, sy, 0);
            mdi_draw_sb_arrow(cr, sx, sy + sh - 16, 1);
            if (l.vsb_thumb_len > 0) {
                int ty = y + l.vsb_thumb_y;
                cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
                cairo_rectangle(cr, sx + 1, ty, 14, l.vsb_thumb_len);
                cairo_fill(cr);
                cairo_set_source_rgb(cr, 0, 0, 0);
                cairo_rectangle(cr, sx + 0.5, ty + 0.5, 15, l.vsb_thumb_len - 1);
                cairo_stroke(cr);
                wyn_draw_bevel(cr, sx + 1, ty + 1, 14, l.vsb_thumb_len - 2, 1, 1);
            }
            cairo_restore(cr);
        }
        if (l.has_hsb) {
            int hx = x + 1;
            int hy = y + h - 16;
            int hw = l.has_vsb ? (w - 17) : (w - 2);
            cairo_save(cr);
            cairo_set_line_width(cr, 1.0);
            cairo_set_source_rgb(cr, 0.878, 0.878, 0.878);
            cairo_rectangle(cr, hx, hy, hw, 16);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_rectangle(cr, hx + 0.5, hy + 0.5, hw - 1, 15);
            cairo_stroke(cr);
            mdi_draw_sb_arrow(cr, hx, hy, 2);
            mdi_draw_sb_arrow(cr, hx + hw - 16, hy, 3);
            if (l.hsb_thumb_len > 0) {
                int tx = x + l.hsb_thumb_x;
                cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
                cairo_rectangle(cr, tx, hy + 1, l.hsb_thumb_len, 14);
                cairo_fill(cr);
                cairo_set_source_rgb(cr, 0, 0, 0);
                cairo_rectangle(cr, tx + 0.5, hy + 0.5, l.hsb_thumb_len - 1, 15);
                cairo_stroke(cr);
                wyn_draw_bevel(cr, tx + 1, hy + 1, l.hsb_thumb_len - 2, 14, 1, 1);
            }
            cairo_restore(cr);
        }
        if (l.has_vsb && l.has_hsb) {
            cairo_save(cr);
            cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
            cairo_rectangle(cr, x + w - 16, y + h - 16, 15, 15);
            cairo_fill(cr);
            cairo_restore(cr);
        }
    } else if (strcasecmp(cls, "mdiclient") == 0) {
        double wr, wg, wb;
        wyn_colorref_to_rgb(GetSysColor(COLOR_APPWORKSPACE), &wr, &wg, &wb);
        cairo_save(cr);
        cairo_set_source_rgb(cr, wr, wg, wb);
        cairo_rectangle(cr, x, y, w, h);
        cairo_fill(cr);
        cairo_rectangle(cr, x, y, w, h);
        cairo_clip(cr);
        HWND active_mc = win->extra[0] ? (HWND)win->extra[0] : 0;
        for (WynWindow *mc = win->first_child; mc; mc = mc->next_sibling) {
            if (!mc->visible) continue;
            if (mc->style & WS_MINIMIZE) {
                /* Authentic Win3.1 minimized MDI icon: real class hIcon + floating caption. */
                int ix = x + mc->x;
                int iy = y + mc->y;
                HICON hIcon = (mc->wndclass && mc->wndclass->hicon) ? mc->wndclass->hicon : 0;
                if (hIcon) {
                    wyn_draw_icon_at(cr, hIcon, ix + 26, iy);
                } else {
                    cairo_set_source_rgb(cr, 0, 0.502, 0.502);
                    cairo_rectangle(cr, ix + 26, iy + 2, 32, 6);
                    cairo_fill(cr);
                    cairo_set_source_rgb(cr, 1, 1, 1);
                    cairo_rectangle(cr, ix + 26, iy + 8, 32, 22);
                    cairo_fill(cr);
                    cairo_set_source_rgb(cr, 0, 0, 0);
                    cairo_rectangle(cr, ix + 26.5, iy + 2.5, 31, 27);
                    cairo_stroke(cr);
                }
                if (mc->text[0]) {
                    int is_act = (mc->hwnd == active_mc);
                    int tw = 0, th = 0;
                    wyn_measure_multiline_text(mc->text, 80, 11, &tw, &th);
                    if (tw < 20) tw = 20;
                    if (tw > 80) tw = 80;
                    if (is_act) {
                        cairo_set_source_rgb(cr, 0, 0, 0.502);
                        cairo_rectangle(cr, ix + (84 - tw) / 2 - 2, iy + 34, tw + 4, 15);
                        cairo_fill(cr);
                    }
                    wyn_draw_multiline_text(cr, mc->text, ix + 2, iy + 35, 80, 14,
                                            is_act ? RGB(255, 255, 255) : RGB(0, 0, 0), 11, 1, 0);
                }
                continue;
            }
            if (mc->style & WS_MAXIMIZE) {
                mc->x = 0; mc->y = 0;
                mc->w = w > 8 ? w : 320;
                mc->h = h > 28 ? h : 200;
            }
            int mx = x + mc->x;
            int my = y + mc->y;
            int mw = mc->w > 0 ? mc->w : 260;
            int mh = mc->h > 0 ? mc->h : 180;
            int is_act = (mc->hwnd == active_mc);
            /* Authentic Win3.1 4px silver resizing frame + caption + min/max/restore buttons. */
            cairo_set_source_rgb(cr, 0.753, 0.753, 0.753);
            cairo_rectangle(cr, mx, my, mw, mh);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 1, 1, 1);
            cairo_rectangle(cr, mx + 4, my + 23, mw > 8 ? mw - 8 : 1, mh > 27 ? mh - 27 : 1);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, is_act ? 0.0 : 1.0, is_act ? 0.0 : 1.0, is_act ? 0.502 : 1.0);
            cairo_rectangle(cr, mx + 4, my + 4, mw > 8 ? mw - 8 : 1, 18);
            cairo_fill(cr);
            cairo_set_source_rgb(cr, 0, 0, 0);
            cairo_set_line_width(cr, 1.0);
            cairo_rectangle(cr, mx + 0.5, my + 0.5, mw - 1, mh - 1);
            cairo_stroke(cr);
            cairo_rectangle(cr, mx + 3.5, my + 3.5, mw - 7, mh - 7);
            cairo_stroke(cr);
            cairo_move_to(cr, mx + 3, my + 22.5);
            cairo_line_to(cr, mx + mw - 3, my + 22.5);
            cairo_stroke(cr);
            /* Corner resize notches on the 4px frame (classic Win3.1). */
            if (mw > 48 && mh > 48) {
                cairo_move_to(cr, mx + 22.5, my);       cairo_line_to(cr, mx + 22.5, my + 4);
                cairo_move_to(cr, mx + mw - 22.5, my);  cairo_line_to(cr, mx + mw - 22.5, my + 4);
                cairo_move_to(cr, mx + 22.5, my + mh - 4);      cairo_line_to(cr, mx + 22.5, my + mh);
                cairo_move_to(cr, mx + mw - 22.5, my + mh - 4); cairo_line_to(cr, mx + mw - 22.5, my + mh);
                cairo_move_to(cr, mx, my + 22.5);       cairo_line_to(cr, mx + 4, my + 22.5);
                cairo_move_to(cr, mx + mw - 4, my + 22.5); cairo_line_to(cr, mx + mw, my + 22.5);
                cairo_move_to(cr, mx, my + mh - 22.5);  cairo_line_to(cr, mx + 4, my + mh - 22.5);
                cairo_move_to(cr, mx + mw - 4, my + mh - 22.5); cairo_line_to(cr, mx + mw, my + mh - 22.5);
                cairo_stroke(cr);
            }
            if (mw > 64) {
                mdi_draw_caption_btn(cr, mx + mw - 38, my + 5, 1);
                mdi_draw_caption_btn(cr, mx + mw - 21, my + 5, (mc->style & WS_MAXIMIZE) ? 2 : 0);
            }
            if (mc->text[0]) {
                wyn_draw_multiline_text(cr, mc->text, mx + 8, my + 6, mw - 52, 14,
                                        is_act ? RGB(255, 255, 255) : RGB(0, 0, 0), 11, 1, 1);
            }
            /* Repaint MDI child client and recurse into its child panes. */
            if (g_top_window && g_top_window->fb) {
                cairo_surface_t *old_fb = g_top_window->fb;
                g_top_window->fb = cairo_get_target(cr);
                mdi_update_client_rect(mc);
                cairo_save(cr);
                cairo_rectangle(cr, mx + mc->client_x, my + mc->client_y, mc->client_w, mc->client_h);
                cairo_clip(cr);
                SendMessage(mc->hwnd, WM_PAINT, 0, 0);
                for (WynWindow *ch = mc->first_child; ch; ch = ch->next_sibling) {
                    if (ch->visible) draw_builtin_control(cr, ch, mx + mc->client_x, my + mc->client_y);
                }
                cairo_restore(cr);
                mdi_draw_scrollbars(cr, mc, mx, my);
                g_top_window->fb = old_fb;
            }
        }
        cairo_restore(cr);
    } else if (win->wndclass && win->wndclass->proc) {
        /* Custom child window: top-level direct children render persistently into top->fb
         * (preserving CS_OWNDC / direct GetDC output like Write and Paintbrush), while MDI
         * pane children still render onto comp inside mdiclient. */
        WynWindow *par = win->parent ? wyn_get_window(win->parent) : NULL;
        int on_comp = (g_top_window && g_top_window->fb && cairo_get_target(cr) == g_top_window->fb) ? 0 : 1;
        int is_mdi_desc = 0;
        for (WynWindow *a = par; a && !a->is_top_level; a = a->parent ? wyn_get_window(a->parent) : NULL) {
            if (a->wndclass && strcasecmp(a->wndclass->name, "mdiclient") == 0) { is_mdi_desc = 1; break; }
        }
        if (on_comp && !is_mdi_desc) {
            for (WynWindow *ch = win->first_child; ch; ch = ch->next_sibling) {
                if (ch->visible) draw_builtin_control(cr, ch, x + win->client_x, y + win->client_y);
            }
            return;
        }
        if (win->wndclass->hbr_bg) {
            COLORREF bg = RGB(255, 255, 255);
            HBRUSH hb = win->wndclass->hbr_bg;
            WynBrushObj *bo = wyn_handle_get(hb, WYN_OBJ_BRUSH);
            if (bo && bo->style == BS_SOLID) bg = bo->color;
            else if (hb > 0 && hb < 32 && !bo) bg = GetSysColor((int)(hb - 1));
            double r, g, b;
            wyn_colorref_to_rgb(bg, &r, &g, &b);
            cairo_save(cr);
            cairo_set_source_rgb(cr, r, g, b);
            cairo_rectangle(cr, x, y, w, h);
            cairo_fill(cr);
            cairo_restore(cr);
        }
        if (g_top_window && g_top_window->fb) {
            cairo_surface_t *old_fb = g_top_window->fb;
            g_top_window->fb = cairo_get_target(cr);
            wyn_gdi_sync_window_dcs();
            SendMessage(win->hwnd, WM_PAINT, 0, 0);
            for (WynWindow *ch = win->first_child; ch; ch = ch->next_sibling) {
                if (ch->visible) draw_builtin_control(cr, ch, x + win->client_x, y + win->client_y);
            }
            g_top_window->fb = old_fb;
            wyn_gdi_sync_window_dcs();
        } else {
            for (WynWindow *ch = win->first_child; ch; ch = ch->next_sibling) {
                if (ch->visible) draw_builtin_control(cr, ch, x + win->client_x, y + win->client_y);
            }
        }
    }
}

static int s_in_render_dlg = 0;

static int g_in_paint = 0;

static WynWindow *g_modeless_dlgs[8];

static WynWindow *find_modeless_owner(WynWindow *w) {
    while (w) {
        if (w->modeless_slot > 0) return w;
        if (w->is_top_level || w->is_dialog || !w->parent) break;
        w = wyn_get_window(w->parent);
    }
    return NULL;
}

static void combo_popup_geom(const WynWindow *dlg, const WynWindow *c,
                             int *px, int *py, int *pw, int *ph,
                             int *row_h_out, int *vis_out, int *has_vsb_out) {
    int edit_h = c->h < 22 ? c->h : 20;
    int row_h = (c->lb_item_h > 0) ? c->lb_item_h : 16;
    if (row_h < 14) row_h = 14;
    int max_vis = (c->h > edit_h + 4) ? (c->h - edit_h - 2) / row_h : 8;
    if (max_vis < 6) max_vis = 8;
    if (max_vis > 12) max_vis = 12;
    int n = c->lb_count;
    int vis = (n < max_vis) ? n : max_vis;
    if (vis < 1) vis = 1;

    int x = dlg->client_x + c->x;
    int y = dlg->client_y + c->y + edit_h - 1;
    int space_below = dlg->h - y - 2;
    int space_above = dlg->client_y + c->y - 2;
    if (vis * row_h + 2 > space_below) {
        int fit_below = (space_below - 2) / row_h;
        int fit_above = (space_above - 2) / row_h;
        if (fit_below >= 3 || fit_below >= fit_above) {
            if (fit_below < 1) fit_below = 1;
            if (vis > fit_below) vis = fit_below;
        } else {
            if (fit_above < 1) fit_above = 1;
            if (vis > fit_above) vis = fit_above;
            y = dlg->client_y + c->y - (vis * row_h + 2) + 1;
        }
    }
    int has_vsb = (n > vis);
    if (px) *px = x;
    if (py) *py = y;
    if (pw) *pw = c->w;
    if (ph) *ph = vis * row_h + 2;
    if (row_h_out) *row_h_out = row_h;
    if (vis_out) *vis_out = vis;
    if (has_vsb_out) *has_vsb_out = has_vsb;
}

static void draw_combo_popup(WynWindow *dlg, WynWindow *c) {
    if (!dlg || !dlg->fb || !c || !c->cb_dropped) return;
    int px, py, pw, ph, row_h, vis, has_vsb;
    combo_popup_geom(dlg, c, &px, &py, &pw, &ph, &row_h, &vis, &has_vsb);
    int max_top = c->lb_count - vis;
    if (max_top < 0) max_top = 0;
    if (c->cb_top < 0) c->cb_top = 0;
    if (c->cb_top > max_top) c->cb_top = max_top;

    int inner_w = has_vsb ? (pw - 17) : (pw - 2);
    if (inner_w < 1) inner_w = 1;
    int cb_owner = (c->style & (0x0010L | 0x0020L)) != 0;

    cairo_t *pcr = cairo_create(dlg->fb);
    cairo_set_antialias(pcr, CAIRO_ANTIALIAS_NONE);
    cairo_set_line_width(pcr, 1.0);
    set_syscol(pcr, COLOR_WINDOW);
    cairo_rectangle(pcr, px, py, pw, ph);
    cairo_fill(pcr);
    set_syscol(pcr, COLOR_WINDOWFRAME);
    cairo_rectangle(pcr, px + 0.5, py + 0.5, pw - 1, ph - 1);
    cairo_stroke(pcr);

    cairo_save(pcr);
    cairo_rectangle(pcr, px + 1, py + 1, inner_w, ph - 2);
    cairo_clip(pcr);
    for (int r = 0; r < vis; ++r) {
        int idx = c->cb_top + r;
        if (idx >= c->lb_count) break;
        int ry = py + 1 + r * row_h;
        int sel = (c->cb_hover >= 0) ? (idx == c->cb_hover) : (idx == c->lb_sel);
        if (cb_owner && c->parent) {
            HBITMAP hbm = CreateCompatibleBitmap(0, inner_w, row_h);
            HDC hdc_row = CreateCompatibleDC(0);
            if (hbm && hdc_row) {
                HBITMAP old_bm = SelectObject(hdc_row, hbm);
                COLORREF bg = GetSysColor(sel ? COLOR_HIGHLIGHT : COLOR_WINDOW);
                COLORREF fg = GetSysColor(sel ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT);
                SetBkColor(hdc_row, bg);
                SetTextColor(hdc_row, fg);
                RECT rr = { 0, 0, inner_w, row_h };
                HBRUSH bgbr = CreateSolidBrush(bg);
                FillRect(hdc_row, &rr, bgbr);
                DeleteObject(bgbr);
                DRAWITEMSTRUCT dis;
                memset(&dis, 0, sizeof(dis));
                dis.CtlType = ODT_COMBOBOX;
                dis.CtlID = (UINT)c->ctrl_id;
                dis.itemID = (UINT)idx;
                dis.itemAction = ODA_DRAWENTIRE;
                dis.itemState = sel ? (ODS_SELECTED | ODS_FOCUS) : 0;
                dis.hwndItem = c->hwnd;
                dis.hDC = hdc_row;
                SetRect(&dis.rcItem, 2, 0, inner_w, row_h);
                dis.itemData = c->lb_items[idx].data;
                SendMessage(c->parent, WM_DRAWITEM, (WPARAM)c->ctrl_id, (LPARAM)&dis);
                WynDCObj *dc_row = wyn_handle_get(hdc_row, WYN_OBJ_DC);
                if (dc_row && dc_row->surface) {
                    cairo_surface_flush(dc_row->surface);
                    cairo_set_source_surface(pcr, dc_row->surface, (double)(px + 1), (double)ry);
                    cairo_paint(pcr);
                }
                SelectObject(hdc_row, old_bm);
            }
            if (hdc_row) DeleteDC(hdc_row);
            if (hbm) DeleteObject(hbm);
        } else {
            if (sel) {
                set_syscol(pcr, COLOR_HIGHLIGHT);
                cairo_rectangle(pcr, px + 1, ry, inner_w, row_h);
                cairo_fill(pcr);
            }
            const char *txt = c->lb_items[idx].text ? c->lb_items[idx].text : "";
            wyn_draw_multiline_text(pcr, txt, px + 4, ry + 1, inner_w - 6, row_h,
                                    GetSysColor(sel ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT), 11, 0, 0);
        }
    }
    cairo_restore(pcr);

    if (has_vsb) {
        int sx = px + pw - 16;
        cairo_set_source_rgb(pcr, 0.878, 0.878, 0.878);
        cairo_rectangle(pcr, sx, py + 1, 15, ph - 2);
        cairo_fill(pcr);
        set_syscol(pcr, COLOR_WINDOWFRAME);
        cairo_rectangle(pcr, sx - 0.5, py + 0.5, 16, ph - 1);
        cairo_stroke(pcr);
        mdi_draw_sb_arrow(pcr, sx, py, 0);
        mdi_draw_sb_arrow(pcr, sx, py + ph - 16, 1);
        if (ph > 48 && c->lb_count > vis) {
            int track = ph - 32;
            int th = track * vis / c->lb_count;
            if (th < 12) th = 12;
            if (th > track) th = track;
            int trav = track - th;
            int ty = py + 16 + (max_top > 0 ? c->cb_top * trav / max_top : 0);
            set_syscol(pcr, COLOR_BTNFACE);
            cairo_rectangle(pcr, sx + 1, ty, 14, th);
            cairo_fill(pcr);
            set_syscol(pcr, COLOR_WINDOWFRAME);
            cairo_rectangle(pcr, sx + 0.5, ty + 0.5, 15, th - 1);
            cairo_stroke(pcr);
            wyn_draw_bevel(pcr, sx + 1, ty + 1, 14, th - 2, 1, 1);
        }
    }
    cairo_destroy(pcr);
}

static void draw_caret_overlay(cairo_t *cr, WynWindow *host);

static void render_dialog_window(WynWindow *dlg) {
    if (!dlg || !dlg->fb || s_in_render_dlg) return;
    s_in_render_dlg = 1;
    cairo_t *cr = cairo_create(dlg->fb);
    set_syscol(cr, COLOR_BTNFACE);
    cairo_paint(cr);
    wyn_draw_bevel(cr, 0, 0, dlg->w, dlg->h, 1, 1);

    for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
        if (c->visible) draw_builtin_control(cr, c, dlg->client_x, dlg->client_y);
    }
    cairo_destroy(cr);
    if (dlg->dlg_proc) {
        int prev_paint = g_in_paint;
        g_in_paint = 1;
        dlg->dlg_proc(dlg->hwnd, WM_PAINT, 0, 0);
        g_in_paint = prev_paint;
    }
    /* Render open combobox dropdown popup above sibling controls and WM_PAINT diagrams. */
    for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
        if (c->visible && c->cb_dropped && c->wndclass &&
            strcasecmp(c->wndclass->name, "combobox") == 0 && (c->style & 0x0FL) != 1) {
            draw_combo_popup(dlg, c);
        }
    }
    {
        cairo_t *ccr = cairo_create(dlg->fb);
        draw_caret_overlay(ccr, dlg);
        cairo_destroy(ccr);
    }
    cairo_surface_flush(dlg->fb);
    if (dlg->modeless_slot > 0) {
        wyn_be_present_modeless_dialog(dlg->modeless_slot - 1,
                                       (const uint32_t *)cairo_image_surface_get_data(dlg->fb),
                                       cairo_image_surface_get_width(dlg->fb),
                                       cairo_image_surface_get_height(dlg->fb),
                                       cairo_image_surface_get_stride(dlg->fb));
    } else {
        wyn_be_present_dialog((const uint32_t *)cairo_image_surface_get_data(dlg->fb),
                              cairo_image_surface_get_width(dlg->fb),
                              cairo_image_surface_get_height(dlg->fb),
                              cairo_image_surface_get_stride(dlg->fb));
    }
    s_in_render_dlg = 0;
}

static void maybe_reload_sys_colors(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    if (g_last_win_ini_check && ts.tv_sec == g_last_win_ini_check) return;
    g_last_win_ini_check = ts.tv_sec;
    char path[512];
    get_win_ini_path(path, sizeof(path));
    struct stat st;
    if (stat(path, &st) != 0) return;
    if (st.st_mtime == g_last_win_ini_mtime) return;
    if (load_sys_colors_from_ini()) {
        if (g_top_window && g_top_window->visible) {
            queue_push(g_top_window->hwnd, WM_SYSCOLORCHANGE, 0, 0);
            InvalidateRect(g_top_window->hwnd, NULL, TRUE);
            wyn_present_top_window(g_top_window);
        }
        for (int i = 0; i < 8; ++i) {
            if (g_modeless_dlgs[i] && !g_modeless_dlgs[i]->dlg_done && !s_in_render_dlg) {
                if (g_modeless_dlgs[i]->dlg_proc) {
                    g_modeless_dlgs[i]->dlg_proc(g_modeless_dlgs[i]->hwnd, WM_SYSCOLORCHANGE, 0, 0);
                }
                render_dialog_window(g_modeless_dlgs[i]);
            }
        }
    }
}

BOOL SetSysColors(int cElements, const int *lpaElements, const COLORREF *lpaRgbValues) {
    if (cElements <= 0 || !lpaElements || !lpaRgbValues) return FALSE;
    char ipc_cmd[1024];
    size_t pos = (size_t)snprintf(ipc_cmd, sizeof(ipc_cmd), "COLORS");
    for (int i = 0; i < cElements; ++i) {
        int idx = lpaElements[i];
        if (idx >= 0 && idx < 21) {
            COLORREF cr = lpaRgbValues[i] & 0x00FFFFFFU;
            g_sys_colors[idx] = cr;
            if (pos + 32 < sizeof(ipc_cmd)) {
                pos += (size_t)snprintf(ipc_cmd + pos, sizeof(ipc_cmd) - pos, " %s=%02X%02X%02X",
                                        k_sys_color_names[idx],
                                        (unsigned)GetRValue(cr),
                                        (unsigned)GetGValue(cr),
                                        (unsigned)GetBValue(cr));
            }
        }
    }
    if (wyn_ipc_available()) {
        char reply[32];
        wyn_ipc_send_cmd(ipc_cmd, reply, sizeof(reply));
    }
    if (g_top_window && g_top_window->visible) {
        InvalidateRect(g_top_window->hwnd, NULL, TRUE);
        wyn_present_top_window(g_top_window);
    }
    for (int i = 0; i < 8; ++i) {
        if (g_modeless_dlgs[i] && !g_modeless_dlgs[i]->dlg_done && !s_in_render_dlg) {
            render_dialog_window(g_modeless_dlgs[i]);
        }
    }
    return TRUE;
}

static int g_in_present = 0;

static int is_builtin_class_name(const char *cname) {
    if (!cname) return 1;
    return strcasecmp(cname, "button") == 0 || strcasecmp(cname, "edit") == 0 ||
           strcasecmp(cname, "static") == 0 || strcasecmp(cname, "listbox") == 0 ||
           strcasecmp(cname, "combobox") == 0 || strcasecmp(cname, "scrollbar") == 0 ||
           strcasecmp(cname, "mdiclient") == 0;
}

static void mark_custom_children_dirty(WynWindow *parent) {
    for (WynWindow *c = parent->first_child; c; c = c->next_sibling) {
        if (!c->visible || !c->wndclass) continue;
        if (strcasecmp(c->wndclass->name, "mdiclient") == 0) continue;
        if (!is_builtin_class_name(c->wndclass->name)) {
            c->needs_paint = 1;
            mark_custom_children_dirty(c);
        }
    }
}

static void paint_direct_custom_children(WynWindow *top, WynWindow *parent, int ox, int oy, int force_all) {
    if (!top || !top->fb || !parent) return;
    for (WynWindow *c = parent->first_child; c; c = c->next_sibling) {
        if (!c->visible || !c->wndclass || !c->wndclass->proc) continue;
        if (is_builtin_class_name(c->wndclass->name)) continue;
        int x = ox + c->x;
        int y = oy + c->y;
        if (force_all || c->needs_paint) {
            c->needs_paint = 0;
            if (c->wndclass->hbr_bg) {
                COLORREF bg = RGB(255, 255, 255);
                HBRUSH hb = c->wndclass->hbr_bg;
                WynBrushObj *bo = wyn_handle_get(hb, WYN_OBJ_BRUSH);
                if (bo && bo->style == BS_SOLID) bg = bo->color;
                else if (hb > 0 && hb < 32 && !bo) bg = GetSysColor((int)(hb - 1));
                double r, g, b;
                wyn_colorref_to_rgb(bg, &r, &g, &b);
                cairo_t *fb_cr = cairo_create(top->fb);
                cairo_set_source_rgb(fb_cr, r, g, b);
                cairo_rectangle(fb_cr, x, y, c->w, c->h);
                cairo_fill(fb_cr);
                cairo_destroy(fb_cr);
            }
            SendMessage(c->hwnd, WM_PAINT, 0, 0);
        }
        paint_direct_custom_children(top, c, x + c->client_x, y + c->client_y, force_all);
    }
}

typedef struct WynCaretState {
    HWND  hwnd;
    int   w, h;
    int   x, y;
    int   show_count;
    int   blink_on;
    DWORD last_toggle;
} WynCaretState;

static WynCaretState g_caret = {0};

static int caret_origin_in_host(WynWindow *host, int *out_x, int *out_y) {
    if (!host || !g_caret.hwnd || g_caret.show_count <= 0 || !g_caret.blink_on) return 0;
    WynWindow *w = wyn_get_window(g_caret.hwnd);
    if (!w) return 0;
    int ox = 0, oy = 0;
    while (w && w != host) {
        ox += w->x + w->client_x;
        oy += w->y + w->client_y;
        w = w->parent ? wyn_get_window(w->parent) : NULL;
    }
    if (w != host) return 0;
    if (out_x) *out_x = ox + host->client_x;
    if (out_y) *out_y = oy + host->client_y;
    return 1;
}

static void draw_caret_overlay(cairo_t *cr, WynWindow *host) {
    int ox = 0, oy = 0;
    if (!caret_origin_in_host(host, &ox, &oy)) return;
    cairo_save(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_DIFFERENCE);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_rectangle(cr, ox + g_caret.x, oy + g_caret.y, g_caret.w, g_caret.h);
    cairo_fill(cr);
    cairo_restore(cr);
}

static void wyn_caret_request_redraw(void) {
    if (!g_caret.hwnd || g_in_paint || g_in_present || s_in_render_dlg) return;
    WynWindow *host = wyn_get_window(g_caret.hwnd);
    while (host && !host->is_top_level && !host->is_dialog && host->parent) {
        host = wyn_get_window(host->parent);
    }
    if (!host || !host->visible) return;
    if (host->is_dialog) render_dialog_window(host);
    else wyn_present_top_window(host);
}

void CreateCaret(HWND hWnd, HBITMAP hBitmap, int nWidth, int nHeight) {
    (void)hBitmap;
    g_caret.hwnd = hWnd;
    g_caret.w = nWidth > 0 ? nWidth : 2;
    g_caret.h = nHeight > 0 ? nHeight : 14;
    g_caret.x = 0;
    g_caret.y = 0;
    g_caret.show_count = 0;
    g_caret.blink_on = 1;
    g_caret.last_toggle = GetTickCount();
}

void DestroyCaret(void) {
    HWND prev = g_caret.hwnd;
    int was_vis = (g_caret.show_count > 0);
    memset(&g_caret, 0, sizeof(g_caret));
    if (prev && was_vis && !g_in_paint && !g_in_present && !s_in_render_dlg) {
        WynWindow *host = wyn_get_window(prev);
        while (host && !host->is_top_level && !host->is_dialog && host->parent) {
            host = wyn_get_window(host->parent);
        }
        if (host && host->visible) {
            if (host->is_dialog) render_dialog_window(host);
            else wyn_present_top_window(host);
        }
    }
}

void ShowCaret(HWND hWnd) {
    if (!g_caret.hwnd || (hWnd && g_caret.hwnd != hWnd)) return;
    if (g_caret.show_count <= 0) {
        g_caret.show_count = 1;
        g_caret.blink_on = 1;
        g_caret.last_toggle = GetTickCount();
        wyn_caret_request_redraw();
    } else {
        g_caret.show_count++;
    }
}

void HideCaret(HWND hWnd) {
    if (!g_caret.hwnd || (hWnd && g_caret.hwnd != hWnd)) return;
    g_caret.show_count--;
    if (g_caret.show_count == 0) wyn_caret_request_redraw();
}

void SetCaretPos(int X, int Y) {
    g_caret.x = X;
    g_caret.y = Y;
    g_caret.blink_on = 1;
    g_caret.last_toggle = GetTickCount();
    if (g_caret.show_count > 0) wyn_caret_request_redraw();
}

void wyn_present_top_window(WynWindow *top) {
    if (!top || !top->fb || g_in_present) return;
    g_in_present = 1;
    if (!g_in_paint && top->first_child) {
        g_in_paint = 1;
        paint_direct_custom_children(top, top, top->client_x, top->client_y, 0);
        g_in_paint = 0;
    }

    int has_caret = caret_origin_in_host(top, NULL, NULL);
    int has_overlay = (top->hmenu && g_active_menu_idx >= 0) || (top->first_child != NULL) || has_caret;
    if (has_overlay) {
        int w = cairo_image_surface_get_width(top->fb);
        int h = cairo_image_surface_get_height(top->fb);
        cairo_surface_t *comp = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        cairo_t *cr = cairo_create(comp);
        cairo_surface_flush(top->fb);
        cairo_set_source_surface(cr, top->fb, 0, 0);
        cairo_paint(cr);
        for (WynWindow *c = top->first_child; c; c = c->next_sibling) {
            if (c->visible) draw_builtin_control(cr, c, top->client_x, top->client_y);
        }
        if (top->hmenu) {
            wyn_menu_draw_bar(cr, top, g_active_menu_idx);
        }
        if (has_caret) draw_caret_overlay(cr, top);
        cairo_destroy(cr);
        cairo_surface_flush(comp);
        wyn_be_present((const uint32_t *)cairo_image_surface_get_data(comp),
                       w, h, cairo_image_surface_get_stride(comp));
        cairo_surface_destroy(comp);
        g_in_present = 0;
        return;
    }

    if (top->hmenu) {
        cairo_t *cr = cairo_create(top->fb);
        wyn_menu_draw_bar(cr, top, -1);
        cairo_destroy(cr);
    }
    cairo_surface_flush(top->fb);
    wyn_be_present((const uint32_t *)cairo_image_surface_get_data(top->fb),
                   cairo_image_surface_get_width(top->fb),
                   cairo_image_surface_get_height(top->fb),
                   cairo_image_surface_get_stride(top->fb));
    g_in_present = 0;
}

void wyn_draw_window_tree(WynWindow *top) {
    wyn_present_top_window(top);
    if (g_modal_dialog && g_modal_dialog->visible) {
        render_dialog_window(g_modal_dialog);
    }
}

static void paint_top_window(WynWindow *top) {
    if (!top || !top->visible || g_in_paint) return;
    g_in_paint = 1;
    ensure_top_fb(top);
    top->needs_paint = 0;
    mark_custom_children_dirty(top);
    SendMessage(top->hwnd, WM_PAINT, 0, 0);
    paint_direct_custom_children(top, top, top->client_x, top->client_y, 0);
    g_in_paint = 0;
    wyn_present_top_window(top);
}

static void edit_ensure_buf(WynWindow *win, size_t need) {
    if (!win->edit_buf) {
        win->edit_cap = need > 1024 ? need + 256 : 1024;
        win->edit_buf = calloc(1, win->edit_cap);
        size_t sl = strlen(win->text);
        if (sl > 0 && sl < win->edit_cap) {
            memcpy(win->edit_buf, win->text, sl + 1);
            win->edit_len = sl;
            win->edit_caret = sl;
        }
    } else if (need + 1 > win->edit_cap) {
        size_t ncap = win->edit_cap * 2;
        if (ncap < need + 256) ncap = need + 256;
        if (ncap > 65536) ncap = 65536;
        if (ncap > win->edit_cap) {
            char *nb = realloc(win->edit_buf, ncap);
            if (nb) { win->edit_buf = nb; win->edit_cap = ncap; }
        }
    }
}

static void edit_sync_hmem(WynWindow *win) {
    if (!win->edit_hmem) return;
    char *p = (char *)LocalLock(win->edit_hmem);
    size_t sz = 4096;
    if (p && sz > 0) {
        const char *src = win->edit_buf ? win->edit_buf : win->text;
        size_t sl = win->edit_buf ? win->edit_len : strlen(win->text);
        if (sl >= sz) sl = sz - 1;
        memcpy(p, src, sl);
        p[sl] = '\0';
    }
}

static void edit_set_text(WynWindow *win, const char *s) {
    if (!s) s = "";
    snprintf(win->text, sizeof(win->text), "%s", s);
    size_t sl = strlen(s);
    edit_ensure_buf(win, sl);
    if (win->edit_buf) {
        if (sl >= win->edit_cap) sl = win->edit_cap - 1;
        memcpy(win->edit_buf, s, sl);
        win->edit_buf[sl] = '\0';
        win->edit_len = sl;
        win->edit_caret = sl;
    }
    edit_sync_hmem(win);
}

static void edit_insert_chars(WynWindow *win, const char *s, size_t n) {
    if (!s || n == 0) return;
    edit_ensure_buf(win, win->edit_len + n);
    if (!win->edit_buf || win->edit_len + n + 1 > win->edit_cap) return;
    if (win->edit_caret > win->edit_len) win->edit_caret = win->edit_len;
    memmove(win->edit_buf + win->edit_caret + n, win->edit_buf + win->edit_caret,
            win->edit_len - win->edit_caret + 1);
    memcpy(win->edit_buf + win->edit_caret, s, n);
    win->edit_len += n;
    win->edit_caret += n;
    win->edit_modified = 1;
    snprintf(win->text, sizeof(win->text), "%s", win->edit_buf);
    edit_sync_hmem(win);
}

static int ofn_match_patterns(const char *patterns, const char *name);
static int ofn_strcasecmp_ptr(const void *a, const void *b);
static int wyn_dir_fill(HWND hList, UINT attr, const char *spec, UINT add_msg);
static int wyn_lb_dir_fill(HWND hList, UINT attr, const char *spec) {
    return wyn_dir_fill(hList, attr, spec, LB_ADDSTRING);
}

static LRESULT std_control_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    WynWindow *win = wyn_get_window(hwnd);
    if (!win || !win->wndclass) return 0;
    const char *cls = win->wndclass->name;

    if (msg == WM_SETTEXT) {
        if (strcasecmp(cls, "edit") == 0) edit_set_text(win, lp ? (const char *)(uintptr_t)lp : "");
        else snprintf(win->text, sizeof(win->text), "%s", lp ? (const char *)(uintptr_t)lp : "");
        if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
        return TRUE;
    }
    if (msg == WM_GETTEXT) {
        char *dst = (char *)(uintptr_t)lp;
        if (!dst || wp == 0) return 0;
        const char *src = (strcasecmp(cls, "edit") == 0 && win->edit_buf) ? win->edit_buf : win->text;
        int n = snprintf(dst, (size_t)wp, "%s", src);
        return (n < 0) ? 0 : (n >= (int)wp ? (int)wp - 1 : n);
    }
    if (msg == WM_GETTEXTLENGTH) {
        return (strcasecmp(cls, "edit") == 0 && win->edit_buf)
             ? (LRESULT)win->edit_len : (LRESULT)strlen(win->text);
    }
    if (msg == WM_SETFONT) {
        win->hfont = (HFONT)wp;
        return 0;
    }
    if (strcasecmp(cls, "edit") == 0) {
        if (msg == WM_COPY) {
            wyn_be_set_clipboard_text(win->edit_buf ? win->edit_buf : win->text);
            return 0;
        }
        if (msg == WM_CUT) {
            wyn_be_set_clipboard_text(win->edit_buf ? win->edit_buf : win->text);
            edit_set_text(win, "");
            win->edit_modified = 1;
            if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == WM_PASTE) {
            char clip[4096];
            if (wyn_be_get_clipboard_text(clip, sizeof(clip))) {
                edit_insert_chars(win, clip, strlen(clip));
                if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
            }
            return 0;
        }
        if (msg == WM_CLEAR) {
            edit_set_text(win, "");
            win->edit_modified = 1;
            if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == WM_CHAR) {
            char ch = (char)(wp & 0xFF);
            if (ch == '\r') ch = '\n';
            if ((unsigned char)ch >= 0x20 || ch == '\n' || ch == '\t') {
                edit_insert_chars(win, &ch, 1);
                if (win->parent) SendMessage(win->parent, WM_COMMAND, (WPARAM)win->ctrl_id, MAKELONG(hwnd, EN_CHANGE));
                if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
            }
            return 0;
        }
        if (msg == WM_KEYDOWN) {
            edit_ensure_buf(win, 0);
            if (wp == VK_BACK && win->edit_caret > 0 && win->edit_buf) {
                memmove(win->edit_buf + win->edit_caret - 1, win->edit_buf + win->edit_caret,
                        win->edit_len - win->edit_caret + 1);
                win->edit_caret--;
                win->edit_len--;
                win->edit_modified = 1;
                snprintf(win->text, sizeof(win->text), "%s", win->edit_buf);
                edit_sync_hmem(win);
            } else if (wp == VK_DELETE && win->edit_caret < win->edit_len && win->edit_buf) {
                memmove(win->edit_buf + win->edit_caret, win->edit_buf + win->edit_caret + 1,
                        win->edit_len - win->edit_caret);
                win->edit_len--;
                win->edit_modified = 1;
                snprintf(win->text, sizeof(win->text), "%s", win->edit_buf);
                edit_sync_hmem(win);
            } else if (wp == VK_RETURN && (win->style & ES_MULTILINE)) {
                edit_insert_chars(win, "\n", 1);
            } else if (wp == VK_LEFT && win->edit_caret > 0) {
                win->edit_caret--;
            } else if (wp == VK_RIGHT && win->edit_caret < win->edit_len) {
                win->edit_caret++;
            } else if (wp == VK_HOME) {
                while (win->edit_caret > 0 && win->edit_buf && win->edit_buf[win->edit_caret - 1] != '\n')
                    win->edit_caret--;
            } else if (wp == VK_END) {
                while (win->edit_caret < win->edit_len && win->edit_buf && win->edit_buf[win->edit_caret] != '\n')
                    win->edit_caret++;
            }
            if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == EM_GETHANDLE) {
            if (!win->edit_hmem) {
                win->edit_hmem = LocalAlloc(LHND, 4096);
                edit_sync_hmem(win);
            }
            return (LRESULT)win->edit_hmem;
        }
        if (msg == EM_SETHANDLE) {
            win->edit_hmem = (HLOCAL)wp;
            char *p = (char *)LocalLock(win->edit_hmem);
            if (p) edit_set_text(win, p);
            return 0;
        }
        if (msg == EM_GETMODIFY) return win->edit_modified ? 1 : 0;
        if (msg == EM_SETMODIFY) { win->edit_modified = wp ? 1 : 0; return 0; }
        if (msg == EM_GETSEL) { return MAKELONG((WORD)win->edit_caret, (WORD)win->edit_caret); }
        if (msg == EM_SETSEL) {
            size_t pos = (size_t)HIWORD(lp);
            edit_ensure_buf(win, 0);
            win->edit_caret = pos <= win->edit_len ? pos : win->edit_len;
            return 0;
        }
        if (msg == EM_REPLACESEL && lp) {
            const char *s = (const char *)(uintptr_t)lp;
            edit_insert_chars(win, s, strlen(s));
            if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == EM_GETLINECOUNT) {
            const char *src = win->edit_buf ? win->edit_buf : win->text;
            int lines = 1;
            for (const char *p = src; *p; ++p) if (*p == '\n') lines++;
            return lines;
        }
        if (msg == EM_CANUNDO) return 0;
        if (msg == EM_UNDO) return 0;
        if (msg == EM_LIMITTEXT) return 0;
    }

    if (strcasecmp(cls, "static") == 0 && msg == STM_SETICON) {
        win->extra[0] = (LONG)wp;
        return 0;
    }
    if (strcasecmp(cls, "button") == 0) {
        if (msg == BM_GETCHECK) return win->checked ? 1 : 0;
        if (msg == BM_SETCHECK) {
            win->checked = wp ? 1 : 0;
            if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == BM_SETSTATE) {
            win->pressed = wp ? 1 : 0;
            if (g_top_window && !g_modal_dialog) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == BM_GETSTATE) return win->pressed ? 1 : 0;
    }

    if (strcasecmp(cls, "combobox") == 0) {
        if (msg == CB_RESETCONTENT) {
            for (int i = 0; i < win->lb_count; ++i) free(win->lb_items[i].text);
            win->lb_count = 0; win->lb_sel = -1; return 0;
        }
        if (msg == CB_GETCOUNT) return win->lb_count;
        if (msg == CB_GETCURSEL) return win->lb_sel >= 0 ? win->lb_sel : CB_ERR;
        if (msg == CB_SETCURSEL) {
            int idx = (int)(SHORT)wp;
            win->lb_sel = (idx >= 0 && idx < win->lb_count) ? idx : -1;
            if (win->lb_sel >= 0 && win->lb_items[win->lb_sel].text) {
                snprintf(win->text, sizeof(win->text), "%s", win->lb_items[win->lb_sel].text);
            }
            return win->lb_sel >= 0 ? win->lb_sel : CB_ERR;
        }
        if (msg == CB_ADDSTRING || msg == CB_INSERTSTRING) {
            const char *s = lp ? (const char *)(uintptr_t)lp : "";
            if (win->lb_count >= win->lb_cap) {
                int ncap = win->lb_cap ? win->lb_cap * 2 : 16;
                WynListBoxItem *ni = realloc(win->lb_items, (size_t)ncap * sizeof(*ni));
                if (!ni) return CB_ERR;
                win->lb_items = ni; win->lb_cap = ncap;
            }
            int pos = win->lb_count;
            if (msg == CB_INSERTSTRING && (SHORT)wp >= 0 && (int)(SHORT)wp < win->lb_count) {
                pos = (int)(SHORT)wp;
                memmove(&win->lb_items[pos + 1], &win->lb_items[pos],
                        (size_t)(win->lb_count - pos) * sizeof(*win->lb_items));
            }
            win->lb_items[pos].text = strdup(s);
            win->lb_items[pos].data = 0;
            win->lb_count++;
            return pos;
        }
        if (msg == CB_DELETESTRING) {
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return CB_ERR;
            free(win->lb_items[idx].text);
            memmove(&win->lb_items[idx], &win->lb_items[idx + 1],
                    (size_t)(win->lb_count - idx - 1) * sizeof(*win->lb_items));
            win->lb_count--;
            if (win->lb_sel == idx) win->lb_sel = -1;
            else if (win->lb_sel > idx) win->lb_sel--;
            return win->lb_count;
        }
        if (msg == CB_GETLBTEXT) {
            int idx = (int)wp;
            char *dst = (char *)(uintptr_t)lp;
            if (idx < 0 || idx >= win->lb_count || !dst) return CB_ERR;
            strcpy(dst, win->lb_items[idx].text);
            return (LRESULT)strlen(dst);
        }
        if (msg == CB_GETLBTEXTLEN) {
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return CB_ERR;
            return (LRESULT)strlen(win->lb_items[idx].text);
        }
        if (msg == CB_FINDSTRING || msg == CB_SELECTSTRING) {
            const char *needle = lp ? (const char *)(uintptr_t)lp : "";
            size_t nl = strlen(needle);
            for (int i = 0; i < win->lb_count; ++i) {
                if (strncasecmp(win->lb_items[i].text, needle, nl) == 0) {
                    if (msg == CB_SELECTSTRING) {
                        win->lb_sel = i;
                        snprintf(win->text, sizeof(win->text), "%s", win->lb_items[i].text);
                    }
                    return i;
                }
            }
            return CB_ERR;
        }
        if (msg == CB_SETITEMDATA) {
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return CB_ERR;
            win->lb_items[idx].data = (DWORD)lp;
            return 0;
        }
        if (msg == CB_GETITEMDATA) {
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return CB_ERR;
            return (LRESULT)win->lb_items[idx].data;
        }
        if (msg == CB_DIR) {
            const char *spec = lp ? (const char *)(uintptr_t)lp : "*.*";
            return wyn_dir_fill(hwnd, (UINT)wp, spec, CB_ADDSTRING);
        }
        if (msg == CB_LIMITTEXT || msg == CB_SHOWDROPDOWN) return 0;
    }

    if (strcasecmp(cls, "listbox") == 0) {
        if (msg == LB_RESETCONTENT) {
            for (int i = 0; i < win->lb_count; ++i) free(win->lb_items[i].text);
            win->lb_count = 0;
            win->lb_sel = -1;
            win->lb_top = 0;
            win->lb_hpos = 0;
            return 0;
        }
        if (msg == LB_GETCOUNT) return win->lb_count;
        if (msg == LB_GETCURSEL) return win->lb_sel >= 0 ? win->lb_sel : LB_ERR;
        if (msg == LB_SETCURSEL) {
            int idx = (int)(SHORT)wp;
            win->lb_sel = (idx >= 0 && idx < win->lb_count) ? idx : -1;
            return win->lb_sel >= 0 ? win->lb_sel : LB_ERR;
        }
        if (msg == LB_ADDSTRING || msg == LB_INSERTSTRING) {
            int owner_raw = ((win->style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) &&
                             !(win->style & LBS_HASSTRINGS));
            const char *s = (!owner_raw && lp) ? (const char *)(uintptr_t)lp : "";
            if (win->lb_count >= win->lb_cap) {
                int ncap = win->lb_cap ? win->lb_cap * 2 : 32;
                WynListBoxItem *ni = realloc(win->lb_items, (size_t)ncap * sizeof(*ni));
                if (!ni) return LB_ERRSPACE;
                win->lb_items = ni;
                win->lb_cap = ncap;
            }
            int pos = win->lb_count;
            if (msg == LB_INSERTSTRING) {
                if ((SHORT)wp >= 0 && (int)(SHORT)wp < win->lb_count) {
                    pos = (int)(SHORT)wp;
                }
            } else if ((win->style & LBS_SORT) && win->lb_count > 0) {
                if (owner_raw && win->parent) {
                    DWORD new_data = (DWORD)lp;
                    int lo = 0, hi = win->lb_count;
                    while (lo < hi) {
                        int mid = (lo + hi) / 2;
                        COMPAREITEMSTRUCT cis;
                        memset(&cis, 0, sizeof(cis));
                        cis.CtlType = 2; /* ODT_LISTBOX */
                        cis.CtlID = (UINT)win->ctrl_id;
                        cis.hwndItem = hwnd;
                        cis.itemID1 = (UINT)-1;
                        cis.itemData1 = new_data;
                        cis.itemID2 = (UINT)mid;
                        cis.itemData2 = win->lb_items[mid].data;
                        LRESULT cmp = SendMessage(win->parent, WM_COMPAREITEM, (WPARAM)win->ctrl_id, (LPARAM)&cis);
                        if ((int)cmp < 0) hi = mid;
                        else lo = mid + 1;
                    }
                    pos = lo;
                } else if (!owner_raw) {
                    int lo = 0, hi = win->lb_count;
                    while (lo < hi) {
                        int mid = (lo + hi) / 2;
                        const char *ms = win->lb_items[mid].text ? win->lb_items[mid].text : "";
                        if (strcasecmp(s, ms) < 0) hi = mid;
                        else lo = mid + 1;
                    }
                    pos = lo;
                }
            }
            if (pos < win->lb_count) {
                memmove(&win->lb_items[pos + 1], &win->lb_items[pos],
                        (size_t)(win->lb_count - pos) * sizeof(*win->lb_items));
            }
            win->lb_items[pos].text = strdup(s);
            win->lb_items[pos].data = owner_raw ? (DWORD)lp : 0;
            win->lb_count++;
            return pos;
        }
        if (msg == LB_DELETESTRING) {
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return LB_ERR;
            free(win->lb_items[idx].text);
            memmove(&win->lb_items[idx], &win->lb_items[idx + 1],
                    (size_t)(win->lb_count - idx - 1) * sizeof(*win->lb_items));
            win->lb_count--;
            if (win->lb_sel >= win->lb_count) win->lb_sel = win->lb_count - 1;
            return win->lb_count;
        }
        if (msg == LB_GETTEXT) {
            int owner_raw = ((win->style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) &&
                             !(win->style & LBS_HASSTRINGS));
            int idx = (int)wp;
            char *dst = (char *)(uintptr_t)lp;
            if (idx < 0 || idx >= win->lb_count || !dst) return LB_ERR;
            if (owner_raw) {
                memcpy(dst, &win->lb_items[idx].data, sizeof(DWORD));
                return (LRESULT)sizeof(DWORD);
            }
            strcpy(dst, win->lb_items[idx].text);
            return (LRESULT)strlen(dst);
        }
        if (msg == LB_GETTEXTLEN) {
            int owner_raw = ((win->style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) &&
                             !(win->style & LBS_HASSTRINGS));
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return LB_ERR;
            return owner_raw ? (LRESULT)sizeof(DWORD) : (LRESULT)strlen(win->lb_items[idx].text);
        }
        if (msg == LB_GETITEMRECT) {
            int idx = (int)wp;
            LPRECT prc = (LPRECT)(uintptr_t)lp;
            if (idx < 0 || idx >= win->lb_count || !prc) return LB_ERR;
            WynLbLayout l;
            lb_compute_layout(win, &l);
            if (l.is_multi) {
                int col = idx / l.rows_per_col - win->lb_hpos;
                int row = idx % l.rows_per_col;
                prc->left = col * l.col_w;
                prc->top = row * l.row_h;
                prc->right = prc->left + l.col_w;
                prc->bottom = prc->top + l.row_h;
            } else {
                int full_w = (win->lb_hext > l.inner_w) ? win->lb_hext : l.inner_w;
                prc->left = -win->lb_hpos;
                prc->top = (idx - win->lb_top) * l.row_h;
                prc->right = full_w - win->lb_hpos;
                prc->bottom = prc->top + l.row_h;
            }
            return 1;
        }
        if (msg == LB_GETSELCOUNT) return (win->lb_sel >= 0) ? 1 : 0;
        if (msg == LB_GETSEL) {
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return LB_ERR;
            return (idx == win->lb_sel) ? 1 : 0;
        }
        if (msg == LB_SETSEL) {
            int idx = (int)(SHORT)LOWORD(lp);
            if (wp) {
                if (idx >= 0 && idx < win->lb_count) win->lb_sel = idx;
                else if (idx == -1 && win->lb_count > 0) win->lb_sel = 0;
            } else {
                if (idx == -1 || idx == win->lb_sel) win->lb_sel = -1;
            }
            return LB_OKAY;
        }
        if (msg == LB_GETSELITEMS) {
            int max_n = (int)wp;
            INT *arr = (INT *)(uintptr_t)lp;
            if (win->lb_sel >= 0 && max_n > 0 && arr) {
                arr[0] = win->lb_sel;
                return 1;
            }
            return 0;
        }
        if (msg == LB_GETCARETINDEX) return win->lb_sel >= 0 ? win->lb_sel : 0;
        if (msg == LB_SETCARETINDEX) {
            int idx = (int)wp;
            if (idx >= 0 && idx < win->lb_count) win->lb_sel = idx;
            return LB_OKAY;
        }
        if (msg == LB_SELECTSTRING) {
            int owner_raw = ((win->style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) &&
                             !(win->style & LBS_HASSTRINGS));
            if (owner_raw) {
                for (int i = 0; i < win->lb_count; ++i) {
                    if (win->lb_items[i].data == (DWORD)lp) {
                        win->lb_sel = i;
                        return i;
                    }
                }
                return LB_ERR;
            }
            const char *needle = lp ? (const char *)(uintptr_t)lp : "";
            size_t nl = strlen(needle);
            for (int i = 0; i < win->lb_count; ++i) {
                if (strncasecmp(win->lb_items[i].text, needle, nl) == 0) {
                    win->lb_sel = i;
                    return i;
                }
            }
            return LB_ERR;
        }
        if (msg == LB_FINDSTRING) {
            int start = (int)(SHORT)wp;
            if (start < -1) start = -1;
            const char *needle = lp ? (const char *)(uintptr_t)lp : "";
            size_t nl = strlen(needle);
            for (int i = start + 1; i < win->lb_count; ++i) {
                if (strncasecmp(win->lb_items[i].text, needle, nl) == 0) return i;
            }
            for (int i = 0; i <= start && i < win->lb_count; ++i) {
                if (strncasecmp(win->lb_items[i].text, needle, nl) == 0) return i;
            }
            return LB_ERR;
        }
        if (msg == 0x040E /* LB_DIR */) {
            const char *spec = lp ? (const char *)(uintptr_t)lp : "*.*";
            return wyn_lb_dir_fill(hwnd, (UINT)wp, spec);
        }
        if (msg == LB_GETTOPINDEX) return win->lb_top;
        if (msg == LB_SETTOPINDEX) { win->lb_top = (int)wp; return 0; }
        if (msg == LB_SETITEMHEIGHT) {
            if ((int)lp > 0) win->lb_item_h = (int)lp;
            return 0;
        }
        if (msg == LB_SETHORIZONTALEXTENT) {
            win->lb_hext = ((int)wp > 0) ? (int)wp : 0;
            WynLbLayout l;
            lb_compute_layout(win, &l);
            if (win->lb_hpos > l.max_hpos) win->lb_hpos = l.max_hpos;
            return 0;
        }
        if (msg == LB_GETHORIZONTALEXTENT) return win->lb_hext;
        if (msg == LB_SETCOLUMNWIDTH) {
            if ((int)wp > 0) win->lb_col_w = (int)wp;
            return 0;
        }
        if (msg == LB_SETTABSTOPS) return TRUE;
        if (msg == WM_KEYDOWN) {
            if ((win->style & LBS_WANTKEYBOARDINPUT) && win->parent) {
                LRESULT vr = SendMessage(win->parent, WM_VKEYTOITEM, wp,
                                         MAKELONG(hwnd, (WORD)(win->lb_sel >= 0 ? win->lb_sel : 0)));
                if (vr == -2) return 0;
                if (vr >= 0 && vr < win->lb_count) {
                    win->lb_sel = (int)vr;
                    lb_ensure_visible(win, win->lb_sel);
                    SendMessage(win->parent, WM_COMMAND, (WPARAM)win->ctrl_id, MAKELONG(hwnd, LBN_SELCHANGE));
                    if (g_top_window) wyn_present_top_window(g_top_window);
                    return 0;
                }
            }
            if (win->lb_count <= 0) return 0;
            WynLbLayout l;
            lb_compute_layout(win, &l);
            int cur = win->lb_sel >= 0 ? win->lb_sel : 0;
            int next = cur;
            int vk = (int)wp;
            if (vk == VK_UP) next = cur - 1;
            else if (vk == VK_DOWN) next = cur + 1;
            else if (vk == VK_LEFT) {
                if (l.is_multi) next = cur - l.rows_per_col;
                else {
                    win->lb_hpos -= 16;
                    if (win->lb_hpos < 0) win->lb_hpos = 0;
                    if (g_top_window) wyn_present_top_window(g_top_window);
                    return 0;
                }
            } else if (vk == VK_RIGHT) {
                if (l.is_multi) next = cur + l.rows_per_col;
                else {
                    win->lb_hpos += 16;
                    if (win->lb_hpos > l.max_hpos) win->lb_hpos = l.max_hpos;
                    if (g_top_window) wyn_present_top_window(g_top_window);
                    return 0;
                }
            } else if (vk == VK_PRIOR) next = cur - (l.is_multi ? l.rows_per_col * l.vis_cols : l.rows_per_col);
            else if (vk == VK_NEXT) next = cur + (l.is_multi ? l.rows_per_col * l.vis_cols : l.rows_per_col);
            else if (vk == VK_HOME) next = 0;
            else if (vk == VK_END) next = win->lb_count - 1;
            else if (vk == VK_RETURN && win->parent) {
                SendMessage(win->parent, WM_COMMAND, (WPARAM)win->ctrl_id, MAKELONG(hwnd, LBN_DBLCLK));
                return 0;
            } else {
                return 0;
            }
            if (next < 0) next = 0;
            if (next >= win->lb_count) next = win->lb_count - 1;
            if (next != win->lb_sel) {
                win->lb_sel = next;
                lb_ensure_visible(win, next);
                if (win->parent) {
                    SendMessage(win->parent, WM_COMMAND, (WPARAM)win->ctrl_id, MAKELONG(hwnd, LBN_SELCHANGE));
                }
                if (g_top_window) wyn_present_top_window(g_top_window);
            }
            return 0;
        }
        if (msg == WM_CHAR) {
            if ((win->style & LBS_WANTKEYBOARDINPUT) && win->parent) {
                LRESULT cr = SendMessage(win->parent, WM_CHARTOITEM, wp,
                                         MAKELONG(hwnd, (WORD)(win->lb_sel >= 0 ? win->lb_sel : 0)));
                if (cr == -2) return 0;
                if (cr >= 0 && cr < win->lb_count) {
                    win->lb_sel = (int)cr;
                    lb_ensure_visible(win, win->lb_sel);
                    SendMessage(win->parent, WM_COMMAND, (WPARAM)win->ctrl_id, MAKELONG(hwnd, LBN_SELCHANGE));
                    if (g_top_window) wyn_present_top_window(g_top_window);
                    return 0;
                }
            }
            int owner_raw = ((win->style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)) &&
                             !(win->style & LBS_HASSTRINGS));
            if (!owner_raw && win->lb_count > 0 && isprint((int)(unsigned char)wp)) {
                char target_ch = (char)tolower((int)(unsigned char)wp);
                int start = (win->lb_sel >= 0) ? (win->lb_sel + 1) : 0;
                for (int off = 0; off < win->lb_count; ++off) {
                    int idx = (start + off) % win->lb_count;
                    if (win->lb_items[idx].text &&
                        tolower((unsigned char)win->lb_items[idx].text[0]) == target_ch) {
                        win->lb_sel = idx;
                        lb_ensure_visible(win, idx);
                        if (win->parent) {
                            SendMessage(win->parent, WM_COMMAND, (WPARAM)win->ctrl_id, MAKELONG(hwnd, LBN_SELCHANGE));
                        }
                        if (g_top_window) wyn_present_top_window(g_top_window);
                        break;
                    }
                }
            }
            return 0;
        }
        if (msg == LB_SETITEMDATA) {
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return LB_ERR;
            win->lb_items[idx].data = (DWORD)lp;
            return LB_OKAY;
        }
        if (msg == LB_GETITEMDATA) {
            int idx = (int)wp;
            if (idx < 0 || idx >= win->lb_count) return LB_ERR;
            return (LRESULT)win->lb_items[idx].data;
        }
    }

    if (strcasecmp(cls, "mdiclient") == 0) {
        if (msg == WM_MDICREATE && lp) {
            LPMDICREATESTRUCT mcs = (LPMDICREATESTRUCT)(uintptr_t)lp;
            int nkids = 0;
            for (WynWindow *k = win->first_child; k; k = k->next_sibling) nkids++;
            int mx = (mcs->x == CW_USEDEFAULT || mcs->x < 0) ? (8 + (nkids % 4) * 24) : mcs->x;
            int my = (mcs->y == CW_USEDEFAULT || mcs->y < 0) ? (8 + (nkids % 4) * 24) : mcs->y;
            int mw = (mcs->cx == CW_USEDEFAULT || mcs->cx <= 0) ? (win->w > 120 ? win->w - 104 : 360) : mcs->cx;
            int mh = (mcs->cy == CW_USEDEFAULT || mcs->cy <= 0) ? (win->h > 120 ? win->h - 104 : 240) : mcs->cy;
            HWND hc = CreateWindow(mcs->szClass, mcs->szTitle ? mcs->szTitle : "",
                                   mcs->style | WS_CHILD | WS_VISIBLE,
                                   mx, my, mw, mh, hwnd, 0, mcs->hOwner, (LPVOID)mcs);
            WynWindow *cw = wyn_get_window(hc);
            if (cw) {
                mdi_update_client_rect(cw);
                SendMessage(hc, WM_SIZE, SIZENORMAL, MAKELONG(cw->client_w, cw->client_h));
                win->extra[0] = (LONG)hc;
            }
            if (g_top_window) wyn_present_top_window(g_top_window);
            return (LRESULT)hc;
        }
        if (msg == WM_MDIGETACTIVE) {
            return (LRESULT)(win->extra[0] ? (HWND)win->extra[0] : (win->first_child ? win->first_child->hwnd : 0));
        }
        if (msg == WM_MDIACTIVATE && wp) {
            WynWindow *target = wyn_get_window((HWND)wp);
            if (target) mdi_raise_child(win, target);
            if (g_top_window) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == WM_MDIDESTROY && wp) {
            DestroyWindow((HWND)wp);
            if (g_top_window) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == WM_MDICASCADE) {
            int i = 0;
            for (WynWindow *k = win->first_child; k; k = k->next_sibling) {
                if (!k->visible) continue;
                k->style &= ~(WS_MINIMIZE | WS_MAXIMIZE);
                k->x = 8 + (i % 6) * 26;
                k->y = 8 + (i % 6) * 26;
                k->w = win->w > 220 ? win->w - 160 : 300;
                k->h = win->h > 180 ? win->h - 120 : 180;
                mdi_update_client_rect(k);
                SendMessage(k->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(k->client_w, k->client_h));
                i++;
            }
            if (g_top_window) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == WM_MDITILE) {
            int n = 0;
            for (WynWindow *k = win->first_child; k; k = k->next_sibling) {
                if (k->visible && !(k->style & WS_MINIMIZE)) n++;
            }
            if (n > 0) {
                int cols = (n <= 2) ? n : (n <= 4) ? 2 : 3;
                int rows = (n + cols - 1) / cols;
                int cw = win->w / cols;
                int ch = win->h / rows;
                int i = 0;
                for (WynWindow *k = win->first_child; k; k = k->next_sibling) {
                    if (!k->visible || (k->style & WS_MINIMIZE)) continue;
                    k->style &= ~WS_MAXIMIZE;
                    k->x = (i % cols) * cw;
                    k->y = (i / cols) * ch;
                    k->w = cw > 4 ? cw : 40;
                    k->h = ch > 24 ? ch : 40;
                    mdi_update_client_rect(k);
                    SendMessage(k->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(k->client_w, k->client_h));
                    i++;
                }
            }
            if (g_top_window) wyn_present_top_window(g_top_window);
            return 0;
        }
        if (msg == WM_MDIICONARRANGE) {
            mdi_layout_icons(win);
            if (g_top_window) wyn_present_top_window(g_top_window);
            return 0;
        }
        return 0;
    }

    return DefWindowProc(hwnd, msg, wp, lp);
}

void wyn_user_init(HINSTANCE hinst) {
    g_hinst = hinst;
    load_sys_colors_from_ini();
    wyn_seed_default_extensions();
    WNDCLASS wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = std_control_proc;
    wc.hInstance = hinst;
    wc.lpszClassName = "button";
    RegisterClass(&wc);
    wc.lpszClassName = "static";
    RegisterClass(&wc);
    wc.lpszClassName = "edit";
    RegisterClass(&wc);
    wc.lpszClassName = "listbox";
    RegisterClass(&wc);
    wc.lpszClassName = "combobox";
    RegisterClass(&wc);
    wc.lpszClassName = "scrollbar";
    RegisterClass(&wc);
    wc.lpszClassName = "mdiclient";
    RegisterClass(&wc);
    wc.lpszClassName = "#32770";
    RegisterClass(&wc);
}

void wyn_user_shutdown(void) {
    if (g_top_window && g_top_window->fb) {
        cairo_surface_destroy(g_top_window->fb);
        g_top_window->fb = NULL;
    }
}

ATOM RegisterClass(const WNDCLASS *lpWndClass) {
    if (!lpWndClass || !lpWndClass->lpszClassName) return 0;
    if (find_class(lpWndClass->lpszClassName)) return 1;
    WynWndClass *c = calloc(1, sizeof(*c));
    snprintf(c->name, sizeof(c->name), "%s", lpWndClass->lpszClassName);
    c->style = lpWndClass->style;
    c->proc = lpWndClass->lpfnWndProc;
    c->cls_extra = lpWndClass->cbClsExtra;
    c->wnd_extra = lpWndClass->cbWndExtra;
    c->hinst = lpWndClass->hInstance;
    c->hicon = lpWndClass->hIcon;
    c->hcursor = lpWndClass->hCursor;
    c->hbr_bg = lpWndClass->hbrBackground;
    if (lpWndClass->lpszMenuName) {
        if (IS_INTRESOURCE(lpWndClass->lpszMenuName)) {
            c->menu_id = (WORD)(uintptr_t)lpWndClass->lpszMenuName;
        } else {
            c->menu_name = strdup(lpWndClass->lpszMenuName);
        }
    }
    c->next = g_classes;
    g_classes = c;
    return 1;
}

HWND CreateWindow(LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle,
                  int x, int y, int nWidth, int nHeight,
                  HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam) {
    return CreateWindowEx(0, lpClassName, lpWindowName, dwStyle,
                          x, y, nWidth, nHeight, hWndParent, hMenu, hInstance, lpParam);
}

HWND CreateWindowEx(DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle,
                    int x, int y, int nWidth, int nHeight,
                    HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam) {
    (void)lpParam;
    if (!lpClassName) return 0;
    WynWndClass *wc = find_class(lpClassName);
    if (!wc) return 0;

    WynWindow *win = calloc(1, sizeof(*win));
    win->wndclass = wc;
    win->style = dwStyle;
    win->ex_style = dwExStyle;
    int is_child = (hWndParent != 0 || (dwStyle & WS_CHILD) != 0);
    win->x = (x == CW_USEDEFAULT) ? (is_child ? 0 : 100) : x;
    win->y = (y == CW_USEDEFAULT) ? (is_child ? 0 : 100) : y;
    win->w = (nWidth == CW_USEDEFAULT || (!is_child && nWidth <= 0)) ? 320 : (nWidth < 0 ? 0 : nWidth);
    win->h = (nHeight == CW_USEDEFAULT || (!is_child && nHeight <= 0)) ? 240 : (nHeight < 0 ? 0 : nHeight);
    win->parent = hWndParent;
    win->hinst = hInstance;
    win->enabled = 1;
    win->visible = (dwStyle & WS_VISIBLE) ? 1 : 0;
    if (lpWindowName) snprintf(win->text, sizeof(win->text), "%s", lpWindowName);

    win->hwnd = wyn_handle_alloc(WYN_OBJ_WINDOW, win);

    if (hWndParent == 0 && !(dwStyle & WS_CHILD)) {
        int sw = 1280, sh = 720;
        wyn_be_get_screen_size(&sw, &sh);
        if (nWidth == CW_USEDEFAULT && sw > 120) win->w = (sw - 48 > 960) ? 960 : sw - 48;
        if ((nHeight == CW_USEDEFAULT || (nWidth == CW_USEDEFAULT && nHeight == 0)) && sh > 120) win->h = (sh - 64 > 580) ? 580 : sh - 64;
        if (win->w > sw - 48 && sw > 120) win->w = sw - 48;
        if (win->h > sh - 64 && sh > 120) win->h = sh - 64;
        win->is_top_level = 1;
        if (hMenu) {
            win->hmenu = hMenu;
        } else if (wc->menu_id) {
            win->hmenu = LoadMenu(hInstance, MAKEINTRESOURCE(wc->menu_id));
        } else if (wc->menu_name) {
            win->hmenu = LoadMenu(hInstance, wc->menu_name);
        }
        update_client_metrics(win);
        ensure_top_fb(win);
        g_top_window = win;
        wyn_be_create_window(win->text, win->w, win->h, (dwStyle & WS_THICKFRAME) != 0);
        if (wc->hicon) {
            WynIconObj *ic = wyn_handle_get(wc->hicon, WYN_OBJ_ICON);
            if (ic && ic->surface) {
                cairo_surface_flush(ic->surface);
                wyn_be_set_icon_rgba((const uint32_t *)cairo_image_surface_get_data(ic->surface),
                                     ic->width, ic->height);
            }
        }
        if (win->visible) wyn_be_show_window(1);
    } else {
        win->ctrl_id = (int)hMenu;
        update_client_metrics(win);
        WynWindow *parent = wyn_get_window(hWndParent);
        if (parent) {
            if (!parent->first_child) {
                parent->first_child = win;
            } else {
                WynWindow *tail = parent->first_child;
                while (tail->next_sibling) tail = tail->next_sibling;
                tail->next_sibling = win;
                win->prev_sibling = tail;
            }
        }
    }

    CREATESTRUCT cs;
    memset(&cs, 0, sizeof(cs));
    cs.hInstance = hInstance;
    cs.hMenu = hMenu;
    cs.hwndParent = hWndParent;
    cs.x = win->x;
    cs.y = win->y;
    cs.cx = win->w;
    cs.cy = win->h;
    cs.style = (LONG)dwStyle;
    cs.lpszName = lpWindowName;
    cs.lpszClass = lpClassName;
    cs.lpCreateParams = lpParam;
    SendMessage(win->hwnd, WM_CREATE, 0, (LPARAM)(uintptr_t)&cs);
    if (win->is_top_level && win->visible) {
        SendMessage(win->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(win->client_w, win->client_h));
    }
    return win->hwnd;
}

BOOL DestroyWindow(HWND hWnd) {
    WynWindow *win = wyn_get_window(hWnd);
    if (!win) return FALSE;
    int mslot = win->modeless_slot;
    SendMessage(hWnd, WM_DESTROY, 0, 0);
    while (win->first_child) {
        WynWindow *ch = win->first_child;
        win->first_child = ch->next_sibling;
        if (win->first_child) win->first_child->prev_sibling = NULL;
        ch->parent = 0;
        ch->prev_sibling = NULL;
        ch->next_sibling = NULL;
        if (g_focus_hwnd == ch->hwnd) g_focus_hwnd = 0;
        DestroyWindow(ch->hwnd);
    }
    if (g_focus_hwnd == hWnd || (win->dlg_focus_hwnd && g_focus_hwnd == win->dlg_focus_hwnd)) {
        g_focus_hwnd = 0;
    }
    if (g_capture_hwnd == hWnd) g_capture_hwnd = 0;
    if (g_sb_drag_hwnd == hWnd) { g_sb_drag_hwnd = 0; g_sb_drag_bar = -1; }
    if (win->parent) {
        WynWindow *par = wyn_get_window(win->parent);
        if (par) {
            if (win->prev_sibling) win->prev_sibling->next_sibling = win->next_sibling;
            else if (par->first_child == win) par->first_child = win->next_sibling;
            if (win->next_sibling) win->next_sibling->prev_sibling = win->prev_sibling;
        }
    }
    win->prev_sibling = NULL;
    win->next_sibling = NULL;
    if (win->edit_buf) free(win->edit_buf);
    if (win->lb_items) {
        for (int i = 0; i < win->lb_count; ++i) free(win->lb_items[i].text);
        free(win->lb_items);
    }
    if (win->fb) cairo_surface_destroy(win->fb);
    if (mslot > 0 && mslot <= 8) {
        if (g_modeless_dlgs[mslot - 1] == win) g_modeless_dlgs[mslot - 1] = NULL;
        wyn_be_destroy_modeless_dialog(mslot - 1);
    } else if (g_top_window == win) {
        g_top_window = NULL;
        wyn_be_destroy_window();
    }
    free(win);
    wyn_handle_free(hWnd);
    return TRUE;
}

BOOL ShowWindow(HWND hWnd, int nCmdShow) {
    WynWindow *win = wyn_get_window(hWnd);
    if (!win) return FALSE;
    int prev = win->visible;
    if (nCmdShow == SW_HIDE) {
        win->visible = 0;
        if (win->modeless_slot > 0) wyn_be_show_modeless_dialog(win->modeless_slot - 1, 0);
        else if (win->is_top_level) wyn_be_show_window(0);
    } else if (nCmdShow == SW_SHOWMINIMIZED || nCmdShow == SW_MINIMIZE || nCmdShow == SW_SHOWMINNOACTIVE) {
        WynWindow *par = win->parent ? wyn_get_window(win->parent) : NULL;
        if (par && par->wndclass && strcasecmp(par->wndclass->name, "mdiclient") == 0) {
            mdi_minimize_child(par, win);
        } else {
            win->style |= WS_MINIMIZE;
        }
        win->iconic = 1;
        win->visible = 1;
    } else {
        WynWindow *par = win->parent ? wyn_get_window(win->parent) : NULL;
        if (par && par->wndclass && strcasecmp(par->wndclass->name, "mdiclient") == 0 && (win->style & WS_MINIMIZE)) {
            mdi_restore_child(par, win);
        }
        win->style &= ~WS_MINIMIZE;
        win->iconic = 0;
        win->visible = 1;
        if (win->modeless_slot > 0) {
            wyn_be_show_modeless_dialog(win->modeless_slot - 1, 1);
            if (!s_in_render_dlg && !g_in_paint) render_dialog_window(win);
        } else if (win->is_top_level) {
            wyn_be_show_window(1);
            if (!prev) {
                SendMessage(win->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(win->client_w, win->client_h));
                SendMessage(win->hwnd, WM_ACTIVATE, 1, 0);
            }
            win->needs_paint = 1;
        }
    }
    return prev;
}

BOOL UpdateWindow(HWND hWnd) {
    WynWindow *win = wyn_get_window(hWnd);
    if (!win) return FALSE;
    if (win->is_top_level) paint_top_window(win);
    return TRUE;
}

BOOL MoveWindow(HWND hWnd, int x, int y, int nWidth, int nHeight, BOOL bRepaint) {
    WynWindow *win = wyn_get_window(hWnd);
    if (!win) return FALSE;
    int nw = nWidth > 0 ? nWidth : 1;
    int nh = nHeight > 0 ? nHeight : 1;
    int resized = (nw != win->w || nh != win->h);
    win->x = x;
    win->y = y;
    win->w = nw;
    win->h = nh;
    update_client_metrics(win);
    wyn_gdi_sync_window_dcs();
    if (win->is_top_level) {
        ensure_top_fb(win);
        wyn_be_resize_window(win->w, win->h);
        SendMessage(win->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(win->client_w, win->client_h));
        if (bRepaint) win->needs_paint = 1;
    } else if (win->is_dialog) {
        if (resized && win->fb) {
            cairo_surface_destroy(win->fb);
            win->fb = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, win->w, win->h);
        }
        if (win->modeless_slot > 0) {
            wyn_be_resize_modeless_dialog(win->modeless_slot - 1, win->w, win->h);
        } else {
            wyn_be_resize_dialog(win->w, win->h);
        }
        if (resized && win->dlg_proc) {
            win->dlg_proc(win->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(win->client_w, win->client_h));
        }
        if (bRepaint && !s_in_render_dlg && !g_in_paint) {
            render_dialog_window(win);
        }
    } else if (resized && win->wndclass && win->wndclass->proc) {
        SendMessage(win->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(win->client_w, win->client_h));
    }
    return TRUE;
}

BOOL SetWindowPos(HWND hWnd, HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags) {
    (void)hWndInsertAfter;
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return FALSE;
    int nx = (uFlags & SWP_NOMOVE) ? w->x : X;
    int ny = (uFlags & SWP_NOMOVE) ? w->y : Y;
    int nw = (uFlags & SWP_NOSIZE) ? w->w : cx;
    int nh = (uFlags & SWP_NOSIZE) ? w->h : cy;
    MoveWindow(hWnd, nx, ny, nw, nh, !(uFlags & SWP_NOREDRAW));
    if (uFlags & SWP_SHOWWINDOW) ShowWindow(hWnd, SW_SHOW);
    if (uFlags & SWP_HIDEWINDOW) ShowWindow(hWnd, SW_HIDE);
    return TRUE;
}

HWND GetWindow(HWND hWnd, UINT uCmd) {
    if (wyn_remote_is_hwnd(hWnd)) {
        if (uCmd == GW_HWNDNEXT) return wyn_remote_next_hwnd(hWnd);
        if (uCmd == GW_OWNER) return 0;
        return 0;
    }
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    switch (uCmd) {
        case GW_CHILD:     return w->first_child ? w->first_child->hwnd : 0;
        case GW_HWNDNEXT:  return w->next_sibling ? w->next_sibling->hwnd : 0;
        case GW_HWNDPREV:  return w->prev_sibling ? w->prev_sibling->hwnd : 0;
        case GW_OWNER:     return w->parent;
        case GW_HWNDFIRST:
            if ((w->is_dialog || w->is_top_level) && wyn_ipc_available()) {
                HWND rh = wyn_remote_first_hwnd();
                if (rh) return rh;
            }
            return (w->parent && wyn_get_window(w->parent)->first_child)
                 ? wyn_get_window(w->parent)->first_child->hwnd : hWnd;
        default:           return 0;
    }
}

LONG GetWindowLong(HWND hWnd, int nIndex) {
    if (wyn_remote_is_hwnd(hWnd)) {
        return (nIndex == GWL_STYLE) ? (LONG)WS_VISIBLE : 0;
    }
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    if (nIndex == GWL_STYLE) return (LONG)w->style;
    if (nIndex == GWL_EXSTYLE) return (LONG)w->ex_style;
    if (nIndex == GWL_WNDPROC) {
        return (LONG)(uintptr_t)(w->proc_override ? w->proc_override : (w->wndclass ? w->wndclass->proc : NULL));
    }
    if (nIndex >= 0 && nIndex < 32) return w->extra[nIndex / 2];
    return 0;
}

LONG SetWindowLong(HWND hWnd, int nIndex, LONG dwNewLong) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    if (nIndex == GWL_STYLE) { LONG old = (LONG)w->style; w->style = (DWORD)dwNewLong; return old; }
    if (nIndex == GWL_EXSTYLE) { LONG old = (LONG)w->ex_style; w->ex_style = (DWORD)dwNewLong; return old; }
    if (nIndex == GWL_WNDPROC) {
        /* 32-bit LONG cannot hold a 64-bit WNDPROC on LP64; use WynSetWindowProc(). */
        return 0;
    }
    if (nIndex >= 0 && nIndex < 32) { LONG old = w->extra[nIndex / 2]; w->extra[nIndex / 2] = dwNewLong; return old; }
    return 0;
}

WORD GetWindowWord(HWND hWnd, int nIndex) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    if (nIndex == GWW_ID) return (WORD)w->ctrl_id;
    if (nIndex == GWW_HINSTANCE) return (WORD)w->hinst;
    if (nIndex == GWW_HWNDPARENT) return (WORD)w->parent;
    if (nIndex >= 0 && nIndex < 32) return (WORD)w->extra[nIndex / 2];
    return 0;
}

WORD SetWindowWord(HWND hWnd, int nIndex, WORD wNewWord) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    if (nIndex == GWW_ID) { WORD old = (WORD)w->ctrl_id; w->ctrl_id = wNewWord; return old; }
    if (nIndex >= 0 && nIndex < 32) { WORD old = (WORD)w->extra[nIndex / 2]; w->extra[nIndex / 2] = wNewWord; return old; }
    return 0;
}

HTASK GetWindowTask(HWND hWnd) { (void)hWnd; return 1; }
int   GetKeyState(int nVirtKey) { return wyn_be_get_key_state(nVirtKey); }
int   GetAsyncKeyState(int vKey) { return wyn_be_get_key_state(vKey); }

BOOL BringWindowToTop(HWND hWnd) {
    if (wyn_remote_is_hwnd(hWnd)) {
        wyn_remote_focus(hWnd);
        return TRUE;
    }
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return FALSE;
    if (w->is_top_level || w->is_dialog) return TRUE;
    WynWindow *parent = w->parent ? wyn_get_window(w->parent) : NULL;
    if (!parent || !parent->first_child || !w->next_sibling) return TRUE;
    if (w->prev_sibling) w->prev_sibling->next_sibling = w->next_sibling;
    else parent->first_child = w->next_sibling;
    w->next_sibling->prev_sibling = w->prev_sibling;
    WynWindow *tail = parent->first_child;
    while (tail->next_sibling) tail = tail->next_sibling;
    tail->next_sibling = w;
    w->prev_sibling = tail;
    w->next_sibling = NULL;
    InvalidateRect(parent->hwnd, NULL, FALSE);
    return TRUE;
}
void SwitchToThisWindow(HWND hWnd, BOOL fAltTab) {
    (void)fAltTab;
    if (wyn_remote_is_hwnd(hWnd)) wyn_remote_focus(hWnd);
}
UINT ArrangeIconicWindows(HWND hWnd) {
    (void)hWnd;
    if (wyn_ipc_available()) wyn_ipc_send_cmd("ARRANGE", NULL, 0);
    return 0;
}
void TileChildWindows(HWND hwndParent, WORD wAction) {
    (void)hwndParent; (void)wAction;
    if (wyn_ipc_available()) wyn_ipc_send_cmd("TILE", NULL, 0);
}
void CascadeChildWindows(HWND hwndParent, WORD wAction) {
    (void)hwndParent; (void)wAction;
    if (wyn_ipc_available()) wyn_ipc_send_cmd("CASCADE", NULL, 0);
}
BOOL IsWinoldapTask(HTASK hTask) { (void)hTask; return FALSE; }
HWND SetActiveWindow(HWND hWnd) {
    if (wyn_remote_is_hwnd(hWnd)) {
        wyn_remote_focus(hWnd);
        return hWnd;
    }
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    HWND prev = wyn_get_active_window();
    if (prev != hWnd) {
        if (prev && wyn_get_window(prev)) queue_push(prev, WM_ACTIVATE, 0, (LPARAM)hWnd);
        BringWindowToTop(hWnd);
        queue_push(hWnd, WM_ACTIVATE, 1, (LPARAM)prev);
    }
    return prev;
}
int  ShowCursor(BOOL bShow) { return bShow ? 1 : 0; }
BOOL MapDialogRect(HWND hDlg, LPRECT lpRect) {
    (void)hDlg;
    if (!lpRect) return FALSE;
    lpRect->left   = (lpRect->left * 9) / 4;
    lpRect->right  = (lpRect->right * 9) / 4;
    lpRect->top    = lpRect->top * 2;
    lpRect->bottom = lpRect->bottom * 2;
    return TRUE;
}
BOOL IsIconic(HWND hWnd) { WynWindow *w = wyn_get_window(hWnd); return w ? w->iconic : FALSE; }
BOOL IsZoomed(HWND hWnd) { WynWindow *w = wyn_get_window(hWnd); return (w && (w->style & WS_MAXIMIZE)) ? TRUE : FALSE; }
BOOL IsChild(HWND hWndParent, HWND hWnd) {
    if (!hWndParent || !hWnd) return FALSE;
    WynWindow *w = wyn_get_window(hWnd);
    while (w && w->parent) {
        if (w->parent == hWndParent) return TRUE;
        w = wyn_get_window(w->parent);
    }
    return FALSE;
}
BOOL IsWindow(HWND hWnd) {
    return wyn_remote_is_hwnd(hWnd) ? wyn_remote_exists(hWnd) : (wyn_get_window(hWnd) != NULL);
}
BOOL IsWindowVisible(HWND hWnd) {
    if (wyn_remote_is_hwnd(hWnd)) return wyn_remote_exists(hWnd);
    WynWindow *w = wyn_get_window(hWnd);
    return w ? w->visible : FALSE;
}
BOOL IsWindowEnabled(HWND hWnd) { WynWindow *w = wyn_get_window(hWnd); return w ? w->enabled : FALSE; }
BOOL EnableWindow(HWND hWnd, BOOL bEnable) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return FALSE;
    BOOL prev = !w->enabled;
    w->enabled = bEnable ? 1 : 0;
    WynWindow *md = find_modeless_owner(w);
    if (md && !s_in_render_dlg && !g_in_paint) render_dialog_window(md);
    return prev;
}

HWND FindWindow(LPCSTR lpClassName, LPCSTR lpWindowName) {
    if (!g_top_window) return 0;
    int cm = !lpClassName || strcasecmp(g_top_window->wndclass->name, lpClassName) == 0;
    int tm = !lpWindowName || strcmp(g_top_window->text, lpWindowName) == 0;
    return (cm && tm) ? g_top_window->hwnd : 0;
}

HWND GetDesktopWindow(void) { return g_top_window ? g_top_window->hwnd : 0; }
HWND GetLastActivePopup(HWND hWnd) {
    if (wyn_remote_is_hwnd(hWnd)) return hWnd;
    return g_modal_dialog ? g_modal_dialog->hwnd : hWnd;
}

HWND GetSysModalWindow(void) {
    return 0;
}

LPARAM GetClassLong(HWND hWnd, int nIndex) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !w->wndclass) return 0;
    if (nIndex == -24 /* GCL_WNDPROC */) return (LPARAM)(uintptr_t)w->wndclass->proc;
    return 0;
}
HWND GetParent(HWND hWnd) { WynWindow *w = wyn_get_window(hWnd); return w ? w->parent : 0; }
HWND GetFocus(void) { return g_focus_hwnd ? g_focus_hwnd : (g_top_window ? g_top_window->hwnd : 0); }
HWND wyn_get_active_window(void) {
    if (g_modal_dialog && g_modal_dialog->visible) return g_modal_dialog->hwnd;
    return g_top_window ? g_top_window->hwnd : 0;
}
static int handle_listbox_sb_hit(WynWindow *lb, int tx, int ty, int drag_sx, int drag_sy, int is_dblclk) {
    WynLbLayout l;
    lb_compute_layout(lb, &l);
    if (l.has_vsb && tx >= lb->w - 16 && (!l.has_hsb || ty < lb->h - 16)) {
        int bar_h = l.has_hsb ? (lb->h - 17) : (lb->h - 2);
        if (ty < 17) {
            if (lb->lb_top > 0) lb->lb_top--;
        } else if (ty >= 1 + bar_h - 16) {
            if (lb->lb_top < l.max_top) lb->lb_top++;
        } else if (!is_dblclk && drag_sy >= 0 && l.vsb_thumb_len > 0 &&
                   ty >= l.vsb_thumb_y && ty < l.vsb_thumb_y + l.vsb_thumb_len) {
            g_sb_drag_hwnd = lb->hwnd;
            g_sb_drag_bar = SB_VERT;
            g_sb_drag_start_px = drag_sy;
            g_sb_drag_start_pos = lb->lb_top;
            g_sb_drag_travel = l.vsb_travel;
            g_sb_drag_min = 0;
            g_sb_drag_max = l.max_top;
        } else if (ty < l.vsb_thumb_y) {
            lb->lb_top -= l.rows_per_col;
            if (lb->lb_top < 0) lb->lb_top = 0;
        } else if (ty >= l.vsb_thumb_y + l.vsb_thumb_len) {
            lb->lb_top += l.rows_per_col;
            if (lb->lb_top > l.max_top) lb->lb_top = l.max_top;
        }
        return 1;
    }
    if (l.has_hsb && ty >= lb->h - 16 && (!l.has_vsb || tx < lb->w - 16)) {
        int bar_w = l.has_vsb ? (lb->w - 17) : (lb->w - 2);
        int step = l.is_multi ? 1 : 24;
        int page = l.is_multi ? l.vis_cols : (l.inner_w > 32 ? l.inner_w - 24 : 32);
        if (tx < 17) {
            lb->lb_hpos -= step;
            if (lb->lb_hpos < 0) lb->lb_hpos = 0;
        } else if (tx >= 1 + bar_w - 16) {
            lb->lb_hpos += step;
            if (lb->lb_hpos > l.max_hpos) lb->lb_hpos = l.max_hpos;
        } else if (!is_dblclk && drag_sx >= 0 && l.hsb_thumb_len > 0 &&
                   tx >= l.hsb_thumb_x && tx < l.hsb_thumb_x + l.hsb_thumb_len) {
            g_sb_drag_hwnd = lb->hwnd;
            g_sb_drag_bar = SB_HORZ;
            g_sb_drag_start_px = drag_sx;
            g_sb_drag_start_pos = lb->lb_hpos;
            g_sb_drag_travel = l.hsb_travel;
            g_sb_drag_min = 0;
            g_sb_drag_max = l.max_hpos;
        } else if (tx < l.hsb_thumb_x) {
            lb->lb_hpos -= page;
            if (lb->lb_hpos < 0) lb->lb_hpos = 0;
        } else if (tx >= l.hsb_thumb_x + l.hsb_thumb_len) {
            lb->lb_hpos += page;
            if (lb->lb_hpos > l.max_hpos) lb->lb_hpos = l.max_hpos;
        }
        return 1;
    }
    if (l.has_vsb && l.has_hsb && tx >= lb->w - 16 && ty >= lb->h - 16) {
        return 1;
    }
    return 0;
}

HWND SetFocus(HWND hWnd) {
    HWND prev = g_focus_hwnd;
    if (prev == hWnd) return prev;
    g_focus_hwnd = hWnd;
    WynWindow *pw = prev ? wyn_get_window(prev) : NULL;
    if (pw && pw->wndclass && strcasecmp(pw->wndclass->name, "listbox") == 0 && pw->parent) {
        SendMessage(pw->parent, WM_COMMAND, (WPARAM)pw->ctrl_id, MAKELONG(pw->hwnd, LBN_KILLFOCUS));
    }
    WynWindow *nw = hWnd ? wyn_get_window(hWnd) : NULL;
    if (nw && nw->wndclass && strcasecmp(nw->wndclass->name, "listbox") == 0 && nw->parent) {
        SendMessage(nw->parent, WM_COMMAND, (WPARAM)nw->ctrl_id, MAKELONG(nw->hwnd, LBN_SETFOCUS));
    }
    return prev;
}
HWND SetCapture(HWND hWnd) { HWND prev = g_capture_hwnd; g_capture_hwnd = hWnd; return prev; }
BOOL ReleaseCapture(void) { g_capture_hwnd = 0; return TRUE; }

BOOL SetWindowText(HWND hWnd, LPCSTR lpString) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return FALSE;
    const char *txt = lpString ? lpString : "";
    if (!w->is_top_level && !w->is_dialog && w->wndclass &&
        strcasecmp(w->wndclass->name, "edit") == 0) {
        edit_set_text(w, txt);
    } else {
        snprintf(w->text, sizeof(w->text), "%s", txt);
    }
    if (!w->is_top_level && !w->is_dialog && w->wndclass && w->wndclass->proc &&
        w->wndclass->proc != DefWindowProc && w->wndclass->proc != std_control_proc) {
        static int s_in_settext = 0;
        if (!s_in_settext) {
            s_in_settext = 1;
            w->wndclass->proc(hWnd, WM_SETTEXT, 0, (LPARAM)(uintptr_t)txt);
            s_in_settext = 0;
        }
    }
    if (w->is_top_level) {
        wyn_be_set_title(w->text);
    } else if (w->is_dialog) {
        if (w->modeless_slot > 0) wyn_be_set_modeless_dialog_title(w->modeless_slot - 1, w->text);
        else wyn_be_set_dialog_title(w->text);
    } else if (w->visible && w->parent) {
        WynWindow *top = wyn_get_window(w->parent);
        while (top && !top->is_top_level && !top->is_dialog && top->parent) {
            top = wyn_get_window(top->parent);
        }
        if (top && top->visible && top->fb && !s_in_render_dlg && !g_in_paint) {
            if (top->is_dialog) render_dialog_window(top);
            else wyn_present_top_window(top);
        }
    }
    return TRUE;
}

int GetWindowText(HWND hWnd, LPSTR lpString, int nMaxCount) {
    if (wyn_remote_is_hwnd(hWnd)) {
        return wyn_remote_get_title(hWnd, lpString, nMaxCount);
    }
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !lpString || nMaxCount <= 0) return 0;
    int n = snprintf(lpString, (size_t)nMaxCount, "%s", w->text);
    return (n < 0) ? 0 : (n >= nMaxCount ? nMaxCount - 1 : n);
}

int GetWindowTextLength(HWND hWnd) {
    WynWindow *w = wyn_get_window(hWnd);
    return w ? (int)strlen(w->text) : 0;
}

int GetClassName(HWND hWnd, LPSTR lpClassName, int nMaxCount) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !w->wndclass || !lpClassName || nMaxCount <= 0) return 0;
    int n = snprintf(lpClassName, (size_t)nMaxCount, "%s", w->wndclass->name);
    return (n < 0) ? 0 : (n >= nMaxCount ? nMaxCount - 1 : n);
}

BOOL GetClientRect(HWND hWnd, LPRECT lpRect) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !lpRect) return FALSE;
    SetRect(lpRect, 0, 0, w->client_w, w->client_h);
    return TRUE;
}

static void win_screen_origin(WynWindow *w, int *ox, int *oy) {
    int x = 0, y = 0;
    for (WynWindow *cur = w; cur; cur = cur->parent ? wyn_get_window(cur->parent) : NULL) {
        x += cur->x;
        y += cur->y;
        if (cur != w) {
            x += cur->client_x;
            y += cur->client_y;
        }
        if (cur->is_top_level) break;
    }
    *ox = x;
    *oy = y;
}

BOOL GetWindowRect(HWND hWnd, LPRECT lpRect) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !lpRect) return FALSE;
    int ox = 0, oy = 0;
    win_screen_origin(w, &ox, &oy);
    SetRect(lpRect, ox, oy, ox + w->w, oy + w->h);
    return TRUE;
}

BOOL ClientToScreen(HWND hWnd, LPPOINT lpPoint) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !lpPoint) return FALSE;
    int ox = 0, oy = 0;
    win_screen_origin(w, &ox, &oy);
    lpPoint->x += ox + w->client_x;
    lpPoint->y += oy + w->client_y;
    return TRUE;
}

BOOL ScreenToClient(HWND hWnd, LPPOINT lpPoint) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !lpPoint) return FALSE;
    int ox = 0, oy = 0;
    win_screen_origin(w, &ox, &oy);
    lpPoint->x -= ox + w->client_x;
    lpPoint->y -= oy + w->client_y;
    return TRUE;
}

BOOL InvalidateRect(HWND hWnd, const RECT *lpRect, BOOL bErase) {
    (void)lpRect; (void)bErase;
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return FALSE;
    w->needs_paint = 1;
    for (WynWindow *p = w->parent ? wyn_get_window(w->parent) : NULL; p;
         p = p->parent ? wyn_get_window(p->parent) : NULL) {
        p->needs_paint = 1;
        if (p->is_top_level) break;
    }
    return TRUE;
}

BOOL ValidateRect(HWND hWnd, const RECT *lpRect) {
    (void)lpRect;
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return FALSE;
    w->needs_paint = 0;
    return TRUE;
}

HDC BeginPaint(HWND hWnd, LPPAINTSTRUCT lpPaint) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !lpPaint) return 0;
    memset(lpPaint, 0, sizeof(*lpPaint));
    lpPaint->hdc = wyn_gdi_create_window_dc(w, 1);
    lpPaint->fErase = TRUE;
    SetRect(&lpPaint->rcPaint, 0, 0, w->client_w, w->client_h);
    w->needs_paint = 0;
    return lpPaint->hdc;
}

BOOL EndPaint(HWND hWnd, const PAINTSTRUCT *lpPaint) {
    if (!lpPaint) return FALSE;
    if (lpPaint->hdc) DeleteDC(lpPaint->hdc);
    if (g_top_window && hWnd == g_top_window->hwnd && !g_modal_dialog && !g_in_paint) {
        wyn_present_top_window(g_top_window);
    }
    return TRUE;
}

HDC GetDC(HWND hWnd) {
    if (hWnd == 0) {
        /* Screen DC (used for GetTextMetrics / GetDeviceCaps). */
        return CreateCompatibleDC(0);
    }
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    return wyn_gdi_create_window_dc(w, 1);
}

int ReleaseDC(HWND hWnd, HDC hDC) {
    (void)hWnd;
    int ok = DeleteDC(hDC) ? 1 : 0;
    if (g_top_window && g_top_window->visible && !g_modal_dialog && !g_in_paint) {
        wyn_present_top_window(g_top_window);
    }
    return ok;
}

/* ---- Timers ---- */
UINT SetTimer(HWND hWnd, UINT nIDEvent, UINT uElapse, TIMERPROC lpTimerFunc) {
    for (int i = 0; i < WYN_MAX_TIMERS; ++i) {
        if (g_timers[i].active && g_timers[i].hwnd == hWnd && g_timers[i].id == nIDEvent) {
            g_timers[i].interval_ms = uElapse ? uElapse : 1;
            g_timers[i].next_fire = GetTickCount() + g_timers[i].interval_ms;
            g_timers[i].proc = lpTimerFunc;
            return nIDEvent ? nIDEvent : 1;
        }
    }
    for (int i = 0; i < WYN_MAX_TIMERS; ++i) {
        if (!g_timers[i].active) {
            g_timers[i].active = 1;
            g_timers[i].hwnd = hWnd;
            g_timers[i].id = nIDEvent ? nIDEvent : (UINT)(i + 1);
            g_timers[i].interval_ms = uElapse ? uElapse : 1;
            g_timers[i].next_fire = GetTickCount() + g_timers[i].interval_ms;
            g_timers[i].proc = lpTimerFunc;
            return g_timers[i].id;
        }
    }
    return 0;
}

BOOL KillTimer(HWND hWnd, UINT nIDEvent) {
    for (int i = 0; i < WYN_MAX_TIMERS; ++i) {
        if (g_timers[i].active && g_timers[i].hwnd == hWnd && g_timers[i].id == nIDEvent) {
            g_timers[i].active = 0;
            return TRUE;
        }
    }
    return FALSE;
}

static void pump_timers(void) {
    DWORD now = GetTickCount();
    for (int i = 0; i < WYN_MAX_TIMERS; ++i) {
        if (!g_timers[i].active) continue;
        if ((int32_t)(now - g_timers[i].next_fire) >= 0) {
            g_timers[i].next_fire = now + g_timers[i].interval_ms;
            if (g_timers[i].proc) {
                g_timers[i].proc(g_timers[i].hwnd, WM_TIMER, g_timers[i].id, now);
            } else {
                queue_push(g_timers[i].hwnd, WM_TIMER, g_timers[i].id, 0);
            }
        }
    }
    if (g_caret.hwnd && g_caret.show_count > 0) {
        DWORD blink = GetCaretBlinkTime();
        if ((int32_t)(now - g_caret.last_toggle) >= (int32_t)blink) {
            g_caret.last_toggle = now;
            g_caret.blink_on = !g_caret.blink_on;
            wyn_caret_request_redraw();
        }
    }
}

/* ---- Event translation ---- */
static void dispatch_dialog_event(WynWindow *dlg, const WynBackendEvent *ev);

static void translate_backend_event(const WynBackendEvent *ev) {
    if (ev->modeless_slot >= 0 && ev->modeless_slot < 8) {
        WynWindow *md = g_modeless_dlgs[ev->modeless_slot];
        if (md && !md->dlg_done) {
            dispatch_dialog_event(md, ev);
        }
        return;
    }
    if (!g_top_window) {
        if (ev->type == WYN_BE_QUIT) PostQuitMessage(0);
        return;
    }
    WynWindow *top = g_top_window;

    if (ev->type == WYN_BE_QUIT) {
        SendMessage(top->hwnd, WM_CLOSE, 0, 0);
        return;
    }
    if (ev->type == WYN_BE_EXPOSE) {
        top->needs_paint = 1;
        return;
    }
    if (ev->type == WYN_BE_RESIZE && !ev->is_dialog) {
        int nw = ev->width > 0 ? ev->width : 1;
        int nh = ev->height > 0 ? ev->height : 1;
        if (nw != top->w || nh != top->h) {
            top->w = nw;
            top->h = nh;
            update_client_metrics(top);
            ensure_top_fb(top);
            SendMessage(top->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(top->client_w, top->client_h));
            if (top->visible) paint_top_window(top);
        }
        return;
    }
    if (ev->type == WYN_BE_FOCUS_IN) {
        queue_push(top->hwnd, WM_ACTIVATE, 1, 0);
        return;
    }
    if (ev->type == WYN_BE_FOCUS_OUT) {
        queue_push(top->hwnd, WM_ACTIVATE, 0, 0);
        return;
    }
    if (ev->type == WYN_BE_KEY_DOWN) {
        if (ev->vk == VK_ESCAPE && g_active_menu_idx >= 0) {
            g_active_menu_idx = -1;
            g_menu_hover_idx = -1;
            SendMessage(top->hwnd, WM_EXITMENULOOP, 0, 0);
            wyn_present_top_window(top);
            return;
        }
        if (g_active_menu_idx < 0 && g_focus_hwnd && !(ev->mods & MK_CONTROL)) {
            WynWindow *fw = wyn_get_window(g_focus_hwnd);
            if (fw && fw->visible && fw->wndclass) {
                if (strcasecmp(fw->wndclass->name, "edit") == 0) {
                    SendMessage(fw->hwnd, WM_KEYDOWN, (WPARAM)ev->vk, (LPARAM)ev->mods);
                } else {
                    queue_push(fw->hwnd, WM_KEYDOWN, (WPARAM)ev->vk, (LPARAM)ev->mods);
                }
                return;
            }
        }
        queue_push(top->hwnd, WM_KEYDOWN, (WPARAM)ev->vk, (LPARAM)ev->mods);
        return;
    }
    if (ev->type == WYN_BE_TEXT) {
        if (g_active_menu_idx < 0 && g_focus_hwnd) {
            WynWindow *fw = wyn_get_window(g_focus_hwnd);
            if (fw && fw->visible && fw->wndclass) {
                if (strcasecmp(fw->wndclass->name, "edit") == 0) {
                    for (const char *p = ev->text; *p; ++p) {
                        SendMessage(fw->hwnd, WM_CHAR, (WPARAM)(unsigned char)*p, 0);
                    }
                } else {
                    for (const char *p = ev->text; *p; ++p) {
                        queue_push(fw->hwnd, WM_CHAR, (WPARAM)(unsigned char)*p, 0);
                    }
                }
                return;
            }
        }
        for (const char *p = ev->text; *p; ++p) {
            queue_push(top->hwnd, WM_CHAR, (WPARAM)(unsigned char)*p, 0);
        }
        return;
    }

    int mx = ev->x;
    int my = ev->y;
    int cx = mx - top->client_x;
    int cy = my - top->client_y;
    if (ev->type == WYN_BE_MOUSE_MOVE || ev->type == WYN_BE_MOUSE_DOWN || ev->type == WYN_BE_MOUSE_UP) {
        g_cursor_sx = top->x + top->client_x + cx;
        g_cursor_sy = top->y + top->client_y + cy;
    }
    WORD mods = (WORD)ev->mods;

    if (ev->type == WYN_BE_MOUSE_DOWN && ev->button == 1 && top->hmenu && g_capture_hwnd == 0) {
        int bar_hit = wyn_menu_hit_bar(top, mx, my);
        if (bar_hit >= 0) {
            if (g_active_menu_idx == bar_hit) {
                g_active_menu_idx = -1;
                SendMessage(top->hwnd, WM_EXITMENULOOP, 0, 0);
            } else {
                if (g_active_menu_idx < 0) SendMessage(top->hwnd, WM_ENTERMENULOOP, 0, 0);
                g_active_menu_idx = bar_hit;
                g_menu_hover_idx = -1;
                WynMenuNode *top_node = get_menu_node_at(wyn_get_menu_obj(top->hmenu), bar_hit);
                if (top_node && top_node->submenu) {
                    SendMessage(top->hwnd, WM_INITMENUPOPUP, (WPARAM)top_node->submenu, MAKELONG(bar_hit, 0));
                }
            }
            paint_top_window(top);
            return;
        }
        if (g_active_menu_idx >= 0) {
            UINT cmd = 0;
            int grayed = 0;
            int phit = hit_popup_item(top, mx, my, &cmd, &grayed);
            g_active_menu_idx = -1;
            g_menu_hover_idx = -1;
            SendMessage(top->hwnd, WM_EXITMENULOOP, 0, 0);
            paint_top_window(top);
            if (phit >= 0 && !grayed && cmd != 0) {
                queue_push(top->hwnd, WM_COMMAND, (WPARAM)cmd, 0);
            }
            return;
        }
    }

    if (ev->type == WYN_BE_MOUSE_MOVE && g_active_menu_idx >= 0) {
        int bar_hit = wyn_menu_hit_bar(top, mx, my);
        if (bar_hit >= 0 && bar_hit != g_active_menu_idx) {
            g_active_menu_idx = bar_hit;
            g_menu_hover_idx = -1;
            WynMenuNode *top_node = get_menu_node_at(wyn_get_menu_obj(top->hmenu), bar_hit);
            if (top_node && top_node->submenu) {
                SendMessage(top->hwnd, WM_INITMENUPOPUP, (WPARAM)top_node->submenu, MAKELONG(bar_hit, 0));
            }
            wyn_present_top_window(top);
            return;
        }
        int phit = hit_popup_item(top, mx, my, NULL, NULL);
        if (phit != g_menu_hover_idx) {
            g_menu_hover_idx = phit;
            wyn_present_top_window(top);
        }
        return;
    }

    if (g_sb_drag_hwnd && (ev->type == WYN_BE_MOUSE_MOVE || ev->type == WYN_BE_MOUSE_UP)) {
        WynWindow *mc = wyn_get_window(g_sb_drag_hwnd);
        int is_lb = mc && mc->wndclass && strcasecmp(mc->wndclass->name, "listbox") == 0;
        if (ev->type == WYN_BE_MOUSE_UP || !mc) {
            if (mc && !is_lb) {
                int cur = (g_sb_drag_bar == SB_VERT) ? mc->sb_vpos : mc->sb_hpos;
                UINT smsg = (g_sb_drag_bar == SB_VERT) ? WM_VSCROLL : WM_HSCROLL;
                SendMessage(mc->hwnd, smsg, SB_THUMBPOSITION, MAKELONG((WORD)(short)cur, 0));
            }
            g_sb_drag_hwnd = 0;
            g_sb_drag_bar = -1;
            wyn_present_top_window(top);
            return;
        }
        int delta = (g_sb_drag_bar == SB_VERT) ? (cy - g_sb_drag_start_px) : (cx - g_sb_drag_start_px);
        int range = g_sb_drag_max - g_sb_drag_min;
        int new_pos = g_sb_drag_start_pos + ((g_sb_drag_travel > 0) ? (delta * range) / g_sb_drag_travel : 0);
        if (new_pos < g_sb_drag_min) new_pos = g_sb_drag_min;
        if (new_pos > g_sb_drag_max) new_pos = g_sb_drag_max;
        if (is_lb) {
            if (g_sb_drag_bar == SB_HORZ) {
                if (new_pos != mc->lb_hpos) {
                    mc->lb_hpos = new_pos;
                    wyn_present_top_window(top);
                }
            } else if (new_pos != mc->lb_top) {
                mc->lb_top = new_pos;
                wyn_present_top_window(top);
            }
            return;
        }
        int cur = (g_sb_drag_bar == SB_VERT) ? mc->sb_vpos : mc->sb_hpos;
        if (new_pos != cur) {
            UINT smsg = (g_sb_drag_bar == SB_VERT) ? WM_VSCROLL : WM_HSCROLL;
            SendMessage(mc->hwnd, smsg, SB_THUMBTRACK, MAKELONG((WORD)(short)new_pos, 0));
            wyn_present_top_window(top);
        }
        return;
    }

    if (g_mdi_drag_hwnd && (ev->type == WYN_BE_MOUSE_MOVE || ev->type == WYN_BE_MOUSE_UP)) {
        WynWindow *mc = wyn_get_window(g_mdi_drag_hwnd);
        WynWindow *cl = wyn_get_window(g_mdi_drag_client);
        if (ev->type == WYN_BE_MOUSE_UP || !mc || !cl) {
            if (mc && (g_mdi_drag_mode & ~1)) {
                mdi_update_client_rect(mc);
                SendMessage(mc->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(mc->client_w, mc->client_h));
            }
            g_mdi_drag_hwnd = 0;
            g_mdi_drag_client = 0;
            g_mdi_drag_mode = 0;
            wyn_be_set_cursor(0);
            wyn_present_top_window(top);
            return;
        }
        int dx = cx - g_mdi_drag_sx;
        int dy = cy - g_mdi_drag_sy;
        if (g_mdi_drag_mode == 1) {
            int nx = g_mdi_drag_ox + dx;
            int ny = g_mdi_drag_oy + dy;
            if (nx < 0) nx = 0;
            if (ny < 0) ny = 0;
            if (nx > cl->w - 40) nx = cl->w - 40;
            if (ny > cl->h - 24) ny = cl->h - 24;
            mc->x = nx;
            mc->y = ny;
        } else {
            int nx = g_mdi_drag_ox, ny = g_mdi_drag_oy;
            int nw = g_mdi_drag_ow, nh = g_mdi_drag_oh;
            if (g_mdi_drag_mode & 2) nw = g_mdi_drag_ow + dx;
            if (g_mdi_drag_mode & 4) nh = g_mdi_drag_oh + dy;
            if (g_mdi_drag_mode & 8) { nx = g_mdi_drag_ox + dx; nw = g_mdi_drag_ow - dx; }
            if (g_mdi_drag_mode & 16) { ny = g_mdi_drag_oy + dy; nh = g_mdi_drag_oh - dy; }
            if (nw < 140) { if (g_mdi_drag_mode & 8) nx -= (140 - nw); nw = 140; }
            if (nh < 80)  { if (g_mdi_drag_mode & 16) ny -= (80 - nh); nh = 80; }
            mc->x = nx; mc->y = ny; mc->w = nw; mc->h = nh;
            mdi_update_client_rect(mc);
            SendMessage(mc->hwnd, WM_SIZE, SIZENORMAL, MAKELONG(mc->client_w, mc->client_h));
        }
        wyn_present_top_window(top);
        return;
    }

    if (ev->type == WYN_BE_MOUSE_MOVE && !g_mdi_drag_hwnd) {
        int cmode = 0;
        if (g_active_menu_idx < 0 && g_capture_hwnd == 0 && top->first_child) {
            for (WynWindow *c = top->first_child; c; c = c->next_sibling) {
                if (!c->visible || !c->wndclass) continue;
                if (strcasecmp(c->wndclass->name, "mdiclient") != 0) continue;
                if (cx < c->x || cx >= c->x + c->w || cy < c->y || cy >= c->y + c->h) continue;
                WynWindow *hit = NULL;
                for (WynWindow *mc = c->first_child; mc; mc = mc->next_sibling) {
                    if (!mc->visible) continue;
                    int lx = cx - c->x - mc->x;
                    int ly = cy - c->y - mc->y;
                    if (mc->style & WS_MINIMIZE) {
                        if (lx >= 0 && lx < 84 && ly >= 0 && ly < 52) hit = mc;
                    } else {
                        if (lx >= 0 && lx < mc->w && ly >= 0 && ly < mc->h) hit = mc;
                    }
                }
                if (hit) {
                    int lx = cx - c->x - hit->x;
                    int ly = cy - c->y - hit->y;
                    cmode = mdi_rmode_to_cursor(mdi_hit_resize_mode(hit, lx, ly));
                }
                break;
            }
        }
        wyn_be_set_cursor(cmode);
    }

    if ((ev->type == WYN_BE_MOUSE_DOWN || ev->type == WYN_BE_MOUSE_DBLCLK) && top->first_child && g_active_menu_idx < 0 && g_capture_hwnd == 0) {
        for (WynWindow *c = top->first_child; c; c = c->next_sibling) {
            if (!c->visible) continue;
            const char *cname = c->wndclass ? c->wndclass->name : "";
            int hit_h = (strcasecmp(cname, "combobox") == 0 && c->h > 22) ? 20 : c->h;
            if (cx >= c->x && cx < c->x + c->w && cy >= c->y && cy < c->y + hit_h) {
                if (ev->button != 1) {
                    if (strcasecmp(cname, "mdiclient") != 0 && strcasecmp(cname, "button") != 0 &&
                        strcasecmp(cname, "edit") != 0 && strcasecmp(cname, "static") != 0 &&
                        strcasecmp(cname, "listbox") != 0 && strcasecmp(cname, "combobox") != 0 &&
                        strcasecmp(cname, "scrollbar") != 0 && c->wndclass && c->wndclass->proc) {
                        UINT rmsg = (ev->button == 3)
                                  ? ((ev->type == WYN_BE_MOUSE_DBLCLK) ? WM_RBUTTONDBLCLK : WM_RBUTTONDOWN)
                                  : WM_MBUTTONDOWN;
                        WORD rmod = mods | ((ev->button == 3) ? MK_RBUTTON : MK_MBUTTON);
                        queue_push(c->hwnd, rmsg, rmod, MAKELONG(cx - c->x, cy - c->y));
                        return;
                    }
                    continue;
                }
                if (strcasecmp(cname, "button") == 0) {
                    DWORD bs = c->style & 0x0FL;
                    if (bs == BS_AUTOCHECKBOX) c->checked = !c->checked;
                    SendMessage(top->hwnd, WM_COMMAND, (WPARAM)c->ctrl_id, MAKELONG(c->hwnd, BN_CLICKED));
                    wyn_present_top_window(top);
                    return;
                }
                if (strcasecmp(cname, "mdiclient") == 0) {
                    /* Hit-test from topmost (tail) child backward. */
                    WynWindow *hit = NULL;
                    for (WynWindow *mc = c->first_child; mc; mc = mc->next_sibling) {
                        if (!mc->visible) continue;
                        int lx = cx - c->x - mc->x;
                        int ly = cy - c->y - mc->y;
                        if (mc->style & WS_MINIMIZE) {
                            if (lx >= 0 && lx < 84 && ly >= 0 && ly < 52) hit = mc;
                        } else {
                            if (lx >= 0 && lx < mc->w && ly >= 0 && ly < mc->h) hit = mc;
                        }
                    }
                    if (!hit) return;
                    int lx = cx - c->x - hit->x;
                    int ly = cy - c->y - hit->y;
                    if (hit->style & WS_MINIMIZE) {
                        mdi_raise_child(c, hit);
                        if (ev->type == WYN_BE_MOUSE_DBLCLK) {
                            mdi_restore_child(c, hit);
                        } else {
                            g_mdi_drag_hwnd = hit->hwnd;
                            g_mdi_drag_client = c->hwnd;
                            g_mdi_drag_mode = 1;
                            g_mdi_drag_sx = cx; g_mdi_drag_sy = cy;
                            g_mdi_drag_ox = hit->x; g_mdi_drag_oy = hit->y;
                        }
                        wyn_present_top_window(top);
                        return;
                    }
                    mdi_raise_child(c, hit);
                    if (hit->w > 64 && ly >= 5 && ly < 21 && ev->type == WYN_BE_MOUSE_DOWN) {
                        if (lx >= hit->w - 38 && lx < hit->w - 22) {
                            mdi_minimize_child(c, hit);
                            wyn_present_top_window(top);
                            return;
                        }
                        if (lx >= hit->w - 21 && lx < hit->w - 5) {
                            mdi_toggle_maximize(c, hit);
                            wyn_present_top_window(top);
                            return;
                        }
                    }
                    /* Resize borders (6px zone) when not maximized. */
                    if (!(hit->style & WS_MAXIMIZE) && ev->type == WYN_BE_MOUSE_DOWN) {
                        int rmode = mdi_hit_resize_mode(hit, lx, ly);
                        if (rmode) {
                            g_mdi_drag_hwnd = hit->hwnd;
                            g_mdi_drag_client = c->hwnd;
                            g_mdi_drag_mode = rmode;
                            g_mdi_drag_sx = cx; g_mdi_drag_sy = cy;
                            g_mdi_drag_ox = hit->x; g_mdi_drag_oy = hit->y;
                            g_mdi_drag_ow = hit->w; g_mdi_drag_oh = hit->h;
                            wyn_be_set_cursor(mdi_rmode_to_cursor(rmode));
                            wyn_present_top_window(top);
                            return;
                        }
                    }
                    /* Caption bar: double-click toggles max, drag moves. */
                    if (ly >= 4 && ly < 23) {
                        if (ev->type == WYN_BE_MOUSE_DBLCLK) {
                            mdi_toggle_maximize(c, hit);
                        } else if (!(hit->style & WS_MAXIMIZE)) {
                            g_mdi_drag_hwnd = hit->hwnd;
                            g_mdi_drag_client = c->hwnd;
                            g_mdi_drag_mode = 1;
                            g_mdi_drag_sx = cx; g_mdi_drag_sy = cy;
                            g_mdi_drag_ox = hit->x; g_mdi_drag_oy = hit->y;
                        }
                        wyn_present_top_window(top);
                        return;
                    }
                    /* Scrollbar hit-test (classic Win3.1 16px vertical/horizontal bars). */
                    if ((ev->type == WYN_BE_MOUSE_DOWN || ev->type == WYN_BE_MOUSE_DBLCLK) &&
                        (mdi_has_vscroll(hit) || mdi_has_hscroll(hit))) {
                        int is_dbl = (ev->type == WYN_BE_MOUSE_DBLCLK);
                        MdiSbGeom sg;
                        if (mdi_sb_geom(hit, SB_VERT, &sg) &&
                            lx >= sg.bx && lx < sg.bx + sg.bw &&
                            ly >= sg.by && ly < sg.by + sg.bh) {
                            if (ly < sg.by + 16) {
                                SendMessage(hit->hwnd, WM_VSCROLL, SB_LINEUP, 0);
                            } else if (ly >= sg.by + sg.bh - 16) {
                                SendMessage(hit->hwnd, WM_VSCROLL, SB_LINEDOWN, 0);
                            } else if (!is_dbl && sg.thumb_len > 0 && ly >= sg.thumb_start && ly < sg.thumb_start + sg.thumb_len) {
                                g_sb_drag_hwnd = hit->hwnd;
                                g_sb_drag_bar = SB_VERT;
                                g_sb_drag_start_px = cy;
                                g_sb_drag_start_pos = hit->sb_vpos;
                                g_sb_drag_travel = sg.travel;
                                g_sb_drag_min = hit->sb_vmin;
                                g_sb_drag_max = hit->sb_vmax;
                            } else if (ly < sg.thumb_start) {
                                SendMessage(hit->hwnd, WM_VSCROLL, SB_PAGEUP, 0);
                            } else if (ly >= sg.thumb_start + sg.thumb_len) {
                                SendMessage(hit->hwnd, WM_VSCROLL, SB_PAGEDOWN, 0);
                            }
                            wyn_present_top_window(top);
                            return;
                        }
                        if (mdi_sb_geom(hit, SB_HORZ, &sg) &&
                            lx >= sg.bx && lx < sg.bx + sg.bw &&
                            ly >= sg.by && ly < sg.by + sg.bh) {
                            if (lx < sg.bx + 16) {
                                SendMessage(hit->hwnd, WM_HSCROLL, SB_LINEUP, 0);
                            } else if (lx >= sg.bx + sg.bw - 16) {
                                SendMessage(hit->hwnd, WM_HSCROLL, SB_LINEDOWN, 0);
                            } else if (!is_dbl && sg.thumb_len > 0 && lx >= sg.thumb_start && lx < sg.thumb_start + sg.thumb_len) {
                                g_sb_drag_hwnd = hit->hwnd;
                                g_sb_drag_bar = SB_HORZ;
                                g_sb_drag_start_px = cx;
                                g_sb_drag_start_pos = hit->sb_hpos;
                                g_sb_drag_travel = sg.travel;
                                g_sb_drag_min = hit->sb_hmin;
                                g_sb_drag_max = hit->sb_hmax;
                            } else if (lx < sg.thumb_start) {
                                SendMessage(hit->hwnd, WM_HSCROLL, SB_PAGEUP, 0);
                            } else if (lx >= sg.thumb_start + sg.thumb_len) {
                                SendMessage(hit->hwnd, WM_HSCROLL, SB_PAGEDOWN, 0);
                            }
                            wyn_present_top_window(top);
                            return;
                        }
                    }
                    /* Client area click / double-click: hit-test nested children first (e.g. winfile panes). */
                    int mcx = lx - hit->client_x;
                    int mcy = ly - hit->client_y;
                    if (mcx >= 0 && mcx < hit->client_w && mcy >= 0 && mcy < hit->client_h) {
                        UINT msg = (ev->type == WYN_BE_MOUSE_DBLCLK) ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN;
                        WynWindow *target = hit;
                        int tx = mcx, ty = mcy;
                        /* Walk down visible child windows so clicks reach listboxes/panes, not WFS_Tree splitter. */
                        for (int depth = 0; depth < 8; ++depth) {
                            WynWindow *sub = NULL;
                            int sx = 0, sy = 0;
                            for (WynWindow *ch = target->first_child; ch; ch = ch->next_sibling) {
                                if (!ch->visible) continue;
                                int rx = tx - ch->x;
                                int ry = ty - ch->y;
                                if (rx >= 0 && rx < ch->w && ry >= 0 && ry < ch->h) {
                                    sub = ch;
                                    sx = rx;
                                    sy = ry;
                                }
                            }
                            if (!sub) break;
                            target = sub;
                            tx = sx - sub->client_x;
                            ty = sy - sub->client_y;
                        }
                        const char *tcls = target->wndclass ? target->wndclass->name : "";
                        if (strcasecmp(tcls, "listbox") == 0) {
                            if (handle_listbox_sb_hit(target, tx, ty, cx, cy, ev->type == WYN_BE_MOUSE_DBLCLK)) {
                                wyn_present_top_window(top);
                                return;
                            }
                            SetFocus(target->hwnd);
                            int row = lb_hit_row(target, tx, ty);
                            if (row >= 0) {
                                target->lb_sel = row;
                                UINT notif = (ev->type == WYN_BE_MOUSE_DBLCLK) ? LBN_DBLCLK : LBN_SELCHANGE;
                                if (target->parent) {
                                    SendMessage(target->parent, WM_COMMAND, (WPARAM)target->ctrl_id,
                                                MAKELONG(target->hwnd, notif));
                                }
                            }
                        } else if (strcasecmp(tcls, "edit") == 0) {
                            g_focus_hwnd = target->hwnd;
                        } else if (strcasecmp(tcls, "scrollbar") == 0) {
                            if ((ev->type == WYN_BE_MOUSE_DOWN || ev->type == WYN_BE_MOUSE_DBLCLK) && target->parent) {
                                int is_vert = (target->style & SBS_VERT) != 0;
                                UINT sm = is_vert ? WM_VSCROLL : WM_HSCROLL;
                                int coord = is_vert ? ty : tx;
                                int span = is_vert ? target->h : target->w;
                                int pos = is_vert ? target->sb_vpos : target->sb_hpos;
                                UINT code = (coord < span / 2) ? SB_LINEUP : SB_LINEDOWN;
                                if (span > 48) {
                                    if (coord < 16) code = SB_LINEUP;
                                    else if (coord >= span - 16) code = SB_LINEDOWN;
                                    else code = (coord < span / 2) ? SB_PAGEUP : SB_PAGEDOWN;
                                }
                                SendMessage(target->parent, sm, code, MAKELONG((WORD)pos, target->hwnd));
                                SendMessage(target->parent, sm, SB_ENDSCROLL, MAKELONG((WORD)pos, target->hwnd));
                            }
                        } else if (strcasecmp(tcls, "button") == 0) {
                            DWORD bs = target->style & 0x0FL;
                            if (bs == BS_AUTOCHECKBOX) target->checked = !target->checked;
                            if (target->parent) {
                                SendMessage(target->parent, WM_COMMAND, (WPARAM)target->ctrl_id,
                                            MAKELONG(target->hwnd, BN_CLICKED));
                            }
                        } else {
                            SendMessage(target->hwnd, msg, MK_LBUTTON, MAKELONG(tx, ty));
                        }
                    }
                    wyn_present_top_window(top);
                    return;
                }
                if (strcasecmp(cname, "edit") == 0) {
                    g_focus_hwnd = c->hwnd;
                    wyn_present_top_window(top);
                    return;
                }
                if (strcasecmp(cname, "scrollbar") == 0) {
                    if ((ev->type == WYN_BE_MOUSE_DOWN || ev->type == WYN_BE_MOUSE_DBLCLK) && c->parent) {
                        int is_vert = (c->style & SBS_VERT) != 0;
                        UINT sm = is_vert ? WM_VSCROLL : WM_HSCROLL;
                        int coord = is_vert ? (cy - c->y) : (cx - c->x);
                        int span = is_vert ? c->h : c->w;
                        int pos = is_vert ? c->sb_vpos : c->sb_hpos;
                        UINT code = (coord < span / 2) ? SB_LINEUP : SB_LINEDOWN;
                        if (span > 48) {
                            if (coord < 16) code = SB_LINEUP;
                            else if (coord >= span - 16) code = SB_LINEDOWN;
                            else code = (coord < span / 2) ? SB_PAGEUP : SB_PAGEDOWN;
                        }
                        SendMessage(c->parent, sm, code, MAKELONG((WORD)pos, c->hwnd));
                        SendMessage(c->parent, sm, SB_ENDSCROLL, MAKELONG((WORD)pos, c->hwnd));
                        wyn_present_top_window(top);
                    }
                    return;
                }
                if (strcasecmp(cname, "combobox") == 0) {
                    if (c->lb_count > 0 && ev->type == WYN_BE_MOUSE_DOWN) {
                        c->lb_sel = (c->lb_sel + 1) % c->lb_count;
                        if (c->lb_items[c->lb_sel].text) {
                            snprintf(c->text, sizeof(c->text), "%s", c->lb_items[c->lb_sel].text);
                        }
                        SendMessage(top->hwnd, WM_COMMAND, (WPARAM)c->ctrl_id, MAKELONG(c->hwnd, CBN_SELCHANGE));
                        wyn_present_top_window(top);
                    }
                    return;
                }
                if (strcasecmp(cname, "listbox") == 0) {
                    if (handle_listbox_sb_hit(c, cx - c->x, cy - c->y, cx, cy, ev->type == WYN_BE_MOUSE_DBLCLK)) {
                        wyn_present_top_window(top);
                        return;
                    }
                    SetFocus(c->hwnd);
                    int row = lb_hit_row(c, cx - c->x, cy - c->y);
                    if (row >= 0) {
                        c->lb_sel = row;
                        UINT notif = (ev->type == WYN_BE_MOUSE_DBLCLK) ? LBN_DBLCLK : LBN_SELCHANGE;
                        SendMessage(top->hwnd, WM_COMMAND, (WPARAM)c->ctrl_id, MAKELONG(c->hwnd, notif));
                        wyn_present_top_window(top);
                        return;
                    }
                }
                if (strcasecmp(cname, "static") != 0 && c->wndclass && c->wndclass->proc) {
                    UINT msg = (ev->type == WYN_BE_MOUSE_DBLCLK) ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN;
                    queue_push(c->hwnd, msg, mods | MK_LBUTTON, MAKELONG(cx - c->x, cy - c->y));
                    return;
                }
            }
        }
    }

    HWND mouse_dst = g_capture_hwnd ? g_capture_hwnd : top->hwnd;
    if (!g_capture_hwnd && top->first_child && g_active_menu_idx < 0 && !g_mdi_drag_hwnd &&
        (ev->type == WYN_BE_MOUSE_MOVE || ev->type == WYN_BE_MOUSE_UP)) {
        for (WynWindow *c = top->first_child; c; c = c->next_sibling) {
            if (!c->visible || !c->wndclass || !c->wndclass->proc) continue;
            const char *cname = c->wndclass->name;
            if (strcasecmp(cname, "mdiclient") == 0 || strcasecmp(cname, "button") == 0 ||
                strcasecmp(cname, "edit") == 0 || strcasecmp(cname, "static") == 0 ||
                strcasecmp(cname, "listbox") == 0 || strcasecmp(cname, "combobox") == 0 ||
                strcasecmp(cname, "scrollbar") == 0) continue;
            if (cx >= c->x && cx < c->x + c->w && cy >= c->y && cy < c->y + c->h) {
                mouse_dst = c->hwnd;
                break;
            }
        }
    }
    int mox = cx, moy = cy;
    if (mouse_dst != top->hwnd) {
        WynWindow *mw = wyn_get_window(mouse_dst);
        if (mw) {
            int tx = 0, ty = 0, dx = 0, dy = 0;
            win_screen_origin(top, &tx, &ty);
            win_screen_origin(mw, &dx, &dy);
            mox = (tx + top->client_x + cx) - (dx + mw->client_x);
            moy = (ty + top->client_y + cy) - (dy + mw->client_y);
        }
    }
    if (ev->type == WYN_BE_MOUSE_DOWN || ev->type == WYN_BE_MOUSE_DBLCLK) {
        UINT msg = (ev->type == WYN_BE_MOUSE_DBLCLK) ? WM_LBUTTONDBLCLK
                 : (ev->button == 3) ? WM_RBUTTONDOWN
                 : (ev->button == 2) ? WM_MBUTTONDOWN : WM_LBUTTONDOWN;
        if (ev->button == 1) mods |= MK_LBUTTON;
        if (ev->button == 3) mods |= MK_RBUTTON;
        if (ev->button == 2) mods |= MK_MBUTTON;
        queue_push(mouse_dst, msg, mods, MAKELONG(mox, moy));
    } else if (ev->type == WYN_BE_MOUSE_UP) {
        UINT msg = (ev->button == 3) ? WM_RBUTTONUP
                 : (ev->button == 2) ? WM_MBUTTONUP : WM_LBUTTONUP;
        queue_push(mouse_dst, msg, mods, MAKELONG(mox, moy));
    } else if (ev->type == WYN_BE_MOUSE_MOVE) {
        queue_push(mouse_dst, WM_MOUSEMOVE, mods, MAKELONG(mox, moy));
    }
}

BOOL PeekMessage(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg) {
    (void)hWnd; (void)wMsgFilterMin; (void)wMsgFilterMax;
    if (!lpMsg) return FALSE;
    WynBackendEvent ev;
    while (wyn_be_poll_event(&ev)) {
        translate_backend_event(&ev);
    }
    pump_timers();
    maybe_reload_sys_colors();
    if (queue_pop(lpMsg, (wRemoveMsg & PM_REMOVE) != 0)) {
        return TRUE;
    }
    if (g_top_window && !g_modal_dialog && !g_in_paint) {
        if (g_top_window->needs_paint) {
            paint_top_window(g_top_window);
        } else if (wyn_gdi_consume_fb_dirty()) {
            wyn_present_top_window(g_top_window);
        }
    }
    return FALSE;
}

BOOL GetMessage(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax) {
    (void)hWnd; (void)wMsgFilterMin; (void)wMsgFilterMax;
    if (!lpMsg) return FALSE;
    while (!g_quit_posted) {
        if (PeekMessage(lpMsg, 0, 0, 0, PM_REMOVE)) {
            if (lpMsg->message == WM_QUIT) return FALSE;
            return TRUE;
        }
        if (g_top_window && !g_modal_dialog && !g_in_paint) {
            if (g_top_window->needs_paint) {
                paint_top_window(g_top_window);
            } else if (wyn_gdi_consume_fb_dirty()) {
                wyn_present_top_window(g_top_window);
            }
        }
        WynBackendEvent ev;
        if (wyn_be_wait_event(&ev, 16)) {
            translate_backend_event(&ev);
        }
    }
    lpMsg->message = WM_QUIT;
    lpMsg->wParam = (WPARAM)g_quit_code;
    return FALSE;
}

BOOL TranslateMessage(const MSG *lpMsg) {
    (void)lpMsg;
    return FALSE;
}

LRESULT DispatchMessage(const MSG *lpMsg) {
    if (!lpMsg) return 0;
    LRESULT res = SendMessage(lpMsg->hwnd, lpMsg->message, lpMsg->wParam, lpMsg->lParam);
    if (g_top_window && g_top_window->visible && !g_modal_dialog) {
        if (g_top_window->needs_paint) {
            paint_top_window(g_top_window);
        } else if (lpMsg->message == WM_MOUSEMOVE && g_capture_hwnd != 0) {
            wyn_present_top_window(g_top_window);
        }
    }
    return res;
}

LRESULT SendMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    if (hWnd == 0xFFFFU /* HWND_BROADCAST */) {
        if (Msg == WM_WININICHANGE) {
            const char *sec = lParam ? (const char *)(uintptr_t)lParam : "";
            if (strcasecmp(sec, "Desktop") == 0 && wyn_ipc_available()) {
                char rep[32];
                wyn_ipc_send_cmd("DESKTOP", rep, sizeof(rep));
            } else if (strcasecmp(sec, "colors") == 0) {
                load_sys_colors_from_ini();
                if (wyn_ipc_available()) {
                    char rep[32];
                    wyn_ipc_send_cmd("COLORS", rep, sizeof(rep));
                }
            }
        }
        if (g_top_window && g_top_window->visible) {
            SendMessage(g_top_window->hwnd, Msg, wParam, lParam);
        }
        return 1;
    }
    WynWindow *win = wyn_get_window(hWnd);
    if (!win) return 0;
    if (win->is_dialog && win->dlg_proc) {
        return win->dlg_proc(hWnd, Msg, wParam, lParam);
    }
    WNDPROC p = win->proc_override ? win->proc_override : (win->wndclass ? win->wndclass->proc : NULL);
    if (!p) return 0;
    return p(hWnd, Msg, wParam, lParam);
}

BOOL PostMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    if (wyn_remote_is_hwnd(hWnd)) {
        if (Msg == WM_CLOSE) wyn_remote_close(hWnd);
        return TRUE;
    }
    queue_push(hWnd, Msg, wParam, lParam);
    return TRUE;
}

void PostQuitMessage(int nExitCode) {
    g_quit_posted = 1;
    g_quit_code = nExitCode;
    queue_push(0, WM_QUIT, (WPARAM)nExitCode, 0);
}

LRESULT DefWindowProc(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    if (Msg == WM_NCCALCSIZE && lParam != 0) {
        WynWindow *w = wyn_get_window(hWnd);
        if (w) {
            WynWindow *par = w->parent ? wyn_get_window(w->parent) : NULL;
            if (par && par->wndclass && strcasecmp(par->wndclass->name, "mdiclient") == 0) {
                LPRECT prc = (LPRECT)(uintptr_t)lParam;
                prc->left += 4;
                prc->top += 23;
                prc->right -= 4;
                prc->bottom -= 4;
                if (w->style & WS_VSCROLL) prc->right -= 16;
                if (w->style & WS_HSCROLL) prc->bottom -= 16;
                if (prc->right < prc->left) prc->right = prc->left;
                if (prc->bottom < prc->top) prc->bottom = prc->top;
            }
        }
        return 0;
    }
    if (Msg == WM_SYSCOMMAND) {
        if ((wParam & 0xFFF0) == SC_CLOSE) {
            DestroyWindow(hWnd);
            PostQuitMessage(0);
        }
        return 0;
    }
    if (Msg == WM_CLOSE) {
        DestroyWindow(hWnd);
        PostQuitMessage(0);
        return 0;
    }
    if (Msg == WM_PAINT) {
        PAINTSTRUCT ps;
        BeginPaint(hWnd, &ps);
        EndPaint(hWnd, &ps);
        return 0;
    }
    (void)lParam;
    return 0;
}

LRESULT DefDlgProc(HWND hDlg, UINT Msg, WPARAM wParam, LPARAM lParam) {
    (void)hDlg; (void)Msg; (void)wParam; (void)lParam;
    return 0;
}

LRESULT CallWindowProc(FARPROC lpPrevWndFunc, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam) {
    if (!lpPrevWndFunc) return 0;
    return ((WNDPROC)(void *)lpPrevWndFunc)(hWnd, Msg, wParam, lParam);
}

WNDPROC WynSetWindowProc(HWND hWnd, WNDPROC lpNewProc) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return NULL;
    WNDPROC old = w->proc_override ? w->proc_override : (w->wndclass ? w->wndclass->proc : NULL);
    w->proc_override = lpNewProc;
    return old;
}

HDC GetWindowDC(HWND hWnd) {
    return GetDC(hWnd);
}

BOOL GetUpdateRect(HWND hWnd, LPRECT lpRect, BOOL bErase) {
    (void)bErase;
    WynWindow *w = wyn_get_window(hWnd);
    if (!w || !w->needs_paint) return FALSE;
    if (lpRect) SetRect(lpRect, 0, 0, w->client_w, w->client_h);
    return TRUE;
}

int GetDlgCtrlID(HWND hWnd) {
    WynWindow *w = wyn_get_window(hWnd);
    return w ? w->ctrl_id : 0;
}

HWND GetNextDlgTabItem(HWND hDlg, HWND hCtl, BOOL bPrevious) {
    WynWindow *d = wyn_get_window(hDlg);
    if (!d || !d->first_child) return 0;
    WynWindow *cur = wyn_get_window(hCtl);
    if (!bPrevious) {
        for (WynWindow *c = cur ? cur->next_sibling : d->first_child; c; c = c->next_sibling) {
            if (c->style & WS_TABSTOP) return c->hwnd;
        }
        for (WynWindow *c = d->first_child; c && c != cur; c = c->next_sibling) {
            if (c->style & WS_TABSTOP) return c->hwnd;
        }
    } else {
        for (WynWindow *c = cur ? cur->prev_sibling : NULL; c; c = c->prev_sibling) {
            if (c->style & WS_TABSTOP) return c->hwnd;
        }
    }
    return hCtl;
}

static HWND hit_test_descendant(WynWindow *parent, int sx, int sy) {
    HWND best = 0;
    for (WynWindow *c = parent->first_child; c; c = c->next_sibling) {
        if (!c->visible) continue;
        int ox = 0, oy = 0;
        win_screen_origin(c, &ox, &oy);
        int hit_h = (c->wndclass && strcasecmp(c->wndclass->name, "combobox") == 0 && c->h > 22) ? 20 : c->h;
        if (sx >= ox && sx < ox + c->w && sy >= oy && sy < oy + hit_h) {
            HWND sub = hit_test_descendant(c, sx, sy);
            best = sub ? sub : c->hwnd;
        }
    }
    return best;
}

HWND WindowFromPoint(POINT pt) {
    if (!g_top_window || !g_top_window->visible) return 0;
    int ox = 0, oy = 0;
    win_screen_origin(g_top_window, &ox, &oy);
    if (pt.x < ox || pt.x >= ox + g_top_window->w || pt.y < oy || pt.y >= oy + g_top_window->h) {
        return 0;
    }
    HWND child = hit_test_descendant(g_top_window, pt.x, pt.y);
    return child ? child : g_top_window->hwnd;
}

SHORT VkKeyScan(CHAR ch) {
    unsigned char c = (unsigned char)ch;
    if (c >= 'a' && c <= 'z') return (SHORT)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return (SHORT)(0x0100 | c);
    if (c >= '0' && c <= '9') return (SHORT)c;
    if (c == ' ') return VK_SPACE;
    if (c == '\r' || c == '\n') return VK_RETURN;
    if (c == '\t') return VK_TAB;
    return -1;
}

/* ---- Accelerators ---- */
HACCEL LoadAccelerators(HINSTANCE hInstance, LPCSTR lpTableName) {
    const WynResourceTable *rt = wyn_get_module_resources(hInstance);
    if (!rt) return 0;
    for (size_t i = 0; i < rt->accel_count; ++i) {
        const WynAccelResource *ar = &rt->accels[i];
        int match = IS_INTRESOURCE(lpTableName)
            ? (ar->name == NULL && ar->id == (WORD)(uintptr_t)lpTableName)
            : (ar->name != NULL && strcasecmp(ar->name, lpTableName) == 0);
        if (match) {
            WynAccelObj *obj = calloc(1, sizeof(*obj));
            obj->res = ar;
            return wyn_handle_alloc(WYN_OBJ_ACCEL, obj);
        }
    }
    return 0;
}

int TranslateAccelerator(HWND hWnd, HACCEL hAccTable, LPMSG lpMsg) {
    WynAccelObj *obj = wyn_handle_get(hAccTable, WYN_OBJ_ACCEL);
    if (!obj || !lpMsg || lpMsg->message != WM_KEYDOWN) return 0;
    for (size_t i = 0; i < obj->res->entry_count; ++i) {
        const ACCEL *a = &obj->res->entries[i];
        if (a->key == lpMsg->wParam) {
            SendMessage(hWnd, WM_COMMAND, a->cmd, 0);
            return 1;
        }
    }
    return 0;
}

/* ---- Icons / Cursors / Bitmaps ---- */
HICON LoadIcon(HINSTANCE hInstance, LPCSTR lpIconName) {
    if (IS_INTRESOURCE(lpIconName) && (uintptr_t)lpIconName >= 32512) return 0;
    const WynResourceTable *rt = wyn_get_module_resources(hInstance);
    if (!rt) return 0;
    for (size_t i = 0; i < rt->raw_count; ++i) {
        const WynRawResource *rr = &rt->raw[i];
        if (rr->type != 3) continue; /* RT_ICON */
        int match = IS_INTRESOURCE(lpIconName)
            ? (rr->name == NULL && rr->id == (WORD)(uintptr_t)lpIconName)
            : (rr->name != NULL && strcasecmp(rr->name, lpIconName) == 0);
        if (match) {
            int w = 0, h = 0;
            cairo_surface_t *s = wyn_decode_ico_to_surface(rr->data, rr->size, 32, &w, &h);
            if (!s) return 0;
            WynIconObj *ic = calloc(1, sizeof(*ic));
            ic->width = w;
            ic->height = h;
            ic->surface = s;
            return wyn_handle_alloc(WYN_OBJ_ICON, ic);
        }
    }
    return 0;
}

HCURSOR LoadCursor(HINSTANCE hInstance, LPCSTR lpCursorName) {
    (void)hInstance;
    return lpCursorName ? (IS_INTRESOURCE(lpCursorName) ? (HCURSOR)(uintptr_t)lpCursorName : 1) : 1;
}

HCURSOR SetCursor(HCURSOR hCursor) {
    return hCursor;
}

static HBITMAP create_oem_bitmap(WORD id) {
    int w = 16, h = 16;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(s);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    cairo_set_source_rgb(cr, 0.75, 0.75, 0.75);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_rectangle(cr, 0.5, 0.5, w - 1, h - 1);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_move_to(cr, 1.5, h - 2.5); cairo_line_to(cr, 1.5, 1.5); cairo_line_to(cr, w - 2.5, 1.5);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_move_to(cr, 1.5, h - 1.5); cairo_line_to(cr, w - 1.5, h - 1.5); cairo_line_to(cr, w - 1.5, 1.5);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    if (id == 32762 || id == 32750) { /* OBM_LFARROW / OBM_LFARROWD */
        cairo_move_to(cr, 10, 4); cairo_line_to(cr, 5, 8); cairo_line_to(cr, 10, 12); cairo_close_path(cr); cairo_fill(cr);
    } else if (id == 32763 || id == 32751) { /* OBM_RGARROW */
        cairo_move_to(cr, 6, 4); cairo_line_to(cr, 11, 8); cairo_line_to(cr, 6, 12); cairo_close_path(cr); cairo_fill(cr);
    } else if (id == 32760 || id == 32752) { /* OBM_UPARROW */
        cairo_move_to(cr, 8, 5); cairo_line_to(cr, 4, 10); cairo_line_to(cr, 12, 10); cairo_close_path(cr); cairo_fill(cr);
    } else if (id == 32761 || id == 32753) { /* OBM_DNARROW */
        cairo_move_to(cr, 4, 6); cairo_line_to(cr, 12, 6); cairo_line_to(cr, 8, 11); cairo_close_path(cr); cairo_fill(cr);
    }
    cairo_destroy(cr);
    WynBitmapObj *b = calloc(1, sizeof(*b));
    b->width = w; b->height = h; b->bpp = 32; b->surface = s;
    return wyn_handle_alloc(WYN_OBJ_BITMAP, b);
}

HBITMAP LoadBitmap(HINSTANCE hInstance, LPCSTR lpBitmapName) {
    if (hInstance == 0 && IS_INTRESOURCE(lpBitmapName)) {
        WORD id = (WORD)(uintptr_t)lpBitmapName;
        if (id >= 32734 && id <= 32767) return create_oem_bitmap(id);
    }
    HRSRC hr = FindResource(hInstance, lpBitmapName, RT_BITMAP);
    if (!hr) return 0;
    DWORD sz = SizeofResource(hInstance, hr);
    const uint8_t *dib = LockResource(LoadResource(hInstance, hr));
    if (!dib) return 0;
    int w = 0, h = 0;
    cairo_surface_t *s = wyn_decode_dib_to_surface(dib, sz, &w, &h);
    if (!s) return 0;
    WynBitmapObj *b = calloc(1, sizeof(*b));
    b->width = w;
    b->height = h;
    b->bpp = 32;
    b->surface = s;
    return wyn_handle_alloc(WYN_OBJ_BITMAP, b);
}

/* ---- Modal dialogs ---- */
HWND GetDlgItem(HWND hDlg, int nIDDlgItem) {
    WynWindow *d = wyn_get_window(hDlg);
    if (!d) return 0;
    for (WynWindow *c = d->first_child; c; c = c->next_sibling) {
        if (c->ctrl_id == nIDDlgItem) return c->hwnd;
    }
    return 0;
}

BOOL SetDlgItemText(HWND hDlg, int nIDDlgItem, LPCSTR lpString) {
    return SetWindowText(GetDlgItem(hDlg, nIDDlgItem), lpString);
}

UINT GetDlgItemText(HWND hDlg, int nIDDlgItem, LPSTR lpString, int nMaxCount) {
    return (UINT)GetWindowText(GetDlgItem(hDlg, nIDDlgItem), lpString, nMaxCount);
}

BOOL SetDlgItemInt(HWND hDlg, int nIDDlgItem, UINT uValue, BOOL bSigned) {
    char buf[32];
    if (bSigned) snprintf(buf, sizeof(buf), "%d", (int)uValue);
    else snprintf(buf, sizeof(buf), "%u", uValue);
    return SetDlgItemText(hDlg, nIDDlgItem, buf);
}

UINT GetDlgItemInt(HWND hDlg, int nIDDlgItem, BOOL *lpTranslated, BOOL bSigned) {
    char buf[512] = {0};
    GetDlgItemText(hDlg, nIDDlgItem, buf, (int)sizeof(buf));
    char *end = NULL;
    long val = strtol(buf, &end, 10);
    if (lpTranslated) *lpTranslated = (end != buf && (bSigned || val >= 0));
    return (UINT)val;
}

LRESULT SendDlgItemMessage(HWND hDlg, int nIDDlgItem, UINT Msg, WPARAM wParam, LPARAM lParam) {
    return SendMessage(GetDlgItem(hDlg, nIDDlgItem), Msg, wParam, lParam);
}

BOOL CheckDlgButton(HWND hDlg, int nIDButton, UINT uCheck) {
    WynWindow *c = wyn_get_window(GetDlgItem(hDlg, nIDButton));
    if (!c) return FALSE;
    c->checked = uCheck ? 1 : 0;
    WynWindow *d = wyn_get_window(hDlg);
    if (d && d->modeless_slot > 0 && !s_in_render_dlg && !g_in_paint) render_dialog_window(d);
    return TRUE;
}

UINT IsDlgButtonChecked(HWND hDlg, int nIDButton) {
    WynWindow *c = wyn_get_window(GetDlgItem(hDlg, nIDButton));
    return c ? (UINT)c->checked : 0;
}

BOOL CheckRadioButton(HWND hDlg, int nIDFirstButton, int nIDLastButton, int nIDCheckButton) {
    for (int id = nIDFirstButton; id <= nIDLastButton; ++id) {
        CheckDlgButton(hDlg, id, id == nIDCheckButton);
    }
    return TRUE;
}

BOOL EndDialog(HWND hDlg, int nResult) {
    WynWindow *d = wyn_get_window(hDlg);
    if (!d) return FALSE;
    d->dlg_done = 1;
    d->dlg_result = nResult;
    return TRUE;
}

static void dlg_auto_radio_select(WynWindow *dlg, WynWindow *clicked) {
    /* Uncheck siblings within the same WS_GROUP range as clicked. */
    WynWindow *grp_start = clicked;
    for (WynWindow *p = clicked; p; p = p->prev_sibling) {
        grp_start = p;
        if (p->style & WS_GROUP) break;
    }
    for (WynWindow *p = grp_start; p; p = p->next_sibling) {
        if (p != grp_start && (p->style & WS_GROUP)) break;
        if (p->wndclass && strcasecmp(p->wndclass->name, "button") == 0) {
            DWORD bs = p->style & 0x0FL;
            if (bs == BS_AUTORADIOBUTTON || bs == BS_RADIOBUTTON) {
                p->checked = (p == clicked) ? 1 : 0;
            }
        }
    }
    (void)dlg;
}

static void dispatch_dialog_event(WynWindow *dlg, const WynBackendEvent *ev) {
    if (!dlg || dlg->dlg_done) return;
    HWND dlg_hwnd = dlg->hwnd;
    int is_modeless = (dlg->modeless_slot > 0);
    HWND *focus_slot = is_modeless ? &dlg->dlg_focus_hwnd : &g_focus_hwnd;

    if (ev->type == WYN_BE_QUIT) {
        if (dlg->dlg_proc) dlg->dlg_proc(dlg_hwnd, WM_COMMAND, IDCANCEL, 0);
        else if (is_modeless) DestroyWindow(dlg_hwnd);
        else EndDialog(dlg_hwnd, IDCANCEL);
        return;
    }
    if (ev->type == WYN_BE_EXPOSE) {
        render_dialog_window(dlg);
        return;
    }
    if (ev->type == WYN_BE_FOCUS_IN) {
        if (*focus_slot && wyn_get_window(*focus_slot)) {
            g_focus_hwnd = *focus_slot;
        }
        return;
    }
    /* Route input to an open CBS_DROPDOWN/CBS_DROPDOWNLIST popup first. */
    WynWindow *drop = NULL;
    for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
        if (c->visible && c->cb_dropped && c->wndclass &&
            strcasecmp(c->wndclass->name, "combobox") == 0 && (c->style & 0x0FL) != 1) {
            drop = c;
            break;
        }
    }
    if (drop) {
        int px, py, pw, ph, row_h, vis, has_vsb;
        combo_popup_geom(dlg, drop, &px, &py, &pw, &ph, &row_h, &vis, &has_vsb);
        int max_top = drop->lb_count > vis ? (drop->lb_count - vis) : 0;
        if (ev->type == WYN_BE_KEY_DOWN) {
            if (ev->vk == VK_ESCAPE) {
                drop->cb_dropped = 0;
                drop->cb_hover = -1;
            } else if (ev->vk == VK_RETURN) {
                if (drop->cb_hover >= 0 && drop->cb_hover < drop->lb_count) {
                    drop->lb_sel = drop->cb_hover;
                    if (drop->lb_items[drop->lb_sel].text) {
                        snprintf(drop->text, sizeof(drop->text), "%s", drop->lb_items[drop->lb_sel].text);
                    }
                    if (dlg->dlg_proc) {
                        dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)drop->ctrl_id, MAKELONG(drop->hwnd, CBN_SELCHANGE));
                    }
                }
                drop->cb_dropped = 0;
                drop->cb_hover = -1;
            } else if ((ev->vk == VK_UP || ev->vk == VK_DOWN) && drop->lb_count > 0) {
                int ns = drop->lb_sel + (ev->vk == VK_DOWN ? 1 : -1);
                if (ns < 0) ns = 0;
                if (ns >= drop->lb_count) ns = drop->lb_count - 1;
                drop->lb_sel = ns;
                drop->cb_hover = ns;
                if (ns < drop->cb_top) drop->cb_top = ns;
                if (ns >= drop->cb_top + vis) drop->cb_top = ns - vis + 1;
                if (drop->lb_items[ns].text) {
                    snprintf(drop->text, sizeof(drop->text), "%s", drop->lb_items[ns].text);
                }
                if (dlg->dlg_proc) {
                    dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)drop->ctrl_id, MAKELONG(drop->hwnd, CBN_SELCHANGE));
                }
            }
            dlg = wyn_get_window(dlg_hwnd);
            if (dlg && !dlg->dlg_done) render_dialog_window(dlg);
            return;
        }
        if (ev->type == WYN_BE_MOUSE_MOVE) {
            int inner_w = has_vsb ? (pw - 17) : (pw - 2);
            int new_hover = -1;
            if (ev->x >= px + 1 && ev->x < px + 1 + inner_w && ev->y >= py + 1 && ev->y < py + ph - 1) {
                int r = drop->cb_top + (ev->y - py - 1) / row_h;
                if (r >= 0 && r < drop->lb_count) new_hover = r;
            }
            if (new_hover != drop->cb_hover) {
                drop->cb_hover = new_hover;
                render_dialog_window(dlg);
            }
            return;
        }
        if (ev->type == WYN_BE_MOUSE_DOWN && ev->button == 1) {
            if (ev->x >= px && ev->x < px + pw && ev->y >= py && ev->y < py + ph) {
                if (has_vsb && ev->x >= px + pw - 16) {
                    int rel_y = ev->y - py;
                    if (rel_y < 16) drop->cb_top--;
                    else if (rel_y >= ph - 16) drop->cb_top++;
                    else if (rel_y < ph / 2) drop->cb_top -= vis;
                    else drop->cb_top += vis;
                    if (drop->cb_top < 0) drop->cb_top = 0;
                    if (drop->cb_top > max_top) drop->cb_top = max_top;
                } else {
                    int row = drop->cb_top + (ev->y - py - 1) / row_h;
                    if (row >= 0 && row < drop->lb_count) {
                        drop->lb_sel = row;
                        if (drop->lb_items[row].text) {
                            snprintf(drop->text, sizeof(drop->text), "%s", drop->lb_items[row].text);
                        }
                        drop->cb_dropped = 0;
                        drop->cb_hover = -1;
                        if (dlg->dlg_proc) {
                            dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)drop->ctrl_id, MAKELONG(drop->hwnd, CBN_SELCHANGE));
                        }
                    }
                }
                dlg = wyn_get_window(dlg_hwnd);
                if (dlg && !dlg->dlg_done) render_dialog_window(dlg);
                return;
            }
            /* Clicked outside popup: close it (and swallow toggle click on its own box). */
            int edit_h = drop->h < 22 ? drop->h : 20;
            int dcx = dlg->client_x + drop->x;
            int dcy = dlg->client_y + drop->y;
            drop->cb_dropped = 0;
            drop->cb_hover = -1;
            if (ev->x >= dcx && ev->x < dcx + drop->w && ev->y >= dcy && ev->y < dcy + edit_h) {
                if ((drop->style & 0x0FL) == 2 && ev->x < dcx + drop->w - 18) {
                    *focus_slot = drop->hwnd;
                    g_focus_hwnd = drop->hwnd;
                }
                render_dialog_window(dlg);
                return;
            }
        }
    }

    if (ev->type == WYN_BE_KEY_DOWN) {
        if (ev->vk == VK_ESCAPE) {
            if (dlg->dlg_proc) dlg->dlg_proc(dlg_hwnd, WM_COMMAND, IDCANCEL, 0);
            else if (is_modeless) DestroyWindow(dlg_hwnd);
            else EndDialog(dlg_hwnd, IDCANCEL);
        } else if (ev->vk == VK_RETURN) {
            if (dlg->dlg_proc) dlg->dlg_proc(dlg_hwnd, WM_COMMAND, IDOK, 0);
            else if (!is_modeless) EndDialog(dlg_hwnd, IDOK);
        } else if (ev->vk == VK_BACK && *focus_slot) {
            WynWindow *fw = wyn_get_window(*focus_slot);
            if (fw && fw->wndclass && strcasecmp(fw->wndclass->name, "edit") == 0) {
                const char *src = fw->edit_buf ? fw->edit_buf : fw->text;
                size_t len = strlen(src);
                if (len > 0) {
                    char tmp[512];
                    if (len >= sizeof(tmp)) len = sizeof(tmp) - 1;
                    memcpy(tmp, src, len - 1);
                    tmp[len - 1] = '\0';
                    edit_set_text(fw, tmp);
                    if (dlg->dlg_proc) {
                        dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)fw->ctrl_id, MAKELONG(fw->hwnd, EN_CHANGE));
                    }
                }
            } else if (fw && fw->wndclass && strcasecmp(fw->wndclass->name, "combobox") == 0 &&
                       (fw->style & 0x0FL) == 2) {
                size_t len = strlen(fw->text);
                if (len > 0) {
                    fw->text[len - 1] = '\0';
                    fw->lb_sel = -1;
                    if (dlg->dlg_proc) {
                        dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)fw->ctrl_id, MAKELONG(fw->hwnd, CBN_EDITCHANGE));
                    }
                }
            }
        } else if (ev->vk == VK_TAB) {
            WynWindow *cur = wyn_get_window(*focus_slot);
            WynWindow *nxt = cur ? cur->next_sibling : dlg->first_child;
            while (nxt && !(nxt->visible && nxt->enabled && nxt->wndclass && strcasecmp(nxt->wndclass->name, "edit") == 0)) {
                nxt = nxt->next_sibling;
            }
            if (!nxt) {
                for (nxt = dlg->first_child; nxt; nxt = nxt->next_sibling) {
                    if (nxt->visible && nxt->enabled && nxt->wndclass && strcasecmp(nxt->wndclass->name, "edit") == 0) break;
                }
            }
            if (nxt) {
                *focus_slot = nxt->hwnd;
                g_focus_hwnd = nxt->hwnd;
            }
        }
        dlg = wyn_get_window(dlg_hwnd);
        if (dlg && !dlg->dlg_done) render_dialog_window(dlg);
        return;
    }
    if (ev->type == WYN_BE_TEXT && *focus_slot) {
        WynWindow *fw = wyn_get_window(*focus_slot);
        if (fw && fw->wndclass && strcasecmp(fw->wndclass->name, "edit") == 0 && (unsigned char)ev->text[0] >= 32) {
            const char *src = fw->edit_buf ? fw->edit_buf : fw->text;
            size_t len = strlen(src);
            size_t add = strlen(ev->text);
            if (len + add + 1 < sizeof(fw->text)) {
                char tmp[512];
                memcpy(tmp, src, len);
                memcpy(tmp + len, ev->text, add + 1);
                edit_set_text(fw, tmp);
                if (dlg->dlg_proc) {
                    dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)fw->ctrl_id, MAKELONG(fw->hwnd, EN_CHANGE));
                }
            }
        } else if (fw && fw->wndclass && strcasecmp(fw->wndclass->name, "combobox") == 0 &&
                   (fw->style & 0x0FL) == 2 && (unsigned char)ev->text[0] >= 32) {
            size_t len = strlen(fw->text);
            size_t add = strlen(ev->text);
            if (len + add + 1 < sizeof(fw->text)) {
                memcpy(fw->text + len, ev->text, add + 1);
                fw->lb_sel = -1;
                if (dlg->dlg_proc) {
                    dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)fw->ctrl_id, MAKELONG(fw->hwnd, CBN_EDITCHANGE));
                }
            }
        }
        dlg = wyn_get_window(dlg_hwnd);
        if (dlg && !dlg->dlg_done) render_dialog_window(dlg);
        return;
    }
    if (ev->type == WYN_BE_MOUSE_MOVE || ev->type == WYN_BE_MOUSE_DOWN ||
        ev->type == WYN_BE_MOUSE_UP || ev->type == WYN_BE_MOUSE_DBLCLK) {
        POINT sp = { ev->x, ev->y };
        ClientToScreen(dlg_hwnd, &sp);
        wyn_set_message_pos(sp.x, sp.y);
    }

    if (g_capture_hwnd && (ev->type == WYN_BE_MOUSE_MOVE || ev->type == WYN_BE_MOUSE_UP ||
                           ev->type == WYN_BE_MOUSE_DOWN || ev->type == WYN_BE_MOUSE_DBLCLK)) {
        WynWindow *cw = wyn_get_window(g_capture_hwnd);
        if (cw && (cw->hwnd == dlg_hwnd || find_modeless_owner(cw) == dlg || cw->parent == dlg_hwnd)) {
            int ox = 0, oy = 0;
            win_screen_origin(cw, &ox, &oy);
            POINT sp = { ev->x, ev->y };
            ClientToScreen(dlg_hwnd, &sp);
            WPARAM wmods = (ev->mods & 1 ? MK_SHIFT : 0) | (ev->mods & 2 ? MK_CONTROL : 0) |
                           ((ev->type == WYN_BE_MOUSE_MOVE || ev->type == WYN_BE_MOUSE_DOWN ||
                             ev->type == WYN_BE_MOUSE_DBLCLK) ? MK_LBUTTON : 0);
            UINT msg = (ev->type == WYN_BE_MOUSE_MOVE) ? WM_MOUSEMOVE
                     : (ev->type == WYN_BE_MOUSE_UP)   ? WM_LBUTTONUP
                     : (ev->type == WYN_BE_MOUSE_DBLCLK) ? WM_LBUTTONDBLCLK
                     : WM_LBUTTONDOWN;
            LPARAM lp = MAKELONG((WORD)(short)(sp.x - ox), (WORD)(short)(sp.y - oy));
            if (cw->hwnd == dlg_hwnd) {
                if (dlg->dlg_proc) dlg->dlg_proc(dlg_hwnd, msg, wmods, lp);
            } else if (cw->wndclass && cw->wndclass->proc && cw->wndclass->proc != DefWindowProc &&
                       cw->wndclass->proc != std_control_proc) {
                cw->wndclass->proc(cw->hwnd, msg, wmods, lp);
            }
            dlg = wyn_get_window(dlg_hwnd);
            if (dlg && !dlg->dlg_done) render_dialog_window(dlg);
            return;
        }
    }

    if (ev->type == WYN_BE_MOUSE_MOVE || ev->type == WYN_BE_MOUSE_UP) {
        if (dlg->dlg_proc) {
            UINT msg = (ev->type == WYN_BE_MOUSE_MOVE) ? WM_MOUSEMOVE : WM_LBUTTONUP;
            WPARAM wmods = (ev->mods & 1 ? MK_SHIFT : 0) | (ev->mods & 2 ? MK_CONTROL : 0);
            dlg->dlg_proc(dlg_hwnd, msg, wmods,
                          MAKELONG((WORD)(short)(ev->x - dlg->client_x), (WORD)(short)(ev->y - dlg->client_y)));
            dlg = wyn_get_window(dlg_hwnd);
            if (dlg && !dlg->dlg_done && ev->type == WYN_BE_MOUSE_UP) render_dialog_window(dlg);
        }
        return;
    }

    if (ev->type == WYN_BE_MOUSE_DOWN && ev->button == 1) {
        int cox = dlg->client_x;
        int coy = dlg->client_y;
        int handled = 0;
        for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
            if (!c->visible || !c->enabled) continue;
            const char *cname = c->wndclass ? c->wndclass->name : "";
            if (strcasecmp(cname, "static") == 0) continue;
            if (strcasecmp(cname, "button") == 0 && (c->style & 0x0FL) == BS_GROUPBOX) continue;
            if (!is_builtin_class_name(cname)) continue;
            int hit_h = (strcasecmp(cname, "combobox") == 0 && c->h > 22 && (c->style & 0x0FL) != 1) ? 20 : c->h;
            int cx = cox + c->x;
            int cy = coy + c->y;
            if (ev->x >= cx && ev->x < cx + c->w && ev->y >= cy && ev->y < cy + hit_h) {
                if (strcasecmp(cname, "edit") == 0) {
                    *focus_slot = c->hwnd;
                    g_focus_hwnd = c->hwnd;
                } else if (strcasecmp(cname, "button") == 0) {
                    DWORD bs = c->style & 0x0FL;
                    if (bs == BS_AUTOCHECKBOX || bs == BS_AUTO3STATE) {
                        c->checked = !c->checked;
                    } else if (bs == BS_AUTORADIOBUTTON) {
                        dlg_auto_radio_select(dlg, c);
                    }
                    if (dlg->dlg_proc) {
                        dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)c->ctrl_id, MAKELONG(c->hwnd, BN_CLICKED));
                    }
                } else if (strcasecmp(cname, "combobox") == 0) {
                    *focus_slot = c->hwnd;
                    g_focus_hwnd = c->hwnd;
                    int cb_style = (int)(c->style & 0x0FL);
                    if (cb_style == 2 && ev->x < cx + c->w - 18) {
                        c->cb_dropped = 0;
                        c->cb_hover = -1;
                    } else if (cb_style != 1 && c->lb_count > 0) {
                        for (WynWindow *o = dlg->first_child; o; o = o->next_sibling) {
                            if (o != c) { o->cb_dropped = 0; o->cb_hover = -1; }
                        }
                        c->cb_dropped = !c->cb_dropped;
                        c->cb_hover = c->lb_sel;
                        if (c->cb_dropped) {
                            int dummy, vis;
                            combo_popup_geom(dlg, c, &dummy, &dummy, &dummy, &dummy, &dummy, &vis, &dummy);
                            if (c->lb_sel >= 0) {
                                if (c->lb_sel < c->cb_top) c->cb_top = c->lb_sel;
                                if (c->lb_sel >= c->cb_top + vis) c->cb_top = c->lb_sel - vis + 1;
                            } else {
                                c->cb_top = 0;
                            }
                        }
                    } else if (cb_style == 1 && c->lb_count > 0) {
                        int edit_h = c->h < 22 ? c->h : 20;
                        if (ev->y >= cy + edit_h) {
                            int row = (ev->y - cy - edit_h - 1) / 15 + c->lb_top;
                            if (row >= 0 && row < c->lb_count) {
                                c->lb_sel = row;
                                if (c->lb_items[row].text) snprintf(c->text, sizeof(c->text), "%s", c->lb_items[row].text);
                                if (dlg->dlg_proc) {
                                    dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)c->ctrl_id, MAKELONG(c->hwnd, CBN_SELCHANGE));
                                }
                            }
                        }
                    }
                } else if (strcasecmp(cname, "listbox") == 0) {
                    if (!handle_listbox_sb_hit(c, ev->x - cx, ev->y - cy, -1, -1, 0)) {
                        int row = lb_hit_row(c, ev->x - cx, ev->y - cy);
                        if (row >= 0) {
                            *focus_slot = c->hwnd;
                            g_focus_hwnd = c->hwnd;
                            c->lb_sel = row;
                            if (dlg->dlg_proc) {
                                dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)c->ctrl_id, MAKELONG(c->hwnd, LBN_SELCHANGE));
                            }
                        }
                    }
                } else if (strcasecmp(cname, "scrollbar") == 0) {
                    int is_vert = (c->style & SBS_VERT) != 0;
                    UINT sm = is_vert ? WM_VSCROLL : WM_HSCROLL;
                    int pos = is_vert ? (ev->y - cy) : (ev->x - cx);
                    int len = is_vert ? c->h : c->w;
                    WORD code = (pos < 16) ? SB_LINEUP
                              : (pos >= len - 16) ? SB_LINEDOWN
                              : (pos < len / 2) ? SB_PAGEUP : SB_PAGEDOWN;
                    if (dlg->dlg_proc) {
                        dlg->dlg_proc(dlg_hwnd, sm, code, MAKELONG(0, c->hwnd));
                    }
                }
                handled = 1;
                break;
            }
        }
        if (!handled) {
            /* Forward to custom child controls (e.g. Control Panel cpArrow spinners). */
            for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
                if (!c->visible || !c->enabled || !c->wndclass) continue;
                if (is_builtin_class_name(c->wndclass->name)) continue;
                if (!c->wndclass->proc || c->wndclass->proc == DefWindowProc || c->wndclass->proc == std_control_proc) continue;
                int cx = cox + c->x;
                int cy = coy + c->y;
                if (ev->x >= cx && ev->x < cx + c->w && ev->y >= cy && ev->y < cy + c->h) {
                    WPARAM wmods = MK_LBUTTON | (ev->mods & 1 ? MK_SHIFT : 0) | (ev->mods & 2 ? MK_CONTROL : 0);
                    c->wndclass->proc(c->hwnd, WM_LBUTTONDOWN, wmods, MAKELONG(ev->x - cx, ev->y - cy));
                    handled = 1;
                    break;
                }
            }
        }
        if (!handled && dlg->dlg_proc) {
            /* Forward clicks on static areas/swatches/previews directly to dlg_proc (e.g. Color swatches). */
            WPARAM wmods = MK_LBUTTON | (ev->mods & 1 ? MK_SHIFT : 0) | (ev->mods & 2 ? MK_CONTROL : 0);
            dlg->dlg_proc(dlg_hwnd, WM_LBUTTONDOWN, wmods,
                          MAKELONG((WORD)(short)(ev->x - cox), (WORD)(short)(ev->y - coy)));
        }
        dlg = wyn_get_window(dlg_hwnd);
        if (dlg && !dlg->dlg_done) render_dialog_window(dlg);
        return;
    }
    if (ev->type == WYN_BE_MOUSE_DBLCLK && ev->button == 1) {
        int cox = dlg->client_x;
        int coy = dlg->client_y;
        int handled = 0;
        for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
            if (!c->visible || !c->enabled || !c->wndclass) continue;
            const char *cname = c->wndclass->name;
            if (strcasecmp(cname, "static") == 0) continue;
            if (strcasecmp(cname, "button") == 0 && (c->style & 0x0FL) == BS_GROUPBOX) continue;
            int cx = cox + c->x;
            int cy = coy + c->y;
            if (ev->x >= cx && ev->x < cx + c->w && ev->y >= cy && ev->y < cy + c->h) {
                if (strcasecmp(cname, "listbox") == 0) {
                    if (!handle_listbox_sb_hit(c, ev->x - cx, ev->y - cy, -1, -1, 1)) {
                        int row = lb_hit_row(c, ev->x - cx, ev->y - cy);
                        if (row >= 0) {
                            *focus_slot = c->hwnd;
                            g_focus_hwnd = c->hwnd;
                            c->lb_sel = row;
                            if (dlg->dlg_proc) {
                                dlg->dlg_proc(dlg_hwnd, WM_COMMAND, (WPARAM)c->ctrl_id, MAKELONG(c->hwnd, LBN_DBLCLK));
                            }
                        }
                    }
                    handled = 1;
                } else if (!is_builtin_class_name(cname) && c->wndclass->proc &&
                           c->wndclass->proc != DefWindowProc && c->wndclass->proc != std_control_proc) {
                    WPARAM wmods = MK_LBUTTON | (ev->mods & 1 ? MK_SHIFT : 0) | (ev->mods & 2 ? MK_CONTROL : 0);
                    c->wndclass->proc(c->hwnd, WM_LBUTTONDBLCLK, wmods, MAKELONG(ev->x - cx, ev->y - cy));
                    handled = 1;
                }
                break;
            }
        }
        if (!handled && dlg->dlg_proc) {
            WPARAM wmods = MK_LBUTTON | (ev->mods & 1 ? MK_SHIFT : 0) | (ev->mods & 2 ? MK_CONTROL : 0);
            dlg->dlg_proc(dlg_hwnd, WM_LBUTTONDBLCLK, wmods,
                          MAKELONG((WORD)(short)(ev->x - cox), (WORD)(short)(ev->y - coy)));
        }
        dlg = wyn_get_window(dlg_hwnd);
        if (dlg && !dlg->dlg_done) render_dialog_window(dlg);
    }
}

static void send_dialog_measure_items(WynWindow *dlg) {
    if (!dlg || !dlg->dlg_proc) return;
    for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
        if (!c->wndclass) continue;
        const char *cname = c->wndclass->name;
        int is_lb = (strcasecmp(cname, "listbox") == 0 &&
                     (c->style & (LBS_OWNERDRAWFIXED | LBS_OWNERDRAWVARIABLE)));
        int is_cb = (strcasecmp(cname, "combobox") == 0 &&
                     (c->style & (0x0010L | 0x0020L) /* CBS_OWNERDRAWFIXED | VARIABLE */));
        if (!is_lb && !is_cb) continue;
        MEASUREITEMSTRUCT mis;
        memset(&mis, 0, sizeof(mis));
        mis.CtlType = is_lb ? ODT_LISTBOX : ODT_COMBOBOX;
        mis.CtlID = (UINT)c->ctrl_id;
        mis.itemHeight = 16;
        dlg->dlg_proc(dlg->hwnd, WM_MEASUREITEM, (WPARAM)c->ctrl_id, (LPARAM)(uintptr_t)&mis);
        if (is_lb && mis.itemHeight > 0 && mis.itemHeight < 128) {
            c->lb_item_h = (int)mis.itemHeight;
        }
    }
}

static int run_modal_dialog(WynWindow *dlg) {
    WynWindow *prev = g_modal_dialog;
    HWND prev_focus = g_focus_hwnd;
    g_modal_dialog = dlg;
    dlg->visible = 1;
    dlg->fb = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, dlg->w, dlg->h);
    g_focus_hwnd = 0;
    wyn_be_create_dialog(dlg->text, dlg->w, dlg->h);
    if (dlg->dlg_proc) {
        int prev_dlg = s_in_render_dlg;
        s_in_render_dlg = 1;
        send_dialog_measure_items(dlg);
        dlg->dlg_proc(dlg->hwnd, WM_INITDIALOG, 0, dlg->dlg_init_param);
        s_in_render_dlg = prev_dlg;
    }
    if (!g_focus_hwnd) {
        for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
            if (c->wndclass && strcasecmp(c->wndclass->name, "edit") == 0) {
                g_focus_hwnd = c->hwnd;
                break;
            }
        }
    }
    render_dialog_window(dlg);

    while (!dlg->dlg_done && !g_quit_posted) {
        WynBackendEvent ev;
        if (!wyn_be_wait_event(&ev, 16)) continue;
        if (ev.type == WYN_BE_QUIT && !ev.is_dialog) {
            PostQuitMessage(0);
            break;
        }
        if (ev.type == WYN_BE_EXPOSE && !ev.is_dialog) {
            if (g_top_window) wyn_present_top_window(g_top_window);
            continue;
        }
        if ((ev.type == WYN_BE_MOUSE_DOWN || ev.type == WYN_BE_MOUSE_DBLCLK) && !ev.is_dialog) {
            continue;
        }
        dispatch_dialog_event(dlg, &ev);
    }

    int result = dlg->dlg_result;
    wyn_be_destroy_dialog();
    if (dlg->fb) {
        cairo_surface_destroy(dlg->fb);
        dlg->fb = NULL;
    }
    g_modal_dialog = prev;
    g_focus_hwnd = prev_focus;
    g_dlg_icon = 0;
    while (dlg->first_child) {
        WynWindow *ch = dlg->first_child;
        HWND ch_hwnd = ch->hwnd;
        dlg->first_child = ch->next_sibling;
        if (ch->lb_items) {
            for (int i = 0; i < ch->lb_count; ++i) free(ch->lb_items[i].text);
            free(ch->lb_items);
        }
        free(ch->edit_buf);
        free(ch);
        wyn_handle_free(ch_hwnd);
    }
    HWND dlg_hwnd = dlg->hwnd;
    free(dlg);
    wyn_handle_free(dlg_hwnd);
    if (g_top_window) {
        wyn_present_top_window(g_top_window);
    }
    return result;
}

LONG GetDialogBaseUnits(void) {
    return MAKELONG(9, 16);
}

BOOL IsDialogMessage(HWND hDlg, LPMSG lpMsg) {
    (void)hDlg; (void)lpMsg;
    return FALSE;
}

static const WynDialogResource *find_dialog_res(HINSTANCE hInstance, LPCSTR lpTemplate) {
    const WynResourceTable *rt = wyn_get_module_resources(hInstance);
    if (!rt) return NULL;
    for (size_t i = 0; i < rt->dialog_count; ++i) {
        const WynDialogResource *cand = &rt->dialogs[i];
        int match = IS_INTRESOURCE(lpTemplate)
            ? (cand->name == NULL && cand->id == (WORD)(uintptr_t)lpTemplate)
            : (cand->name != NULL && strcasecmp(cand->name, lpTemplate) == 0);
        if (match) return cand;
    }
    return NULL;
}

static void dialog_dlu_scale(const WynDialogResource *dr, int *bx, int *by) {
    if (dr && dr->font_size > 0) {
        /* 8pt Helv/MS Sans Serif dialog units */
        *bx = 6;
        *by = 13;
    } else {
        /* Default VGA SYSTEM_FONT dialog units */
        *bx = 9;
        *by = 16;
    }
}

HWND CreateDialogParam(HINSTANCE hInstance, LPCSTR lpTemplate, HWND hWndParent,
                       FARPROC lpDialogFunc, LPARAM dwInitParam) {
    const WynDialogResource *dr = find_dialog_res(hInstance, lpTemplate);
    if (!dr) return 0;
    int bx = 9, by = 16;
    dialog_dlu_scale(dr, &bx, &by);
    int dw = (dr->cx * bx) / 4 + 8;
    int dh = (dr->cy * by) / 8 + 8;
    const char *cls = (dr->class_name && find_class(dr->class_name)) ? dr->class_name : "#32770";

    /* When the app already has a main window, open a floating modeless dialog window. */
    if (g_top_window) {
        int slot = -1;
        for (int i = 0; i < 8; ++i) {
            if (!g_modeless_dlgs[i]) { slot = i; break; }
        }
        if (slot < 0) return 0;

        WynWindow *dlg = calloc(1, sizeof(*dlg));
        if (!dlg) return 0;
        dlg->hwnd = wyn_handle_alloc(WYN_OBJ_WINDOW, dlg);
        dlg->wndclass = find_class(cls);
        dlg->style = dr->style | WS_VISIBLE;
        dlg->w = dw;
        dlg->h = dh;
        dlg->client_w = dw;
        dlg->client_h = dh;
        dlg->parent = hWndParent;
        dlg->hinst = hInstance;
        dlg->is_dialog = 1;
        dlg->modeless_slot = slot + 1;
        dlg->visible = 1;
        dlg->enabled = 1;
        dlg->dlg_proc = (DLGPROC)(void *)lpDialogFunc;
        dlg->dlg_init_param = dwInitParam;
        snprintf(dlg->text, sizeof(dlg->text), "%s", dr->caption ? dr->caption : "");
        dlg->fb = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, dlg->w, dlg->h);
        g_modeless_dlgs[slot] = dlg;

        int prev_dlg_guard = s_in_render_dlg;
        s_in_render_dlg = 1;
        for (size_t i = 0; i < dr->item_count; ++i) {
            const WynDialogItemDef *it = &dr->items[i];
            int ix = (it->x * bx) / 4;
            int iy = (it->y * by) / 8;
            int iw = (it->cx * bx) / 4;
            int ih = (it->cy * by) / 8;
            CreateWindow(it->class_name, it->text, it->style,
                         ix, iy, iw, ih, dlg->hwnd, (HMENU)(uintptr_t)it->id, hInstance, NULL);
        }
        HWND dlg_hwnd = dlg->hwnd;
        wyn_be_create_modeless_dialog(slot, dlg->text, dlg->w, dlg->h);
        if (dlg->dlg_proc) {
            send_dialog_measure_items(dlg);
            dlg->dlg_proc(dlg_hwnd, WM_INITDIALOG, 0, dwInitParam);
        }
        s_in_render_dlg = prev_dlg_guard;

        dlg = wyn_get_window(dlg_hwnd);
        if (!dlg || dlg->dlg_done) return 0;
        for (WynWindow *c = dlg->first_child; c; c = c->next_sibling) {
            if (c->visible && c->enabled && c->wndclass && strcasecmp(c->wndclass->name, "edit") == 0) {
                dlg->dlg_focus_hwnd = c->hwnd;
                g_focus_hwnd = c->hwnd;
                break;
            }
        }
        render_dialog_window(dlg);
        return dlg_hwnd;
    }

    HWND hdlg = CreateWindowEx(0, cls, dr->caption ? dr->caption : "",
                               dr->style | WS_VISIBLE,
                               CW_USEDEFAULT, CW_USEDEFAULT, dw, dh,
                               hWndParent, 0, hInstance, NULL);
    WynWindow *w = wyn_get_window(hdlg);
    if (!w) return 0;
    w->is_dialog = 1;
    w->dlg_proc = (DLGPROC)(void *)lpDialogFunc;
    if (dr->menu_name && dr->menu_name[0]) {
        HMENU hm = LoadMenu(hInstance, dr->menu_name);
        if (hm) {
            SetMenu(hdlg, hm);
            int mh = wyn_menu_bar_height(w);
            if (mh > 0) {
                w->h += mh;
                update_client_metrics(w);
                wyn_be_resize_window(w->w, w->h);
            }
        }
    }

    int prev_dlg_guard = s_in_render_dlg;
    s_in_render_dlg = 1;
    for (size_t i = 0; i < dr->item_count; ++i) {
        const WynDialogItemDef *it = &dr->items[i];
        int ix = (it->x * bx) / 4;
        int iy = (it->y * by) / 8;
        int iw = (it->cx * bx) / 4;
        int ih = (it->cy * by) / 8;
        CreateWindow(it->class_name, it->text, it->style,
                     ix, iy, iw, ih, hdlg, (HMENU)(uintptr_t)it->id, hInstance, NULL);
    }
    s_in_render_dlg = prev_dlg_guard;
    if (w->dlg_proc) {
        send_dialog_measure_items(w);
        w->dlg_proc(hdlg, WM_INITDIALOG, 0, dwInitParam);
    }
    return hdlg;
}

HWND CreateDialog(HINSTANCE hInstance, LPCSTR lpTemplate, HWND hWndParent, FARPROC lpDialogFunc) {
    return CreateDialogParam(hInstance, lpTemplate, hWndParent, lpDialogFunc, 0);
}

HWND GetCapture(void) {
    return g_capture_hwnd;
}

int DialogBoxParam(HINSTANCE hInstance, LPCSTR lpTemplate, HWND hWndParent,
                   FARPROC lpDialogFunc, LPARAM dwInitParam) {
    (void)hWndParent;
    const WynDialogResource *dr = find_dialog_res(hInstance, lpTemplate);
    if (!dr) return -1;

    int bx = 9, by = 16;
    dialog_dlu_scale(dr, &bx, &by);
    int dw = (dr->cx * bx) / 4 + 16;
    int dh = (dr->cy * by) / 8 + 12;
    if (dw < 200) dw = 200;
    if (dh < 96) dh = 96;

    WynWindow *dlg = calloc(1, sizeof(*dlg));
    dlg->wndclass = find_class("#32770");
    dlg->is_dialog = 1;
    dlg->dlg_proc = (DLGPROC)(void *)lpDialogFunc;
    dlg->dlg_init_param = dwInitParam;
    dlg->x = 0;
    dlg->y = 0;
    dlg->w = dw;
    dlg->h = dh;
    dlg->parent = hWndParent;
    dlg->hinst = hInstance;
    dlg->enabled = 1;
    dlg->visible = 1;
    snprintf(dlg->text, sizeof(dlg->text), "%s", dr->caption ? dr->caption : "");
    update_client_metrics(dlg);
    dlg->hwnd = wyn_handle_alloc(WYN_OBJ_WINDOW, dlg);

    for (size_t i = 0; i < dr->item_count; ++i) {
        const WynDialogItemDef *it = &dr->items[i];
        int ix = (it->x * bx) / 4 + 6;
        int iy = (it->y * by) / 8 + 6;
        int iw = (it->cx * bx) / 4;
        int ih = (it->cy * by) / 8;
        /* Ignore intentionally offscreen Win3.1 helper controls (e.g. DLG_OTHER). */
        if (ix < dw && iy < dh) {
            if (ix + iw + 6 > dw) dw = ix + iw + 6;
            if (iy + ih + 6 > dh) dh = iy + ih + 6;
        }
        CreateWindow(it->class_name, it->text, it->style,
                     ix, iy, iw, ih, dlg->hwnd, (HMENU)(uintptr_t)it->id, hInstance, NULL);
    }
    dlg->w = dw;
    dlg->h = dh;
    update_client_metrics(dlg);
    return run_modal_dialog(dlg);
}

int DialogBox(HINSTANCE hInstance, LPCSTR lpTemplate, HWND hWndParent, FARPROC lpDialogFunc) {
    return DialogBoxParam(hInstance, lpTemplate, hWndParent, lpDialogFunc, 0);
}

/* ---- Clipboard (backed by SDL3 system clipboard) ---- */
BOOL OpenClipboard(HWND hWndNewOwner) {
    (void)hWndNewOwner;
    g_clipboard_open = 1;
    return TRUE;
}

BOOL CloseClipboard(void) {
    g_clipboard_open = 0;
    return TRUE;
}

BOOL EmptyClipboard(void) {
    if (g_clipboard_mem) {
        GlobalFree(g_clipboard_mem);
        g_clipboard_mem = 0;
    }
    wyn_be_set_clipboard_text("");
    return TRUE;
}

BOOL IsClipboardFormatAvailable(UINT format) {
    if (format != CF_TEXT) return FALSE;
    char tmp[16];
    return wyn_be_get_clipboard_text(tmp, sizeof(tmp)) ? TRUE : FALSE;
}

HANDLE GetClipboardData(UINT uFormat) {
    if (uFormat != CF_TEXT) return 0;
    char buf[4096];
    if (!wyn_be_get_clipboard_text(buf, sizeof(buf))) return 0;
    HGLOBAL hm = GlobalAlloc(GMEM_MOVEABLE, (DWORD)(strlen(buf) + 1));
    char *p = GlobalLock(hm);
    if (p) {
        strcpy(p, buf);
        GlobalUnlock(hm);
    }
    if (g_clipboard_mem) GlobalFree(g_clipboard_mem);
    g_clipboard_mem = hm;
    return hm;
}

HANDLE SetClipboardData(UINT uFormat, HANDLE hMem) {
    if (uFormat != CF_TEXT || !hMem) return 0;
    const char *p = GlobalLock(hMem);
    if (p) {
        wyn_be_set_clipboard_text(p);
        GlobalUnlock(hMem);
    }
    return hMem;
}

static int msgbox_default_id(UINT uType) {
    UINT kind = uType & 0x0FU;
    UINT def_idx = (uType >> 8) & 0x03U;
    switch (kind) {
        case MB_OKCANCEL:         return (def_idx == 1) ? IDCANCEL : IDOK;
        case MB_ABORTRETRYIGNORE: return (def_idx == 2) ? IDIGNORE : (def_idx == 1 ? IDRETRY : IDABORT);
        case MB_YESNOCANCEL:      return (def_idx == 2) ? IDCANCEL : (def_idx == 1 ? IDNO : IDYES);
        case MB_YESNO:            return (def_idx == 1) ? IDNO : IDYES;
        case MB_RETRYCANCEL:      return (def_idx == 1) ? IDCANCEL : IDRETRY;
        default:                  return IDOK;
    }
}

static int msgbox_cancel_id(UINT uType) {
    switch (uType & 0x0FU) {
        case MB_OKCANCEL:
        case MB_YESNOCANCEL:
        case MB_RETRYCANCEL:      return IDCANCEL;
        case MB_YESNO:            return IDNO;
        case MB_ABORTRETRYIGNORE: return IDIGNORE;
        default:                  return IDOK;
    }
}

static BOOL msgbox_proc(HWND hDlg, unsigned int msg, WORD wp, LPARAM lp) {
    (void)lp;
    if (msg != WM_COMMAND) return FALSE;
    WynWindow *d = wyn_get_window(hDlg);
    if (d && d->ex_style == 0xFFFFU) {
        /* Real MessageBox: map Escape/Enter to valid buttons for this uType. */
        UINT uType = (UINT)d->style;
        if (wp == IDCANCEL) {
            EndDialog(hDlg, msgbox_cancel_id(uType));
            return TRUE;
        }
        if (wp == IDOK && (uType & 0x0FU) != MB_OK && (uType & 0x0FU) != MB_OKCANCEL) {
            EndDialog(hDlg, msgbox_default_id(uType));
            return TRUE;
        }
    }
    if (wp == IDOK || wp == IDCANCEL || wp == IDYES || wp == IDNO ||
        wp == IDABORT || wp == IDRETRY || wp == IDIGNORE) {
        EndDialog(hDlg, (int)wp);
        return TRUE;
    }
    return FALSE;
}

int MessageBox(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType) {
    if (!g_top_window) {
        fprintf(stderr, "[%s] %s\n", lpCaption ? lpCaption : "Message", lpText ? lpText : "");
        return msgbox_default_id(uType);
    }

    const char *btn_labels[3];
    int btn_ids[3];
    int nbtns = 1;
    switch (uType & 0x0FU) {
        case MB_OKCANCEL:
            nbtns = 2;
            btn_labels[0] = "OK";     btn_ids[0] = IDOK;
            btn_labels[1] = "Cancel"; btn_ids[1] = IDCANCEL;
            break;
        case MB_ABORTRETRYIGNORE:
            nbtns = 3;
            btn_labels[0] = "Abort";  btn_ids[0] = IDABORT;
            btn_labels[1] = "Retry";  btn_ids[1] = IDRETRY;
            btn_labels[2] = "Ignore"; btn_ids[2] = IDIGNORE;
            break;
        case MB_YESNOCANCEL:
            nbtns = 3;
            btn_labels[0] = "Yes";    btn_ids[0] = IDYES;
            btn_labels[1] = "No";     btn_ids[1] = IDNO;
            btn_labels[2] = "Cancel"; btn_ids[2] = IDCANCEL;
            break;
        case MB_YESNO:
            nbtns = 2;
            btn_labels[0] = "Yes";    btn_ids[0] = IDYES;
            btn_labels[1] = "No";     btn_ids[1] = IDNO;
            break;
        case MB_RETRYCANCEL:
            nbtns = 2;
            btn_labels[0] = "Retry";  btn_ids[0] = IDRETRY;
            btn_labels[1] = "Cancel"; btn_ids[1] = IDCANCEL;
            break;
        default:
            nbtns = 1;
            btn_labels[0] = "OK";     btn_ids[0] = IDOK;
            break;
    }

    int def_idx = (int)((uType >> 8) & 0x03U);
    if (def_idx >= nbtns) def_idx = 0;

    const char *text = lpText ? lpText : "";
    int max_text_w = 340;
    int tw = 0, th = 0;
    wyn_measure_multiline_text(text, max_text_w, 12, &tw, &th);
    int btn_w = 72;
    int btn_gap = 12;
    int btns_total_w = nbtns * btn_w + (nbtns - 1) * btn_gap;
    int dw = tw + 40;
    if (dw < btns_total_w + 40) dw = btns_total_w + 40;
    if (dw < 240) dw = 240;
    if (dw > 420) dw = 420;
    int dh = th + 68;
    if (dh < 110) dh = 110;

    WynWindow *dlg = calloc(1, sizeof(*dlg));
    dlg->wndclass = find_class("#32770");
    dlg->is_dialog = 1;
    dlg->dlg_proc = msgbox_proc;
    dlg->style = (DWORD)uType;
    dlg->ex_style = 0xFFFFU;
    dlg->w = dw;
    dlg->h = dh;
    dlg->parent = hWnd;
    dlg->enabled = 1;
    dlg->visible = 1;
    snprintf(dlg->text, sizeof(dlg->text), "%s", lpCaption ? lpCaption : "Wynland");
    update_client_metrics(dlg);
    dlg->hwnd = wyn_handle_alloc(WYN_OBJ_WINDOW, dlg);

    CreateWindow("static", text, WS_CHILD | WS_VISIBLE | SS_LEFT,
                 18, 16, dw - 36, th + 6, dlg->hwnd, (HMENU)100, g_hinst, NULL);
    int bx = (dw - btns_total_w) / 2;
    for (int i = 0; i < nbtns; ++i) {
        DWORD bstyle = WS_CHILD | WS_VISIBLE | (i == def_idx ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
        CreateWindow("button", btn_labels[i], bstyle,
                     bx + i * (btn_w + btn_gap), dh - 36, btn_w, 24,
                     dlg->hwnd, (HMENU)(uintptr_t)btn_ids[i], g_hinst, NULL);
    }
    return run_modal_dialog(dlg);
}

int wyn_show_about_dialog(HWND hWnd, LPCSTR szApp, LPCSTR szOtherStuff, HICON hIcon) {
    const char *app = (szApp && szApp[0]) ? szApp : "Application";
    const char *credit = (szOtherStuff && szOtherStuff[0]) ? szOtherStuff : "";
    const char *footer = "Running natively on Wynland\n(Win3.1 source -> Linux / Wayland)";

    char body[512];
    if (credit[0]) {
        snprintf(body, sizeof(body), "%s\n\n%s", credit, footer);
    } else {
        snprintf(body, sizeof(body), "%s", footer);
    }

    if (!g_top_window) {
        fprintf(stderr, "[About %s] %s\n", app, body);
        return IDOK;
    }

    int text_x = hIcon ? 62 : 18;
    int max_text_w = 270;
    int tw = 0, th = 0;
    wyn_measure_multiline_text(body, max_text_w, 12, &tw, &th);
    int dw = text_x + (tw > 220 ? tw : 220) + 22;
    int dh = 42 + th + 48;
    if (dh < 136) dh = 136;

    char title[128];
    snprintf(title, sizeof(title), "About %s", app);

    WynWindow *dlg = calloc(1, sizeof(*dlg));
    dlg->wndclass = find_class("#32770");
    dlg->is_dialog = 1;
    dlg->dlg_proc = msgbox_proc;
    dlg->w = dw;
    dlg->h = dh;
    dlg->parent = hWnd;
    dlg->enabled = 1;
    dlg->visible = 1;
    snprintf(dlg->text, sizeof(dlg->text), "%s", title);
    update_client_metrics(dlg);
    dlg->hwnd = wyn_handle_alloc(WYN_OBJ_WINDOW, dlg);
    g_dlg_icon = hIcon;

    if (hIcon) {
        CreateWindow("static", "", WS_CHILD | WS_VISIBLE | SS_ICON,
                     16, 18, 32, 32, dlg->hwnd, (HMENU)99, g_hinst, NULL);
    }
    HWND hTitle = CreateWindow("static", app, WS_CHILD | WS_VISIBLE | SS_LEFT,
                               text_x, 16, dw - text_x - 16, 18, dlg->hwnd, (HMENU)100, g_hinst, NULL);
    WynWindow *wt = wyn_get_window(hTitle);
    if (wt) wt->ex_style = 1; /* bold title */

    HWND hBody = CreateWindow("static", body, WS_CHILD | WS_VISIBLE | SS_LEFT,
                              text_x, 38, dw - text_x - 18, th + 6, dlg->hwnd, (HMENU)101, g_hinst, NULL);
    WynWindow *wb = wyn_get_window(hBody);
    if (wb) wb->ex_style = 2; /* 12px About text */
    CreateWindow("button", "OK", WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                 dw - 88, dh - 36, 72, 24, dlg->hwnd, (HMENU)IDOK, g_hinst, NULL);
    return run_modal_dialog(dlg);
}

void MessageBeep(UINT uType) {
    wyn_audio_message_beep(uType);
}

int main(int argc, char **argv) {
    wyn_set_app_name(argc > 0 ? argv[0] : "wynapp.exe");
    char cmdline[1024] = "";
    size_t pos = 0;
    for (int i = 1; i < argc && pos + 2 < sizeof(cmdline); ++i) {
        int n = snprintf(cmdline + pos, sizeof(cmdline) - pos, "%s%s", i > 1 ? " " : "", argv[i]);
        if (n < 0) break;
        pos += (size_t)n;
    }

    if (wyn_be_init() != 0) {
        fprintf(stderr, "[libwyn31] failed to initialize display backend\n");
        return 1;
    }
    wyn_gdi_init();
    wyn_user_init(g_hinst);
    { extern void wyn_commdlg_init(void); wyn_commdlg_init(); }
    wyn_audio_maybe_play_startup();

    int rc = WinMain(g_hinst, 0, cmdline, SW_SHOWNORMAL);

    wyn_audio_shutdown();
    wyn_user_shutdown();
    wyn_gdi_shutdown();
    wyn_be_shutdown();
    return rc;
}

/* ---- Clipboard viewer & CommDlg shims ---- */
#include "commdlg.h"

static HWND g_cb_viewer = 0;

HWND SetClipboardViewer(HWND hWndNewViewer) {
    HWND prev = g_cb_viewer;
    g_cb_viewer = hWndNewViewer;
    return prev;
}

BOOL ChangeClipboardChain(HWND hWndRemove, HWND hWndNewNext) {
    if (g_cb_viewer == hWndRemove) g_cb_viewer = hWndNewNext;
    return TRUE;
}

HWND GetClipboardOwner(void) { return g_top_window ? g_top_window->hwnd : 0; }
HWND GetClipboardViewer(void) { return g_cb_viewer; }

UINT EnumClipboardFormats(UINT format) {
    if (format == 0 && IsClipboardFormatAvailable(CF_TEXT)) return CF_TEXT;
    return 0;
}

int GetClipboardFormatName(UINT format, LPSTR lpszFormatName, int cchMaxCount) {
    (void)format;
    if (!lpszFormatName || cchMaxCount <= 0) return 0;
    lpszFormatName[0] = '\0';
    return 0;
}

UINT RegisterClipboardFormat(LPCSTR lpszFormat) {
    (void)lpszFormat;
    return 0;
}

UINT CountClipboardFormats(void) {
    return IsClipboardFormatAvailable(CF_TEXT) ? 1 : 0;
}

static int ofn_glob_match_one(const char *pat, const char *str) {
    while (*pat && *str) {
        if (*pat == '*') {
            pat++;
            if (!*pat) return 1;
            while (*str) {
                if (ofn_glob_match_one(pat, str)) return 1;
                str++;
            }
            return 0;
        }
        if (*pat == '?' || tolower((unsigned char)*pat) == tolower((unsigned char)*str)) {
            pat++;
            str++;
        } else {
            return 0;
        }
    }
    while (*pat == '*') pat++;
    return (*pat == '\0' && *str == '\0');
}

static int ofn_match_patterns(const char *patterns, const char *name) {
    if (!patterns || !patterns[0]) return 1;
    const char *p = patterns;
    while (*p) {
        while (*p == ' ' || *p == ';') p++;
        if (!*p) break;
        char tok[128];
        size_t n = 0;
        while (*p && *p != ';' && n + 1 < sizeof(tok)) tok[n++] = *p++;
        while (n > 0 && tok[n - 1] == ' ') n--;
        tok[n] = '\0';
        if (strcmp(tok, "*.*") == 0 || strcmp(tok, "*") == 0) return 1;
        if (n > 0 && ofn_glob_match_one(tok, name)) return 1;
    }
    return 0;
}

static int ofn_strcasecmp_ptr(const void *a, const void *b) {
    const char *sa = *(const char *const *)a;
    const char *sb = *(const char *const *)b;
    return strcasecmp(sa, sb);
}

/* GetOpenFileName / GetSaveFileName / GetFileTitle are provided by compiled sdk/commdlg/fileopen.c. */
static int wyn_dir_fill(HWND hList, UINT attr, const char *spec, UINT add_msg) {
    if (!hList) return (add_msg == CB_ADDSTRING) ? CB_ERR : LB_ERR;
    const char *pat = (spec && spec[0]) ? spec : "*.*";
    char dir_buf[PATH_MAX];
    const char *dir = ".";
    const char *sl = strrchr(pat, '/');
    const char *bsl = strrchr(pat, '\\');
    const char *sep = (sl && bsl) ? (sl > bsl ? sl : bsl) : (sl ? sl : bsl);
    if (sep) {
        size_t dl = (size_t)(sep - pat);
        if (dl == 0) {
            dir = "/";
        } else if (dl < sizeof(dir_buf)) {
            memcpy(dir_buf, pat, dl);
            dir_buf[dl] = '\0';
            for (char *p = dir_buf; *p; ++p) if (*p == '\\') *p = '/';
            dir = dir_buf;
        }
        pat = sep + 1;
        if (!pat[0]) pat = "*.*";
    }
    int want_dirs = (attr & 0x0010U) != 0;   /* DDL_DIRECTORY */
    int excl = (attr & 0x8000U) != 0;        /* DDL_EXCLUSIVE */
    int want_files = !(excl && want_dirs);

    char *dirs[256];
    char *files[512];
    int nd = 0, nf = 0;

    const char *scan_dirs[4] = { dir, NULL, NULL, NULL };
    int nscan = 1;
    if (add_msg == CB_ADDSTRING && strcasecmp(pat, "*.BMP") == 0) {
        char windir[512] = {0};
        GetWindowsDirectory(windir, (UINT)sizeof(windir));
        if (windir[0] && strcasecmp(dir, windir) == 0) {
            scan_dirs[nscan++] = "build/extracted/win31/apps/wallpape";
            scan_dirs[nscan++] = "/usr/share/wynland/wallpapers";
        }
    }

    for (int s = 0; s < nscan; ++s) {
        DIR *dp = opendir(scan_dirs[s]);
        if (!dp) continue;
        struct dirent *de;
        while ((de = readdir(dp)) != NULL) {
            if (strcmp(de->d_name, ".") == 0) continue;
            char full[PATH_MAX];
            if (strcmp(scan_dirs[s], "/") == 0) snprintf(full, sizeof(full), "/%s", de->d_name);
            else snprintf(full, sizeof(full), "%s/%s", scan_dirs[s], de->d_name);
            struct stat st;
            if (stat(full, &st) != 0) continue;
            if (S_ISDIR(st.st_mode)) {
                if (want_dirs && nd < 256) dirs[nd++] = strdup(de->d_name);
            } else if (want_files && S_ISREG(st.st_mode)) {
                if (ofn_match_patterns(pat, de->d_name) && nf < 512) files[nf++] = strdup(de->d_name);
            }
        }
        closedir(dp);
    }
    if (nd > 1) qsort(dirs, (size_t)nd, sizeof(char *), ofn_strcasecmp_ptr);
    if (nf > 1) qsort(files, (size_t)nf, sizeof(char *), ofn_strcasecmp_ptr);
    int last_idx = (add_msg == CB_ADDSTRING) ? CB_ERR : LB_ERR;
    for (int i = 0; i < nf; ++i) {
        last_idx = (int)SendMessage(hList, add_msg, 0, (LPARAM)(uintptr_t)files[i]);
        free(files[i]);
    }
    for (int i = 0; i < nd; ++i) {
        char lbl[NAME_MAX + 4];
        snprintf(lbl, sizeof(lbl), "[%s]", dirs[i]);
        last_idx = (int)SendMessage(hList, add_msg, 0, (LPARAM)(uintptr_t)lbl);
        free(dirs[i]);
    }
    return last_idx;
}

void SetWindowRedraw(HWND hwnd, BOOL fRedraw) {
    if (fRedraw && hwnd) InvalidateRect(hwnd, NULL, TRUE);
}

int DlgDirList(HWND hDlg, LPSTR lpPathSpec, int nIDListBox, int nIDStaticPath, UINT uFileType) {
    if (nIDListBox) {
        HWND hList = GetDlgItem(hDlg, nIDListBox);
        if (!hList) return 0;
        SendMessage(hList, LB_RESETCONTENT, 0, 0);
        wyn_lb_dir_fill(hList, uFileType, lpPathSpec ? lpPathSpec : "*.*");
    }
    if (nIDStaticPath) {
        char cwd[PATH_MAX];
        if (getcwd(cwd, sizeof(cwd))) {
            SetDlgItemText(hDlg, nIDStaticPath, cwd);
        }
    }
    return 1;
}

BOOL DlgDirSelect(HWND hDlg, LPSTR lpString, int nIDListBox) {
    if (!lpString) return FALSE;
    lpString[0] = '\0';
    HWND hList = GetDlgItem(hDlg, nIDListBox);
    if (!hList) return FALSE;
    int sel = (int)SendMessage(hList, LB_GETCURSEL, 0, 0);
    if (sel < 0) return FALSE;
    char buf[512];
    if (SendMessage(hList, LB_GETTEXT, (WPARAM)sel, (LPARAM)(uintptr_t)buf) == LB_ERR) {
        return FALSE;
    }
    size_t bl = strlen(buf);
    if (bl >= 2 && buf[0] == '[' && buf[bl - 1] == ']') {
        buf[bl - 1] = '\0';
        strcpy(lpString, buf + 1);
        return TRUE;
    }
    strcpy(lpString, buf);
    return FALSE;
}

/* FindText / ReplaceText / CommDlgExtendedError are provided by compiled sdk/commdlg. */
/* PrintDlg is provided by compiled sdk/commdlg/prnsetup.c. */

BOOL EqualRect(const RECT *a, const RECT *b) {
    return a && b && a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}

BOOL ClipCursor(const RECT *rc) {
    (void)rc;
    return TRUE;
}

HWND ChildWindowFromPoint(HWND hWnd, POINT pt) {
    WynWindow *pw = wyn_get_window(hWnd);
    if (!pw) return 0;
    POINT spt = pt;
    ClientToScreen(hWnd, &spt);
    int pox = 0, poy = 0;
    win_screen_origin(pw, &pox, &poy);
    if (spt.x < pox || spt.x >= pox + pw->w || spt.y < poy || spt.y >= poy + pw->h) {
        return 0;
    }
    HWND best = hWnd;
    for (WynWindow *c = pw->first_child; c; c = c->next_sibling) {
        if (!c->visible) continue;
        int ox = 0, oy = 0;
        win_screen_origin(c, &ox, &oy);
        if (spt.x >= ox && spt.x < ox + c->w && spt.y >= oy && spt.y < oy + c->h) {
            best = c->hwnd;
        }
    }
    return best;
}

/* Shared window-property table (supports both C string and integer-atom keys). */
typedef struct {
    HWND   hwnd;
    char   key[64];
    HANDLE val;
} WynWinProp;

static WynWinProp g_win_props[256];
static int        g_num_win_props = 0;

static void wyn_prop_format_key(LPCSTR lpString, char out[64]) {
    if ((uintptr_t)lpString <= 0xFFFFU) {
        snprintf(out, 64, "#%u", (unsigned)(uintptr_t)lpString);
    } else {
        snprintf(out, 64, "%s", lpString);
    }
}

BOOL SetProp(HWND hWnd, LPCSTR lpString, HANDLE hData) {
    if (!lpString) return FALSE;
    char key[64];
    wyn_prop_format_key(lpString, key);
    for (int i = 0; i < g_num_win_props; ++i) {
        if (g_win_props[i].hwnd == hWnd && strcasecmp(g_win_props[i].key, key) == 0) {
            g_win_props[i].val = hData;
            return TRUE;
        }
    }
    if (g_num_win_props >= (int)(sizeof(g_win_props) / sizeof(g_win_props[0]))) return FALSE;
    g_win_props[g_num_win_props].hwnd = hWnd;
    memcpy(g_win_props[g_num_win_props].key, key, sizeof(key));
    g_win_props[g_num_win_props].val = hData;
    g_num_win_props++;
    return TRUE;
}

HANDLE GetProp(HWND hWnd, LPCSTR lpString) {
    if (!lpString) return 0;
    char key[64];
    wyn_prop_format_key(lpString, key);
    for (int i = 0; i < g_num_win_props; ++i) {
        if (g_win_props[i].hwnd == hWnd && strcasecmp(g_win_props[i].key, key) == 0) {
            return g_win_props[i].val;
        }
    }
    return 0;
}

HANDLE RemoveProp(HWND hWnd, LPCSTR lpString) {
    if (!lpString) return 0;
    char key[64];
    wyn_prop_format_key(lpString, key);
    for (int i = 0; i < g_num_win_props; ++i) {
        if (g_win_props[i].hwnd == hWnd && strcasecmp(g_win_props[i].key, key) == 0) {
            HANDLE v = g_win_props[i].val;
            g_win_props[i] = g_win_props[--g_num_win_props];
            return v;
        }
    }
    return 0;
}

BOOL CopyRect(LPRECT lprcDst, const RECT *lprcSrc) {
    if (!lprcDst || !lprcSrc) return FALSE;
    *lprcDst = *lprcSrc;
    return TRUE;
}

int GetMenuItemCount(HMENU hMenu) {
    WynMenuObj *m = wyn_get_menu_obj(hMenu);
    if (!m) return -1;
    int c = 0;
    for (WynMenuNode *n = m->items; n; n = n->next) c++;
    return c;
}

BOOL ChangeMenu(HMENU hMenu, UINT cmd, LPCSTR lpszNewItem, UINT cmdInsert, UINT flags) {
    if (flags & MF_DELETE) return DeleteMenu(hMenu, cmd, flags);
    if (flags & MF_CHANGE) return ModifyMenu(hMenu, cmd, flags, cmdInsert, lpszNewItem);
    return AppendMenu(hMenu, flags, cmdInsert, lpszNewItem);
}

int GetScrollPos(HWND hWnd, int nBar) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    if (nBar == SB_CTL) nBar = (w->style & SBS_VERT) ? SB_VERT : SB_HORZ;
    return (nBar == SB_HORZ) ? w->sb_hpos : (nBar == SB_VERT) ? w->sb_vpos : 0;
}

BOOL GetScrollRange(HWND hWnd, int nBar, LPINT lpMin, LPINT lpMax) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) {
        if (lpMin) *lpMin = 0;
        if (lpMax) *lpMax = 0;
        return FALSE;
    }
    if (nBar == SB_CTL) nBar = (w->style & SBS_VERT) ? SB_VERT : SB_HORZ;
    if (nBar == SB_HORZ) {
        if (lpMin) *lpMin = w->sb_hmin;
        if (lpMax) *lpMax = w->sb_hmax;
    } else if (nBar == SB_VERT) {
        if (lpMin) *lpMin = w->sb_vmin;
        if (lpMax) *lpMax = w->sb_vmax;
    } else {
        if (lpMin) *lpMin = 0;
        if (lpMax) *lpMax = 0;
    }
    return TRUE;
}

int SetScrollPos(HWND hWnd, int nBar, int nPos, BOOL bRedraw) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return 0;
    if (nBar == SB_CTL) nBar = (w->style & SBS_VERT) ? SB_VERT : SB_HORZ;
    int old = 0;
    if (nBar == SB_HORZ) {
        old = w->sb_hpos;
        if (nPos < w->sb_hmin) nPos = w->sb_hmin;
        if (nPos > w->sb_hmax) nPos = w->sb_hmax;
        w->sb_hpos = nPos;
    } else if (nBar == SB_VERT) {
        old = w->sb_vpos;
        if (nPos < w->sb_vmin) nPos = w->sb_vmin;
        if (nPos > w->sb_vmax) nPos = w->sb_vmax;
        w->sb_vpos = nPos;
    }
    if (bRedraw && g_top_window) g_top_window->needs_paint = 1;
    return old;
}

void SetScrollRange(HWND hWnd, int nBar, int nMin, int nMax, BOOL bRedraw) {
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return;
    if (nBar == SB_CTL) nBar = (w->style & SBS_VERT) ? SB_VERT : SB_HORZ;
    if (nMax < nMin) nMax = nMin;
    WynWindow *par = w->parent ? wyn_get_window(w->parent) : NULL;
    int is_mdi = par && par->wndclass && strcasecmp(par->wndclass->name, "mdiclient") == 0;
    if (nBar == SB_HORZ) {
        w->sb_hmin = nMin;
        w->sb_hmax = nMax;
        if (w->sb_hpos < nMin) w->sb_hpos = nMin;
        if (w->sb_hpos > nMax) w->sb_hpos = nMax;
        if (nMax > nMin) w->style |= WS_HSCROLL;
        else w->style &= ~WS_HSCROLL;
    } else if (nBar == SB_VERT) {
        w->sb_vmin = nMin;
        w->sb_vmax = nMax;
        if (w->sb_vpos < nMin) w->sb_vpos = nMin;
        if (w->sb_vpos > nMax) w->sb_vpos = nMax;
        if (nMax > nMin) w->style |= WS_VSCROLL;
        else w->style &= ~WS_VSCROLL;
    }
    if (is_mdi) mdi_update_client_rect(w);
    if (bRedraw && g_top_window) g_top_window->needs_paint = 1;
}
BOOL ScrollWindow(HWND hWnd, int XAmount, int YAmount, const RECT *lpRect, const RECT *lpClipRect) {
    (void)XAmount; (void)YAmount; (void)lpRect; (void)lpClipRect;
    InvalidateRect(hWnd, NULL, TRUE);
    return TRUE;
}

UINT RegisterWindowMessage(LPCSTR lpString) {
    static char names[64][128];
    static UINT count = 0;
    if (!lpString || !lpString[0]) return 0;
    for (UINT i = 0; i < count; ++i) {
        if (strcasecmp(names[i], lpString) == 0) return 0xC000U + i;
    }
    if (count >= 64) return 0;
    snprintf(names[count], sizeof(names[count]), "%s", lpString);
    return 0xC000U + count++;
}

typedef BOOL (*WynEnumWndProc)(HWND, LPARAM);

BOOL EnumWindows(FARPROC lpEnumFunc, LPARAM lParam) {
    if (!lpEnumFunc) return FALSE;
    WynEnumWndProc fn = (WynEnumWndProc)(void *)lpEnumFunc;
    if (g_top_window && !fn(g_top_window->hwnd, lParam)) return FALSE;
    if (g_modal_dialog && !fn(g_modal_dialog->hwnd, lParam)) return FALSE;
    for (int i = 0; i < 8; ++i) {
        if (g_modeless_dlgs[i] && !fn(g_modeless_dlgs[i]->hwnd, lParam)) return FALSE;
    }
    return TRUE;
}

static BOOL enum_children_rec(WynWindow *parent, WynEnumWndProc fn, LPARAM lParam) {
    if (!parent) return TRUE;
    for (WynWindow *c = parent->first_child; c; c = c->next_sibling) {
        if (!fn(c->hwnd, lParam)) return FALSE;
        if (c->first_child && !enum_children_rec(c, fn, lParam)) return FALSE;
    }
    return TRUE;
}

BOOL EnumChildWindows(HWND hWndParent, FARPROC lpEnumFunc, LPARAM lParam) {
    if (!lpEnumFunc) return FALSE;
    WynWindow *p = hWndParent ? wyn_get_window(hWndParent) : g_top_window;
    if (!p) return FALSE;
    return enum_children_rec(p, (WynEnumWndProc)(void *)lpEnumFunc, lParam);
}

static BYTE g_kb_state[256];
static int  g_kb_override[256];

void GetKeyboardState(BYTE *lpKeyState) {
    if (!lpKeyState) return;
    for (int vk = 0; vk < 256; ++vk) {
        if (g_kb_override[vk]) {
            lpKeyState[vk] = g_kb_state[vk];
        } else {
            int ks = wyn_be_get_key_state(vk);
            lpKeyState[vk] = (BYTE)(((ks & 0x8000) ? 0x80 : 0) | ((ks & 1) ? 0x01 : 0));
        }
    }
}

void SetKeyboardState(const BYTE *lpKeyState) {
    if (!lpKeyState) {
        memset(g_kb_override, 0, sizeof(g_kb_override));
        return;
    }
    for (int vk = 0; vk < 256; ++vk) {
        g_kb_state[vk] = lpKeyState[vk];
        g_kb_override[vk] = 1;
    }
}

BOOL FlashWindow(HWND hWnd, BOOL bInvert) {
    static HWND s_flashed_hwnd = 0;
    static int  s_flashed_state = 0;
    WynWindow *w = wyn_get_window(hWnd);
    if (!w) return FALSE;
    BOOL prev = (s_flashed_hwnd == hWnd) ? (s_flashed_state ? TRUE : FALSE) : FALSE;
    if (bInvert) {
        s_flashed_hwnd = hWnd;
        s_flashed_state = !prev;
    } else if (s_flashed_hwnd == hWnd) {
        s_flashed_state = 0;
    }
    InvalidateRect(hWnd, NULL, TRUE);
    return prev;
}
