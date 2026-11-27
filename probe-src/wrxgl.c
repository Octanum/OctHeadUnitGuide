/*
 * wrxgl: shows text on the head unit's screen through the GPU (PowerVR EGL),
 * the same path the stock UI (qtapp -platform eglfs) uses. It never opens
 * /dev/fb*: on this unit, opening a framebuffer device disturbs the video
 * coprocessor and breaks the backup camera.
 *
 * Usage:
 *   wrxgl show SECONDS "LINE 1|LINE 2|..."   show text, then exit 0
 *   wrxgl ask  SECONDS "LINE 1|LINE 2|..."   show text and wait for a touch:
 *                                            exit 0 = touched, 1 = timed out
 * If the text argument starts with '@', the rest is a file name: its lines
 * are shown and the file is re-read about twice a second, so another
 * program can update what is on screen (for example "@/tmp/screen.txt").
 * Either mode exits 3 as soon as the file /tmp/wrxgl.stop exists (the caller
 * creates it to release the screen immediately, for example on reverse).
 * Exit 10 or more: EGL/GL setup failed (the error is printed).
 *
 * Environment:
 *   WRXGL_BG=RRGGBB     background colour (default 000040, dark blue)
 *   WRXGL_ALPHA=0..255  background alpha (default 255, opaque)
 *   WRXGL_TOUCH=/dev/input/event3   touch device for "ask"
 *
 * Text is drawn without shaders or textures: each lit pixel of a 5x7 block
 * font is one scissored glClear. Only A-Z, 0-9, space and . , : ? ! - / ( ) '
 * are drawn; lower case is shown as upper case.
 *
 * Built against the unit's own libraries (see build-gl.sh); the EGL and GL
 * declarations below replace system headers, which would pull in a newer
 * libc than the unit has.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* ---- the few EGL / GLES declarations used (Khronos values) ---- */
typedef void *EGLDisplay, *EGLConfig, *EGLSurface, *EGLContext;
typedef int EGLint;
typedef unsigned int EGLBoolean;
#define EGL_DEFAULT_DISPLAY ((void *)0)
#define EGL_NO_CONTEXT ((EGLContext)0)
#define EGL_NO_SURFACE ((EGLSurface)0)
#define EGL_NONE 0x3038
#define EGL_RED_SIZE 0x3024
#define EGL_GREEN_SIZE 0x3023
#define EGL_BLUE_SIZE 0x3022
#define EGL_ALPHA_SIZE 0x3021
#define EGL_SURFACE_TYPE 0x3033
#define EGL_WINDOW_BIT 0x0004
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_ES2_BIT 0x0004
#define EGL_CONTEXT_CLIENT_VERSION 0x3098
#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
#define EGL_SAMPLES 0x3031
#define EGL_VENDOR 0x3053
#define EGL_VERSION 0x3054
EGLBoolean eglGetConfigAttrib(EGLDisplay, EGLConfig, EGLint, EGLint *);
const char *eglQueryString(EGLDisplay, EGLint);
EGLDisplay eglGetDisplay(void *);
EGLBoolean eglInitialize(EGLDisplay, EGLint *, EGLint *);
EGLBoolean eglChooseConfig(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *);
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
void glFinish(void);

/* ---- 5x7 block font: 7 rows per glyph, low 5 bits, MSB = left column ---- */
struct glyph { char c; unsigned char rows[7]; };
static const struct glyph font[] = {
    {'A', {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}}, {'B', {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}},
    {'C', {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}}, {'D', {0x1E,0x11,0x11,0x11,0x11,0x11,0x1E}},
    {'E', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}}, {'F', {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}},
    {'G', {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}}, {'H', {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}},
    {'I', {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}}, {'J', {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}},
    {'K', {0x11,0x12,0x14,0x18,0x14,0x12,0x11}}, {'L', {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}},
    {'M', {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}}, {'N', {0x11,0x11,0x19,0x15,0x13,0x11,0x11}},
    {'O', {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}}, {'P', {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}},
    {'Q', {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}}, {'R', {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}},
    {'S', {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}}, {'T', {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}},
    {'U', {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}}, {'V', {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}},
    {'W', {0x11,0x11,0x11,0x15,0x15,0x15,0x0A}}, {'X', {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}},
    {'Y', {0x11,0x11,0x11,0x0A,0x04,0x04,0x04}}, {'Z', {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}},
    {'0', {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}}, {'1', {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}},
    {'2', {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}}, {'3', {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}},
    {'4', {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}}, {'5', {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}},
    {'6', {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}}, {'7', {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}},
    {'8', {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}}, {'9', {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}},
    {'.', {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C}}, {',', {0x00,0x00,0x00,0x00,0x0C,0x04,0x08}},
    {':', {0x00,0x0C,0x0C,0x00,0x0C,0x0C,0x00}}, {'?', {0x0E,0x11,0x01,0x02,0x04,0x00,0x04}},
    {'!', {0x04,0x04,0x04,0x04,0x04,0x00,0x04}}, {'-', {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}},
    {'/', {0x00,0x01,0x02,0x04,0x08,0x10,0x00}}, {'(', {0x02,0x04,0x08,0x08,0x08,0x04,0x02}},
    {')', {0x08,0x04,0x02,0x02,0x02,0x04,0x08}}, {'\'', {0x04,0x04,0x08,0x00,0x00,0x00,0x00}},
};

