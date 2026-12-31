#include <cairo-ft.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "wyn_internal.h"

/* FreeType / Cairo TrueType font cache (loads real Win3.1 TTFs when present). */
static FT_Library g_ft_lib = NULL;

typedef struct TtfCacheEntry {
    char              file[64];
    FT_Face           ft_face;
    cairo_font_face_t *cairo_face;
    int               is_symbol;
} TtfCacheEntry;

static TtfCacheEntry g_ttf_cache[16];
static int           g_ttf_count = 0;

static const char *resolve_ttf_filename(const char *family, int bold, int italic, int *out_symbol) {
    if (out_symbol) *out_symbol = 0;
    if (!family || !family[0]) return NULL;
    if (strcasecmp(family, "Wingdings") == 0) {
        if (out_symbol) *out_symbol = 1;
        return "wingding.ttf";
    }
    if (strcasecmp(family, "Symbol") == 0) {
        if (out_symbol) *out_symbol = 1;
        return "symbol.ttf";
    }
    if (strcasecmp(family, "Arial") == 0 || strcasecmp(family, "Helv") == 0 ||
        strcasecmp(family, "MS Sans Serif") == 0) {
        if (bold && italic) return "arialbi.ttf";
        if (bold) return "arialbd.ttf";
        if (italic) return "ariali.ttf";
        return "arial.ttf";
    }
    if (strcasecmp(family, "Courier") == 0 || strcasecmp(family, "Courier New") == 0 ||
        strcasecmp(family, "Fixedsys") == 0) {
        if (bold && italic) return "courbi.ttf";
        if (bold) return "courbd.ttf";
        if (italic) return "couri.ttf";
        return "cour.ttf";
    }
    if (strcasecmp(family, "Times") == 0 || strcasecmp(family, "Times New Roman") == 0) {
        if (bold && italic) return "timesbi.ttf";
        if (bold) return "timesbd.ttf";
        if (italic) return "timesi.ttf";
        return "times.ttf";
    }
    return NULL;
}

static TtfCacheEntry *load_ttf_entry(const char *filename, int is_symbol) {
    if (!filename) return NULL;
    for (int i = 0; i < g_ttf_count; ++i) {
        if (strcasecmp(g_ttf_cache[i].file, filename) == 0) {
            return &g_ttf_cache[i];
        }
    }
    if (g_ttf_count >= 16) return NULL;
    if (!g_ft_lib) {
        if (FT_Init_FreeType(&g_ft_lib) != 0) return NULL;
    }

    char path[1024];
    path[0] = '\0';
    const char *dirs[] = {
        "build/extracted/win31/core/fonts/truetype",
        "/usr/share/wynland/fonts",
        NULL
    };
    for (int i = 0; dirs[i]; ++i) {
        snprintf(path, sizeof(path), "%s/%s", dirs[i], filename);
        FILE *t = fopen(path, "rb");
        if (t) { fclose(t); break; }
        path[0] = '\0';
    }
    if (!path[0]) {
        const char *self = wyn_get_app_exe_path();
        if (self && self[0]) {
            char dir[512];
            snprintf(dir, sizeof(dir), "%s", self);
            char *sl = strrchr(dir, '/');
            if (sl) {
                *sl = '\0';
                snprintf(path, sizeof(path), "%s/../../build/extracted/win31/core/fonts/truetype/%s", dir, filename);
                FILE *t = fopen(path, "rb");
                if (t) fclose(t);
                else path[0] = '\0';
            }
        }
    }
    if (!path[0]) return NULL;

    FT_Face face = NULL;
    if (FT_New_Face(g_ft_lib, path, 0, &face) != 0) return NULL;
    if (is_symbol) {
        FT_Select_Charmap(face, FT_ENCODING_MS_SYMBOL);
    }
    cairo_font_face_t *cface = cairo_ft_font_face_create_for_ft_face(face, 0);
    TtfCacheEntry *e = &g_ttf_cache[g_ttf_count++];
    snprintf(e->file, sizeof(e->file), "%s", filename);
    e->ft_face = face;
    e->cairo_face = cface;
    e->is_symbol = is_symbol;
    return e;
}

/* Stock objects table. */
static HBRUSH g_stock_brushes[6];
static HPEN   g_stock_pens[3];
static HFONT  g_stock_fonts[8];
static int    g_gdi_initialized = 0;

void wyn_colorref_to_rgb(COLORREF cr, double *r, double *g, double *b) {
    *r = (double)GetRValue(cr) / 255.0;
    *g = (double)GetGValue(cr) / 255.0;
    *b = (double)GetBValue(cr) / 255.0;
}

static uint32_t colorref_to_argb(COLORREF cr) {
    return 0xFF000000U
         | ((uint32_t)GetRValue(cr) << 16)
         | ((uint32_t)GetGValue(cr) << 8)
         | ((uint32_t)GetBValue(cr));
}

static COLORREF argb_to_colorref(uint32_t argb) {
    return RGB((argb >> 16) & 0xFFU, (argb >> 8) & 0xFFU, argb & 0xFFU);
}

static HPEN alloc_stock_pen(int style, COLORREF color) {
    WynPenObj *p = calloc(1, sizeof(*p));
    p->style = style;
    p->width = 1;
    p->color = color;
    p->is_stock = 1;
    return wyn_handle_alloc(WYN_OBJ_PEN, p);
}

static HBRUSH alloc_stock_brush(int style, COLORREF color) {
    WynBrushObj *b = calloc(1, sizeof(*b));
    b->style = style;
    b->color = color;
    b->is_stock = 1;
    return wyn_handle_alloc(WYN_OBJ_BRUSH, b);
}

static HFONT alloc_stock_font(const char *family, int px, int bold) {
    WynFontObj *f = calloc(1, sizeof(*f));
    snprintf(f->family, sizeof(f->family), "%s", family);
    f->pixel_size = px;
    f->bold = bold;
    f->is_stock = 1;
    return wyn_handle_alloc(WYN_OBJ_FONT, f);
}

void wyn_gdi_init(void) {
    if (g_gdi_initialized) return;
    g_gdi_initialized = 1;

    g_stock_brushes[WHITE_BRUSH]  = alloc_stock_brush(BS_SOLID, RGB(255, 255, 255));
    g_stock_brushes[LTGRAY_BRUSH] = alloc_stock_brush(BS_SOLID, RGB(192, 192, 192));
    g_stock_brushes[GRAY_BRUSH]   = alloc_stock_brush(BS_SOLID, RGB(128, 128, 128));
    g_stock_brushes[DKGRAY_BRUSH] = alloc_stock_brush(BS_SOLID, RGB(64, 64, 64));
    g_stock_brushes[BLACK_BRUSH]  = alloc_stock_brush(BS_SOLID, RGB(0, 0, 0));
    g_stock_brushes[NULL_BRUSH]   = alloc_stock_brush(BS_NULL,  RGB(0, 0, 0));

    g_stock_pens[0] = alloc_stock_pen(PS_SOLID, RGB(255, 255, 255)); /* WHITE_PEN */
    g_stock_pens[1] = alloc_stock_pen(PS_SOLID, RGB(0, 0, 0));       /* BLACK_PEN */
    g_stock_pens[2] = alloc_stock_pen(PS_NULL,  RGB(0, 0, 0));       /* NULL_PEN */

    g_stock_fonts[0] = alloc_stock_font("DejaVu Sans Mono", 13, 0);  /* OEM_FIXED_FONT */
    g_stock_fonts[1] = alloc_stock_font("DejaVu Sans Mono", 12, 0);  /* ANSI_FIXED_FONT */
    g_stock_fonts[2] = alloc_stock_font("DejaVu Sans",      12, 0);  /* ANSI_VAR_FONT */
    g_stock_fonts[3] = alloc_stock_font("DejaVu Sans",      13, 1);  /* SYSTEM_FONT */
    g_stock_fonts[4] = alloc_stock_font("DejaVu Sans",      12, 0);  /* DEVICE_DEFAULT_FONT */
    g_stock_fonts[5] = alloc_stock_font("DejaVu Sans Mono", 13, 0);  /* SYSTEM_FIXED_FONT */
}

void wyn_gdi_shutdown(void) {
    if (!g_gdi_initialized) return;
    g_gdi_initialized = 0;
}

HGDIOBJ GetStockObject(int fnObject) {
    if (!g_gdi_initialized) wyn_gdi_init();
    switch (fnObject) {
        case WHITE_BRUSH:  return g_stock_brushes[WHITE_BRUSH];
        case LTGRAY_BRUSH: return g_stock_brushes[LTGRAY_BRUSH];
        case GRAY_BRUSH:   return g_stock_brushes[GRAY_BRUSH];
        case DKGRAY_BRUSH: return g_stock_brushes[DKGRAY_BRUSH];
        case BLACK_BRUSH:  return g_stock_brushes[BLACK_BRUSH];
        case NULL_BRUSH:   return g_stock_brushes[NULL_BRUSH];
        case WHITE_PEN:    return g_stock_pens[0];
        case BLACK_PEN:    return g_stock_pens[1];
        case NULL_PEN:     return g_stock_pens[2];
        case OEM_FIXED_FONT:      return g_stock_fonts[0];
        case ANSI_FIXED_FONT:     return g_stock_fonts[1];
        case ANSI_VAR_FONT:       return g_stock_fonts[2];
        case SYSTEM_FONT:         return g_stock_fonts[3];
        case DEVICE_DEFAULT_FONT: return g_stock_fonts[4];
        case SYSTEM_FIXED_FONT:   return g_stock_fonts[5];
        default: return 0;
    }
}

/* ---- DIB / ICO decoding ---- */
static uint32_t read_dib_palette_entry(const BITMAPINFO *lpbmi, int idx, int num_colors) {
    if (idx < 0 || idx >= num_colors) return 0xFF000000U;
    const RGBQUAD q = lpbmi->bmiColors[idx];
    return 0xFF000000U | ((uint32_t)q.rgbRed << 16) | ((uint32_t)q.rgbGreen << 8) | (uint32_t)q.rgbBlue;
}

static void decode_dib_rows_into(
    uint32_t *dst_argb,
    int dst_stride_px,
    int dst_x,
    int dst_y,
    int copy_w,
    int copy_h,
    int src_x,
    int src_y_in_block,
    int block_rows,
    const uint8_t *bits,
    const BITMAPINFO *lpbmi,
    int flip_rows
) {
    const BITMAPINFOHEADER *h = &lpbmi->bmiHeader;
    int width = h->biWidth;
    int bpp = h->biBitCount;
    if (width <= 0 || block_rows <= 0 || bpp == 0) return;

    int num_colors = 0;
    if (bpp <= 8) {
        num_colors = h->biClrUsed ? (int)h->biClrUsed : (1 << bpp);
    }
    int row_bytes = ((width * bpp + 31) / 32) * 4;

    for (int r = 0; r < copy_h; ++r) {
        int row_from_top = src_y_in_block + r;
        int src_row = flip_rows ? (block_rows - 1 - row_from_top) : row_from_top;
        if (src_row < 0 || src_row >= block_rows) continue;
        const uint8_t *sr = bits + (size_t)src_row * (size_t)row_bytes;
        uint32_t *dr = dst_argb + (size_t)(dst_y + r) * (size_t)dst_stride_px + dst_x;

        for (int c = 0; c < copy_w; ++c) {
            int sx = src_x + c;
            if (sx < 0 || sx >= width) continue;
            uint32_t px = 0xFF000000U;
            if (bpp == 1) {
                int byte = sr[sx >> 3];
                int idx = (byte >> (7 - (sx & 7))) & 1;
                px = read_dib_palette_entry(lpbmi, idx, num_colors);
            } else if (bpp == 4) {
                int byte = sr[sx >> 1];
                int idx = (sx & 1) ? (byte & 0x0F) : ((byte >> 4) & 0x0F);
                px = read_dib_palette_entry(lpbmi, idx, num_colors);
            } else if (bpp == 8) {
                px = read_dib_palette_entry(lpbmi, sr[sx], num_colors);
            } else if (bpp == 24) {
                const uint8_t *p = sr + sx * 3;
                px = 0xFF000000U | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
            } else if (bpp == 32) {
                const uint8_t *p = sr + sx * 4;
                px = 0xFF000000U | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
            }
            dr[c] = px;
        }
    }
}

cairo_surface_t *wyn_decode_dib_to_surface(const uint8_t *dib, size_t max_len, int *out_w, int *out_h) {
    if (!dib || max_len < 12) return NULL;
    const uint8_t *bits_override = NULL;
    if (max_len >= 14 && dib[0] == 'B' && dib[1] == 'M') {
        DWORD bfOffBits = (DWORD)dib[10] | ((DWORD)dib[11] << 8) | ((DWORD)dib[12] << 16) | ((DWORD)dib[13] << 24);
        if (bfOffBits < max_len) bits_override = dib + bfOffBits;
        dib += 14;
        max_len -= 14;
    }
    if (max_len < 12) return NULL;
    DWORD hdr_sz = (DWORD)dib[0] | ((DWORD)dib[1] << 8) | ((DWORD)dib[2] << 16) | ((DWORD)dib[3] << 24);
    if (hdr_sz == 12) {
        /* OS/2 1.x BITMAPCOREHEADER (used by Windows 3.1 Solitaire .dib assets) */
        int w = (int)((WORD)dib[4] | ((WORD)dib[5] << 8));
        int h = (int)((WORD)dib[6] | ((WORD)dib[7] << 8));
        int bpp = (int)((WORD)dib[10] | ((WORD)dib[11] << 8));
        if (w <= 0 || h <= 0 || (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24)) return NULL;
        int ncolors = (bpp <= 8) ? (1 << bpp) : 0;
        const uint8_t *pal = dib + 12;
        const uint8_t *bits = bits_override ? bits_override : (pal + (size_t)ncolors * 3);
        int row_stride = ((w * bpp + 31) / 32) * 4;
        cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        cairo_surface_flush(surf);
        uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(surf);
        int stride_px = cairo_image_surface_get_stride(surf) / 4;
        for (int y = 0; y < h; ++y) {
            const uint8_t *row = bits + (size_t)(h - 1 - y) * (size_t)row_stride;
            uint32_t *out = dst + y * stride_px;
            for (int x = 0; x < w; ++x) {
                uint32_t rgb = 0;
                if (bpp == 1) {
                    int idx = (row[x >> 3] >> (7 - (x & 7))) & 1;
                    rgb = ((uint32_t)pal[idx * 3 + 2] << 16) | ((uint32_t)pal[idx * 3 + 1] << 8) | pal[idx * 3];
                } else if (bpp == 4) {
                    int idx = (x & 1) ? (row[x >> 1] & 0x0F) : ((row[x >> 1] >> 4) & 0x0F);
                    rgb = ((uint32_t)pal[idx * 3 + 2] << 16) | ((uint32_t)pal[idx * 3 + 1] << 8) | pal[idx * 3];
                } else if (bpp == 8) {
                    int idx = row[x];
                    rgb = ((uint32_t)pal[idx * 3 + 2] << 16) | ((uint32_t)pal[idx * 3 + 1] << 8) | pal[idx * 3];
                } else {
                    rgb = ((uint32_t)row[x * 3 + 2] << 16) | ((uint32_t)row[x * 3 + 1] << 8) | row[x * 3];
                }
                out[x] = 0xFF000000U | rgb;
            }
        }
        cairo_surface_mark_dirty(surf);
        if (out_w) *out_w = w;
        if (out_h) *out_h = h;
        return surf;
    }
    if (max_len < sizeof(BITMAPINFOHEADER)) return NULL;
    const BITMAPINFO *lpbmi = (const BITMAPINFO *)dib;
    const BITMAPINFOHEADER *h = &lpbmi->bmiHeader;
    if (h->biSize < sizeof(BITMAPINFOHEADER)) return NULL;
    int w = h->biWidth;
    int raw_h = h->biHeight;
    int abs_h = raw_h < 0 ? -raw_h : raw_h;
    if (w <= 0 || abs_h <= 0) return NULL;
    int num_colors = 0;
    if (h->biBitCount <= 8) {
        num_colors = h->biClrUsed ? (int)h->biClrUsed : (1 << h->biBitCount);
    }
    const uint8_t *bits = bits_override ? bits_override : (dib + h->biSize + (size_t)num_colors * sizeof(RGBQUAD));
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, abs_h);
    cairo_surface_flush(surf);
    uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(surf);
    int stride_px = cairo_image_surface_get_stride(surf) / 4;
    decode_dib_rows_into(dst, stride_px, 0, 0, w, abs_h, 0, 0, abs_h, bits, lpbmi, raw_h > 0);
    cairo_surface_mark_dirty(surf);
    if (out_w) *out_w = w;
    if (out_h) *out_h = abs_h;
    return surf;
}

cairo_surface_t *wyn_decode_ico_to_surface(const uint8_t *ico, size_t len, int desired_size, int *out_w, int *out_h) {
    if (!ico || len < 6) return NULL;
    uint16_t type = (uint16_t)(ico[2] | (ico[3] << 8));
    uint16_t count = (uint16_t)(ico[4] | (ico[5] << 8));
    if (type != 1 || count == 0 || len < 6 + (size_t)count * 16) return NULL;

    int best_idx = 0;
    int best_score = 1000000;
    int best_bpp = -1;
    for (int i = 0; i < count; ++i) {
        const uint8_t *e = ico + 6 + i * 16;
        int w = e[0] ? e[0] : 256;
        int score = abs(w - desired_size);
        uint32_t sz = (uint32_t)(e[8] | (e[9] << 8) | (e[10] << 16) | (e[11] << 24));
        uint32_t off = (uint32_t)(e[12] | (e[13] << 8) | (e[14] << 16) | (e[15] << 24));
        int bpp = e[6] ? e[6] : e[2];
        if ((size_t)off + sizeof(BITMAPINFOHEADER) <= len && sz >= sizeof(BITMAPINFOHEADER)) {
            const BITMAPINFOHEADER *ih = (const BITMAPINFOHEADER *)(ico + off);
            if (ih->biBitCount > 0) bpp = ih->biBitCount;
        }
        if (score < best_score || (score == best_score && bpp > best_bpp)) {
            best_score = score;
            best_bpp = bpp;
            best_idx = i;
        }
    }

    const uint8_t *entry = ico + 6 + best_idx * 16;
    int ew = entry[0] ? entry[0] : 256;
    int eh = entry[1] ? entry[1] : 256;
    uint32_t img_size = (uint32_t)(entry[8] | (entry[9] << 8) | (entry[10] << 16) | (entry[11] << 24));
    uint32_t img_off  = (uint32_t)(entry[12] | (entry[13] << 8) | (entry[14] << 16) | (entry[15] << 24));
    if ((size_t)img_off + img_size > len || img_size < sizeof(BITMAPINFOHEADER)) return NULL;

    const uint8_t *dib = ico + img_off;
    const BITMAPINFO *lpbmi = (const BITMAPINFO *)dib;
    const BITMAPINFOHEADER *h = &lpbmi->bmiHeader;
    int num_colors = (h->biBitCount <= 8) ? (h->biClrUsed ? (int)h->biClrUsed : (1 << h->biBitCount)) : 0;
    const uint8_t *xor_bits = dib + h->biSize + (size_t)num_colors * sizeof(RGBQUAD);
    int xor_stride = ((ew * h->biBitCount + 31) / 32) * 4;
    const uint8_t *and_bits = xor_bits + (size_t)eh * (size_t)xor_stride;
    int and_stride = ((ew + 31) / 32) * 4;

    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, ew, eh);
    cairo_surface_flush(surf);
    uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(surf);
    int stride_px = cairo_image_surface_get_stride(surf) / 4;
    decode_dib_rows_into(dst, stride_px, 0, 0, ew, eh, 0, 0, eh, xor_bits, lpbmi, 1);

    if (and_bits + (size_t)eh * (size_t)and_stride <= ico + len) {
        for (int y = 0; y < eh; ++y) {
            int src_row = eh - 1 - y;
            const uint8_t *ar = and_bits + (size_t)src_row * (size_t)and_stride;
            for (int x = 0; x < ew; ++x) {
                int mask = (ar[x >> 3] >> (7 - (x & 7))) & 1;
                if (mask) {
                    dst[y * stride_px + x] = 0x00000000U;
                }
            }
        }
    }
    cairo_surface_mark_dirty(surf);
    if (out_w) *out_w = ew;
    if (out_h) *out_h = eh;
    return surf;
}

