/* kitgfx.c - smooth shapes and stroke-font text in a 32-bit picture (see kitgfx.h).
 * Every shape is a distance: a pixel is covered by 0.5 - (distance to the edge), 0..1. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "kitgfx.h"
#include "kitfont.h"

/* ------------------------------------------------------------------ paint */
static GfxPaint paint(int kind, unsigned c0, unsigned c1, double a0, double a1,
                      double x0, double y0, double x1, double y1)
{
    GfxPaint p;
    p.kind = kind; p.c0 = c0; p.c1 = c1; p.a0 = a0; p.a1 = a1;
    p.x0 = x0; p.y0 = y0; p.x1 = x1; p.y1 = y1;
    return p;
}
GfxPaint gp_flat(unsigned c) { return paint(GP_FLAT, c, c, 1, 1, 0, 0, 0, 0); }
GfxPaint gp_thin(unsigned c, double a) { return paint(GP_FLAT, c, c, a, a, 0, 0, 0, 0); }
GfxPaint gp_down(unsigned a, unsigned b, double y0, double y1) { return paint(GP_LINE, a, b, 1, 1, 0, y0, 0, y1); }
GfxPaint gp_line(unsigned a, unsigned b, double x0, double y0, double x1, double y1)
{ return paint(GP_LINE, a, b, 1, 1, x0, y0, x1, y1); }
GfxPaint gp_ball(unsigned a, unsigned b, double cx, double cy, double r) { return paint(GP_ROUND, a, b, 1, 1, cx, cy, r, 0); }
GfxPaint gp_glow(unsigned c, double a, double cx, double cy, double r) { return paint(GP_ROUND, c, c, a, 0, cx, cy, r, 0); }

unsigned gfx_mix(unsigned a, unsigned b, double k)
{
    unsigned out = 0;
    int sh, q = (int)(k * 256 + 0.5);
    if (q < 0) q = 0;
    if (q > 256) q = 256;
    for (sh = 0; sh <= 16; sh += 8) {
        int ca = (int)((a >> sh) & 0xFF), cb = (int)((b >> sh) & 0xFF);
        out |= (unsigned)(ca + (((cb - ca) * q) >> 8)) << sh;
    }
    return out;
}

/* a paint made ready for pixels */
typedef struct { const GfxPaint *p; float ax, ay, a, r, inv; int flat; unsigned q; } Brush;

static Brush brush(const Gfx *g, const GfxPaint *p)
{
    Brush b;
    memset(&b, 0, sizeof b);
    b.p = p;
    b.flat = p->kind == GP_FLAT;
    b.q = (unsigned)(p->a0 * 256 + 0.5);
    if (p->kind == GP_LINE) {
        double dx = (p->x1 - p->x0) * g->s, dy = (p->y1 - p->y0) * g->s, n = dx * dx + dy * dy;
        if (n < 1e-9) n = 1e-9;
        b.ax = (float)(dx / n); b.ay = (float)(dy / n);
        b.a = (float)(-((p->x0 * g->s + g->ox) * dx + (p->y0 * g->s + g->oy) * dy) / n);
    } else if (p->kind == GP_ROUND) {
        b.ax = (float)(p->x0 * g->s + g->ox); b.ay = (float)(p->y0 * g->s + g->oy);
        b.inv = (float)(1.0 / (p->x1 * g->s + 1e-9));
    }
    return b;
}

static void put(unsigned *d, unsigned c, unsigned q)            /* q = 0..256 */
{
    unsigned o = *d, rb, gg;
    if (q >= 256) { *d = c; return; }
    rb = (o & 0xFF00FF) * (256 - q) + (c & 0xFF00FF) * q + 0x800080;
    gg = (o & 0x00FF00) * (256 - q) + (c & 0x00FF00) * q + 0x008000;
    *d = ((rb >> 8) & 0xFF00FF) | ((gg >> 8) & 0x00FF00);
}

