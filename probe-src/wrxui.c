/*
 * wrxui: the WRX-mode screens, drawn through the GPU (PowerVR EGL/GLES2),
 * the same path the stock UI uses. It never opens /dev/fb*.
 *
 * One screen per run; the shell script (wrx-mode.sh) decides what comes next.
 *
 *   wrxui menu FILE [SELECTED]   2 x 3 tiles per page plus a PREV/HOME/NEXT
 *                                bar (no scrolling). FILE has
 *                                one item per line: "LABEL" or "-LABEL"
 *                                (greyed out, not selectable). Prints the
 *                                chosen item's number (0-based); exit 0.
 *                                BACK: exit 2. HOME: exit 3.
 *   wrxui text FILE              text in pages (PREV/HOME/NEXT bar, no
 *                                scrolling); BACK exits 2, HOME exits 3.
 *   wrxui home FILE [PHONE [SEL]] home screen and main menu: volume, clock,
 *                                phone signal/battery (from PHONE), and the
 *                                VIDEO/GAMES/SYSTEM/CAMERA/EXIT buttons (SEL
 *                                highlighted); exit 0 prints the button's
 *                                number. (FILE, the weather, isn't shown.)
 *   wrxui buttons                button tester: lists presses; tap the
 *                                BACK box (top right) to leave.
 *   wrxui touch                  touch tester: a mark where each touch lands,
 *                                with its coordinates; BACK key leaves.
 *   wrxui video                  VIDEO screen: waits for a USB video device
 *                                (the HDMI adapter), then shows it full
 *                                screen. YUYV frames are uploaded as a
 *                                texture and turned into colour on the GPU.
 *                                BACK key or a tap leaves.
 *   wrxui camera                 fills the screen with the colour-key colour
 *                                0x000800 so the camera's video layer shows
 *                                through (wrx-mode.sh switches the key on with
 *                                bin/wrxkey first), with one white BACK box;
 *                                tap it or press BACK to leave.
 *
 * Theme: WRXUI_THEME=day (white, black text) | night | green.
 *
 * Screenshot: send SIGUSR1 (kill -USR1 PID). The next frame is read back from
 * our own GPU surface (glReadPixels, before the swap) and written as a PPM
 * to WRXUI_SHOT (default /tmp/wrx-shot.ppm), via a .part file renamed when
 * complete. Only our own drawing is captured: the camera's video layer sits
 * under it and shows as the key colour. No /dev/fb* access.
 *
 * Input (mapped on the car, 2026-11-15), all on /dev/input/event0:
 *   next:   103 wheel right, 437 panel next track
 *   prev:   108 wheel left,  436 panel prev track
 *   select: 113 wheel mute/call
 *   home:   102 panel HOME, short press (a hold is wrx-mode.sh's)
 *   The tune knob (392/402/403) does nothing: kept free for volume.
 *   up:     115 wheel volume up    (one row up; text: scroll up)
 *   down:   114 wheel volume down  (one row down; text: scroll down)
 *   back:   43 wheel back (owner corrected the map: 43 is back, 181 is
 *           the "lines" button, unused here)
 * Touch: /dev/input/event3, multi-touch protocol A; positions are taken as
 * screen pixels (confirm with the touch tester).
 * HOME is not handled here: wrx-mode.sh watches it to leave WRX mode.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#include "wrxfont.h"
#include "wrxcapture.h"

/* ---- the few EGL / GLES declarations used (Khronos values) ---- */
typedef void *EGLDisplay, *EGLConfig, *EGLSurface, *EGLContext;
typedef int EGLint;
typedef unsigned int EGLBoolean;
#define EGL_NONE 0x3038
#define EGL_ALPHA_SIZE 0x3021
#define EGL_SURFACE_TYPE 0x3033
#define EGL_WINDOW_BIT 0x0004
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_ES2_BIT 0x0004
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
EGLDisplay eglGetDisplay(void *);
EGLBoolean eglInitialize(EGLDisplay, EGLint *, EGLint *);
EGLBoolean eglChooseConfig(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
EGLBoolean eglGetConfigAttrib(EGLDisplay, EGLConfig, EGLint, EGLint *);
EGLSurface eglCreateWindowSurface(EGLDisplay, EGLConfig, void *, const EGLint *);
EGLContext eglCreateContext(EGLDisplay, EGLConfig, EGLContext, const EGLint *);
EGLBoolean eglMakeCurrent(EGLDisplay, EGLSurface, EGLSurface, EGLContext);
EGLBoolean eglQuerySurface(EGLDisplay, EGLSurface, EGLint, EGLint *);
EGLBoolean eglSwapBuffers(EGLDisplay, EGLSurface);
EGLBoolean eglDestroySurface(EGLDisplay, EGLSurface);
EGLBoolean eglDestroyContext(EGLDisplay, EGLContext);
EGLBoolean eglTerminate(EGLDisplay);
EGLint eglGetError(void);
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_SCISSOR_TEST 0x0C11
void glClearColor(float, float, float, float);
void glClear(unsigned int);
void glEnable(unsigned int);
void glDisable(unsigned int);
void glScissor(int, int, int, int);
void glViewport(int, int, int, int);
void glReadPixels(int, int, int, int, unsigned int, unsigned int, void *);
/* For the VIDEO screen (shader + texture). */
typedef unsigned int GLuint, GLenum;
typedef int GLint, GLsizei;
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE0 0x84C0
#define GL_RGBA 0x1908
#define GL_UNSIGNED_BYTE 0x1401
#define GL_FLOAT 0x1406
#define GL_TRIANGLE_STRIP 0x0005
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_NEAREST 0x2600
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
GLuint glCreateShader(GLenum);
void glShaderSource(GLuint, GLsizei, const char *const *, const GLint *);
void glCompileShader(GLuint);
void glGetShaderiv(GLuint, GLenum, GLint *);
void glGetShaderInfoLog(GLuint, GLsizei, GLsizei *, char *);
GLuint glCreateProgram(void);
void glAttachShader(GLuint, GLuint);
void glBindAttribLocation(GLuint, GLuint, const char *);
void glLinkProgram(GLuint);
void glGetProgramiv(GLuint, GLenum, GLint *);
void glUseProgram(GLuint);
GLint glGetUniformLocation(GLuint, const char *);
void glUniform1i(GLint, GLint);
void glUniform1f(GLint, float);
void glGenTextures(GLsizei, GLuint *);
void glBindTexture(GLenum, GLuint);
void glActiveTexture(GLenum);
void glTexParameteri(GLenum, GLenum, GLint);
void glTexImage2D(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *);
void glTexSubImage2D(GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *);
void glVertexAttribPointer(GLuint, GLint, GLenum, unsigned char, GLsizei, const void *);
void glEnableVertexAttribArray(GLuint);
void glDisableVertexAttribArray(GLuint);
void glDrawArrays(GLenum, GLint, GLsizei);

/* ------------------------------------------------------------------ drawing */
static int width = 800, height = 480;
typedef struct { float r, g, b, a; } colour;
static colour bg, fg, dim;

static void set_theme(void)
{
    const char *t = getenv("WRXUI_THEME");
    if (t && strcmp(t, "night") == 0) {
        bg = (colour){0, 0, 0, 1}; fg = (colour){1, 1, 1, 1}; dim = (colour){0.35f, 0.35f, 0.35f, 1};
    } else if (t && strcmp(t, "green") == 0) {
        bg = (colour){0, 0, 0, 1}; fg = (colour){0, 1, 0, 1}; dim = (colour){0, 0.4f, 0, 1};
    } else {   /* day */
        bg = (colour){1, 1, 1, 1}; fg = (colour){0, 0, 0, 1}; dim = (colour){0.6f, 0.6f, 0.6f, 1};
    }
}

/* Fill a rectangle given from the TOP-left corner (GL counts from the bottom). */
static void fill(int x, int y, int w, int h, colour c)
{
    if (w <= 0 || h <= 0) return;
    glEnable(GL_SCISSOR_TEST);
    glScissor(x, height - y - h, w, h);
    glClearColor(c.r, c.g, c.b, c.a);
    glClear(GL_COLOR_BUFFER_BIT);
}

static void clear_screen(colour c)
{
    glDisable(GL_SCISSOR_TEST);
    glClearColor(c.r, c.g, c.b, c.a);
    glClear(GL_COLOR_BUFFER_BIT);
}

static void frame_box(int x, int y, int w, int h, int t, colour c)
{
    fill(x, y, w, t, c); fill(x, y + h - t, w, t, c);
    fill(x, y, t, h, c); fill(x + w - t, y, t, h, c);
}

/* ---- Text. Two fonts, picked at start-up:
 *  - BLOCK: the built-in 5x7 font (wrxfont.h), each dot a solid square.
 *  - SMOOTH: a TrueType font file named by WRXUI_FONT, drawn with
 *    stb_truetype into a small texture and blended onto the screen.
 * Both take the same "scale": BLOCK capitals are 7*scale pixels tall and
 * SMOOTH capitals are sized to match, so layouts work with either. If the
 * font file is missing or broken, BLOCK is used. */
#define GL_BLEND 0x0BE2
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
void glBlendFunc(GLenum, GLenum);

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third-party/stb/stb_truetype.h"

static int smooth_on;                 /* 1 once the TrueType font is loaded */
static stbtt_fontinfo ttf;
static int ttf_ascent, ttf_descent;   /* font units */
static float ttf_cap;                 /* capital height, font units */
static GLuint text_prog, text_tex;

static const char *text_vs =
    "attribute vec2 pos; attribute vec2 uv; varying vec2 v;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); v = uv; }\n";
static const char *text_fs =
    "precision mediump float; varying vec2 v; uniform sampler2D img;\n"
    "void main() { gl_FragColor = texture2D(img, v); }\n";

static GLuint compile_shader(GLenum type, const char *src)
{
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char msg[512] = "";
        glGetShaderInfoLog(sh, sizeof msg, NULL, msg);
        fprintf(stderr, "wrxui: shader failed: %s\n", msg);
        return 0;
    }
    return sh;
}

