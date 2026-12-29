#ifndef WYN_RESOURCES_H
#define WYN_RESOURCES_H

#include <stddef.h>
#include <stdint.h>
#include "windows.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct WynRawResource {
    WORD        type;      /* RT_* integer ID (e.g. 2 = RT_BITMAP, 3 = RT_ICON, 1 = RT_CURSOR) */
    WORD        id;        /* 0 if named */
    const char *name;      /* NULL if integer ID */
    uint8_t    *data;      /* Mutable buffer (Win3.1 apps mutate DIB palettes in place) */
    size_t      size;
} WynRawResource;

typedef struct WynStringResource {
    UINT        id;
    const char *text;
} WynStringResource;

typedef struct WynMenuItemDef {
    const char *text;      /* NULL for SEPARATOR */
    UINT        id;        /* command ID (0 for popup/separator) */
    UINT        flags;     /* MF_POPUP, MF_SEPARATOR, MF_GRAYED, MF_CHECKED, ... */
    size_t      child_start;
    size_t      child_count;
} WynMenuItemDef;

typedef struct WynMenuResource {
    WORD                  id;
    const char           *name;
    const WynMenuItemDef *items;
    size_t                item_count;
    size_t                root_start;
    size_t                root_count;
} WynMenuResource;

typedef struct WynAccelResource {
    WORD         id;
    const char  *name;
    const ACCEL *entries;
    size_t       entry_count;
} WynAccelResource;

typedef struct WynDialogItemDef {
    const char *class_name; /* "button", "static", "edit", "listbox", "combobox", "scrollbar" */
    const char *text;
    int         id;
    DWORD       style;
    int         x;
    int         y;
    int         cx;
    int         cy;
} WynDialogItemDef;

typedef struct WynDialogResource {
    WORD                    id;
    const char             *name;
    const char             *class_name; /* NULL for default "#32770" */
    const char             *caption;
    DWORD                   style;
    int                     x;
    int                     y;
    int                     cx;
    int                     cy;
    int                     font_size;
    const char             *font_name;
    const WynDialogItemDef *items;
    size_t                  item_count;
} WynDialogResource;

typedef struct WynResourceTable {
    const WynRawResource    *raw;
    size_t                   raw_count;
    const WynStringResource *strings;
    size_t                   string_count;
    const WynMenuResource   *menus;
    size_t                   menu_count;
    const WynAccelResource  *accels;
    size_t                   accel_count;
    const WynDialogResource *dialogs;
    size_t                   dialog_count;
} WynResourceTable;

void wyn_register_resources(const WynResourceTable *table);
const WynResourceTable *wyn_get_resources(void);

#ifdef __cplusplus
}
#endif

#endif /* WYN_RESOURCES_H */
