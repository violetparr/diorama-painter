// Saving / loading drawings (run-length encoded) and BMP export.
#include "app.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define MAGIC 0x524F4944u   // "DIOR"
#define FILE_VERSION 3   // v2: layer count, clipping, effect emitters; v3: blend modes (older files still load)

static void slot_path(App *a, int slot, char *out, size_t n)
{
    if (slot == 0) snprintf(out, n, "%s/autosave.dio", a->base_path);
    else snprintf(out, n, "%s/slot%d.dio", a->base_path, slot);
}

bool slot_exists(App *a, int slot)
{
    char p[192];
    slot_path(a, slot, p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    fclose(f);
    return true;
}

static bool w32(FILE *f, int32_t v) { return fwrite(&v, 4, 1, f) == 1; }
static bool r32(FILE *f, int32_t *v) { return fread(v, 4, 1, f) == 1; }

bool save_drawing(App *a, int slot)
{
    char p[192], tmp[200];
    slot_path(a, slot, p, sizeof p);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = w32(f, (int32_t)MAGIC) && w32(f, FILE_VERSION) && w32(f, (int32_t)a->paper) &&
              w32(f, a->cur) && w32(f, a->nlayers) && w32(f, (int32_t)a->color) && w32(f, (int32_t)a->color2);
    uint8_t *buf = (uint8_t *)malloc(CW * CH * 6 + 16);   // worst case RLE
    if (!buf) ok = false;
    for (int i = 0; ok && i < a->nlayers; i++) {
        Layer *l = &a->layers[i];
        ok = fwrite(l->name, sizeof l->name, 1, f) == 1 &&
             w32(f, l->visible) && w32(f, l->opacity) && w32(f, l->depth) && w32(f, l->scroll) &&
             w32(f, l->wave) && w32(f, l->wave_amt) && w32(f, l->wave_speed) && w32(f, l->wave_size) &&
             w32(f, l->clip) && w32(f, l->nemit) && w32(f, l->blend);
        for (int k = 0; ok && k < l->nemit; k++) {
            const Emitter *e = &l->emit[k];
            ok = w32(f, e->x) && w32(f, e->y) && w32(f, e->type | (e->size << 8) | (e->amount << 16)) &&
                 w32(f, (int32_t)e->color);
        }
        // RLE: (u16 run, u32 pixel)
        size_t n = 0;
        int k = 0;
        while (k < CW * CH) {
            uint32_t v = l->px[k];
            int run = 1;
            while (k + run < CW * CH && run < 65535 && l->px[k + run] == v) run++;
            uint16_t r16 = (uint16_t)run;
            memcpy(buf + n, &r16, 2); memcpy(buf + n + 2, &v, 4);
            n += 6; k += run;
        }
        ok = ok && w32(f, (int32_t)n) && fwrite(buf, 1, n, f) == n;
    }
    free(buf);
    if (fclose(f) != 0) ok = false;
    if (!ok) { remove(tmp); return false; }
    remove(p);
    if (rename(tmp, p) != 0) return false;
    if (slot > 0) {                       // small preview picture for the gallery
        char tp[200];
        snprintf(tp, sizeof tp, "%s/slot%d.thm", a->base_path, slot);
        FILE *t = fopen(tp, "wb");
        if (t) {
            static uint32_t th[THW * THH];
            for (int y = 0; y < THH; y++)
                for (int x = 0; x < THW; x++)
                    th[y * THW + x] = composite_pixel(a, x * CW / THW + 2, y * CH / THH + 2);
            fwrite(th, 4, THW * THH, t);
            fclose(t);
        }
        a->thumbs_valid = false;
    }
    return true;
}

bool load_thumb(App *a, int slot, uint32_t *out)
{
    char tp[200];
    snprintf(tp, sizeof tp, "%s/slot%d.thm", a->base_path, slot);
    FILE *t = fopen(tp, "rb");
    if (!t) return false;
    bool ok = fread(out, 4, THW * THH, t) == THW * THH;
    fclose(t);
    return ok;
}

bool load_drawing(App *a, int slot)
{
    char p[192];
    slot_path(a, slot, p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    int32_t magic, ver, paper, cur, nl, col, col2;
    bool ok = r32(f, &magic) && magic == (int32_t)MAGIC && r32(f, &ver) && ver >= 1 && ver <= 3 &&
              r32(f, &paper) && r32(f, &cur) && r32(f, &nl) && nl >= 1 && nl <= MAX_LAYERS &&
              r32(f, &col) && r32(f, &col2);
    if (!ok) { fclose(f); return false; }

    // decode into temporary layers first so a damaged file can't wreck the current drawing
    Layer tmp[MAX_LAYERS];
    uint32_t *pix = (uint32_t *)malloc((size_t)CW * CH * 4 * MAX_LAYERS);
    uint8_t *buf = (uint8_t *)malloc(CW * CH * 6 + 16);
    if (!pix || !buf) { free(pix); free(buf); fclose(f); return false; }
    for (int i = 0; ok && i < nl; i++) {
        Layer *l = &tmp[i];
        memset(l, 0, sizeof *l);
        int32_t v[11] = {0}, n;
        ok = fread(l->name, sizeof l->name, 1, f) == 1;
        int nv = ver >= 3 ? 11 : ver >= 2 ? 10 : 8;
        for (int k = 0; ok && k < nv; k++) ok = r32(f, &v[k]);
        if (ok && ver >= 2) {
            l->clip = v[8] != 0 && i > 0;
            l->blend = clampi(v[10], 0, B_COUNT - 1);
            l->nemit = clampi(v[9], 0, MAX_EMIT);
            if (v[9] != l->nemit) ok = false;
            for (int k = 0; ok && k < l->nemit; k++) {
                int32_t ex = 0, ey = 0, packed = 0, col = 0;
                ok = r32(f, &ex) && r32(f, &ey) && r32(f, &packed) && r32(f, &col);
                Emitter *e = &l->emit[k];
                e->x = (int16_t)clampi(ex, 0, CW - 1); e->y = (int16_t)clampi(ey, 0, CH - 1);
                e->type = (uint8_t)clampi(packed & 255, 0, FX_COUNT - 1);
                e->size = (uint8_t)clampi((packed >> 8) & 255, 1, 10);
                e->amount = (uint8_t)clampi((packed >> 16) & 255, 1, 100);
                e->color = (uint32_t)col & 0xFFFFFF;
            }
        }
        ok = ok && r32(f, &n) && n > 0 && n <= CW * CH * 6 && fread(buf, 1, (size_t)n, f) == (size_t)n;
        if (!ok) break;
        l->name[sizeof l->name - 1] = 0;
        l->visible = v[0] != 0;
        l->opacity = clampi(v[1], 0, 100);
        l->depth = clampi(v[2], -10, 10);
        l->scroll = clampi(v[3], -20, 20);
        l->wave = clampi(v[4], 0, W_COUNT - 1);
        l->wave_amt = clampi(v[5], 0, 20);
        l->wave_speed = clampi(v[6], 1, 20);
        l->wave_size = clampi(v[7], 1, 20);
        uint32_t *dst = pix + (size_t)i * CW * CH;
        int k = 0;
        for (int32_t o = 0; o + 6 <= n && k < CW * CH; o += 6) {
            uint16_t run; uint32_t px;
            memcpy(&run, buf + o, 2); memcpy(&px, buf + o + 2, 4);
            for (int r = 0; r < run && k < CW * CH; r++) dst[k++] = px;
        }
        ok = (k == CW * CH);
    }
    fclose(f);
    free(buf);
    if (!ok) { free(pix); return false; }

    for (int i = 0; i < MAX_LAYERS; i++) {
        uint32_t *keep = a->layers[i].px;
        if (i < nl) {
            a->layers[i] = tmp[i];
            a->layers[i].px = keep;
            memcpy(keep, pix + (size_t)i * CW * CH, CW * CH * 4);
        } else {
            layer_defaults(&a->layers[i], "LAYER", 0);
            memset(keep, 0, CW * CH * 4);
        }
        layer_recalc_bounds(&a->layers[i]);
    }
    free(pix);
    a->nlayers = nl;
    for (int i = 0; i < MAX_PARTICLES; i++) a->parts[i].alive = 0;
    a->paper = (uint32_t)paper & 0xFFFFFF;
    a->cur = clampi(cur, 0, nl - 1);
    a->color = (uint32_t)col & 0xFFFFFF;
    a->color2 = (uint32_t)col2 & 0xFFFFFF;
    rgb_to_hsv(a->color, &a->hue, &a->sat, &a->val);
    undo_clear(a);
    canvas_mark_dirty(a, 0, 0, CW - 1, CH - 1);
    return true;
}

// Flattened picture (no motion, no 3D) as a 24-bit BMP
bool export_bmp(App *a, char *name_out, int name_len)
{
    char p[192];
    int num = 1;
    for (; num < 1000; num++) {
        snprintf(p, sizeof p, "%s/picture_%03d.bmp", a->base_path, num);
        FILE *t = fopen(p, "rb");
        if (!t) break;
        fclose(t);
    }
    FILE *f = fopen(p, "wb");
    if (!f) return false;
    const int rowbytes = CW * 3;             // 960, already a multiple of 4
    const uint32_t img = rowbytes * CH, size = 54 + img;
    uint8_t h[54] = {'B', 'M'};
    memcpy(h + 2, &size, 4);
    uint32_t off = 54, hs = 40, w = CW, hh = CH, comp = 0, ppm = 2835;
    uint16_t planes = 1, bpp = 24;
    memcpy(h + 10, &off, 4); memcpy(h + 14, &hs, 4); memcpy(h + 18, &w, 4); memcpy(h + 22, &hh, 4);
    memcpy(h + 26, &planes, 2); memcpy(h + 28, &bpp, 2); memcpy(h + 30, &comp, 4); memcpy(h + 34, &img, 4);
    memcpy(h + 38, &ppm, 4); memcpy(h + 42, &ppm, 4);
    bool ok = fwrite(h, 1, 54, f) == 54;
    uint8_t row[CW * 3];
    for (int y = CH - 1; ok && y >= 0; y--) {
        for (int x = 0; x < CW; x++) {
            uint32_t c = composite_pixel(a, x, y);
            row[x * 3] = c & 255; row[x * 3 + 1] = (c >> 8) & 255; row[x * 3 + 2] = (c >> 16) & 255;
        }
        ok = fwrite(row, 1, rowbytes, f) == (size_t)rowbytes;
    }
    if (fclose(f) != 0) ok = false;
    if (ok && name_out) snprintf(name_out, name_len, "picture_%03d.bmp", num);
    return ok;
}

// tiny settings file (handedness)
void settings_save(App *a)
{
    char p[192];
    snprintf(p, sizeof p, "%s/settings.dat", a->base_path);
    FILE *f = fopen(p, "wb");
    if (!f) return;
    uint8_t b[5] = {'D', 'S', 2, a->lefty ? 1 : 0, a->dark ? 1 : 0};
    fwrite(b, 1, 5, f);
    fclose(f);
}

void settings_load(App *a)
{
    char p[192];
    snprintf(p, sizeof p, "%s/settings.dat", a->base_path);
    FILE *f = fopen(p, "rb");
    if (!f) return;
    uint8_t b[5] = {0};
    size_t n = fread(b, 1, 5, f);
    if (n >= 4 && b[0] == 'D' && b[1] == 'S') a->lefty = b[3] != 0;
    if (n >= 5 && b[0] == 'D' && b[1] == 'S') a->dark = b[4] != 0;
    fclose(f);
}