/* Loads WRXUI_FONT if set. Called after GL starts. */
static void font_start(void)
{
    const char *path = getenv("WRXUI_FONT");
    if (!path || !*path) return;
    FILE *f = fopen(path, "rb");
    if (!f) { fprintf(stderr, "wrxui: font %s: %s\n", path, strerror(errno)); return; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *data = size > 0 ? malloc(size) : NULL;   /* kept for the life of the process */
    if (!data || fread(data, 1, size, f) != (size_t)size) {
        fprintf(stderr, "wrxui: font %s: read failed\n", path);
        fclose(f);
        free(data);
        return;
    }
    fclose(f);
    if (!stbtt_InitFont(&ttf, data, stbtt_GetFontOffsetForIndex(data, 0))) {
        fprintf(stderr, "wrxui: font %s: not a usable TrueType file\n", path);
        free(data);
        return;
    }
    stbtt_GetFontVMetrics(&ttf, &ttf_ascent, &ttf_descent, NULL);
    int x0, y0, x1, y1;   /* capital height, from the letter H */
    if (stbtt_GetCodepointBox(&ttf, 'H', &x0, &y0, &x1, &y1)) ttf_cap = (float)y1;
    else ttf_cap = ttf_ascent * 0.73f;

    GLuint vs = compile_shader(GL_VERTEX_SHADER, text_vs);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, text_fs);
    if (!vs || !fs) return;
    text_prog = glCreateProgram();
    glAttachShader(text_prog, vs);
    glAttachShader(text_prog, fs);
    glBindAttribLocation(text_prog, 0, "pos");
    glBindAttribLocation(text_prog, 1, "uv");
    glLinkProgram(text_prog);
    GLint ok = 0;
    glGetProgramiv(text_prog, GL_LINK_STATUS, &ok);
    if (!ok) { fprintf(stderr, "wrxui: text shader link failed\n"); return; }
    glGenTextures(1, &text_tex);
    glBindTexture(GL_TEXTURE_2D, text_tex);
    /* NEAREST: texels map 1:1 to screen pixels, so no extra blur. */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    smooth_on = 1;
    fprintf(stderr, "wrxui: smooth font %s\n", path);
}

/* Next character of a UTF-8 string (a byte that isn't valid UTF-8 is
 * taken as Latin-1, so older file names still show). */
static int utf8_next(const char **p)
{
    const unsigned char *s = (const unsigned char *)*p;
    int c = s[0], n = 0;
    if (c >= 0xF0 && c < 0xF8) { c &= 0x07; n = 3; }
    else if (c >= 0xE0 && c < 0xF0) { c &= 0x0F; n = 2; }
    else if (c >= 0xC0 && c < 0xE0) { c &= 0x1F; n = 1; }
    for (int i = 1; i <= n; i++) {
        if ((s[i] & 0xC0) != 0x80) { *p += 1; return s[0]; }
        c = (c << 6) | (s[i] & 0x3F);
    }
    *p += 1 + n;
    return c;
}

static float smooth_scale(int scale) { return 7.0f * scale / ttf_cap; }

/* Width of the text in pixels. */
static int text_width(const char *s, int scale)
{
    if (!smooth_on) {   /* 6 dots per character, counting UTF-8 characters */
        int n = 0;
        while (*s) { utf8_next(&s); n++; }
        return n ? n * 6 * scale - scale : 0;
    }
    float sc = smooth_scale(scale), x = 0;
    int prev = 0;
    while (*s) {
        int c = utf8_next(&s), adv, lsb;
        if (prev) x += sc * stbtt_GetCodepointKernAdvance(&ttf, prev, c);
        stbtt_GetCodepointHMetrics(&ttf, c, &adv, &lsb);
        x += sc * adv;
        prev = c;
    }
    return (int)(x + 0.5f);
}

/* Smooth text: rasterise the whole string into one RGBA image (colour c,
 * alpha = coverage) and draw it as one blended rectangle. (x, y) is the
 * top of the capitals, as with the block font. */
static void text_smooth(const char *s, int x, int y, int scale, colour c)
{
    float sc = smooth_scale(scale);
    int base = (int)(ttf_ascent * sc + 0.5f);               /* baseline row in the image */
    int h = base + (int)(-ttf_descent * sc + 0.5f) + 2;
    int w = text_width(s, scale) + 4 * scale + 4;
    unsigned char *cov = calloc((size_t)w * h, 1);
    if (!cov) return;
    float pen = 1;
    int prev = 0;
    while (*s) {
        int ch = utf8_next(&s), adv, lsb, x0, y0, x1, y1;
        if (prev) pen += sc * stbtt_GetCodepointKernAdvance(&ttf, prev, ch);
        stbtt_GetCodepointHMetrics(&ttf, ch, &adv, &lsb);
        stbtt_GetCodepointBitmapBox(&ttf, ch, sc, sc, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;
        int gx = (int)(pen + 0.5f) + x0, gy = base + y0;
        if (gw > 0 && gh > 0) {
            unsigned char *g = malloc((size_t)gw * gh);
            if (g) {
                stbtt_MakeCodepointBitmap(&ttf, g, gw, gh, gw, sc, sc, ch);
                for (int r = 0; r < gh; r++)
                    for (int col = 0; col < gw; col++) {
                        int X = gx + col, Y = gy + r;
                        if (X < 0 || Y < 0 || X >= w || Y >= h) continue;
                        unsigned char v = g[r * gw + col];
                        if (v > cov[Y * w + X]) cov[Y * w + X] = v;   /* overlaps: keep the stronger */
                    }
                free(g);
            }
        }
        pen += sc * adv;
        prev = ch;
    }
    unsigned char *rgba = malloc((size_t)w * h * 4);
    if (!rgba) { free(cov); return; }
    for (int i = 0; i < w * h; i++) {
        rgba[i * 4 + 0] = (unsigned char)(c.r * 255);
        rgba[i * 4 + 1] = (unsigned char)(c.g * 255);
        rgba[i * 4 + 2] = (unsigned char)(c.b * 255);
        rgba[i * 4 + 3] = cov[i];
    }
    free(cov);

    /* Screen rectangle in GL clip space; image row 0 is the top. The cap
     * top sits 7*scale above the baseline, so it lands on y. */
    int left = x - 1, top = y + 7 * scale - base;
    float X0 = 2.0f * left / width - 1, X1 = 2.0f * (left + w) / width - 1;
    float Y0 = 1 - 2.0f * top / height, Y1 = 1 - 2.0f * (top + h) / height;
    float quad[] = { X0, Y0, 0, 0,   X1, Y0, 1, 0,   X0, Y1, 0, 1,   X1, Y1, 1, 1 };
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(text_prog);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, text_tex);
    glUniform1i(glGetUniformLocation(text_prog, "img"), 0);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glVertexAttribPointer(0, 2, GL_FLOAT, 0, 4 * sizeof(float), quad);
    glVertexAttribPointer(1, 2, GL_FLOAT, 0, 4 * sizeof(float), quad + 2);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    glUseProgram(0);
    glDisable(GL_BLEND);
    free(rgba);
}

static void text(const char *s, int x, int y, int scale, colour c)
{
    if (smooth_on) { text_smooth(s, x, y, scale, c); return; }
    /* glyph_rows() comes from wrxfont.h. Characters are read as UTF-8; the
     * block font has ASCII plus the degree sign, anything else is blank. */
    static const unsigned char degree[7] = {0x0C, 0x12, 0x12, 0x0C, 0x00, 0x00, 0x00};
    for (int i = 0; *s; i++) {
        int ch = utf8_next(&s);
        const unsigned char *rows = ch == 0xB0 ? degree : ch < 128 ? glyph_rows((char)ch) : NULL;
        if (!rows) continue;
        for (int r = 0; r < 7; r++)
            for (int col = 0; col < 5; col++)
                if (rows[r] & (0x10 >> col))
                    fill(x + (i * 6 + col) * scale, y + r * scale, scale, scale, c);
    }
}

static void text_centered(const char *s, int cx, int cy, int scale, colour c)
{
    int w = text_width(s, scale);
    text(s, cx - w / 2, cy - 7 * scale / 2, scale, c);
}

/* ------------------------------------------------------------------ input */
struct input_event_32 { long sec, usec; unsigned short type, code; int value; };
/* REDRAW: not a button; asks the screen to draw again (for a screenshot). */
/* HOMEKEY: panel HOME pressed (holding it is handled by wrx-mode.sh). */
enum { NONE, NEXT, PREV, UP, DOWN, SELECT, BACK, TAP, REDRAW, HOMEKEY };
static int keys_fd = -1, touch_fd = -1;
static int touch_x, touch_y, touch_down;   /* last known touch position */
static int last_key;                         /* code of the last key press */
static int press_count;                      /* key presses so far */
static int vol_held;                         /* wheel volume held: 1 up, -1 down, 0 none */

/* Reads pending input; returns one action (or NONE). A tap is reported when
 * the finger lifts, at the last position seen. */
