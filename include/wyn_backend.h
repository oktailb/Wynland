#ifndef WYN_BACKEND_H
#define WYN_BACKEND_H

#include <stdint.h>
#include "windows.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum WynBackendEventType {
    WYN_BE_NONE = 0,
    WYN_BE_QUIT,
    WYN_BE_MOUSE_MOVE,
    WYN_BE_MOUSE_DOWN,
    WYN_BE_MOUSE_UP,
    WYN_BE_MOUSE_DBLCLK,
    WYN_BE_KEY_DOWN,
    WYN_BE_KEY_UP,
    WYN_BE_TEXT,
    WYN_BE_EXPOSE,
    WYN_BE_RESIZE,
    WYN_BE_FOCUS_IN,
    WYN_BE_FOCUS_OUT,
} WynBackendEventType;

typedef struct WynBackendEvent {
    WynBackendEventType type;
    int                 is_dialog;     /* 1 if event belongs to modal dialog window */
    int                 modeless_slot; /* -1 normally, 0..7 for modeless dialog window */
    int                 x;
    int                 y;
    int                 button;   /* 1=left, 2=middle, 3=right */
    int                 mods;     /* MK_SHIFT | MK_CONTROL */
    unsigned int        vk;       /* VK_* or ASCII uppercase */
    char                text[16]; /* UTF-8 / ASCII text input */
    int                 width;
    int                 height;
} WynBackendEvent;

int  wyn_be_init(void);
void wyn_be_shutdown(void);

int  wyn_be_create_window(const char *title, int width, int height, int resizable);
void wyn_be_destroy_window(void);
void wyn_be_set_title(const char *title);
void wyn_be_resize_window(int width, int height);
void wyn_be_set_icon_rgba(const uint32_t *argb, int w, int h);
void wyn_be_show_window(int show);
void wyn_be_get_screen_size(int *w, int *h);

/* Upload a top-down ARGB32 (Cairo FORMAT_ARGB32) buffer to the display surface. */
void wyn_be_present(const uint32_t *argb, int w, int h, int stride_bytes);

/* Secondary modal dialog window (prevents clipping inside narrow apps like winmine). */
int  wyn_be_create_dialog(const char *title, int width, int height);
void wyn_be_destroy_dialog(void);
void wyn_be_set_dialog_title(const char *title);
void wyn_be_resize_dialog(int width, int height);
void wyn_be_present_dialog(const uint32_t *argb, int w, int h, int stride_bytes);

/* Secondary modeless dialog windows (non-modal, floating above parent window). */
int  wyn_be_create_modeless_dialog(int slot, const char *title, int width, int height);
void wyn_be_destroy_modeless_dialog(int slot);
void wyn_be_show_modeless_dialog(int slot, int show);
void wyn_be_set_modeless_dialog_title(int slot, const char *title);
void wyn_be_resize_modeless_dialog(int slot, int width, int height);
void wyn_be_present_modeless_dialog(int slot, const uint32_t *argb, int w, int h, int stride_bytes);

/* Poll one event (returns 1 if event filled) or wait up to timeout_ms. */
int  wyn_be_wait_event(WynBackendEvent *ev, int timeout_ms);
int  wyn_be_poll_event(WynBackendEvent *ev);

void wyn_be_beep(void);
void wyn_be_set_cursor(int mode); /* 0=default, 1=EW, 2=NS, 3=NWSE, 4=NESW */
int  wyn_be_get_clipboard_text(char *buf, size_t buf_sz);
int  wyn_be_set_clipboard_text(const char *text);
int  wyn_be_get_key_state(int vk);

#ifdef __cplusplus
}
#endif

#endif /* WYN_BACKEND_H */
