// Bottom-screen menu (immediate-mode widgets) and top-screen HUD.
#include "app.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

// theme: soft and rounded like Colors! 3D, with a gentle light mode and a dark mode
typedef struct {
    uint32_t bg, panel, button, text, dim, accent, acc2, line, off, rowsel, warn, shadow;
} Theme;
static const Theme TH_LIGHT = {
    0xEFECF4, 0xE5E1EC, 0xFBFAFD, 0x3E3a4A, 0x8E889C, 0xE97DAA, 0x6B8ED6, 0xD6D1DF, 0xBFB9CA, 0xF7DDE9, 0xD86A6A, 0xD3CEDC,
};
static const Theme TH_DARK = {
    0x2B2834, 0x35313F, 0x433E50, 0xE9E5F1, 0x9D97AC, 0xEE8DB7, 0x8AA9EE, 0x4F4961, 0x5F5972, 0x55394C, 0xC85E66, 0x1F1D26,
};
static const Theme *th = &TH_LIGHT;
static void theme_set(const App *a) { th = a->dark ? &TH_DARK : &TH_LIGHT; }
#define C_BG     (th->bg)
#define C_PANEL  (th->panel)
#define C_PANEL2 (th->button)
#define C_TEXT   (th->text)
#define C_DIM    (th->dim)
#define C_ACCENT (th->accent)
#define C_ACC2   (th->acc2)
#define C_LINE   (th->line)
#define C_OFF    (th->off)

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
        uint32_t bg = selected ? C_ACCENT : (conf ? th->warn : C_PANEL2);
        int r = h >= 14 ? 5 : 3;
        d_round(c->buf, CW, CH, x, y + 1, w, h, r, th->shadow, 256);     // soft drop shadow
        d_round(c->buf, CW, CH, x, y, w, h, r, bg, 256);
        const char *txt = conf ? "SURE?" : label;
        int tw = d_text_w(txt);
        d_text(c->buf, CW, CH, x + (w - tw) / 2, y + (h - 7) / 2, txt, selected || conf ? 0xFFFFFFU : C_TEXT);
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
        uint32_t tc = enabled ? C_TEXT : C_OFF;
        d_text(c->buf, CW, CH, x + 2, y + 7, label, tc);
        d_round(c->buf, CW, CH, tx0 - 2, y + 8, tx1 - tx0 + 4, 5, 2, enabled ? C_LINE : C_PANEL, 256);
        int kx = tx0 + (*val - lo) * (tx1 - tx0) / (hi - lo);
        if (lo < 0) {   // centre tick for signed sliders
            int zx = tx0 + (0 - lo) * (tx1 - tx0) / (hi - lo);
            d_rect(c->buf, CW, CH, zx, y + 6, 1, 9, C_DIM);
            int a0 = kx < zx ? kx : zx, a1 = kx < zx ? zx : kx;
            d_rect(c->buf, CW, CH, a0, y + 8, a1 - a0, 5, enabled ? C_ACCENT : C_OFF);
        } else {
            d_round(c->buf, CW, CH, tx0 - 2, y + 8, kx - tx0 + 4, 5, 2, enabled ? C_ACCENT : C_OFF, 256);
        }
        d_circle(c->buf, CW, CH, kx, y + 10, 6, enabled ? 0xFFFFFFU : C_PANEL, true);
        d_circle(c->buf, CW, CH, kx, y + 10, 6, enabled ? (c->a->active_widget == id ? C_ACCENT : C_DIM) : C_OFF, false);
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

// Which button does which job (Colors! 3D style).
// Right-handed: L = menu, R = undo, D-pad right = colour picker, D-pad left = hand,
// D-pad up/down = brush size, ZL/ZR = change brush. Left-handed: mirrored onto R and the face buttons.
typedef struct { uint32_t menu, undo, pan, pick, sbig, ssmall; const char *n_menu, *n_undo, *n_pan, *n_pick, *n_size; } KeyMap;

static KeyMap keymap(const App *a)
{
    if (a->lefty) return (KeyMap){K_R, K_L, K_A, K_Y, K_X, K_B, "R", "L", "A", "Y", "X/B"};   // X bigger, B smaller
    return (KeyMap){K_L, K_R, K_LEFT, K_RIGHT, K_UP, K_DOWN, "L", "R", "<", ">", "^/~"};
}

// vertical gauge (Colors-style size / opacity)
static bool vslider(Ctx *c, int id, int x, int y, int w, int h, const char *label, int *val, int lo, int hi)
{
    int ty0 = y + 16, ty1 = y + h - 16;        // track top / bottom
    if (c->mode == MODE_DRAW) {
        char s[12];
        snprintf(s, sizeof s, "%d", *val);
        d_text(c->buf, CW, CH, x + (w - d_text_w(s)) / 2, y + 3, s, C_TEXT);
        int mx = x + w / 2;
        d_round(c->buf, CW, CH, mx - 2, ty0 - 2, 5, ty1 - ty0 + 4, 2, C_LINE, 256);
        int ky = ty1 - (*val - lo) * (ty1 - ty0) / (hi - lo);
        d_round(c->buf, CW, CH, mx - 2, ky, 5, ty1 - ky + 2, 2, C_ACCENT, 256);
        d_circle(c->buf, CW, CH, mx, ky, 7, 0xFFFFFF, true);
        d_circle(c->buf, CW, CH, mx, ky, 7, c->a->active_widget == id ? C_ACCENT : C_DIM, false);
        d_text(c->buf, CW, CH, x + (w - d_text_w(label)) / 2, y + h - 10, label, C_DIM);
        return false;
    }
    if (!c->consumed && c->pressed && inside(c->tx, c->ty, x, y, w, h)) {
        c->consumed = true;
        c->a->active_widget = id;
    }
    if (c->a->active_widget == id && c->held) {
        int v = lo + ((ty1 - c->ty) * (hi - lo) + (ty1 - ty0) / 2) / (ty1 - ty0);
        v = clampi(v, lo, hi);
        if (v != *val) { *val = v; return true; }
    }
    return false;
}

// ------------------------------------------------------------ tabs

// The main page, laid out like Colors! 3D:
// colour box + brushes on the left, colour ring in the middle, gauges on the right.
static uint32_t ring_cache[200 * 200];
static int ring_cache_r = -1;
static uint32_t sq_cache[120 * 120];
static float sq_cache_hue = -1;
static int sq_cache_s = -1;