/* ---- DCs & GDI objects ---- */
static TtfCacheEntry *dc_symbol_entry(const WynDCObj *dc) {
    if (!dc) return NULL;
    WynFontObj *f = wyn_handle_get(dc->selected_font, WYN_OBJ_FONT);
    if (!f) return NULL;
    int is_sym = 0;
    const char *ttf = resolve_ttf_filename(f->family, f->bold, f->italic, &is_sym);
    if (!ttf || !is_sym) return NULL;
    return load_ttf_entry(ttf, 1);
}

static void apply_font(cairo_t *cr, HFONT hfont) {
    WynFontObj *f = wyn_handle_get(hfont, WYN_OBJ_FONT);
    if (!f) f = wyn_handle_get(g_stock_fonts[3], WYN_OBJ_FONT);
    if (!f) return;
    int is_sym = 0;
    const char *ttf = resolve_ttf_filename(f->family, f->bold, f->italic, &is_sym);
    if (ttf) {
        TtfCacheEntry *e = load_ttf_entry(ttf, is_sym);
        if (e && e->cairo_face) {
            cairo_set_font_face(cr, e->cairo_face);
            cairo_set_font_size(cr, (double)f->pixel_size);
            return;
        }
    }
    const char *fallback = f->family;
    if (strcasecmp(fallback, "Helv") == 0 || strcasecmp(fallback, "MS Sans Serif") == 0) {
        fallback = "DejaVu Sans";
    } else if (strcasecmp(fallback, "Courier") == 0 || strcasecmp(fallback, "Fixedsys") == 0) {
        fallback = "DejaVu Sans Mono";
    }
    cairo_select_font_face(
        cr,
        fallback,
        f->italic ? CAIRO_FONT_SLANT_ITALIC : CAIRO_FONT_SLANT_NORMAL,
        f->bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL
    );
    cairo_set_font_size(cr, (double)f->pixel_size);
}

static WynDCObj *g_win_dcs = NULL;
static int g_gdi_fb_dirty = 0;

int wyn_gdi_consume_fb_dirty(void) {
    int d = g_gdi_fb_dirty;
    g_gdi_fb_dirty = 0;
    return d;
}

static inline void mark_dc_dirty(WynDCObj *dc) {
    if (dc && dc->hwnd) g_gdi_fb_dirty = 1;
}

static WynWindow *compute_win_dc_target(WynWindow *win, int client_only, int *ox_out, int *oy_out, int *w_out, int *h_out) {
    if (!win) return NULL;
    int ox = 0, oy = 0, w = win->w, h = win->h;
    if (client_only) {
        ox = win->client_x;
        oy = win->client_y;
        w = win->client_w;
        h = win->client_h;
    }
    WynWindow *top = win;
    while (!top->is_top_level && !top->is_dialog && top->parent) {
        WynWindow *p = wyn_get_window(top->parent);
        if (!p) break;
        ox += top->x + p->client_x;
        oy += top->y + p->client_y;
        top = p;
    }
    if (ox_out) *ox_out = ox;
    if (oy_out) *oy_out = oy;
    if (w_out) *w_out = w;
    if (h_out) *h_out = h;
    return top;
}

static WynDCObj *alloc_dc(cairo_surface_t *surface, int owns_surface, int w, int h, int ox, int oy, HWND hwnd, int client_only) {
    if (!g_gdi_initialized) wyn_gdi_init();
    WynDCObj *dc = calloc(1, sizeof(*dc));
    dc->surface = surface;
    dc->cr = cairo_create(surface);
    dc->owns_surface = owns_surface;
    dc->width = w;
    dc->height = h;
    dc->origin_x = ox;
    dc->origin_y = oy;
    dc->selected_pen = g_stock_pens[1];
    dc->selected_brush = g_stock_brushes[WHITE_BRUSH];
    dc->selected_font = g_stock_fonts[3];
    dc->text_color = RGB(0, 0, 0);
    dc->bk_color = RGB(255, 255, 255);
    dc->bk_mode = OPAQUE;
    dc->rop2 = R2_COPYPEN;
    dc->map_mode = MM_TEXT;
    dc->win_ext_x = 1;
    dc->win_ext_y = 1;
    dc->vp_ext_x = 1;
    dc->vp_ext_y = 1;
    dc->hwnd = hwnd;
    dc->client_only = client_only;

    if (hwnd) {
        cairo_rectangle(dc->cr, (double)ox, (double)oy, (double)(w > 0 ? w : 0), (double)(h > 0 ? h : 0));
        cairo_clip(dc->cr);
        cairo_translate(dc->cr, (double)ox, (double)oy);
        dc->next_win_dc = g_win_dcs;
        g_win_dcs = dc;
    }
    cairo_set_antialias(dc->cr, CAIRO_ANTIALIAS_NONE);
    apply_font(dc->cr, dc->selected_font);
    return dc;
}

static void apply_dc_clip(WynDCObj *dc) {
    if (!dc || !dc->cr) return;
    cairo_identity_matrix(dc->cr);
    cairo_reset_clip(dc->cr);
    if (dc->hwnd) {
        cairo_rectangle(dc->cr, (double)dc->origin_x, (double)dc->origin_y,
                        (double)(dc->width > 0 ? dc->width : 0),
                        (double)(dc->height > 0 ? dc->height : 0));
        cairo_clip(dc->cr);
        cairo_translate(dc->cr, (double)dc->origin_x, (double)dc->origin_y);
    }
    if (dc->clip_rgn) {
        int n = cairo_region_num_rectangles(dc->clip_rgn);
        if (n == 0) {
            cairo_rectangle(dc->cr, 0, 0, 0, 0);
            cairo_clip(dc->cr);
        } else {
            for (int i = 0; i < n; ++i) {
                cairo_rectangle_int_t r;
                cairo_region_get_rectangle(dc->clip_rgn, i, &r);
                cairo_rectangle(dc->cr, (double)r.x, (double)r.y, (double)r.width, (double)r.height);
            }
            cairo_clip(dc->cr);
        }
    }
}

void wyn_gdi_sync_window_dcs(void) {
    for (WynDCObj *dc = g_win_dcs; dc; dc = dc->next_win_dc) {
        WynWindow *win = wyn_get_window(dc->hwnd);
        if (!win) continue;
        int ox = 0, oy = 0, w = 0, h = 0;
        WynWindow *top = compute_win_dc_target(win, dc->client_only, &ox, &oy, &w, &h);
        if (!top || !top->fb) continue;
        if (dc->surface == top->fb && dc->origin_x == ox && dc->origin_y == oy &&
            dc->width == w && dc->height == h) {
            continue;
        }
        cairo_surface_reference(top->fb);
        if (dc->cr) cairo_destroy(dc->cr);
        if (dc->owns_surface && dc->surface) cairo_surface_destroy(dc->surface);
        dc->surface = top->fb;
        dc->owns_surface = 1;
        dc->origin_x = ox;
        dc->origin_y = oy;
        dc->width = w;
        dc->height = h;
        dc->cr = cairo_create(dc->surface);
        apply_dc_clip(dc);
        cairo_set_antialias(dc->cr, CAIRO_ANTIALIAS_NONE);
        apply_font(dc->cr, dc->selected_font);
    }
}

HDC wyn_gdi_create_window_dc(WynWindow *win, int client_only) {
    if (!win) return 0;
    int ox = 0, oy = 0, w = 0, h = 0;
    WynWindow *top = compute_win_dc_target(win, client_only, &ox, &oy, &w, &h);
    if (!top || !top->fb) return 0;
    cairo_surface_reference(top->fb);
    WynDCObj *dc = alloc_dc(top->fb, 1, w, h, ox, oy, win->hwnd, client_only);
    HDC hdc = wyn_handle_alloc(WYN_OBJ_DC, dc);
    if (win->hfont) SelectObject(hdc, win->hfont);
    return hdc;
}

static HBITMAP get_stock_1x1_bitmap(void) {
    static HBITMAP s_bmp = 0;
    if (!s_bmp) {
        WynBitmapObj *b = calloc(1, sizeof(*b));
        b->width = 1;
        b->height = 1;
        b->bpp = 32;
        b->is_stock = 1;
        b->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
        s_bmp = wyn_handle_alloc(WYN_OBJ_BITMAP, b);
    }
    return s_bmp;
}

HDC CreateCompatibleDC(HDC hdc) {
    (void)hdc;
    HBITMAP sb = get_stock_1x1_bitmap();
    WynBitmapObj *b = wyn_handle_get(sb, WYN_OBJ_BITMAP);
    cairo_surface_reference(b->surface);
    WynDCObj *dc = alloc_dc(b->surface, 1, 1, 1, 0, 0, 0, 0);
    dc->selected_bmp = sb;
    return wyn_handle_alloc(WYN_OBJ_DC, dc);
}

BOOL DeleteDC(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    if (dc->hwnd) {
        WynDCObj **pp = &g_win_dcs;
        while (*pp) {
            if (*pp == dc) { *pp = dc->next_win_dc; break; }
            pp = &(*pp)->next_win_dc;
        }
    }
    if (dc->clip_rgn) {
        cairo_region_destroy(dc->clip_rgn);
        dc->clip_rgn = NULL;
    }
    cairo_destroy(dc->cr);
    if (dc->owns_surface && dc->surface) {
        cairo_surface_destroy(dc->surface);
    }
    free(dc);
    wyn_handle_free(hdc);
    return TRUE;
}

HBITMAP CreateCompatibleBitmap(HDC hdc, int nWidth, int nHeight) {
    (void)hdc;
    if (nWidth <= 0) nWidth = 1;
    if (nHeight <= 0) nHeight = 1;
    WynBitmapObj *b = calloc(1, sizeof(*b));
    b->width = nWidth;
    b->height = nHeight;
    b->bpp = 32;
    b->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, nWidth, nHeight);
    return wyn_handle_alloc(WYN_OBJ_BITMAP, b);
}

HBITMAP CreateDiscardableBitmap(HDC hdc, int nWidth, int nHeight) {
    return CreateCompatibleBitmap(hdc, nWidth, nHeight);
}

HBITMAP CreateBitmap(int nWidth, int nHeight, UINT cPlanes, UINT cBitsPerPel, const void *lpvBits) {
    if (nWidth <= 0 || nHeight <= 0) return 0;
    WynBitmapObj *b = calloc(1, sizeof(*b));
    if (!b) return 0;
    b->width = nWidth;
    b->height = nHeight;
    b->bpp = (cPlanes == 1 && cBitsPerPel == 1) ? 1 : 32;
    b->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, nWidth, nHeight);
    if (b->bpp == 1 && lpvBits) {
        cairo_surface_flush(b->surface);
        uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(b->surface);
        int dstride = cairo_image_surface_get_stride(b->surface) / 4;
        /* Win16 monochrome bitmaps are WORD-aligned per scanline, MSB-first. */
        int sstride = ((nWidth + 15) / 16) * 2;
        const uint8_t *src = (const uint8_t *)lpvBits;
        for (int y = 0; y < nHeight; ++y) {
            const uint8_t *srow = src + (size_t)y * (size_t)sstride;
            uint32_t *drow = dst + (size_t)y * (size_t)dstride;
            for (int x = 0; x < nWidth; ++x) {
                int bit = (srow[x >> 3] >> (7 - (x & 7))) & 1;
                drow[x] = bit ? 0xFFFFFFFFU : 0xFF000000U;
            }
        }
        cairo_surface_mark_dirty(b->surface);
    }
    return wyn_handle_alloc(WYN_OBJ_BITMAP, b);
}

HFONT CreateFontIndirect(const LOGFONT *lplf) {
    if (!lplf) return GetStockObject(SYSTEM_FONT);
    WynFontObj *f = calloc(1, sizeof(*f));
    const char *face = (lplf->lfFaceName[0]) ? lplf->lfFaceName : "Arial";
    snprintf(f->family, sizeof(f->family), "%s", face);
    int h = lplf->lfHeight < 0 ? -lplf->lfHeight : lplf->lfHeight;
    f->pixel_size = (h > 0) ? h : 12;
    f->bold = (lplf->lfWeight >= FW_BOLD);
    f->italic = (lplf->lfItalic != 0);
    return wyn_handle_alloc(WYN_OBJ_FONT, f);
}

COLORREF GetNearestColor(HDC hdc, COLORREF crColor) {
    (void)hdc;
    return crColor;
}

BOOL RectVisible(HDC hdc, const RECT *lprc) {
    (void)hdc; (void)lprc;
    return TRUE;
}

HBITMAP CreateDIBitmap(HDC hdc, const BITMAPINFOHEADER *lpbmih, DWORD fdwInit,
                       const void *lpbInit, const BITMAPINFO *lpbmi, UINT fuUsage) {
    (void)hdc; (void)fuUsage;
    if (!lpbmih) return 0;
    int w = lpbmih->biWidth;
    int raw_h = lpbmih->biHeight;
    int h = raw_h < 0 ? -raw_h : raw_h;
    if (w <= 0 || h <= 0) return 0;

    WynBitmapObj *b = calloc(1, sizeof(*b));
    b->width = w;
    b->height = h;
    b->bpp = 32;
    b->surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);

    if ((fdwInit & CBM_INIT) && lpbInit && lpbmi) {
        cairo_surface_flush(b->surface);
        uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(b->surface);
        int stride_px = cairo_image_surface_get_stride(b->surface) / 4;
        decode_dib_rows_into(dst, stride_px, 0, 0, w, h, 0, 0, h, (const uint8_t *)lpbInit, lpbmi, raw_h > 0);
        cairo_surface_mark_dirty(b->surface);
    }
    return wyn_handle_alloc(WYN_OBJ_BITMAP, b);
}

HPEN CreatePen(int fnPenStyle, int nWidth, COLORREF crColor) {
    WynPenObj *p = calloc(1, sizeof(*p));
    p->style = fnPenStyle;
    p->width = nWidth > 0 ? nWidth : 1;
    p->color = crColor;
    return wyn_handle_alloc(WYN_OBJ_PEN, p);
}

HBRUSH CreateSolidBrush(COLORREF crColor) {
    WynBrushObj *b = calloc(1, sizeof(*b));
    b->style = BS_SOLID;
    b->color = crColor;
    return wyn_handle_alloc(WYN_OBJ_BRUSH, b);
}

HBRUSH CreatePatternBrush(HBITMAP hbmp) {
    WynBitmapObj *bmp = wyn_handle_get(hbmp, WYN_OBJ_BITMAP);
    if (!bmp || !bmp->surface || bmp->width <= 0 || bmp->height <= 0) {
        return GetStockObject(LTGRAY_BRUSH);
    }
    cairo_surface_flush(bmp->surface);
    cairo_surface_t *copy = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, bmp->width, bmp->height);
    if (cairo_surface_status(copy) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(copy);
        return GetStockObject(LTGRAY_BRUSH);
    }
    cairo_t *ccr = cairo_create(copy);
    cairo_set_operator(ccr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(ccr, bmp->surface, 0, 0);
    cairo_paint(ccr);
    cairo_destroy(ccr);
    cairo_surface_flush(copy);

    WynBrushObj *b = calloc(1, sizeof(*b));
    if (!b) {
        cairo_surface_destroy(copy);
        return GetStockObject(LTGRAY_BRUSH);
    }
    b->style = BS_PATTERN;
    b->pattern = cairo_pattern_create_for_surface(copy);
    cairo_surface_destroy(copy);
    cairo_pattern_set_extend(b->pattern, CAIRO_EXTEND_REPEAT);
    cairo_pattern_set_filter(b->pattern, CAIRO_FILTER_NEAREST);
    return wyn_handle_alloc(WYN_OBJ_BRUSH, b);
}

HBRUSH CreateHatchBrush(int fnStyle, COLORREF crColor) {
    /* Win3.1 8x8 hatch masks: 0=HORZ, 1=VERT, 2=FDIAG, 3=BDIAG, 4=CROSS, 5=DIAGCROSS. */
    static const uint8_t k_masks[6][8] = {
        { 0x00, 0x00, 0x00, 0xFF, 0x00, 0x00, 0x00, 0x00 }, /* HS_HORIZONTAL */
        { 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08 }, /* HS_VERTICAL */
        { 0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01 }, /* HS_FDIAGONAL */
        { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80 }, /* HS_BDIAGONAL */
        { 0x08, 0x08, 0x08, 0xFF, 0x08, 0x08, 0x08, 0x08 }, /* HS_CROSS */
        { 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 }, /* HS_DIAGCROSS */
    };
    if (fnStyle < 0 || fnStyle > 5) return CreateSolidBrush(crColor);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 8, 8);
    if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(s);
        return CreateSolidBrush(crColor);
    }
    uint32_t fg = 0xFF000000U | ((uint32_t)GetRValue(crColor) << 16) |
                  ((uint32_t)GetGValue(crColor) << 8) | GetBValue(crColor);
    uint32_t *px = (uint32_t *)cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s) / 4;
    for (int y = 0; y < 8; ++y) {
        for (int x = 0; x < 8; ++x) {
            px[y * stride + x] = ((k_masks[fnStyle][y] >> (7 - x)) & 1) ? fg : 0x00000000U;
        }
    }
    cairo_surface_mark_dirty(s);
    WynBrushObj *b = calloc(1, sizeof(*b));
    if (!b) { cairo_surface_destroy(s); return CreateSolidBrush(crColor); }
    b->style = BS_HATCHED;
    b->color = crColor;
    b->pattern = cairo_pattern_create_for_surface(s);
    cairo_surface_destroy(s);
    cairo_pattern_set_extend(b->pattern, CAIRO_EXTEND_REPEAT);
    cairo_pattern_set_filter(b->pattern, CAIRO_FILTER_NEAREST);
    return wyn_handle_alloc(WYN_OBJ_BRUSH, b);
}

