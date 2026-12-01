// Bottom-screen menu (immediate-mode widgets) and top-screen HUD.
#include "app.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

// theme
#define C_BG     0x23212DU
#define C_PANEL  0x2F2C3BU
#define C_PANEL2 0x3A3649U
#define C_TEXT   0xEDE9F5U
#define C_DIM    0x8F8AA0U
#define C_ACCENT 0xF2A65AU
#define C_ACC2   0x7FC8F8U

enum { MODE_DRAW, MODE_HIT };

typedef struct {
    App *a;
    uint32_t *buf;
    int mode;
    int tx, ty;
    bool pressed;     // stylus touched down this frame
    bool held;
    bool consumed;
} Ctx;

static const char *tool_names[T_COUNT] = {"PEN", "AIR", "WATER", "BLEND", "SMUDGE", "BLUR", "ERASE", "FILL", "GRAD", "FX"};
static const char *wave_names[W_COUNT] = {"NONE", "SWAY", "WIBBLE", "BREEZE", "BOB"};

static const uint32_t palette[16] = {
    0x8FD3FF, 0x2B4C9B, 0xFFFFFF, 0x1C1B22,
    0x5DBB4A, 0x2E6B34, 0xFFD447, 0xF28C28,
    0xD8343B, 0xF7A1C4, 0x7D4AB5, 0x7A4B2A,
    0xE8C98F, 0x8A8A8A, 0xFF7A59, 0xEEF3FA,
};

static bool inside(int x, int y, int rx, int ry, int rw, int rh)
{
    return x >= rx && y >= ry && x < rx + rw && y < ry + rh;
}

// ------------------------------------------------------------ widgets

static bool button(Ctx *c, int id, int x, int y, int w, int h, const char *label, bool selected)
{
    (void)id;
    if (c->mode == MODE_DRAW) {
        bool conf = c->a->confirm_id == id && c->a->now_ms < c->a->confirm_until;
        uint32_t bg = selected ? C_ACCENT : (conf ? 0xC0444AU : C_PANEL2);
        d_rect(c->buf, CW, CH, x, y, w, h, bg);
        d_frame(c->buf, CW, CH, x, y, w, h, selected ? 0xFFD9A8U : 0x4A4560U);
        const char *txt = conf ? "SURE?" : label;
        int tw = d_text_w(txt);
        d_text(c->buf, CW, CH, x + (w - tw) / 2, y + (h - 7) / 2, txt, selected ? 0x23212DU : C_TEXT);
        return false;
    }
    if (!c->consumed && c->pressed && inside(c->tx, c->ty, x, y, w, h)) {
        c->consumed = true;
        c->a->active_widget = id;
        return true;
    }
    return false;
}

// a button that must be tapped twice
static bool button_confirm(Ctx *c, int id, int x, int y, int w, int h, const char *label)
{
    if (!button(c, id, x, y, w, h, label, false)) return false;
    App *a = c->a;
    if (a->confirm_id == id && a->now_ms < a->confirm_until) {
        a->confirm_id = -1;
        return true;
    }
    a->confirm_id = id;
    a->confirm_until = a->now_ms + 2500;
    return false;
}

static bool slider(Ctx *c, int id, int x, int y, int w, const char *label, int *val, int lo, int hi, bool enabled)
{
    int tx0 = x + 68, tx1 = x + w - 34;     // track
    if (c->mode == MODE_DRAW) {
        uint32_t tc = enabled ? C_TEXT : 0x5A556BU;
        d_text(c->buf, CW, CH, x + 2, y + 7, label, tc);
        d_rect(c->buf, CW, CH, tx0, y + 9, tx1 - tx0, 3, enabled ? 0x55506AU : 0x3A3649U);
        int kx = tx0 + (*val - lo) * (tx1 - tx0) / (hi - lo);
        if (lo < 0) {   // centre tick for signed sliders
            int zx = tx0 + (0 - lo) * (tx1 - tx0) / (hi - lo);
            d_rect(c->buf, CW, CH, zx, y + 6, 1, 9, C_DIM);
            int a0 = kx < zx ? kx : zx, a1 = kx < zx ? zx : kx;
            d_rect(c->buf, CW, CH, a0, y + 9, a1 - a0, 3, enabled ? C_ACCENT : 0x5A556BU);
        } else {
            d_rect(c->buf, CW, CH, tx0, y + 9, kx - tx0, 3, enabled ? C_ACCENT : 0x5A556BU);
        }
        d_rect(c->buf, CW, CH, kx - 3, y + 4, 7, 13, enabled ? (c->a->active_widget == id ? 0xFFFFFFU : C_TEXT) : 0x5A556BU);
        char s[16];
        snprintf(s, sizeof s, lo < 0 && *val > 0 ? "+%d" : "%d", *val);
        d_text(c->buf, CW, CH, x + w - 28, y + 7, s, tc);
        return false;
    }
    if (!enabled) return false;
    if (!c->consumed && c->pressed && inside(c->tx, c->ty, x, y, w, 20)) {
        c->consumed = true;
        c->a->active_widget = id;
    }
    if (c->a->active_widget == id && c->held) {
        int v = lo + ((c->tx - tx0) * (hi - lo) + (tx1 - tx0) / 2) / (tx1 - tx0);
        v = clampi(v, lo, hi);
        if (v != *val) { *val = v; return true; }
    }
    return false;
}

