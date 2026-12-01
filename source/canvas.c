// Painting: brushes, fill, gradient, undo.
#include "app.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define NPIX (CW * CH)

// ---------------------------------------------------------------- helpers

static uint32_t rnd(App *a)
{
    a->rng = a->rng * 1664525u + 1013904223u;
    return a->rng >> 8;
}
static float rndf(App *a) { return (rnd(a) & 0xFFFF) / 65535.0f; }

static uint32_t pack(float r, float g, float b, float al) // premultiplied floats 0..1
{
    al = clampf(al, 0, 1);
    r = clampf(r, 0, al); g = clampf(g, 0, al); b = clampf(b, 0, al);
    return ((uint32_t)(al * 255 + 0.5f) << 24) | ((uint32_t)(r * 255 + 0.5f) << 16) |
           ((uint32_t)(g * 255 + 0.5f) << 8) | (uint32_t)(b * 255 + 0.5f);
}
static void unpack(uint32_t p, float *r, float *g, float *b, float *al)
{
    *al = (p >> 24) / 255.0f;
    *r = ((p >> 16) & 255) / 255.0f;
    *g = ((p >> 8) & 255) / 255.0f;
    *b = (p & 255) / 255.0f;
}

void canvas_mark_dirty(App *a, int x0, int y0, int x1, int y1)
{
    x0 = clampi(x0, 0, CW - 1); x1 = clampi(x1, 0, CW - 1);
    y0 = clampi(y0, 0, CH - 1); y1 = clampi(y1, 0, CH - 1);
    if (x0 > x1 || y0 > y1) return;
    if (a->dx0 > a->dx1) { a->dx0 = x0; a->dy0 = y0; a->dx1 = x1; a->dy1 = y1; return; }
    if (x0 < a->dx0) a->dx0 = x0;
    if (y0 < a->dy0) a->dy0 = y0;
    if (x1 > a->dx1) a->dx1 = x1;
    if (y1 > a->dy1) a->dy1 = y1;
}

static void touch_rows(Layer *l, int y0, int y1)
{
    y0 = clampi(y0, 0, CH - 1); y1 = clampi(y1, 0, CH - 1);
    if (l->ymin > l->ymax) { l->ymin = y0; l->ymax = y1; return; }
    if (y0 < l->ymin) l->ymin = y0;
    if (y1 > l->ymax) l->ymax = y1;
}

void layer_recalc_bounds(Layer *l)
{
    l->ymin = CH; l->ymax = -1;
    for (int y = 0; y < CH; y++) {
        const uint32_t *row = l->px + y * CW;
        for (int x = 0; x < CW; x++)
            if (row[x] >> 24) { if (l->ymin > y) l->ymin = y; l->ymax = y; break; }
    }
}

int clip_base(App *a, int li)
{
    if (li <= 0 || li >= a->nlayers || !a->layers[li].clip) return -1;
    int b = li - 1;
    while (b >= 0 && a->layers[b].clip) b--;
    return b;
}

uint32_t composite_pixel(App *a, int x, int y)
{
    x = clampi(x, 0, CW - 1); y = clampi(y, 0, CH - 1);
    uint32_t c = a->paper;
    for (int i = 0; i < a->nlayers; i++) {
        Layer *l = &a->layers[i];
        if (!l->visible) continue;
        uint32_t s = l->px[y * CW + x];
        int b = clip_base(a, i);
        if (b >= 0) {
            if (!a->layers[b].visible) continue;
            uint32_t ba = a->layers[b].px[y * CW + x] >> 24;
            s = px_scale(s, ba + (ba >> 7));
        }
        if (l->opacity < 100) s = px_scale(s, l->opacity * 256 / 100);
        if (s >> 24) c = px_blend(c, s, l->blend);
    }
    return c;
}

// ---------------------------------------------------------------- undo

static uint32_t *buf_get(App *a)
{
    if (a->npool > 0) return a->pool[--a->npool];
    return (uint32_t *)malloc(NPIX * 4);
}
static void buf_put(App *a, uint32_t *p)
{
    if (!p) return;
    if (a->npool < (int)(sizeof(a->pool) / sizeof(a->pool[0]))) a->pool[a->npool++] = p;
    else free(p);
}

