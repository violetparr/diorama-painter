// Diorama Painter - layered 3D painting for Nintendo 3DS
// Platform-neutral core. The 3DS frontend (main_3ds.c) and the PC simulator
// both drive the app through this header.
#ifndef DIORAMA_APP_H
#define DIORAMA_APP_H

#include <stdint.h>
#include <stdbool.h>

#define APP_TITLE   "Diorama Painter"
#define APP_VERSION "1.0.0"

#define CW 320          // canvas width  (matches bottom screen, 1:1 with touch)
#define CH 240          // canvas height
#define TOPW 400        // top screen width
#define TOPH 240
#define WIN_X ((TOPW - CW) / 2)   // canvas window position on top screen

#define MAX_LAYERS 6
#define UNDO_MAX 10
#define SAVE_SLOTS 3

// Pixels: 0xAARRGGBB, premultiplied alpha (layers).
// Output buffers: 0x00RRGGBB.

// ---- input --------------------------------------------------------------
enum {
    K_A = 1 << 0, K_B = 1 << 1, K_X = 1 << 2, K_Y = 1 << 3,
    K_L = 1 << 4, K_R = 1 << 5, K_UP = 1 << 6, K_DOWN = 1 << 7,
    K_LEFT = 1 << 8, K_RIGHT = 1 << 9, K_START = 1 << 10, K_SELECT = 1 << 11,
    K_ZL = 1 << 12, K_ZR = 1 << 13,
};

typedef struct {
    uint32_t down;      // pressed this frame
    uint32_t held;      // currently held
    uint32_t repeat;    // pressed this frame, with auto-repeat
    bool touch;         // stylus on screen
    int tx, ty;         // touch position (bottom screen pixels)
    double time_ms;     // monotonic clock
} Input;

// ---- tools --------------------------------------------------------------
enum { T_PEN, T_AIR, T_WATER, T_BLEND, T_ERASE, T_FILL, T_GRAD, T_COUNT };

typedef struct {
    int size[T_COUNT];      // 1..40
    int opacity[T_COUNT];   // 1..100
    int drag;               // watercolour: how much paint it pulls along (0..100)
    int wet;                // watercolour: how long paint lasts (0..100)
    int flow;               // airbrush: build-up speed (1..100)
    int strength;           // blend: smudge strength (1..100)
    int tolerance;          // fill: colour tolerance (0..100)
} BrushSettings;

// ---- layers ---------------------------------------------------------------
enum { W_NONE, W_SWAY, W_WIBBLE, W_BREEZE, W_BOB, W_COUNT };

typedef struct {
    uint32_t *px;       // CW*CH premultiplied ARGB
    char name[10];
    bool visible;
    int opacity;        // 0..100
    int depth;          // -10..10   (+ = further into the screen)
    int scroll;         // -20..20   (continuous horizontal slide, wraps around)
    int wave;           // W_*
    int wave_amt;       // 0..20 px
    int wave_speed;     // 1..20     (tenths of a cycle per second)
    int wave_size;      // 1..20     (wibble wavelength)
    int ymin, ymax;     // rows that contain paint (ymin > ymax => empty)
} Layer;

typedef struct {
    int layer;
    uint32_t *px;
} UndoEntry;

enum { TAB_BRUSH, TAB_COLOUR, TAB_LAYERS, TAB_MOTION, TAB_FILE, TAB_COUNT };

typedef struct App {
    Layer layers[MAX_LAYERS];
    int cur;                    // current layer index (0 = back)
    uint32_t paper;             // background colour 0x00RRGGBB

    // brush & colour
    int tool;
    BrushSettings bs;
    float hue, sat, val;        // main colour in HSV (0..1)
    uint32_t color;             // main colour 0x00RRGGBB
    uint32_t color2;            // secondary colour (gradient end)

    // stroke state
    bool stroking;
    float lx, ly;               // last dab position
    float spacing_acc;
    float res[4];               // reservoir: watercolour = straight rgb + load; blend = premult argb
    uint8_t *mask;              // per-stroke coverage (pen/eraser)
    uint32_t *base;             // layer snapshot at stroke start
    float gx0, gy0;             // gradient start
    uint32_t rng;

    // undo
    UndoEntry undo[UNDO_MAX]; int nundo;
    UndoEntry redo[UNDO_MAX]; int nredo;
    uint32_t *pool[UNDO_MAX * 2 + 2]; int npool;

    // animation
    bool playing;
    double anim_t;              // seconds of animation time
    double last_ms;
    bool have_last;

    // UI
    bool menu;
    int tab;
    bool solo;
    bool picking;               // Y held: eyedropper
    int active_widget;          // widget id captured by the stylus, -1 none
    bool touch_prev;
    char toast[48];
    double toast_until;
    int confirm_id;             // button waiting for a second tap
    double confirm_until;
    double now_ms;

    // bottom-screen cache
    uint32_t *flat;             // CW*CH composite for bottom screen
    int dx0, dy0, dx1, dy1;     // dirty rect (inclusive), dx0 > dx1 => clean

    // per-frame motion offsets
    int16_t rowofs[MAX_LAYERS][CH];
    int bob[MAX_LAYERS];
    int scrollofs[MAX_LAYERS];

    char base_path[128];        // where saves go
    bool quit;
} App;

