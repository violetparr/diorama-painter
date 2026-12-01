// Nintendo 3DS frontend: input, stereoscopic framebuffers, main loop.
#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#include "app.h"

#define SAVE_DIR "sdmc:/3ds/DioramaPainter"

static uint32_t topL[TOPW * TOPH], topR[TOPW * TOPH], bottom[CW * CH];
static App app;

// The 3DS framebuffer is stored rotated: column-major, 240 pixels per column,
// bottom-to-top, 3 bytes per pixel (B, G, R).
static void blit(const uint32_t *src, int w, u8 *fb)
{
    for (int x = 0; x < w; x++) {
        u8 *col = fb + x * 240 * 3;
        const uint32_t *s = src + x;
        for (int y = 0; y < 240; y++) {
            uint32_t c = s[y * w];
            u8 *p = col + (239 - y) * 3;
            p[0] = (u8)c;
            p[1] = (u8)(c >> 8);
            p[2] = (u8)(c >> 16);
        }
    }
}

static uint32_t map_keys(u32 k)
{
    uint32_t r = 0;
    if (k & KEY_A) r |= K_A;
    if (k & KEY_B) r |= K_B;
    if (k & KEY_X) r |= K_X;
    if (k & KEY_Y) r |= K_Y;
    if (k & KEY_L) r |= K_L;
    if (k & KEY_R) r |= K_R;
    if (k & KEY_DUP) r |= K_UP;
    if (k & KEY_DDOWN) r |= K_DOWN;
    if (k & KEY_DLEFT) r |= K_LEFT;
    if (k & KEY_DRIGHT) r |= K_RIGHT;
    if (k & KEY_START) r |= K_START;
    if (k & KEY_SELECT) r |= K_SELECT;
    if (k & KEY_ZL) r |= K_ZL;
    if (k & KEY_ZR) r |= K_ZR;
    if (k & KEY_CSTICK_UP) r |= K_CUP;
    if (k & KEY_CSTICK_DOWN) r |= K_CDOWN;
    if (k & KEY_CSTICK_LEFT) r |= K_CLEFT;
    if (k & KEY_CSTICK_RIGHT) r |= K_CRIGHT;
    if (k & KEY_CPAD_LEFT) r |= K_PLEFT;
    if (k & KEY_CPAD_RIGHT) r |= K_PRIGHT;
    if (k & KEY_CPAD_UP) r |= K_PUP;
    if (k & KEY_CPAD_DOWN) r |= K_PDOWN;
    return r;
}

static void fatal_screen(const char *msg)
{
    consoleInit(GFX_BOTTOM, NULL);
    printf("\n  Diorama Painter\n\n  %s\n\n  Press START to exit.\n", msg);
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    osSetSpeedupEnable(true);           // faster CPU + L2 cache on New 3DS
    gfxInitDefault();
    gfxSet3D(true);
    hidSetRepeatParameters(18, 5);

    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);

    if (!app_init(&app, SAVE_DIR)) {
        fatal_screen("Not enough memory to start.");
        gfxExit();
        return 0;
    }

    while (aptMainLoop()) {
        hidScanInput();
        touchPosition tp;
        hidTouchRead(&tp);
        u32 held = hidKeysHeld();

        Input in;
        in.down = map_keys(hidKeysDown());
        in.held = map_keys(held);
        in.repeat = map_keys(hidKeysDownRepeat());
        in.touch = (held & KEY_TOUCH) != 0;
        in.tx = tp.px;
        in.ty = tp.py;
        in.time_ms = (double)osGetTime();
        circlePosition cp;
        hidCircleRead(&cp);
        in.cpx = cp.dx;
        in.cpy = cp.dy;
        circlePosition cs;
        hidCstickRead(&cs);
        in.csx = cs.dx;
        in.csy = cs.dy;

        app_update(&app, &in);
        if (app.quit) break;

        float slider = osGet3DSliderState();
        app_render_top(&app, topL, -1, slider);
        if (slider > 0.0f) app_render_top(&app, topR, +1, slider);
        app_render_bottom(&app, bottom);

        blit(topL, TOPW, gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL));
        blit(slider > 0.0f ? topR : topL, TOPW, gfxGetFramebuffer(GFX_TOP, GFX_RIGHT, NULL, NULL));
        blit(bottom, CW, gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL));

        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }

    // closed from the HOME Menu instead of START: still keep the drawing
    if (!app.quit) {
        if (app.stroking) stroke_end(&app);
        save_drawing(&app, 0);
    }
    app_free(&app);
    gfxExit();
    return 0;
}