static int read_input_with_touch(void (*on_touch_frame)(void *), void *context)
{
    struct input_event_32 ev;
    while (keys_fd >= 0 && read(keys_fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
        if (ev.type != 1) continue;
        if (ev.code == 402 || ev.code == 403) {   /* tune knob: kept free for volume */
            if (ev.value == 0) continue;
            last_key = ev.code;
            press_count++;
            return NONE;
        }
        if ((ev.code == 115 || ev.code == 114) && ev.value == 0) vol_held = 0;   /* released */
        if (ev.value != 1) continue;              /* presses only */
        if (ev.code == 115 || ev.code == 114) vol_held = ev.code == 115 ? 1 : -1;
        last_key = ev.code;
        press_count++;
        switch (ev.code) {
            case 103: case 437: return NEXT;
            case 108: case 436: return PREV;
            case 113: return SELECT;
            case 102: return HOMEKEY;
            case 115: return UP;
            case 114: return DOWN;
            case 43:  return BACK;
            default: return NONE;
        }
    }
    static int frame_has_point;
    while (touch_fd >= 0 && read(touch_fd, &ev, sizeof ev) == (ssize_t)sizeof ev) {
        if (ev.type == 3 && ev.code == 0x35) { touch_x = ev.value; frame_has_point = 1; }
        else if (ev.type == 3 && ev.code == 0x36) { touch_y = ev.value; frame_has_point = 1; }
        else if (ev.type == 0 && ev.code == 0) {   /* SYN_REPORT: end of a frame */
            int was_down = touch_down;
            touch_down = frame_has_point;
            frame_has_point = 0;
            if (on_touch_frame) on_touch_frame(context);
            if (was_down && !touch_down) return TAP;
        }
    }
    return NONE;
}

static int read_input(void)
{
    return read_input_with_touch(NULL, NULL);
}

/* ------------------------------------------------------------------ EGL */
static EGLDisplay dpy;
static EGLSurface surface;
static EGLContext context;

static int gl_start(void)
{
    dpy = eglGetDisplay((void *)0);
    EGLint major, minor;
    if (!dpy || !eglInitialize(dpy, &major, &minor)) {
        fprintf(stderr, "wrxui: eglInitialize failed, error 0x%x\n", eglGetError());
        return 10;
    }
    const EGLint attrs[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
                             EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE };
    EGLConfig configs[32];
    EGLint count = 0;
    if (!eglChooseConfig(dpy, attrs, configs, 32, &count) || count < 1) return 11;
    /* Prefer a config with an alpha channel: the camera screen needs it. */
    surface = 0;
    for (int pass = 0; pass < 2 && !surface; pass++) {
        for (int i = 0; i < count && !surface; i++) {
            EGLint alpha = 0;
            eglGetConfigAttrib(dpy, configs[i], EGL_ALPHA_SIZE, &alpha);
            if (pass == 0 && alpha < 8) continue;
            surface = eglCreateWindowSurface(dpy, configs[i], (void *)0, NULL);
            if (surface) {
                const EGLint ctx_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
                context = eglCreateContext(dpy, configs[i], 0, ctx_attrs);
                fprintf(stderr, "wrxui: config %d, alpha %d\n", i, alpha);
            }
        }
    }
    if (!surface || !context || !eglMakeCurrent(dpy, surface, surface, context)) {
        fprintf(stderr, "wrxui: surface/context failed, error 0x%x\n", eglGetError());
        eglTerminate(dpy);
        return 12;
    }
    eglQuerySurface(dpy, surface, EGL_WIDTH, &width);
    eglQuerySurface(dpy, surface, EGL_HEIGHT, &height);
    glViewport(0, 0, width, height);
    return 0;
}

static void gl_stop(void)
{
    eglMakeCurrent(dpy, 0, 0, 0);
    eglDestroyContext(dpy, context);
    eglDestroySurface(dpy, surface);
    eglTerminate(dpy);
}

/* ------------------------------------------------------------ screenshot */
static volatile sig_atomic_t shot_requested;
static void on_shot_signal(int sig) { (void)sig; shot_requested = 1; }

/* Saves the frame just drawn (still in the back buffer) as a PPM. GL rows
 * start at the bottom, so they are written in reverse. */
static void save_shot(void)
{
    const char *path = getenv("WRXUI_SHOT");
    if (!path) path = "/tmp/wrx-shot.ppm";
    char part[256];
    snprintf(part, sizeof part, "%s.part", path);
    unsigned char *rgba = malloc((size_t)width * height * 4);
    unsigned char *row = malloc((size_t)width * 3);
    FILE *f = fopen(part, "wb");
    if (rgba && row && f) {
        glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        fprintf(f, "P6\n%d %d\n255\n", width, height);
        for (int y = height - 1; y >= 0; y--) {
            const unsigned char *src = rgba + (size_t)y * width * 4;
            for (int x = 0; x < width; x++) {
                row[x * 3] = src[x * 4];
                row[x * 3 + 1] = src[x * 4 + 1];
                row[x * 3 + 2] = src[x * 4 + 2];
            }
            fwrite(row, 3, (size_t)width, f);
        }
        fclose(f);
        f = NULL;
        rename(part, path);
        fprintf(stderr, "wrxui: screenshot saved to %s\n", path);
    } else {
        fprintf(stderr, "wrxui: screenshot failed\n");
    }
    if (f) fclose(f);
    free(rgba);
    free(row);
}

static void present(void)
{
    if (shot_requested) { save_shot(); shot_requested = 0; }
    eglSwapBuffers(dpy, surface);
}

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* Waits up to 50 ms for input, then returns the next action (or NONE). */
static int wait_input(void)
{
    struct pollfd p[2] = { { keys_fd, POLLIN, 0 }, { touch_fd, POLLIN, 0 } };
    poll(p, 2, 50);
    int a = read_input();
    if (a == NONE && shot_requested) return REDRAW;
    return a;
}

/* ------------------------------------------------------------------ menu */
#define MAX_ITEMS 64
static char items[MAX_ITEMS][40];
static int enabled[MAX_ITEMS], item_count;

static void load_items(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[64];
    item_count = 0;
    if (!f) return;
    while (item_count < MAX_ITEMS && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (!line[0]) continue;
        enabled[item_count] = line[0] != '-';
        snprintf(items[item_count], sizeof items[0], "%s", line[0] == '-' ? line + 1 : line);
        item_count++;
    }
    fclose(f);
}

#define MARGIN 10
#define GAP 10
/* Layout: up to 6 big tiles (2 x 3) per page, and a bar along the bottom:
 *   < PREV | HOME | NEXT >      (no scrolling anywhere: pages only)
 * Exit codes: 0 = item chosen (its number printed), 2 = BACK, 3 = HOME. */
#define PER_PAGE 6
#define BAR_H 64
#define FOCUS_BAR 100   /* focus values 100..102: PREV, HOME, NEXT */

static int tile_w(void) { return (width - 2 * MARGIN - GAP) / 2; }
static int tile_h(void) { return (height - 2 * MARGIN - BAR_H - 3 * GAP) / 3; }
static void tile_pos(int slot, int *x, int *y)
{
    *x = MARGIN + (slot % 2) * (tile_w() + GAP);
    *y = MARGIN + (slot / 2) * (tile_h() + GAP);
}
static int bar_y(void) { return height - MARGIN - BAR_H; }
static int bar_w(void) { return (width - 2 * MARGIN - 2 * GAP) / 3; }

/* The PREV / HOME / NEXT bar. focus: 0..2 = highlighted button, -1 = none. */
static void draw_bar(int focus, int page, int pages)
{
    static const char *labels[3] = { "< PREV", "HOME", "NEXT >" };
    int live[3] = { page > 0, 1, page < pages - 1 };
    for (int b = 0; b < 3; b++) {
        int x = MARGIN + b * (bar_w() + GAP);
        colour c = live[b] ? fg : dim;
        if (b == focus && live[b]) { fill(x, bar_y(), bar_w(), BAR_H, fg); c = bg; }
        else frame_box(x, bar_y(), bar_w(), BAR_H, 3, c);
        int cy = bar_y() + BAR_H / 2;
        if (b == 1 && pages > 1) {
            char label[24];
            snprintf(label, sizeof label, "PAGE %d/%d", page + 1, pages);
            text_centered(labels[b], x + bar_w() / 2, cy - 10, 4, c);
            text_centered(label, x + bar_w() / 2, cy + 18, 2, c);
        } else {
            text_centered(labels[b], x + bar_w() / 2, cy, 4, c);
        }
    }
}

/* Which bar button a tap landed on (0..2), or -1. */
static int bar_hit(void)
{
    if (touch_y < bar_y() || touch_x < MARGIN) return -1;
    int b = (touch_x - MARGIN) / (bar_w() + GAP);
    return b > 2 ? 2 : b;
}

static int pages_of(int count) { return count ? (count + PER_PAGE - 1) / PER_PAGE : 1; }

static void draw_menu(int page, int focus)
{
    clear_screen(bg);
    for (int slot = 0; slot < PER_PAGE; slot++) {
        int i = page * PER_PAGE + slot;
        if (i >= item_count) break;
        int x, y;
        tile_pos(slot, &x, &y);
        colour c = enabled[i] ? fg : dim;
        if (slot == focus) { fill(x, y, tile_w(), tile_h(), fg); c = bg; }
        else frame_box(x, y, tile_w(), tile_h(), 4, c);
        int scale = 5;   /* largest that fits the tile */
        while (scale > 1 && text_width(items[i], scale) > tile_w() - 30) scale--;
        text_centered(items[i], x + tile_w() / 2, y + tile_h() / 2, scale, c);
    }
    draw_bar(focus >= FOCUS_BAR ? focus - FOCUS_BAR : -1, page, pages_of(item_count));
}

/* First (dir 1) or last (dir -1) selectable slot on a page, or -1. */
static int edge_slot(int page, int dir)
{
    int n = item_count - page * PER_PAGE;
    if (n > PER_PAGE) n = PER_PAGE;
    for (int k = 0; k < n; k++) {
        int slot = dir > 0 ? k : n - 1 - k;
        if (enabled[page * PER_PAGE + slot]) return slot;
    }
    return -1;
}

static int run_menu(const char *path, int selected)
{
    load_items(path);
    if (item_count == 0) return 2;
    int pages = pages_of(item_count);
    if (selected < 0 || selected >= item_count) selected = 0;
    int page = selected / PER_PAGE, focus = selected % PER_PAGE;
    if (!enabled[selected]) focus = edge_slot(page, 1);
    if (focus < 0) focus = FOCUS_BAR + 1;
    int dirty = 1;
    for (;;) {
        if (dirty) { draw_menu(page, focus); present(); dirty = 0; }
        int a = wait_input(), button = -1;
        int n = item_count - page * PER_PAGE;
        if (n > PER_PAGE) n = PER_PAGE;
        if (a == REDRAW) dirty = 1;
        else if (a == BACK) return 2;
        else if (a == HOMEKEY) return 3;
        else if (a == NEXT || a == PREV) {
            int dir = a == NEXT ? 1 : -1;
            if (focus >= FOCUS_BAR) {               /* move along the live bar buttons */
                for (int k = 0; k < 3; k++) {
                    int b = (focus - FOCUS_BAR + dir + 3) % 3;
                    focus = FOCUS_BAR + b;
                    if (b == 1 || (b == 0 && page > 0) || (b == 2 && page < pages - 1)) break;
                }
            } else {                                /* tiles; past the end flips the page */
                int slot = focus;
                do { slot += dir; } while (slot >= 0 && slot < n && !enabled[page * PER_PAGE + slot]);
                if (slot >= 0 && slot < n) focus = slot;
                else {
                    page = (page + dir + pages) % pages;
                    focus = edge_slot(page, dir);
                    if (focus < 0) focus = FOCUS_BAR + 1;
                }
            }
            dirty = 1;
        }
        else if (a == DOWN) {                        /* one row down; below the last row: HOME */
            if (focus < FOCUS_BAR) {
                int t = focus + 2;
                while (t < n && !enabled[page * PER_PAGE + t]) t += 2;
                focus = t < n ? t : FOCUS_BAR + 1;
                dirty = 1;
            }
        }
        else if (a == UP) {
            if (focus >= FOCUS_BAR) { focus = edge_slot(page, -1); if (focus < 0) focus = FOCUS_BAR + 1; }
            else {
                int t = focus - 2;
                while (t >= 0 && !enabled[page * PER_PAGE + t]) t -= 2;
                if (t >= 0) focus = t;
            }
            dirty = 1;
        }
        else if (a == SELECT) {
            if (focus < FOCUS_BAR) { printf("%d\n", page * PER_PAGE + focus); return 0; }
            button = focus - FOCUS_BAR;
        }
        else if (a == TAP) {
            button = bar_hit();
            if (button < 0) {
                for (int slot = 0; slot < n; slot++) {
                    int x, y;
                    tile_pos(slot, &x, &y);
                    if (touch_x >= x && touch_x < x + tile_w() && touch_y >= y && touch_y < y + tile_h()
                        && enabled[page * PER_PAGE + slot]) { printf("%d\n", page * PER_PAGE + slot); return 0; }
                }
            }
        }
        if (button == 1) return 3;
        if (button == 0 && page > 0) { page--; focus = FOCUS_BAR; if (page == 0) focus = FOCUS_BAR + 1; dirty = 1; }
        if (button == 2 && page < pages - 1) { page++; focus = FOCUS_BAR + 2; if (page == pages - 1) focus = FOCUS_BAR + 1; dirty = 1; }
    }
}

/* ------------------------------------------------------------------ text page */
#define TEXT_SCALE 3
static char text_lines[2000][48];
static int text_count;

static void load_text(const char *path)
{
    int per_line = (width - 2 * MARGIN) / (6 * TEXT_SCALE);
    if (per_line > 47) per_line = 47;
    FILE *f = fopen(path, "r");
    char line[512];
    text_count = 0;
    if (!f) { snprintf(text_lines[0], 48, "(NOTHING TO SHOW)"); text_count = 1; return; }
    while (text_count < 2000 && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        int len = (int)strlen(line), at = 0;
        do {   /* wrap long lines */
            snprintf(text_lines[text_count++], 48, "%.*s", per_line, line + at);
            at += per_line;
        } while (at < len && text_count < 2000);
    }
    fclose(f);
}

static int run_text(const char *path)
{
    load_text(path);
    int rows = (bar_y() - GAP - MARGIN) / (9 * TEXT_SCALE);
    if (rows < 1) rows = 1;
    int pages = (text_count + rows - 1) / rows;
    if (pages < 1) pages = 1;
    int page = 0, dirty = 1;
    for (;;) {
        if (dirty) {
            clear_screen(bg);
            for (int r = 0; r < rows && page * rows + r < text_count; r++)
                text(text_lines[page * rows + r], MARGIN, MARGIN + r * 9 * TEXT_SCALE, TEXT_SCALE, fg);
            draw_bar(-1, page, pages);
            present();
            dirty = 0;
        }
        int a = wait_input(), button = -1;
        if (a == REDRAW) dirty = 1;
        else if (a == BACK || a == SELECT) return 2;
        else if (a == HOMEKEY) return 3;
        else if (a == NEXT || a == DOWN) button = 2;
        else if (a == PREV || a == UP) button = 0;
        else if (a == TAP) button = bar_hit();
        if (button == 1) return 3;
        if (button == 0 && page > 0) { page--; dirty = 1; }
        if (button == 2 && page < pages - 1) { page++; dirty = 1; }
    }
}

/* ------------------------------------------------------------------ home */
/* ------------------------------------------------------------------ music */
/* Copies s into out (size n), shortened with "..." so it fits max_w pixels.
 * Cuts only between UTF-8 characters. */
static void fit_text(const char *s, int scale, int max_w, char *out, size_t n)
{
    snprintf(out, n, "%s", s);
    if (text_width(out, scale) <= max_w) return;
    size_t len = strlen(out);
    while (len > 0) {
        do { len--; } while (len > 0 && ((unsigned char)out[len] & 0xC0) == 0x80);
        char trial[512];
        snprintf(trial, sizeof trial, "%.*s...", (int)len, out);
        if (text_width(trial, scale) <= max_w || len == 0) { snprintf(out, n, "%s", trial); return; }
    }
}

/* ---- list: one long name per row (the music browser).
 *   wrxui list FILE [SEL]
 * FILE: one entry per line; a line starting with "/" is a folder (drawn
 * with a folder mark). Pages of LIST_ROWS rows over the usual bar.
 * Wheel: left/right (NEXT/PREV) move between rows, page to page; OK picks.
 * Exit codes as menu: 0 = chosen (its number printed), 2 = BACK, 3 = HOME. */
#define LIST_ROWS 5
#define LIST_MAX 2000
#define LIST_SCALE 3
static char (*list_items)[256];
static int list_count;

static int list_row_h(void) { return (height - 2 * MARGIN - BAR_H - LIST_ROWS * GAP) / LIST_ROWS; }
static int list_row_y(int row) { return MARGIN + row * (list_row_h() + GAP); }

static void draw_list(int page, int focus)
{
    clear_screen(bg);
    for (int row = 0; row < LIST_ROWS; row++) {
        int i = page * LIST_ROWS + row;
        if (i >= list_count) break;
        int x = MARGIN, y = list_row_y(row), w = width - 2 * MARGIN, h = list_row_h();
        colour c = fg;
        if (row == focus) { fill(x, y, w, h, fg); c = bg; }
        else frame_box(x, y, w, h, 3, fg);
        const char *name = list_items[i];
        int folder = name[0] == '/', tx = x + 16;
        if (folder) {                       /* folder mark: a small tabbed outline */
            name++;
            int fy = y + h / 2 - 11;
            frame_box(tx, fy + 4, 30, 20, 3, c);
            fill(tx, fy, 13, 6, c);
            tx += 44;
        }
        char shown[256];
        fit_text(name, LIST_SCALE, x + w - 16 - tx, shown, sizeof shown);
        text(shown, tx, y + h / 2 - 7 * LIST_SCALE / 2, LIST_SCALE, c);
    }
    int pages = list_count ? (list_count + LIST_ROWS - 1) / LIST_ROWS : 1;
    draw_bar(focus >= FOCUS_BAR ? focus - FOCUS_BAR : -1, page, pages);
}

static int run_list(const char *path, int selected)
{
    list_items = calloc(LIST_MAX, sizeof *list_items);
    if (!list_items) return 2;
    FILE *f = fopen(path, "r");
    char line[512];
    while (f && list_count < LIST_MAX && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (line[0]) snprintf(list_items[list_count++], 256, "%s", line);
    }
    if (f) fclose(f);
    if (list_count == 0) snprintf(list_items[list_count++], 256, "(EMPTY)");
    int pages = (list_count + LIST_ROWS - 1) / LIST_ROWS;
    if (selected < 0 || selected >= list_count) selected = 0;
    int page = selected / LIST_ROWS, focus = selected % LIST_ROWS, dirty = 1;
    for (;;) {
        int n = list_count - page * LIST_ROWS;
        if (n > LIST_ROWS) n = LIST_ROWS;
        if (dirty) { draw_list(page, focus); present(); dirty = 0; }
        int a = wait_input(), button = -1;
        if (a == REDRAW) dirty = 1;
        else if (a == BACK) return 2;
        else if (a == HOMEKEY) return 3;
        else if (a == NEXT || a == PREV) {
            int dir = a == NEXT ? 1 : -1;
            if (focus >= FOCUS_BAR) {           /* along the live bar buttons */
                for (int k = 0; k < 3; k++) {
                    int b = (focus - FOCUS_BAR + dir + 3) % 3;
                    focus = FOCUS_BAR + b;
                    if (b == 1 || (b == 0 && page > 0) || (b == 2 && page < pages - 1)) break;
                }
            } else if (focus + dir >= 0 && focus + dir < n) {
                focus += dir;
            } else {                            /* past the end of the page: flip */
                page = (page + dir + pages) % pages;
                int m = list_count - page * LIST_ROWS;
                if (m > LIST_ROWS) m = LIST_ROWS;
                focus = dir > 0 ? 0 : m - 1;
            }
            dirty = 1;
        }
        else if (a == DOWN) { focus = focus < FOCUS_BAR && focus + 1 < n ? focus + 1 : FOCUS_BAR + 1; dirty = 1; }
        else if (a == UP) { focus = focus >= FOCUS_BAR ? n - 1 : (focus > 0 ? focus - 1 : 0); dirty = 1; }
        else if (a == SELECT) {
            if (focus < FOCUS_BAR) { printf("%d\n", page * LIST_ROWS + focus); return 0; }
            button = focus - FOCUS_BAR;
        }
        else if (a == TAP) {
            button = bar_hit();
            if (button < 0)
                for (int row = 0; row < n; row++)
                    if (touch_y >= list_row_y(row) && touch_y < list_row_y(row) + list_row_h()) {
                        printf("%d\n", page * LIST_ROWS + row);
                        return 0;
                    }
        }
        if (button == 1) return 3;
        if (button == 0 && page > 0) { page--; focus = page == 0 ? FOCUS_BAR + 1 : FOCUS_BAR; dirty = 1; }
        if (button == 2 && page < pages - 1) { page++; focus = page == pages - 1 ? FOCUS_BAR + 1 : FOCUS_BAR + 2; dirty = 1; }
    }
}

/* Wheel volume (home and Now Playing): the car stops reacting to the wheel
 * volume buttons once the stock UI is gone, so WRX mode passes them on.
 * WRXUI_VOLUME_CMD is a script taking "up" or "down"; it runs in the
 * background so the screen never waits on D-Bus. */
static void volume_step(int up)
{
    const char *cmd = getenv("WRXUI_VOLUME_CMD");
    if (!cmd || !*cmd) return;
    char line[300];
    snprintf(line, sizeof line, "sh %s %s >/dev/null 2>&1 &", cmd, up ? "up" : "down");
    if (system(line) != 0) { /* nothing more to do */ }
}

/* Holding wheel volume repeats the step: after 0.4 s, every 0.2 s. Capped
 * at 5 s (about 23 steps), so a lost release event can't run the volume
 * away. Called from the screens' loops after each wait_input(). */
static void volume_repeat(int action)
{
    static double held_since, last_step;
    if (action == UP || action == DOWN) { held_since = last_step = now(); return; }
    if (!vol_held) return;
    double t = now();
    if (t - held_since < 0.4 || t - held_since > 5.0 || t - last_step < 0.2) return;
    last_step = t;
    volume_step(vol_held > 0);
}

/* ---- music status, as written by wrxmusic (STATE, TITLE, POS, LEN, TRACK). */
struct music { char state[16], title[256]; int pos, len, track, tracks, shuffle; };

static int read_music(const char *path, struct music *m)
{
    memset(m, 0, sizeof *m);
    FILE *f = path ? fopen(path, "r") : NULL;
    if (!f) return 0;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        if (strncmp(line, "STATE ", 6) == 0) snprintf(m->state, sizeof m->state, "%s", line + 6);
        else if (strncmp(line, "TITLE ", 6) == 0) snprintf(m->title, sizeof m->title, "%s", line + 6);
        else if (sscanf(line, "POS %d", &m->pos) == 1) continue;
        else if (sscanf(line, "LEN %d", &m->len) == 1) continue;
        else if (sscanf(line, "TRACK %d %d", &m->track, &m->tracks) == 2) continue;
        else sscanf(line, "SHUFFLE %d", &m->shuffle);
    }
    fclose(f);
    return strcmp(m->state, "PLAYING") == 0 || strcmp(m->state, "PAUSED") == 0;
}

