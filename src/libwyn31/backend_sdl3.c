#define _POSIX_C_SOURCE 200809L

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wyn_backend.h"

static SDL_Window   *g_window = NULL;
static SDL_Renderer *g_renderer = NULL;
static SDL_Texture  *g_texture = NULL;
static int           g_tex_w = 0;
static int           g_tex_h = 0;

static SDL_Window   *g_dlg_window = NULL;
static SDL_Renderer *g_dlg_renderer = NULL;
static SDL_Texture  *g_dlg_texture = NULL;
static int           g_dlg_tex_w = 0;
static int           g_dlg_tex_h = 0;

#define WYN_MAX_MODELESS_DLGS 8

typedef struct WynBeModelessDlg {
    SDL_Window   *window;
    SDL_Renderer *renderer;
    SDL_Texture  *texture;
    int           tex_w;
    int           tex_h;
} WynBeModelessDlg;

static WynBeModelessDlg g_mdlgs[WYN_MAX_MODELESS_DLGS];

static int           g_dumped = 0;
static int           g_quit_requested = 0;
static SDL_Cursor   *g_cursors[5] = { NULL, NULL, NULL, NULL, NULL };
static int           g_last_cursor_mode = 0;

int wyn_be_init(void) {
    /* Route window close purely through Win3.1 WM_CLOSE (e.g. progman Exit Windows dialog). */
    SDL_SetHint(SDL_HINT_QUIT_ON_LAST_WINDOW_CLOSE, "0");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "[sdl3] SDL_Init failed: %s\n", SDL_GetError());
        return -1;
    }
    return 0;
}

void wyn_be_shutdown(void) {
    for (int i = 0; i < WYN_MAX_MODELESS_DLGS; ++i) {
        wyn_be_destroy_modeless_dialog(i);
    }
    wyn_be_destroy_dialog();
    for (int i = 0; i < 5; ++i) {
        if (g_cursors[i]) { SDL_DestroyCursor(g_cursors[i]); g_cursors[i] = NULL; }
    }
    g_last_cursor_mode = 0;
    if (g_texture)  { SDL_DestroyTexture(g_texture); g_texture = NULL; }
    if (g_renderer) { SDL_DestroyRenderer(g_renderer); g_renderer = NULL; }
    if (g_window)   { SDL_DestroyWindow(g_window); g_window = NULL; }
    SDL_Quit();
}

int wyn_be_create_window(const char *title, int width, int height, int resizable) {
    if (g_window) wyn_be_destroy_window();
    SDL_WindowFlags flags = resizable ? SDL_WINDOW_RESIZABLE : 0;
    g_window = SDL_CreateWindow(title ? title : "Wynland", width, height, flags);
    if (!g_window) {
        fprintf(stderr, "[sdl3] SDL_CreateWindow failed: %s\n", SDL_GetError());
        return -1;
    }
    g_renderer = SDL_CreateRenderer(g_window, NULL);
    if (!g_renderer) {
        fprintf(stderr, "[sdl3] SDL_CreateRenderer failed: %s\n", SDL_GetError());
        return -1;
    }
    SDL_StartTextInput(g_window);
    return 0;
}

void wyn_be_destroy_window(void) {
    if (g_texture)  { SDL_DestroyTexture(g_texture); g_texture = NULL; g_tex_w = 0; g_tex_h = 0; }
    if (g_renderer) { SDL_DestroyRenderer(g_renderer); g_renderer = NULL; }
    if (g_window)   { SDL_DestroyWindow(g_window); g_window = NULL; }
}

void wyn_be_set_title(const char *title) {
    if (g_window && title) SDL_SetWindowTitle(g_window, title);
}

void wyn_be_resize_window(int width, int height) {
    if (g_window) SDL_SetWindowSize(g_window, width, height);
}

void wyn_be_set_icon_rgba(const uint32_t *argb, int w, int h) {
    if (!g_window || !argb || w <= 0 || h <= 0) return;
    SDL_Surface *surf = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ARGB8888, (void *)argb, w * 4);
    if (surf) {
        SDL_SetWindowIcon(g_window, surf);
        SDL_DestroySurface(surf);
    }
}

void wyn_be_show_window(int show) {
    if (!g_window) return;
    if (show) SDL_ShowWindow(g_window);
    else SDL_HideWindow(g_window);
}

void wyn_be_get_screen_size(int *w, int *h) {
    SDL_DisplayID id = SDL_GetPrimaryDisplay();
    const SDL_DisplayMode *dm = id ? SDL_GetCurrentDisplayMode(id) : NULL;
    if (w) *w = dm ? dm->w : 1024;
    if (h) *h = dm ? dm->h : 768;
}