static void stack_push(App *a, UndoEntry *st, int *n, int layer, uint32_t *px, const Layer *src)
{
    if (*n == UNDO_MAX) {              // drop oldest
        buf_put(a, st[0].px);
        memmove(st, st + 1, sizeof(UndoEntry) * (UNDO_MAX - 1));
        (*n)--;
    }
    st[*n].layer = layer;
    st[*n].px = px;
    st[*n].nemit = src->nemit;
    memcpy(st[*n].emit, src->emit, sizeof(Emitter) * (size_t)src->nemit);
    (*n)++;
}

uint32_t *undo_push(App *a, int li)
{
    uint32_t *copy = buf_get(a);
    if (!copy) return NULL;
    memcpy(copy, a->layers[li].px, NPIX * 4);
    stack_push(a, a->undo, &a->nundo, li, copy, &a->layers[li]);
    while (a->nredo > 0) buf_put(a, a->redo[--a->nredo].px);
    return copy;
}

static void swap_in(App *a, UndoEntry *from, int *nfrom, UndoEntry *to, int *nto)
{
    if (*nfrom == 0) return;
    UndoEntry *e = &from[*nfrom - 1];
    if (e->layer >= a->nlayers) { buf_put(a, e->px); (*nfrom)--; return; }
    Layer *l = &a->layers[e->layer];
    uint32_t *cur = buf_get(a);
    if (!cur) return;
    memcpy(cur, l->px, NPIX * 4);
    memcpy(l->px, e->px, NPIX * 4);
    int li = e->layer;
    int ne = e->nemit;
    Emitter em[MAX_EMIT];
    memcpy(em, e->emit, sizeof(Emitter) * (size_t)ne);
    buf_put(a, e->px);
    (*nfrom)--;
    stack_push(a, to, nto, li, cur, l);       // save the state we're leaving
    l->nemit = ne;
    memcpy(l->emit, em, sizeof(Emitter) * (size_t)ne);
    fx_clear_layer(a, li);
    layer_recalc_bounds(l);
    a->cur = li;
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
}

void undo_do(App *a)
{
    if (a->stroking) return;
    if (!a->nundo) { app_toast(a, "Nothing to undo"); return; }
    swap_in(a, a->undo, &a->nundo, a->redo, &a->nredo);
    app_toast(a, "Undo");
}
void redo_do(App *a)
{
    if (a->stroking) return;
    if (!a->nredo) { app_toast(a, "Nothing to redo"); return; }
    swap_in(a, a->redo, &a->nredo, a->undo, &a->nundo);
    app_toast(a, "Redo");
}
void undo_clear(App *a)
{
    while (a->nundo > 0) buf_put(a, a->undo[--a->nundo].px);
    while (a->nredo > 0) buf_put(a, a->redo[--a->nredo].px);
}

void undo_forget(App *a) { undo_clear(a); }

void layer_clear(App *a, int li)
{
    undo_push(a, li);
    memset(a->layers[li].px, 0, NPIX * 4);
    a->layers[li].nemit = 0;
    fx_clear_layer(a, li);
    a->layers[li].ymin = CH; a->layers[li].ymax = -1;
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
}

// Insert a new layer just above the current one (empty, or a copy of it).
// Layer pixel buffers are swapped, never reallocated.
bool layer_add(App *a, bool duplicate)
{
    if (a->nlayers >= MAX_LAYERS) { app_toast(a, "8 layers is the maximum"); return false; }
    int at = a->cur + 1;
    uint32_t *spare = a->layers[a->nlayers].px;
    for (int i = a->nlayers; i > at; i--) a->layers[i] = a->layers[i - 1];
    Layer *src = &a->layers[a->cur], *l = &a->layers[at];
    if (duplicate) {
        *l = *src;
        l->px = spare;
        memcpy(l->px, src->px, NPIX * 4);
        snprintf(l->name, sizeof l->name, "%.6s+", src->name);
    } else {
        l->px = spare;
        memset(l->px, 0, NPIX * 4);
        char nm[12];
        snprintf(nm, sizeof nm, "LAYER %d", at + 1);
        layer_defaults(l, nm, src->depth - 1 < -10 ? -10 : src->depth - 1);
    }
    a->nlayers++;
    a->cur = at;
    undo_forget(a);
    for (int i = 0; i < MAX_PARTICLES; i++) a->parts[i].alive = 0;
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    return true;
}