typedef struct { const char *label; int *val; int lo, hi; int id; } Gauge;

static int tool_gauges(App *a, Gauge *g)
{
    int n = 0;
    BrushSettings *b = &a->bs;
    int t = a->tool;
    if (t == T_FX) {
        g[n++] = (Gauge){"SIZE", &b->fx_size, 1, 10, 151};
        g[n++] = (Gauge){"AMT", &b->fx_amount, 1, 100, 150};
        g[n++] = (Gauge){"GAP", &b->size[T_FX], 4, 40, 152};
        return n;
    }
    if (t != T_FILL && t != T_GRAD) g[n++] = (Gauge){"SIZE", &b->size[t], 1, 40, 120};
    g[n++] = (Gauge){"OPAC", &b->opacity[t], 1, 100, 121};
    switch (t) {
    case T_WATER:  g[n++] = (Gauge){"DRAG", &b->drag, 0, 100, 122}; g[n++] = (Gauge){"WET", &b->wet, 0, 100, 123}; break;
    case T_AIR:    g[n++] = (Gauge){"FLOW", &b->flow, 1, 100, 124}; break;
    case T_BLEND:  g[n++] = (Gauge){"MIX", &b->mix, 1, 100, 127}; break;
    case T_SMUDGE: g[n++] = (Gauge){"STR", &b->strength, 1, 100, 125}; break;
    case T_BLUR:   g[n++] = (Gauge){"AMT", &b->blur, 1, 100, 128}; break;
    case T_FILL:   g[n++] = (Gauge){"TOL", &b->tolerance, 0, 100, 126}; break;
    }
    return n;
}

static void tab_paint(Ctx *c)
{
    App *a = c->a;
    // --- colour box (top left): main colour, with the 2nd colour tucked behind; tap to swap
    if (c->mode == MODE_DRAW) {
        d_round(c->buf, CW, CH, 4, 4, 56, 40, 6, C_BG, 240);
        d_round(c->buf, CW, CH, 30, 22, 26, 18, 3, a->color2, 256);
        d_round(c->buf, CW, CH, 8, 8, 34, 26, 4, a->color, 256);
        d_frame(c->buf, CW, CH, 8, 8, 34, 26, C_LINE);
    } else if (!c->consumed && c->pressed && inside(c->tx, c->ty, 4, 4, 56, 40)) {
        c->consumed = true;
        uint32_t t = a->color; a->color = a->color2; a->color2 = t;
        rgb_to_hsv(a->color, &a->hue, &a->sat, &a->val);
    }
    // --- brushes (left column)
    if (c->mode == MODE_DRAW) d_round(c->buf, CW, CH, 4, 48, 56, 166, 6, C_BG, 240);
    for (int t = 0; t < T_COUNT; t++)
        if (button(c, 100 + t, 7, 51 + t * 16, 50, 15, tool_names[t], a->tool == t)) a->tool = t;

    // --- gauges (right panel)
    Gauge g[4];
    int ng = tool_gauges(a, g);
    int gw = 29, pw = ng * gw + 6, px = CW - 4 - pw;
    if (c->mode == MODE_DRAW) d_round(c->buf, CW, CH, px, 22, pw, 192, 8, C_BG, 240);
    for (int i = 0; i < ng; i++) vslider(c, g[i].id, px + 3 + i * gw, 24, gw, 188, g[i].label, g[i].val, g[i].lo, g[i].hi);
    // undo / redo pills above the gauges
    if (button(c, 20, CW - 60, 3, 27, 16, "UNDO", false)) undo_do(a);
    if (button(c, 21, CW - 31, 3, 27, 16, "REDO", false)) redo_do(a);

    // --- colour ring + saturation/brightness square (middle)
    int left = 64, right = px - 4;
    int top = 4, bottom = 214;
    if (a->tool == T_FX) {
        // effect type: one pill that cycles through the effects
        char s[24]; snprintf(s, sizeof s, "< %s >", fx_names[a->bs.fx_type]);
        if (button(c, 140, left + 4, 4, right - left - 8, 18, s, true)) a->bs.fx_type = (a->bs.fx_type + 1) % FX_COUNT;
        top = 24;
    }
    int R = (right - left) / 2 - 2;
    if (R > (bottom - top) / 2 - 2) R = (bottom - top) / 2 - 2;
    if (R > 98) R = 98;
    int cx = (left + right) / 2, cy = (top + bottom) / 2;
    int ri = R - 13;                           // inner radius of the ring
    int sq = (int)((ri - 4) * 1.41421f);       // square that fits inside the ring
    int sx = cx - sq / 2, sy = cy - sq / 2;
    if (c->mode == MODE_DRAW) {
        if (ring_cache_r != R) {
            for (int y = 0; y < 2 * R + 1; y++)
                for (int x = 0; x < 2 * R + 1; x++) {
                    float dx = x - R, dy = y - R, d = sqrtf(dx * dx + dy * dy);
                    uint32_t v = 0;
                    if (d <= R + 0.5f && d >= ri - 0.5f) {
                        float hh = atan2f(dx, -dy) / 6.2831853f; if (hh < 0) hh += 1;
                        v = 0xFF000000u | hsv_to_rgb(hh, 1, 1);
                    } else if (d > R + 0.5f && d <= R + 2.0f) v = 0xFF000000u | 0xFFFFFFu;
                    else if (d < ri - 0.5f && d >= ri - 2.0f) v = 0xFF000000u | 0xFFFFFFu;
                    ring_cache[y * 200 + x] = v;
                }
            ring_cache_r = R;
        }
        for (int y = 0; y < 2 * R + 1; y++)
            for (int x = 0; x < 2 * R + 1; x++) {
                uint32_t v = ring_cache[y * 200 + x];
                int X = cx - R + x, Y = cy - R + y;
                if ((v >> 24) && X >= 0 && Y >= 0 && X < CW && Y < CH) c->buf[Y * CW + X] = v & 0xFFFFFF;
            }
        if (a->hue != sq_cache_hue || sq != sq_cache_s) {
            for (int y = 0; y < sq; y++)
                for (int x = 0; x < sq; x++)
                    sq_cache[y * 120 + x] = hsv_to_rgb(a->hue, x / (float)(sq - 1), 1.0f - y / (float)(sq - 1));
            sq_cache_hue = a->hue; sq_cache_s = sq;
        }
        d_rect(c->buf, CW, CH, sx - 2, sy - 2, sq + 4, sq + 4, 0xFFFFFF);
        for (int y = 0; y < sq; y++) memcpy(c->buf + (sy + y) * CW + sx, sq_cache + y * 120, sq * 4);
        // markers
        float an = a->hue * 6.2831853f;
        int hx = cx + (int)lroundf(sinf(an) * (ri + R) / 2), hy = cy - (int)lroundf(cosf(an) * (ri + R) / 2);
        d_circle(c->buf, CW, CH, hx, hy, 6, 0xFFFFFF, false);
        d_circle(c->buf, CW, CH, hx, hy, 5, 0x333333, false);
        int kx = sx + (int)(a->sat * (sq - 1)), ky = sy + (int)((1 - a->val) * (sq - 1));
        d_circle(c->buf, CW, CH, kx, ky, 5, 0xFFFFFF, false);
        d_circle(c->buf, CW, CH, kx, ky, 4, 0x333333, false);
    } else if (!c->consumed && c->pressed) {
        float dx = c->tx - cx, dy = c->ty - cy, d = sqrtf(dx * dx + dy * dy);
        if (inside(c->tx, c->ty, sx - 3, sy - 3, sq + 6, sq + 6)) { a->active_widget = 200; c->consumed = true; }
        else if (d >= ri - 6 && d <= R + 6) { a->active_widget = 201; c->consumed = true; }
    }
    if (c->mode == MODE_HIT && c->held) {
        if (a->active_widget == 200) {
            a->sat = clampf((c->tx - sx) / (float)(sq - 1), 0, 1);
            a->val = clampf(1 - (c->ty - sy) / (float)(sq - 1), 0, 1);
            a->color = hsv_to_rgb(a->hue, a->sat, a->val);
        } else if (a->active_widget == 201) {
            float hh = atan2f((float)(c->tx - cx), (float)(cy - c->ty)) / 6.2831853f;
            if (hh < 0) hh += 1;
            a->hue = clampf(hh, 0, 0.999f);
            a->color = hsv_to_rgb(a->hue, a->sat, a->val);
        }
    }
}