/* Sends one command line to the player. Non-blocking: if the player isn't
 * running, the command is dropped. */
static void music_command(const char *fifo, const char *cmd)
{
    int fd = open(fifo, O_WRONLY | O_NONBLOCK);
    if (fd < 0) return;
    char line[64];
    int n = snprintf(line, sizeof line, "%s\n", cmd);
    if (write(fd, line, n) < 0) { /* player gone: nothing to do */ }
    close(fd);
}

/* ---- now playing:  wrxui nowplaying STATUS_FILE CMD_FIFO
 * Big title, time, track number, SHUFFLE toggle, progress, and three
 * control buttons:
 *   |< PREV   PLAY / PAUSE   NEXT >|
 * with the bar: < BACK | HOME | STOP. Wheel left/right = previous/next
 * track, OK = play/pause. Exit 2 = BACK (or STOP), 3 = HOME. */
#define NP_BTN_Y 250
#define NP_BTN_H 100
#define NP_SHUF_W 190
#define NP_SHUF_H 46
#define NP_SHUF_X (width - MARGIN - 20 - NP_SHUF_W)
#define NP_SHUF_Y 122

static void fmt_time(int s, char *out, size_t n) { snprintf(out, n, "%d:%02d", s / 60, s % 60); }

static void draw_nowplaying(const struct music *m, int playing)
{
    clear_screen(bg);
    int w = width - 2 * MARGIN;
    if (!playing) {
        text_centered("NOTHING PLAYING", width / 2, 80, 5, dim);
    } else {
        /* Title: up to two lines at scale 4, split at a space. */
        char first[256], rest[256], shown[256];
        snprintf(first, sizeof first, "%s", m->title);
        rest[0] = '\0';
        if (text_width(first, 4) > w) {
            /* longest prefix ending at a space that fits */
            int cut = -1;
            for (int i = 0; first[i]; i++)
                if (first[i] == ' ') {
                    char trial[256];
                    snprintf(trial, sizeof trial, "%.*s", i, first);
                    if (text_width(trial, 4) <= w) cut = i; else break;
                }
            if (cut > 0) { snprintf(rest, sizeof rest, "%s", first + cut + 1); first[cut] = '\0'; }
        }
        fit_text(first, 4, w, shown, sizeof shown);
        text_centered(shown, width / 2, 50, 4, fg);
        if (rest[0]) { fit_text(rest, 4, w, shown, sizeof shown); text_centered(shown, width / 2, 95, 4, fg); }

        char info[64], a[16], b[16];
        fmt_time(m->pos, a, sizeof a);
        fmt_time(m->len, b, sizeof b);
        snprintf(info, sizeof info, "%s / %s   TRACK %d OF %d%s", a, b, m->track, m->tracks,
                 strcmp(m->state, "PAUSED") == 0 ? "   PAUSED" : "");
        text(info, MARGIN + 20, 145 - 7, 2, dim);
        /* SHUFFLE toggle, right of the info line: filled when on. */
        if (m->shuffle) fill(NP_SHUF_X, NP_SHUF_Y, NP_SHUF_W, NP_SHUF_H, fg);
        else frame_box(NP_SHUF_X, NP_SHUF_Y, NP_SHUF_W, NP_SHUF_H, 3, fg);
        text_centered("SHUFFLE", NP_SHUF_X + NP_SHUF_W / 2, NP_SHUF_Y + NP_SHUF_H / 2, 3, m->shuffle ? bg : fg);
        int px = MARGIN + 20, pw = w - 40, py = 185;   /* progress bar */
        frame_box(px, py, pw, 22, 3, fg);
        if (m->len > 0) fill(px + 5, py + 5, (pw - 10) * (m->pos > m->len ? m->len : m->pos) / m->len, 12, fg);
    }
    static const char *labels[3] = { "|< PREV", "PLAY/PAUSE", "NEXT >|" };
    for (int b = 0; b < 3; b++) {
        int x = MARGIN + b * (bar_w() + GAP);
        colour c = playing ? fg : dim;
        frame_box(x, NP_BTN_Y, bar_w(), NP_BTN_H, 4, c);
        const char *label = labels[b];
        if (b == 1 && playing) label = strcmp(m->state, "PAUSED") == 0 ? "PLAY" : "PAUSE";
        text_centered(label, x + bar_w() / 2, NP_BTN_Y + NP_BTN_H / 2, 4, c);
    }
    static const char *bar[3] = { "< BACK", "HOME", "STOP" };
    for (int b = 0; b < 3; b++) {
        int x = MARGIN + b * (bar_w() + GAP);
        colour c = (b == 2 && !playing) ? dim : fg;
        frame_box(x, bar_y(), bar_w(), BAR_H, 3, c);
        text_centered(bar[b], x + bar_w() / 2, bar_y() + BAR_H / 2, 4, c);
    }
}