HGDIOBJ SelectObject(HDC hdc, HGDIOBJ hgdiobj) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !hgdiobj) return 0;
    WynObjType t = wyn_handle_type(hgdiobj);
    if (t == WYN_OBJ_PEN) {
        HGDIOBJ old = dc->selected_pen;
        dc->selected_pen = hgdiobj;
        return old;
    }
    if (t == WYN_OBJ_BRUSH) {
        HGDIOBJ old = dc->selected_brush;
        dc->selected_brush = hgdiobj;
        return old;
    }
    if (t == WYN_OBJ_FONT) {
        HGDIOBJ old = dc->selected_font;
        dc->selected_font = hgdiobj;
        apply_font(dc->cr, hgdiobj);
        return old;
    }
    if (t == WYN_OBJ_BITMAP) {
        WynBitmapObj *b = wyn_handle_get(hgdiobj, WYN_OBJ_BITMAP);
        if (!b || !b->surface) return 0;
        HGDIOBJ old = dc->selected_bmp;
        dc->selected_bmp = hgdiobj;
        cairo_destroy(dc->cr);
        if (dc->owns_surface && dc->surface) {
            cairo_surface_destroy(dc->surface);
        }
        cairo_surface_reference(b->surface);
        dc->surface = b->surface;
        dc->owns_surface = 1;
        dc->width = b->width;
        dc->height = b->height;
        dc->cr = cairo_create(dc->surface);
        apply_dc_clip(dc);
        cairo_set_antialias(dc->cr, CAIRO_ANTIALIAS_NONE);
        apply_font(dc->cr, dc->selected_font);
        return old;
    }
    return 0;
}

/* ---- Regions & Clipping (backed by cairo_region_t) ---- */
static cairo_rectangle_int_t norm_rect(int x1, int y1, int x2, int y2) {
    if (x2 < x1) { int t = x1; x1 = x2; x2 = t; }
    if (y2 < y1) { int t = y1; y1 = y2; y2 = t; }
    cairo_rectangle_int_t r = { x1, y1, x2 - x1, y2 - y1 };
    return r;
}

static int rgn_complexity(const cairo_region_t *rgn) {
    if (!rgn || cairo_region_is_empty(rgn)) return 1; /* NULLREGION */
    return cairo_region_num_rectangles(rgn) == 1 ? 2 : 3; /* SIMPLEREGION / COMPLEXREGION */
}

HRGN CreateRectRgn(int x1, int y1, int x2, int y2) {
    WynRegionObj *ro = calloc(1, sizeof(*ro));
    if (!ro) return 0;
    cairo_rectangle_int_t r = norm_rect(x1, y1, x2, y2);
    ro->rgn = (r.width > 0 && r.height > 0) ? cairo_region_create_rectangle(&r) : cairo_region_create();
    return wyn_handle_alloc(WYN_OBJ_RGN, ro);
}

HRGN CreateRectRgnIndirect(const RECT *lprc) {
    if (!lprc) return 0;
    return CreateRectRgn(lprc->left, lprc->top, lprc->right, lprc->bottom);
}

static int cmp_int(const void *a, const void *b) {
    int ia = *(const int *)a, ib = *(const int *)b;
    return (ia > ib) - (ia < ib);
}

HRGN CreatePolygonRgn(const POINT *lppt, int cPoints, int fnPolyFillMode) {
    if (!lppt || cPoints < 3) return 0;
    int min_y = lppt[0].y, max_y = lppt[0].y;
    for (int i = 1; i < cPoints; ++i) {
        if (lppt[i].y < min_y) min_y = lppt[i].y;
        if (lppt[i].y > max_y) max_y = lppt[i].y;
    }
    cairo_region_t *rgn = cairo_region_create();
    if (!rgn) return 0;
    if (fnPolyFillMode == WINDING) {
        int cap = cPoints * 2;
        int *xs = malloc((size_t)cap * sizeof(int));
        int *ws = malloc((size_t)cap * sizeof(int));
        if (xs && ws) {
            for (int y = min_y; y < max_y; ++y) {
                double sy = (double)y + 0.5;
                int n = 0;
                for (int i = 0; i < cPoints; ++i) {
                    const POINT *a = &lppt[i];
                    const POINT *b = &lppt[(i + 1) % cPoints];
                    if ((a->y <= sy && b->y > sy) || (b->y <= sy && a->y > sy)) {
                        double t = (sy - a->y) / (double)(b->y - a->y);
                        xs[n] = (int)(a->x + t * (double)(b->x - a->x));
                        ws[n] = (b->y > a->y) ? 1 : -1;
                        n++;
                    }
                }
                for (int i = 1; i < n; ++i) {
                    int tx = xs[i], tw = ws[i], j = i - 1;
                    while (j >= 0 && xs[j] > tx) { xs[j + 1] = xs[j]; ws[j + 1] = ws[j]; j--; }
                    xs[j + 1] = tx; ws[j + 1] = tw;
                }
                int wind = 0, x0 = 0;
                for (int i = 0; i < n; ++i) {
                    int prev = wind;
                    wind += ws[i];
                    if (prev == 0 && wind != 0) x0 = xs[i];
                    else if (prev != 0 && wind == 0 && xs[i] > x0) {
                        cairo_rectangle_int_t rc = { x0, y, xs[i] - x0, 1 };
                        cairo_region_union_rectangle(rgn, &rc);
                    }
                }
            }
        }
        free(xs); free(ws);
    } else {
        int *xs = malloc((size_t)cPoints * 2 * sizeof(int));
        if (xs) {
            for (int y = min_y; y < max_y; ++y) {
                double sy = (double)y + 0.5;
                int n = 0;
                for (int i = 0; i < cPoints; ++i) {
                    const POINT *a = &lppt[i];
                    const POINT *b = &lppt[(i + 1) % cPoints];
                    if ((a->y <= sy && b->y > sy) || (b->y <= sy && a->y > sy)) {
                        double t = (sy - a->y) / (double)(b->y - a->y);
                        xs[n++] = (int)(a->x + t * (double)(b->x - a->x));
                    }
                }
                qsort(xs, (size_t)n, sizeof(int), cmp_int);
                for (int i = 0; i + 1 < n; i += 2) {
                    if (xs[i + 1] > xs[i]) {
                        cairo_rectangle_int_t rc = { xs[i], y, xs[i + 1] - xs[i], 1 };
                        cairo_region_union_rectangle(rgn, &rc);
                    }
                }
            }
        }
        free(xs);
    }
    WynRegionObj *ro = calloc(1, sizeof(*ro));
    if (!ro) { cairo_region_destroy(rgn); return 0; }
    ro->rgn = rgn;
    return wyn_handle_alloc(WYN_OBJ_RGN, ro);
}

void SetRectRgn(HRGN hrgn, int x1, int y1, int x2, int y2) {
    WynRegionObj *ro = wyn_handle_get(hrgn, WYN_OBJ_RGN);
    if (!ro) return;
    if (ro->rgn) cairo_region_destroy(ro->rgn);
    cairo_rectangle_int_t r = norm_rect(x1, y1, x2, y2);
    ro->rgn = (r.width > 0 && r.height > 0) ? cairo_region_create_rectangle(&r) : cairo_region_create();
}

int CombineRgn(HRGN dst, HRGN s1, HRGN s2, int mode) {
    WynRegionObj *rd = wyn_handle_get(dst, WYN_OBJ_RGN);
    WynRegionObj *r1 = wyn_handle_get(s1, WYN_OBJ_RGN);
    WynRegionObj *r2 = wyn_handle_get(s2, WYN_OBJ_RGN);
    if (!rd || !r1 || !r1->rgn) return 0;
    cairo_region_t *res = cairo_region_copy(r1->rgn);
    if (mode != 5 /* RGN_COPY */) {
        if (!r2 || !r2->rgn) { cairo_region_destroy(res); return 0; }
        if (mode == 1 /* RGN_AND */)       cairo_region_intersect(res, r2->rgn);
        else if (mode == 2 /* RGN_OR */)   cairo_region_union(res, r2->rgn);
        else if (mode == 3 /* RGN_XOR */)  cairo_region_xor(res, r2->rgn);
        else if (mode == 4 /* RGN_DIFF */) cairo_region_subtract(res, r2->rgn);
    }
    if (rd->rgn) cairo_region_destroy(rd->rgn);
    rd->rgn = res;
    return rgn_complexity(res);
}

BOOL PtInRegion(HRGN hrgn, int x, int y) {
    WynRegionObj *ro = wyn_handle_get(hrgn, WYN_OBJ_RGN);
    if (!ro || !ro->rgn) return FALSE;
    return cairo_region_contains_point(ro->rgn, x, y) ? TRUE : FALSE;
}

int SelectClipRgn(HDC hdc, HRGN hrgn) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    if (dc->clip_rgn) {
        cairo_region_destroy(dc->clip_rgn);
        dc->clip_rgn = NULL;
    }
    if (hrgn) {
        WynRegionObj *ro = wyn_handle_get(hrgn, WYN_OBJ_RGN);
        if (!ro || !ro->rgn) return 0;
        dc->clip_rgn = cairo_region_copy(ro->rgn);
    }
    apply_dc_clip(dc);
    return dc->clip_rgn ? rgn_complexity(dc->clip_rgn) : 2;
}

int ExcludeClipRect(HDC hdc, int l, int t, int r, int b) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    if (!dc->clip_rgn) {
        cairo_rectangle_int_t full = { 0, 0, dc->width > 0 ? dc->width : 0, dc->height > 0 ? dc->height : 0 };
        dc->clip_rgn = (full.width > 0 && full.height > 0) ? cairo_region_create_rectangle(&full) : cairo_region_create();
    }
    cairo_rectangle_int_t exc = norm_rect(l, t, r, b);
    if (exc.width > 0 && exc.height > 0) {
        cairo_region_subtract_rectangle(dc->clip_rgn, &exc);
    }
    apply_dc_clip(dc);
    return rgn_complexity(dc->clip_rgn);
}

BOOL FillRgn(HDC hdc, HRGN hrgn, HBRUSH hbr) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    WynRegionObj *ro = wyn_handle_get(hrgn, WYN_OBJ_RGN);
    if (!dc || !ro || !ro->rgn) return FALSE;
    int n = cairo_region_num_rectangles(ro->rgn);
    for (int i = 0; i < n; ++i) {
        cairo_rectangle_int_t r;
        cairo_region_get_rectangle(ro->rgn, i, &r);
        RECT rc = { r.x, r.y, r.x + r.width, r.y + r.height };
        FillRect(hdc, &rc, hbr);
    }
    return TRUE;
}

int GetClipBox(HDC hdc, LPRECT lprc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lprc) return 0;
    if (dc->clip_rgn) {
        if (cairo_region_is_empty(dc->clip_rgn)) {
            SetRect(lprc, 0, 0, 0, 0);
            return 1; /* NULLREGION */
        }
        cairo_rectangle_int_t ext;
        cairo_region_get_extents(dc->clip_rgn, &ext);
        SetRect(lprc, ext.x, ext.y, ext.x + ext.width, ext.y + ext.height);
        return cairo_region_num_rectangles(dc->clip_rgn) == 1 ? 2 : 3;
    }
    SetRect(lprc, 0, 0, dc->width > 0 ? dc->width : 0, dc->height > 0 ? dc->height : 0);
    return (dc->width > 0 && dc->height > 0) ? 2 : 1;
}

BOOL DeleteObject(HGDIOBJ hObject) {
    WynObjType t = wyn_handle_type(hObject);
    if (t == WYN_OBJ_PEN) {
        WynPenObj *p = wyn_handle_get(hObject, WYN_OBJ_PEN);
        if (!p || p->is_stock) return TRUE;
        free(p);
        wyn_handle_free(hObject);
        return TRUE;
    }
    if (t == WYN_OBJ_BRUSH) {
        WynBrushObj *b = wyn_handle_get(hObject, WYN_OBJ_BRUSH);
        if (!b || b->is_stock) return TRUE;
        if (b->pattern) cairo_pattern_destroy(b->pattern);
        free(b);
        wyn_handle_free(hObject);
        return TRUE;
    }
    if (t == WYN_OBJ_BITMAP) {
        WynBitmapObj *b = wyn_handle_get(hObject, WYN_OBJ_BITMAP);
        if (!b || b->is_stock) return TRUE;
        if (b->surface) cairo_surface_destroy(b->surface);
        free(b);
        wyn_handle_free(hObject);
        return TRUE;
    }
    if (t == WYN_OBJ_FONT) {
        WynFontObj *f = wyn_handle_get(hObject, WYN_OBJ_FONT);
        if (!f || f->is_stock) return TRUE;
        free(f);
        wyn_handle_free(hObject);
        return TRUE;
    }
    if (t == WYN_OBJ_RGN) {
        WynRegionObj *ro = wyn_handle_get(hObject, WYN_OBJ_RGN);
        if (!ro) return TRUE;
        if (ro->rgn) cairo_region_destroy(ro->rgn);
        free(ro);
        wyn_handle_free(hObject);
        return TRUE;
    }
    if (t == WYN_OBJ_PALETTE) {
        WynPaletteObj *po = wyn_handle_get(hObject, WYN_OBJ_PALETTE);
        if (!po) return TRUE;
        free(po->entries);
        free(po);
        wyn_handle_free(hObject);
        return TRUE;
    }
    return FALSE;
}

int GetObject(HGDIOBJ hgdiobj, int cbBuffer, LPVOID lpvObject) {
    if (!lpvObject) return 0;
    WynObjType t = wyn_handle_type(hgdiobj);
    if (t == WYN_OBJ_BITMAP && cbBuffer >= (int)sizeof(BITMAP)) {
        WynBitmapObj *b = wyn_handle_get(hgdiobj, WYN_OBJ_BITMAP);
        BITMAP *out = (BITMAP *)lpvObject;
        memset(out, 0, sizeof(*out));
        out->bmWidth = b->width;
        out->bmHeight = b->height;
        out->bmWidthBytes = b->width * 4;
        out->bmPlanes = 1;
        out->bmBitsPixel = 32;
        return (int)sizeof(BITMAP);
    }
    return 0;
}

int GetDeviceCaps(HDC hdc, int nIndex) {
    (void)hdc;
    switch (nIndex) {
        case BITSPIXEL:   return 32;
        case PLANES:      return 1;
        case NUMCOLORS:   return 256;
        case LOGPIXELSX:  return 96;
        case LOGPIXELSY:  return 96;
        case HORZSIZE:    return 270;
        case VERTSIZE:    return 203;
        case HORZRES:     return 1024;
        case VERTRES:     return 768;
        case SIZEPALETTE: return 256;
        default:          return 0;
    }
}

/* ---- Drawing primitives ---- */
BOOL BitBlt(HDC hdcDest, int nXDest, int nYDest, int nWidth, int nHeight,
            HDC hdcSrc, int nXSrc, int nYSrc, DWORD dwRop) {
    WynDCObj *dst = wyn_handle_get(hdcDest, WYN_OBJ_DC);
    if (!dst || nWidth <= 0 || nHeight <= 0) return FALSE;

    if (dwRop == BLACKNESS) {
        cairo_save(dst->cr);
        cairo_set_source_rgb(dst->cr, 0, 0, 0);
        cairo_rectangle(dst->cr, nXDest, nYDest, nWidth, nHeight);
        cairo_fill(dst->cr);
        cairo_restore(dst->cr);
        return TRUE;
    }
    if (dwRop == WHITENESS) {
        cairo_save(dst->cr);
        cairo_set_source_rgb(dst->cr, 1, 1, 1);
        cairo_rectangle(dst->cr, nXDest, nYDest, nWidth, nHeight);
        cairo_fill(dst->cr);
        cairo_restore(dst->cr);
        return TRUE;
    }
    if (dwRop == PATCOPY) {
        return PatBlt(hdcDest, nXDest, nYDest, nWidth, nHeight, PATCOPY);
    }
    if (dwRop == DSTINVERT) {
        return PatBlt(hdcDest, nXDest, nYDest, nWidth, nHeight, DSTINVERT);
    }

    WynDCObj *src = wyn_handle_get(hdcSrc, WYN_OBJ_DC);
    if (!src || !src->surface) return FALSE;

    cairo_surface_flush(src->surface);
    if ((dwRop == SRCAND || dwRop == SRCPAINT || dwRop == SRCINVERT || dwRop == NOTSRCCOPY) && dst->surface) {
        cairo_surface_flush(dst->surface);
        int dw = cairo_image_surface_get_width(dst->surface);
        int dh = cairo_image_surface_get_height(dst->surface);
        int dstride = cairo_image_surface_get_stride(dst->surface);
        unsigned char *dbits = cairo_image_surface_get_data(dst->surface);
        int sw = cairo_image_surface_get_width(src->surface);
        int sh = cairo_image_surface_get_height(src->surface);
        int sstride = cairo_image_surface_get_stride(src->surface);
        unsigned char *sbits = cairo_image_surface_get_data(src->surface);
        for (int y = 0; y < nHeight; ++y) {
            int dy = nYDest + dst->origin_y + y;
            int sy = nYSrc + src->origin_y + y;
            if (dy < 0 || dy >= dh || sy < 0 || sy >= sh) continue;
            uint32_t *drow = (uint32_t *)(dbits + dy * dstride);
            uint32_t *srow = (uint32_t *)(sbits + sy * sstride);
            for (int x = 0; x < nWidth; ++x) {
                int dx = nXDest + dst->origin_x + x;
                int sx = nXSrc + src->origin_x + x;
                if (dx < 0 || dx >= dw || sx < 0 || sx >= sw) continue;
                uint32_t sp = srow[sx] & 0x00FFFFFFU;
                uint32_t dp = drow[dx] & 0x00FFFFFFU;
                uint32_t rp = sp;
                if (dwRop == SRCAND) rp = dp & sp;
                else if (dwRop == SRCPAINT) rp = dp | sp;
                else if (dwRop == SRCINVERT) rp = dp ^ sp;
                else if (dwRop == NOTSRCCOPY) rp = (~sp) & 0x00FFFFFFU;
                drow[dx] = 0xFF000000U | rp;
            }
        }
        cairo_surface_mark_dirty(dst->surface);
        return TRUE;
    }

    WynBitmapObj *src_bmp = src->selected_bmp ? wyn_handle_get(src->selected_bmp, WYN_OBJ_BITMAP) : NULL;
    WynBitmapObj *dst_bmp = dst->selected_bmp ? wyn_handle_get(dst->selected_bmp, WYN_OBJ_BITMAP) : NULL;
    if (dwRop == SRCCOPY && src_bmp && src_bmp->bpp == 1 && (!dst_bmp || dst_bmp->bpp != 1) && dst->surface) {
        /* GDI mono-to-color Blt: 0-bit -> dst text color, 1-bit -> dst bk color. */
        cairo_surface_flush(dst->surface);
        int dw = cairo_image_surface_get_width(dst->surface);
        int dh = cairo_image_surface_get_height(dst->surface);
        int dstride = cairo_image_surface_get_stride(dst->surface);
        unsigned char *dbits = cairo_image_surface_get_data(dst->surface);
        int sw = cairo_image_surface_get_width(src->surface);
        int sh = cairo_image_surface_get_height(src->surface);
        int sstride = cairo_image_surface_get_stride(src->surface);
        unsigned char *sbits = cairo_image_surface_get_data(src->surface);
        uint32_t fg = 0xFF000000U | ((uint32_t)GetRValue(dst->text_color) << 16) |
                      ((uint32_t)GetGValue(dst->text_color) << 8) | GetBValue(dst->text_color);
        uint32_t bg = 0xFF000000U | ((uint32_t)GetRValue(dst->bk_color) << 16) |
                      ((uint32_t)GetGValue(dst->bk_color) << 8) | GetBValue(dst->bk_color);
        for (int y = 0; y < nHeight; ++y) {
            int dy = nYDest + dst->origin_y + y;
            int sy = nYSrc + src->origin_y + y;
            if (dy < 0 || dy >= dh || sy < 0 || sy >= sh) continue;
            uint32_t *drow = (uint32_t *)(dbits + dy * dstride);
            uint32_t *srow = (uint32_t *)(sbits + sy * sstride);
            for (int x = 0; x < nWidth; ++x) {
                int dx = nXDest + dst->origin_x + x;
                int sx = nXSrc + src->origin_x + x;
                if (dx < 0 || dx >= dw || sx < 0 || sx >= sw) continue;
                drow[dx] = (srow[sx] & 0x00FFFFFFU) ? bg : fg;
            }
        }
        cairo_surface_mark_dirty(dst->surface);
        mark_dc_dirty(dst);
        return TRUE;
    }

    cairo_save(dst->cr);
    cairo_set_source_surface(dst->cr, src->surface,
                             (double)(nXDest - nXSrc - src->origin_x),
                             (double)(nYDest - nYSrc - src->origin_y));
    cairo_pattern_set_filter(cairo_get_source(dst->cr), CAIRO_FILTER_NEAREST);
    cairo_rectangle(dst->cr, nXDest, nYDest, nWidth, nHeight);
    cairo_fill(dst->cr);
    cairo_restore(dst->cr);
    mark_dc_dirty(dst);
    return TRUE;
}