bool layer_delete(App *a)
{
    if (a->nlayers <= 1) { app_toast(a, "Can't delete the last layer"); return false; }
    int at = a->cur;
    uint32_t *keep = a->layers[at].px;
    for (int i = at; i < a->nlayers - 1; i++) a->layers[i] = a->layers[i + 1];
    a->nlayers--;
    a->layers[a->nlayers].px = keep;                 // park the buffer in the free slot
    memset(keep, 0, NPIX * 4);
    layer_defaults(&a->layers[a->nlayers], "LAYER", 0);
    if (a->cur >= a->nlayers) a->cur = a->nlayers - 1;
    if (a->cur == 0) a->layers[0].clip = false;
    undo_forget(a);
    for (int i = 0; i < MAX_PARTICLES; i++) a->parts[i].alive = 0;
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    return true;
}

// ---------------------------------------------------------------- effect pens

static void place_emitter(App *a, float x, float y)
{
    Layer *l = &a->layers[a->cur];
    if (x < 0 || y < 0 || x >= CW || y >= CH) return;
    if (l->nemit >= MAX_EMIT) { app_toast(a, "Effect limit for this layer"); return; }
    Emitter *e = &l->emit[l->nemit++];
    e->x = (int16_t)x; e->y = (int16_t)y;
    e->type = (uint8_t)a->bs.fx_type;
    e->size = (uint8_t)a->bs.fx_size;
    e->amount = (uint8_t)a->bs.fx_amount;
    e->color = a->color;
    a->fx_last_x = x; a->fx_last_y = y;
}

static void erase_emitters(App *a, float x, float y, float r)
{
    Layer *l = &a->layers[a->cur];
    int n = 0;
    for (int i = 0; i < l->nemit; i++) {
        float dx = l->emit[i].x - x, dy = l->emit[i].y - y;
        if (dx * dx + dy * dy > (r + 4) * (r + 4)) l->emit[n++] = l->emit[i];
    }
    l->nemit = n;
}

// ---------------------------------------------------------------- dabs

static float main_r(App *a) { return ((a->color >> 16) & 255) / 255.0f; }
static float main_g(App *a) { return ((a->color >> 8) & 255) / 255.0f; }
static float main_b(App *a) { return (a->color & 255) / 255.0f; }

// Pen / eraser: coverage goes into a stroke mask, the result is recomputed from the
// stroke-start snapshot, so overlapping dabs never build up darker blobs.
static void dab_mask(App *a, Layer *l, float cx, float cy, float r)
{
    int x0 = (int)floorf(cx - r - 1), x1 = (int)ceilf(cx + r + 1);
    int y0 = (int)floorf(cy - r - 1), y1 = (int)ceilf(cy + r + 1);
    x0 = clampi(x0, 0, CW - 1); x1 = clampi(x1, 0, CW - 1);
    y0 = clampi(y0, 0, CH - 1); y1 = clampi(y1, 0, CH - 1);
    if (x0 > x1 || y0 > y1) return;

    int op = a->bs.opacity[a->tool];
    bool erase = (a->tool == T_ERASE);
    float rr = r < 0.5f ? 0.5f : r;
    uint32_t col = 0xFF000000u | a->color;   // opaque premultiplied colour

    for (int y = y0; y <= y1; y++) {
        for (int x = x0; x <= x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy);
            float c = rr - d + 0.5f;           // 1px anti-aliased edge
            if (c <= 0) continue;
            if (c > 1) c = 1;
            int i = y * CW + x;
            int m = (int)(c * 255);
            if (m <= a->mask[i]) continue;
            a->mask[i] = (uint8_t)m;
            uint32_t k = (uint32_t)(m * op * 256 / (255 * 100));  // 0..256
            uint32_t b = a->base[i];
            if (erase) {
                l->px[i] = px_scale(b, 256 - k);
            } else {
                l->px[i] = px_over_a(b, px_scale(col, k));
            }
        }
    }
    if (!erase) touch_rows(l, y0, y1);
    canvas_mark_dirty(a, x0, y0, x1, y1);
}

