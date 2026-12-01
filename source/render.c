// Compositing: stereoscopic, animated top screen + flat bottom screen.
#include "app.h"
#include <math.h>
#include <string.h>

#define TWO_PI 6.28318530718f

// Per-frame motion for every layer. Offsets are computed per *source row*, so a
// wave travels with the painting rather than with the screen.
void render_prepare(App *a)
{
    float t = (float)a->anim_t;
    for (int i = 0; i < MAX_LAYERS; i++) {
        Layer *l = &a->layers[i];
        int16_t *ro = a->rowofs[i];
        a->bob[i] = 0;

        // scroll: speed unit = 4 px/s, wraps around the canvas width
        double s = fmod(a->anim_t * l->scroll * 4.0, (double)CW);
        if (s < 0) s += CW;
        a->scrollofs[i] = (int)s;

        float amp = (float)l->wave_amt;
        float ph = TWO_PI * (l->wave_speed * 0.1f) * t + i * 1.7f;
        switch (l->wave) {
        case W_SWAY: {
            int o = (int)lroundf(amp * sinf(ph));
            for (int y = 0; y < CH; y++) ro[y] = (int16_t)o;
            break;
        }
        case W_WIBBLE: {
            float k = TWO_PI / (l->wave_size * 8.0f);
            for (int y = 0; y < CH; y++) ro[y] = (int16_t)lroundf(amp * sinf(ph + y * k));
            break;
        }
        case W_BREEZE: {
            // like grass or trees: the base (bottom of painted area) stays put,
            // the tips sway most, with a little ripple running through
            int top = l->ymin < l->ymax ? l->ymin : 0;
            int bot = l->ymin < l->ymax ? l->ymax : CH - 1;
            float span = (float)(bot - top + 1);
            if (span < 8) span = 8;
            for (int y = 0; y < CH; y++) {
                float h = clampf((bot - y) / span, 0, 1);     // 0 at base, 1 at tips
                float w = sinf(ph - h * 1.2f) + 0.25f * sinf(ph * 2.3f + y * 0.15f);
                ro[y] = (int16_t)lroundf(amp * h * h * w);
            }
            break;
        }
        case W_BOB:
            a->bob[i] = (int)lroundf(amp * 0.5f * sinf(ph));
            memset(ro, 0, sizeof(a->rowofs[i]));
            break;
        default:
            memset(ro, 0, sizeof(a->rowofs[i]));
        }
    }
}

static void fill_row(uint32_t *row, int n, uint32_t c) { for (int i = 0; i < n; i++) row[i] = c; }

// out: TOPW*TOPH, 0x00RRGGBB
void app_render_top(App *a, uint32_t *out, int eye, float slider)
{
    const uint32_t margin = 0x1C1A24;
    for (int y = 0; y < TOPH; y++) {
        uint32_t *row = out + y * TOPW;
        fill_row(row, WIN_X, margin);
        fill_row(row + WIN_X, CW, a->paper);
        fill_row(row + WIN_X + CW, TOPW - WIN_X - CW, margin);
    }

    for (int li = 0; li < a->nlayers; li++) {
        Layer *l = &a->layers[li];
        if (!l->visible || l->opacity <= 0) continue;
        // a clipped layer is drawn inside its base layer and moves with it
        int bi = clip_base(a, li);
        if (bi >= 0 && !a->layers[bi].visible) continue;
        int mi = bi >= 0 ? bi : li;              // layer whose depth/motion we use
        Layer *m = &a->layers[mi];
        uint32_t op = (uint32_t)(l->opacity * 256 / 100);
        int bm = l->blend;
        // stereo: + depth = behind the screen. Left eye image moves left, right eye right.
        int eyeofs = (int)lroundf(m->depth * slider * 0.6f * (float)eye);
        bool wrap = m->scroll != 0;
        int sc = a->scrollofs[mi];
        int bob = a->bob[mi];
        const uint32_t *basepx = bi >= 0 ? a->layers[bi].px : NULL;
        int y0 = l->ymin, y1 = l->ymax;
        if (bi >= 0) { if (y0 < m->ymin) y0 = m->ymin; if (y1 > m->ymax) y1 = m->ymax; }

        for (int y = 0; y < CH && y0 <= y1; y++) {
            int sy = y - bob;
            if (sy < y0 || sy > y1) continue;
            const uint32_t *src = l->px + sy * CW;
            const uint32_t *bsrc = basepx ? basepx + sy * CW : NULL;
            uint32_t *dst = out + y * TOPW + WIN_X;
            int dx = eyeofs + a->rowofs[mi][sy] + sc;   // screen x = source x + dx
            int wx = ((-dx) % CW + CW) % CW;            // wrapping source x (no divide per pixel)
            for (int x = 0; x < CW; x++) {
                int sx;
                if (wrap) { sx = wx; if (++wx == CW) wx = 0; }
                else {
                    // outside the painting, repeat its edge pixels so a shifted back
                    // layer never opens a gap at the window edge
                    sx = x - dx; sx = sx < 0 ? 0 : sx >= CW ? CW - 1 : sx;
                }
                uint32_t s = src[sx];
                if (!(s >> 24)) continue;
                if (bsrc) { uint32_t ba = bsrc[sx] >> 24; if (!ba) continue; s = px_scale(s, ba + (ba >> 7)); }
                if (op < 256) s = px_scale(s, op);
                dst[x] = bm ? px_blend(dst[x], s, bm) : px_over(dst[x], s);
            }
        }
        // animated effect-pen particles live on this layer
        fx_draw_top(a, out, li, eyeofs + sc, bob, wrap);
    }
    ui_draw_top_hud(a, out);
}

// Flat composite (no motion, no 3D) of a canvas rectangle into out (CW*CH)
void render_flat(App *a, uint32_t *out, int x0, int y0, int x1, int y1)
{
    for (int y = y0; y <= y1; y++)
        fill_row(out + y * CW + x0, x1 - x0 + 1, a->paper);
    for (int li = 0; li < a->nlayers; li++) {
        Layer *l = &a->layers[li];
        if (a->solo && li != a->cur) continue;
        if (!l->visible || l->ymin > l->ymax) continue;
        int bi = a->solo ? -1 : clip_base(a, li);
        if (bi >= 0 && !a->layers[bi].visible) continue;
        uint32_t op = (uint32_t)(l->opacity * 256 / 100);
        if (op == 0) op = 40;           // keep hidden-by-opacity layers faintly paintable
        int bm = l->blend;
        // layers above the current one are shown faded so you can see what you paint
        if (li > a->cur) op = op * 3 / 5;
        int ya = y0 > l->ymin ? y0 : l->ymin;
        int yb = y1 < l->ymax ? y1 : l->ymax;
        for (int y = ya; y <= yb; y++) {
            const uint32_t *src = l->px + y * CW;
            const uint32_t *bsrc = bi >= 0 ? a->layers[bi].px + y * CW : NULL;
            uint32_t *dst = out + y * CW;
            for (int x = x0; x <= x1; x++) {
                uint32_t s = src[x];
                if (!(s >> 24)) continue;
                if (bsrc) { uint32_t ba = bsrc[x] >> 24; if (!ba) continue; s = px_scale(s, ba + (ba >> 7)); }
                if (op < 256) s = px_scale(s, op);
                dst[x] = bm ? px_blend(dst[x], s, bm) : px_over(dst[x], s);
            }
        }
    }
}
