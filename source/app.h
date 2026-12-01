// Diorama Painter - layered 3D painting for Nintendo 3DS
// Platform-neutral core. The 3DS frontend (main_3ds.c) and the PC simulator
// both drive the app through this header.
#ifndef DIORAMA_APP_H
#define DIORAMA_APP_H

#include <stdint.h>
#include <stdbool.h>

#define APP_TITLE   "Diorama Painter"
#define APP_VERSION "1.4.0"

#define CW 320          // canvas width  (matches bottom screen, 1:1 with touch)
#define CH 240          // canvas height
#define TOPW 400        // top screen width
#define TOPH 240
#define WIN_X ((TOPW - CW) / 2)   // canvas window position on top screen

#define MAX_LAYERS 8
#define MAX_EMIT 48       // effect-pen emitters per layer
#define MAX_PARTICLES 700
#define UNDO_MAX 10
#define SAVE_SLOTS 8
#define THW 72            // gallery thumbnail size
#define THH 54

// Pixels: 0xAARRGGBB, premultiplied alpha (layers).
// Output buffers: 0x00RRGGBB.

// ---- input --------------------------------------------------------------
enum {
    K_A = 1 << 0, K_B = 1 << 1, K_X = 1 << 2, K_Y = 1 << 3,
    K_L = 1 << 4, K_R = 1 << 5, K_UP = 1 << 6, K_DOWN = 1 << 7,
    K_LEFT = 1 << 8, K_RIGHT = 1 << 9, K_START = 1 << 10, K_SELECT = 1 << 11,
    K_ZL = 1 << 12, K_ZR = 1 << 13,
    K_CUP = 1 << 14, K_CDOWN = 1 << 15, K_CLEFT = 1 << 16, K_CRIGHT = 1 << 17,   // C-stick (New 3DS)
    K_PLEFT = 1 << 18, K_PRIGHT = 1 << 19, K_PUP = 1 << 20, K_PDOWN = 1 << 21,   // Circle Pad pushed
};

typedef struct {
    uint32_t down;      // pressed this frame
    uint32_t held;      // currently held
    uint32_t repeat;    // pressed this frame, with auto-repeat
    bool touch;         // stylus on screen
    int tx, ty;         // touch position (bottom screen pixels)
    double time_ms;     // monotonic clock
    int cpx, cpy;       // circle pad (-156..156, + = right / up)
    int csx, csy;       // C-stick (New 3DS), same range
} Input;

// ---- tools --------------------------------------------------------------
enum { T_PEN, T_AIR, T_WATER, T_BLEND, T_SMUDGE, T_BLUR, T_ERASE, T_FILL, T_GRAD, T_FX, T_COUNT };

// effect pens (animated particles) and layer filters
enum { FX_BUBBLES, FX_RAIN, FX_PETALS, FX_HEARTS, FX_SNOW, FX_SPARKLE, FX_DROPS, FX_COUNT };
enum { F_SOFTEN, F_GLOW, F_OUTLINE, F_SHADOW, F_HUE, F_LIGHT, F_COLOUR, F_INVERT, F_COUNT };

typedef struct {
    int size[T_COUNT];      // 1..40
    int opacity[T_COUNT];   // 1..100
    int drag;               // watercolour: how much paint it pulls along (0..100)
    int wet;                // watercolour: how long paint lasts (0..100)
    int flow;               // airbrush: build-up speed (1..100)
    int strength;           // smudge: how far paint is dragged (1..100)
    int mix;                // blend: how strongly colours mix (1..100)
    int blur;               // blur: amount (1..100)
    int fx_type;            // effect pen: FX_*
    int fx_amount;          // effect pen: how many particles (1..100)
    int fx_size;            // effect pen: particle size (1..10)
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
    bool clip;          // clipped to the shape of the layer below (moves with it too)
    int blend;          // B_* layer blend mode
    int nemit;
    struct Emitter { int16_t x, y; uint8_t type, size, amount; uint32_t color; } emit[MAX_EMIT];
} Layer;

typedef struct Emitter Emitter;

// layer blend modes
enum { B_NORMAL, B_MULTIPLY, B_SCREEN, B_ADD, B_DARKEN, B_LIGHTEN, B_OVERLAY, B_DIFF, B_COUNT };
extern const char *blend_names[B_COUNT];

typedef struct {
    float x, y, vx, vy, age, life, phase;
    uint32_t color;
    uint8_t type, size, layer, alive;
} Particle;

typedef struct {
    int layer;
    uint32_t *px;
    int nemit;
    Emitter emit[MAX_EMIT];
} UndoEntry;

enum { TAB_PAINT, TAB_LAYERS, TAB_MOTION, TAB_EFFECTS, TAB_GALLERY, TAB_COUNT };