// soft falloff 1 at centre, 0 at radius
static inline float soft(float d, float r)
{
    float t = 1.0f - d / r;
    if (t <= 0) return 0;
    return t * t * (3 - 2 * t);
}

static void dab_air(App *a, Layer *l, float cx, float cy, float r)
{
    int x0 = clampi((int)floorf(cx - r), 0, CW - 1), x1 = clampi((int)ceilf(cx + r), 0, CW - 1);
    int y0 = clampi((int)floorf(cy - r), 0, CH - 1), y1 = clampi((int)ceilf(cy + r), 0, CH - 1);
    float amt = a->bs.opacity[T_AIR] / 100.0f * (a->bs.flow / 100.0f) * 0.4f;
    uint32_t col = 0xFF000000u | a->color;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float f = soft(sqrtf(dx * dx + dy * dy), r);
            if (f <= 0) continue;
            uint32_t k = (uint32_t)(f * amt * 256);
            if (!k) k = 1;
            int i = y * CW + x;
            l->px[i] = px_over_a(l->px[i], px_scale(col, k));
        }
    touch_rows(l, y0, y1);
    canvas_mark_dirty(a, x0, y0, x1, y1);
}

// Watercolour. The brush holds a reservoir of paint (colour + load).
// Drag: each dab the reservoir soaks up colour from the paint beneath it, so the
//       brush pulls existing paint along the stroke and mixes it.
// Wet:  how slowly the reservoir runs dry along a stroke.
// Within one stroke the wash never gets thicker than the opacity setting (like
// a real wash); going over it again with a new stroke glazes it darker.
static inline float paper_grain(int x, int y)   // fixed paper texture, 0..1
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return ((h >> 16) & 255) / 255.0f;
}

static void dab_water(App *a, Layer *l, float cx, float cy, float r)
{
    cx += (rndf(a) - 0.5f) * r * 0.12f;
    cy += (rndf(a) - 0.5f) * r * 0.12f;
    float rj = r * (0.95f + 0.1f * rndf(a));

    int x0 = clampi((int)floorf(cx - rj), 0, CW - 1), x1 = clampi((int)ceilf(cx + rj), 0, CW - 1);
    int y0 = clampi((int)floorf(cy - rj), 0, CH - 1), y1 = clampi((int)ceilf(cy + rj), 0, CH - 1);
    if (x0 > x1 || y0 > y1) return;

    // 1. sample paint under the brush (premultiplied average, weighted by falloff)
    float sr = 0, sg = 0, sb = 0, sa = 0, wsum = 0;
    for (int y = y0; y <= y1; y += 2)
        for (int x = x0; x <= x1; x += 2) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float f = soft(sqrtf(dx * dx + dy * dy), rj);
            if (f <= 0) continue;
            float pr, pg, pb, pa;
            unpack(a->base[y * CW + x], &pr, &pg, &pb, &pa);   // paint from before this stroke
            sr += pr * f; sg += pg * f; sb += pb * f; sa += pa * f; wsum += f;
        }
    float drag = a->bs.drag / 100.0f;
    if (wsum > 0 && sa > 0.0001f) {
        float ca = sa / wsum;                           // average coverage
        float cr = sr / sa, cg = sg / sa, cb = sb / sa; // straight colour
        float k = drag * 0.35f * ca;
        a->res[0] += (cr - a->res[0]) * k;
        a->res[1] += (cg - a->res[1]) * k;
        a->res[2] += (cb - a->res[2]) * k;
        if (ca > a->res[3]) a->res[3] += (ca - a->res[3]) * k;
    }

    // 2. deposit
    float load = a->res[3];
    int cap = a->bs.opacity[T_WATER] * 255 / 100;
    float flow = 0.5f * load;
    if (flow > 0.003f) {
        uint32_t pig = pack(a->res[0], a->res[1], a->res[2], 1.0f);
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
                float t = 1.0f - sqrtf(dx * dx + dy * dy) / rj;
                if (t <= 0) continue;
                float f = clampf(t * 3.0f, 0, 1);          // flat middle, soft rim
                f = f * f * (3 - 2 * f);
                float g = 0.7f + 0.6f * paper_grain(x, y); // pigment settles in the paper grain
                int add = (int)(f * flow * g * cap);
                int i = y * CW + x;
                int m = a->mask[i];
                // a stroke can deposit at most "load x opacity" on any spot
                int lim = (int)(cap * (0.35f + 0.65f * load) * (0.85f + 0.3f * paper_grain(x + 7, y)));
                if (lim > 255) lim = 255;
                if (m + add > lim) add = lim - m;
                if (add <= 0) continue;
                a->mask[i] = (uint8_t)(m + add);
                // mix: blend this stroke's total deposit onto the pre-stroke paint
                uint32_t prev = l->px[i];
                uint32_t k = (uint32_t)add * 256 / (255 - m > 0 ? 255 - m : 1);
                if (k > 256) k = 256;
                l->px[i] = px_over_a(prev, px_scale(pig, k));
            }
        touch_rows(l, y0, y1);
        canvas_mark_dirty(a, x0, y0, x1, y1);
    }

    // 3. the brush slowly dries out
    float wet = a->bs.wet / 100.0f;
    a->res[3] *= 1.0f - (1.0f - wet) * 0.05f - 0.002f;
}