BOOL StretchBlt(HDC hdcDest, int nXDest, int nYDest, int nWDest, int nHDest,
                HDC hdcSrc, int nXSrc, int nYSrc, int nWSrc, int nHSrc, DWORD dwRop) {
    if (nWDest == nWSrc && nHDest == nHSrc) {
        return BitBlt(hdcDest, nXDest, nYDest, nWDest, nHDest, hdcSrc, nXSrc, nYSrc, dwRop);
    }
    WynDCObj *dst = wyn_handle_get(hdcDest, WYN_OBJ_DC);
    WynDCObj *src = wyn_handle_get(hdcSrc, WYN_OBJ_DC);
    if (!dst || !src || !src->surface || nWDest <= 0 || nHDest <= 0 || nWSrc <= 0 || nHSrc <= 0) {
        return FALSE;
    }
    cairo_surface_flush(src->surface);
    cairo_save(dst->cr);
    cairo_translate(dst->cr, (double)nXDest, (double)nYDest);
    cairo_scale(dst->cr, (double)nWDest / (double)nWSrc, (double)nHDest / (double)nHSrc);
    cairo_set_source_surface(dst->cr, src->surface,
                             (double)(-nXSrc - src->origin_x),
                             (double)(-nYSrc - src->origin_y));
    cairo_pattern_set_filter(cairo_get_source(dst->cr), CAIRO_FILTER_NEAREST);
    cairo_rectangle(dst->cr, 0, 0, nWSrc, nHSrc);
    cairo_fill(dst->cr);
    cairo_restore(dst->cr);
    return TRUE;
}

BOOL PatBlt(HDC hdc, int nXLeft, int nYLeft, int nWidth, int nHeight, DWORD dwRop) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    if ((dwRop == DSTINVERT || dwRop == PATINVERT) && dc->surface) {
        cairo_surface_flush(dc->surface);
        int dw = cairo_image_surface_get_width(dc->surface);
        int dh = cairo_image_surface_get_height(dc->surface);
        int dstride = cairo_image_surface_get_stride(dc->surface);
        unsigned char *dbits = cairo_image_surface_get_data(dc->surface);
        uint32_t mask = 0x00FFFFFFU;
        if (dwRop == PATINVERT) {
            WynBrushObj *b = wyn_handle_get(dc->selected_brush, WYN_OBJ_BRUSH);
            if (b && b->style == BS_SOLID) {
                mask = ((uint32_t)GetRValue(b->color) << 16) |
                       ((uint32_t)GetGValue(b->color) << 8) |
                       (uint32_t)GetBValue(b->color);
            }
        }
        for (int y = 0; y < nHeight; ++y) {
            int dy = nYLeft + dc->origin_y + y;
            if (dy < 0 || dy >= dh) continue;
            uint32_t *drow = (uint32_t *)(dbits + dy * dstride);
            for (int x = 0; x < nWidth; ++x) {
                int dx = nXLeft + dc->origin_x + x;
                if (dx < 0 || dx >= dw) continue;
                drow[dx] = 0xFF000000U | ((drow[dx] & 0x00FFFFFFU) ^ mask);
            }
        }
        cairo_surface_mark_dirty(dc->surface);
        mark_dc_dirty(dc);
        return TRUE;
    }
    WynBrushObj *b = wyn_handle_get(dc->selected_brush, WYN_OBJ_BRUSH);
    if (dwRop == BLACKNESS) {
        cairo_set_source_rgb(dc->cr, 0, 0, 0);
    } else if (dwRop == WHITENESS) {
        cairo_set_source_rgb(dc->cr, 1, 1, 1);
    } else if (b && (b->style == BS_PATTERN || b->style == BS_HATCHED) && b->pattern) {
        cairo_save(dc->cr);
        if (b->style == BS_HATCHED && dc->bk_mode == OPAQUE) {
            double r, g, bl;
            wyn_colorref_to_rgb(dc->bk_color, &r, &g, &bl);
            cairo_set_source_rgb(dc->cr, r, g, bl);
            cairo_rectangle(dc->cr, nXLeft, nYLeft, nWidth, nHeight);
            cairo_fill(dc->cr);
        }
        cairo_matrix_t m;
        cairo_matrix_init_translate(&m, (double)-dc->brush_org_x, (double)-dc->brush_org_y);
        cairo_pattern_set_matrix(b->pattern, &m);
        cairo_set_source(dc->cr, b->pattern);
        cairo_rectangle(dc->cr, nXLeft, nYLeft, nWidth, nHeight);
        cairo_fill(dc->cr);
        cairo_restore(dc->cr);
        mark_dc_dirty(dc);
        return TRUE;
    } else if (b && b->style == BS_SOLID) {
        double r, g, bl;
        wyn_colorref_to_rgb(b->color, &r, &g, &bl);
        cairo_set_source_rgb(dc->cr, r, g, bl);
    } else {
        return TRUE;
    }
    cairo_rectangle(dc->cr, nXLeft, nYLeft, nWidth, nHeight);
    cairo_fill(dc->cr);
    mark_dc_dirty(dc);
    return TRUE;
}

int SetDIBitsToDevice(HDC hdc, int XDest, int YDest, DWORD dwWidth, DWORD dwHeight,
                      int XSrc, int YSrc, UINT uStartScan, UINT cScanLines,
                      const void *lpvBits, const BITMAPINFO *lpbmi, UINT fuColorUse) {
    (void)uStartScan; (void)fuColorUse;
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpvBits || !lpbmi || dwWidth == 0 || dwHeight == 0) return 0;

    int copy_w = (int)dwWidth;
    int copy_h = (int)dwHeight;
    int block_rows = cScanLines ? (int)cScanLines : copy_h;

    cairo_surface_t *tmp = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, copy_w, copy_h);
    cairo_surface_flush(tmp);
    uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(tmp);
    int stride_px = cairo_image_surface_get_stride(tmp) / 4;
    int flip = (lpbmi->bmiHeader.biHeight > 0);
    decode_dib_rows_into(dst, stride_px, 0, 0, copy_w, copy_h, XSrc, YSrc, block_rows,
                         (const uint8_t *)lpvBits, lpbmi, flip);
    cairo_surface_mark_dirty(tmp);

    cairo_save(dc->cr);
    cairo_set_source_surface(dc->cr, tmp, (double)XDest, (double)YDest);
    cairo_pattern_set_filter(cairo_get_source(dc->cr), CAIRO_FILTER_NEAREST);
    cairo_rectangle(dc->cr, XDest, YDest, copy_w, copy_h);
    cairo_fill(dc->cr);
    cairo_restore(dc->cr);
    cairo_surface_destroy(tmp);
    return copy_h;
}

static void fill_default_dib_palette(RGBQUAD *pal, int bpp) {
    static const uint8_t vga16[16][3] = {
        {0,0,0}, {128,0,0}, {0,128,0}, {128,128,0},
        {0,0,128}, {128,0,128}, {0,128,128}, {192,192,192},
        {128,128,128}, {255,0,0}, {0,255,0}, {255,255,0},
        {0,0,255}, {255,0,255}, {0,255,255}, {255,255,255}
    };
    if (bpp == 1) {
        pal[0].rgbRed = pal[0].rgbGreen = pal[0].rgbBlue = 0;   pal[0].rgbReserved = 0;
        pal[1].rgbRed = pal[1].rgbGreen = pal[1].rgbBlue = 255; pal[1].rgbReserved = 0;
    } else if (bpp == 4) {
        for (int i = 0; i < 16; ++i) {
            pal[i].rgbRed = vga16[i][0];
            pal[i].rgbGreen = vga16[i][1];
            pal[i].rgbBlue = vga16[i][2];
            pal[i].rgbReserved = 0;
        }
    } else if (bpp == 8) {
        int idx = 0;
        for (int i = 0; i < 16; ++i) {
            pal[idx].rgbRed = vga16[i][0];
            pal[idx].rgbGreen = vga16[i][1];
            pal[idx].rgbBlue = vga16[i][2];
            pal[idx++].rgbReserved = 0;
        }
        for (int r = 0; r < 6; ++r) {
            for (int g = 0; g < 6; ++g) {
                for (int b = 0; b < 6; ++b) {
                    pal[idx].rgbRed = (BYTE)(r * 51);
                    pal[idx].rgbGreen = (BYTE)(g * 51);
                    pal[idx].rgbBlue = (BYTE)(b * 51);
                    pal[idx++].rgbReserved = 0;
                }
            }
        }
        for (int i = 0; i < 24; ++i) {
            BYTE v = (BYTE)(i * 11);
            pal[idx].rgbRed = pal[idx].rgbGreen = pal[idx].rgbBlue = v;
            pal[idx++].rgbReserved = 0;
        }
    }
}

static int nearest_dib_palette_index(const RGBQUAD *pal, int ncolors, int r, int g, int b) {
    int best = 0;
    int best_dist = 0x7FFFFFFF;
    for (int i = 0; i < ncolors; ++i) {
        int dr = r - (int)pal[i].rgbRed;
        int dg = g - (int)pal[i].rgbGreen;
        int db = b - (int)pal[i].rgbBlue;
        int d = dr * dr + dg * dg + db * db;
        if (d < best_dist) {
            best_dist = d;
            best = i;
            if (d == 0) break;
        }
    }
    return best;
}

int GetDIBits(HDC hdc, HBITMAP hbm, UINT uStartScan, UINT cScanLines,
              void *lpvBits, LPBITMAPINFO lpbmi, UINT fuColorUse) {
    (void)hdc; (void)fuColorUse;
    WynBitmapObj *b = wyn_handle_get(hbm, WYN_OBJ_BITMAP);
    if (!b || !b->surface || !lpbmi) return 0;

    int w = b->width;
    int h = b->height;
    BITMAPINFOHEADER *bih = &lpbmi->bmiHeader;
    if (bih->biBitCount == 0) {
        bih->biSize = sizeof(BITMAPINFOHEADER);
        bih->biWidth = w;
        bih->biHeight = h;
        bih->biPlanes = 1;
        bih->biBitCount = 24;
        bih->biCompression = 0;
        bih->biSizeImage = (DWORD)(((w * 3 + 3) & ~3) * h);
        return h;
    }
    int bpp = bih->biBitCount;
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) {
        bpp = 24;
        bih->biBitCount = 24;
    }
    int ncolors = (bpp <= 8) ? (1 << bpp) : 0;
    if (ncolors > 0) fill_default_dib_palette(lpbmi->bmiColors, bpp);

    int row_bytes = ((w * bpp + 31) / 32) * 4;
    bih->biPlanes = 1;
    bih->biWidth = w;
    bih->biCompression = 0;
    bih->biSizeImage = (DWORD)(row_bytes * h);

    if (!lpvBits || cScanLines == 0) return h;
    if ((int)uStartScan >= h) return 0;
    int count = (int)cScanLines;
    if ((int)uStartScan + count > h) count = h - (int)uStartScan;

    int top_down = (bih->biHeight < 0);
    cairo_surface_flush(b->surface);
    const uint32_t *src = (const uint32_t *)cairo_image_surface_get_data(b->surface);
    int stride_px = cairo_image_surface_get_stride(b->surface) / 4;
    uint8_t *out = (uint8_t *)lpvBits;

    for (int i = 0; i < count; ++i) {
        int dib_row = (int)uStartScan + i;
        int src_y = top_down ? dib_row : (h - 1 - dib_row);
        if (src_y < 0 || src_y >= h) continue;
        const uint32_t *srow = src + (size_t)src_y * (size_t)stride_px;
        uint8_t *drow = out + (size_t)i * (size_t)row_bytes;
        memset(drow, 0, (size_t)row_bytes);
        for (int x = 0; x < w; ++x) {
            uint32_t px = srow[x];
            int r = (int)((px >> 16) & 0xFFU);
            int g = (int)((px >> 8) & 0xFFU);
            int bl = (int)(px & 0xFFU);
            if (bpp == 1) {
                int lum = (r * 30 + g * 59 + bl * 11) / 100;
                if (lum >= 128) drow[x >> 3] |= (uint8_t)(1U << (7 - (x & 7)));
            } else if (bpp == 4) {
                int idx = nearest_dib_palette_index(lpbmi->bmiColors, 16, r, g, bl);
                if (x & 1) drow[x >> 1] |= (uint8_t)(idx & 0x0F);
                else drow[x >> 1] |= (uint8_t)((idx & 0x0F) << 4);
            } else if (bpp == 8) {
                drow[x] = (uint8_t)nearest_dib_palette_index(lpbmi->bmiColors, 256, r, g, bl);
            } else if (bpp == 24) {
                drow[x * 3 + 0] = (uint8_t)bl;
                drow[x * 3 + 1] = (uint8_t)g;
                drow[x * 3 + 2] = (uint8_t)r;
            } else if (bpp == 32) {
                drow[x * 4 + 0] = (uint8_t)bl;
                drow[x * 4 + 1] = (uint8_t)g;
                drow[x * 4 + 2] = (uint8_t)r;
                drow[x * 4 + 3] = 0;
            }
        }
    }
    return count;
}

int SetDIBits(HDC hdc, HBITMAP hbm, UINT uStartScan, UINT cScanLines,
              const void *lpvBits, const BITMAPINFO *lpbmi, UINT fuColorUse) {
    (void)hdc; (void)fuColorUse;
    WynBitmapObj *b = wyn_handle_get(hbm, WYN_OBJ_BITMAP);
    if (!b || !b->surface || !lpvBits || !lpbmi || cScanLines == 0) return 0;

    int w = b->width;
    int h = b->height;
    int src_w = lpbmi->bmiHeader.biWidth;
    if (src_w > 0 && src_w < w) w = src_w;
    int copy_h = (int)cScanLines;
    if ((int)uStartScan >= h) return 0;
    if ((int)uStartScan + copy_h > h) copy_h = h - (int)uStartScan;
    int flip = (lpbmi->bmiHeader.biHeight > 0);
    int dst_y = flip ? (h - (int)uStartScan - copy_h) : (int)uStartScan;
    if (dst_y < 0) dst_y = 0;
    if (dst_y + copy_h > h) copy_h = h - dst_y;

    cairo_surface_flush(b->surface);
    uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(b->surface);
    int stride_px = cairo_image_surface_get_stride(b->surface) / 4;
    decode_dib_rows_into(dst, stride_px, 0, dst_y, w, copy_h, 0, 0,
                         (int)cScanLines, (const uint8_t *)lpvBits, lpbmi, flip);
    cairo_surface_mark_dirty(b->surface);
    return copy_h;
}

COLORREF SetPixel(HDC hdc, int X, int Y, COLORREF crColor) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    double r, g, b;
    wyn_colorref_to_rgb(crColor, &r, &g, &b);
    cairo_set_source_rgb(dc->cr, r, g, b);
    cairo_rectangle(dc->cr, X, Y, 1, 1);
    cairo_fill(dc->cr);
    return crColor;
}

COLORREF GetPixel(HDC hdc, int X, int Y) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !dc->surface) return 0;
    int px = X + dc->origin_x;
    int py = Y + dc->origin_y;
    int sw = cairo_image_surface_get_width(dc->surface);
    int sh = cairo_image_surface_get_height(dc->surface);
    if (px < 0 || py < 0 || px >= sw || py >= sh) return 0;
    cairo_surface_flush(dc->surface);
    const uint32_t *data = (const uint32_t *)cairo_image_surface_get_data(dc->surface);
    int stride_px = cairo_image_surface_get_stride(dc->surface) / 4;
    return argb_to_colorref(data[py * stride_px + px]);
}

static uint8_t rop2_byte(uint8_t d, uint8_t p, int rop2) {
    switch (rop2) {
        case R2_BLACK:       return 0x00;
        case R2_NOTMERGEPEN: return (uint8_t)~(p | d);
        case R2_MASKNOTPEN:  return (uint8_t)((~p) & d);
        case R2_NOTCOPYPEN:  return (uint8_t)(~p);
        case R2_MASKPENNOT:  return (uint8_t)(p & (~d));
        case R2_NOT:         return (uint8_t)(~d);
        case R2_XORPEN:      return (uint8_t)(p ^ d);
        case R2_NOTMASKPEN:  return (uint8_t)~(p & d);
        case R2_MASKPEN:     return (uint8_t)(p & d);
        case R2_NOTXORPEN:   return (uint8_t)~(p ^ d);
        case R2_NOP:         return d;
        case R2_MERGENOTPEN: return (uint8_t)((~p) | d);
        case R2_COPYPEN:     return p;
        case R2_MERGEPENNOT: return (uint8_t)(p | (~d));
        case R2_MERGEPEN:    return (uint8_t)(p | d);
        case R2_WHITE:       return 0xFF;
        default:             return p;
    }
}