static void layer_thumb(App *a, uint32_t *buf, int x, int y, int li)
{
    Layer *l = &a->layers[li];
    uint32_t c1 = a->dark ? 0x4A4558U : 0xF1EFF5U, c2 = a->dark ? 0x3C3848U : 0xDDD9E4U;
    for (int ty = 0; ty < 18; ty++)
        for (int tx = 0; tx < 24; tx++) {
            uint32_t bg = ((tx >> 2) ^ (ty >> 2)) & 1 ? c1 : c2;
            uint32_t p = l->px[(ty * 13 + 6) * CW + tx * 13 + 6];
            buf[(y + ty) * CW + x + tx] = (p >> 24) ? px_over(bg, p) : bg;
        }
}

static void fx_reset_all(App *a) { for (int i = 0; i < MAX_PARTICLES; i++) a->parts[i].alive = 0; }

// move a layer to a new place in the stack (everything in between shifts along)
static void layer_move(App *a, int from, int to)
{
    if (from == to || from < 0 || to < 0 || from >= a->nlayers || to >= a->nlayers) return;
    Layer t = a->layers[from];
    if (from < to) for (int i = from; i < to; i++) a->layers[i] = a->layers[i + 1];
    else for (int i = from; i > to; i--) a->layers[i] = a->layers[i - 1];
    a->layers[to] = t;
    a->layers[0].clip = false;
    a->cur = to;
    undo_forget(a); fx_reset_all(a);       // history and particles refer to layer slots
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
}

#define PAGE_SHIFT_L 20   // same as PAGE_SHIFT below
#define LROW_Y 24
#define LROW_H 20

static void layer_row(Ctx *c, int li, int x, int y, int w, bool lifted)
{
    App *a = c->a;
    Layer *l = &a->layers[li];
    int ind = l->clip && li > 0 ? 12 : 0;   // clipped layers are indented under their base
    bool cur = li == a->cur;
    if (lifted) d_round(c->buf, CW, CH, x + 2, y + 3, w, LROW_H - 1, 5, th->shadow, 256);
    d_round(c->buf, CW, CH, x, y, w, LROW_H - 1, 5, cur ? th->rowsel : (lifted ? C_PANEL2 : C_PANEL), 256);
    if (cur) d_round(c->buf, CW, CH, x, y + 3, 3, LROW_H - 7, 1, C_ACCENT, 256);
    // eye
    d_text(c->buf, CW, CH, x + 7, y + 6, l->visible ? "@" : "-", l->visible ? C_TEXT : C_OFF);
    if (ind) d_text(c->buf, CW, CH, x + 28, y + 6, "~", C_ACC2);
    layer_thumb(a, c->buf, x + 28 + ind, y, li);
    char s[40];
    snprintf(s, sizeof s, "%d %s", li + 1, l->name);
    d_text(c->buf, CW, CH, x + 56 + ind, y + 2, s, l->visible ? C_TEXT : C_DIM);
    char m[64] = "";
    int n = 0;
    if (ind) n = snprintf(m, sizeof m, "CLIPPED");
    else {
        n = snprintf(m, sizeof m, "DEPTH %+d", l->depth);
        if (l->scroll) n += snprintf(m + n, sizeof m - n, " SLIDE");
        if (l->wave) n += snprintf(m + n, sizeof m - n, " %s", wave_names[l->wave]);
    }
    if (l->nemit) snprintf(m + n, sizeof m - n, " FX");
    d_text(c->buf, CW, CH, x + 56 + ind, y + 11, m, C_DIM);
    // opacity and blend mode on the right
    int rx = x + w - 5;
    if (l->blend) { int tw = d_text_w(blend_names[l->blend]); d_text(c->buf, CW, CH, rx - tw, y + 11, blend_names[l->blend], C_ACC2); }
    if (l->opacity < 100) { snprintf(s, sizeof s, "%d%%", l->opacity); d_text(c->buf, CW, CH, rx - d_text_w(s), y + 2, s, C_DIM); }
    if (lifted) d_text(c->buf, CW, CH, x + w - 16, y + 2, "=", C_ACCENT);
}

