#include <stdlib.h>
#include "wyn_internal.h"

#define WYN_MAX_HANDLES 0xF000U

typedef struct HandleSlot {
    WynObjType type;
    void      *ptr;
} HandleSlot;

static HandleSlot g_slots[WYN_MAX_HANDLES];
static uint32_t   g_next_hint = 1;

HANDLE wyn_handle_alloc(WynObjType type, void *ptr) {
    if (!ptr || type == WYN_OBJ_NONE) {
        return 0;
    }
    for (uint32_t i = 0; i < WYN_MAX_HANDLES - 1; ++i) {
        uint32_t idx = ((g_next_hint - 1 + i) % (WYN_MAX_HANDLES - 1)) + 1;
        if (g_slots[idx].type == WYN_OBJ_NONE) {
            g_slots[idx].type = type;
            g_slots[idx].ptr = ptr;
            g_next_hint = (idx % (WYN_MAX_HANDLES - 1)) + 1;
            return (HANDLE)idx;
        }
    }
    return 0;
}

void *wyn_handle_get(HANDLE h, WynObjType expected_type) {
    if (h == 0 || h >= WYN_MAX_HANDLES) {
        return NULL;
    }
    if (g_slots[h].type != expected_type) {
        return NULL;
    }
    return g_slots[h].ptr;
}

WynObjType wyn_handle_type(HANDLE h) {
    if (h == 0 || h >= WYN_MAX_HANDLES) {
        return WYN_OBJ_NONE;
    }
    return g_slots[h].type;
}

void wyn_handle_free(HANDLE h) {
    if (h == 0 || h >= WYN_MAX_HANDLES) {
        return;
    }
    g_slots[h].type = WYN_OBJ_NONE;
    g_slots[h].ptr = NULL;
}