static const unsigned char *glyph_rows(char c)
{
    if (c >= 'a' && c <= 'z') c = c - 'a' + 'A';
    for (size_t i = 0; i < sizeof font / sizeof font[0]; i++)
        if (font[i].c == c) return font[i].rows;
    return NULL;   /* space and anything unknown: blank */
}

#define MAX_LINES 14
static char *lines[MAX_LINES];
static int line_count;

static void split_lines(char *text)
{
    line_count = 0;
    char *p = text;
    while (line_count < MAX_LINES) {
        lines[line_count++] = p;
        char *bar = strchr(p, '|');
        if (!bar) break;
        *bar = '\0';
        p = bar + 1;
    }
}

/* Text from a file ("@path"): reloaded while the screen is up. */
static char file_text[4096];
static void load_file_lines(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) return;                      /* keep the previous text */
    size_t len = fread(file_text, 1, sizeof file_text - 1, f);
    fclose(f);
    file_text[len] = '\0';
    while (len > 0 && (file_text[len - 1] == '\n' || file_text[len - 1] == '\r'))
        file_text[--len] = '\0';
    for (char *p = file_text; *p; p++)
        if (*p == '\n') *p = '|';
    split_lines(file_text);
}

static int width, height;
static float bg[4] = {0.0f, 0.0f, 0.25f, 1.0f};

/* Draw one frame: background, then each lit font pixel as a white block. */
static void draw_text(void)
{
    glDisable(GL_SCISSOR_TEST);
    glClearColor(bg[0], bg[1], bg[2], bg[3]);
    glClear(GL_COLOR_BUFFER_BIT);

    int longest = 1;
    for (int i = 0; i < line_count; i++) {
        int len = (int)strlen(lines[i]);
        if (len > longest) longest = len;
    }
    /* Each character cell is 6 x 9 font pixels (glyph plus spacing). */
    int scale = (width * 9 / 10) / (longest * 6);
    int by_height = (height * 9 / 10) / (line_count * 9);
    if (by_height < scale) scale = by_height;
    if (scale > 8) scale = 8;
    if (scale < 1) scale = 1;

    int block_height = line_count * 9 * scale;
    int top = (height - block_height) / 2;      /* distance from the top edge */

    glEnable(GL_SCISSOR_TEST);
    glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
    for (int li = 0; li < line_count; li++) {
        int len = (int)strlen(lines[li]);
        int left = (width - len * 6 * scale) / 2;
        for (int ci = 0; ci < len; ci++) {
            const unsigned char *rows = glyph_rows(lines[li][ci]);
            if (!rows) continue;
            for (int r = 0; r < 7; r++) {
                for (int col = 0; col < 5; col++) {
                    if (!(rows[r] & (0x10 >> col))) continue;
                    int x = left + (ci * 6 + col) * scale;
                    int y_from_top = top + (li * 9 + r) * scale;
                    /* GL's origin is the bottom-left corner. */
                    glScissor(x, height - y_from_top - scale, scale, scale);
                    glClear(GL_COLOR_BUFFER_BIT);
                }
            }
        }
    }
    glDisable(GL_SCISSOR_TEST);
}

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* Linux input_event on 32-bit ARM: 8-byte timeval, u16 type, u16 code, s32 value. */
struct input_event_32 { long sec, usec; unsigned short type, code; int value; };

/* Returns 1 if a touch-down (or any key press) arrived on fd, without blocking. */
static int touched(int fd)
{
    if (fd < 0) return 0;
    struct pollfd p = { fd, POLLIN, 0 };
    int hit = 0;
    while (poll(&p, 1, 0) > 0) {
        struct input_event_32 ev;
        if (read(fd, &ev, sizeof ev) != (ssize_t)sizeof ev) break;
        /* EV_KEY (1) value 1 = press, e.g. BTN_TOUCH; EV_ABS (3) = finger moved. */
        if ((ev.type == 1 && ev.value == 1) || ev.type == 3) hit = 1;
    }
    return hit;
}

static void parse_bg(void)
{
    const char *s = getenv("WRXGL_BG");
    if (s && strlen(s) == 6) {
        unsigned long v = strtoul(s, NULL, 16);
        bg[0] = ((v >> 16) & 0xff) / 255.0f;
        bg[1] = ((v >> 8) & 0xff) / 255.0f;
        bg[2] = (v & 0xff) / 255.0f;
    }
    s = getenv("WRXGL_ALPHA");
    if (s) bg[3] = atoi(s) / 255.0f;
}