static void rop2_apply_mask_bbox(WynDCObj *dc, cairo_path_t *path,
                                 int do_fill, int do_stroke,
                                 double stroke_w, COLORREF color) {
    if (!dc || !dc->surface || !path) return;
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    cairo_new_path(dc->cr);
    cairo_append_path(dc->cr, path);
    cairo_path_extents(dc->cr, &x1, &y1, &x2, &y2);
    cairo_new_path(dc->cr);
    cairo_user_to_device(dc->cr, &x1, &y1);
    cairo_user_to_device(dc->cr, &x2, &y2);

    int pad = do_stroke ? (int)ceil(stroke_w) + 2 : 1;
    int bx0 = (int)floor(x1 < x2 ? x1 : x2) - pad;
    int by0 = (int)floor(y1 < y2 ? y1 : y2) - pad;
    int bx1 = (int)ceil(x1 > x2 ? x1 : x2) + pad;
    int by1 = (int)ceil(y1 > y2 ? y1 : y2) + pad;

    int sw = cairo_image_surface_get_width(dc->surface);
    int sh = cairo_image_surface_get_height(dc->surface);
    int cx0 = dc->hwnd ? dc->origin_x : 0;
    int cy0 = dc->hwnd ? dc->origin_y : 0;
    int cx1 = dc->hwnd ? (dc->origin_x + dc->width) : sw;
    int cy1 = dc->hwnd ? (dc->origin_y + dc->height) : sh;
    if (cx0 < 0) cx0 = 0;
    if (cy0 < 0) cy0 = 0;
    if (cx1 > sw) cx1 = sw;
    if (cy1 > sh) cy1 = sh;
    if (bx0 < cx0) bx0 = cx0;
    if (by0 < cy0) by0 = cy0;
    if (bx1 > cx1) bx1 = cx1;
    if (by1 > cy1) by1 = cy1;
    int bw = bx1 - bx0;
    int bh = by1 - by0;
    if (bw <= 0 || bh <= 0) return;

    cairo_surface_t *mask = cairo_image_surface_create(CAIRO_FORMAT_A8, bw, bh);
    cairo_t *mcr = cairo_create(mask);
    cairo_set_antialias(mcr, CAIRO_ANTIALIAS_NONE);
    cairo_matrix_t mat;
    cairo_get_matrix(dc->cr, &mat);
    mat.x0 -= (double)bx0;
    mat.y0 -= (double)by0;
    cairo_set_matrix(mcr, &mat);
    cairo_set_source_rgba(mcr, 1, 1, 1, 1);
    cairo_append_path(mcr, path);
    if (do_fill && do_stroke) {
        cairo_fill_preserve(mcr);
        cairo_set_line_width(mcr, stroke_w);
        cairo_stroke(mcr);
    } else if (do_fill) {
        cairo_fill(mcr);
    } else if (do_stroke) {
        cairo_set_line_width(mcr, stroke_w);
        cairo_stroke(mcr);
    }
    cairo_destroy(mcr);
    cairo_surface_flush(mask);
    cairo_surface_flush(dc->surface);

    const uint8_t *mdata = cairo_image_surface_get_data(mask);
    int mstride = cairo_image_surface_get_stride(mask);
    uint32_t *ddata = (uint32_t *)cairo_image_surface_get_data(dc->surface);
    int dstride_px = cairo_image_surface_get_stride(dc->surface) / 4;
    uint8_t pr = GetRValue(color);
    uint8_t pg = GetGValue(color);
    uint8_t pb = GetBValue(color);

    for (int y = 0; y < bh; ++y) {
        const uint8_t *mr = mdata + (size_t)y * (size_t)mstride;
        uint32_t *dr = ddata + (size_t)(by0 + y) * (size_t)dstride_px + bx0;
        for (int x = 0; x < bw; ++x) {
            if (mr[x] < 128) continue;
            uint32_t px = dr[x];
            uint8_t r = rop2_byte((uint8_t)((px >> 16) & 0xFFU), pr, dc->rop2);
            uint8_t g = rop2_byte((uint8_t)((px >> 8) & 0xFFU), pg, dc->rop2);
            uint8_t b = rop2_byte((uint8_t)(px & 0xFFU), pb, dc->rop2);
            dr[x] = 0xFF000000U | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
        }
    }
    cairo_surface_mark_dirty(dc->surface);
    cairo_surface_destroy(mask);
}

static void paint_path_with_rop2(WynDCObj *dc, WynBrushObj *b, WynPenObj *p) {
    int has_fill = (b && b->style == BS_SOLID);
    int has_stroke = (p && p->style != PS_NULL);
    if (!has_fill && !has_stroke) {
        cairo_new_path(dc->cr);
        return;
    }
    if (dc->rop2 != R2_COPYPEN) {
        cairo_path_t *path = cairo_copy_path(dc->cr);
        double sw = has_stroke ? (double)p->width : 1.0;
        if (has_fill && has_stroke && b->color == p->color) {
            /* Single mask avoids double-inverting overlapping border pixels. */
            rop2_apply_mask_bbox(dc, path, 1, 1, sw, b->color);
        } else {
            if (has_fill) rop2_apply_mask_bbox(dc, path, 1, 0, sw, b->color);
            if (has_stroke) rop2_apply_mask_bbox(dc, path, 0, 1, sw, p->color);
        }
        cairo_path_destroy(path);
        return;
    }
    if (has_fill) {
        double r, g, bl;
        wyn_colorref_to_rgb(b->color, &r, &g, &bl);
        cairo_set_source_rgb(dc->cr, r, g, bl);
        if (has_stroke) cairo_fill_preserve(dc->cr);
        else cairo_fill(dc->cr);
    }
    if (has_stroke) {
        double r, g, bl;
        wyn_colorref_to_rgb(p->color, &r, &g, &bl);
        cairo_set_source_rgb(dc->cr, r, g, bl);
        cairo_set_line_width(dc->cr, (double)p->width);
        cairo_stroke(dc->cr);
    }
}

int SetROP2(HDC hdc, int fnDrawMode) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    int prev = dc->rop2;
    dc->rop2 = fnDrawMode;
    return prev;
}

int GetROP2(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    return dc ? dc->rop2 : R2_COPYPEN;
}

BOOL Polyline(HDC hdc, const POINT *lppt, int cPoints) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lppt || cPoints < 2) return FALSE;
    WynPenObj *p = wyn_handle_get(dc->selected_pen, WYN_OBJ_PEN);
    if (!p || p->style == PS_NULL) {
        if (dc->rop2 != R2_NOT && dc->rop2 != R2_WHITE && dc->rop2 != R2_BLACK) return TRUE;
    }
    cairo_new_path(dc->cr);
    cairo_move_to(dc->cr, (double)lppt[0].x + 0.5, (double)lppt[0].y + 0.5);
    for (int i = 1; i < cPoints; ++i) {
        cairo_line_to(dc->cr, (double)lppt[i].x + 0.5, (double)lppt[i].y + 0.5);
    }
    if (dc->rop2 != R2_COPYPEN) {
        cairo_path_t *path = cairo_copy_path(dc->cr);
        double sw = (p && p->width > 0) ? (double)p->width : 1.0;
        COLORREF col = p ? p->color : RGB(0, 0, 0);
        rop2_apply_mask_bbox(dc, path, 0, 1, sw, col);
        cairo_path_destroy(path);
    } else {
        cairo_save(dc->cr);
        double r, g, b;
        wyn_colorref_to_rgb(p ? p->color : RGB(0, 0, 0), &r, &g, &b);
        cairo_set_source_rgb(dc->cr, r, g, b);
        cairo_set_line_width(dc->cr, (double)((p && p->width > 0) ? p->width : 1));
        cairo_stroke(dc->cr);
        cairo_restore(dc->cr);
    }
    return TRUE;
}

BOOL MoveTo(HDC hdc, int X, int Y) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    dc->cur_x = X;
    dc->cur_y = Y;
    return TRUE;
}

BOOL LineTo(HDC hdc, int XEnd, int YEnd) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    WynPenObj *p = wyn_handle_get(dc->selected_pen, WYN_OBJ_PEN);
    if (!p || p->style == PS_NULL) {
        if (dc->rop2 != R2_NOT && dc->rop2 != R2_WHITE && dc->rop2 != R2_BLACK) {
            dc->cur_x = XEnd;
            dc->cur_y = YEnd;
            return TRUE;
        }
    }
    /* Match Win16 LineTo: draws from (cur_x, cur_y) up to (but not including) endpoint. */
    cairo_new_path(dc->cr);
    cairo_move_to(dc->cr, (double)dc->cur_x + 0.5, (double)dc->cur_y + 0.5);
    cairo_line_to(dc->cr, (double)XEnd + 0.5, (double)YEnd + 0.5);
    if (dc->rop2 != R2_COPYPEN) {
        cairo_path_t *path = cairo_copy_path(dc->cr);
        double sw = (p && p->width > 0) ? (double)p->width : 1.0;
        COLORREF col = p ? p->color : RGB(0, 0, 0);
        rop2_apply_mask_bbox(dc, path, 0, 1, sw, col);
        cairo_path_destroy(path);
    } else {
        cairo_save(dc->cr);
        double r, g, b;
        wyn_colorref_to_rgb(p->color, &r, &g, &b);
        cairo_set_source_rgb(dc->cr, r, g, b);
        cairo_set_line_width(dc->cr, (double)p->width);
        cairo_stroke(dc->cr);
        cairo_restore(dc->cr);
    }
    dc->cur_x = XEnd;
    dc->cur_y = YEnd;
    return TRUE;
}

BOOL Rectangle(HDC hdc, int nLeftRect, int nTopRect, int nRightRect, int nBottomRect) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    int w = nRightRect - nLeftRect;
    int h = nBottomRect - nTopRect;
    if (w <= 0 || h <= 0) return TRUE;
    WynBrushObj *b = wyn_handle_get(dc->selected_brush, WYN_OBJ_BRUSH);
    WynPenObj *p = wyn_handle_get(dc->selected_pen, WYN_OBJ_PEN);
    if (dc->rop2 != R2_COPYPEN) {
        cairo_new_path(dc->cr);
        cairo_rectangle(dc->cr, nLeftRect + 0.5, nTopRect + 0.5, w - 1, h - 1);
        paint_path_with_rop2(dc, b, p);
        return TRUE;
    }
    if (b && b->style == BS_SOLID) {
        double r, g, bl;
        wyn_colorref_to_rgb(b->color, &r, &g, &bl);
        cairo_set_source_rgb(dc->cr, r, g, bl);
        cairo_rectangle(dc->cr, nLeftRect, nTopRect, w, h);
        cairo_fill(dc->cr);
    }
    if (p && p->style != PS_NULL) {
        double r, g, bl;
        wyn_colorref_to_rgb(p->color, &r, &g, &bl);
        cairo_set_source_rgb(dc->cr, r, g, bl);
        cairo_set_line_width(dc->cr, (double)p->width);
        cairo_rectangle(dc->cr, nLeftRect + 0.5, nTopRect + 0.5, w - 1, h - 1);
        cairo_stroke(dc->cr);
    }
    return TRUE;
}

BOOL RoundRect(HDC hdc, int nLeftRect, int nTopRect, int nRightRect, int nBottomRect, int nWidth, int nHeight) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    double x = (double)nLeftRect + 0.5;
    double y = (double)nTopRect + 0.5;
    double w = (double)(nRightRect - nLeftRect - 1);
    double h = (double)(nBottomRect - nTopRect - 1);
    double r = (double)(nWidth < nHeight ? nWidth : nHeight) / 2.0;
    if (w <= 0 || h <= 0) return TRUE;
    if (r > w / 2.0) r = w / 2.0;
    if (r > h / 2.0) r = h / 2.0;
    if (r < 0) r = 0;

    cairo_new_sub_path(dc->cr);
    cairo_arc(dc->cr, x + w - r, y + r, r, -M_PI / 2.0, 0);
    cairo_arc(dc->cr, x + w - r, y + h - r, r, 0, M_PI / 2.0);
    cairo_arc(dc->cr, x + r, y + h - r, r, M_PI / 2.0, M_PI);
    cairo_arc(dc->cr, x + r, y + r, r, M_PI, 3.0 * M_PI / 2.0);
    cairo_close_path(dc->cr);

    WynBrushObj *b = wyn_handle_get(dc->selected_brush, WYN_OBJ_BRUSH);
    WynPenObj *p = wyn_handle_get(dc->selected_pen, WYN_OBJ_PEN);
    paint_path_with_rop2(dc, b, p);
    return TRUE;
}

BOOL Ellipse(HDC hdc, int nLeftRect, int nTopRect, int nRightRect, int nBottomRect) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    double cx = (nLeftRect + nRightRect) / 2.0;
    double cy = (nTopRect + nBottomRect) / 2.0;
    double rx = (nRightRect - nLeftRect) / 2.0;
    double ry = (nBottomRect - nTopRect) / 2.0;
    if (rx <= 0 || ry <= 0) return TRUE;
    cairo_save(dc->cr);
    cairo_translate(dc->cr, cx, cy);
    cairo_scale(dc->cr, rx, ry);
    cairo_arc(dc->cr, 0, 0, 1.0, 0, 2.0 * M_PI);
    cairo_restore(dc->cr);
    WynBrushObj *b = wyn_handle_get(dc->selected_brush, WYN_OBJ_BRUSH);
    WynPenObj *p = wyn_handle_get(dc->selected_pen, WYN_OBJ_PEN);
    paint_path_with_rop2(dc, b, p);
    return TRUE;
}

int FillRect(HDC hDC, const RECT *lprc, HBRUSH hbr) {
    WynDCObj *dc = wyn_handle_get(hDC, WYN_OBJ_DC);
    if (!dc || !lprc) return 0;
    COLORREF col = RGB(192, 192, 192);
    WynBrushObj *b = wyn_handle_get(hbr, WYN_OBJ_BRUSH);
    if (b && (b->style == BS_PATTERN || b->style == BS_HATCHED) && b->pattern) {
        cairo_save(dc->cr);
        if (b->style == BS_HATCHED && dc->bk_mode == OPAQUE) {
            double r, g, bl;
            wyn_colorref_to_rgb(dc->bk_color, &r, &g, &bl);
            cairo_set_source_rgb(dc->cr, r, g, bl);
            cairo_rectangle(dc->cr, lprc->left, lprc->top, lprc->right - lprc->left, lprc->bottom - lprc->top);
            cairo_fill(dc->cr);
        }
        cairo_matrix_t m;
        cairo_matrix_init_translate(&m, (double)-dc->brush_org_x, (double)-dc->brush_org_y);
        cairo_pattern_set_matrix(b->pattern, &m);
        cairo_set_source(dc->cr, b->pattern);
        cairo_rectangle(dc->cr, lprc->left, lprc->top, lprc->right - lprc->left, lprc->bottom - lprc->top);
        cairo_fill(dc->cr);
        cairo_restore(dc->cr);
        mark_dc_dirty(dc);
        return 1;
    }
    if (b && b->style == BS_SOLID) {
        col = b->color;
    } else if (hbr > 0 && hbr < 32) {
        col = GetSysColor((int)(hbr - 1));
    } else if (b && b->style == BS_NULL) {
        return 1;
    }
    double r, g, bl;
    wyn_colorref_to_rgb(col, &r, &g, &bl);
    cairo_set_source_rgb(dc->cr, r, g, bl);
    cairo_rectangle(dc->cr, lprc->left, lprc->top, lprc->right - lprc->left, lprc->bottom - lprc->top);
    cairo_fill(dc->cr);
    mark_dc_dirty(dc);
    return 1;
}

int FrameRect(HDC hDC, const RECT *lprc, HBRUSH hbr) {
    WynDCObj *dc = wyn_handle_get(hDC, WYN_OBJ_DC);
    WynBrushObj *b = wyn_handle_get(hbr, WYN_OBJ_BRUSH);
    if (!dc || !lprc || !b || b->style != BS_SOLID) return 0;
    double r, g, bl;
    wyn_colorref_to_rgb(b->color, &r, &g, &bl);
    cairo_set_source_rgb(dc->cr, r, g, bl);
    cairo_set_line_width(dc->cr, 1.0);
    cairo_rectangle(dc->cr, lprc->left + 0.5, lprc->top + 0.5,
                    (lprc->right - lprc->left) - 1, (lprc->bottom - lprc->top) - 1);
    cairo_stroke(dc->cr);
    return 1;
}

BOOL InvertRect(HDC hDC, const RECT *lprc) {
    WynDCObj *dc = wyn_handle_get(hDC, WYN_OBJ_DC);
    if (!dc || !lprc || !dc->surface) return FALSE;
    cairo_surface_flush(dc->surface);
    uint32_t *data = (uint32_t *)cairo_image_surface_get_data(dc->surface);
    int stride_px = cairo_image_surface_get_stride(dc->surface) / 4;
    int sw = cairo_image_surface_get_width(dc->surface);
    int sh = cairo_image_surface_get_height(dc->surface);
    for (int y = lprc->top + dc->origin_y; y < lprc->bottom + dc->origin_y; ++y) {
        if (y < 0 || y >= sh) continue;
        for (int x = lprc->left + dc->origin_x; x < lprc->right + dc->origin_x; ++x) {
            if (x < 0 || x >= sw) continue;
            data[y * stride_px + x] ^= 0x00FFFFFFU;
        }
    }
    cairo_surface_mark_dirty(dc->surface);
    return TRUE;
}

static int wyn_to_utf8(const char *src, int len, char *dst, size_t dst_sz) {
    if (!src || !dst || dst_sz == 0) return 0;
    if (len < 0) len = (int)strlen(src);
    /* Fast check: is src already valid UTF-8? */
    int valid_utf8 = 1;
    for (int i = 0; i < len; ) {
        unsigned char c = (unsigned char)src[i];
        if (c < 0x80) { i++; continue; }
        if ((c & 0xE0) == 0xC0 && i + 1 < len && ((unsigned char)src[i + 1] & 0xC0) == 0x80) { i += 2; continue; }
        if ((c & 0xF0) == 0xE0 && i + 2 < len && ((unsigned char)src[i + 1] & 0xC0) == 0x80 && ((unsigned char)src[i + 2] & 0xC0) == 0x80) { i += 3; continue; }
        if ((c & 0xF8) == 0xF0 && i + 3 < len && ((unsigned char)src[i + 1] & 0xC0) == 0x80 && ((unsigned char)src[i + 2] & 0xC0) == 0x80 && ((unsigned char)src[i + 3] & 0xC0) == 0x80) { i += 4; continue; }
        valid_utf8 = 0;
        break;
    }
    if (valid_utf8) {
        int n = len < (int)dst_sz - 1 ? len : (int)dst_sz - 1;
        memcpy(dst, src, (size_t)n);
        dst[n] = '\0';
        return n;
    }
    /* Convert Latin-1 (ISO-8859-1) bytes >= 0x80 to UTF-8 so Cairo renders accented text. */
    size_t o = 0;
    for (int i = 0; i < len && o + 3 < dst_sz; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (c < 0x80) {
            dst[o++] = (char)c;
        } else {
            dst[o++] = (char)(0xC0 | (c >> 6));
            dst[o++] = (char)(0x80 | (c & 0x3F));
        }
    }
    dst[o] = '\0';
    return (int)o;
}

