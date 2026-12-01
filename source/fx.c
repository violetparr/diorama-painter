// Effect pens (animated particles that live on a layer) and layer filters.
#include "app.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

const char *fx_names[FX_COUNT] = {"BUBBLES", "RAIN", "PETALS", "HEARTS", "SNOW", "SPARKLE", "DROPS"};
const char *filter_names[F_COUNT] = {"SOFTEN", "GLOW", "OUTLINE", "SHADOW", "HUE", "LIGHT", "COLOUR", "INVERT"};

#define NPIX (CW * CH)
#define PI_F 3.14159265f

static float frand(App *a)
{
    a->rng = a->rng * 1664525u + 1013904223u;
    return ((a->rng >> 8) & 0xFFFF) / 65535.0f;
}
static float frange(App *a, float lo, float hi) { return lo + (hi - lo) * frand(a); }

// ------------------------------------------------------------ particles: simulation

// particles per second for one emitter at amount 50
static const float spawn_rate[FX_COUNT] = {1.6f, 10.0f, 1.2f, 0.9f, 3.0f, 4.0f, 0.5f};

void fx_clear_layer(App *a, int li)
{
    for (int i = 0; i < MAX_PARTICLES; i++)
        if (a->parts[i].layer == li) a->parts[i].alive = 0;
}

static void spawn(App *a, int li, const Emitter *e)
{
    static int next;
    Particle *p = NULL;
    for (int n = 0; n < MAX_PARTICLES; n++) {
        Particle *q = &a->parts[(next + n) % MAX_PARTICLES];
        if (!q->alive) { p = q; next = (next + n + 1) % MAX_PARTICLES; break; }
    }
    if (!p) return;
    memset(p, 0, sizeof *p);
    p->alive = 1;
    p->layer = (uint8_t)li;
    p->type = e->type;
    p->size = e->size;
    p->color = e->color;
    p->phase = frange(a, 0, 2 * PI_F);
    float x = e->x, y = e->y;
    switch (e->type) {
    case FX_BUBBLES: p->x = x + frange(a, -4, 4); p->y = y; p->vy = -frange(a, 14, 26); p->vx = frange(a, 3, 7); p->life = frange(a, 2.5f, 4.5f); break;
    case FX_RAIN:    p->x = x + frange(a, -30, 30); p->y = y + frange(a, -6, 6); p->vy = frange(a, 140, 200); p->vx = -10; p->life = 1.8f; break;
    case FX_PETALS:  p->x = x + frange(a, -20, 20); p->y = y; p->vy = frange(a, 9, 18); p->vx = frange(a, 6, 14); p->life = frange(a, 5, 8); break;
    case FX_HEARTS:  p->x = x + frange(a, -6, 6); p->y = y; p->vy = -frange(a, 10, 18); p->vx = frange(a, 2, 5); p->life = frange(a, 2.5f, 3.5f); break;
    case FX_SNOW:    p->x = x + frange(a, -40, 40); p->y = y + frange(a, -4, 4); p->vy = frange(a, 10, 24); p->vx = frange(a, 3, 8); p->life = frange(a, 6, 10); break;
    case FX_SPARKLE: p->x = x + frange(a, -14, 14); p->y = y + frange(a, -14, 14); p->life = frange(a, 0.6f, 1.2f); break;
    default:         p->x = x + frange(a, -25, 25); p->y = y + frange(a, -20, 20); p->vy = 0; p->life = frange(a, 6, 10); break;
    }
}