static void dab(const Gfx *g, const Brush *b, int x, int y, float cover)       /* cover 0..1 */
{
    unsigned *d = g->px + (size_t)y * (size_t)g->w + x;
    if (b->flat) { put(d, b->p->c0, (unsigned)(cover * (float)b->q + 0.5f)); return; }
    {
        float fx = (float)x + 0.5f, fy = (float)y + 0.5f, t;
        if (b->p->kind == GP_LINE) t = fx * b->ax + fy * b->ay + b->a;
        else { fx -= b->ax; fy -= b->ay; t = sqrtf(fx * fx + fy * fy) * b->inv; }
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        if (b->p->a0 != b->p->a1) {                             /* glow: soft towards the edge */
            float k = (1 - t) * (1 - t);
            put(d, b->p->c0, (unsigned)(cover * k * (float)b->p->a0 * 256 + 0.5f));
        } else put(d, gfx_mix(b->p->c0, b->p->c1, t), (unsigned)(cover * (float)b->q + 0.5f));
    }
}

/* ------------------------------------------------------------------ picture */
int gfx_make(Gfx *g, int w, int h)
{
    memset(g, 0, sizeof *g);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    g->px = (unsigned *)calloc((size_t)w * (size_t)h, sizeof *g->px);
    g->mask = (unsigned char *)calloc((size_t)w, (size_t)h);
    if (!g->px || !g->mask) { gfx_drop(g); return 0; }
    g->w = w; g->h = h;
    g->s = g->tx = 1;
    return 1;
}

void gfx_drop(Gfx *g)
{
    free(g->px);
    free(g->mask);
    memset(g, 0, sizeof *g);
}

void gfx_copy(Gfx *to, const Gfx *from, int x, int y, int w, int h)
{
    int i;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > to->w) w = to->w - x;
    if (y + h > to->h) h = to->h - y;
    if (w <= 0) return;
    for (i = 0; i < h; i++)
        memcpy(to->px + (size_t)(y + i) * (size_t)to->w + x, from->px + (size_t)(y + i) * (size_t)from->w + x,
               (size_t)w * sizeof *to->px);
}

/* pixels a shape can touch */
static int span(const Gfx *g, double x0, double y0, double x1, double y1, int *ax, int *ay, int *bx, int *by)
{
    *ax = (int)floor(x0); *ay = (int)floor(y0);
    *bx = (int)ceil(x1); *by = (int)ceil(y1);
    if (*ax < 0) *ax = 0;
    if (*ay < 0) *ay = 0;
    if (*bx > g->w) *bx = g->w;
    if (*by > g->h) *by = g->h;
    return *ax < *bx && *ay < *by;
}