// app.c
bool app_init(App *a, const char *base_path);
void app_free(App *a);
void app_update(App *a, const Input *in);
void app_render_top(App *a, uint32_t *out, int eye, float slider); // eye: -1 left, +1 right
void app_render_bottom(App *a, uint32_t *out);
void app_toast(App *a, const char *msg);

// canvas.c
void layer_recalc_bounds(Layer *l);
void canvas_mark_dirty(App *a, int x0, int y0, int x1, int y1);
void stroke_begin(App *a, float x, float y);
void stroke_move(App *a, float x, float y);
void stroke_end(App *a);
uint32_t *undo_push(App *a, int layer);   // snapshot layer before modifying; returns the copy
void undo_do(App *a);
void redo_do(App *a);
void undo_clear(App *a);
void layer_clear(App *a, int li);
uint32_t composite_pixel(App *a, int x, int y);  // flat colour at canvas point (eyedropper)

// render.c
void render_prepare(App *a);
void render_flat(App *a, uint32_t *out, int x0, int y0, int x1, int y1);

// ui.c
void ui_update(App *a, const Input *in);
void ui_draw(App *a, uint32_t *out);
void ui_draw_top_hud(App *a, uint32_t *out);

// draw.c (tiny 2D helpers on 0x00RRGGBB buffers)
void d_rect(uint32_t *buf, int bw, int bh, int x, int y, int w, int h, uint32_t c);
void d_frame(uint32_t *buf, int bw, int bh, int x, int y, int w, int h, uint32_t c);
void d_blend_rect(uint32_t *buf, int bw, int bh, int x, int y, int w, int h, uint32_t c, int alpha);
int  d_text(uint32_t *buf, int bw, int bh, int x, int y, const char *s, uint32_t c);
int  d_text_w(const char *s);
void d_circle(uint32_t *buf, int bw, int bh, int cx, int cy, int r, uint32_t c, bool fill);

// save.c
bool save_drawing(App *a, int slot);   // slot 0 = autosave
bool load_drawing(App *a, int slot);
bool export_bmp(App *a, char *name_out, int name_len);
bool slot_exists(App *a, int slot);

// colour helpers
uint32_t hsv_to_rgb(float h, float s, float v);
void rgb_to_hsv(uint32_t c, float *h, float *s, float *v);

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

// premultiplied "over": result = s + d*(1-as). d is opaque 0x00RRGGBB.
static inline uint32_t px_over(uint32_t d, uint32_t s)
{
    uint32_t a = s >> 24;
    if (a == 255) return s & 0xFFFFFF;
    uint32_t inv = 255 - a;
    uint32_t rb = (d & 0xFF00FF) * inv;
    uint32_t g  = (d & 0x00FF00) * inv;
    rb = ((rb + 0x800080 + ((rb >> 8) & 0xFF00FF)) >> 8) & 0xFF00FF;
    g  = ((g + 0x8000 + ((g >> 8) & 0xFF00)) >> 8) & 0xFF00;
    return (s & 0xFFFFFF) + rb + g;
}

// scale a premultiplied pixel by k/256 (k in 0..256)
static inline uint32_t px_scale(uint32_t s, uint32_t k)
{
    uint32_t rb = (((s & 0xFF00FF) * k) >> 8) & 0xFF00FF;
    uint32_t ag = (((s >> 8) & 0xFF00FF) * k) & 0xFF00FF00;
    return rb | ag;
}

// premultiplied over premultiplied (both may be translucent)
static inline uint32_t px_over_a(uint32_t d, uint32_t s)
{
    uint32_t a = s >> 24;
    if (a == 255) return s;
    if (a == 0) return d;
    uint32_t inv = 255 - a;
    uint32_t rb = (d & 0xFF00FF) * inv;
    uint32_t ag = ((d >> 8) & 0xFF00FF) * inv;
    rb = ((rb + 0x800080 + ((rb >> 8) & 0xFF00FF)) >> 8) & 0xFF00FF;
    ag = (ag + 0x800080 + ((ag >> 8) & 0xFF00FF)) & 0xFF00FF00;
    return s + rb + ag;
}

#endif