static void label(Ctx *c, int x, int y, const char *s, uint32_t col)
{
    if (c->mode == MODE_DRAW) d_text(c->buf, CW, CH, x, y, s, col);
}

// ------------------------------------------------------------ tabs

static void tab_brush(Ctx *c)
{
    App *a = c->a;
    // two rows of five tools
    for (int t = 0; t < T_COUNT; t++) {
        int row = t / 5, col = t % 5;
        if (button(c, 100 + t, 2 + col * 64, 25 + row * 24, 60, 22, tool_names[t], a->tool == t)) a->tool = t;
    }

    int y = 76;
    if (a->tool == T_FX) {
        // effect pens: pick an effect, then draw where it should come from
        for (int k = 0; k < FX_COUNT; k++) {
            int row = k / 4, col = k % 4;
            if (button(c, 140 + k, 2 + col * 80, y + row * 24, 76, 22, fx_names[k], a->bs.fx_type == k)) a->bs.fx_type = k;
        }
        y += 50;
        slider(c, 150, 4, y, 312, "AMOUNT", &a->bs.fx_amount, 1, 100, true); y += 22;
        slider(c, 151, 4, y, 312, "SIZE", &a->bs.fx_size, 1, 10, true); y += 22;
        if (c->mode != MODE_DRAW) return;
        int py = 172;
        d_rect(c->buf, CW, CH, 4, py, 312, 50, C_PANEL);
        d_text(c->buf, CW, CH, 10, py + 6, "DRAW TO PLACE ANIMATED EFFECTS ON THIS LAYER.", C_TEXT);
        d_text(c->buf, CW, CH, 10, py + 18, "THEY USE YOUR COLOUR AND THE LAYER'S 3D DEPTH.", C_DIM);
        d_text(c->buf, CW, CH, 10, py + 30, "ERASER REMOVES THEM. TIP: DROPS ON THE FRONT", C_DIM);
        d_text(c->buf, CW, CH, 10, py + 40, "LAYER LOOK LIKE WATER ON THE SCREEN.", C_DIM);
        return;
    }
    bool sized = a->tool != T_FILL && a->tool != T_GRAD;
    slider(c, 120, 4, y, 312, "SIZE", &a->bs.size[a->tool], 1, 40, sized); y += 22;
    slider(c, 121, 4, y, 312, "OPACITY", &a->bs.opacity[a->tool], 1, 100, true); y += 22;
    switch (a->tool) {
    case T_WATER:
        slider(c, 122, 4, y, 312, "DRAG", &a->bs.drag, 0, 100, true); y += 22;
        slider(c, 123, 4, y, 312, "WET", &a->bs.wet, 0, 100, true); y += 22;
        break;
    case T_AIR:    slider(c, 124, 4, y, 312, "FLOW", &a->bs.flow, 1, 100, true); y += 22; break;
    case T_BLEND:  slider(c, 127, 4, y, 312, "MIX", &a->bs.mix, 1, 100, true); y += 22; break;
    case T_SMUDGE: slider(c, 125, 4, y, 312, "STRENGTH", &a->bs.strength, 1, 100, true); y += 22; break;
    case T_BLUR:   slider(c, 128, 4, y, 312, "AMOUNT", &a->bs.blur, 1, 100, true); y += 22; break;
    case T_FILL:   slider(c, 126, 4, y, 312, "TOLERANCE", &a->bs.tolerance, 0, 100, true); y += 22; break;
    }

    if (c->mode != MODE_DRAW) return;
    // preview + description
    int py = 168;
    d_rect(c->buf, CW, CH, 4, py, 312, 54, C_PANEL);
    int r = a->bs.size[a->tool] / 2; if (r < 1) r = 1;
    d_rect(c->buf, CW, CH, 8, py + 4, 46, 46, a->paper);
    if (sized) d_circle(c->buf, CW, CH, 31, py + 27, r > 21 ? 21 : r, a->tool == T_ERASE ? 0x999999U : a->color, a->tool != T_ERASE);
    else d_rect(c->buf, CW, CH, 14, py + 10, 34, 34, a->color);
    static const char *desc[T_COUNT][3] = {
        {"SOLID INK. SMOOTH EDGES,", "EVEN COLOUR EVEN WHEN", "STROKES OVERLAP."},
        {"SOFT SPRAY THAT BUILDS UP", "THE LONGER YOU HOLD IT.", ""},
        {"WATERCOLOUR. SOAKS UP PAINT", "DRAG = HOW MUCH IT PULLS PAINT", "WET = HOW FAR THE PAINT RUNS"},
        {"MIXES THE COLOURS UNDER", "THE BRUSH TOGETHER.", ""},
        {"DRAGS PAINT ALONG, LIKE A", "FINGER IN WET PAINT.", ""},
        {"SOFTENS EDGES AND DETAIL", "UNDER THE BRUSH.", ""},
        {"RUBS OUT PAINT ON", "THIS LAYER ONLY.", ""},
        {"TAP TO FILL AN AREA", "OF THIS LAYER.", "GREAT FOR SKIES."},
        {"DRAG A LINE: FILLS THE LAYER", "MAIN COLOUR -> 2ND COLOUR", "(SET 2ND IN COLOUR TAB)"},
        {"", "", ""},
    };
    for (int i = 0; i < 3; i++) d_text(c->buf, CW, CH, 62, py + 6 + i * 11, desc[a->tool][i], i ? C_DIM : C_TEXT);
    char s[40];
    snprintf(s, sizeof s, "LAYER %d", a->cur + 1);
    d_text(c->buf, CW, CH, 62, py + 41, s, C_ACC2);
}