void fx_update(App *a, double dtd)
{
    float dt = (float)dtd;
    if (dt <= 0) return;
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &a->parts[i];
        if (!p->alive) continue;
        p->age += dt;
        if (p->age >= p->life || p->layer >= a->nlayers) { p->alive = 0; continue; }
        float sway = sinf(p->phase + p->age * 2.6f);
        switch (p->type) {
        case FX_BUBBLES: p->y += p->vy * dt; p->x += sway * p->vx * dt; break;
        case FX_RAIN:    p->y += p->vy * dt; p->x += p->vx * dt; break;
        case FX_PETALS:  p->y += p->vy * dt; p->x += sinf(p->phase + p->age * 1.3f) * p->vx * dt + 4 * dt; break;
        case FX_HEARTS:  p->y += p->vy * dt; p->x += sway * p->vx * dt; break;
        case FX_SNOW:    p->y += p->vy * dt; p->x += sinf(p->phase + p->age * 0.9f) * p->vx * dt; break;
        case FX_SPARKLE: break;
        case FX_DROPS:
            // water on glass: sits still, then suddenly slides a little
            if (frand(a) < dt * 0.7f) p->vy = frange(a, 25, 60);
            p->y += p->vy * dt;
            p->vy *= 1.0f - dt * 2.5f;
            break;
        }
        if (p->y > CH + 12 || p->y < -12) p->alive = 0;
    }
    for (int li = 0; li < a->nlayers; li++) {
        Layer *l = &a->layers[li];
        if (!l->visible) continue;
        for (int k = 0; k < l->nemit; k++) {
            Emitter *e = &l->emit[k];
            float *acc = &a->spawn_acc[li][k];
            *acc += spawn_rate[e->type % FX_COUNT] * (e->amount / 50.0f) * dt;
            int guard = 0;
            while (*acc >= 1.0f && guard++ < 8) { spawn(a, li, e); *acc -= 1.0f; }
            if (*acc > 4) *acc = 0;
        }
    }
}

// ------------------------------------------------------------ particles: drawing

typedef struct { uint32_t *buf; int stride, x0, x1, h; } Dst;

static inline void bpx(const Dst *d, int x, int y, uint32_t col, int alpha)
{
    if (alpha <= 0 || x < d->x0 || x >= d->x1 || y < 0 || y >= d->h) return;
    if (alpha > 256) alpha = 256;
    uint32_t *p = d->buf + y * d->stride + x;
    *p = px_over(*p, px_scale(0xFF000000u | col, (uint32_t)alpha));
}

static uint32_t lighten(uint32_t c, int amt)   // amt 0..256 toward white
{
    uint32_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
    r += ((255 - r) * amt) >> 8; g += ((255 - g) * amt) >> 8; b += ((255 - b) * amt) >> 8;
    return (r << 16) | (g << 8) | b;
}

static const uint8_t heart_bits[6] = {0x36, 0x7F, 0x7F, 0x3E, 0x1C, 0x08};   // 7 wide