BOOL TextOut(HDC hdc, int nXStart, int nYStart, LPCSTR lpString, int cbString) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpString || cbString <= 0) return FALSE;
    TtfCacheEntry *sym = dc_symbol_entry(dc);
    if (sym && sym->ft_face) {
        int count = cbString < 256 ? cbString : 256;
        cairo_glyph_t glyphs[256];
        cairo_font_extents_t fe;
        cairo_font_extents(dc->cr, &fe);
        double gx = (double)nXStart;
        double gy = (double)nYStart + fe.ascent;
        double total_adv = 0.0;
        for (int i = 0; i < count; ++i) {
            unsigned long cp = 0xF000UL | (unsigned char)lpString[i];
            glyphs[i].index = FT_Get_Char_Index(sym->ft_face, cp);
            glyphs[i].x = gx;
            glyphs[i].y = gy;
            cairo_text_extents_t ge;
            cairo_glyph_extents(dc->cr, &glyphs[i], 1, &ge);
            gx += ge.x_advance;
            total_adv += ge.x_advance;
        }
        if (dc->bk_mode == OPAQUE) {
            double r, g, b;
            wyn_colorref_to_rgb(dc->bk_color, &r, &g, &b);
            cairo_set_source_rgb(dc->cr, r, g, b);
            cairo_rectangle(dc->cr, nXStart, nYStart, total_adv, fe.height);
            cairo_fill(dc->cr);
        }
        double r, g, b;
        wyn_colorref_to_rgb(dc->text_color, &r, &g, &b);
        cairo_set_source_rgb(dc->cr, r, g, b);
        cairo_show_glyphs(dc->cr, glyphs, count);
        return TRUE;
    }

    char buf[1024];
    wyn_to_utf8(lpString, cbString, buf, sizeof(buf));

    cairo_font_extents_t fe;
    cairo_text_extents_t te;
    cairo_font_extents(dc->cr, &fe);
    cairo_text_extents(dc->cr, buf, &te);

    if (dc->bk_mode == OPAQUE) {
        double r, g, b;
        wyn_colorref_to_rgb(dc->bk_color, &r, &g, &b);
        cairo_set_source_rgb(dc->cr, r, g, b);
        cairo_rectangle(dc->cr, nXStart, nYStart, te.x_advance, fe.height);
        cairo_fill(dc->cr);
    }
    double r, g, b;
    wyn_colorref_to_rgb(dc->text_color, &r, &g, &b);
    cairo_set_source_rgb(dc->cr, r, g, b);
    cairo_move_to(dc->cr, (double)nXStart, (double)nYStart + fe.ascent);
    cairo_show_text(dc->cr, buf);
    mark_dc_dirty(dc);
    return TRUE;
}

BOOL ExtTextOut(HDC hdc, int X, int Y, UINT fuOptions, const RECT *lprc,
                LPCSTR lpString, UINT cbCount, const INT *lpDx) {
    (void)lpDx;
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    cairo_save(dc->cr);
    if (lprc && (fuOptions & ETO_OPAQUE)) {
        double r, g, b;
        wyn_colorref_to_rgb(dc->bk_color, &r, &g, &b);
        cairo_set_source_rgb(dc->cr, r, g, b);
        cairo_rectangle(dc->cr, lprc->left, lprc->top, lprc->right - lprc->left, lprc->bottom - lprc->top);
        cairo_fill(dc->cr);
    }
    if (lprc && (fuOptions & ETO_CLIPPED)) {
        cairo_rectangle(dc->cr, lprc->left, lprc->top, lprc->right - lprc->left, lprc->bottom - lprc->top);
        cairo_clip(dc->cr);
    }
    if (lpString && cbCount > 0) {
        TextOut(hdc, X, Y, lpString, (int)cbCount);
    }
    cairo_restore(dc->cr);
    return TRUE;
}

int DrawText(HDC hDC, LPCSTR lpString, int nCount, LPRECT lpRect, UINT uFormat) {
    WynDCObj *dc = wyn_handle_get(hDC, WYN_OBJ_DC);
    if (!dc || !lpString || !lpRect) return 0;
    char buf[1024];
    wyn_to_utf8(lpString, nCount, buf, sizeof(buf));

    cairo_font_extents_t fe;
    cairo_font_extents(dc->cr, &fe);
    int line_h = (int)ceil(fe.height);
    if (line_h < 1) line_h = 12;

    int rw = lpRect->right - lpRect->left;
    int rh = lpRect->bottom - lpRect->top;

    /* Split into wrapped lines (respecting DT_SINGLELINE, explicit \n, and DT_WORDBREAK). */
    char lines[32][256];
    int line_w[32];
    int nlines = 0;
    int max_w = 0;

    if (uFormat & DT_SINGLELINE) {
        snprintf(lines[0], sizeof(lines[0]), "%.255s", buf);
        for (char *p = lines[0]; *p; ++p) if (*p == '\r' || *p == '\n') *p = ' ';
        cairo_text_extents_t te;
        cairo_text_extents(dc->cr, lines[0], &te);
        line_w[0] = (int)ceil(te.x_advance);
        max_w = line_w[0];
        nlines = 1;
    } else {
        const char *p = buf;
        while (*p && nlines < 32) {
            if (*p == '\r') { p++; continue; }
            if (*p == '\n') {
                lines[nlines][0] = '\0';
                line_w[nlines] = 0;
                nlines++;
                p++;
                continue;
            }
            const char *nl = strchr(p, '\n');
            int seg_len = nl ? (int)(nl - p) : (int)strlen(p);
            while (seg_len > 0 && p[seg_len - 1] == '\r') seg_len--;
            if (seg_len > 255) seg_len = 255;

            if ((uFormat & DT_WORDBREAK) && rw > 8) {
                /* Greedy word wrap within rw pixels. */
                int used = 0;
                while (used < seg_len && nlines < 32) {
                    int fit = seg_len - used;
                    int last_sp = -1;
                    int cur_len = 0;
                    char tmp[256];
                    for (int k = 1; k <= fit; ++k) {
                        if (p[used + k - 1] == ' ') last_sp = k - 1;
                        memcpy(tmp, p + used, (size_t)k);
                        tmp[k] = '\0';
                        cairo_text_extents_t te;
                        cairo_text_extents(dc->cr, tmp, &te);
                        if ((int)ceil(te.x_advance) > rw && k > 1) {
                            cur_len = (last_sp > 0) ? last_sp : (k - 1);
                            break;
                        }
                        cur_len = k;
                    }
                    if (cur_len < 1) cur_len = 1;
                    memcpy(lines[nlines], p + used, (size_t)cur_len);
                    lines[nlines][cur_len] = '\0';
                    cairo_text_extents_t te;
                    cairo_text_extents(dc->cr, lines[nlines], &te);
                    line_w[nlines] = (int)ceil(te.x_advance);
                    if (line_w[nlines] > max_w) max_w = line_w[nlines];
                    nlines++;
                    used += cur_len;
                    while (used < seg_len && p[used] == ' ') used++;
                }
            } else {
                memcpy(lines[nlines], p, (size_t)seg_len);
                lines[nlines][seg_len] = '\0';
                cairo_text_extents_t te;
                cairo_text_extents(dc->cr, lines[nlines], &te);
                line_w[nlines] = (int)ceil(te.x_advance);
                if (line_w[nlines] > max_w) max_w = line_w[nlines];
                nlines++;
            }
            p = nl ? (nl + 1) : (p + strlen(p));
        }
        if (nlines == 0) {
            lines[0][0] = '\0';
            line_w[0] = 0;
            nlines = 1;
        }
    }

    int total_h = nlines * line_h;
    if (uFormat & DT_CALCRECT) {
        lpRect->right = lpRect->left + max_w;
        lpRect->bottom = lpRect->top + total_h;
        return total_h;
    }

    int y0 = lpRect->top;
    if (uFormat & DT_VCENTER) y0 = lpRect->top + (rh - total_h) / 2;
    else if (uFormat & DT_BOTTOM) y0 = lpRect->bottom - total_h;

    for (int i = 0; i < nlines; ++i) {
        int x = lpRect->left;
        if (uFormat & DT_CENTER) x = lpRect->left + (rw - line_w[i]) / 2;
        else if (uFormat & DT_RIGHT) x = lpRect->right - line_w[i];
        TextOut(hDC, x, y0 + i * line_h, lines[i], (int)strlen(lines[i]));
    }
    return total_h;
}

COLORREF SetTextColor(HDC hdc, COLORREF crColor) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    COLORREF prev = dc->text_color;
    dc->text_color = crColor;
    return prev;
}

COLORREF SetBkColor(HDC hdc, COLORREF crColor) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    COLORREF prev = dc->bk_color;
    dc->bk_color = crColor;
    return prev;
}

int SetBkMode(HDC hdc, int iBkMode) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    int prev = dc->bk_mode;
    dc->bk_mode = iBkMode;
    return prev;
}

UINT SetTextAlign(HDC hdc, UINT fMode) {
    (void)hdc; (void)fMode;
    return TA_LEFT | TA_TOP;
}

DWORD GetTextExtent(HDC hdc, LPCSTR lpString, int cbString) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpString) return 0;
    TtfCacheEntry *sym = dc_symbol_entry(dc);
    if (sym && sym->ft_face) {
        int count = cbString < 256 ? cbString : 256;
        cairo_glyph_t glyphs[256];
        for (int i = 0; i < count; ++i) {
            unsigned char ch = (unsigned char)lpString[i];
            glyphs[i].index = FT_Get_Char_Index(sym->ft_face, 0xF000U + ch);
            glyphs[i].x = 0;
            glyphs[i].y = 0;
        }
        cairo_font_extents_t fe;
        cairo_text_extents_t te;
        cairo_font_extents(dc->cr, &fe);
        cairo_glyph_extents(dc->cr, glyphs, count, &te);
        return (DWORD)MAKELONG((WORD)te.x_advance, (WORD)fe.height);
    }
    char buf[1024];
    wyn_to_utf8(lpString, cbString, buf, sizeof(buf));
    cairo_font_extents_t fe;
    cairo_text_extents_t te;
    cairo_font_extents(dc->cr, &fe);
    cairo_text_extents(dc->cr, buf, &te);
    return (DWORD)MAKELONG((WORD)te.x_advance, (WORD)fe.height);
}

BOOL GetTextMetrics(HDC hdc, LPTEXTMETRIC lptm) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lptm) return FALSE;
    memset(lptm, 0, sizeof(*lptm));
    cairo_font_extents_t fe;
    cairo_font_extents(dc->cr, &fe);
    lptm->tmHeight = (int)ceil(fe.height);
    lptm->tmAscent = (int)ceil(fe.ascent);
    lptm->tmDescent = (int)ceil(fe.descent);
    cairo_text_extents_t tex, teW;
    cairo_text_extents(dc->cr, "x", &tex);
    cairo_text_extents(dc->cr, "W", &teW);
    int ave = (int)(tex.x_advance + 0.5);
    int mx = (int)(teW.x_advance + 0.5);
    lptm->tmAveCharWidth = ave > 0 ? ave : 7;
    lptm->tmMaxCharWidth = mx >= lptm->tmAveCharWidth ? mx : 14;
    WynFontObj *fo = wyn_handle_get(dc->selected_font, WYN_OBJ_FONT);
    int is_fixed = fo && (strcasecmp(fo->family, "Courier") == 0 ||
                          strcasecmp(fo->family, "Courier New") == 0 ||
                          strcasecmp(fo->family, "Fixedsys") == 0);
    /* TMPF_FIXED_PITCH (bit 0) means VARIABLE pitch in Win16/Win32 TEXTMETRIC. */
    lptm->tmPitchAndFamily = is_fixed ? 0x04 : (0x01 | 0x04);
    lptm->tmCharSet = 0; /* ANSI_CHARSET */
    return TRUE;
}

void wyn_draw_icon_at(cairo_t *cr, HICON hIcon, int x, int y) {
    WynIconObj *ic = wyn_handle_get(hIcon, WYN_OBJ_ICON);
    if (!cr || !ic || !ic->surface) return;
    cairo_save(cr);
    cairo_set_source_surface(cr, ic->surface, (double)x, (double)y);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_NEAREST);
    cairo_paint(cr);
    cairo_restore(cr);
}

BOOL DrawIcon(HDC hDC, int X, int Y, HICON hIcon) {
    WynDCObj *dc = wyn_handle_get(hDC, WYN_OBJ_DC);
    if (!dc) return FALSE;
    if (wyn_handle_get(hIcon, WYN_OBJ_ICON)) {
        wyn_draw_icon_at(dc->cr, hIcon, X, Y);
        return TRUE;
    }
    /* Support Win3.1 CURSORSHAPE global handles (used by progman GetItemIcon). */
    const unsigned char *p = (const unsigned char *)GlobalLock((HGLOBAL)hIcon);
    if (!p) return FALSE;
    DWORD sz = GlobalSize((HGLOBAL)hIcon);
    if (sz < 12) {
        GlobalUnlock((HGLOBAL)hIcon);
        return FALSE;
    }
    int cx = p[4] | (p[5] << 8);
    int cy = p[6] | (p[7] << 8);
    int cb_width = p[8] | (p[9] << 8);
    int planes = p[10];
    int bpp = p[11];
    if (cx > 0 && cx <= 64 && cy > 0 && cy <= 64 && planes == 1 && bpp == 32 && cb_width == cx * 4) {
        DWORD and_sz = (DWORD)(((cx + 15) / 16) * 2 * cy);
        DWORD xor_sz = (DWORD)(cb_width * cy);
        if (12 + and_sz + xor_sz <= sz) {
            const unsigned char *andp = p + 12;
            const unsigned char *xorp = andp + and_sz;
            int and_stride = ((cx + 15) / 16) * 2;
            cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, cx, cy);
            uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(s);
            int dstride = cairo_image_surface_get_stride(s) / 4;
            for (int row = 0; row < cy; ++row) {
                for (int col = 0; col < cx; ++col) {
                    int masked = (andp[row * and_stride + (col >> 3)] >> (7 - (col & 7))) & 1;
                    const unsigned char *px = xorp + row * cb_width + col * 4;
                    uint32_t a = masked ? 0u : 255u;
                    dst[row * dstride + col] = (a << 24) | ((uint32_t)px[2] << 16) | ((uint32_t)px[1] << 8) | (uint32_t)px[0];
                }
            }
            cairo_surface_mark_dirty(s);
            cairo_save(dc->cr);
            cairo_set_source_surface(dc->cr, s, (double)X, (double)Y);
            cairo_pattern_set_filter(cairo_get_source(dc->cr), CAIRO_FILTER_NEAREST);
            cairo_paint(dc->cr);
            cairo_restore(dc->cr);
            cairo_surface_destroy(s);
            GlobalUnlock((HGLOBAL)hIcon);
            return TRUE;
        }
    }
    GlobalUnlock((HGLOBAL)hIcon);
    return FALSE;
}

