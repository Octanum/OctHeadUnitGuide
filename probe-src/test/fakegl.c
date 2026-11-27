/* Test stand-in for the unit's libEGL/libGLESv2: records glClear calls into
 * an 800x480 image and writes it to $FAKEGL_OUT (PPM) on each swap. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define W 800
#define H 480
static unsigned char img[H][W][3];
static float cc[4]; static int sc_on, sx, sy, sw, sh;
void *eglGetDisplay(void *d) { (void)d; return (void *)1; }
unsigned eglInitialize(void *d, int *a, int *b) { (void)d; if (a) *a = 1; if (b) *b = 4; return 1; }
unsigned eglGetConfigAttrib(void *d, void *c, int a, int *v) { (void)d; (void)c; *v = a == 0x3031 ? 0 : 8; return 1; }
const char *eglQueryString(void *d, int n) { (void)d; return n == 0x3053 ? "fake" : "1.4 fake"; }
unsigned eglChooseConfig(void *d, const int *a, void **c, int n, int *k) { (void)d; (void)a; (void)n; *c = (void *)1; *k = 1; return 1; }
void *eglCreateWindowSurface(void *d, void *c, void *w, const int *a) { (void)d; (void)c; (void)w; (void)a; return (void *)1; }
void *eglCreateContext(void *d, void *c, void *s, const int *a) { (void)d; (void)c; (void)s; (void)a; return (void *)1; }
unsigned eglMakeCurrent(void *d, void *a, void *b, void *c) { (void)d; (void)a; (void)b; (void)c; return 1; }
unsigned eglQuerySurface(void *d, void *s, int attr, int *v) { (void)d; (void)s; *v = attr == 0x3057 ? W : H; return 1; }
unsigned eglSwapBuffers(void *d, void *s) {
    (void)d; (void)s; const char *o = getenv("FAKEGL_OUT"); if (!o) return 1;
    FILE *f = fopen(o, "wb"); if (!f) return 1; fprintf(f, "P6\n%d %d\n255\n", W, H);
    fwrite(img, 1, sizeof img, f); fclose(f); return 1; }
unsigned eglDestroySurface(void *d, void *s) { (void)d; (void)s; return 1; }
unsigned eglDestroyContext(void *d, void *c) { (void)d; (void)c; return 1; }
unsigned eglTerminate(void *d) { (void)d; return 1; }
int eglGetError(void) { return 0x3000; }
void glClearColor(float r, float g, float b, float a) { cc[0] = r; cc[1] = g; cc[2] = b; cc[3] = a; }
static int blend_on;
void glEnable(unsigned c) { if (c == 0x0C11) sc_on = 1; if (c == 0x0BE2) blend_on = 1; }
void glDisable(unsigned c) { if (c == 0x0C11) sc_on = 0; if (c == 0x0BE2) blend_on = 0; }
void glBlendFunc(unsigned a, unsigned b) { (void)a; (void)b; }
void glScissor(int x, int y, int w, int h) { sx = x; sy = y; sw = w; sh = h; }
void glViewport(int a, int b, int c, int d) { (void)a; (void)b; (void)c; (void)d; }
void glFinish(void) {}
void glClear(unsigned m) {
    (void)m; int x0 = 0, y0 = 0, x1 = W, y1 = H;
    if (sc_on) { x0 = sx; y0 = sy; x1 = sx + sw; y1 = sy + sh; }
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
        if (x < 0 || y < 0 || x >= W || y >= H) continue;
        unsigned char *p = img[H - 1 - y][x];   /* GL origin bottom-left */
        p[0] = cc[0] * 255; p[1] = cc[1] * 255; p[2] = cc[2] * 255; }
}