static void draw_particle(const Dst *d, const Particle *p, float cx, float cy, float scale)
{
    float k = (0.5f + p->size * 0.25f) * scale;
    float fade = fminf(1.0f, p->age * 4.0f) * fminf(1.0f, (p->life - p->age) * 2.0f);
    int A = (int)(256 * fade);
    uint32_t col = p->color;
    switch (p->type) {
    case FX_BUBBLES: {
        float r = 2.5f * k;
        int R = (int)ceilf(r + 1);
        uint32_t rim = lighten(col, 120);
        for (int y = -R; y <= R; y++)
            for (int x = -R; x <= R; x++) {
                float dd = sqrtf((float)(x * x + y * y));
                if (dd > r + 0.6f) continue;
                int al = fabsf(dd - r) < 0.8f ? 200 : 45;
                bpx(d, (int)cx + x, (int)cy + y, rim, al * A >> 8);
            }
        bpx(d, (int)(cx - r * 0.4f), (int)(cy - r * 0.4f), 0xFFFFFF, A);
        break;
    }
    case FX_RAIN: {
        int len = (int)(5 * k) + 2;
        uint32_t c = lighten(col, 60);
        for (int i = 0; i < len; i++)
            bpx(d, (int)(cx + i * 0.12f), (int)cy - i, c, (170 - i * 100 / len) * A >> 8);
        break;
    }
    case FX_PETALS: {
        float th = p->phase + p->age * 2.2f;
        float ca = cosf(th), sa = sinf(th);
        float ra = 2.2f * k, rb = 1.0f * k + 0.3f;
        int R = (int)ceilf(ra + 1);
        for (int y = -R; y <= R; y++)
            for (int x = -R; x <= R; x++) {
                float u = x * ca + y * sa, v = -x * sa + y * ca;
                float q = (u * u) / (ra * ra) + (v * v) / (rb * rb);
                if (q > 1.0f) continue;
                bpx(d, (int)cx + x, (int)cy + y, q < 0.3f ? lighten(col, 70) : col, 230 * A >> 8);
            }
        break;
    }
    case FX_HEARTS: {
        float s = 1.0f * k;
        int w = (int)(7 * s + 0.5f), h = (int)(6 * s + 0.5f);
        if (w < 5) { w = 5; h = 4; }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int bx = x * 7 / w, by = y * 6 / h;
                if (heart_bits[by] & (0x40 >> bx))
                    bpx(d, (int)cx - w / 2 + x, (int)cy - h / 2 + y, col, 240 * A >> 8);
            }
        break;
    }
    case FX_SNOW: {
        float r = 0.9f * k;
        int R = (int)ceilf(r);
        for (int y = -R; y <= R; y++)
            for (int x = -R; x <= R; x++)
                if (x * x + y * y <= r * r + 0.5f) bpx(d, (int)cx + x, (int)cy + y, col, 230 * A >> 8);
        break;
    }
    case FX_SPARKLE: {
        float t = p->age / p->life;
        float tw = sinf(PI_F * t);
        int arm = (int)(3.0f * k * tw + 0.5f);
        uint32_t c = lighten(col, 140);
        bpx(d, (int)cx, (int)cy, 0xFFFFFF, (int)(256 * tw));
        for (int i = 1; i <= arm; i++) {
            int al = (int)(220 * tw) * (arm - i + 1) / (arm + 1);
            bpx(d, (int)cx + i, (int)cy, c, al); bpx(d, (int)cx - i, (int)cy, c, al);
            bpx(d, (int)cx, (int)cy + i, c, al); bpx(d, (int)cx, (int)cy - i, c, al);
        }
        break;
    }
    default: {   // water drop on glass
        float r = 1.6f * k;
        int R = (int)ceilf(r + 1);
        if (p->vy > 5) {
            int trail = (int)(6 * k);
            for (int i = 1; i <= trail; i++) bpx(d, (int)cx, (int)(cy - r) - i, lighten(col, 150), 60 * (trail - i) / trail * A >> 8);
        }
        uint32_t dark = ((col >> 1) & 0x7F7F7F);
        for (int y = -R; y <= R; y++)
            for (int x = -R; x <= R; x++) {
                float dd = sqrtf((float)(x * x) + (float)(y * y) * (y < 0 ? 1.2f : 0.9f));
                if (dd > r + 0.5f) continue;
                bool rim = dd > r - 0.9f;
                bpx(d, (int)cx + x, (int)cy + y, rim ? dark : lighten(col, 90), (rim ? 170 : 90) * A >> 8);
            }
        bpx(d, (int)(cx - r * 0.35f), (int)(cy - r * 0.4f), 0xFFFFFF, A);
        break;
    }
    }
}

void fx_draw_top(App *a, uint32_t *out, int li, int dx, int bob, bool wrap)
{
    Dst d = {out, TOPW, WIN_X, WIN_X + CW, TOPH};
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const Particle *p = &a->parts[i];
        if (!p->alive || p->layer != li) continue;
        int yi = clampi((int)p->y, 0, CH - 1);
        float x = p->x + dx + a->rowofs[li][yi];
        if (wrap) { x = fmodf(x, (float)CW); if (x < 0) x += CW; }
        draw_particle(&d, p, WIN_X + x, p->y + bob, 1.0f);
    }
}

