// Bottom-screen menu (immediate-mode widgets) and top-screen HUD.
#include "app.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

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

static const char *tool_names[T_COUNT] = {"PEN", "AIR", "WATER", "BLEND", "ERASE", "FILL", "GRAD"};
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
    for (int t = 0; t < T_COUNT; t++)
        if (button(c, 100 + t, 2 + t * 45, 26, 44, 22, tool_names[t], a->tool == t)) a->tool = t;

    int y = 54;
    bool sized = a->tool != T_FILL && a->tool != T_GRAD;
    slider(c, 120, 4, y, 312, "SIZE", &a->bs.size[a->tool], 1, 40, sized); y += 22;
    slider(c, 121, 4, y, 312, "OPACITY", &a->bs.opacity[a->tool], 1, 100, true); y += 22;
    switch (a->tool) {
    case T_WATER:
        slider(c, 122, 4, y, 312, "DRAG", &a->bs.drag, 0, 100, true); y += 22;
        slider(c, 123, 4, y, 312, "WET", &a->bs.wet, 0, 100, true); y += 22;
        break;
    case T_AIR:   slider(c, 124, 4, y, 312, "FLOW", &a->bs.flow, 1, 100, true); y += 22; break;
    case T_BLEND: slider(c, 125, 4, y, 312, "STRENGTH", &a->bs.strength, 1, 100, true); y += 22; break;
    case T_FILL:  slider(c, 126, 4, y, 312, "TOLERANCE", &a->bs.tolerance, 0, 100, true); y += 22; break;
    }

    if (c->mode != MODE_DRAW) return;
    // preview + description
    int py = 148;
    d_rect(c->buf, CW, CH, 4, py, 312, 74, C_PANEL);
    int r = a->bs.size[a->tool] / 2; if (r < 1) r = 1;
    d_rect(c->buf, CW, CH, 8, py + 4, 66, 66, a->paper);
    if (sized) d_circle(c->buf, CW, CH, 41, py + 37, r > 31 ? 31 : r, a->tool == T_ERASE ? 0x999999U : a->color, a->tool != T_ERASE);
    else d_rect(c->buf, CW, CH, 18, py + 14, 46, 46, a->color);
    static const char *desc[T_COUNT][3] = {
        {"SOLID INK.", "SMOOTH EDGES, EVEN COLOUR", "EVEN WHEN STROKES OVERLAP."},
        {"SOFT SPRAY THAT BUILDS UP", "THE LONGER YOU HOLD IT.", ""},
        {"WATERCOLOUR. SOAKS UP PAINT", "DRAG = HOW MUCH IT PULLS PAINT", "WET = HOW FAR THE PAINT RUNS"},
        {"SMUDGES AND MIXES", "PAINT ALREADY ON", "THIS LAYER."},
        {"RUBS OUT PAINT ON", "THIS LAYER ONLY.", ""},
        {"TAP TO FILL AN AREA", "OF THIS LAYER.", "GREAT FOR SKIES."},
        {"DRAG A LINE TO FILL THE", "LAYER: MAIN COLOUR TO", "2ND COLOUR (COLOUR TAB)."},
    };
    for (int i = 0; i < 3; i++) d_text(c->buf, CW, CH, 82, py + 12 + i * 14, desc[a->tool][i], i ? C_DIM : C_TEXT);
    char s[40];
    snprintf(s, sizeof s, "LAYER %d", a->cur + 1);
    d_text(c->buf, CW, CH, 82, py + 58, s, C_ACC2);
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
    for (int ty = 0; ty < 24; ty++)
        for (int tx = 0; tx < 32; tx++) {
            uint32_t bg = ((tx >> 2) ^ (ty >> 2)) & 1 ? 0x56526AU : 0x45415AU;
            uint32_t p = l->px[(ty * 10 + 5) * CW + tx * 10 + 5];
            buf[(y + ty) * CW + x + tx] = (p >> 24) ? px_over(bg, p) : bg;
        }
}