static void maybe_dump_frame(const uint32_t *argb, int w, int h, int stride_bytes) {
    const char *dump_path = getenv("WYN_DUMP_FRAME");
    if (!dump_path || !dump_path[0]) return;
    if (g_dumped && !getenv("WYN_DUMP_LAST")) return;
    g_dumped = 1;
    /* Write a minimal top-down 24-bit PPM (zero extra deps, universally viewable). */
    FILE *fp = fopen(dump_path, "wb");
    if (!fp) return;
    fprintf(fp, "P6\n%d %d\n255\n", w, h);
    for (int y = 0; y < h; ++y) {
        const uint32_t *row = (const uint32_t *)((const uint8_t *)argb + (size_t)y * (size_t)stride_bytes);
        for (int x = 0; x < w; ++x) {
            uint32_t px = row[x];
            unsigned char rgb[3] = {
                (unsigned char)((px >> 16) & 0xFFU),
                (unsigned char)((px >> 8) & 0xFFU),
                (unsigned char)(px & 0xFFU),
            };
            fwrite(rgb, 1, 3, fp);
        }
    }
    fclose(fp);
    if (getenv("WYN_EXIT_AFTER_DUMP")) {
        g_quit_requested = 1;
    }
}

void wyn_be_present(const uint32_t *argb, int w, int h, int stride_bytes) {
    if (!g_renderer || !argb || w <= 0 || h <= 0) return;
    if (!g_texture || g_tex_w != w || g_tex_h != h) {
        if (g_texture) SDL_DestroyTexture(g_texture);
        g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ARGB8888,
                                      SDL_TEXTUREACCESS_STREAMING, w, h);
        SDL_SetTextureScaleMode(g_texture, SDL_SCALEMODE_NEAREST);
        g_tex_w = w;
        g_tex_h = h;
    }
    SDL_UpdateTexture(g_texture, NULL, argb, stride_bytes);
    SDL_RenderClear(g_renderer);
    SDL_RenderTexture(g_renderer, g_texture, NULL, NULL);
    SDL_RenderPresent(g_renderer);
    maybe_dump_frame(argb, w, h, stride_bytes);
}

int wyn_be_create_dialog(const char *title, int width, int height) {
    wyn_be_destroy_dialog();
    g_dlg_window = SDL_CreateWindow(title ? title : "Dialog", width, height, 0);
    if (!g_dlg_window) {
        fprintf(stderr, "[sdl3] SDL_CreateWindow(dialog) failed: %s\n", SDL_GetError());
        return -1;
    }
    if (g_window) {
        SDL_SetWindowParent(g_dlg_window, g_window);
        SDL_SetWindowModal(g_dlg_window, true);
    }
    g_dlg_renderer = SDL_CreateRenderer(g_dlg_window, NULL);
    if (!g_dlg_renderer) {
        SDL_DestroyWindow(g_dlg_window);
        g_dlg_window = NULL;
        return -1;
    }
    SDL_StartTextInput(g_dlg_window);
    SDL_ShowWindow(g_dlg_window);
    return 0;
}

void wyn_be_destroy_dialog(void) {
    if (g_dlg_texture)  { SDL_DestroyTexture(g_dlg_texture); g_dlg_texture = NULL; g_dlg_tex_w = 0; g_dlg_tex_h = 0; }
    if (g_dlg_renderer) { SDL_DestroyRenderer(g_dlg_renderer); g_dlg_renderer = NULL; }
    if (g_dlg_window)   { SDL_DestroyWindow(g_dlg_window); g_dlg_window = NULL; }
}

void wyn_be_set_dialog_title(const char *title) {
    if (g_dlg_window && title) SDL_SetWindowTitle(g_dlg_window, title);
}

void wyn_be_resize_dialog(int width, int height) {
    if (g_dlg_window && width > 0 && height > 0) SDL_SetWindowSize(g_dlg_window, width, height);
}