static void blend_picker(Ctx *c)
{
    App *a = c->a;
    Layer *l = &a->layers[a->cur];
    static const char *hint[B_COUNT] = {
        "JUST PAINT ON TOP", "DARKENS, LIKE INK", "LIGHTENS, LIKE LIGHT", "BRIGHT GLOW",
        "KEEPS THE DARKER", "KEEPS THE LIGHTER", "BOOSTS CONTRAST", "INVERTS UNDERNEATH",
    };
    if (c->mode == MODE_DRAW) {
        d_round(c->buf, CW, CH, 6, 28, CW - 12, 182, 8, th->shadow, 256);
        d_round(c->buf, CW, CH, 4, 26, CW - 8, 182, 8, C_BG, 256);
        d_text(c->buf, CW, CH, 14, 34, "BLEND MODE", C_ACCENT);
        d_text(c->buf, CW, CH, 80, 34, "HOW THIS LAYER MIXES WITH THE ONES BELOW", C_DIM);
    }
    for (int b = 0; b < B_COUNT; b++) {
        int col = b % 2, row = b / 2;
        int x = 12 + col * 150, y = 48 + row * 39;
        if (button(c, 350 + b, x, y, 144, 22, blend_names[b], l->blend == b)) {
            l->blend = b;
            a->blend_pick = false;
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
        if (c->mode == MODE_DRAW) d_text(c->buf, CW, CH, x + 4, y + 26, hint[b], C_DIM);
    }
    // tapping anywhere else closes it
    if (c->mode == MODE_HIT && !c->consumed && c->pressed) { c->consumed = true; a->blend_pick = false; }
}

static void tab_layers(Ctx *c)
{
    App *a = c->a;
    int n = a->nlayers;
    int tx = c->tx, ty = c->ty;

    if (a->blend_pick) { blend_picker(c); return; }

    // --- dragging a layer to a new place
    if (a->ldrag >= 0 && c->mode == MODE_HIT) {
        if (!c->held) {
            // drop it where the stylus was last
            int to = n - 1 - clampi((a->last_ty + PAGE_SHIFT_L - LROW_Y) / LROW_H, 0, n - 1);
            if (to != a->ldrag) app_toast(a, "Layer moved");
            layer_move(a, a->ldrag, to);
            a->ldrag = -1;
            a->active_widget = -1;
        }
        c->consumed = true;
        return;
    }
    if (a->ldrag >= 0 && c->mode == MODE_DRAW) {
        int fy = a->last_ty + PAGE_SHIFT_L - LROW_H / 2;
        int target = clampi((fy + LROW_H / 2 - LROW_Y) / LROW_H, 0, n - 1);
        int k = 0;     // walk the other layers, front first, leaving a gap at the target row
        for (int row = 0; row < n; row++) {
            int y = LROW_Y + row * LROW_H;
            if (row == target) {
                d_round(c->buf, CW, CH, 2, y, 316, LROW_H - 1, 5, C_PANEL, 256);
                d_frame(c->buf, CW, CH, 4, y + 1, 312, LROW_H - 3, C_ACCENT);
                continue;
            }
            int li = n - 1 - k;
            if (li == a->ldrag) { k++; li = n - 1 - k; }
            k++;
            if (li >= 0) layer_row(c, li, 2, y, 316, false);
        }
        layer_row(c, a->ldrag, 8, clampi(fy, LROW_Y - 4, LROW_Y + (n - 1) * LROW_H + 4), 306, true);
        d_text(c->buf, CW, CH, 8, 216, "LET GO TO DROP THE LAYER HERE", C_ACCENT);
        return;
    }

    // --- the layer list, front layer first
    for (int row = 0; row < n; row++) {
        int li = n - 1 - row;
        Layer *l = &a->layers[li];
        int y = LROW_Y + row * LROW_H;
        if (c->mode == MODE_DRAW) { layer_row(c, li, 2, y, 316, false); continue; }
        if (!c->consumed && c->pressed && inside(tx, ty, 2, y, 24, LROW_H)) {
            c->consumed = true;
            l->visible = !l->visible;
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        } else if (!c->consumed && c->pressed && inside(tx, ty, 26, y, 292, LROW_H)) {
            c->consumed = true;
            a->cur = li;
            a->active_widget = 700;           // may turn into a drag if held
            a->ldrag_t0 = a->now_ms;
            a->ldrag_y0 = ty;
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
    }
    // hold on a layer (or slide it up/down) to pick it up
    if (c->mode == MODE_HIT && a->active_widget == 700 && c->held &&
        (a->now_ms - a->ldrag_t0 > 350 || abs(ty - a->ldrag_y0) > 10)) {
        a->ldrag = a->cur;
        c->consumed = true;
        return;
    }
    if (c->mode == MODE_DRAW && n < MAX_LAYERS)
        d_text(c->buf, CW, CH, 10, LROW_Y + n * LROW_H + 6, "HOLD A LAYER AND DRAG IT TO MOVE IT UP OR DOWN", C_DIM);

    // --- opacity and blend mode for the selected layer
    Layer *cl = &a->layers[a->cur];
    int y = 188;
    if (slider(c, 340, 2, y, 206, "OPACITY", &cl->opacity, 0, 100, true)) canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    char s[32];
    snprintf(s, sizeof s, "BLEND: %s", cl->blend == B_DIFF ? "DIFF." : blend_names[cl->blend]);
    if (button(c, 341, 210, y, 108, 20, s, cl->blend != B_NORMAL)) a->blend_pick = true;

    // --- layer buttons
    y = 212;
    if (button(c, 330, 2, y, 51, 21, "+ ADD", false)) { if (layer_add(a, false)) app_toast(a, "New layer added"); }
    if (button(c, 331, 55, y, 51, 21, "COPY", false)) { if (layer_add(a, true)) app_toast(a, "Layer duplicated"); }
    bool can_clip = a->cur > 0;
    if (button(c, 332, 108, y, 51, 21, "~ CLIP", cl->clip) && can_clip) {
        cl->clip = !cl->clip;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        app_toast(a, cl->clip ? "Clipped to the layer below" : "Clip off");
    }
    if (button(c, 322, 161, y, 51, 21, "MIRROR", false)) {
        undo_push(a, a->cur);
        for (int yy = 0; yy < CH; yy++) {
            uint32_t *r = cl->px + yy * CW;
            for (int x = 0; x < CW / 2; x++) { uint32_t t = r[x]; r[x] = r[CW - 1 - x]; r[CW - 1 - x] = t; }
        }
        for (int k = 0; k < cl->nemit; k++) cl->emit[k].x = (int16_t)(CW - 1 - cl->emit[k].x);
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (button_confirm(c, 323, 214, y, 51, 21, "CLEAR")) { layer_clear(a, a->cur); app_toast(a, "Layer cleared"); }
    if (button_confirm(c, 333, 267, y, 51, 21, "DELETE")) { if (layer_delete(a)) app_toast(a, "Layer deleted"); }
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

static void tab_effects(Ctx *c)
{
    App *a = c->a;
    char s[48];
    snprintf(s, sizeof s, "FILTERS FOR LAYER %d: %s", a->cur + 1, a->layers[a->cur].name);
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
    label(c, 8, 208, "TAP UNDO (OR PRESS R) IF YOU DON'T LIKE IT.", C_DIM);
}

static void help_panel(Ctx *c)
{
    App *a = c->a;
    KeyMap k = keymap(a);
    if (c->mode == MODE_HIT) {
        if (!c->consumed && c->pressed) { c->consumed = true; a->show_help = false; }
        return;
    }
    char h[10][56];
    snprintf(h[0], sizeof h[0], "%s  TAP: MENU  /  HOLD: PEEK AT MENU", k.n_menu);
    snprintf(h[1], sizeof h[1], "%s  UNDO   (REDO IS IN THE MENU BAR)", k.n_undo);
    snprintf(h[2], sizeof h[2], "CIRCLE PAD < >   CHANGE LAYER");
    snprintf(h[3], sizeof h[3], "CIRCLE PAD ^ ~   ZOOM IN / OUT");
    snprintf(h[4], sizeof h[4], "HOLD %s + DRAG     HAND: MOVE AROUND", k.n_pan);
    snprintf(h[5], sizeof h[5], "HOLD %s%s + TOUCH  PICK A COLOUR", k.n_pick, a->lefty ? "" : " (OR Y)");
    snprintf(h[6], sizeof h[6], "%s   BRUSH SIZE BIGGER / SMALLER", k.n_size);
    snprintf(h[7], sizeof h[7], "ZL / ZR   CHANGE BRUSH");
    snprintf(h[8], sizeof h[8], "SELECT  MOTION ON / OFF");
    snprintf(h[9], sizeof h[9], "START   SAVE AND QUIT");
    d_round(c->buf, CW, CH, 4, 24, 312, 211, 8, C_PANEL, 256);
    d_text(c->buf, CW, CH, 12, 32, a->lefty ? "CONTROLS (LEFT-HANDED)" : "CONTROLS", C_ACCENT);
    for (int i = 0; i < 10; i++) d_text(c->buf, CW, CH, 12, 48 + i * 17, h[i], i & 1 ? C_DIM : C_TEXT);
    d_text(c->buf, CW, CH, 196, 222, "TAP TO CLOSE", C_DIM);
    d_text(c->buf, CW, CH, 12, 222, "V" APP_VERSION, C_DIM);
}

static void tab_gallery(Ctx *c)
{
    App *a = c->a;
    if (a->show_help) { help_panel(c); return; }
    if (!a->thumbs_valid) {
        for (int i = 1; i <= SAVE_SLOTS; i++) a->thumb_has[i] = load_thumb(a, i, a->thumbs[i]);
        a->thumbs_valid = true;
    }
    // 8 slots, 4 x 2
    for (int i = 1; i <= SAVE_SLOTS; i++) {
        int x = 4 + ((i - 1) % 4) * 79, y = 25 + ((i - 1) / 4) * 62;
        bool used = slot_exists(a, i);
        if (c->mode == MODE_DRAW) {
            if (used && a->thumb_has[i]) {
                for (int ty = 0; ty < THH; ty++) memcpy(c->buf + (y + ty) * CW + x, a->thumbs[i] + ty * THW, THW * 4);
            } else {
                d_rect(c->buf, CW, CH, x, y, THW, THH, used ? C_LINE : C_PANEL);
                d_text(c->buf, CW, CH, x + (THW - d_text_w(used ? "SAVED" : "EMPTY")) / 2, y + 24, used ? "SAVED" : "EMPTY", C_DIM);
            }
            bool sel = a->gal_sel == i;
            d_frame(c->buf, CW, CH, x - 1, y - 1, THW + 2, THH + 2, sel ? C_ACCENT : C_PANEL);
            if (sel) d_frame(c->buf, CW, CH, x - 2, y - 2, THW + 4, THH + 4, C_ACCENT);
            char s[12]; snprintf(s, sizeof s, "%d", i);
            d_rect(c->buf, CW, CH, x, y, 9, 10, sel ? C_ACCENT : C_BG);
            d_text(c->buf, CW, CH, x + 2, y + 2, s, sel ? C_BG : C_TEXT);
        } else if (!c->consumed && c->pressed && inside(c->tx, c->ty, x, y, THW, THH)) {
            c->consumed = true;
            a->gal_sel = i;
            a->confirm_id = -1;
        }
    }
    int i = a->gal_sel;
    bool used = slot_exists(a, i);
    char s[24];
    int y = 152;
    snprintf(s, sizeof s, "OPEN %d", i);
    if (used ? button_confirm(c, 510, 4, y, 102, 24, s) : button(c, 510, 4, y, 102, 24, "(EMPTY)", false)) {
        if (used) app_toast(a, load_drawing(a, i) ? "Opened" : "Could not open");
    }
    snprintf(s, sizeof s, "SAVE TO %d", i);
    if (used ? button_confirm(c, 511, 109, y, 102, 24, s) : button(c, 511, 109, y, 102, 24, s, false))
        app_toast(a, save_drawing(a, i) ? "Saved!" : "Save failed (SD card?)");
    if (button(c, 520, 214, y, 102, 24, "EXPORT BMP", false)) {
        char name[64];
        if (export_bmp(a, name, sizeof name)) { char msg[80]; snprintf(msg, sizeof msg, "Saved %s", name); app_toast(a, msg); }
        else app_toast(a, "Export failed");
    }
    y += 28;
    if (button_confirm(c, 522, 4, y, 102, 24, "NEW DRAWING")) {
        static const char *names[4] = {"SKY", "FAR", "NEAR", "FRONT"};
        static const int depths[4] = {9, 5, 1, -3};
        for (int k = 0; k < MAX_LAYERS; k++) {
            memset(a->layers[k].px, 0, CW * CH * 4);
            layer_defaults(&a->layers[k], k < 4 ? names[k] : "LAYER", k < 4 ? depths[k] : 0);
        }
        a->nlayers = 4;
        a->cur = 2;
        fx_reset_all(a);
        undo_clear(a);
        a->paper = 0xFFFFFF;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        app_toast(a, "New drawing");
    }
    if (button(c, 521, 109, y, 102, 24, "PAPER = COLOUR", false)) {
        a->paper = a->color;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    if (button(c, 523, 214, y, 102, 24, a->solo ? "SHOW ALL" : "SOLO LAYER", a->solo)) {
        a->solo = !a->solo;
        canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    }
    y += 28;
    if (button(c, 524, 4, y, 102, 24, a->lefty ? "LEFT-HAND: ON" : "LEFT-HAND: OFF", a->lefty)) {
        a->lefty = !a->lefty;
        settings_save(a);
        app_toast(a, a->lefty ? "Left-handed controls" : "Right-handed controls");
    }
    if (button(c, 526, 109, y, 102, 24, a->dark ? "THEME: DARK" : "THEME: LIGHT", false)) {
        a->dark = !a->dark;
        theme_set(a);
        settings_save(a);
    }
    if (button(c, 525, 214, y, 102, 24, "CONTROLS", false)) a->show_help = true;
}

static uint32_t page_tmp[CW * CH];
#define PAGE_SHIFT 20

static void layout(Ctx *c)
{
    App *a = c->a;
    if (a->tab == TAB_PAINT) {
        tab_paint(c);
    } else {
        // the other pages are drawn as before, shifted up into a floating panel
        if (c->mode == MODE_DRAW) {
            d_round(c->buf, CW, CH, 2, 2, CW - 4, 213, 8, C_BG, 245);
            for (int y = 0; y < CH; y++)
                memcpy(page_tmp + y * CW, y >= PAGE_SHIFT ? c->buf + (y - PAGE_SHIFT) * CW : c->buf, CW * 4);
            Ctx p = *c; p.buf = page_tmp;
            switch (a->tab) {
            case TAB_LAYERS: tab_layers(&p); break;
            case TAB_MOTION: tab_motion(&p); break;
            case TAB_EFFECTS: tab_effects(&p); break;
            case TAB_GALLERY: tab_gallery(&p); break;
            }
            for (int y = 2; y < 215; y++) memcpy(c->buf + y * CW + 2, page_tmp + (y + PAGE_SHIFT) * CW + 2, (CW - 4) * 4);
        } else if (c->ty < 216 || !c->pressed) {
            Ctx p = *c; p.ty += PAGE_SHIFT;
            switch (a->tab) {
            case TAB_LAYERS: tab_layers(&p); break;
            case TAB_MOTION: tab_motion(&p); break;
            case TAB_EFFECTS: tab_effects(&p); break;
            case TAB_GALLERY: tab_gallery(&p); break;
            }
            c->consumed = p.consumed;
        }
    }
    // tab bar along the bottom, with a back arrow and help, like Colors! 3D
    static const char *tabs[TAB_COUNT] = {"PAINT", "LAYERS", "MOTION", "EFFECTS", "GALLERY"};
    if (c->mode == MODE_DRAW) d_round(c->buf, CW, CH, 0, 217, CW, 23, 6, C_BG, 250);
    for (int t = 0; t < TAB_COUNT; t++)
        if (button(c, 10 + t, 24 + t * 55, 219, 53, 19, tabs[t], a->tab == t)) { a->tab = t; a->show_help = false; a->blend_pick = false; a->ldrag = -1; }
    if (button(c, 9, 2, 219, 20, 19, "<", false)) { a->menu = false; a->menu_by_press = false; canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1); }
    if (button(c, 18, 300, 219, 18, 19, "?", a->show_help)) { a->tab = TAB_GALLERY; a->show_help = !a->show_help; }
}

// ------------------------------------------------------------ controls (Colors!-style)

#define ZOOM_MAX 8.0f
static const float zoom_steps[] = {1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f};
#define NZOOM ((int)(sizeof zoom_steps / sizeof zoom_steps[0]))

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
    float mx = a->vx + CW / (2 * a->zoom), my = a->vy + CH / (2 * a->zoom);
    a->zoom = z;
    a->vx = mx - CW / (2 * z);
    a->vy = my - CH / (2 * z);
    view_clamp(a);
}

// the size setting of the current brush, or NULL if it has none
static int *size_ref(App *a, int *lo, int *hi)
{
    *lo = 1;
    if (a->tool == T_FX) { *hi = 10; return &a->bs.fx_size; }
    if (a->tool == T_FILL || a->tool == T_GRAD) return NULL;
    *hi = 40;
    return &a->bs.size[a->tool];
}

static void zoom_step(App *a, int dir)
{
    int i = 0;
    float cur = a->zoom_target;
    while (i < NZOOM - 1 && zoom_steps[i] < cur - 0.01f) i++;   // current (or next larger) step
    if (dir > 0) i = zoom_steps[i] > cur + 0.01f ? i : i + 1;
    else i = i - 1;
    i = clampi(i, 0, NZOOM - 1);
    a->zoom_target = zoom_steps[i];          // glides there over a few frames
    a->zoom_flash_until = a->now_ms + 1000;
}

void ui_draw_canvas_overlay(App *a, uint32_t *out)
{
    char s[48];
    KeyMap k = keymap(a);
    theme_set(a);
    // brush size preview after D-pad up/down
    if (a->now_ms < a->size_flash_until) {
        int lo, hi, *v = size_ref(a, &lo, &hi);
        if (v) {
            int sz = a->tool == T_FX ? *v * 4 : *v;
            int r = (int)(sz * a->zoom * 0.5f + 0.5f); if (r < 1) r = 1; if (r > 100) r = 100;
            d_circle(out, CW, CH, CW / 2, CH / 2, r + 1, 0xFFFFFF, false);
            d_circle(out, CW, CH, CW / 2, CH / 2, r, 0x333333, false);
            snprintf(s, sizeof s, "SIZE %d", *v);
            int w = d_text_w(s) + 16, by = CH / 2 + r + 8; if (by > CH - 20) by = CH - 20;
            d_round(out, CW, CH, (CW - w) / 2, by, w, 17, 8, 0xFFFFFF, 235);
            d_text(out, CW, CH, (CW - w) / 2 + 8, by + 5, s, 0x3E3A4A);
        }
    }
    // zoom badge, like Colors' "100%"
    if (a->now_ms < a->zoom_flash_until) {
        snprintf(s, sizeof s, "%d%%", (int)lroundf(a->zoom_target * 100));
        int w = d_text_w(s) + 16;
        int by = a->now_ms < a->layer_flash_until ? 30 : 6;
        d_round(out, CW, CH, (CW - w) / 2, by, w, 17, 8, 0xFFFFFF, 240);
        d_text(out, CW, CH, (CW - w) / 2 + 8, by + 5, s, C_TEXT);
    }
    // layer squares after switching layers (current one is hollow)
    if (a->now_ms < a->layer_flash_until) {
        int n = a->nlayers, sw = 22, gap = 14, tw = n * sw + (n - 1) * gap;
        for (int i = 0; i < n; i++) {
            int x = (CW - tw) / 2 + i * (sw + gap), y = 8;
            if (i == a->cur) {
                d_rect(out, CW, CH, x, y, sw, 16, 0xFFFFFF);
                d_frame(out, CW, CH, x, y, sw, 16, C_ACCENT);
                d_frame(out, CW, CH, x + 1, y + 1, sw - 2, 14, C_ACCENT);
            } else d_rect(out, CW, CH, x, y, sw, 16, a->layers[i].visible ? 0xF29AC6U : 0xF6D3E5U);
        }
    }
    // colour picker loupe: top half = colour under the stylus, bottom half = previous colour
    if (a->picking && a->touch_prev) {
        int cx = a->last_tx, cy = a->last_ty;
        for (int y = -30; y <= 30; y++)
            for (int x = -30; x <= 30; x++) {
                int d2 = x * x + y * y;
                int X = cx + x, Y = cy + y;
                if (X < 0 || Y < 0 || X >= CW || Y >= CH) continue;
                if (d2 <= 30 * 30 && d2 >= 21 * 21) out[Y * CW + X] = y < 0 ? a->color : a->pick_prev;
                else if ((d2 < 21 * 21 && d2 >= 18 * 18) || (d2 > 30 * 30 && d2 <= 32 * 32)) out[Y * CW + X] = 0xFFFFFF;
            }
    }
    // hand
    if ((a->prev_held & k.pan) && !a->menu) {
        const char *hint = a->zoom > 1.001f ? "HAND" : "ZOOM IN FIRST";
        int w = d_text_w(hint) + 14;
        d_round(out, CW, CH, 4, 4, w, 15, 7, 0xFFFFFF, 230);
        d_text(out, CW, CH, 11, 8, hint, C_ACC2);
    }
    if (a->zoom > 1.001f && a->now_ms >= a->zoom_flash_until) {
        snprintf(s, sizeof s, "%d%%", (int)lroundf(a->zoom * 100));
        int w = d_text_w(s) + 10;
        d_round(out, CW, CH, 3, CH - 16, w, 13, 6, 0xFFFFFF, 200);
        d_text(out, CW, CH, 8, CH - 13, s, C_DIM);
    }
}

// ------------------------------------------------------------ input

static void pick_colour(App *a, int x, int y)
{
    a->color = composite_pixel(a, x, y);
    rgb_to_hsv(a->color, &a->hue, &a->sat, &a->val);
}

static void menu_set(App *a, bool on)
{
    if (a->stroking) stroke_end(a);
    a->menu = on;
    a->active_widget = -1;
    a->zgrab = 0;
    a->ldrag = -1;
    a->blend_pick = false;
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
}

void ui_update(App *a, const Input *in)
{
    bool pressed = in->touch && !a->touch_prev;
    bool released = !in->touch && a->touch_prev;
    a->touch_prev = in->touch;
    uint32_t let_go = a->prev_held & ~in->held;
    if (in->touch) { a->last_tx = in->tx; a->last_ty = in->ty; }
    a->cursor_on = false;
    a->prev_held = in->held;
    KeyMap k = keymap(a);

    // menu: tap L to open / close it; or hold L, pick things, and let go to close
    if (in->down & k.menu) {
        if (a->menu) { menu_set(a, false); a->menu_by_press = false; }
        else { menu_set(a, true); a->menu_by_press = true; a->menu_press_ms = a->now_ms; }
    }
    if ((let_go & k.menu) && a->menu_by_press) {
        if (a->menu && a->now_ms - a->menu_press_ms > 450) menu_set(a, false);
        a->menu_by_press = false;
    }
    if (!a->lefty && (in->down & K_X)) menu_set(a, !a->menu);
    if ((in->down & K_B) && a->menu) menu_set(a, false);

    if (!a->menu || !(in->down & K_B)) {
        if (in->down & k.undo) undo_do(a);
    }
    if (in->down & K_SELECT) { a->playing = !a->playing; app_toast(a, a->playing ? "Motion on" : "Motion paused"); }

    // Circle Pad: left/right = layer, up/down = zoom (like Colors! 3D)
    if (!a->stroking && !a->zgrab) {
        int dl = 0;
        if (in->repeat & K_PRIGHT) dl = 1;
        if (in->repeat & K_PLEFT) dl = -1;
        if (dl) {
            a->cur = clampi(a->cur + dl, 0, a->nlayers - 1);
            a->layer_flash_until = a->now_ms + 1200;
            canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
        }
        if (in->repeat & K_PUP) zoom_step(a, +1);
        if (in->repeat & K_PDOWN) zoom_step(a, -1);
        // change brush: ZL / ZR
        if (in->repeat & K_ZL) a->tool = (a->tool + T_COUNT - 1) % T_COUNT;
        if (in->repeat & K_ZR) a->tool = (a->tool + 1) % T_COUNT;
        if (in->repeat & (K_ZL | K_ZR)) app_toast(a, tool_names[a->tool]);
        // brush size: D-pad up / down
        int ds = (in->repeat & k.sbig) ? 1 : (in->repeat & k.ssmall) ? -1 : 0;
        if (ds) {
            int lo, hi, *v = size_ref(a, &lo, &hi);
            if (v) {
                int step = *v >= 20 ? 2 : 1;
                *v = clampi(*v + ds * step, lo, hi);
                a->size_flash_until = a->now_ms + 900;
            } else app_toast(a, "This brush has no size");
        }
    }
    // zoom glides toward its target, keeping the middle of the view still
    if (fabsf(a->zoom - a->zoom_target) > 0.001f) {
        float k2 = clampf((float)a->dt * 14.0f, 0.05f, 1.0f);
        float z = a->zoom + (a->zoom_target - a->zoom) * k2;
        if (fabsf(z - a->zoom_target) < 0.01f) z = a->zoom_target;
        zoom_set(a, z);
    }
    // C-stick (New 3DS): smooth scrolling while zoomed in
    if (a->zoom > 1.001f) {
        int px = abs(in->csx) > 20 ? in->csx : 0, py = abs(in->csy) > 20 ? in->csy : 0;
        if (px || py) {
            a->vx += px / 156.0f * 6.0f / a->zoom;
            a->vy -= py / 156.0f * 6.0f / a->zoom;
            view_clamp(a);
        }
    }
    bool was_picking = a->picking;
    a->picking = (in->held & k.pick) || (!a->lefty && (in->held & K_Y));
    if (a->picking && (!was_picking || pressed)) a->pick_prev = a->color;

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
    // hold the hand button and drag to move the canvas
    if (pressed && !a->stroking) {
        if (in->held & k.pan) {
            a->zgrab = 2; a->zt0x = (float)in->tx; a->zt0y = (float)in->ty; a->zv0x = a->vx; a->zv0y = a->vy;
        }
    }
    if (a->zgrab) {
        if (in->touch && a->zgrab == 2) {
            a->vx = a->zv0x - (in->tx - a->zt0x) / a->zoom;
            a->vy = a->zv0y - (in->ty - a->zt0y) / a->zoom;
            view_clamp(a);
        }
        if (!in->touch) a->zgrab = 0;
        return;
    }
    if (pressed) stroke_begin(a, cxf, cyf);
    else if (in->touch) stroke_move(a, cxf, cyf);
    else if (released) stroke_end(a);
    if (in->touch) { a->cursor_on = true; a->cur_cx = cxf; a->cur_cy = cyf; }
}

void ui_draw(App *a, uint32_t *out)
{
    theme_set(a);
    Ctx c = {a, out, MODE_DRAW, 0, 0, false, false, false};
    layout(&c);
}

// ------------------------------------------------------------ top HUD (in the margins)

void ui_draw_top_hud(App *a, uint32_t *out)
{
    theme_set(a);
    // layer stack on the left: front at the top
    for (int i = 0; i < a->nlayers; i++) {
        Layer *l = &a->layers[i];
        int y = 6 + (a->nlayers - 1 - i) * 29;
        bool cur = i == a->cur;
        uint32_t bg = l->visible ? 0xF29AC6U : 0x5A4A55U;
        d_rect(out, TOPW, TOPH, 6, y, 28, 24, bg);
        if (cur) { d_rect(out, TOPW, TOPH, 9, y + 3, 22, 18, 0xFFFFFFU); }
        char s[12]; snprintf(s, sizeof s, "%d", i + 1);
        d_text(out, TOPW, TOPH, 18, y + 8, s, cur ? C_ACCENT : 0xFFFFFFU);
        if (l->scroll || l->wave || l->nemit) d_rect(out, TOPW, TOPH, 10, y + 19, 20, 2, cur ? C_ACCENT : 0xFFFFFFU);
        if (l->clip && i > 0) d_text(out, TOPW, TOPH, 10, y + 8, "~", cur ? C_ACCENT : 0xFFFFFFU);
    }
    // tool, size and colour on the right
    int x = TOPW - WIN_X + 4;
    d_text(out, TOPW, TOPH, x, 30, tool_names[a->tool], 0xEDE9F5U);
    char s[8]; snprintf(s, sizeof s, "%d", a->bs.size[a->tool]);
    d_text(out, TOPW, TOPH, x, 42, s, 0x8F8AA0U);
    d_rect(out, TOPW, TOPH, x, 56, 30, 22, a->color);
    d_frame(out, TOPW, TOPH, x, 56, 30, 22, 0x55506AU);
    d_text(out, TOPW, TOPH, x + 10, 200, a->playing ? "}" : "{", a->playing ? C_ACCENT : 0x8F8AA0U);
    if (a->picking) d_text(out, TOPW, TOPH, x, 90, "PICK", C_ACCENT);
    // brush outline where the stylus is, like Colors! 3D
    if (a->cursor_on && a->tool != T_FILL && a->tool != T_GRAD) {
        int r = a->tool == T_FX ? 4 : (int)(a->bs.size[a->tool] * 0.5f + 0.5f);
        int bx = WIN_X + (int)a->cur_cx, by = (int)a->cur_cy;
        d_circle(out, TOPW, TOPH, bx, by, r < 2 ? 2 : r, 0x333333U, false);
    }
    if (a->zoom > 1.001f) {
        char z[12]; snprintf(z, sizeof z, "%.1fX", a->zoom);
        d_text(out, TOPW, TOPH, x, 110, z, 0x7FC8F8U);
        // outline of the area the touch screen is showing (doesn't cover the painting)
        int bx = WIN_X + (int)a->vx, by = (int)a->vy;
        int bw = (int)(CW / a->zoom + 0.5f), bh = (int)(CH / a->zoom + 0.5f);
        d_frame(out, TOPW, TOPH, bx - 1, by - 1, bw + 2, bh + 2, 0x1C1A24U);
        d_frame(out, TOPW, TOPH, bx, by, bw, bh, C_ACCENT);
        d_frame(out, TOPW, TOPH, bx + 1, by + 1, bw - 2, bh - 2, 0x1C1A24U);
    }
}