static int run_nowplaying(const char *status, const char *fifo)
{
    struct music m, shown_m;
    int playing = read_music(status, &m), dirty = 1;
    memset(&shown_m, 0, sizeof shown_m);
    double next_check = 0;
    for (;;) {
        if (now() >= next_check) {
            next_check = now() + 0.5;
            playing = read_music(status, &m);
            if (memcmp(&m, &shown_m, sizeof m) != 0) { shown_m = m; dirty = 1; }
        }
        if (dirty) { draw_nowplaying(&m, playing); present(); dirty = 0; }
        int a = wait_input();
        volume_repeat(a);
        const char *cmd = NULL;
        if (a == REDRAW) dirty = 1;
        else if (a == BACK) return 2;
        else if (a == HOMEKEY) return 3;
        else if (a == NEXT) cmd = "next";
        else if (a == PREV) cmd = "prev";
        else if (a == SELECT) cmd = "toggle";
        else if (a == UP || a == DOWN) volume_step(a == UP);
        else if (a == TAP) {
            int b = touch_x < MARGIN ? 0 : (touch_x - MARGIN) / (bar_w() + GAP);
            if (b > 2) b = 2;
            if (touch_y >= bar_y()) {
                if (b == 0) return 2;
                if (b == 1) return 3;
                music_command(fifo, "stop");
                return 2;
            }
            if (playing && touch_x >= NP_SHUF_X && touch_y >= NP_SHUF_Y - 10 && touch_y < NP_SHUF_Y + NP_SHUF_H + 10)
                cmd = "shuffle toggle";
            if (touch_y >= NP_BTN_Y && touch_y < NP_BTN_Y + NP_BTN_H)
                cmd = b == 0 ? "prev" : b == 1 ? "toggle" : "next";
        }
        if (cmd) { music_command(fifo, cmd); next_check = now() + 0.15; }   /* show the change soon */
    }
}