// Smudge: classic premultiplied smudge, like a finger in wet paint (moves colour AND transparency)
static void dab_smudge(App *a, Layer *l, float cx, float cy, float r)
{
    int x0 = clampi((int)floorf(cx - r), 0, CW - 1), x1 = clampi((int)ceilf(cx + r), 0, CW - 1);
    int y0 = clampi((int)floorf(cy - r), 0, CH - 1), y1 = clampi((int)ceilf(cy + r), 0, CH - 1);
    if (x0 > x1 || y0 > y1) return;
    float s = a->bs.strength / 100.0f * a->bs.opacity[T_SMUDGE] / 100.0f;

    // sample under brush
    float sr = 0, sg = 0, sb = 0, sa = 0, wsum = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float f = soft(sqrtf(dx * dx + dy * dy), r);
            if (f <= 0) continue;
            float pr, pg, pb, pa;
            unpack(l->px[y * CW + x], &pr, &pg, &pb, &pa);
            sr += pr * f; sg += pg * f; sb += pb * f; sa += pa * f; wsum += f;
        }
    if (wsum <= 0) return;
    // deposit reservoir
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float f = soft(sqrtf(dx * dx + dy * dy), r);
            if (f <= 0) continue;
            float t = f * s * 0.8f;
            int i = y * CW + x;
            float pr, pg, pb, pa;
            unpack(l->px[i], &pr, &pg, &pb, &pa);
            l->px[i] = pack(pr + (a->res[1] - pr) * t, pg + (a->res[2] - pg) * t,
                            pb + (a->res[3] - pb) * t, pa + (a->res[0] - pa) * t);
        }
    // reservoir picks up what's here
    float keep = 0.55f + 0.4f * s;
    a->res[0] = a->res[0] * keep + (sa / wsum) * (1 - keep);
    a->res[1] = a->res[1] * keep + (sr / wsum) * (1 - keep);
    a->res[2] = a->res[2] * keep + (sg / wsum) * (1 - keep);
    a->res[3] = a->res[3] * keep + (sb / wsum) * (1 - keep);
    touch_rows(l, y0, y1);
    canvas_mark_dirty(a, x0, y0, x1, y1);
}

