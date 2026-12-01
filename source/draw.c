// Tiny drawing helpers and a built-in 5x7 pixel font.
#include "app.h"
#include <string.h>

void d_rect(uint32_t *buf, int bw, int bh, int x, int y, int w, int h, uint32_t c)
{
    int x0 = clampi(x, 0, bw), x1 = clampi(x + w, 0, bw);
    int y0 = clampi(y, 0, bh), y1 = clampi(y + h, 0, bh);
    for (int j = y0; j < y1; j++) {
        uint32_t *r = buf + j * bw;
        for (int i = x0; i < x1; i++) r[i] = c;
    }
}

void d_frame(uint32_t *buf, int bw, int bh, int x, int y, int w, int h, uint32_t c)
{
    d_rect(buf, bw, bh, x, y, w, 1, c);
    d_rect(buf, bw, bh, x, y + h - 1, w, 1, c);
    d_rect(buf, bw, bh, x, y, 1, h, c);
    d_rect(buf, bw, bh, x + w - 1, y, 1, h, c);
}

void d_blend_rect(uint32_t *buf, int bw, int bh, int x, int y, int w, int h, uint32_t c, int alpha)
{
    uint32_t s = px_scale(0xFF000000u | c, (uint32_t)alpha);
    int x0 = clampi(x, 0, bw), x1 = clampi(x + w, 0, bw);
    int y0 = clampi(y, 0, bh), y1 = clampi(y + h, 0, bh);
    for (int j = y0; j < y1; j++) {
        uint32_t *r = buf + j * bw;
        for (int i = x0; i < x1; i++) r[i] = px_over(r[i], s);
    }
}

void d_round(uint32_t *buf, int bw, int bh, int x, int y, int w, int h, int r, uint32_t c, int alpha)
{
    uint32_t s = px_scale(0xFF000000u | c, (uint32_t)clampi(alpha, 0, 256));
    for (int j = 0; j < h; j++) {
        int py = y + j;
        if (py < 0 || py >= bh) continue;
        int inset = 0;
        int dy = j < r ? r - j : (j >= h - r ? j - (h - r - 1) : 0);
        if (dy > 0) { while (inset < r && (r - inset) * (r - inset) + dy * dy > r * r + r) inset++; }
        uint32_t *row = buf + py * bw;
        for (int i = inset; i < w - inset; i++) {
            int px = x + i;
            if (px < 0 || px >= bw) continue;
            row[px] = alpha >= 256 ? c : px_over(row[px], s);
        }
    }
}

void d_circle(uint32_t *buf, int bw, int bh, int cx, int cy, int r, uint32_t c, bool fill)
{
    if (r < 1) r = 1;
    for (int y = -r - 1; y <= r + 1; y++)
        for (int x = -r - 1; x <= r + 1; x++) {
            int d2 = x * x + y * y;
            bool in = fill ? d2 <= r * r : (d2 <= r * r && d2 > (r - 1) * (r - 1));
            if (!in) continue;
            int px = cx + x, py = cy + y;
            if (px < 0 || py < 0 || px >= bw || py >= bh) continue;
            buf[py * bw + px] = c;
        }
}

// ---- font -------------------------------------------------------------
#include "font_data.h"

static uint8_t font_bits[128][7];
static bool font_ready;

static void font_init(void)
{
    memset(font_bits, 0, sizeof(font_bits));
    for (unsigned i = 0; i < sizeof(font_table) / sizeof(font_table[0]); i++)
        memcpy(font_bits[(int)font_table[i].ch], font_table[i].rows, 7);
    font_ready = true;
}

int d_text_w(const char *s) { int n = (int)strlen(s); return n ? n * 6 - 1 : 0; }

int d_text(uint32_t *buf, int bw, int bh, int x, int y, const char *s, uint32_t c)
{
    if (!font_ready) font_init();
    for (; *s; s++, x += 6) {
        int ch = (unsigned char)*s;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch >= 128) continue;
        for (int r = 0; r < 7; r++) {
            uint8_t b = font_bits[ch][r];
            if (!b) continue;
            int py = y + r;
            if (py < 0 || py >= bh) continue;
            for (int k = 0; k < 5; k++)
                if (b & (1 << (4 - k))) {
                    int px = x + k;
                    if (px >= 0 && px < bw) buf[py * bw + px] = c;
                }
        }
    }
    return x;
}