typedef struct App {
    Layer layers[MAX_LAYERS];
    int nlayers;                // layers in use (1..MAX_LAYERS)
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

    // zoom / view (bottom screen shows canvas from (vx,vy) at "zoom" x)
    float zoom, vx, vy;
    float zoom_target;          // zoom glides toward this
    double dt;                  // seconds since last frame
    int zgrab;                  // stylus gesture: 0 none, 2 moving the canvas (hand)
    float zt0x, zt0y, zv0x, zv0y;
    int size0;

    // controls (Colors!-style)
    bool lefty;                 // left-handed: D-pad jobs move to the face buttons, L/R swap
    uint32_t prev_held;
    double menu_press_ms;
    bool menu_by_press;         // menu opened by this L press (closes on release if held)

    // gallery
    int gal_sel;                // selected slot 1..SAVE_SLOTS
    bool thumbs_valid;
    bool thumb_has[SAVE_SLOTS + 1];
    uint32_t thumbs[SAVE_SLOTS + 1][THW * THH];
    bool show_help;

    // Colors!-style visual cues
    double layer_flash_until;   // show layer squares after switching
    double size_flash_until;    // show the brush size preview after D-pad up/down
    bool dark;                  // dark menu theme
    bool blend_pick;            // blend-mode chooser open
    int ldrag;                  // layer being dragged in the layer list (-1 = none)
    int ldrag_from_row;         // row it was picked up from
    double ldrag_t0;            // when the stylus went down on a layer row
    int ldrag_y0;               // where it went down
    double zoom_flash_until;    // show zoom % badge
    int last_tx, last_ty;       // stylus position
    uint32_t pick_prev;         // colour before the picker started
    bool cursor_on;             // brush outline on the top screen
    float cur_cx, cur_cy;

    // bottom-screen cache
    uint32_t *flat;             // CW*CH composite for bottom screen
    int dx0, dy0, dx1, dy1;     // dirty rect (inclusive), dx0 > dx1 => clean

    // filters
    int filter;
    int fstrength[F_COUNT];

    // particles
    Particle parts[MAX_PARTICLES];
    float spawn_acc[MAX_LAYERS][MAX_EMIT];
    float fx_last_x, fx_last_y;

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
int clip_base(App *a, int li);            // layer a clipped layer is drawn inside, or -1
void layer_defaults(Layer *l, const char *name, int depth);
bool layer_add(App *a, bool duplicate);   // new layer above the current one
bool layer_delete(App *a);
void undo_forget(App *a);                 // drop history (after layers are reordered)

// fx.c
void fx_update(App *a, double dt);
void fx_draw_top(App *a, uint32_t *out, int li, int dx, int bob, bool wrap);
void fx_draw_bottom(App *a, uint32_t *out);
void fx_clear_layer(App *a, int li);
void filter_apply(App *a);
extern const char *fx_names[FX_COUNT];
extern const char *filter_names[F_COUNT];

// render.c
void render_prepare(App *a);
void render_flat(App *a, uint32_t *out, int x0, int y0, int x1, int y1);

// ui.c
void ui_update(App *a, const Input *in);
void ui_draw(App *a, uint32_t *out);
void ui_draw_top_hud(App *a, uint32_t *out);
void ui_draw_canvas_overlay(App *a, uint32_t *out);
void d_round(uint32_t *buf, int bw, int bh, int x, int y, int w, int h, int r, uint32_t c, int alpha);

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
bool load_thumb(App *a, int slot, uint32_t *out);
void settings_save(App *a);
void settings_load(App *a);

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

static inline uint32_t div255(uint32_t x) { x += 128; return (x + (x >> 8)) >> 8; }

// blend a premultiplied pixel s onto opaque d with a layer blend mode
static inline uint32_t px_blend(uint32_t d, uint32_t s, int mode)
{
    if (mode == B_NORMAL) return px_over(d, s);
    uint32_t a = s >> 24, out = 0;
    if (!a) return d;
    for (int sh = 0; sh <= 16; sh += 8) {
        int dc = (int)((d >> sh) & 255), sc = (int)((s >> sh) & 255);
        int keep = (int)div255((uint32_t)(dc * (255 - (int)a)));   // the part of d not covered
        int da = (int)div255((uint32_t)(dc * (int)a));
        int r;
        switch (mode) {
        case B_MULTIPLY: r = keep + (int)div255((uint32_t)(dc * sc)); break;
        case B_SCREEN:   r = dc + sc - (int)div255((uint32_t)(dc * sc)); break;
        case B_ADD:      r = dc + sc; break;
        case B_DARKEN:   r = keep + (da < sc ? da : sc); break;
        case B_LIGHTEN:  r = keep + (da > sc ? da : sc); break;
        case B_DIFF:     r = keep + (da > sc ? da - sc : sc - da); break;
        default: {       // overlay
            int cs = sc * 255 / (int)a; if (cs > 255) cs = 255;
            int b = dc < 128 ? 2 * dc * cs / 255 : 255 - 2 * (255 - dc) * (255 - cs) / 255;
            r = keep + (int)div255((uint32_t)(b * (int)a));
        }
        }
        out |= (uint32_t)(r < 0 ? 0 : r > 255 ? 255 : r) << sh;
    }
    return out;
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