void wyn_be_present_dialog(const uint32_t *argb, int w, int h, int stride_bytes) {
    if (!g_dlg_renderer || !argb || w <= 0 || h <= 0) return;
    if (!g_dlg_texture || g_dlg_tex_w != w || g_dlg_tex_h != h) {
        if (g_dlg_texture) SDL_DestroyTexture(g_dlg_texture);
        g_dlg_texture = SDL_CreateTexture(g_dlg_renderer, SDL_PIXELFORMAT_ARGB8888,
                                          SDL_TEXTUREACCESS_STREAMING, w, h);
        SDL_SetTextureScaleMode(g_dlg_texture, SDL_SCALEMODE_NEAREST);
        g_dlg_tex_w = w;
        g_dlg_tex_h = h;
    }
    SDL_UpdateTexture(g_dlg_texture, NULL, argb, stride_bytes);
    SDL_RenderClear(g_dlg_renderer);
    SDL_RenderTexture(g_dlg_renderer, g_dlg_texture, NULL, NULL);
    SDL_RenderPresent(g_dlg_renderer);
    if (!g_window) {
        maybe_dump_frame(argb, w, h, stride_bytes);
    }
}

int wyn_be_create_modeless_dialog(int slot, const char *title, int width, int height) {
    if (slot < 0 || slot >= WYN_MAX_MODELESS_DLGS) return -1;
    wyn_be_destroy_modeless_dialog(slot);
    SDL_Window *win = SDL_CreateWindow(title ? title : "Dialog", width, height, 0);
    if (!win) {
        fprintf(stderr, "[sdl3] SDL_CreateWindow(modeless) failed: %s\n", SDL_GetError());
        return -1;
    }
    if (g_window) {
        SDL_SetWindowParent(win, g_window);
        SDL_SetWindowModal(win, false);
    }
    SDL_Renderer *ren = SDL_CreateRenderer(win, NULL);
    if (!ren) {
        SDL_DestroyWindow(win);
        return -1;
    }
    g_mdlgs[slot].window = win;
    g_mdlgs[slot].renderer = ren;
    SDL_StartTextInput(win);
    SDL_ShowWindow(win);
    return 0;
}

void wyn_be_destroy_modeless_dialog(int slot) {
    if (slot < 0 || slot >= WYN_MAX_MODELESS_DLGS) return;
    WynBeModelessDlg *m = &g_mdlgs[slot];
    if (m->texture)  { SDL_DestroyTexture(m->texture); m->texture = NULL; m->tex_w = 0; m->tex_h = 0; }
    if (m->renderer) { SDL_DestroyRenderer(m->renderer); m->renderer = NULL; }
    if (m->window)   { SDL_DestroyWindow(m->window); m->window = NULL; }
}

void wyn_be_show_modeless_dialog(int slot, int show) {
    if (slot < 0 || slot >= WYN_MAX_MODELESS_DLGS || !g_mdlgs[slot].window) return;
    if (show) SDL_ShowWindow(g_mdlgs[slot].window);
    else SDL_HideWindow(g_mdlgs[slot].window);
}

void wyn_be_set_modeless_dialog_title(int slot, const char *title) {
    if (slot < 0 || slot >= WYN_MAX_MODELESS_DLGS || !g_mdlgs[slot].window || !title) return;
    SDL_SetWindowTitle(g_mdlgs[slot].window, title);
}

void wyn_be_resize_modeless_dialog(int slot, int width, int height) {
    if (slot < 0 || slot >= WYN_MAX_MODELESS_DLGS || !g_mdlgs[slot].window) return;
    if (width > 0 && height > 0) SDL_SetWindowSize(g_mdlgs[slot].window, width, height);
}

void wyn_be_present_modeless_dialog(int slot, const uint32_t *argb, int w, int h, int stride_bytes) {
    if (slot < 0 || slot >= WYN_MAX_MODELESS_DLGS) return;
    WynBeModelessDlg *m = &g_mdlgs[slot];
    if (!m->renderer || !argb || w <= 0 || h <= 0) return;
    if (!m->texture || m->tex_w != w || m->tex_h != h) {
        if (m->texture) SDL_DestroyTexture(m->texture);
        m->texture = SDL_CreateTexture(m->renderer, SDL_PIXELFORMAT_ARGB8888,
                                       SDL_TEXTUREACCESS_STREAMING, w, h);
        SDL_SetTextureScaleMode(m->texture, SDL_SCALEMODE_NEAREST);
        m->tex_w = w;
        m->tex_h = h;
    }
    SDL_UpdateTexture(m->texture, NULL, argb, stride_bytes);
    SDL_RenderClear(m->renderer);
    SDL_RenderTexture(m->renderer, m->texture, NULL, NULL);
    SDL_RenderPresent(m->renderer);
}