/* Stand-ins for the shader/texture calls Doom uses: accept and ignore. */
unsigned glCreateShader(unsigned t) { (void)t; return 1; }
void glShaderSource(unsigned s, int n, const char *const *src, const int *len) { (void)s; (void)n; (void)src; (void)len; }
void glCompileShader(unsigned s) { (void)s; }
void glGetShaderiv(unsigned s, unsigned p, int *v) { (void)s; (void)p; *v = 1; }
void glGetShaderInfoLog(unsigned s, int n, int *l, char *m) { (void)s; (void)n; (void)l; if (m) m[0] = 0; }
unsigned glCreateProgram(void) { return 1; }
void glAttachShader(unsigned p, unsigned s) { (void)p; (void)s; }
void glBindAttribLocation(unsigned p, unsigned i, const char *n) { (void)p; (void)i; (void)n; }
void glLinkProgram(unsigned p) { (void)p; }
void glGetProgramiv(unsigned p, unsigned n, int *v) { (void)p; (void)n; *v = 1; }
void glUseProgram(unsigned p) { (void)p; }
int glGetUniformLocation(unsigned p, const char *n) { (void)p; (void)n; return 0; }
void glUniform1i(int l, int v) { (void)l; (void)v; }
void glGenTextures(int n, unsigned *t) { for (int i = 0; i < n; i++) t[i] = 1; }
void glBindTexture(unsigned a, unsigned b) { (void)a; (void)b; }
void glActiveTexture(unsigned t) { (void)t; }
void glTexParameteri(unsigned a, unsigned b, int c) { (void)a; (void)b; (void)c; }
/* The last RGBA texture uploaded, kept so blended draws (smooth text) show. */
static unsigned char *tex; static int tex_w, tex_h;
void glTexImage2D(unsigned a, int b, int c, int d, int e, int f, unsigned g, unsigned h, const void *i) {
    (void)a; (void)b; (void)c; (void)f; (void)g; (void)h;
    free(tex); tex = NULL; tex_w = d; tex_h = e;
    if (i && d > 0 && e > 0) { tex = malloc((size_t)d * e * 4); memcpy(tex, i, (size_t)d * e * 4); } }
void glTexSubImage2D(unsigned a, int b, int c, int d, int e, int f, unsigned g, unsigned h, const void *i) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i; }
static const float *attr0;   /* positions (clip space, stride 4 floats) */
void glVertexAttribPointer(unsigned a, int b, unsigned c, unsigned char d, int e, const void *f) {
    (void)b; (void)c; (void)d; (void)e; if (a == 0) attr0 = f; }
void glEnableVertexAttribArray(unsigned a) { (void)a; }
/* Blended draw of an axis-aligned textured rectangle (the smooth-text path):
 * corners 0 and 3 of the strip; texture stretched across it. Other draws
 * (video) are ignored. */
void glDrawArrays(unsigned a, int b, int c) {
    (void)a; (void)b; (void)c;
    if (!blend_on || !tex || !attr0) return;
    float X0 = attr0[0], Y0 = attr0[1], X1 = attr0[12], Y1 = attr0[13];
    int left = (int)((X0 + 1) * W / 2 + 0.5f), right = (int)((X1 + 1) * W / 2 + 0.5f);
    int top = (int)((1 - Y0) * H / 2 + 0.5f), bot = (int)((1 - Y1) * H / 2 + 0.5f);
    for (int y = top; y < bot; y++) for (int x = left; x < right; x++) {
        if (x < 0 || y < 0 || x >= W || y >= H) continue;
        int tx = (x - left) * tex_w / (right - left), ty = (y - top) * tex_h / (bot - top);
        unsigned char *t = tex + ((size_t)ty * tex_w + tx) * 4, *p = img[y][x];
        float al = t[3] / 255.0f;
        for (int k = 0; k < 3; k++) p[k] = (unsigned char)(t[k] * al + p[k] * (1 - al) + 0.5f); }
}
/* Added for the paged UI / screenshot build of wrxui. */
void glDisableVertexAttribArray(unsigned a) { (void)a; }
void glUniform1f(int l, float v) { (void)l; (void)v; }
void glReadPixels(int x, int y, int w, int h, unsigned f, unsigned t, void *p) {
    (void)f; (void)t; unsigned char *o = p;
    for (int r = 0; r < h; r++) for (int c = 0; c < w; c++) {
        int X = x + c, Y = y + r; unsigned char *d = o + ((size_t)r * w + c) * 4;
        if (X < 0 || Y < 0 || X >= W || Y >= H) { d[0] = d[1] = d[2] = 0; d[3] = 255; continue; }
        unsigned char *s = img[H - 1 - Y][X]; d[0] = s[0]; d[1] = s[1]; d[2] = s[2]; d[3] = 255; } }