// Blend: pulls every pixel under the brush toward the brush's average colour,
// so neighbouring colours mix together without being dragged anywhere.
static void dab_mix(App *a, Layer *l, float cx, float cy, float r)
{
    int x0 = clampi((int)floorf(cx - r), 0, CW - 1), x1 = clampi((int)ceilf(cx + r), 0, CW - 1);
    int y0 = clampi((int)floorf(cy - r), 0, CH - 1), y1 = clampi((int)ceilf(cy + r), 0, CH - 1);
    if (x0 > x1 || y0 > y1) return;
    float s = a->bs.mix / 100.0f * a->bs.opacity[T_BLEND] / 100.0f;
    float sr = 0, sg = 0, sb = 0, sa = 0, wsum = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float f = soft(sqrtf(dx * dx + dy * dy), r);
            if (f <= 0) continue;
            float pr, pg, pb, pa;
            unpack(l->px[y * CW + x], &pr, &pg, &pb, &pa);
            sr += pr * f; sg += pg * f; sb += pb * f; sa += pa * f; wsum += f;
        }
    if (wsum <= 0 || sa <= 0.0001f) return;
    sr /= wsum; sg /= wsum; sb /= wsum; sa /= wsum;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float f = soft(sqrtf(dx * dx + dy * dy), r);
            if (f <= 0) continue;
            float t = f * s * 0.35f;
            int i = y * CW + x;
            float pr, pg, pb, pa;
            unpack(l->px[i], &pr, &pg, &pb, &pa);
            l->px[i] = pack(pr + (sr - pr) * t, pg + (sg - pg) * t, pb + (sb - pb) * t, pa + (sa - pa) * t);
        }
    touch_rows(l, y0, y1);
    canvas_mark_dirty(a, x0, y0, x1, y1);
}

// Blur: box blur of the pixels under the brush, faded in with a soft edge.
static uint32_t blur_tmp[64 * 64];

static void dab_blur(App *a, Layer *l, float cx, float cy, float r)
{
    int k = 1 + a->bs.blur / 40;                          // kernel radius 1..3
    int x0 = clampi((int)floorf(cx - r), 0, CW - 1), x1 = clampi((int)ceilf(cx + r), 0, CW - 1);
    int y0 = clampi((int)floorf(cy - r), 0, CH - 1), y1 = clampi((int)ceilf(cy + r), 0, CH - 1);
    if (x0 > x1 || y0 > y1) return;
    // copy the area (plus a border for the kernel) so we read unblurred pixels
    int bx0 = clampi(x0 - k, 0, CW - 1), bx1 = clampi(x1 + k, 0, CW - 1);
    int by0 = clampi(y0 - k, 0, CH - 1), by1 = clampi(y1 + k, 0, CH - 1);
    int bw = bx1 - bx0 + 1, bh = by1 - by0 + 1;
    if (bw > 64 || bh > 64) return;
    for (int y = 0; y < bh; y++)
        memcpy(blur_tmp + y * 64, l->px + (by0 + y) * CW + bx0, bw * 4);
    float s = a->bs.blur / 100.0f * a->bs.opacity[T_BLUR] / 100.0f;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
            float f = soft(sqrtf(dx * dx + dy * dy), r);
            if (f <= 0) continue;
            uint32_t sa = 0, sr = 0, sg = 0, sb = 0, n = 0;
            for (int j = -k; j <= k; j++) {
                int yy = y + j;
                if (yy < by0 || yy > by1) continue;
                const uint32_t *row = blur_tmp + (yy - by0) * 64;
                for (int q = -k; q <= k; q++) {
                    int xx = x + q;
                    if (xx < bx0 || xx > bx1) continue;
                    uint32_t p = row[xx - bx0];
                    sa += p >> 24; sr += (p >> 16) & 255; sg += (p >> 8) & 255; sb += p & 255; n++;
                }
            }
            if (!n) continue;
            uint32_t avg = ((sa / n) << 24) | ((sr / n) << 16) | ((sg / n) << 8) | (sb / n);
            uint32_t t = (uint32_t)(f * s * 256);
            if (t > 256) t = 256;
            int i = y * CW + x;
            uint32_t p = l->px[i];
            // lerp per channel (premultiplied stays valid: both ends are valid)
            uint32_t out = 0;
            for (int sh = 0; sh < 32; sh += 8) {
                int c0 = (p >> sh) & 255, c1 = (avg >> sh) & 255;
                out |= (uint32_t)(c0 + (((c1 - c0) * (int)t) >> 8)) << sh;
            }
            // keep colour <= alpha so later blending can never overflow
            uint32_t al = out >> 24;
            for (int sh = 0; sh < 24; sh += 8)
                if (((out >> sh) & 255) > al) out = (out & ~(255u << sh)) | (al << sh);
            l->px[i] = out;
        }
    touch_rows(l, y0, y1);
    canvas_mark_dirty(a, x0, y0, x1, y1);
}