void fx_draw_bottom(App *a, uint32_t *out)
{
    Dst d = {out, CW, 0, CW, CH};
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const Particle *p = &a->parts[i];
        if (!p->alive || p->layer >= a->nlayers) continue;
        if (a->solo && p->layer != a->cur) continue;
        if (!a->layers[p->layer].visible) continue;
        draw_particle(&d, p, (p->x - a->vx) * a->zoom, (p->y - a->vy) * a->zoom, a->zoom);
    }
    // show where this layer's effect emitters are while using the effect pen or eraser
    if (a->tool == T_FX || a->tool == T_ERASE) {
        const Layer *l = &a->layers[a->cur];
        for (int k = 0; k < l->nemit; k++) {
            int sx = (int)((l->emit[k].x + 0.5f - a->vx) * a->zoom), sy = (int)((l->emit[k].y + 0.5f - a->vy) * a->zoom);
            for (int t = 0; t < 16; t += 2) {
                float an = t * PI_F / 8;
                bpx(&d, sx + (int)lroundf(cosf(an) * 4), sy + (int)lroundf(sinf(an) * 4), 0xF2A65A, 200);
            }
        }
    }
}

// ------------------------------------------------------------ filters

// separable box blur of a premultiplied buffer (all four channels)
static void box_blur(const uint32_t *src, uint32_t *dst, uint32_t *tmp, int r)
{
    int n = 2 * r + 1;
    for (int y = 0; y < CH; y++) {
        const uint32_t *row = src + y * CW;
        uint32_t s[4] = {0, 0, 0, 0};
        for (int i = -r; i <= r; i++) {
            uint32_t p = row[clampi(i, 0, CW - 1)];
            for (int c = 0; c < 4; c++) s[c] += (p >> (c * 8)) & 255;
        }
        for (int x = 0; x < CW; x++) {
            uint32_t o = 0;
            for (int c = 0; c < 4; c++) o |= (s[c] / n) << (c * 8);
            tmp[y * CW + x] = o;
            uint32_t pin = row[clampi(x + r + 1, 0, CW - 1)], pout = row[clampi(x - r, 0, CW - 1)];
            for (int c = 0; c < 4; c++) s[c] += ((pin >> (c * 8)) & 255) - ((pout >> (c * 8)) & 255);
        }
    }
    for (int x = 0; x < CW; x++) {
        uint32_t s[4] = {0, 0, 0, 0};
        for (int i = -r; i <= r; i++) {
            uint32_t p = tmp[clampi(i, 0, CH - 1) * CW + x];
            for (int c = 0; c < 4; c++) s[c] += (p >> (c * 8)) & 255;
        }
        for (int y = 0; y < CH; y++) {
            uint32_t o = 0;
            for (int c = 0; c < 4; c++) o |= (s[c] / n) << (c * 8);
            dst[y * CW + x] = o;
            uint32_t pin = tmp[clampi(y + r + 1, 0, CH - 1) * CW + x], pout = tmp[clampi(y - r, 0, CH - 1) * CW + x];
            for (int c = 0; c < 4; c++) s[c] += ((pin >> (c * 8)) & 255) - ((pout >> (c * 8)) & 255);
        }
    }
}