static float cut(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

/* distance from the edge of a rounded box (centre, half size, radius), < 0 = inside */
static float box_d(float px, float py, float hx, float hy, float r)
{
    float qx = fabsf(px) - (hx - r), qy = fabsf(py) - (hy - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0, in = qx > qy ? qx : qy;
    return (in < 0 ? in : 0) + (ox > 0 && oy > 0 ? sqrtf(ox * ox + oy * oy) : ox + oy) - r;
}

void gfx_rect(Gfx *g, double x, double y, double w, double h, double r, GfxPaint p)
{
    Brush b = brush(g, &p);
    double X = x * g->s + g->ox, Y = y * g->s + g->oy, W = w * g->s, H = h * g->s, R = r * g->s;
    int ax, ay, bx, by, i, j;
    if (W <= 0 || H <= 0 || !span(g, X - 0.5, Y - 0.5, X + W + 0.5, Y + H + 0.5, &ax, &ay, &bx, &by)) return;
    if (R > W / 2) R = W / 2;
    if (R > H / 2) R = H / 2;
    if (R < 0.3) {                                              /* sharp corners: exact cover */
        for (j = ay; j < by; j++) {
            float cy = (float)((Y + H < j + 1 ? Y + H : j + 1) - (Y > j ? Y : j));
            if (cy <= 0) continue;
            for (i = ax; i < bx; i++) {
                float cx = (float)((X + W < i + 1 ? X + W : i + 1) - (X > i ? X : i));
                if (cx > 0) dab(g, &b, i, j, cx * cy);
            }
        }
        return;
    }
    for (j = ay; j < by; j++)
        for (i = ax; i < bx; i++) {
            float d = box_d((float)(i + 0.5 - X - W / 2), (float)(j + 0.5 - Y - H / 2), (float)(W / 2), (float)(H / 2), (float)R);
            if (d < 0.5f) dab(g, &b, i, j, cut(0.5f - d));
        }
}

void gfx_frame(Gfx *g, double x, double y, double w, double h, double r, double lw, GfxPaint p)
{
    Brush b;
    double X = x * g->s + g->ox, Y = y * g->s + g->oy, W = w * g->s, H = h * g->s, R = r * g->s, L = lw * g->s;
    int ax, ay, bx, by, i, j;
    float hw;
    if (L < 1) { p.a0 *= L; p.a1 *= L; L = 1; }
    b = brush(g, &p);
    hw = (float)(L / 2);
    if (!span(g, X - hw - 0.5, Y - hw - 0.5, X + W + hw + 0.5, Y + H + hw + 0.5, &ax, &ay, &bx, &by)) return;
    if (R > W / 2) R = W / 2;
    if (R > H / 2) R = H / 2;
    for (j = ay; j < by; j++) {
        int skip = j + 0.5 > Y + R + hw + 1 && j + 0.5 < Y + H - R - hw - 1;
        for (i = ax; i < bx; i++) {
            float d;
            if (skip && i > X + hw + 2 && i < X + W - hw - 2) { i = (int)(X + W - hw - 2); if (i >= bx) break; }
            d = fabsf(box_d((float)(i + 0.5 - X - W / 2), (float)(j + 0.5 - Y - H / 2), (float)(W / 2), (float)(H / 2), (float)R)) - hw;
            if (d < 0.5f) dab(g, &b, i, j, cut(0.5f - d));
        }
    }
}

void gfx_oval(Gfx *g, double cx, double cy, double rx, double ry, GfxPaint p)
{
    Brush b = brush(g, &p);
    double X = cx * g->s + g->ox, Y = cy * g->s + g->oy, RX = rx * g->s, RY = ry * g->s;
    int ax, ay, bx, by, i, j;
    if (RX < 0.05 || RY < 0.05) return;
    if (!span(g, X - RX - 0.5, Y - RY - 0.5, X + RX + 0.5, Y + RY + 0.5, &ax, &ay, &bx, &by)) return;
    for (j = ay; j < by; j++)
        for (i = ax; i < bx; i++) {
            float dx = (float)(i + 0.5 - X), dy = (float)(j + 0.5 - Y), d;
            if (rx == ry) d = sqrtf(dx * dx + dy * dy) - (float)RX;
            else {                                              /* near enough for small shapes */
                float u = dx / (float)RX, v = dy / (float)RY, k = sqrtf(u * u + v * v);
                float gx = u / (float)RX, gy = v / (float)RY, n = sqrtf(gx * gx + gy * gy);
                d = k < 1e-4f ? -1 : (k * k - k) / (n + 1e-9f);
            }
            if (d < 0.5f) dab(g, &b, i, j, cut(0.5f - d));
        }
}

void gfx_disc(Gfx *g, double cx, double cy, double r, GfxPaint p) { gfx_oval(g, cx, cy, r, r, p); }

void gfx_ring(Gfx *g, double cx, double cy, double r, double lw, GfxPaint p)
{ gfx_frame(g, cx - r, cy - r, 2 * r, 2 * r, r, lw, p); }

void gfx_shadow(Gfx *g, double x, double y, double w, double h, double r, double blur, double a)
{
    double X = x * g->s + g->ox, Y = y * g->s + g->oy, W = w * g->s, H = h * g->s, R = r * g->s, B = blur * g->s;
    int ax, ay, bx, by, i, j;
    if (B < 1) B = 1;
    if (!span(g, X - B, Y - B, X + W + B, Y + H + B, &ax, &ay, &bx, &by)) return;
    if (R > W / 2) R = W / 2;
    if (R > H / 2) R = H / 2;
    for (j = ay; j < by; j++)
        for (i = ax; i < bx; i++) {
            float d = box_d((float)(i + 0.5 - X - W / 2), (float)(j + 0.5 - Y - H / 2), (float)(W / 2), (float)(H / 2), (float)R);
            float k = cut(0.5f - d / (2 * (float)B));
            if (k > 0) put(g->px + (size_t)j * (size_t)g->w + i, 0x000000, (unsigned)(k * k * (3 - 2 * k) * (float)a * 256));
        }
}

/* ------------------------------------------------------------------ polygons: signed area */
void gfx_poly(Gfx *g, const double *xy, int n, GfxPaint p)
{
    Brush b = brush(g, &p);
    double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
    float *acc;
    int i, j, ax, ay, bx, by, W;
    if (n < 3) return;
    for (i = 0; i < n; i++) {
        double X = xy[2 * i] * g->s + g->ox, Y = xy[2 * i + 1] * g->s + g->oy;
        if (X < x0) x0 = X;
        if (X > x1) x1 = X;
        if (Y < y0) y0 = Y;
        if (Y > y1) y1 = Y;
    }
    ax = (int)floor(x0); bx = (int)ceil(x1) + 1;
    ay = (int)floor(y0); by = (int)ceil(y1);
    if (ay < 0) ay = 0;
    if (by > g->h) by = g->h;
    if (bx - ax > 20000 || ay >= by || bx <= 0 || ax >= g->w) return;
    W = bx - ax + 2;
    acc = (float *)calloc((size_t)W * (size_t)(by - ay), sizeof *acc);
    if (!acc) return;
    for (i = 0; i < n; i++) {
        const double *q0 = xy + 2 * i, *q1 = xy + 2 * ((i + 1) % n);
        double X0 = q0[0] * g->s + g->ox - ax, Y0 = q0[1] * g->s + g->oy - ay;
        double X1 = q1[0] * g->s + g->ox - ax, Y1 = q1[1] * g->s + g->oy - ay, dir = 1, dxdy, x;
        int row, last;
        if (Y0 == Y1) continue;
        if (Y0 > Y1) { double t = X0; X0 = X1; X1 = t; t = Y0; Y0 = Y1; Y1 = t; dir = -1; }
        dxdy = (X1 - X0) / (Y1 - Y0);
        x = X0;
        if (Y0 < 0) { x -= Y0 * dxdy; Y0 = 0; }
        last = (int)ceil(Y1);
        if (last > by - ay) last = by - ay;
        for (row = (int)Y0; row < last; row++) {
            float *a = acc + (size_t)row * (size_t)W;
            double dy = (row + 1 < Y1 ? row + 1 : Y1) - (row > Y0 ? row : Y0), xn = x + dxdy * dy, d = dy * dir;
            double lo = x < xn ? x : xn, hi = x < xn ? xn : x, lf = floor(lo);
            int l = (int)lf, h = (int)ceil(hi);
            if (h <= l + 1) {
                double m = 0.5 * (x + xn) - lf;
                a[l] += (float)(d - d * m);
                a[l + 1] += (float)(d * m);
            } else {
                double s = 1 / (hi - lo), f = lo - lf, a0 = 0.5 * s * (1 - f) * (1 - f);
                double k = hi - h + 1, am = 0.5 * s * k * k;
                a[l] += (float)(d * a0);
                if (h == l + 2) a[l + 1] += (float)(d * (1 - a0 - am));
                else {
                    double a1 = s * (1.5 - f), a2 = a1 + (h - l - 3) * s;
                    int c;
                    a[l + 1] += (float)(d * (a1 - a0));
                    for (c = l + 2; c < h - 1; c++) a[c] += (float)(d * s);
                    a[h - 1] += (float)(d * (1 - a2 - am));
                }
                a[h] += (float)(d * am);
            }
            x = xn;
        }
    }
    for (j = ay; j < by; j++) {
        const float *a = acc + (size_t)(j - ay) * (size_t)W;
        float sum = 0;
        for (i = 0; i < W; i++) {
            float c;
            sum += a[i];
            c = fabsf(sum);
            if (c > 0.002f && ax + i >= 0 && ax + i < g->w) dab(g, &b, ax + i, j, c > 1 ? 1 : c);
        }
    }
    free(acc);
}

/* ------------------------------------------------------------------ lines and text: into the mask first */
typedef struct { int x0, y0, x1, y1; } Area;

static void pen(Gfx *g, Area *m, double X0, double Y0, double X1, double Y1, double hw)      /* pixels */
{
    float dx = (float)(X1 - X0), dy = (float)(Y1 - Y0), n = dx * dx + dy * dy, r = (float)hw + 0.5f;
    int ax, ay, bx, by, i, j;
    if (!span(g, (X0 < X1 ? X0 : X1) - r, (Y0 < Y1 ? Y0 : Y1) - r, (X0 > X1 ? X0 : X1) + r, (Y0 > Y1 ? Y0 : Y1) + r,
              &ax, &ay, &bx, &by)) return;
    if (ax < m->x0) m->x0 = ax;
    if (ay < m->y0) m->y0 = ay;
    if (bx > m->x1) m->x1 = bx;
    if (by > m->y1) m->y1 = by;
    for (j = ay; j < by; j++) {
        unsigned char *q = g->mask + (size_t)j * (size_t)g->w;
        float py = (float)(j + 0.5 - Y0);
        for (i = ax; i < bx; i++) {
            float px = (float)(i + 0.5 - X0), t = n > 0 ? cut((px * dx + py * dy) / n) : 0, ex = px - t * dx, ey = py - t * dy;
            float d = ex * ex + ey * ey;
            if (d < r * r) {
                int c = (int)(cut(r - sqrtf(d)) * 255 + 0.5f);
                if (c > q[i]) q[i] = (unsigned char)c;
            }
        }
    }
}

static void ink(Gfx *g, const Area *m, const GfxPaint *p)
{
    Brush b = brush(g, p);
    int i, j;
    for (j = m->y0; j < m->y1; j++) {
        unsigned char *q = g->mask + (size_t)j * (size_t)g->w;
        for (i = m->x0; i < m->x1; i++)
            if (q[i]) { dab(g, &b, i, j, (float)q[i] / 255.0f); q[i] = 0; }
    }
}

void gfx_lines(Gfx *g, const double *xy, int n, int closed, double lw, GfxPaint p)
{
    Area m = { 1 << 30, 1 << 30, 0, 0 };
    double L = lw * g->s;
    int i;
    if (L < 1) { p.a0 *= L; p.a1 *= L; L = 1; }
    for (i = 0; i + 1 < n + (closed ? 1 : 0); i++) {
        const double *a = xy + 2 * i, *b = xy + 2 * ((i + 1) % n);
        pen(g, &m, a[0] * g->s + g->ox, a[1] * g->s + g->oy, b[0] * g->s + g->ox, b[1] * g->s + g->oy, L / 2);
    }
    ink(g, &m, &p);
}

void gfx_seg(Gfx *g, double x0, double y0, double x1, double y1, double lw, GfxPaint p)
{
    double q[4];
    q[0] = x0; q[1] = y0; q[2] = x1; q[3] = y1;
    gfx_lines(g, q, 2, 0, lw, p);
}

static const char *glyph(int font, int ch)
{
    if (ch < 32 || ch > 126) ch = '?';
    return font == GF_SERIF ? FONT_SERIF[ch - 32] : FONT_SANS[ch - 32];
}

double gfx_text_width(int font, double size, const char *s)
{
    int w = 0;
    for (; *s; s++) { const char *q = glyph(font, (unsigned char)*s); w += q[1] - q[0]; }
    return w * size / 21.0;
}

void gfx_text(Gfx *g, int font, double x, double y, double size, double lw, int turn, int where,
              const char *s, GfxPaint p)
{
    Area m = { 1 << 30, 1 << 30, 0, 0 };
    double k = size * g->s / 21.0, L = lw * g->s, X = x * g->s + g->ox, Y = y * g->s + g->oy, at;
    if (size * g->s < 1.2) return;                              /* too small to see */
    if (L < 1) { p.a0 *= 0.35 + 0.65 * L; p.a1 = p.a0; L = 1; }
    at = where == GT_START ? 0 : -gfx_text_width(font, size, s) * g->s * g->tx * (where == GT_MID ? 0.5 : 1.0);
    for (; *s; s++) {
        const char *q = glyph(font, (unsigned char)*s);
        double left = q[0] - 'R', px = 0, py = 0;
        int down = 0;
        const char *c;
        for (c = q + 2; c[0] && c[1]; c += 2) {
            double u, v, qx, qy;
            if (c[0] == ' ') { down = 0; continue; }
            u = at + (c[0] - 'R' - left) * k * g->tx;
            v = (c[1] - 'R' + 1.5) * k;                         /* capitals: -12..9, middle -1.5 */
            if (turn == 90) { qx = X - v; qy = Y + u; }
            else if (turn == -90) { qx = X + v; qy = Y - u; }
            else { qx = X + u; qy = Y + v; }
            if (down) pen(g, &m, px, py, qx, qy, L / 2);
            px = qx; py = qy;
            down = 1;
        }
        at += (q[1] - q[0]) * k * g->tx;
    }
    ink(g, &m, &p);
}
