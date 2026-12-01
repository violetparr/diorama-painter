// App lifecycle, per-frame update and bottom-screen rendering.
#include "app.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>

uint32_t hsv_to_rgb(float h, float s, float v)
{
    h = h - floorf(h);
    float r, g, b;
    float hh = h * 6.0f;
    int i = (int)hh;
    float f = hh - i;
    float p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (i % 6) {
    case 0: r = v; g = t; b = p; break;
    case 1: r = q; g = v; b = p; break;
    case 2: r = p; g = v; b = t; break;
    case 3: r = p; g = q; b = v; break;
    case 4: r = t; g = p; b = v; break;
    default: r = v; g = p; b = q; break;
    }
    return ((uint32_t)(r * 255 + 0.5f) << 16) | ((uint32_t)(g * 255 + 0.5f) << 8) | (uint32_t)(b * 255 + 0.5f);
}

void rgb_to_hsv(uint32_t c, float *h, float *s, float *v)
{
    float r = ((c >> 16) & 255) / 255.0f, g = ((c >> 8) & 255) / 255.0f, b = (c & 255) / 255.0f;
    float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b));
    float d = mx - mn;
    *v = mx;
    *s = mx > 0 ? d / mx : 0;
    if (d <= 0) { return; }        // grey: keep the current hue
    float hh;
    if (mx == r) hh = (g - b) / d + (g < b ? 6 : 0);
    else if (mx == g) hh = (b - r) / d + 2;
    else hh = (r - g) / d + 4;
    *h = hh / 6.0f;
}

void app_toast(App *a, const char *msg)
{
    snprintf(a->toast, sizeof a->toast, "%s", msg);
    a->toast_until = a->now_ms + 1400;
}

// a fresh layer with default settings (pixels untouched)
const char *blend_names[B_COUNT] = {"NORMAL", "MULTIPLY", "SCREEN", "ADD", "DARKEN", "LIGHTEN", "OVERLAY", "DIFFERENCE"};

void layer_defaults(Layer *l, const char *name, int depth)
{
    snprintf(l->name, sizeof l->name, "%s", name);
    l->visible = true;
    l->opacity = 100;
    l->depth = depth;
    l->scroll = 0;
    l->wave = W_NONE;
    l->wave_amt = 4;
    l->wave_speed = 5;
    l->wave_size = 6;
    l->ymin = CH; l->ymax = -1;
    l->clip = false;
    l->blend = B_NORMAL;
    l->nemit = 0;
}

static void default_layers(App *a)
{
    static const char *names[4] = {"SKY", "FAR", "NEAR", "FRONT"};
    static const int depths[4] = {9, 5, 1, -3};
    a->nlayers = 4;
    for (int i = 0; i < MAX_LAYERS; i++)
        layer_defaults(&a->layers[i], i < 4 ? names[i] : "LAYER", i < 4 ? depths[i] : 0);
}

bool app_init(App *a, const char *base_path)
{
    memset(a, 0, sizeof *a);
    snprintf(a->base_path, sizeof a->base_path, "%s", base_path);
    for (int i = 0; i < MAX_LAYERS; i++) {
        a->layers[i].px = (uint32_t *)calloc(CW * CH, 4);
        if (!a->layers[i].px) return false;
    }
    a->mask = (uint8_t *)calloc(CW * CH, 1);
    a->flat = (uint32_t *)malloc(CW * CH * 4);
    if (!a->mask || !a->flat) return false;
    default_layers(a);

    a->cur = 2;
    a->paper = 0xFFFFFF;
    a->tool = T_PEN;
    for (int t = 0; t < T_COUNT; t++) { a->bs.size[t] = 6; a->bs.opacity[t] = 100; }
    a->bs.size[T_AIR] = 24; a->bs.opacity[T_AIR] = 60;
    a->bs.size[T_WATER] = 18; a->bs.opacity[T_WATER] = 70;
    a->bs.size[T_BLEND] = 16;
    a->bs.size[T_SMUDGE] = 14;
    a->bs.size[T_BLUR] = 16;
    a->bs.size[T_ERASE] = 12;
    a->bs.drag = 50; a->bs.wet = 60; a->bs.flow = 40; a->bs.strength = 60; a->bs.tolerance = 12;
    a->bs.mix = 50; a->bs.blur = 50;
    a->bs.fx_type = FX_BUBBLES; a->bs.fx_amount = 50; a->bs.fx_size = 3;
    a->bs.size[T_FX] = 14;
    a->filter = F_SOFTEN;
    for (int f = 0; f < F_COUNT; f++) a->fstrength[f] = 50;
    a->fstrength[F_HUE] = 30; a->fstrength[F_LIGHT] = 20; a->fstrength[F_COLOUR] = 30;
    a->color = 0x2B4C9B;
    rgb_to_hsv(a->color, &a->hue, &a->sat, &a->val);
    a->color2 = 0xFFFFFF;
    a->playing = true;
    a->active_widget = -1;
    a->confirm_id = -1;
    a->rng = 12345;
    a->zoom = 1.0f;
    a->zoom_target = 1.0f;
    a->gal_sel = 1;
    a->ldrag = -1;
    a->dx0 = 0; a->dy0 = 0; a->dx1 = CW - 1; a->dy1 = CH - 1;

    settings_load(a);
    if (slot_exists(a, 0)) load_drawing(a, 0);   // carry on where you left off
    // open on the gallery, like Colors! 3D; L or the back arrow carries on drawing
    a->menu = true;
    a->tab = TAB_GALLERY;
    app_toast(a, "Press L or tap < to keep drawing");
    render_prepare(a);
    return true;
}