static uint32_t clamp_premul(int al, int r, int g, int b)
{
    al = clampi(al, 0, 255);
    r = clampi(r, 0, al); g = clampi(g, 0, al); b = clampi(b, 0, al);
    return ((uint32_t)al << 24) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

void filter_apply(App *a)
{
    int li = a->cur;
    Layer *l = &a->layers[li];
    int f = a->filter, s = a->fstrength[f];
    uint32_t *px = l->px;
    if (!undo_push(a, li)) { app_toast(a, "Out of memory"); return; }
    uint32_t *t1 = (uint32_t *)malloc(NPIX * 4), *t2 = (uint32_t *)malloc(NPIX * 4);
    if (!t1 || !t2) { free(t1); free(t2); app_toast(a, "Out of memory"); return; }

    switch (f) {
    case F_SOFTEN:
        box_blur(px, px, t1, 1 + s / 25);
        break;
    case F_GLOW: {
        box_blur(px, t2, t1, 2 + s / 12);
        int gain = 128 + s * 2;                         // glow strength
        for (int i = 0; i < NPIX; i++) {
            uint32_t g = t2[i];
            int al = (int)(g >> 24);
            if (!al) continue;
            int r = (g >> 16) & 255, gg = (g >> 8) & 255, b = g & 255;
            r += (al - r) / 2; gg += (al - gg) / 2; b += (al - b) / 2;   // brighter halo
            uint32_t halo = px_scale(clamp_premul(al, r, gg, b), (uint32_t)clampi(gain, 0, 256));
            px[i] = px_over_a(halo, px[i]);              // halo goes behind the painting
        }
        break;
    }
    case F_OUTLINE: {
        int r = 1 + s / 40;
        for (int y = 0; y < CH; y++)
            for (int x = 0; x < CW; x++) {
                int m = 0;
                for (int j = -r; j <= r && m < 255; j++)
                    for (int i = -r; i <= r; i++) {
                        if (abs(i) + abs(j) > r + (r > 1)) continue;
                        int xx = x + i, yy = y + j;
                        if (xx < 0 || yy < 0 || xx >= CW || yy >= CH) continue;
                        int al = (int)(px[yy * CW + xx] >> 24);
                        if (al > m) m = al;
                    }
                t1[y * CW + x] = px_scale(0xFF000000u | a->color, (uint32_t)(m + (m >> 7)));
            }
        for (int i = 0; i < NPIX; i++) px[i] = px_over_a(t1[i], px[i]);
        break;
    }
    case F_SHADOW: {
        int o = 2 + s / 12;
        for (int y = 0; y < CH; y++)
            for (int x = 0; x < CW; x++) {
                int sx = x - o, sy = y - o;
                uint32_t al = (sx >= 0 && sy >= 0) ? (px[sy * CW + sx] >> 24) : 0;
                t1[y * CW + x] = (al * 150 / 255) << 24;   // black, ~60%
            }
        box_blur(t1, t1, t2, 1 + s / 50);
        for (int i = 0; i < NPIX; i++) px[i] = px_over_a(t1[i], px[i]);
        break;
    }
    case F_HUE:
        for (int i = 0; i < NPIX; i++) {
            uint32_t p = px[i];
            int al = (int)(p >> 24);
            if (!al) continue;
            uint32_t straight = ((((p >> 16) & 255) * 255 / al) << 16) | ((((p >> 8) & 255) * 255 / al) << 8) | ((p & 255) * 255 / al);
            float h = 0, sat, v;
            rgb_to_hsv(straight & 0xFFFFFF, &h, &sat, &v);
            uint32_t c = hsv_to_rgb(h + s / 200.0f, sat, v);
            px[i] = px_scale(0xFF000000u | c, (uint32_t)(al + (al >> 7)));
        }
        break;
    case F_LIGHT:
        for (int i = 0; i < NPIX; i++) {
            uint32_t p = px[i];
            int al = (int)(p >> 24);
            if (!al) continue;
            int c[3] = {(int)((p >> 16) & 255), (int)((p >> 8) & 255), (int)(p & 255)};
            for (int k = 0; k < 3; k++)
                c[k] += s > 0 ? (al - c[k]) * s * 6 / 1000 : c[k] * s * 6 / 1000;
            px[i] = clamp_premul(al, c[0], c[1], c[2]);
        }
        break;
    case F_COLOUR:
        for (int i = 0; i < NPIX; i++) {
            uint32_t p = px[i];
            int al = (int)(p >> 24);
            if (!al) continue;
            int c[3] = {(int)((p >> 16) & 255), (int)((p >> 8) & 255), (int)(p & 255)};
            int lum = (c[0] * 77 + c[1] * 150 + c[2] * 29) >> 8;
            for (int k = 0; k < 3; k++) c[k] = lum + (c[k] - lum) * (100 + s) / 100;
            px[i] = clamp_premul(al, c[0], c[1], c[2]);
        }
        break;
    case F_INVERT:
        for (int i = 0; i < NPIX; i++) {
            uint32_t p = px[i];
            int al = (int)(p >> 24);
            if (!al) continue;
            px[i] = clamp_premul(al, al - (int)((p >> 16) & 255), al - (int)((p >> 8) & 255), al - (int)(p & 255));
        }
        break;
    }
    free(t1); free(t2);
    layer_recalc_bounds(l);
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    app_toast(a, "Filter applied (L to undo)");
}