static uint32_t sv_cache[120 * 120];
static float sv_cache_hue = -1;

static void tab_colour(Ctx *c)
{
    App *a = c->a;
    const int sx = 6, sy = 26, ss = 120;
    const int hx = 132, hw = 18;

    if (c->mode == MODE_DRAW) {
        if (a->hue != sv_cache_hue) {
            for (int y = 0; y < ss; y++)
                for (int x = 0; x < ss; x++)
                    sv_cache[y * ss + x] = hsv_to_rgb(a->hue, x / (float)(ss - 1), 1.0f - y / (float)(ss - 1));
            sv_cache_hue = a->hue;
        }
        for (int y = 0; y < ss; y++) memcpy(c->buf + (sy + y) * CW + sx, sv_cache + y * ss, ss * 4);
        int kx = sx + (int)(a->sat * (ss - 1)), ky = sy + (int)((1 - a->val) * (ss - 1));
        d_circle(c->buf, CW, CH, kx, ky, 5, 0xFFFFFF, false);
        d_circle(c->buf, CW, CH, kx, ky, 4, 0x000000, false);
        for (int y = 0; y < ss; y++) d_rect(c->buf, CW, CH, hx, sy + y, hw, 1, hsv_to_rgb(y / (float)ss, 1, 1));
        int hy = sy + (int)(a->hue * ss);
        d_frame(c->buf, CW, CH, hx - 2, hy - 2, hw + 4, 5, 0xFFFFFF);
    } else if (!c->consumed) {
        if (c->pressed && inside(c->tx, c->ty, sx - 4, sy - 4, ss + 8, ss + 8)) { a->active_widget = 200; c->consumed = true; }
        if (c->pressed && inside(c->tx, c->ty, hx - 6, sy - 4, hw + 10, ss + 8)) { a->active_widget = 201; c->consumed = true; }
    }
    if (c->mode == MODE_HIT && c->held) {
        if (a->active_widget == 200) {
            a->sat = clampf((c->tx - sx) / (float)(ss - 1), 0, 1);
            a->val = clampf(1 - (c->ty - sy) / (float)(ss - 1), 0, 1);
            a->color = hsv_to_rgb(a->hue, a->sat, a->val);
        } else if (a->active_widget == 201) {
            a->hue = clampf((c->ty - sy) / (float)ss, 0, 0.999f);
            a->color = hsv_to_rgb(a->hue, a->sat, a->val);
        }
    }

    // palette 4x4
    for (int i = 0; i < 16; i++) {
        int px = 160 + (i % 4) * 39, py = 26 + (i / 4) * 31;
        if (c->mode == MODE_DRAW) {
            d_rect(c->buf, CW, CH, px, py, 36, 28, palette[i]);
            d_frame(c->buf, CW, CH, px, py, 36, 28, palette[i] == a->color ? C_ACCENT : 0x4A4560U);
        } else if (!c->consumed && c->pressed && inside(c->tx, c->ty, px, py, 36, 28)) {
            c->consumed = true;
            a->color = palette[i];
            rgb_to_hsv(a->color, &a->hue, &a->sat, &a->val);
        }
    }

    // main / second colour + swap
    int y = 156;
    if (c->mode == MODE_DRAW) {
        d_text(c->buf, CW, CH, 8, y, "MAIN", C_DIM);
        d_text(c->buf, CW, CH, 62, y, "2ND", C_DIM);
        d_rect(c->buf, CW, CH, 6, y + 10, 46, 34, a->color);
        d_frame(c->buf, CW, CH, 6, y + 10, 46, 34, C_ACCENT);
        d_rect(c->buf, CW, CH, 60, y + 10, 46, 34, a->color2);
        d_frame(c->buf, CW, CH, 60, y + 10, 46, 34, 0x4A4560U);
        char s[16];
        snprintf(s, sizeof s, "#%06X", (unsigned)a->color);
        d_text(c->buf, CW, CH, 6, y + 50, s, C_TEXT);
    }
    if (button(c, 210, 114, y + 10, 60, 34, "SWAP", false)) {
        uint32_t t = a->color; a->color = a->color2; a->color2 = t;
        rgb_to_hsv(a->color, &a->hue, &a->sat, &a->val);
    }
    if (button(c, 211, 180, y + 10, 134, 34, "MAIN -> 2ND", false)) a->color2 = a->color;
    label(c, 116, y + 50, "TIP: HOLD Y + TOUCH CANVAS", C_DIM);
    label(c, 116, y + 62, "TO PICK A COLOUR", C_DIM);
}