static unsigned int map_sdl_key(SDL_Keycode key) {
    switch (key) {
        case SDLK_ESCAPE:    return VK_ESCAPE;
        case SDLK_RETURN:    return VK_RETURN;
        case SDLK_TAB:       return VK_TAB;
        case SDLK_BACKSPACE: return VK_BACK;
        case SDLK_DELETE:    return VK_DELETE;
        case SDLK_SPACE:     return VK_SPACE;
        case SDLK_LEFT:      return VK_LEFT;
        case SDLK_RIGHT:     return VK_RIGHT;
        case SDLK_UP:        return VK_UP;
        case SDLK_DOWN:      return VK_DOWN;
        case SDLK_F1:        return VK_F1;
        case SDLK_F2:        return VK_F2;
        case SDLK_F3:        return VK_F3;
        case SDLK_F4:        return VK_F4;
        case SDLK_F5:        return VK_F5;
        case SDLK_F6:        return VK_F6;
        case SDLK_F7:        return VK_F7;
        case SDLK_F8:        return VK_F8;
        case SDLK_F9:        return VK_F9;
        case SDLK_F10:       return VK_F10;
        case SDLK_F11:       return VK_F11;
        case SDLK_F12:       return VK_F12;
        default:
            if (key >= 'a' && key <= 'z') return (unsigned int)(key - 'a' + 'A');
            if (key < 128) return (unsigned int)key;
            return 0;
    }
}

static int current_mods(void) {
    SDL_Keymod m = SDL_GetModState();
    int out = 0;
    if (m & SDL_KMOD_SHIFT) out |= MK_SHIFT;
    if (m & SDL_KMOD_CTRL)  out |= MK_CONTROL;
    return out;
}

static int is_dlg_win_id(SDL_WindowID wid) {
    return g_dlg_window && wid != 0 && wid == SDL_GetWindowID(g_dlg_window);
}

static int find_mdlg_slot(SDL_WindowID wid) {
    if (wid == 0) return -1;
    for (int i = 0; i < WYN_MAX_MODELESS_DLGS; ++i) {
        if (g_mdlgs[i].window && SDL_GetWindowID(g_mdlgs[i].window) == wid) return i;
    }
    return -1;
}

static int convert_event(const SDL_Event *sev, WynBackendEvent *out) {
    memset(out, 0, sizeof(*out));
    out->modeless_slot = -1;
    switch (sev->type) {
        case SDL_EVENT_QUIT:
            out->type = WYN_BE_QUIT;
            return 1;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            out->type = WYN_BE_QUIT;
            out->is_dialog = is_dlg_win_id(sev->window.windowID);
            out->modeless_slot = find_mdlg_slot(sev->window.windowID);
            return 1;
        case SDL_EVENT_WINDOW_EXPOSED:
            out->type = WYN_BE_EXPOSE;
            out->is_dialog = is_dlg_win_id(sev->window.windowID);
            out->modeless_slot = find_mdlg_slot(sev->window.windowID);
            return 1;
        case SDL_EVENT_WINDOW_RESIZED:
            out->type = WYN_BE_RESIZE;
            out->is_dialog = is_dlg_win_id(sev->window.windowID);
            out->modeless_slot = find_mdlg_slot(sev->window.windowID);
            out->width = sev->window.data1;
            out->height = sev->window.data2;
            return 1;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            out->type = WYN_BE_FOCUS_IN;
            out->is_dialog = is_dlg_win_id(sev->window.windowID);
            out->modeless_slot = find_mdlg_slot(sev->window.windowID);
            return 1;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            out->type = WYN_BE_FOCUS_OUT;
            out->is_dialog = is_dlg_win_id(sev->window.windowID);
            out->modeless_slot = find_mdlg_slot(sev->window.windowID);
            return 1;
        case SDL_EVENT_MOUSE_MOTION:
            out->type = WYN_BE_MOUSE_MOVE;
            out->is_dialog = is_dlg_win_id(sev->motion.windowID);
            out->modeless_slot = find_mdlg_slot(sev->motion.windowID);
            out->x = (int)sev->motion.x;
            out->y = (int)sev->motion.y;
            out->mods = current_mods();
            if (sev->motion.state & SDL_BUTTON_LMASK) out->mods |= MK_LBUTTON;
            if (sev->motion.state & SDL_BUTTON_RMASK) out->mods |= MK_RBUTTON;
            if (sev->motion.state & SDL_BUTTON_MMASK) out->mods |= MK_MBUTTON;
            return 1;
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            out->type = (sev->button.clicks >= 2 && sev->button.button == SDL_BUTTON_LEFT)
                      ? WYN_BE_MOUSE_DBLCLK : WYN_BE_MOUSE_DOWN;
            out->is_dialog = is_dlg_win_id(sev->button.windowID);
            out->modeless_slot = find_mdlg_slot(sev->button.windowID);
            out->x = (int)sev->button.x;
            out->y = (int)sev->button.y;
            out->button = (sev->button.button == SDL_BUTTON_RIGHT) ? 3
                        : (sev->button.button == SDL_BUTTON_MIDDLE) ? 2 : 1;
            out->mods = current_mods();
            return 1;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            out->type = WYN_BE_MOUSE_UP;
            out->is_dialog = is_dlg_win_id(sev->button.windowID);
            out->modeless_slot = find_mdlg_slot(sev->button.windowID);
            out->x = (int)sev->button.x;
            out->y = (int)sev->button.y;
            out->button = (sev->button.button == SDL_BUTTON_RIGHT) ? 3
                        : (sev->button.button == SDL_BUTTON_MIDDLE) ? 2 : 1;
            out->mods = current_mods();
            return 1;
        case SDL_EVENT_KEY_DOWN:
            out->type = WYN_BE_KEY_DOWN;
            out->is_dialog = is_dlg_win_id(sev->key.windowID);
            out->modeless_slot = find_mdlg_slot(sev->key.windowID);
            out->vk = map_sdl_key(sev->key.key);
            out->mods = current_mods();
            return out->vk != 0;
        case SDL_EVENT_TEXT_INPUT:
            out->type = WYN_BE_TEXT;
            out->is_dialog = is_dlg_win_id(sev->text.windowID);
            out->modeless_slot = find_mdlg_slot(sev->text.windowID);
            snprintf(out->text, sizeof(out->text), "%s", sev->text.text);
            return 1;
        default:
            return 0;
    }
}