void app_free(App *a)
{
    undo_clear(a);
    for (int i = 0; i < a->npool; i++) free(a->pool[i]);
    a->npool = 0;
    for (int i = 0; i < MAX_LAYERS; i++) { free(a->layers[i].px); a->layers[i].px = NULL; }
    free(a->mask); free(a->flat);
    a->mask = NULL; a->flat = NULL;
}

void app_update(App *a, const Input *in)
{
    a->now_ms = in->time_ms;
    double dt = a->have_last ? (in->time_ms - a->last_ms) / 1000.0 : 0;
    if (dt < 0) dt = 0;
    if (dt > 0.1) dt = 0.1;
    a->last_ms = in->time_ms;
    a->have_last = true;
    a->dt = dt;
    if (a->playing) a->anim_t += dt;

    if (in->down & K_START) {
        if (a->stroking) stroke_end(a);
        save_drawing(a, 0);
        a->quit = true;
        return;
    }
    ui_update(a, in);
    render_prepare(a);
    if (a->playing) fx_update(a, dt);
}

void app_render_bottom(App *a, uint32_t *out)
{
    // the painting is always visible; the menu floats over it (like Colors! 3D)
    if (a->dx0 <= a->dx1) {
        render_flat(a, a->flat, a->dx0, a->dy0, a->dx1, a->dy1);
        a->dx0 = 1; a->dx1 = 0;
    }
    if (a->zoom <= 1.001f) {
        memcpy(out, a->flat, CW * CH * 4);
    } else {
        // nearest-neighbour zoom of the cached flat canvas
        uint32_t step = (uint32_t)(65536.0f / a->zoom);
        uint32_t sx0 = (uint32_t)((a->vx + 0.5f / a->zoom) * 65536.0f);
        for (int y = 0; y < CH; y++) {
            int sy = clampi((int)(a->vy + (y + 0.5f) / a->zoom), 0, CH - 1);
            const uint32_t *src = a->flat + sy * CW;
            uint32_t *dst = out + y * CW;
            uint32_t sx = sx0;
            for (int x = 0; x < CW; x++, sx += step) {
                int ix = (int)(sx >> 16);
                dst[x] = src[ix < CW ? ix : CW - 1];
            }
        }
    }
    fx_draw_bottom(a, out);
    if (a->menu) ui_draw(a, out);
    else ui_draw_canvas_overlay(a, out);
    if (a->now_ms < a->toast_until && a->toast[0]) {
        int w = d_text_w(a->toast) + 16;
        // a soft pill; at the top edge while the menu is open so it never hides buttons
        int x = (CW - w) / 2, y = a->menu ? 3 : CH - 26;
        d_round(out, CW, CH, x, y + 1, w, 19, 9, 0x1F1D26, 120);
        d_round(out, CW, CH, x, y, w, 19, 9, 0x3E3A4A, 235);
        d_text(out, CW, CH, x + 8, y + 6, a->toast, 0xF4F1F8);
    }
}