/* Home screen: clock and date (centred), and one big MENU button. FILE (the
 * weather) is still read for redraws but no longer shown.
 * The weather comes from FILE, written by wrx-mode.sh, up to 4 lines:
 *   temperature, conditions, place, status ("UPDATED 14:00" / "NO INTERNET").
 * WRXUI_TZ_OFFSET: minutes from UTC for the clock (default: UTC).
 * WRXUI_CLOCK_24H=1: 24-hour clock (default: 12-hour with AM/PM).
 * Redraws when the minute or the file's contents change (compared by
 * content: stat() isn't available in this minimal glibc 2.11 link).
 * Exit 0 = MENU chosen. */
static void read_lines(const char *path, char lines[4][48], int *count)
{
    memset(lines, 0, 4 * 48);   /* stable contents for comparison */
    *count = 0;
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[256];
    while (*count < 4 && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = '\0';
        snprintf(lines[(*count)++], 48, "%s", line);
    }
    fclose(f);
}

/* Phone status corner (top right), from PHONE_FILE lines written by
 * wrx-mode.sh: "SIGNAL v max", "SERVICE v", "BATTERY v max". Missing lines
 * draw nothing (status unknown until the first update). */
static void draw_phone(const char *phone_path)
{
    char lines[4][48];
    int n, sig = -1, sig_max = 5, svc = -1, bat = -1, bat_max = 5;
    read_lines(phone_path, lines, &n);
    for (int i = 0; i < n; i++) {
        if (sscanf(lines[i], "SIGNAL %d %d", &sig, &sig_max) >= 1) continue;
        if (sscanf(lines[i], "SERVICE %d", &svc) == 1) continue;
        sscanf(lines[i], "BATTERY %d %d", &bat, &bat_max);
    }
    int x = width - MARGIN - 150, y = MARGIN + 8;
    if (svc == 0) {
        text("NO SERVICE", x - 40, y + 6, 2, dim);
    } else if (sig >= 0) {
        for (int b = 0; b < 5; b++) {            /* 5 bars, rising */
            int bh = 6 + b * 6, bx = x + b * 12;
            colour c = (sig_max > 0 && b < (sig * 5 + sig_max - 1) / sig_max) ? fg : dim;
            fill(bx, y + 30 - bh, 8, bh, c);
        }
    }
    if (bat >= 0 && bat_max > 0) {               /* battery outline with a level */
        int bx = x + 80, w = 50, h = 26;
        frame_box(bx, y + 4, w, h, 3, fg);
        fill(bx + w, y + 11, 5, 12, fg);           /* terminal nub */
        int level = (w - 8) * (bat > bat_max ? bat_max : bat) / bat_max;
        if (level > 0) fill(bx + 4, y + 8, level, h - 8, fg);
    }
}

/* The home screen is also the main menu (since 2026-11-26): a row of
 * buttons along the bottom. Exit code 0 prints the chosen button's number
 * (0..HOME_BUTTONS-1), like "menu". The wheel's left/right move the
 * highlight, OK opens it; a tap opens the button tapped. */
static const char *home_buttons[] = { "VIDEO", "GAMES", "SYSTEM", "CAMERA", "EXIT" };
#define HOME_BUTTONS 5
#define HOME_BUTTON_H 110
static int home_sel = 0;   /* highlighted button (VIDEO first) */

static int home_button_w(void) { return (width - 2 * MARGIN - (HOME_BUTTONS - 1) * GAP) / HOME_BUTTONS; }
static int home_buttons_y(void) { return height - MARGIN - HOME_BUTTON_H; }

static void draw_home_buttons(void)
{
    int scale = 4;   /* one size for all labels: the largest where every one fits */
    for (int i = 0; i < HOME_BUTTONS; i++)
        while (scale > 1 && text_width(home_buttons[i], scale) > home_button_w() - 8) scale--;
    for (int i = 0; i < HOME_BUTTONS; i++) {
        int x = MARGIN + i * (home_button_w() + GAP), y = home_buttons_y();
        colour c = fg;
        if (i == home_sel) { fill(x, y, home_button_w(), HOME_BUTTON_H, fg); c = bg; }
        else frame_box(x, y, home_button_w(), HOME_BUTTON_H, 4, fg);
        text_centered(home_buttons[i], x + home_button_w() / 2, y + HOME_BUTTON_H / 2, scale, c);
    }
}

/* Which home button a tap landed on, or -1. */
static int home_button_hit(void)
{
    if (touch_y < home_buttons_y() || touch_x < MARGIN) return -1;
    int i = (touch_x - MARGIN) / (home_button_w() + GAP);
    return i >= HOME_BUTTONS ? HOME_BUTTONS - 1 : i;
}

static const char *home_music;   /* music status file, or NULL */