void wyn_draw_bevel(cairo_t *cr, int x, int y, int w, int h, int raised, int thick) {
    double hi = raised ? 1.0 : 0.5;
    double lo = raised ? 0.5 : 1.0;
    cairo_save(cr);
    cairo_set_line_width(cr, 1.0);
    for (int i = 0; i < thick; ++i) {
        cairo_set_source_rgb(cr, hi, hi, hi);
        cairo_move_to(cr, x + i + 0.5, y + h - i - 0.5);
        cairo_line_to(cr, x + i + 0.5, y + i + 0.5);
        cairo_line_to(cr, x + w - i - 0.5, y + i + 0.5);
        cairo_stroke(cr);

        cairo_set_source_rgb(cr, lo, lo, lo);
        cairo_move_to(cr, x + w - i - 0.5, y + i + 0.5);
        cairo_line_to(cr, x + w - i - 0.5, y + h - i - 0.5);
        cairo_line_to(cr, x + i + 0.5, y + h - i - 0.5);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}

void wyn_draw_text_with_mnemonic(cairo_t *cr, const char *text, int x, int y, COLORREF color, int bold) {
    if (!text) return;
    char clean[256];
    int under_idx = -1;
    size_t j = 0;
    for (size_t i = 0; text[i] && j + 1 < sizeof(clean); ++i) {
        if (text[i] == '&' && text[i + 1] != '&') {
            under_idx = (int)j;
            continue;
        }
        if (text[i] == '&' && text[i + 1] == '&') {
            i++;
        }
        clean[j++] = text[i];
    }
    clean[j] = '\0';

    cairo_save(cr);
    TtfCacheEntry *ttf = load_ttf_entry(resolve_ttf_filename("Arial", bold, 0, NULL), 0);
    if (ttf && ttf->cairo_face) {
        cairo_set_font_face(cr, ttf->cairo_face);
    } else {
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    }
    cairo_set_font_size(cr, 11.0);
    cairo_font_extents_t fe;
    cairo_font_extents(cr, &fe);
    double r, g, b;
    wyn_colorref_to_rgb(color, &r, &g, &b);
    cairo_set_source_rgb(cr, r, g, b);
    double base_y = (double)y + fe.ascent;
    cairo_move_to(cr, (double)x, base_y);
    cairo_show_text(cr, clean);

    if (under_idx >= 0 && under_idx < (int)j) {
        char prefix[256], ch[2];
        memcpy(prefix, clean, (size_t)under_idx);
        prefix[under_idx] = '\0';
        ch[0] = clean[under_idx];
        ch[1] = '\0';
        cairo_text_extents_t te_pre, te_ch;
        cairo_text_extents(cr, prefix, &te_pre);
        cairo_text_extents(cr, ch, &te_ch);
        double ux = (double)x + te_pre.x_advance;
        cairo_set_line_width(cr, 1.0);
        cairo_move_to(cr, ux, base_y + 2.5);
        cairo_line_to(cr, ux + te_ch.x_advance, base_y + 2.5);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
}

/* ---- Multi-line wrapped text layout & rendering ---- */
static int wrap_text_lines(cairo_t *cr, const char *text, int max_w, char lines[32][256]) {
    int count = 0;
    if (!text) return 0;
    const char *p = text;
    while (count < 32) {
        const char *nl = strchr(p, '\n');
        size_t plen = nl ? (size_t)(nl - p) : strlen(p);
        while (plen > 0 && p[plen - 1] == '\r') plen--;
        if (plen == 0) {
            lines[count++][0] = '\0';
        } else {
            size_t off = 0;
            while (off < plen && count < 32) {
                while (off < plen && p[off] == ' ' && off > 0) off++;
                size_t best = 0;
                size_t last_space = 0;
                for (size_t k = 1; off + k <= plen && k < 255; ++k) {
                    char tmp[256];
                    memcpy(tmp, p + off, k);
                    tmp[k] = '\0';
                    cairo_text_extents_t te;
                    cairo_text_extents(cr, tmp, &te);
                    if (max_w > 0 && te.x_advance > (double)max_w && k > 1) {
                        break;
                    }
                    best = k;
                    if (p[off + k - 1] == ' ') last_space = k;
                }
                if (best == 0) best = 1;
                size_t take = best;
                if (off + best < plen && last_space > 0) take = last_space;
                size_t copy_len = take;
                while (copy_len > 0 && p[off + copy_len - 1] == ' ') copy_len--;
                memcpy(lines[count], p + off, copy_len);
                lines[count][copy_len] = '\0';
                count++;
                off += take;
            }
        }
        if (!nl) break;
        p = nl + 1;
    }
    return count;
}

void wyn_measure_multiline_text(const char *text, int max_w, int font_px, int *out_w, int *out_h) {
    cairo_surface_t *tmp = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t *cr = cairo_create(tmp);
    TtfCacheEntry *ttf = load_ttf_entry(resolve_ttf_filename("Arial", 0, 0, NULL), 0);
    if (ttf && ttf->cairo_face) {
        cairo_set_font_face(cr, ttf->cairo_face);
    } else {
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    }
    cairo_set_font_size(cr, (double)(font_px > 0 ? font_px : 12));
    cairo_font_extents_t fe;
    cairo_font_extents(cr, &fe);
    char lines[32][256];
    int n = wrap_text_lines(cr, text ? text : "", max_w, lines);
    double mw = 0;
    for (int i = 0; i < n; ++i) {
        cairo_text_extents_t te;
        cairo_text_extents(cr, lines[i], &te);
        if (te.x_advance > mw) mw = te.x_advance;
    }
    int line_h = (int)ceil(fe.height);
    if (out_w) *out_w = (int)ceil(mw);
    if (out_h) *out_h = (n > 0 ? n : 1) * line_h;
    cairo_destroy(cr);
    cairo_surface_destroy(tmp);
}

void wyn_draw_multiline_text(cairo_t *cr, const char *text, int x, int y, int w, int h,
                             COLORREF color, int font_px, int center, int bold) {
    if (!cr || !text) return;
    cairo_save(cr);
    if (w > 0 && h > 0) {
        cairo_rectangle(cr, (double)x, (double)y, (double)w, (double)h);
        cairo_clip(cr);
    }
    TtfCacheEntry *ttf = load_ttf_entry(resolve_ttf_filename("Arial", bold, 0, NULL), 0);
    if (ttf && ttf->cairo_face) {
        cairo_set_font_face(cr, ttf->cairo_face);
    } else {
        cairo_select_font_face(cr, "DejaVu Sans", CAIRO_FONT_SLANT_NORMAL,
                               bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    }
    cairo_set_font_size(cr, (double)(font_px > 0 ? font_px : 11));
    cairo_font_extents_t fe;
    cairo_font_extents(cr, &fe);
    double r, g, b;
    wyn_colorref_to_rgb(color, &r, &g, &b);
    cairo_set_source_rgb(cr, r, g, b);
    char lines[32][256];
    int n = wrap_text_lines(cr, text, w, lines);
    int line_h = (int)ceil(fe.height);
    for (int i = 0; i < n; ++i) {
        cairo_text_extents_t te;
        cairo_text_extents(cr, lines[i], &te);
        double lx = (double)x;
        if (center && w > 0) lx = (double)x + ((double)w - te.x_advance) / 2.0;
        double ly = (double)y + (double)(i * line_h) + fe.ascent;
        cairo_move_to(cr, lx, ly);
        cairo_show_text(cr, lines[i]);
    }
    cairo_restore(cr);
}

/* ---- Mapping mode, coordinate transforms, palette, metafile, and printer Escape shims ---- */
static void dc_scale_params(const WynDCObj *dc, int *wx, int *wy, int *vx, int *vy) {
    int mode = dc ? dc->map_mode : MM_TEXT;
    /* Assume standard 96 DPI (~3.7795 px/mm). */
    switch (mode) {
        case MM_LOMETRIC:  *wx = 254;  *wy = -254;  *vx = 96; *vy = 96; break;
        case MM_HIMETRIC:  *wx = 2540; *wy = -2540; *vx = 96; *vy = 96; break;
        case MM_LOENGLISH: *wx = 100;  *wy = -100;  *vx = 96; *vy = 96; break;
        case MM_HIENGLISH: *wx = 1000; *wy = -1000; *vx = 96; *vy = 96; break;
        case MM_TWIPS:     *wx = 1440; *wy = -1440; *vx = 96; *vy = 96; break;
        case MM_ISOTROPIC:
        case MM_ANISOTROPIC:
            *wx = (dc && dc->win_ext_x) ? dc->win_ext_x : 1;
            *wy = (dc && dc->win_ext_y) ? dc->win_ext_y : 1;
            *vx = (dc && dc->vp_ext_x) ? dc->vp_ext_x : 1;
            *vy = (dc && dc->vp_ext_y) ? dc->vp_ext_y : 1;
            break;
        default:           *wx = 1; *wy = 1; *vx = 1; *vy = 1; break;
    }
}

BOOL SetWindowOrg(HDC hdc, int X, int Y) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    dc->win_org_x = X;
    dc->win_org_y = Y;
    return TRUE;
}
BOOL SetWindowExt(HDC hdc, int nXExtent, int nYExtent) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || nXExtent == 0 || nYExtent == 0) return FALSE;
    dc->win_ext_x = nXExtent;
    dc->win_ext_y = nYExtent;
    return TRUE;
}
DWORD GetWindowExt(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return MAKELONG(1, 1);
    return MAKELONG((WORD)(short)dc->win_ext_x, (WORD)(short)dc->win_ext_y);
}
BOOL SetViewportOrg(HDC hdc, int X, int Y) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    dc->vp_org_x = X;
    dc->vp_org_y = Y;
    return TRUE;
}
BOOL SetViewportExt(HDC hdc, int nXExtent, int nYExtent) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || nXExtent == 0 || nYExtent == 0) return FALSE;
    dc->vp_ext_x = nXExtent;
    dc->vp_ext_y = nYExtent;
    return TRUE;
}
DWORD GetViewportExt(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return MAKELONG(1, 1);
    return MAKELONG((WORD)(short)dc->vp_ext_x, (WORD)(short)dc->vp_ext_y);
}
int SetMapMode(HDC hdc, int fnMapMode) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return MM_TEXT;
    int prev = dc->map_mode ? dc->map_mode : MM_TEXT;
    if (fnMapMode >= MM_TEXT && fnMapMode <= MM_ANISOTROPIC) {
        dc->map_mode = fnMapMode;
        if (fnMapMode == MM_TEXT) {
            dc->win_ext_x = dc->win_ext_y = 1;
            dc->vp_ext_x = dc->vp_ext_y = 1;
        }
    }
    return prev;
}
int GetMapMode(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    return (dc && dc->map_mode) ? dc->map_mode : MM_TEXT;
}
BOOL LPtoDP(HDC hdc, POINT *lpPoints, int nCount) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpPoints || nCount <= 0) return FALSE;
    int wx, wy, vx, vy;
    dc_scale_params(dc, &wx, &wy, &vx, &vy);
    for (int i = 0; i < nCount; ++i) {
        lpPoints[i].x = (int)((long long)(lpPoints[i].x - dc->win_org_x) * vx / wx) + dc->vp_org_x;
        lpPoints[i].y = (int)((long long)(lpPoints[i].y - dc->win_org_y) * vy / wy) + dc->vp_org_y;
    }
    return TRUE;
}
BOOL DPtoLP(HDC hdc, POINT *lpPoints, int nCount) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpPoints || nCount <= 0) return FALSE;
    int wx, wy, vx, vy;
    dc_scale_params(dc, &wx, &wy, &vx, &vy);
    for (int i = 0; i < nCount; ++i) {
        lpPoints[i].x = (int)((long long)(lpPoints[i].x - dc->vp_org_x) * wx / vx) + dc->win_org_x;
        lpPoints[i].y = (int)((long long)(lpPoints[i].y - dc->vp_org_y) * wy / vy) + dc->win_org_y;
    }
    return TRUE;
}
HPALETTE CreatePalette(const LOGPALETTE *lplgpl) {
    if (!lplgpl || lplgpl->palNumEntries == 0) return 0;
    WynPaletteObj *po = calloc(1, sizeof(*po));
    if (!po) return 0;
    po->count = (int)lplgpl->palNumEntries;
    po->entries = calloc((size_t)po->count, sizeof(PALETTEENTRY));
    if (!po->entries) {
        free(po);
        return 0;
    }
    memcpy(po->entries, lplgpl->palPalEntry, (size_t)po->count * sizeof(PALETTEENTRY));
    return wyn_handle_alloc(WYN_OBJ_PALETTE, po);
}

HPALETTE SelectPalette(HDC hdc, HPALETTE hpal, BOOL bForceBackground) {
    (void)bForceBackground;
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    HPALETTE prev = dc->selected_palette;
    dc->selected_palette = hpal;
    return prev;
}

UINT RealizePalette(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !dc->selected_palette) return 0;
    WynPaletteObj *po = wyn_handle_get(dc->selected_palette, WYN_OBJ_PALETTE);
    return po ? (UINT)po->count : 0;
}

void AnimatePalette(HPALETTE hpal, UINT iStartIndex, UINT cEntries, const PALETTEENTRY *ppe) {
    SetPaletteEntries(hpal, iStartIndex, cEntries, ppe);
}

UINT GetNearestPaletteIndex(HPALETTE hpal, COLORREF crColor) {
    WynPaletteObj *po = wyn_handle_get(hpal, WYN_OBJ_PALETTE);
    if (!po || po->count <= 0) return 0;
    int tr = GetRValue(crColor), tg = GetGValue(crColor), tb = GetBValue(crColor);
    int best_idx = 0;
    int best_dist = 0x7FFFFFFF;
    for (int i = 0; i < po->count; ++i) {
        int dr = (int)po->entries[i].peRed - tr;
        int dg = (int)po->entries[i].peGreen - tg;
        int db = (int)po->entries[i].peBlue - tb;
        int d = dr * dr + dg * dg + db * db;
        if (d < best_dist) {
            best_dist = d;
            best_idx = i;
        }
    }
    return (UINT)best_idx;
}
int  Escape(HDC hdc, int nEscape, int cbInput, LPCSTR lpvInData, void *lpvOutData) {
    (void)hdc; (void)nEscape; (void)cbInput; (void)lpvInData; (void)lpvOutData;
    return SP_ERROR;
}
BOOL PlayMetaFile(HDC hdc, HMETAFILE hmf) { (void)hdc; (void)hmf; return FALSE; }
HMETAFILE CopyMetaFile(HMETAFILE hmfSrc, LPCSTR lpszFile) { (void)hmfSrc; (void)lpszFile; return 0; }
BOOL DeleteMetaFile(HMETAFILE hmf) { (void)hmf; return TRUE; }
HMETAFILE SetMetaFileBits(HGLOBAL hMem) { (void)hMem; return 0; }
HGLOBAL GetMetaFileBits(HMETAFILE hmf) { (void)hmf; return 0; }

int SaveDC(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    cairo_save(dc->cr);
    return 1;
}

BOOL RestoreDC(HDC hdc, int nSavedDC) {
    (void)nSavedDC;
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    cairo_restore(dc->cr);
    return TRUE;
}

int IntersectClipRect(HDC hdc, int nLeftRect, int nTopRect, int nRightRect, int nBottomRect) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    cairo_rectangle(dc->cr, nLeftRect, nTopRect, nRightRect - nLeftRect, nBottomRect - nTopRect);
    cairo_clip(dc->cr);
    return 2; /* SIMPLEREGION */
}

DWORD SetBrushOrg(HDC hdc, int nXOrg, int nYOrg) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    DWORD prev = MAKELONG((WORD)(short)dc->brush_org_x, (WORD)(short)dc->brush_org_y);
    dc->brush_org_x = nXOrg;
    dc->brush_org_y = nYOrg;
    return prev;
}

DWORD GetBrushOrg(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    return MAKELONG((WORD)(short)dc->brush_org_x, (WORD)(short)dc->brush_org_y);
}
UINT GetPaletteEntries(HPALETTE hpal, UINT iStart, UINT cEntries, LPPALETTEENTRY lppe) {
    WynPaletteObj *po = wyn_handle_get(hpal, WYN_OBJ_PALETTE);
    if (!po || (int)iStart >= po->count) return 0;
    UINT avail = (UINT)(po->count - (int)iStart);
    UINT n = cEntries < avail ? cEntries : avail;
    if (lppe && n > 0) {
        memcpy(lppe, po->entries + iStart, (size_t)n * sizeof(PALETTEENTRY));
    }
    return n;
}

UINT SetPaletteEntries(HPALETTE hpal, UINT iStart, UINT cEntries, const PALETTEENTRY *lppe) {
    WynPaletteObj *po = wyn_handle_get(hpal, WYN_OBJ_PALETTE);
    if (!po || !lppe || (int)iStart >= po->count) return 0;
    UINT avail = (UINT)(po->count - (int)iStart);
    UINT n = cEntries < avail ? cEntries : avail;
    if (n > 0) {
        memcpy(po->entries + iStart, lppe, (size_t)n * sizeof(PALETTEENTRY));
    }
    return n;
}

int StretchDIBits(HDC hdc, int XDest, int YDest, int nDestWidth, int nDestHeight,
                  int XSrc, int YSrc, int nSrcWidth, int nSrcHeight,
                  const void *lpBits, const BITMAPINFO *lpBitsInfo, UINT iUsage, DWORD dwRop) {
    (void)iUsage; (void)dwRop;
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpBits || !lpBitsInfo || nSrcWidth == 0 || nSrcHeight == 0 ||
        nDestWidth == 0 || nDestHeight == 0) {
        return 0;
    }
    int sw = nSrcWidth > 0 ? nSrcWidth : -nSrcWidth;
    int sh = nSrcHeight > 0 ? nSrcHeight : -nSrcHeight;
    int bh = lpBitsInfo->bmiHeader.biHeight;
    int abs_bh = bh >= 0 ? bh : -bh;
    cairo_surface_t *tmp = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, sw, sh);
    if (cairo_surface_status(tmp) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(tmp);
        return 0;
    }
    cairo_surface_flush(tmp);
    uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(tmp);
    int stride_px = cairo_image_surface_get_stride(tmp) / 4;
    decode_dib_rows_into(dst, stride_px, 0, 0, sw, sh, XSrc, YSrc,
                         abs_bh > 0 ? abs_bh : sh,
                         (const uint8_t *)lpBits, lpBitsInfo, bh > 0);
    cairo_surface_mark_dirty(tmp);

    cairo_save(dc->cr);
    cairo_translate(dc->cr, (double)XDest, (double)YDest);
    cairo_scale(dc->cr, (double)nDestWidth / (double)sw, (double)nDestHeight / (double)sh);
    cairo_set_source_surface(dc->cr, tmp, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(dc->cr),
                             (dc->stretch_mode == 4) ? CAIRO_FILTER_BILINEAR : CAIRO_FILTER_NEAREST);
    cairo_rectangle(dc->cr, 0, 0, sw, sh);
    cairo_fill(dc->cr);
    cairo_restore(dc->cr);
    cairo_surface_destroy(tmp);
    mark_dc_dirty(dc);
    return sh;
}

LONG SetBitmapBits(HBITMAP hbmp, DWORD cbBuffer, const void *lpvBits) {
    WynBitmapObj *b = wyn_handle_get(hbmp, WYN_OBJ_BITMAP);
    if (!b || !b->surface || !lpvBits || cbBuffer == 0) return 0;
    const uint8_t *src = (const uint8_t *)lpvBits;
    cairo_surface_flush(b->surface);
    uint32_t *dst = (uint32_t *)cairo_image_surface_get_data(b->surface);
    int stride_px = cairo_image_surface_get_stride(b->surface) / 4;
    LONG written = 0;
    if (b->bpp == 1) {
        int row_bytes = ((b->width + 15) / 16) * 2;
        for (int y = 0; y < b->height; ++y) {
            if ((DWORD)(written + row_bytes) > cbBuffer) break;
            const uint8_t *row = src + written;
            for (int x = 0; x < b->width; ++x) {
                int bit = (row[x >> 3] >> (7 - (x & 7))) & 1;
                dst[y * stride_px + x] = bit ? 0xFFFFFFFFU : 0xFF000000U;
            }
            written += row_bytes;
        }
    } else if (b->bpp == 24) {
        int row_bytes = ((b->width * 3 + 1) / 2) * 2;
        for (int y = 0; y < b->height; ++y) {
            if ((DWORD)(written + row_bytes) > cbBuffer) break;
            const uint8_t *row = src + written;
            for (int x = 0; x < b->width; ++x) {
                dst[y * stride_px + x] = 0xFF000000U |
                    ((uint32_t)row[x * 3 + 2] << 16) |
                    ((uint32_t)row[x * 3 + 1] << 8) |
                    (uint32_t)row[x * 3];
            }
            written += row_bytes;
        }
    } else {
        int row_bytes = b->width * 4;
        for (int y = 0; y < b->height; ++y) {
            if ((DWORD)(written + row_bytes) > cbBuffer) break;
            memcpy(dst + y * stride_px, src + written, (size_t)row_bytes);
            written += row_bytes;
        }
    }
    cairo_surface_mark_dirty(b->surface);
    return written;
}

DWORD SetBitmapDimension(HBITMAP hbmp, int nWidth, int nHeight) {
    WynBitmapObj *b = wyn_handle_get(hbmp, WYN_OBJ_BITMAP);
    if (!b) return 0;
    DWORD prev = MAKELONG((WORD)(short)b->dim_w, (WORD)(short)b->dim_h);
    b->dim_w = nWidth;
    b->dim_h = nHeight;
    return prev;
}

DWORD GetBitmapDimension(HBITMAP hbmp) {
    WynBitmapObj *b = wyn_handle_get(hbmp, WYN_OBJ_BITMAP);
    if (!b) return 0;
    return MAKELONG((WORD)(short)b->dim_w, (WORD)(short)b->dim_h);
}

int SetStretchBltMode(HDC hdc, int nStretchMode) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    int prev = dc->stretch_mode ? dc->stretch_mode : 1;
    dc->stretch_mode = nStretchMode;
    return prev;
}

int GetStretchBltMode(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    return dc ? (dc->stretch_mode ? dc->stretch_mode : 1) : 0;
}

int SetPolyFillMode(HDC hdc, int nPolyFillMode) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    int prev = dc->poly_fill_mode ? dc->poly_fill_mode : 1;
    dc->poly_fill_mode = nPolyFillMode;
    return prev;
}

int GetPolyFillMode(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    return dc ? (dc->poly_fill_mode ? dc->poly_fill_mode : 1) : 0;
}
UINT UpdateColors(HDC hdc) { (void)hdc; return 0; }
COLORREF PALETTEINDEX(int i) { return RGB((i * 17) & 255, (i * 53) & 255, (i * 97) & 255); }

HBITMAP CreateBitmapIndirect(const BITMAP *lpbm) {
    if (!lpbm) return 0;
    return CreateCompatibleBitmap(0, lpbm->bmWidth > 0 ? lpbm->bmWidth : 1,
                                  lpbm->bmHeight > 0 ? lpbm->bmHeight : 1);
}