static void dab_raw(App *a, float x, float y)
{
    Layer *l = &a->layers[a->cur];
    float r = a->bs.size[a->tool] * 0.5f;
    switch (a->tool) {
    case T_PEN: dab_mask(a, l, x, y, r); break;
    case T_ERASE: dab_mask(a, l, x, y, r); erase_emitters(a, x, y, r); break;
    case T_AIR:   dab_air(a, l, x, y, r < 1 ? 1 : r); break;
    case T_WATER: dab_water(a, l, x, y, r < 1 ? 1 : r); break;
    case T_BLEND: dab_mix(a, l, x, y, r < 1 ? 1 : r); break;
    case T_SMUDGE: dab_smudge(a, l, x, y, r < 1 ? 1 : r); break;
    case T_BLUR:  dab_blur(a, l, x, y, r < 1 ? 1 : r); break;
    }
}

// On layers that scroll, painting wraps around the left/right edges, so the
// loop is seamless.
static void dab(App *a, float x, float y)
{
    dab_raw(a, x, y);
    if (a->layers[a->cur].scroll != 0) {
        float r = a->bs.size[a->tool] * 0.5f + 2;
        if (x - r < 0) dab_raw(a, x + CW, y);
        if (x + r >= CW) dab_raw(a, x - CW, y);
    }
}

// ---------------------------------------------------------------- fill & gradient

static bool col_match(uint32_t p, uint32_t ref, int tol)
{
    int d = abs((int)(p >> 24) - (int)(ref >> 24));
    for (int s = 0; s < 24; s += 8) {
        int e = abs((int)((p >> s) & 255) - (int)((ref >> s) & 255));
        if (e > d) d = e;
    }
    return d <= tol;
}