static void draw_home(const char *path, const char *phone_path)
{
    static const char *days[7] = { "SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT" };
    static const char *months[12] = { "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                       "JUL", "AUG", "SEP", "OCT", "NOV", "DEC" };
    const char *tz = getenv("WRXUI_TZ_OFFSET");
    /* WRXUI_CLOCK_FIX: seconds to add before the first internet time sync
     * of this boot (the head unit's own clock runs from a wrong base date;
     * wrx-mode.sh remembers the difference from earlier syncs). */
    const char *fix = getenv("WRXUI_CLOCK_FIX");
    if (access("/tmp/wrx-time-synced", F_OK) == 0) fix = NULL;   /* synced while showing */
    time_t t = time(NULL) + (tz ? atoi(tz) : 0) * 60 + (fix ? atol(fix) : 0);
    struct tm tm;
    gmtime_r(&t, &tm);
    /* 12-hour (default, "2:21" + PM) or 24-hour ("14:21"): WRXUI_CLOCK_24H=1. */
    const char *c24 = getenv("WRXUI_CLOCK_24H");
    int h24 = c24 && strcmp(c24, "1") == 0;
    char clock_s[8], date_s[24];
    if (h24) snprintf(clock_s, sizeof clock_s, "%02d:%02d", tm.tm_hour, tm.tm_min);
    else snprintf(clock_s, sizeof clock_s, "%02d:%02d", tm.tm_hour % 12 ? tm.tm_hour % 12 : 12, tm.tm_min);   /* "02:03": always the same width */
    snprintf(date_s, sizeof date_s, "%s %d %s", days[tm.tm_wday], tm.tm_mday, months[tm.tm_mon]);

    (void)path;   /* weather file: no longer drawn */
    clear_screen(bg);
    int cx = width / 2;   /* clock and date centred (no weather since 2026-11-26) */
    /* Time, then to its right AM/PM (top, 12-hour only) and the seconds
     * (bottom, smaller), centred as a group. */
    {
        char secs_s[4];
        snprintf(secs_s, sizeof secs_s, "%02d", tm.tm_sec);
        const char *ampm = h24 ? "" : tm.tm_hour < 12 ? "AM" : "PM";
        int clock_w = text_width(clock_s, 12);
        int side_w = text_width("88", 4);
        if (text_width(ampm, 3) > side_w) side_w = text_width(ampm, 3);
        int left = cx - (clock_w + 8 + side_w) / 2;
        int top = 150 - 7 * 12 / 2, bottom = top + 7 * 12;
        text(clock_s, left, top, 12, fg);
        if (!h24) text(ampm, left + clock_w + 8, 112, 3, fg);
        text(secs_s, left + clock_w + 8, bottom - 7 * 4, 4, fg);
    }
    text_centered(date_s, cx, 250, 4, fg);

    int by = home_buttons_y();
    draw_home_buttons();
    if (phone_path) draw_phone(phone_path);
    char vol[4][48];   /* car volume, top left: "VOLUME n" from WRXUI_VOLUME */
    int vol_n, level;
    read_lines(getenv("WRXUI_VOLUME") ? getenv("WRXUI_VOLUME") : "", vol, &vol_n);
    if (vol_n > 0 && sscanf(vol[0], "VOLUME %d", &level) == 1) {
        char label[16];
        snprintf(label, sizeof label, "VOL %d", level);
        text(label, MARGIN + 8, MARGIN + 14, 3, fg);
    }
    struct music m;   /* now playing, just above the buttons (not used since MUSIC went) */
    if (read_music(home_music, &m)) {
        char line[300], shown[300];
        snprintf(line, sizeof line, "%s %s", strcmp(m.state, "PAUSED") == 0 ? "PAUSED:" : "PLAYING:", m.title);
        fit_text(line, 3, width - 2 * MARGIN, shown, sizeof shown);
        text_centered(shown, width / 2, by - 30, 3, fg);
    }
}

static int run_home(const char *path, const char *phone_path)
{
    int dirty = 1;
    long last_sec = -1;
    char last[11][48], cur[11][48];
    int last_n = -1, cur_n, phone_n = 0;
    double next_check = 0;
    for (;;) {
        if (now() >= next_check) {
            next_check = now() + 1;
            memset(cur, 0, sizeof cur);
            read_lines(path, cur, &cur_n);
            if (phone_path) read_lines(phone_path, cur + 4, &phone_n);
            cur_n += 10 * phone_n;
            char vol[4][48];
            int vol_n;
            if (getenv("WRXUI_VOLUME")) { read_lines(getenv("WRXUI_VOLUME"), vol, &vol_n); memcpy(cur[10], vol[0], 48); }
            struct music m;   /* title or state change redraws; position doesn't show */
            if (read_music(home_music, &m)) {
                snprintf(cur[8], 48, "%s", m.state);
                snprintf(cur[9], 48, "%.47s", m.title);
            }
            if (cur_n != last_n || memcmp(cur, last, sizeof cur) != 0) {
                memcpy(last, cur, sizeof cur);
                last_n = cur_n;
                dirty = 1;
            }
        }
        long sec = (long)time(NULL);   /* the clock shows seconds */
        if (sec != last_sec) { last_sec = sec; dirty = 1; }
        if (dirty) { draw_home(path, phone_path); present(); dirty = 0; }
        int a = wait_input();
        if (a == REDRAW) dirty = 1;
        /* Steering wheel: left/right move the highlight along the buttons,
         * OK (also the mute button) opens it, volume up/down change the
         * car volume. */
        else if (a == SELECT) { printf("%d\n", home_sel); return 0; }
        else if (a == NEXT || a == PREV) {
            home_sel = (home_sel + (a == NEXT ? 1 : HOME_BUTTONS - 1)) % HOME_BUTTONS;
            dirty = 1;
        }
        else if (a == UP || a == DOWN) volume_step(a == UP);
        volume_repeat(a);
        if (a == TAP) {
            int hit = home_button_hit();
            if (hit >= 0) { home_sel = hit; printf("%d\n", hit); return 0; }
        }
    }
}

/* ------------------------------------------------------------------ testers */
#define BACK_W 160
#define BACK_H 70
static int in_back_box(void)
{
    return touch_x >= width - BACK_W - MARGIN && touch_y < MARGIN + BACK_H;
}
static void draw_back_box(colour box, colour label)
{
    fill(width - BACK_W - MARGIN, MARGIN, BACK_W, BACK_H, box);
    text_centered("BACK", width - BACK_W / 2 - MARGIN, MARGIN + BACK_H / 2, 4, label);
}

/* Button names, mapped by the owner on the car. */
static const char *key_label(int code)
{
    switch (code) {
        case 116: return "POWER";            case 102: return "HOME";
        case 416: return "APPS";             case 392: return "TUNE KNOB PRESS";
        case 402: return "TUNE KNOB RIGHT";  case 403: return "TUNE KNOB LEFT";
        case 436: return "PREV TRACK";       case 437: return "NEXT TRACK";
        case 108: return "WHEEL LEFT";       case 103: return "WHEEL RIGHT";
        case 115: return "WHEEL VOLUME UP";  case 114: return "WHEEL VOLUME DOWN";
        case 113: return "WHEEL MUTE/OK";    case 43:  return "WHEEL BACK";
        case 181: return "WHEEL LINES";
        default:  return "?";
    }
}

static int run_buttons(void)
{
    char recent[8][40] = {{0}};
    int shown = 0;   /* presses already listed */
    int dirty = 1;
    for (;;) {
        if (dirty) {
            clear_screen(bg);
            text("BUTTON TEST", MARGIN, MARGIN + 10, 4, fg);
            text("PRESS ANY BUTTON. TAP BACK TO LEAVE.", MARGIN, MARGIN + 60, 2, dim);
            for (int i = 0; i < 8 && recent[i][0]; i++)
                text(recent[i], MARGIN, 120 + i * 40, 4, i == 0 ? fg : dim);
            draw_back_box(fg, bg);
            present();
            dirty = 0;
        }
        int a = wait_input();
        if (a == REDRAW) dirty = 1;
        if (a == TAP && in_back_box()) return 2;
        if (a != TAP && a != REDRAW && press_count != shown) {
            memmove(recent[1], recent[0], sizeof recent[0] * 7);
            snprintf(recent[0], sizeof recent[0], "%d %s", last_key, key_label(last_key));
            shown = press_count;
            dirty = 1;
        }
    }
}

static int run_touch(void)
{
    int marks[16][2], count = 0, dirty = 1;
    for (;;) {
        if (dirty) {
            clear_screen(bg);
            text("TOUCH TEST: TOUCH ANYWHERE. BACK KEY TO LEAVE.", MARGIN, MARGIN, 2, dim);
            for (int i = 0; i < count; i++) {
                fill(marks[i][0] - 12, marks[i][1] - 2, 24, 4, i == count - 1 ? fg : dim);
                fill(marks[i][0] - 2, marks[i][1] - 12, 4, 24, i == count - 1 ? fg : dim);
            }
            if (count) {
                char pos[32];
                snprintf(pos, sizeof pos, "X %d  Y %d", marks[count - 1][0], marks[count - 1][1]);
                text(pos, MARGIN, height - 40, 4, fg);
            }
            present();
            dirty = 0;
        }
        int a = wait_input();
        if (a == REDRAW) dirty = 1;
        if (a == BACK) return 2;
        if (touch_down || a == TAP) {
            if (count == 16) { memmove(marks[0], marks[1], sizeof marks[0] * 15); count = 15; }
            marks[count][0] = touch_x; marks[count][1] = touch_y; count++;
            dirty = 1;
            if (touch_down) usleep(100000);   /* a dotted trail while dragging */
        }
    }
}

/* camera: the backup camera, full screen. auto = 1 (reverse, AUTO CAMERA):
 * no BACK button and no way out by touch or keys; it stays until wrx-mode.sh
 * closes it when reverse ends. */
static int run_camera(int auto_mode)
{
    /* The colour key: while bin/wrxkey has it switched on, pixels of exactly
     * 0x000800 show the video layer (the camera) through the graphics layer.
     * This layer ignores alpha, so plain see-through pixels only gave black. */
    colour clear_c = {0, 8 / 255.0f, 0, 1};
    double next_frame = 0;
    for (;;) {
        if (now() >= next_frame) {          /* redraw twice a second */
            clear_screen(clear_c);
            /* always white with black text: visible over any camera picture */
            if (!auto_mode) draw_back_box((colour){1, 1, 1, 1}, (colour){0, 0, 0, 1});
            present();
            next_frame = now() + 0.5;
        }
        int a = wait_input();
        if (auto_mode) continue;   /* reverse: only the end of reverse closes it */
        if (a == BACK || a == SELECT || (a == TAP && in_back_box())) return 2;
    }
}

/* ------------------------------------------------------------------ video */
/* YUYV arrives as 4 bytes per 2 pixels (Y0 U Y1 V). It is uploaded as an RGBA
 * texture half as wide as the picture, so each texel holds one pixel pair;
 * the shader picks Y0 or Y1 by the pixel's column and converts BT.601
 * limited-range YUV to RGB (same formula as cap_yuv_to_rgb). */
static const char *video_vs =
    "attribute vec2 pos; attribute vec2 uv; varying vec2 v;\n"
    "void main() { gl_Position = vec4(pos, 0.0, 1.0); v = uv; }\n";
static const char *video_fs =
    "precision mediump float; varying vec2 v; uniform sampler2D frame; uniform float width;\n"
    "void main() {\n"
    "  vec4 t = texture2D(frame, v);\n"
    "  float odd = mod(floor(v.x * width), 2.0);\n"
    "  float y = 1.164 * (mix(t.r, t.b, odd) - 0.0627);\n"
    "  float u = t.g - 0.502; float w = t.a - 0.502;\n"
    "  gl_FragColor = vec4(y + 1.596 * w, y - 0.392 * u - 0.813 * w, y + 2.017 * u, 1.0);\n"
    "}\n";

static GLuint video_shader(GLenum type, const char *src)
{
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char msg[512] = "";
        glGetShaderInfoLog(sh, sizeof msg, NULL, msg);
        fprintf(stderr, "wrxui: video shader failed: %s\n", msg);
    }
    return sh;
}

/* A status screen while waiting; returns 1 if the user backed out. */
static int video_wait_screen(const char *line1, const char *line2)
{
    clear_screen(bg);
    text_centered("VIDEO", width / 2, 80, 6, fg);
    text_centered(line1, width / 2, 200, 3, fg);
    text_centered(line2, width / 2, 250, 3, fg);
    text_centered("BACK: RETURN TO MENU", width / 2, 400, 2, dim);
    present();
    int a = wait_input();
    return a == BACK || a == TAP;
}

struct video_touch {
    int fd, active, x, y;
    double last_sent;
    struct termios original;
};