static void layer_thumb(App *a, uint32_t *buf, int x, int y, int li)
{
    Layer *l = &a->layers[li];
    for (int ty = 0; ty < 18; ty++)
        for (int tx = 0; tx < 24; tx++) {
            uint32_t bg = ((tx >> 2) ^ (ty >> 2)) & 1 ? 0x56526AU : 0x45415AU;
            uint32_t p = l->px[(ty * 13 + 6) * CW + tx * 13 + 6];
            buf[(y + ty) * CW + x + tx] = (p >> 24) ? px_over(bg, p) : bg;
        }
}

static void fx_reset_all(App *a) { for (int i = 0; i < MAX_PARTICLES; i++) a->parts[i].alive = 0; }

static void tab_layers(Ctx *c)
{
    App *a = c->a;
    const int rh = 20;
    for (int row = 0; row < a->nlayers; row++) {
        int li = a->nlayers - 1 - row;      // front layer listed first
        Layer *l = &a->layers[li];
        int y = 24 + row * rh;
        int ind = l->clip && li > 0 ? 12 : 0;   // clipped layers are indented under their base
        if (c->mode == MODE_DRAW) {
            d_rect(c->buf, CW, CH, 2, y, 316, rh - 1, li == a->cur ? 0x4B3F3AU : C_PANEL);
            if (li == a->cur) d_rect(c->buf, CW, CH, 2, y, 3, rh - 1, C_ACCENT);
            if (ind) d_text(c->buf, CW, CH, 30, y + 6, "~", C_ACC2);
            layer_thumb(a, c->buf, 30 + ind, y, li);
            char s[40];
            snprintf(s, sizeof s, "%d %s", li + 1, l->name);
            d_text(c->buf, CW, CH, 58 + ind, y + 2, s, l->visible ? C_TEXT : C_DIM);
            char m[56] = "";
            int n = 0;
            if (ind) n = snprintf(m, sizeof m, "CLIPPED");
            else {
                n = snprintf(m, sizeof m, "DEPTH %+d", l->depth);
                if (l->scroll) n += snprintf(m + n, sizeof m - n, " SLIDE %+d", l->scroll);
                if (l->wave) n += snprintf(m + n, sizeof m - n, " %s", wave_names[l->wave]);
            }
            if (l->nemit) snprintf(m + n, sizeof m - n, " FX");
            d_text(c->buf, CW, CH, 58 + ind, y + 11, m, C_DIM);
            if (l->opacity < 100) {
                snprintf(s, sizeof s, "%d%%", l->opacity);
                d_text(c->buf, CW, CH, 312 - d_text_w(s), y + 2, s, C_DIM);
            }
        }
        if (button(c, 300 + li, 6, y + 1, 20, rh - 3, l->visible ? "@" : "-", false)) {
            l->visible = !l->visible;
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
        if (c->mode == MODE_HIT && !c->consumed && c->pressed && inside(c->tx, c->ty, 28, y, 290, rh)) {
            c->consumed = true;
            a->cur = li;
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
    }
    // two rows of layer buttons
    int y = 192;
    if (button(c, 330, 2, y, 62, 20, "+ ADD", false)) { if (layer_add(a, false)) app_toast(a, "New layer added"); }
    if (button(c, 331, 66, y, 62, 20, "COPY", false)) { if (layer_add(a, true)) app_toast(a, "Layer duplicated"); }
    bool can_clip = a->cur > 0;
    Layer *cl = &a->layers[a->cur];
    if (button(c, 332, 130, y, 62, 20, cl->clip ? "~ CLIPPED" : "~ CLIP", cl->clip) && can_clip) {
        cl->clip = !cl->clip;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        app_toast(a, cl->clip ? "Clipped to the layer below" : "Clip off");
    }
    if (button_confirm(c, 333, 194, y, 62, 20, "DELETE")) { if (layer_delete(a)) app_toast(a, "Layer deleted"); }
    if (button_confirm(c, 323, 258, y, 60, 20, "CLEAR")) {
        layer_clear(a, a->cur);
        app_toast(a, "Layer cleared");
    }
    y += 23;
    if (button(c, 320, 2, y, 78, 20, "^ FORWARD", false) && a->cur < a->nlayers - 1) {
        Layer t = a->layers[a->cur]; a->layers[a->cur] = a->layers[a->cur + 1]; a->layers[a->cur + 1] = t;
        undo_forget(a); fx_reset_all(a);       // history and particles refer to layer slots
        a->cur++;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (button(c, 321, 82, y, 78, 20, "~ BACK", false) && a->cur > 0) {
        Layer t = a->layers[a->cur]; a->layers[a->cur] = a->layers[a->cur - 1]; a->layers[a->cur - 1] = t;
        undo_forget(a); fx_reset_all(a);
        a->cur--;
        if (a->cur == 0) a->layers[0].clip = false;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (button(c, 322, 162, y, 78, 20, "MIRROR", false)) {
        Layer *l = &a->layers[a->cur];
        undo_push(a, a->cur);
        for (int yy = 0; yy < CH; yy++) {
            uint32_t *r = l->px + yy * CW;
            for (int x = 0; x < CW / 2; x++) { uint32_t t = r[x]; r[x] = r[CW - 1 - x]; r[CW - 1 - x] = t; }
        }
        for (int k = 0; k < l->nemit; k++) l->emit[k].x = (int16_t)(CW - 1 - l->emit[k].x);
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (c->mode == MODE_DRAW) d_text(c->buf, CW, CH, 246, y + 7, "@=SHOW", C_DIM);
}

static void tab_motion(Ctx *c)
{
    App *a = c->a;
    Layer *l = &a->layers[a->cur];
    char s[48];
    snprintf(s, sizeof s, "LAYER %d: %s", a->cur + 1, l->name);
    label(c, 6, 27, s, C_ACC2);
    bool own = !(l->clip && a->cur > 0);      // clipped layers move with the layer below
    label(c, 208, 27, own ? "3D SLIDER=DEPTH" : "MOVES WITH BELOW", own ? C_DIM : C_ACCENT);

    int y = 38;
    slider(c, 400, 4, y, 312, "DEPTH", &l->depth, -10, 10, own); y += 21;
    if (slider(c, 401, 4, y, 312, "OPACITY", &l->opacity, 0, 100, true)) canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    y += 21;
    slider(c, 402, 4, y, 312, "SLIDE", &l->scroll, -20, 20, own); y += 24;

    for (int w = 0; w < W_COUNT; w++)
        if (button(c, 410 + w, 2 + w * 63, y, 61, 22, wave_names[w], l->wave == w) && own) l->wave = w;
    y += 26;
    bool waving = own && l->wave != W_NONE;
    slider(c, 420, 4, y, 312, "AMOUNT", &l->wave_amt, 0, 20, waving); y += 21;
    slider(c, 421, 4, y, 312, "SPEED", &l->wave_speed, 1, 20, waving); y += 21;
    slider(c, 422, 4, y, 312, "WAVE SIZE", &l->wave_size, 1, 20, own && l->wave == W_WIBBLE); y += 24;

    if (button(c, 430, 2, y, 100, 24, a->playing ? "} PAUSE" : "{ PLAY", a->playing)) a->playing = !a->playing;
    if (button(c, 431, 106, y, 100, 24, "RESTART", false)) a->anim_t = 0;
    if (button(c, 432, 210, y, 108, 24, "AUTO DEPTH", false)) {
        // spread depth from back (+8) to front (-4) over the layers that have paint
        int used[MAX_LAYERS], n = 0;
        for (int i = 0; i < a->nlayers; i++)
            if (!a->layers[i].clip && (a->layers[i].ymin <= a->layers[i].ymax || a->layers[i].nemit)) used[n++] = i;
        for (int k = 0; k < n; k++) a->layers[used[k]].depth = n > 1 ? 8 - k * 12 / (n - 1) : 0;
        app_toast(a, "Depth spread back to front");
    }
}

static void tab_filter(Ctx *c)
{
    App *a = c->a;
    char s[48];
    snprintf(s, sizeof s, "APPLY TO LAYER %d: %s", a->cur + 1, a->layers[a->cur].name);
    label(c, 6, 27, s, C_ACC2);
    for (int f = 0; f < F_COUNT; f++) {
        int row = f / 4, col = f % 4;
        if (button(c, 600 + f, 2 + col * 80, 38 + row * 25, 76, 22, filter_names[f], a->filter == f)) a->filter = f;
    }
    bool signed_f = a->filter == F_HUE || a->filter == F_LIGHT || a->filter == F_COLOUR;
    if (a->filter != F_INVERT) {
        int *v = &a->fstrength[a->filter];
        if (signed_f) { *v = clampi(*v, -100, 100); slider(c, 610, 4, 92, 312, "AMOUNT", v, -100, 100, true); }
        else { *v = clampi(*v, 1, 100); slider(c, 610, 4, 92, 312, "STRENGTH", v, 1, 100, true); }
    }
    if (button(c, 620, 4, 120, 312, 28, "APPLY", true)) filter_apply(a);
    static const char *desc[F_COUNT][2] = {
        {"SOFTENS THE WHOLE LAYER.", ""},
        {"ADDS A SOFT GLOWING HALO", "BEHIND THE PAINTING."},
        {"DRAWS AN OUTLINE AROUND SHAPES", "IN YOUR MAIN COLOUR."},
        {"ADDS A SOFT DROP SHADOW.", "LOOKS GREAT WITH 3D DEPTH."},
        {"SHIFTS ALL THE COLOURS AROUND", "THE COLOUR WHEEL."},
        {"BRIGHTER (+) OR DARKER (-).", ""},
        {"MORE COLOURFUL (+) OR", "GREYER (-)."},
        {"FLIPS EVERY COLOUR TO", "ITS OPPOSITE."},
    };
    label(c, 8, 160, desc[a->filter][0], C_TEXT);
    label(c, 8, 172, desc[a->filter][1], C_DIM);
    label(c, 8, 196, "FILTERS CHANGE THE PAINTING ON THIS LAYER.", C_DIM);
    label(c, 8, 208, "PRESS L TO UNDO IF YOU DON'T LIKE IT.", C_DIM);
}

static void tab_file(Ctx *c)
{
    App *a = c->a;
    char s[24];
    label(c, 6, 33, "SAVE", C_TEXT);
    label(c, 6, 61, "LOAD", C_TEXT);
    for (int i = 1; i <= SAVE_SLOTS; i++) {
        bool used = slot_exists(a, i);
        snprintf(s, sizeof s, used ? "SLOT %d *" : "SLOT %d", i);
        if (used ? button_confirm(c, 500 + i, 44 + (i - 1) * 92, 26, 88, 22, s)
                 : button(c, 500 + i, 44 + (i - 1) * 92, 26, 88, 22, s, false)) {
            app_toast(a, save_drawing(a, i) ? "Saved!" : "Save failed (SD card?)");
        }
        snprintf(s, sizeof s, "SLOT %d", i);
        if (button_confirm(c, 510 + i, 44 + (i - 1) * 92, 54, 88, 22, used ? s : "EMPTY")) {
            if (!used) app_toast(a, "That slot is empty");
            else app_toast(a, load_drawing(a, i) ? "Loaded" : "Load failed");
        }
    }
    if (button(c, 520, 4, 84, 154, 24, "EXPORT PICTURE", false)) {
        char name[64];
        if (export_bmp(a, name, sizeof name)) {
            char msg[80]; snprintf(msg, sizeof msg, "Saved %s", name); app_toast(a, msg);
        } else app_toast(a, "Export failed");
    }
    if (button(c, 521, 162, 84, 154, 24, "PAPER = MAIN COL", false)) {
        a->paper = a->color;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (button_confirm(c, 522, 4, 112, 154, 24, "NEW DRAWING")) {
        static const char *names[4] = {"SKY", "FAR", "NEAR", "FRONT"};
        static const int depths[4] = {9, 5, 1, -3};
        for (int i = 0; i < MAX_LAYERS; i++) {
            memset(a->layers[i].px, 0, CW * CH * 4);
            layer_defaults(&a->layers[i], i < 4 ? names[i] : "LAYER", i < 4 ? depths[i] : 0);
        }
        a->nlayers = 4;
        a->cur = 2;
        fx_reset_all(a);
        undo_clear(a);
        a->paper = 0xFFFFFF;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        app_toast(a, "New drawing");
    }
    if (button(c, 523, 162, 112, 154, 24, a->solo ? "SHOW ALL LAYERS" : "SOLO THIS LAYER", a->solo)) {
        a->solo = !a->solo;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }

    static const char *help[] = {
        "TOUCH          DRAW",
        "Y + TOUCH      PICK COLOUR",
        "L / R          UNDO / REDO",
        "D-PAD UP/DOWN  CHANGE LAYER",
        "D-PAD RIGHT    ZOOM (DRAG TO MOVE)",
        "D-PAD LEFT / X MENU",
        "CIRCLE PAD L/R BRUSH SIZE",
        "  (ZOOMED IN:  MOVE AROUND)",
        "A PLAY/PAUSE   START SAVE + QUIT",
    };
    for (int i = 0; i < 9; i++) label(c, 8, 141 + i * 10, help[i], i & 1 ? C_DIM : 0xC9C4D6U);
    label(c, 272, 230, "V" APP_VERSION, 0x5A556BU);
    if (c->mode == MODE_DRAW) d_text(c->buf, CW, CH, 248, 140, "*=IN USE", 0x5A556BU);
}

static void layout(Ctx *c)
{
    App *a = c->a;
    static const char *tabs[TAB_COUNT] = {"BRUSH", "COLOUR", "LAYERS", "MOTION", "FILTER", "FILE"};
    for (int t = 0; t < TAB_COUNT; t++)
        if (button(c, 10 + t, t * 53 + (t > 3), 0, 52, 21, tabs[t], a->tab == t)) a->tab = t;
    switch (a->tab) {
    case TAB_BRUSH: tab_brush(c); break;
    case TAB_COLOUR: tab_colour(c); break;
    case TAB_LAYERS: tab_layers(c); break;
    case TAB_MOTION: tab_motion(c); break;
    case TAB_FILTER: tab_filter(c); break;
    case TAB_FILE: tab_file(c); break;
    }
}

// ------------------------------------------------------------ zoom

#define ZOOM_MAX 8.0f
#define ZS_X 292          // zoom slider panel (right edge of the touch screen)
#define ZS_W 26
#define ZS_Y0 34          // track top    (= max zoom)
#define ZS_Y1 206         // track bottom (= 1x)

static void view_clamp(App *a)
{
    float vw = CW / a->zoom, vh = CH / a->zoom;
    a->vx = clampf(a->vx, 0, CW - vw);
    a->vy = clampf(a->vy, 0, CH - vh);
}

// change zoom while keeping the middle of the view in place
static void zoom_set(App *a, float z)
{
    z = clampf(z, 1.0f, ZOOM_MAX);
    if (z < 1.04f) z = 1.0f;
    float mx = a->vx + CW / (2 * a->zoom), my = a->vy + CH / (2 * a->zoom);
    a->zoom = z;
    a->vx = mx - CW / (2 * z);
    a->vy = my - CH / (2 * z);
    view_clamp(a);
}

void ui_draw_canvas_overlay(App *a, uint32_t *out)
{
    char s[16];
    if (!a->zoom_mode) {
        if (a->zoom > 1.001f) {
            snprintf(s, sizeof s, "%.1fX", a->zoom);
            d_blend_rect(out, CW, CH, 0, CH - 13, d_text_w(s) + 8, 13, C_BG, 170);
            d_text(out, CW, CH, 4, CH - 10, s, C_TEXT);
        }
        return;
    }
    // hint bar
    d_blend_rect(out, CW, CH, 0, 0, ZS_X - 4, 13, C_BG, 190);
    d_text(out, CW, CH, 4, 3, "ZOOM: DRAG TO MOVE  -  RIGHT: PAINT", C_ACCENT);
    // slider panel
    d_blend_rect(out, CW, CH, ZS_X, 14, ZS_W, 212, C_BG, 200);
    d_text(out, CW, CH, ZS_X + 7, 20, "8X", C_DIM);
    d_text(out, CW, CH, ZS_X + 7, 212, "1X", C_DIM);
    int tx = ZS_X + ZS_W / 2 - 1;
    d_rect(out, CW, CH, tx, ZS_Y0, 3, ZS_Y1 - ZS_Y0, 0x55506AU);
    float t = logf(a->zoom) / logf(ZOOM_MAX);
    int ky = ZS_Y1 - (int)(t * (ZS_Y1 - ZS_Y0));
    d_rect(out, CW, CH, tx, ky, 3, ZS_Y1 - ky, C_ACCENT);
    d_rect(out, CW, CH, ZS_X + 3, ky - 4, ZS_W - 6, 9, a->zgrab == 1 ? 0xFFFFFFU : C_TEXT);
    snprintf(s, sizeof s, "%.1fX", a->zoom);
    int lw = d_text_w(s) + 6;
    int ly = clampi(ky - 6, 16, CH - 14);
    d_blend_rect(out, CW, CH, ZS_X - lw - 2, ly, lw, 12, C_BG, 220);
    d_text(out, CW, CH, ZS_X - lw + 1, ly + 3, s, C_TEXT);
}

// ------------------------------------------------------------ input

static void pick_colour(App *a, int x, int y)
{
    a->color = composite_pixel(a, x, y);
    rgb_to_hsv(a->color, &a->hue, &a->sat, &a->val);
}

void ui_update(App *a, const Input *in)
{
    bool pressed = in->touch && !a->touch_prev;
    bool released = !in->touch && a->touch_prev;
    a->touch_prev = in->touch;

    // menu: D-pad left or X
    if (in->down & (K_LEFT | K_X)) {
        if (a->stroking) stroke_end(a);
        a->menu = !a->menu;
        a->active_widget = -1;
        a->zgrab = 0;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if ((in->down & K_B) && a->menu) { a->menu = false; canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1); }
    else if ((in->down & K_B) && a->zoom_mode) a->zoom_mode = false;
    // zoom mode: D-pad right
    if ((in->down & K_RIGHT) && !a->menu) {
        if (a->stroking) stroke_end(a);
        a->zoom_mode = !a->zoom_mode;
        a->zgrab = 0;
        app_toast(a, a->zoom_mode ? "Zoom: drag to move, RIGHT to paint" : "Painting");
    }
    if (in->down & K_L) undo_do(a);
    if (in->down & K_R) redo_do(a);
    if (in->down & K_A) { a->playing = !a->playing; app_toast(a, a->playing ? "Motion on" : "Motion paused"); }
    if ((in->down & K_SELECT)) {
        a->solo = !a->solo;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        app_toast(a, a->solo ? "Solo layer" : "All layers");
    }
    // D-pad up/down (or C-stick) = layer
    if (!a->stroking) {
        int dl = 0;
        if (in->repeat & (K_UP | K_CUP)) dl = 1;
        if (in->repeat & (K_DOWN | K_CDOWN)) dl = -1;
        if (dl) {
            a->cur = clampi(a->cur + dl, 0, a->nlayers - 1);
            char s[32]; snprintf(s, sizeof s, "Layer %d", a->cur + 1); app_toast(a, s);
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
        if (in->down & K_ZL) a->tool = (a->tool + T_COUNT - 1) % T_COUNT;
        if (in->down & K_ZR) a->tool = (a->tool + 1) % T_COUNT;
        if (in->down & (K_ZL | K_ZR)) app_toast(a, tool_names[a->tool]);
    }
    // brush size: Circle Pad left/right (when not zoomed in) or C-stick left/right
    uint32_t szkeys = K_CLEFT | K_CRIGHT | (a->zoom > 1.001f ? 0 : (K_PLEFT | K_PRIGHT));
    if (in->repeat & szkeys) {
        int *sz = &a->bs.size[a->tool];
        int step = *sz >= 10 ? 2 : 1;
        *sz = clampi(*sz + ((in->repeat & (K_CRIGHT | K_PRIGHT) & szkeys) ? step : -step), 1, 40);
        char s[32]; snprintf(s, sizeof s, "Size %d", *sz); app_toast(a, s);
    }
    // circle pad: move around when zoomed in
    if (a->zoom > 1.001f) {
        int px = abs(in->cpx) > 20 ? in->cpx : 0, py = abs(in->cpy) > 20 ? in->cpy : 0;
        if (px || py) {
            a->vx += px / 156.0f * 6.0f / a->zoom;
            a->vy -= py / 156.0f * 6.0f / a->zoom;
            view_clamp(a);
        }
    }
    a->picking = (in->held & K_Y) != 0;

    if (a->menu) {
        Ctx c = {a, NULL, MODE_HIT, in->tx, in->ty, pressed, in->touch, false};
        if (pressed) a->active_widget = -1;
        layout(&c);
        if (released) a->active_widget = -1;
        return;
    }

    // canvas: screen -> canvas coordinates through the zoomed view
    float cxf = a->vx + (in->tx + 0.5f) / a->zoom;
    float cyf = a->vy + (in->ty + 0.5f) / a->zoom;
    if (a->picking) {
        if (a->stroking) stroke_end(a);
        if (in->touch) pick_colour(a, (int)cxf, (int)cyf);
        return;
    }
    if (a->zoom_mode) {
        if (pressed) {
            if (in->tx >= ZS_X - 8) a->zgrab = 1;
            else { a->zgrab = 2; a->zt0x = (float)in->tx; a->zt0y = (float)in->ty; a->zv0x = a->vx; a->zv0y = a->vy; }
        }
        if (in->touch && a->zgrab == 1) {
            float t = clampf((ZS_Y1 - in->ty) / (float)(ZS_Y1 - ZS_Y0), 0, 1);
            zoom_set(a, expf(t * logf(ZOOM_MAX)));
        } else if (in->touch && a->zgrab == 2) {
            a->vx = a->zv0x - (in->tx - a->zt0x) / a->zoom;
            a->vy = a->zv0y - (in->ty - a->zt0y) / a->zoom;
            view_clamp(a);
        }
        if (released) a->zgrab = 0;
        return;
    }
    if (pressed) stroke_begin(a, cxf, cyf);
    else if (in->touch) stroke_move(a, cxf, cyf);
    else if (released) stroke_end(a);
}

void ui_draw(App *a, uint32_t *out)
{
    d_rect(out, CW, CH, 0, 0, CW, CH, C_BG);
    Ctx c = {a, out, MODE_DRAW, 0, 0, false, false, false};
    layout(&c);
}

// ------------------------------------------------------------ top HUD (in the margins)

void ui_draw_top_hud(App *a, uint32_t *out)
{
    // layer stack on the left: front at the top
    for (int i = 0; i < a->nlayers; i++) {
        Layer *l = &a->layers[i];
        int y = 6 + (a->nlayers - 1 - i) * 29;
        bool cur = i == a->cur;
        uint32_t bg = cur ? C_ACCENT : (l->visible ? 0x3A3649U : 0x2A2833U);
        d_rect(out, TOPW, TOPH, 6, y, 28, 24, bg);
        char s[12]; snprintf(s, sizeof s, "%d", i + 1);
        d_text(out, TOPW, TOPH, 18, y + 4, s, cur ? 0x23212DU : (l->visible ? C_TEXT : C_DIM));
        if (l->scroll || l->wave || l->nemit) d_rect(out, TOPW, TOPH, 10, y + 16, 20, 2, cur ? 0x23212DU : C_ACC2);
        if (l->clip && i > 0) d_text(out, TOPW, TOPH, 8, y + 4, "~", cur ? 0x23212DU : C_ACC2);
    }
    // tool, size and colour on the right
    int x = TOPW - WIN_X + 4;
    d_text(out, TOPW, TOPH, x, 30, tool_names[a->tool], C_TEXT);
    char s[8]; snprintf(s, sizeof s, "%d", a->bs.size[a->tool]);
    d_text(out, TOPW, TOPH, x, 42, s, C_DIM);
    d_rect(out, TOPW, TOPH, x, 56, 30, 22, a->color);
    d_frame(out, TOPW, TOPH, x, 56, 30, 22, 0x55506AU);
    d_text(out, TOPW, TOPH, x + 10, 200, a->playing ? "}" : "{", a->playing ? C_ACCENT : C_DIM);
    if (a->picking) d_text(out, TOPW, TOPH, x, 90, "PICK", C_ACCENT);
    if (a->zoom > 1.001f) {
        char z[12]; snprintf(z, sizeof z, "%.1fX", a->zoom);
        d_text(out, TOPW, TOPH, x, 110, z, C_ACC2);
        // outline of the area the touch screen is showing (doesn't cover the painting)
        int bx = WIN_X + (int)a->vx, by = (int)a->vy;
        int bw = (int)(CW / a->zoom + 0.5f), bh = (int)(CH / a->zoom + 0.5f);
        d_frame(out, TOPW, TOPH, bx - 1, by - 1, bw + 2, bh + 2, 0x1C1A24U);
        d_frame(out, TOPW, TOPH, bx, by, bw, bh, C_ACCENT);
        d_frame(out, TOPW, TOPH, bx + 1, by + 1, bw - 2, bh - 2, 0x1C1A24U);
    }
}