static void flood_fill(App *a, int sx, int sy)
{
    Layer *l = &a->layers[a->cur];
    if (sx < 0 || sy < 0 || sx >= CW || sy >= CH) return;
    uint32_t *base = undo_push(a, a->cur);
    if (!base) return;
    uint32_t ref = base[sy * CW + sx];
    int tol = a->bs.tolerance * 255 / 100;
    uint8_t *m = a->mask;
    memset(m, 0, NPIX);
    int *stack = (int *)malloc(sizeof(int) * NPIX);
    if (!stack) return;
    int sp = 0;
    stack[sp++] = sy * CW + sx;
    m[sy * CW + sx] = 1;
    while (sp > 0) {
        int i = stack[--sp];
        int x = i % CW, y = i / CW;
        const int nb[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (int k = 0; k < 4; k++) {
            int nx = x + nb[k][0], ny = y + nb[k][1];
            if (nx < 0 || ny < 0 || nx >= CW || ny >= CH) continue;
            int j = ny * CW + nx;
            if (m[j]) continue;
            if (!col_match(base[j], ref, tol)) continue;
            m[j] = 1;
            stack[sp++] = j;
        }
    }
    free(stack);
    // grow by one pixel to tuck under anti-aliased line edges
    for (int y = 0; y < CH; y++)
        for (int x = 0; x < CW; x++) {
            int i = y * CW + x;
            if (m[i] != 1) continue;
            if (x > 0 && !m[i - 1]) m[i - 1] = 2;
            if (x < CW - 1 && !m[i + 1]) m[i + 1] = 2;
            if (y > 0 && !m[i - CW]) m[i - CW] = 2;
            if (y < CH - 1 && !m[i + CW]) m[i + CW] = 2;
        }
    uint32_t col = px_scale(0xFF000000u | a->color, a->bs.opacity[T_FILL] * 256 / 100);
    for (int i = 0; i < NPIX; i++)
        if (m[i]) l->px[i] = px_over_a(l->px[i], col);
    layer_recalc_bounds(l);
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
}

static void gradient_draw(App *a, float x1, float y1)
{
    Layer *l = &a->layers[a->cur];
    float dx = x1 - a->gx0, dy = y1 - a->gy0;
    float len2 = dx * dx + dy * dy;
    if (len2 < 1) len2 = 1;
    int op = a->bs.opacity[T_GRAD] * 256 / 100;
    int r0 = (a->color >> 16) & 255, g0 = (a->color >> 8) & 255, b0 = a->color & 255;
    int r1 = (a->color2 >> 16) & 255, g1 = (a->color2 >> 8) & 255, b1 = a->color2 & 255;
    for (int y = 0; y < CH; y++)
        for (int x = 0; x < CW; x++) {
            float t = ((x + 0.5f - a->gx0) * dx + (y + 0.5f - a->gy0) * dy) / len2;
            t = clampf(t, 0, 1);
            // tiny ordered dither so sky gradients don't band
            float dth = (((x ^ y) & 3) - 1.5f) * 0.004f;
            t = clampf(t + dth, 0, 1);
            uint32_t c = 0xFF000000u |
                         ((uint32_t)(r0 + (r1 - r0) * t + 0.5f) << 16) |
                         ((uint32_t)(g0 + (g1 - g0) * t + 0.5f) << 8) |
                         (uint32_t)(b0 + (b1 - b0) * t + 0.5f);
            int i = y * CW + x;
            l->px[i] = px_over_a(a->base[i], px_scale(c, op));
        }
    l->ymin = 0; l->ymax = CH - 1;
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
}

// ---------------------------------------------------------------- strokes

void stroke_begin(App *a, float x, float y)
{
    Layer *l = &a->layers[a->cur];
    if (a->tool == T_FILL) { flood_fill(a, (int)x, (int)y); return; }

    a->base = undo_push(a, a->cur);
    if (!a->base) { app_toast(a, "Out of memory"); return; }
    a->stroking = true;
    a->lx = x; a->ly = y;
    a->spacing_acc = 0;

    if (a->tool == T_GRAD) {
        a->gx0 = x; a->gy0 = y;
        return;
    }
    if (a->tool == T_FX) { place_emitter(a, x, y); return; }
    memset(a->mask, 0, NPIX);

    if (a->tool == T_WATER) {
        a->res[0] = main_r(a); a->res[1] = main_g(a); a->res[2] = main_b(a);
        a->res[3] = 1.0f;
    } else if (a->tool == T_SMUDGE) {
        // load reservoir with what's under the brush right now (premultiplied a,r,g,b)
        int xi = clampi((int)x, 0, CW - 1), yi = clampi((int)y, 0, CH - 1);
        float pr, pg, pb, pa;
        unpack(l->px[yi * CW + xi], &pr, &pg, &pb, &pa);
        a->res[0] = pa; a->res[1] = pr; a->res[2] = pg; a->res[3] = pb;
        return;   // smudge does nothing until it moves
    }
    dab(a, x, y);
}

void stroke_move(App *a, float x, float y)
{
    if (!a->stroking) return;
    if (a->tool == T_GRAD) { gradient_draw(a, x, y); a->lx = x; a->ly = y; return; }
    if (a->tool == T_FX) {
        float ex = x - a->fx_last_x, ey = y - a->fx_last_y;
        float gap = (float)a->bs.size[T_FX];
        if (ex * ex + ey * ey >= gap * gap) place_emitter(a, x, y);
        return;
    }

    float dx = x - a->lx, dy = y - a->ly;
    float dist = sqrtf(dx * dx + dy * dy);
    if (dist < 0.5f) {
        if (a->tool == T_AIR) dab(a, x, y);   // airbrush keeps spraying while held still
        return;
    }
    float size = (float)a->bs.size[a->tool];
    float step = size * (a->tool == T_PEN || a->tool == T_ERASE ? 0.2f : 0.25f);
    if (step < 1.0f) step = 1.0f;
    float t = step - a->spacing_acc;
    while (t <= dist) {
        dab(a, a->lx + dx * (t / dist), a->ly + dy * (t / dist));
        t += step;
    }
    a->spacing_acc = dist - (t - step);
    a->lx = x; a->ly = y;
}

void stroke_end(App *a)
{
    if (!a->stroking) return;
    a->stroking = false;
    a->base = NULL;   // owned by the undo stack
    if (a->tool == T_GRAD || a->tool == T_BLEND || a->tool == T_SMUDGE || a->tool == T_BLUR || a->tool == T_ERASE)
        layer_recalc_bounds(&a->layers[a->cur]);
}
