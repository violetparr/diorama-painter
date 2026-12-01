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

static const char *default_names[MAX_LAYERS] = {"SKY", "FAR", "MIDDLE", "NEAR", "FRONT", "TOP"};

static void default_layers(App *a)
{
    static const int depths[MAX_LAYERS] = {9, 6, 3, 0, -3, -6};
    for (int i = 0; i < MAX_LAYERS; i++) {
        Layer *l = &a->layers[i];
        snprintf(l->name, sizeof l->name, "%s", default_names[i]);
        l->visible = true;
        l->opacity = 100;
        l->depth = depths[i];
        l->scroll = 0;
        l->wave = W_NONE;
        l->wave_amt = 4;
        l->wave_speed = 5;
        l->wave_size = 6;
        l->ymin = CH; l->ymax = -1;
    }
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

    a->cur = 3;
    a->paper = 0xFFFFFF;
    a->tool = T_PEN;
    for (int t = 0; t < T_COUNT; t++) { a->bs.size[t] = 6; a->bs.opacity[t] = 100; }
    a->bs.size[T_AIR] = 24; a->bs.opacity[T_AIR] = 60;
    a->bs.size[T_WATER] = 18; a->bs.opacity[T_WATER] = 70;
    a->bs.size[T_BLEND] = 14;
    a->bs.size[T_ERASE] = 12;
    a->bs.drag = 50; a->bs.wet = 60; a->bs.flow = 40; a->bs.strength = 60; a->bs.tolerance = 12;
    a->color = 0x2B4C9B;
    rgb_to_hsv(a->color, &a->hue, &a->sat, &a->val);
    a->color2 = 0xFFFFFF;
    a->playing = true;
    a->active_widget = -1;
    a->confirm_id = -1;
    a->rng = 12345;
    a->dx0 = 0; a->dy0 = 0; a->dx1 = CW - 1; a->dy1 = CH - 1;

    if (slot_exists(a, 0)) load_drawing(a, 0);   // carry on where you left off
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
    if (a->playing) a->anim_t += dt;

    if (in->down & K_START) {
        if (a->stroking) stroke_end(a);
        save_drawing(a, 0);
        a->quit = true;
        return;
    }
    ui_update(a, in);
    render_prepare(a);
}

void app_render_bottom(App *a, uint32_t *out)
{
    if (a->menu) {
        ui_draw(a, out);
    } else {
        if (a->dx0 <= a->dx1) {
            render_flat(a, a->flat, a->dx0, a->dy0, a->dx1, a->dy1);
            a->dx0 = 1; a->dx1 = 0;
        }
        memcpy(out, a->flat, CW * CH * 4);
        if (a->picking) {
            d_rect(out, CW, CH, 0, 0, 60, 14, 0x23212D);
            d_text(out, CW, CH, 4, 4, "PICK", 0xF2A65A);
            d_rect(out, CW, CH, 34, 3, 22, 9, a->color);
        }
        if (a->solo) d_text(out, CW, CH, CW - 6 * 4 - 3, 4, "SOLO", 0xF2A65A);
    }
    if (a->now_ms < a->toast_until && a->toast[0]) {
        int w = d_text_w(a->toast) + 16;
        int x = (CW - w) / 2, y = CH - 26;
        d_rect(out, CW, CH, x, y, w, 20, 0x23212D);
        d_frame(out, CW, CH, x, y, w, 20, 0xF2A65A);
        d_text(out, CW, CH, x + 8, y + 7, a->toast, 0xEDE9F5);
    }
}