static int is_wrx_pi(const char *device_class, const char *name)
{
    char path[128], serial[32];
    snprintf(path, sizeof path, "/sys/class/%s/%s/device/../serial", device_class, name);
    FILE *file = fopen(path, "r");
    if (!file) return 0;
    int matches = fgets(serial, sizeof serial, file) &&
                  strcmp(serial, "wrxpi-0001\n") == 0;
    fclose(file);
    return matches;
}

static void video_touch_open(struct video_touch *touch)
{
    if (!is_wrx_pi("tty", "ttyACM1")) return;

    const char *port = "/dev/ttyACM1";
    int fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0 && tcgetattr(fd, &touch->original) == 0) {
        struct termios raw = touch->original;
        cfmakeraw(&raw);
        if (tcsetattr(fd, TCSANOW, &raw) == 0) {
            touch->fd = fd;
            fprintf(stderr, "wrxui: Pi touchscreen on %s\n", port);
            return;
        }
    }
    fprintf(stderr, "wrxui: Pi touchscreen unavailable: %s\n", strerror(errno));
    if (fd >= 0) close(fd);
}

static void video_touch_frame(void *context)
{
    struct video_touch *touch = context;
    char message[48];
    int length;
    int x = touch->x, y = touch->y;
    double time = now();
    if (touch_down) {
        /* Projection fills the display. Convert its pixel positions to the
         * Pi touchscreen's fixed 800x480 axes. */
        x = touch_x < 0 ? 0 : touch_x >= width ? 799 : touch_x * 800 / width;
        y = touch_y < 0 ? 0 : touch_y >= height ? 479 : touch_y * 480 / height;
        if (touch->active && x == touch->x && y == touch->y && time - touch->last_sent < 0.15)
            return;
        length = snprintf(message, sizeof message, "\nWRX-TOUCH T %d %d\n", x, y);
    } else {
        if (!touch->active) return;
        length = snprintf(message, sizeof message, "\nWRX-TOUCH U\n");
    }
    /* A leading newline also discards any fragment left by a short write. */
    if (write(touch->fd, message, length) == length) {
        touch->last_sent = time;
        touch->active = touch_down;
        touch->x = x;
        touch->y = y;
    }
}

static int run_video(void)
{
    char dev[32], err[160];
    /* 1. wait for the adapter (the script has loaded uvcvideo already) */
    for (;;) {
        if (cap_find(dev, sizeof dev) == 0) break;
        if (video_wait_screen("UNPLUG THE STICK, THEN PLUG IN", "THE HDMI ADAPTER. WAITING...")) return 2;
        usleep(300000);
    }
    fprintf(stderr, "wrxui: video device %s\n", dev);
    const char *name = strrchr(dev, '/');
    int pi_video = name && is_wrx_pi("video4linux", name + 1);
    struct capture cap;
    while (cap_open(&cap, dev, pi_video ? 800 : 720, 480, 30, err, sizeof err) != 0) {
        fprintf(stderr, "wrxui: %s: %s\n", dev, err);
        if (video_wait_screen("ADAPTER FOUND, BUT IT DID NOT START:", err)) return 2;
        sleep(1);
        if (cap_find(dev, sizeof dev) != 0) return run_video();   /* unplugged: start over */
    }
    fprintf(stderr, "wrxui: capturing %dx%d YUYV\n", cap.width, cap.height);

    /* 2. GPU program and texture */
    GLuint prog = glCreateProgram();
    glAttachShader(prog, video_shader(GL_VERTEX_SHADER, video_vs));
    glAttachShader(prog, video_shader(GL_FRAGMENT_SHADER, video_fs));
    glBindAttribLocation(prog, 0, "pos");
    glBindAttribLocation(prog, 1, "uv");
    glLinkProgram(prog);
    GLint linked = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &linked);
    if (!linked) fprintf(stderr, "wrxui: video shader link failed\n");
    GLuint tex;
    glGenTextures(1, &tex);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, cap.width / 2, cap.height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    /* full screen; texture row 0 is the picture's top */
    static const float quad[16] = { -1, -1, 0, 1,   1, -1, 1, 1,   -1, 1, 0, 0,   1, 1, 1, 0 };

    /* 3. Show frames until BACK, a tap on ordinary adapters, or disconnect. */
    struct video_touch touch = { .fd = -1 };
    if (pi_video) video_touch_open(&touch);
    int frames = 0, missed = 0, rc = 2;
    double started = now();
    for (;;) {
        int a = touch.fd < 0 ? read_input() : read_input_with_touch(video_touch_frame, &touch);
        if (a == BACK || a == SELECT || (a == TAP && touch.fd < 0)) break;
        /* (Wheel volume and track buttons in VIDEO were tried on 2026-11-26
         * and removed: volume overshot when held, track keys didn't reach
         * Android Auto. wrx-touch's WRX-KEY handling stays, unused.) */
        if (touch.fd >= 0) video_touch_frame(&touch);   /* keep a held touch alive */
        const unsigned char *frame = cap_frame(&cap, 100);
        if (!frame) {
            if (++missed > 30 && cap_find(dev, sizeof dev) != 0) {   /* ~3 s, gone */
                fprintf(stderr, "wrxui: video adapter disappeared\n");
                break;
            }
            continue;
        }
        missed = 0;
        /* The waiting screen's text drawing leaves GL's clip box (scissor)
         * on around its last pixel; without this the video only showed
         * through that one pixel. */
        glDisable(GL_SCISSOR_TEST);
        glUseProgram(prog);
        glUniform1i(glGetUniformLocation(prog, "frame"), 0);
        glUniform1f(glGetUniformLocation(prog, "width"), (float)cap.width);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, cap.width / 2, cap.height, GL_RGBA, GL_UNSIGNED_BYTE, frame);
        glVertexAttribPointer(0, 2, GL_FLOAT, 0, 4 * sizeof(float), quad);
        glVertexAttribPointer(1, 2, GL_FLOAT, 0, 4 * sizeof(float), quad + 2);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        present();
        frames++;
    }
    double secs = now() - started;
    fprintf(stderr, "wrxui: video shown %d frames in %.1f s (%.1f fps)\n",
            frames, secs, secs > 0 ? frames / secs : 0);
    if (cap.dropped_frames)
        fprintf(stderr, "wrxui: video discarded %u damaged or incomplete frames\n", cap.dropped_frames);
    glUseProgram(0);
    glDisableVertexAttribArray(0);
    glDisableVertexAttribArray(1);
    double closing = now();
    fprintf(stderr, "wrxui: video closing USB capture\n");
    cap_close(&cap);
    fprintf(stderr, "wrxui: video USB capture closed in %.3f s\n", now() - closing);
    if (touch.fd >= 0) {
        touch_down = 0;
        video_touch_frame(&touch);
        tcsetattr(touch.fd, TCSANOW, &touch.original);
        close(touch.fd);
    }
    return rc;
}

/* ------------------------------------------------------------------ main */
int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: wrxui home FILE [PHONE [SELECTED]] | list FILE [SEL] | nowplaying STATUS FIFO | menu FILE [SEL] | text FILE | buttons | touch | camera | video\n");
        return 1;
    }
    set_theme();
    signal(SIGUSR1, on_shot_signal);
    const char *kd = getenv("WRXUI_KEYS"), *td = getenv("WRXUI_TOUCH");
    keys_fd = open(kd ? kd : "/dev/input/event0", O_RDONLY | O_NONBLOCK);
    touch_fd = open(td ? td : "/dev/input/event3", O_RDONLY | O_NONBLOCK);
    if (keys_fd < 0) fprintf(stderr, "wrxui: keys: %s\n", strerror(errno));
    if (touch_fd < 0) fprintf(stderr, "wrxui: touch: %s\n", strerror(errno));
    read_input();   /* drop anything already queued */

    int is_video = strcmp(argv[1], "video") == 0;
    int rc = gl_start();
    if (rc) return rc;
    font_start();
    if (strcmp(argv[1], "menu") == 0 && argc >= 3) rc = run_menu(argv[2], argc > 3 ? atoi(argv[3]) : 0);
    else if (strcmp(argv[1], "text") == 0 && argc >= 3) rc = run_text(argv[2]);
    else if (strcmp(argv[1], "home") == 0 && argc >= 3) {   /* home FILE [PHONE [SELECTED]] */
        if (argc > 4) { home_sel = atoi(argv[4]); if (home_sel < 0 || home_sel >= HOME_BUTTONS) home_sel = 0; }
        rc = run_home(argv[2], argc > 3 && argv[3][0] ? argv[3] : NULL);   /* "" = no phone status */
    }
    else if (strcmp(argv[1], "list") == 0 && argc >= 3) rc = run_list(argv[2], argc > 3 ? atoi(argv[3]) : 0);
    else if (strcmp(argv[1], "nowplaying") == 0 && argc >= 4) rc = run_nowplaying(argv[2], argv[3]);
    else if (strcmp(argv[1], "buttons") == 0) rc = run_buttons();
    else if (strcmp(argv[1], "touch") == 0) rc = run_touch();
    else if (strcmp(argv[1], "camera") == 0) rc = run_camera(argc > 2 && strcmp(argv[2], "auto") == 0);
    else if (is_video) rc = run_video();
    else rc = 1;
    double stopping_gl = 0;
    if (is_video) {
        stopping_gl = now();
        fprintf(stderr, "wrxui: video releasing display\n");
    }
    gl_stop();
    if (is_video)
        fprintf(stderr, "wrxui: video display released in %.3f s\n", now() - stopping_gl);
    return rc;
}