LONG GetBitmapBits(HBITMAP hbmp, LONG cbBuffer, void *lpvBits) {
    WynBitmapObj *b = wyn_handle_get(hbmp, WYN_OBJ_BITMAP);
    if (!b || !b->surface || !lpvBits || cbBuffer <= 0) return 0;
    uint8_t *dst = (uint8_t *)lpvBits;
    cairo_surface_flush(b->surface);
    const uint32_t *src = (const uint32_t *)cairo_image_surface_get_data(b->surface);
    int stride_px = cairo_image_surface_get_stride(b->surface) / 4;
    LONG read = 0;
    if (b->bpp == 1) {
        int row_bytes = ((b->width + 15) / 16) * 2;
        for (int y = 0; y < b->height; ++y) {
            if (read + row_bytes > cbBuffer) break;
            uint8_t *row = dst + read;
            memset(row, 0, (size_t)row_bytes);
            for (int x = 0; x < b->width; ++x) {
                uint32_t px = src[y * stride_px + x];
                int lum = (int)(((px >> 16) & 0xFFU) + ((px >> 8) & 0xFFU) + (px & 0xFFU));
                if (lum >= 384) row[x >> 3] |= (uint8_t)(1U << (7 - (x & 7)));
            }
            read += row_bytes;
        }
    } else if (b->bpp == 24) {
        int row_bytes = ((b->width * 3 + 1) / 2) * 2;
        for (int y = 0; y < b->height; ++y) {
            if (read + row_bytes > cbBuffer) break;
            uint8_t *row = dst + read;
            memset(row, 0, (size_t)row_bytes);
            for (int x = 0; x < b->width; ++x) {
                uint32_t px = src[y * stride_px + x];
                row[x * 3]     = (uint8_t)(px & 0xFFU);
                row[x * 3 + 1] = (uint8_t)((px >> 8) & 0xFFU);
                row[x * 3 + 2] = (uint8_t)((px >> 16) & 0xFFU);
            }
            read += row_bytes;
        }
    } else {
        int row_bytes = b->width * 4;
        for (int y = 0; y < b->height; ++y) {
            if (read + row_bytes > cbBuffer) break;
            memcpy(dst + read, src + y * stride_px, (size_t)row_bytes);
            read += row_bytes;
        }
    }
    return read;
}

HDC CreateDC(LPCSTR lpszDriver, LPCSTR lpszDevice, LPCSTR lpszOutput, const void *lpInitData) {
    (void)lpszDriver; (void)lpszDevice; (void)lpszOutput; (void)lpInitData;
    return CreateCompatibleDC(0);
}

LONG TabbedTextOut(HDC hdc, int X, int Y, LPCSTR lpString, int nCount,
                   int nTabPositions, const INT *lpnTabStopPositions, int nTabOrigin) {
    (void)nTabPositions; (void)lpnTabStopPositions; (void)nTabOrigin;
    TextOut(hdc, X, Y, lpString, nCount);
    return (LONG)GetTextExtent(hdc, lpString, nCount);
}

BOOL GetRasterizerCaps(LPRASTERIZER_STATUS lprs, int cb) {
    if (!lprs || cb < (int)sizeof(RASTERIZER_STATUS)) return FALSE;
    lprs->nSize = sizeof(RASTERIZER_STATUS);
    lprs->wFlags = TT_ENABLED;
    lprs->nLanguageID = 0x0409;
    return TRUE;
}

HDC CreateIC(LPCSTR lpszDriver, LPCSTR lpszDevice, LPCSTR lpszOutput, const void *lpInitData) {
    return CreateDC(lpszDriver, lpszDevice, lpszOutput, lpInitData);
}

HFONT CreateFont(int h, int w, int esc, int orient, int weight, BYTE italic, BYTE under,
                 BYTE strike, BYTE charset, BYTE outp, BYTE clip, BYTE qual, BYTE pitch, LPCSTR face) {
    (void)w; (void)esc; (void)orient; (void)under; (void)strike; (void)charset;
    (void)outp; (void)clip; (void)qual; (void)pitch;
    LOGFONT lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = h;
    lf.lfWeight = weight;
    lf.lfItalic = italic;
    if (face) snprintf(lf.lfFaceName, sizeof(lf.lfFaceName), "%s", face);
    return CreateFontIndirect(&lf);
}

BOOL UnrealizeObject(HGDIOBJ hgdiobj) {
    (void)hgdiobj;
    return TRUE;
}

BOOL PtVisible(HDC hdc, int X, int Y) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return FALSE;
    return (X >= 0 && Y >= 0 && X < dc->width && Y < dc->height) ? TRUE : FALSE;
}

BOOL ExtFloodFill(HDC hdc, int nXStart, int nYStart, COLORREF crColor, UINT fuFillType) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !dc->surface) return FALSE;
    WynBrushObj *b = wyn_handle_get(dc->selected_brush, WYN_OBJ_BRUSH);
    if (!b || b->style != BS_SOLID) return FALSE;

    cairo_surface_flush(dc->surface);
    int sw = cairo_image_surface_get_width(dc->surface);
    int sh = cairo_image_surface_get_height(dc->surface);
    int stride_px = cairo_image_surface_get_stride(dc->surface) / 4;
    uint32_t *data = (uint32_t *)cairo_image_surface_get_data(dc->surface);

    int x0 = dc->origin_x > 0 ? dc->origin_x : 0;
    int y0 = dc->origin_y > 0 ? dc->origin_y : 0;
    int x1 = dc->origin_x + dc->width;
    int y1 = dc->origin_y + dc->height;
    if (x1 > sw) x1 = sw;
    if (y1 > sh) y1 = sh;
    int sx = nXStart + dc->origin_x;
    int sy = nYStart + dc->origin_y;
    if (sx < x0 || sy < y0 || sx >= x1 || sy >= y1) return FALSE;

    uint32_t target = colorref_to_argb(crColor) & 0x00FFFFFFU;
    uint32_t fill = colorref_to_argb(b->color);
    uint32_t seed = data[sy * stride_px + sx] & 0x00FFFFFFU;
    /* fuFillType == 0: FLOODFILLBORDER (stop at target); == 1: FLOODFILLSURFACE (fill matching target). */
    if (fuFillType == 0) {
        if (seed == target || seed == (fill & 0x00FFFFFFU)) return TRUE;
    } else {
        if (seed != target || seed == (fill & 0x00FFFFFFU)) return TRUE;
    }

    int rw = x1 - x0;
    int rh = y1 - y0;
    if (rw <= 0 || rh <= 0) return FALSE;
    size_t cap = (size_t)rw * (size_t)rh;
    int *qx = malloc(cap * sizeof(int));
    int *qy = malloc(cap * sizeof(int));
    uint8_t *vis = calloc(cap, 1);
    if (!qx || !qy || !vis) { free(qx); free(qy); free(vis); return FALSE; }

    size_t head = 0, tail = 0;
    qx[tail] = sx; qy[tail] = sy; tail++;
    vis[(size_t)(sy - y0) * (size_t)rw + (size_t)(sx - x0)] = 1;
    while (head < tail) {
        int x = qx[head], y = qy[head];
        head++;
        data[y * stride_px + x] = fill;
        static const int dx[4] = { 1, -1, 0, 0 };
        static const int dy[4] = { 0, 0, 1, -1 };
        for (int k = 0; k < 4; ++k) {
            int nx = x + dx[k], ny = y + dy[k];
            if (nx < x0 || ny < y0 || nx >= x1 || ny >= y1) continue;
            size_t vi = (size_t)(ny - y0) * (size_t)rw + (size_t)(nx - x0);
            if (vis[vi]) continue;
            uint32_t px = data[ny * stride_px + nx] & 0x00FFFFFFU;
            int match = (fuFillType == 0) ? (px != target) : (px == target);
            if (match) {
                vis[vi] = 1;
                qx[tail] = nx; qy[tail] = ny; tail++;
            }
        }
    }
    free(qx); free(qy); free(vis);
    cairo_surface_mark_dirty(dc->surface);
    return TRUE;
}

BOOL ScrollDC(HDC hdc, int dx, int dy, const RECT *lprcScroll, const RECT *lprcClip,
              HRGN hrgnUpdate, LPRECT lprcUpdate) {
    (void)hrgnUpdate;
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !dc->surface) return FALSE;
    int sw = cairo_image_surface_get_width(dc->surface);
    int sh = cairo_image_surface_get_height(dc->surface);
    int stride_px = cairo_image_surface_get_stride(dc->surface) / 4;
    uint32_t *data = (uint32_t *)cairo_image_surface_get_data(dc->surface);

    RECT rc;
    SetRect(&rc, 0, 0, dc->width, dc->height);
    if (lprcScroll) IntersectRect(&rc, &rc, lprcScroll);
    if (lprcClip) IntersectRect(&rc, &rc, lprcClip);
    /* Clamp to surface bounds. */
    int x0 = rc.left + dc->origin_x;
    int y0 = rc.top + dc->origin_y;
    int x1 = rc.right + dc->origin_x;
    int y1 = rc.bottom + dc->origin_y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > sw) x1 = sw;
    if (y1 > sh) y1 = sh;
    int rw = x1 - x0;
    int rh = y1 - y0;
    if (rw <= 0 || rh <= 0) {
        if (lprcUpdate) SetRect(lprcUpdate, 0, 0, 0, 0);
        return TRUE;
    }

    cairo_surface_flush(dc->surface);
    int abs_dx = dx < 0 ? -dx : dx;
    int abs_dy = dy < 0 ? -dy : dy;
    if (abs_dx < rw && abs_dy < rh) {
        int cw = rw - abs_dx;
        if (dy > 0) {
            for (int y = rh - 1; y >= abs_dy; --y) {
                uint32_t *dst = data + (y0 + y) * stride_px + x0 + (dx > 0 ? dx : 0);
                uint32_t *src = data + (y0 + y - dy) * stride_px + x0 + (dx < 0 ? -dx : 0);
                memmove(dst, src, (size_t)cw * 4);
            }
        } else {
            for (int y = 0; y < rh - abs_dy; ++y) {
                uint32_t *dst = data + (y0 + y) * stride_px + x0 + (dx > 0 ? dx : 0);
                uint32_t *src = data + (y0 + y + abs_dy) * stride_px + x0 + (dx < 0 ? -dx : 0);
                memmove(dst, src, (size_t)cw * 4);
            }
        }
    }

    uint32_t bg = colorref_to_argb(dc->bk_color);
    /* Fill uncovered horizontal/vertical strips. */
    if (dx > 0) {
        int fw = dx < rw ? dx : rw;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x0 + fw; ++x) data[y * stride_px + x] = bg;
        if (lprcUpdate) SetRect(lprcUpdate, rc.left, rc.top, rc.left + fw, rc.bottom);
    } else if (dx < 0) {
        int fw = abs_dx < rw ? abs_dx : rw;
        for (int y = y0; y < y1; ++y)
            for (int x = x1 - fw; x < x1; ++x) data[y * stride_px + x] = bg;
        if (lprcUpdate) SetRect(lprcUpdate, rc.right - fw, rc.top, rc.right, rc.bottom);
    } else if (dy > 0) {
        int fh = dy < rh ? dy : rh;
        for (int y = y0; y < y0 + fh; ++y)
            for (int x = x0; x < x1; ++x) data[y * stride_px + x] = bg;
        if (lprcUpdate) SetRect(lprcUpdate, rc.left, rc.top, rc.right, rc.top + fh);
    } else if (dy < 0) {
        int fh = abs_dy < rh ? abs_dy : rh;
        for (int y = y1 - fh; y < y1; ++y)
            for (int x = x0; x < x1; ++x) data[y * stride_px + x] = bg;
        if (lprcUpdate) SetRect(lprcUpdate, rc.left, rc.bottom - fh, rc.right, rc.bottom);
    } else {
        if (lprcUpdate) SetRect(lprcUpdate, 0, 0, 0, 0);
    }
    cairo_surface_mark_dirty(dc->surface);
    mark_dc_dirty(dc);
    return TRUE;
}

DWORD GetDCOrg(HDC hdc) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc) return 0;
    return (DWORD)MAKELONG((WORD)dc->origin_x, (WORD)dc->origin_y);
}

BOOL LineDDA(int nXStart, int nYStart, int nXEnd, int nYEnd, FARPROC lpLineFunc, LPARAM lpData) {
    if (!lpLineFunc) return FALSE;
    void (*fn)(int, int, LPARAM) = (void (*)(int, int, LPARAM))(void *)lpLineFunc;
    int dx = abs(nXEnd - nXStart), sx = nXStart < nXEnd ? 1 : -1;
    int dy = -abs(nYEnd - nYStart), sy = nYStart < nYEnd ? 1 : -1;
    int err = dx + dy;
    int x = nXStart, y = nYStart;
    while (x != nXEnd || y != nYEnd) {
        fn(x, y, lpData);
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
    }
    return TRUE;
}

BOOL GetCharWidth(HDC hdc, UINT iFirstChar, UINT iLastChar, LPINT lpBuffer) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpBuffer || iLastChar < iFirstChar) return FALSE;
    TtfCacheEntry *sym = dc_symbol_entry(dc);
    for (UINT c = iFirstChar; c <= iLastChar; ++c) {
        if (sym && sym->ft_face) {
            cairo_glyph_t g;
            g.index = FT_Get_Char_Index(sym->ft_face, 0xF000U + (c & 0xFFU));
            g.x = 0; g.y = 0;
            cairo_text_extents_t te;
            cairo_glyph_extents(dc->cr, &g, 1, &te);
            lpBuffer[c - iFirstChar] = (int)(te.x_advance + 0.5);
        } else {
            char buf[8];
            unsigned char ch = (unsigned char)c;
            wyn_to_utf8((const char *)&ch, 1, buf, sizeof(buf));
            cairo_text_extents_t te;
            cairo_text_extents(dc->cr, buf, &te);
            lpBuffer[c - iFirstChar] = (int)(te.x_advance + 0.5);
        }
    }
    return TRUE;
}

int EnumFontFamilies(HDC hdc, LPCSTR lpszFamily, FARPROC lpEnumFontFamProc, LPARAM lParam) {
    (void)hdc;
    if (!lpEnumFontFamProc) return 0;
    int (*cb)(const LOGFONT *, const TEXTMETRIC *, int, LPARAM) =
        (int (*)(const LOGFONT *, const TEXTMETRIC *, int, LPARAM))(void *)lpEnumFontFamProc;
    static const struct { const char *name; BYTE charset; BYTE pitch; int tt; } families[] = {
        { "Arial",           ANSI_CHARSET,   VARIABLE_PITCH | FF_SWISS,  1 },
        { "Courier New",     ANSI_CHARSET,   FIXED_PITCH    | FF_MODERN, 1 },
        { "MS Sans Serif",   ANSI_CHARSET,   VARIABLE_PITCH | FF_SWISS,  0 },
        { "Symbol",          SYMBOL_CHARSET, VARIABLE_PITCH | FF_DONTCARE, 1 },
        { "Times New Roman", ANSI_CHARSET,   VARIABLE_PITCH | FF_ROMAN,  1 },
        { "Wingdings",       SYMBOL_CHARSET, VARIABLE_PITCH | FF_DONTCARE, 1 },
    };
    int ret = 1;
    for (size_t i = 0; i < sizeof(families) / sizeof(families[0]); ++i) {
        if (lpszFamily && lpszFamily[0] && strcasecmp(lpszFamily, families[i].name) != 0) continue;
        static const struct { LONG weight; BYTE italic; const char *style; } k_styles[] = {
            { FW_NORMAL, 0, "Regular" },
            { FW_BOLD,   0, "Bold" },
            { FW_NORMAL, 1, "Italic" },
            { FW_BOLD,   1, "Bold Italic" }
        };
        int nst = (lpszFamily && lpszFamily[0]) ? 4 : 1;
        for (int s = 0; s < nst; ++s) {
            struct {
                LOGFONT lf;
                char    full_name[LF_FACESIZE * 2];
                char    style[LF_FACESIZE];
            } elf;
            TEXTMETRIC tm;
            memset(&elf, 0, sizeof(elf));
            memset(&tm, 0, sizeof(tm));
            elf.lf.lfHeight = -12;
            elf.lf.lfWeight = k_styles[s].weight;
            elf.lf.lfItalic = k_styles[s].italic;
            elf.lf.lfCharSet = families[i].charset;
            elf.lf.lfPitchAndFamily = families[i].pitch;
            snprintf(elf.lf.lfFaceName, sizeof(elf.lf.lfFaceName), "%s", families[i].name);
            snprintf(elf.full_name, sizeof(elf.full_name), "%s %s", families[i].name, k_styles[s].style);
            snprintf(elf.style, sizeof(elf.style), "%s", k_styles[s].style);
            tm.tmHeight = 14;
            tm.tmAscent = 11;
            tm.tmDescent = 3;
            tm.tmAveCharWidth = 7;
            tm.tmMaxCharWidth = 14;
            tm.tmWeight = (int)k_styles[s].weight;
            tm.tmItalic = k_styles[s].italic;
            tm.tmCharSet = families[i].charset;
            tm.tmPitchAndFamily = families[i].pitch | (families[i].tt ? 0x04 : 0);
            ret = cb(&elf.lf, &tm, families[i].tt ? TRUETYPE_FONTTYPE : 0, lParam);
            if (!ret) return ret;
        }
    }
    return ret;
}

int EnumFonts(HDC hdc, LPCSTR lpszFaceName, FARPROC lpEnumProc, LPARAM lParam) {
    return EnumFontFamilies(hdc, lpszFaceName, lpEnumProc, lParam);
}

int GetTextFace(HDC hdc, int nCount, LPSTR lpFaceName) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpFaceName || nCount <= 0) return 0;
    WynFontObj *f = wyn_handle_get(dc->selected_font, WYN_OBJ_FONT);
    int n = snprintf(lpFaceName, (size_t)nCount, "%s", f ? f->family : "DejaVu Sans");
    return (n < 0) ? 0 : (n >= nCount ? nCount - 1 : n);
}

BOOL Polygon(HDC hdc, const POINT *lpPoints, int nCount) {
    WynDCObj *dc = wyn_handle_get(hdc, WYN_OBJ_DC);
    if (!dc || !lpPoints || nCount < 2) return FALSE;
    cairo_new_path(dc->cr);
    cairo_move_to(dc->cr, (double)lpPoints[0].x + 0.5, (double)lpPoints[0].y + 0.5);
    for (int i = 1; i < nCount; ++i) {
        cairo_line_to(dc->cr, (double)lpPoints[i].x + 0.5, (double)lpPoints[i].y + 0.5);
    }
    cairo_close_path(dc->cr);
    WynBrushObj *b = wyn_handle_get(dc->selected_brush, WYN_OBJ_BRUSH);
    WynPenObj *p = wyn_handle_get(dc->selected_pen, WYN_OBJ_PEN);
    paint_path_with_rop2(dc, b, p);
    return TRUE;
}

/* Keep unused static helper silence-free until needed. */
static inline uint32_t _wyn_unused_colorref_to_argb(COLORREF c) { return colorref_to_argb(c); }