int wyn_be_poll_event(WynBackendEvent *ev) {
    if (g_quit_requested) {
        g_quit_requested = 0;
        memset(ev, 0, sizeof(*ev));
        ev->type = WYN_BE_QUIT;
        return 1;
    }
    SDL_Event sev;
    while (SDL_PollEvent(&sev)) {
        if (convert_event(&sev, ev)) return 1;
    }
    return 0;
}

int wyn_be_wait_event(WynBackendEvent *ev, int timeout_ms) {
    if (g_quit_requested) {
        g_quit_requested = 0;
        memset(ev, 0, sizeof(*ev));
        ev->type = WYN_BE_QUIT;
        return 1;
    }
    SDL_Event sev;
    if (SDL_WaitEventTimeout(&sev, timeout_ms)) {
        return convert_event(&sev, ev);
    }
    return 0;
}

void wyn_be_beep(void) {
    /* Audio synth via PipeWire/SDL3 arrives in M4. */
}

void wyn_be_set_cursor(int mode) {
    if (mode < 0 || mode >= 5) mode = 0;
    if (mode == g_last_cursor_mode) return;
    if (!g_cursors[mode]) {
        static const SDL_SystemCursor map[5] = {
            SDL_SYSTEM_CURSOR_DEFAULT,
            SDL_SYSTEM_CURSOR_EW_RESIZE,
            SDL_SYSTEM_CURSOR_NS_RESIZE,
            SDL_SYSTEM_CURSOR_NWSE_RESIZE,
            SDL_SYSTEM_CURSOR_NESW_RESIZE,
        };
        g_cursors[mode] = SDL_CreateSystemCursor(map[mode]);
    }
    if (g_cursors[mode]) {
        SDL_SetCursor(g_cursors[mode]);
        g_last_cursor_mode = mode;
    }
}

int wyn_be_get_clipboard_text(char *buf, size_t buf_sz) {
    if (!buf || buf_sz == 0) return 0;
    buf[0] = '\0';
    char *txt = SDL_GetClipboardText();
    if (!txt) return 0;
    snprintf(buf, buf_sz, "%s", txt);
    SDL_free(txt);
    return buf[0] != '\0';
}

int wyn_be_set_clipboard_text(const char *text) {
    return SDL_SetClipboardText(text ? text : "") ? 1 : 0;
}

int wyn_be_get_key_state(int vk) {
    SDL_Keymod m = SDL_GetModState();
    if (vk == VK_SHIFT)   return (m & SDL_KMOD_SHIFT) ? 0x8000 : 0;
    if (vk == VK_CONTROL) return (m & SDL_KMOD_CTRL)  ? 0x8000 : 0;
    if (vk == VK_MENU)    return (m & SDL_KMOD_ALT)   ? 0x8000 : 0;
    if (vk == VK_CAPITAL) return (m & SDL_KMOD_CAPS)  ? 0x0001 : 0;
    if (vk == VK_NUMLOCK) return (m & SDL_KMOD_NUM)   ? 0x0001 : 0;
    return 0;
}