static void tab_layers(Ctx *c)
{
    App *a = c->a;
    for (int row = 0; row < MAX_LAYERS; row++) {
        int li = MAX_LAYERS - 1 - row;      // front layer listed first
        Layer *l = &a->layers[li];
        int y = 25 + row * 27;
        if (c->mode == MODE_DRAW) {
            d_rect(c->buf, CW, CH, 2, y, 316, 26, li == a->cur ? 0x4B3F3AU : C_PANEL);
            if (li == a->cur) d_rect(c->buf, CW, CH, 2, y, 3, 26, C_ACCENT);
            layer_thumb(a, c->buf, 34, y + 1, li);
            char s[40];
            snprintf(s, sizeof s, "%d %s", li + 1, l->name);
            d_text(c->buf, CW, CH, 72, y + 5, s, l->visible ? C_TEXT : C_DIM);
            char m[48] = "";
            int n = snprintf(m, sizeof m, "DEPTH %+d", l->depth);
            if (l->scroll) n += snprintf(m + n, sizeof m - n, "  SLIDE %+d", l->scroll);
            if (l->wave) snprintf(m + n, sizeof m - n, "  %s", wave_names[l->wave]);
            d_text(c->buf, CW, CH, 72, y + 15, m, C_DIM);
            if (l->opacity < 100) {
                snprintf(s, sizeof s, "%d%%", l->opacity);
                d_text(c->buf, CW, CH, 312 - d_text_w(s), y + 5, s, C_DIM);
            }
        }
        if (button(c, 300 + li, 6, y + 2, 24, 22, l->visible ? "@" : "-", false)) {
            l->visible = !l->visible;
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
        if (c->mode == MODE_HIT && !c->consumed && c->pressed && inside(c->tx, c->ty, 32, y, 286, 26)) {
            c->consumed = true;
            a->cur = li;
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
    }
    int y = 190;
    if (button(c, 320, 2, y, 76, 24, "^ FORWARD", false) && a->cur < MAX_LAYERS - 1) {
        Layer t = a->layers[a->cur]; a->layers[a->cur] = a->layers[a->cur + 1]; a->layers[a->cur + 1] = t;
        // undo history refers to layer slots; keep it consistent by forgetting it
        undo_clear(a);
        a->cur++;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (button(c, 321, 81, y, 76, 24, "~ BACK", false) && a->cur > 0) {
        Layer t = a->layers[a->cur]; a->layers[a->cur] = a->layers[a->cur - 1]; a->layers[a->cur - 1] = t;
        undo_clear(a);
        a->cur--;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (button(c, 322, 160, y, 76, 24, "MIRROR", false)) {
        Layer *l = &a->layers[a->cur];
        undo_push(a, a->cur);
        for (int yy = 0; yy < CH; yy++) {
            uint32_t *r = l->px + yy * CW;
            for (int x = 0; x < CW / 2; x++) { uint32_t t = r[x]; r[x] = r[CW - 1 - x]; r[CW - 1 - x] = t; }
        }
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (button_confirm(c, 323, 239, y, 79, 24, "CLEAR")) {
        layer_clear(a, a->cur);
        app_toast(a, "Layer cleared");
    }
    label(c, 4, 222, "TOP OF LIST = FRONT.  @ = SHOW/HIDE", C_DIM);
}

static void tab_motion(Ctx *c)
{
    App *a = c->a;
    Layer *l = &a->layers[a->cur];
    char s[48];
    snprintf(s, sizeof s, "LAYER %d: %s", a->cur + 1, l->name);
    label(c, 6, 27, s, C_ACC2);
    label(c, 208, 27, "3D SLIDER=DEPTH", C_DIM);

    int y = 38;
    slider(c, 400, 4, y, 312, "DEPTH", &l->depth, -10, 10, true); y += 21;
    if (slider(c, 401, 4, y, 312, "OPACITY", &l->opacity, 0, 100, true)) canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    y += 21;
    slider(c, 402, 4, y, 312, "SLIDE", &l->scroll, -20, 20, true); y += 24;

    for (int w = 0; w < W_COUNT; w++)
        if (button(c, 410 + w, 2 + w * 63, y, 61, 22, wave_names[w], l->wave == w)) l->wave = w;
    y += 26;
    bool waving = l->wave != W_NONE;
    slider(c, 420, 4, y, 312, "AMOUNT", &l->wave_amt, 0, 20, waving); y += 21;
    slider(c, 421, 4, y, 312, "SPEED", &l->wave_speed, 1, 20, waving); y += 21;
    slider(c, 422, 4, y, 312, "WAVE SIZE", &l->wave_size, 1, 20, l->wave == W_WIBBLE); y += 24;

    if (button(c, 430, 2, y, 100, 24, a->playing ? "} PAUSE" : "{ PLAY", a->playing)) a->playing = !a->playing;
    if (button(c, 431, 106, y, 100, 24, "RESTART", false)) a->anim_t = 0;
    if (button(c, 432, 210, y, 108, 24, "AUTO DEPTH", false)) {
        // spread depth from back (+8) to front (-4) over the layers that have paint
        int used[MAX_LAYERS], n = 0;
        for (int i = 0; i < MAX_LAYERS; i++) if (a->layers[i].ymin <= a->layers[i].ymax) used[n++] = i;
        for (int k = 0; k < n; k++) a->layers[used[k]].depth = n > 1 ? 8 - k * 12 / (n - 1) : 0;
        app_toast(a, "Depth spread back to front");
    }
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
        for (int i = 0; i < MAX_LAYERS; i++) {
            memset(a->layers[i].px, 0, CW * CH * 4);
            a->layers[i].ymin = CH; a->layers[i].ymax = -1;
        }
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
        "TOUCH       DRAW",
        "Y + TOUCH   PICK COLOUR",
        "L / R       UNDO / REDO",
        "UP / DOWN   CHANGE LAYER",
        "LEFT/RIGHT  BRUSH SIZE",
        "A           PLAY / PAUSE MOTION",
        "X           MENU <-> CANVAS",
        "START       SAVE + QUIT",
    };
    for (int i = 0; i < 8; i++) label(c, 8, 144 + i * 11, help[i], i & 1 ? C_DIM : 0xC9C4D6U);
    label(c, 248, 222, "V" APP_VERSION, 0x5A556BU);
    if (c->mode == MODE_DRAW) d_text(c->buf, CW, CH, 248, 210, "*=IN USE", 0x5A556BU);
}

static void layout(Ctx *c)
{
    App *a = c->a;
    static const char *tabs[TAB_COUNT] = {"BRUSH", "COLOUR", "LAYERS", "MOTION", "FILE"};
    for (int t = 0; t < TAB_COUNT; t++)
        if (button(c, 10 + t, t * 64, 0, 63, 21, tabs[t], a->tab == t)) a->tab = t;
    switch (a->tab) {
    case TAB_BRUSH: tab_brush(c); break;
    case TAB_COLOUR: tab_colour(c); break;
    case TAB_LAYERS: tab_layers(c); break;
    case TAB_MOTION: tab_motion(c); break;
    case TAB_FILE: tab_file(c); break;
    }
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

    // buttons (both modes)
    if (in->down & K_X) {
        if (a->stroking) stroke_end(a);
        a->menu = !a->menu;
        a->active_widget = -1;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if ((in->down & K_B) && a->menu) { a->menu = false; canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1); }
    if (in->down & K_L) undo_do(a);
    if (in->down & K_R) redo_do(a);
    if (in->down & K_A) { a->playing = !a->playing; app_toast(a, a->playing ? "Motion on" : "Motion paused"); }
    if ((in->down & K_SELECT)) {
        a->solo = !a->solo;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        app_toast(a, a->solo ? "Solo layer" : "All layers");
    }
    if (!a->stroking) {
        int dl = 0;
        if (in->repeat & K_UP) dl = 1;
        if (in->repeat & K_DOWN) dl = -1;
        if (dl) {
            a->cur = clampi(a->cur + dl, 0, MAX_LAYERS - 1);
            char s[32]; snprintf(s, sizeof s, "Layer %d", a->cur + 1); app_toast(a, s);
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
        if (in->down & K_ZL) a->tool = (a->tool + T_COUNT - 1) % T_COUNT;
        if (in->down & K_ZR) a->tool = (a->tool + 1) % T_COUNT;
        if (in->down & (K_ZL | K_ZR)) app_toast(a, tool_names[a->tool]);
    }
    if (in->repeat & (K_LEFT | K_RIGHT)) {
        int *sz = &a->bs.size[a->tool];
        int step = *sz >= 10 ? 2 : 1;
        *sz = clampi(*sz + ((in->repeat & K_RIGHT) ? step : -step), 1, 40);
        char s[32]; snprintf(s, sizeof s, "Size %d", *sz); app_toast(a, s);
    }
    a->picking = (in->held & K_Y) != 0;

    if (a->menu) {
        Ctx c = {a, NULL, MODE_HIT, in->tx, in->ty, pressed, in->touch, false};
        if (pressed) a->active_widget = -1;
        layout(&c);
        if (released) a->active_widget = -1;
        return;
    }

    // canvas
    if (a->picking) {
        if (a->stroking) stroke_end(a);
        if (in->touch) pick_colour(a, in->tx, in->ty);
        return;
    }
    if (pressed) stroke_begin(a, in->tx + 0.5f, in->ty + 0.5f);
    else if (in->touch) stroke_move(a, in->tx + 0.5f, in->ty + 0.5f);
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
    for (int i = 0; i < MAX_LAYERS; i++) {
        Layer *l = &a->layers[i];
        int y = 30 + (MAX_LAYERS - 1 - i) * 30;
        bool cur = i == a->cur;
        uint32_t bg = cur ? C_ACCENT : (l->visible ? 0x3A3649U : 0x2A2833U);
        d_rect(out, TOPW, TOPH, 6, y, 28, 24, bg);
        char s[12]; snprintf(s, sizeof s, "%d", i + 1);
        d_text(out, TOPW, TOPH, 18, y + 4, s, cur ? 0x23212DU : (l->visible ? C_TEXT : C_DIM));
        if (l->scroll || l->wave) d_rect(out, TOPW, TOPH, 10, y + 16, 20, 2, cur ? 0x23212DU : C_ACC2);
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
}