int main(int argc, char **argv)
{
    if (argc != 4 || (strcmp(argv[1], "show") && strcmp(argv[1], "ask"))) {
        fprintf(stderr, "usage: wrxgl show|ask SECONDS \"LINE|LINE\"\n");
        return 2;
    }
    int ask = strcmp(argv[1], "ask") == 0;
    double seconds = atof(argv[2]);
    const char *text_file = argv[3][0] == '@' ? argv[3] + 1 : NULL;
    if (text_file) load_file_lines(text_file);
    else split_lines(argv[3]);
    parse_bg();

    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (!dpy || !eglInitialize(dpy, &major, &minor)) {
        printf("wrxgl: eglInitialize failed, error 0x%x\n", eglGetError());
        return 10;
    }
    printf("wrxgl: EGL vendor '%s', version '%s'\n",
           eglQueryString(dpy, EGL_VENDOR) ? eglQueryString(dpy, EGL_VENDOR) : "?",
           eglQueryString(dpy, EGL_VERSION) ? eglQueryString(dpy, EGL_VERSION) : "?");
    /* Ask for any window-capable ES2 config, then try each one until a window
     * surface can be created: the display's pixel format is not known here. */
    const EGLint config_attrs[] = {
        EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE
    };
    EGLConfig configs[32];
    EGLint count = 0;
    if (!eglChooseConfig(dpy, config_attrs, configs, 32, &count) || count < 1) {
        printf("wrxgl: eglChooseConfig failed, error 0x%x\n", eglGetError());
        eglTerminate(dpy);
        return 11;
    }
    EGLConfig config = 0;
    EGLSurface surface = EGL_NO_SURFACE;
    for (int i = 0; i < count && surface == EGL_NO_SURFACE; i++) {
        EGLint r = 0, g = 0, b = 0, a = 0, samples = 0;
        eglGetConfigAttrib(dpy, configs[i], EGL_RED_SIZE, &r);
        eglGetConfigAttrib(dpy, configs[i], EGL_GREEN_SIZE, &g);
        eglGetConfigAttrib(dpy, configs[i], EGL_BLUE_SIZE, &b);
        eglGetConfigAttrib(dpy, configs[i], EGL_ALPHA_SIZE, &a);
        eglGetConfigAttrib(dpy, configs[i], EGL_SAMPLES, &samples);
        /* Native window 0: the PowerVR "null window system" draws to the display. */
        surface = eglCreateWindowSurface(dpy, configs[i], (void *)0, NULL);
        printf("wrxgl: config %d: RGBA %d%d%d%d, %d samples: %s (0x%x)\n", i, r, g, b, a, samples,
               surface == EGL_NO_SURFACE ? "no window surface" : "window surface created",
               eglGetError());
        if (surface != EGL_NO_SURFACE) config = configs[i];
    }
    if (surface == EGL_NO_SURFACE) {
        printf("wrxgl: no config gave a window surface\n");
        eglTerminate(dpy);
        return 12;
    }
    const EGLint context_attrs[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLContext context = eglCreateContext(dpy, config, EGL_NO_CONTEXT, context_attrs);
    if (context == EGL_NO_CONTEXT || !eglMakeCurrent(dpy, surface, surface, context)) {
        printf("wrxgl: context setup failed, error 0x%x\n", eglGetError());
        eglDestroySurface(dpy, surface);
        eglTerminate(dpy);
        return 13;
    }
    eglQuerySurface(dpy, surface, EGL_WIDTH, &width);
    eglQuerySurface(dpy, surface, EGL_HEIGHT, &height);
    printf("wrxgl: EGL %d.%d, surface %dx%d\n", major, minor, width, height);
    fflush(stdout);
    glViewport(0, 0, width, height);

    int touch_fd = -1;
    if (ask) {
        const char *dev = getenv("WRXGL_TOUCH");
        touch_fd = open(dev ? dev : "/dev/input/event3", O_RDONLY | O_NONBLOCK);
        if (touch_fd < 0) printf("wrxgl: touch device: %s\n", strerror(errno));
        touched(touch_fd);   /* discard anything already queued */
    }

    int result = ask ? 1 : 0;
    double end = now() + seconds;
    int frames = 0;
    while (now() < end) {
        if (access("/tmp/wrxgl.stop", F_OK) == 0) { result = 3; break; }
        if (ask && touched(touch_fd)) { result = 0; break; }
        if (text_file && frames % 5 == 0) load_file_lines(text_file);
        draw_text();
        if (!eglSwapBuffers(dpy, surface)) {
            printf("wrxgl: eglSwapBuffers failed, error 0x%x\n", eglGetError());
            result = 14;
            break;
        }
        frames++;
        usleep(100000);   /* ~10 frames a second is plenty for static text */
    }
    printf("wrxgl: %d frames, result %d\n", frames, result);

    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(dpy, context);
    eglDestroySurface(dpy, surface);
    eglTerminate(dpy);
    if (touch_fd >= 0) close(touch_fd);
    return result;
}
