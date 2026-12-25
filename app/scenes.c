/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 hacha */
/* NULL CHANNEL's pictures: what each channel shows, drawn in screen coordinates into a band of the canvas (gfx.c),
 * then the set's own glass over it (scan lines, a dark rim, a band of noise when worn). #included by app.c, after
 * gfx.c. Colours are 0xRRGGBB here; alpha 0..256. */

/* ------------------------------------------------------------- drawing --- */
#define W 240
#define H 240
static void band_begin(int32_t y0, int32_t h)    /* the canvas as screen rows y0 .. y0+h-1 */
{
    cv_begin(240, (uint32_t)h, C_BLACK);
    cv_oy = -y0;
    cv_y0 = 0;
    cv_y1 = h;
}
static uint16_t c565(uint32_t c) { return RGB((c >> 16) & 255u, (c >> 8) & 255u, c & 255u); }
#define C24(r, g, b) ((uint32_t)(r) << 16 | (uint32_t)(g) << 8 | (uint32_t)(b))   /* a colour, a dark one: so
                                                  * written, the build's check doesn't take it for a register's
                                                  * address (0x40000-0x43fff, 0x50000-0x51fff) */
static uint32_t lerpc(uint32_t a, uint32_t b, int32_t t)   /* t 0..256 */
{
    int32_t k, r = 0;
    if (t < 0)
        t = 0;
    if (t > 256)
        t = 256;
    for (k = 0; k < 24; k += 8) {
        int32_t x = (int32_t)(a >> k & 255u), y = (int32_t)(b >> k & 255u);
        r |= (x + (y - x) * t / 256) << k;
    }
    return (uint32_t)r;
}
static uint32_t grad3(int32_t y, int32_t y0, int32_t y1, uint32_t c1, uint32_t c2, uint32_t c3)   /* stops 0, .6, 1 */
{
    int32_t t = y1 > y0 ? (y - y0) * 256 / (y1 - y0) : 0;
    return t < 154 ? lerpc(c1, c2, t * 256 / 154) : lerpc(c2, c3, (t - 154) * 256 / 102);
}
static inline uint16_t *pxp(int32_t x, int32_t y)
{
    y += cv_oy;
    if ((uint32_t)x >= cv_w || y < cv_y0 || y >= cv_y1)
        return 0;
    return &cv_px[(uint32_t)y * cv_w + (uint32_t)x];
}
static inline void pblend(int32_t x, int32_t y, uint32_t c, int32_t a)
{
    uint16_t *p = pxp(x, y);
    uint32_t bg, r, g, b;
    if (!p)
        return;
    if (a >= 256) {
        *p = swap16(c565(c));
        return;
    }
    bg = swap16(*p);
    r = (bg >> 11) << 3;
    g = ((bg >> 5) & 63u) << 2;
    b = (bg & 31u) << 3;
    r += (int32_t)(((c >> 16) & 255u) - r) * a / 256;
    g += (int32_t)(((c >> 8) & 255u) - g) * a / 256;
    b += (int32_t)((c & 255u) - b) * a / 256;
    *p = swap16(RGB(r, g, b));
}
static void hspan(int32_t x0, int32_t x1, int32_t y, uint32_t c, int32_t a)   /* x0 .. x1-1 */
{
    int32_t x;
    if (y + cv_oy < cv_y0 || y + cv_oy >= cv_y1)
        return;
    if (x0 < 0)
        x0 = 0;
    if (x1 > W)
        x1 = W;
    for (x = x0; x < x1; x++)
        pblend(x, y, c, a);
}
static void rect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c, int32_t a)
{
    int32_t j;
    for (j = y; j < y + h; j++)
        hspan(x, x + w, j, c, a);
}
static void rect_vgrad(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c1, uint32_t c2, int32_t a)
{
    int32_t j;
    for (j = 0; j < h; j++)
        hspan(x, x + w, y + j, lerpc(c1, c2, h > 1 ? j * 256 / (h - 1) : 0), a);
}
static void rect_hgrad(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t c1, uint32_t c2, int32_t a)
{
    int32_t i, j;
    if (y + h + cv_oy <= cv_y0 || y + cv_oy >= cv_y1)
        return;
    for (i = 0; i < w; i++) {
        uint32_t c = lerpc(c1, c2, w > 1 ? i * 256 / (w - 1) : 0);
        for (j = y; j < y + h; j++)
            pblend(x + i, j, c, a);
    }
}
static void dot(float x, float y, int32_t r, uint32_t c, int32_t a)   /* a square of side 2r+1 (a thick line's pen) */
{
    int32_t i, j, cx = (int32_t)(x + 0.5f), cy = (int32_t)(y + 0.5f);
    for (j = -r; j <= r; j++)
        for (i = -r; i <= r; i++)
            pblend(cx + i, cy + j, c, a);
}
static void line_a(float x0, float y0, float x1, float y1, uint32_t c, int32_t a)
{
    float dx = x1 - x0, dy = y1 - y0, n = fm_maxf(fm_fabsf(dx), fm_fabsf(dy));
    int32_t i, k = (int32_t)n + 1;
    for (i = 0; i <= k; i++) {
        float t = (float)i / (float)k;
        pblend((int32_t)(x0 + dx * t + 0.5f), (int32_t)(y0 + dy * t + 0.5f), c, a);
    }
}
static void quad(float x0, float y0, float cx, float cy, float x1, float y1, int32_t r, uint32_t c, int32_t a)
{
    int32_t i, n = 40;
    for (i = 0; i <= n; i++) {
        float t = (float)i / (float)n, u = 1.0f - t;
        float x = u * u * x0 + 2.0f * u * t * cx + t * t * x1, y = u * u * y0 + 2.0f * u * t * cy + t * t * y1;
        if (r)
            dot(x, y, r, c, a);
        else
            pblend((int32_t)(x + 0.5f), (int32_t)(y + 0.5f), c, a);
    }
}
static void ellipse(float cx, float cy, float rx, float ry, uint32_t c, int32_t a)   /* an outline */
{
    int32_t i, n = (int32_t)(4.0f * (rx + ry)) + 8;
    float px = -1e9f, py = -1e9f;
    for (i = 0; i < n; i++) {
        float th = (float)i * (FM_TWO_PI / (float)n);
        float x = (float)(int32_t)(cx + rx * fm_cosf(th) + 0.5f), y = (float)(int32_t)(cy + ry * fm_sinf(th) + 0.5f);
        if (x != px || y != py)
            pblend((int32_t)x, (int32_t)y, c, a);
        px = x;
        py = y;
    }
}
static void ellipse_fill(int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint32_t c, int32_t a)
{
    int32_t j;
    if (rx < 0 || ry < 1)                        /* (nothing to fill) */
        return;
    for (j = -ry; j <= ry; j++) {
        int32_t w = (int32_t)((float)rx * fm_sqrtf(1.0f - (float)(j * j) / (float)(ry * ry)) + 0.5f);
        hspan(cx - w, cx + w + 1, cy + j, c, a);
    }
}
/* a polygon filled row by row (even-odd), each pixel's colour from fn */
typedef uint32_t (*shade_fn)(int32_t x, int32_t y, int32_t *a);
static void poly_fill(const int16_t (*p)[2], int n, int32_t dx, int32_t dy, shade_fn fn)
{
    int32_t y, ymin = 9999, ymax = -9999, i;
    for (i = 0; i < n; i++) {
        if (p[i][1] + dy < ymin)
            ymin = p[i][1] + dy;
        if (p[i][1] + dy > ymax)
            ymax = p[i][1] + dy;
    }
    if (ymin + cv_oy < cv_y0)
        ymin = cv_y0 - cv_oy;
    if (ymax + cv_oy >= cv_y1)
        ymax = cv_y1 - cv_oy - 1;
    for (y = ymin; y <= ymax; y++) {
        int32_t xs[16], m = 0, k, j;
        float fy = (float)y + 0.5f;
        for (i = 0; i < n && m < 16; i++) {
            float ax = (float)(p[i][0] + dx), ay = (float)(p[i][1] + dy);
            float bx = (float)(p[(i + 1) % n][0] + dx), by = (float)(p[(i + 1) % n][1] + dy);
            if ((ay <= fy && by > fy) || (by <= fy && ay > fy))
                xs[m++] = (int32_t)(ax + (fy - ay) * (bx - ax) / (by - ay) + 0.5f);
        }
        for (k = 1; k < m; k++)                  /* in order */
            for (j = k; j > 0 && xs[j - 1] > xs[j]; j--) {
                int32_t t = xs[j];
                xs[j] = xs[j - 1];
                xs[j - 1] = t;
            }
        for (k = 0; k + 1 < m; k += 2) {
            int32_t x;
            for (x = xs[k] < 0 ? 0 : xs[k]; x < xs[k + 1] && x < W; x++) {
                int32_t a = 256;
                uint32_t c = fn(x, y, &a);
                pblend(x, y, c, a);
            }
        }
    }
}

/* the Japanese lines (jp_text.h, made by tools/gen_jp.py): each drawn with its alpha over what is there */
#include "jp_text.h"
static int32_t bits(const uint8_t *d, int32_t w, int32_t h, int32_t asc, int32_t x, int32_t base, uint32_t c,
                    int32_t a)                   /* a line's bitmap (4-bit alpha) at a baseline; returns the end */
{
    int32_t y0 = base - asc, i, j, bpr = (w + 1) / 2;
    if (y0 + h + cv_oy <= cv_y0 || y0 + cv_oy >= cv_y1)
        return x + w;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            uint32_t v = d[j * bpr + i / 2];
            v = (i & 1) ? (v & 15u) : (v >> 4);
            if (v)
                pblend(x + i, y0 + j, c, (int32_t)v * a / 15);
        }
    return x + w;
}
static int32_t jp(int id, int32_t x, int32_t base, uint32_t c, int32_t a)   /* at a baseline, as text is set;
                                                  * returns the end */
{
    return bits(JP_DATA + JP[id].off, JP[id].w, JP[id].h, JP[id].asc, x, base, c, a);
}
static int32_t gl_w(int id)                      /* a line's English gloss: its width (0: none) */
{
    return JP_GL[id] ? GL[JP_GL[id] - 1].w : 0;
}
static int32_t gl(int id, int32_t x, int32_t base, uint32_t c, int32_t a)   /* drawn (none: nothing); returns the
                                                  * end */
{
    int g = JP_GL[id] - 1;
    return g < 0 ? x : bits(GL_DATA + GL[g].off, GL[g].w, GL[g].h, GL[g].asc, x, base, c, a);
}
static int32_t gl_mid(int id, int32_t cx, int32_t base, uint32_t c, int32_t a)   /* centred on cx */
{
    return gl(id, cx - gl_w(id) / 2, base, c, a);
}
static int32_t gl_over(int id, int32_t x, int32_t base, uint32_t c)   /* over the picture: a dark rim round it, its
                                                  * shadow below right (small letters on a bright picture) */
{
    gl(id, x - 1, base, 0x000000u, 90);
    gl(id, x + 1, base, 0x000000u, 90);
    gl(id, x, base - 1, 0x000000u, 90);
    gl(id, x, base + 1, 0x000000u, 120);
    gl(id, x + 1, base + 1, 0x000000u, 150);
    return gl(id, x, base, c, 256);
}
static int32_t jp_mid(int id, int32_t cx, int32_t base, uint32_t c, int32_t a)   /* centred on cx */
{
    return jp(id, cx - JP[id].w / 2, base, c, a);
}
static int32_t jp_num(int zero, uint32_t v, int n, int32_t x, int32_t base, uint32_t c, int32_t a)   /* n digits,
                                                  * full width */
{
    int i;
    char d[8];
    for (i = n - 1; i >= 0; i--) {
        d[i] = (char)(v % 10u);
        v /= 10u;
    }
    for (i = 0; i < n; i++)
        x = jp(zero + d[i], x, base, c, a) + 1;
    return x;
}
static void jp_shadow(int id, int32_t x, int32_t base, uint32_t c)   /* the set's own captions: a shadow under */
{
    jp(id, x + 1, base + 1, 0x000000u, 200);
    jp(id, x, base, c, 256);
}

/* ------------------------------------------------------------- scenes --- */
/* each draws the whole picture; the band clips. t: the picture's time, ms; prog: the programme; s: the hidden state */
typedef struct {
    uint32_t t, now;                             /* (now: the set's, as the morning's clock in the corner keeps) */
    int prog, hour, stuck;                       /* hour: the programme's (0 as drawn, 1 night, 2 morning, 3 the
                                                  * broadcast's end) */
    float lv, lv_frac, lv_mid, lv_sc;            /* the sound's level lately, 0..1 (eased); how far the chart
                                                  * has slid to its next point, 0..1; the chart's middle and
                                                  * scale (px a step; eased, so it doesn't jump) */
    const uint8_t *lv_hist;                      /* the level, a point every 0.8 s: [0] oldest .. [9] now */
    uint32_t bells, rings, ring_ms;              /* the records' bells so far; their rings (a bell or a few close
                                                  * together, a chime); since the last ring began (ms) */
    int32_t in_bar;                              /* the sounds answered since this bar began */
    uint32_t stuck_ms;                           /* how long the fragment has held */
    int load;                                    /* CH 06's loading: how far it has got (0..6) */
    int jet;                                     /* CH 09's fountain: how high its jets (0..5) */
    int door;                                    /* CH 02's wall: its door open */
    int roll;                                    /* CH 62's seats: the credits rolling */
    uint32_t kbar;                               /* CH 03's karaoke: the song's bar now; how far through it (0..1) */
    float kfrac;
    int32_t osd_x;                               /* the programme's line showing (top left): where it ends, 0 if
                                                  * not. What a picture has at that height keeps clear of it, as
                                                  * the morning's clock does of the channel's number */
    int32_t osd_y1;                              /* its last row: 49, or 60 with its English under it */
    const float *s;
} pic_t;
/* a part from x0, rows y0..y1, under the programme's name while it shows (its line: y 30..49, from x 14 to
 * osd_x; to 60 with the English): a picture leaves it out for those seconds */
static int under_name(const pic_t *p, int32_t x0, int32_t y0, int32_t y1)
{
    return p->osd_x && x0 < p->osd_x + 2 && y1 >= 30 && y0 <= p->osd_y1;
}

/* the hours' own: a moon, a thin one; stars wherever the sky is dark; morning's light falling slant */
static void moon(int32_t cx, int32_t cy, int32_t r, int32_t off, uint32_t c)   /* the disc less the same moved by off */
{
    int32_t y;
    ellipse(cx, cy, r + 3, r + 3, c, 36);
    for (y = -r; y <= r; y++) {
        int32_t w = (int32_t)fm_sqrtf((float)(r * r - y * y)), sy = y + off / 3, s2 = r * r - sy * sy;
        if (s2 > 0) {
            int32_t sw = (int32_t)fm_sqrtf((float)s2), s0 = cx + off - sw, s1 = cx + off + sw;
            hspan(cx - w, s0 < cx + w ? s0 : cx + w, cy + y, c, 256);
            if (s1 < cx + w)
                hspan(s1 > cx - w ? s1 : cx - w, cx + w, cy + y, c, 256);
        } else
            hspan(cx - w, cx + w, cy + y, c, 256);
    }
}
static void stars(uint32_t t)
{
    int i;
    for (i = 0; i < 70; i++) {
        int32_t x = (int32_t)((uint32_t)(i * 7919 + 13) % 240u), y = (int32_t)((uint32_t)(i * 104729 + 7) % 140u), a;
        uint16_t *q = pxp(x, y);
        uint32_t c;
        if (!q)
            continue;
        c = swap16(*q);
        if (((c >> 11) << 3) * 77u + (((c >> 5) & 63u) << 2) * 150u + ((c & 31u) << 3) * 29u > 64u * 256u)
            continue;                            /* (only on a dark sky) */
        a = 120 + (int32_t)(fm_sinf((float)t * 0.0011f + (float)i * 2.3f) * 80.0f);
        pblend(x, y, 0xf4f0ffu, a);
        if (i % 9 == 0) {
            pblend(x - 1, y, 0xf4f0ffu, a / 3);
            pblend(x + 1, y, 0xf4f0ffu, a / 3);
            pblend(x, y - 1, 0xf4f0ffu, a / 3);
            pblend(x, y + 1, 0xf4f0ffu, a / 3);
        }
    }
}
/* the morning: a clock in the corner, as the morning's programmes keep (from a little before seven, the
 * programme's own; a minute a minute) */
static uint32_t morning_min(int place, uint32_t now)   /* (its minute of the day) */
{
    return 6u * 60u + 52u + (uint32_t)place * 23u + now / 60000u;
}
static void morning_clock(int place, uint32_t now)   /* (place: its kind's in the channel) */
{
    uint32_t m = morning_min(place, now), hh = m / 60u % 12u, mm = m % 60u;
    int32_t x, i, w = 5 + 2 * 11 + (hh >= 10u || !hh ? 2 * 11 : 11);   /* (each figure given the widest's room:
                                                  * the plate still from minute to minute) */
    hh = hh ? hh : 12u;
    x = 226 - w;                                 /* (to the right, ten to twelve wider) */
    rect(x - 6, 11, w + 12, 17, 0x1a1040u, 110); /* its plate */
    for (i = 0; i < 2; i++) {                    /* a shadow, then the figures */
        uint32_t c = i ? 0xffffffu : 0x1a1040u;
        int32_t o = i ? 0 : 1, xx;
        xx = jp_num(JP_N11_0, hh, hh >= 10u ? 2 : 1, x + o, 24 + o, c, i ? 256 : 180);
        rect(xx + 1, 17 + o, 2, 2, c, i ? 256 : 180);
        rect(xx + 1, 21 + o, 2, 2, c, i ? 256 : 180);
        jp_num(JP_N11_0, mm, 2, xx + 5, 24 + o, c, i ? 256 : 180);
    }
}

static void rays(uint32_t t)
{
    int32_t y, k;
    float br = 0.75f + 0.25f * fm_sinf((float)t * 0.0004f);
    for (k = 0; k < 3; k++) {
        int32_t x0 = 20 + k * 64, w = 16 + k * 8, a = (int32_t)((float)(32 - k * 6) * br);
        for (y = 0; y < 240; y++) {
            int32_t xc = x0 + y * 2 / 3, f = a * (260 - y) / 260;
            if (pxp(0, y))
                hspan(xc - w / 2, xc + w / 2, y, 0xffe2b4u, f);
        }
    }
}

static void glint(float x, float y, int32_t r, uint32_t ms, uint32_t c)   /* a bell: a glint, four points, gone
                                                  * in 0.7 s */
{
    int32_t i, a;
    if (ms >= 700u)
        return;
    a = (int32_t)(700u - ms) * 256 / 700;
    r = r * (int32_t)(1400u - ms) / 1400;
    dot(x, y, 1, c, a * 3 / 4);          /* a bright middle, the points thinning out */
    for (i = -r; i <= r; i++) {
        int32_t f = a * (r + 1 - (i < 0 ? -i : i)) / (r + 1);
        f = f + (a - f) / 2;
        pblend((int32_t)x + i, (int32_t)y, c, f);
        if (i)
            pblend((int32_t)x, (int32_t)y + i, c, f);
    }
}

/* the morning's commercials. A pedestal in a light, nothing on it: what is new, and that it was what you wanted */
static void cm_pedestal(uint32_t ms)
{
    static const int8_t SP[5][3] = {{-30, -14, 0}, {26, -22, 5}, {4, -34, 9}, {-12, -4, 3}, {38, -6, 7}};
    int32_t y, x, i, a;
    float sw = (float)(ms % 2600u) * (1.0f / 2600.0f) * 200.0f - 40.0f;   /* the light passing, left to right */
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0xffd2e6u, 0xfff6f2u, 0xc9b6ffu), 256);
    for (y = 0; y < 206; y++) {                  /* the spotlight from above */
        int32_t w = 14 + y * 46 / 206;
        hspan(120 - w, 120 + w, y, 0xffffffu, 46 + y * 30 / 206);
    }
    ellipse_fill(120, 206, 70, 12, 0xb7a3e6u, 120);   /* its pool on the floor */
    for (x = -44; x <= 44; x++) {                /* the pedestal: lit from the left; the light passes over it */
        float u = (float)x / 44.0f, sh = 0.5f + 0.5f * fm_cosf((u + 0.35f) * 1.6f);
        float d = (float)(x + 120) - sw - (float)(158 - 180) * 0.4f;
        uint32_t c = lerpc(0xc9bce0u, 0xffffffu, (int32_t)(sh * 256.0f));
        rect(120 + x, 158, 1, 46, c, 256);
        if (d > -10.0f && d < 10.0f)
            rect(120 + x, 158, 1, 46, 0xffffffu, (int32_t)((10.0f - fm_fabsf(d)) * 14.0f));
    }
    ellipse_fill(120, 204, 44, 8, 0xc9bce0u, 256);
    for (x = -44; x <= 44; x++) {                /* (the bottom's edge, shaded as the side) */
        float u = (float)x / 44.0f, sh = 0.5f + 0.5f * fm_cosf((u + 0.35f) * 1.6f);
        int32_t h = (int32_t)(8.0f * fm_sqrtf(1.0f - u * u));
        rect(120 + x, 204, 1, h, lerpc(0xc9bce0u, 0xffffffu, (int32_t)(sh * 256.0f)), 256);
    }
    ellipse_fill(120, 158, 44, 9, 0xfffaffu, 256);   /* its top: empty */
    ellipse(120.0f, 158.0f, 44.0f, 9.0f, 0xd8c8ecu, 256);
    for (i = 0; i < 5; i++)                      /* above it, glints: something there, or not */
        glint(120.0f + (float)SP[i][0], 150.0f + (float)SP[i][1], 7, (ms + (uint32_t)SP[i][2] * 160u) % 1500u, 0xff8fc4u);
    if (ms > 400u) {                             /* what is new */
        a = ms < 650u ? (int32_t)(ms - 400u) * 256 / 250 : 256;
        jp_mid(JP_CM_NEW, 122, 72, 0x8a2a6au, a / 2);
        jp_mid(JP_CM_NEW, 120, 70, 0xff3a7au, a);
    }
    if (ms > 1600u) {                            /* the badge, popping */
        float q = (float)(ms - 1600u) * (1.0f / 180.0f), r = q < 1.0f ? q * 21.0f : 18.0f + 3.0f * fm_maxf(0.0f, 1.0f - (q - 1.0f));
        if (r >= 1.0f)
            ellipse_fill(190, 110, (int32_t)r, (int32_t)r, 0xffd23au, 256);
        if (q >= 1.0f)
            jp_mid(JP_CM_BADGE, 190, 114, 0xe0285au, 256);
    }
    if (ms > 4300u) {                            /* and that it was what you wanted */
        a = ms < 4700u ? (int32_t)(ms - 4300u) * 256 / 400 : 256;
        jp_mid(JP_CM_LINE, 120, 232, 0x5a3a8au, a);
    }
}

static int32_t cm_in(uint32_t ms, uint32_t at, uint32_t len)   /* 0 .. 256 from at, over len (ms) */
{
    return ms <= at ? 0 : ms >= at + len ? 256 : (int32_t)(ms - at) * 256 / (int32_t)len;
}

/* a sphere, floating: smoother still, and that it never changes */
static void cm_sphere(uint32_t ms)
{
    const int32_t R = 38;
    int32_t y, r, i, a;
    float cy = 112.0f + 5.0f * fm_sinf((float)ms * 0.0021f);
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0xe6eeffu, 0xfdf8ffu, 0xd6c6f6u), 256);
    for (y = 186; y < H; y += 6)                 /* the floor's sheen */
        hspan(0, W, y, 0xffffffu, 60);
    for (i = 0; i < 2; i++) {                    /* rings spreading from under it */
        float q = (float)((ms + (uint32_t)i * 1100u) % 2200u) * (1.0f / 2200.0f);
        ellipse(120.0f, 196.0f, 20.0f + q * 70.0f, 4.0f + q * 12.0f, 0xffffffu, (int32_t)((1.0f - q) * 180.0f));
    }
    ellipse_fill(120, 196, 30 - (int32_t)(cy - 112.0f), 5, 0x8a7ab8u, 80);
    for (r = R; r >= 2; r -= 2) {                /* lit from the upper left */
        int32_t off = (R - r) * 9 / 20;
        ellipse_fill(120 - off, (int32_t)cy - off, r, r, lerpc(0x9283e6u, 0xffffffu, (R - r) * 256 / R), 256);
    }
    ellipse(120.0f, cy, (float)R, (float)R, 0xffffffu, 110);
    glint(104.0f, cy - 18.0f, 8, ms % 1800u, 0xffffffu);
    a = cm_in(ms, 400u, 250u);
    if (a) {
        jp_mid(JP_CM_SMOOTH, 122, 52, 0xb8a8e8u, a / 2);
        jp_mid(JP_CM_SMOOTH, 120, 50, 0x5a3ab8u, a);
    }
    if (ms > 1600u) {                            /* the badge */
        rect(166, 64, 60, 20, 0xe0285au, 256);
        jp_mid(JP_CM_LIMIT, 196, 79, 0xffe14au, 256);
    }
    a = cm_in(ms, 4300u, 400u);
    if (a)
        jp_mid(JP_CM_SAME, 120, 232, 0x4a3a8au, a);
}

/* a window onto a morning: every day new, and nothing to do */
static void cm_window(uint32_t ms)
{
    int32_t y, x, i, a;
    float t = (float)ms * 0.001f;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0xfff3e6u, 0xfbe4d2u, 0xeccbb8u), 256);
    for (y = 52; y < 168; y++)                   /* the sky */
        hspan(44, 196, y, lerpc(0x86c2ffu, 0xeaf5ffu, (y - 52) * 256 / 116), 256);
    for (i = 0; i < 2; i++) {                    /* its clouds, drifting */
        int32_t cx = 40 + (int32_t)((float)(i * 90) + t * 9.0f) % 190, cyy = 78 + i * 34, k;
        for (k = 0; k < 3; k++)
            ellipse_fill(cx + k * 11, cyy - (k % 2) * 5, 14, 8, 0xffffffu, 220);
    }
    rect(40, 48, 160, 4, 0xffffffu, 256);        /* the frame */
    rect(40, 168, 160, 4, 0xffffffu, 256);
    rect(40, 48, 4, 124, 0xffffffu, 256);
    rect(196, 48, 4, 124, 0xffffffu, 256);
    rect(118, 52, 4, 116, 0xffffffu, 256);
    rect(44, 108, 152, 3, 0xffffffu, 256);
    for (x = 0; x < 34; x++) {                   /* the curtains, a breath of air in them */
        int32_t sw = (int32_t)(3.0f * fm_sinf(t * 1.3f + (float)x * 0.15f) * (float)x / 34.0f);
        uint32_t c = x % 6 < 3 ? 0xffc6d6u : 0xffd8e4u;
        rect(x + sw, 40, 1, 150, c, 230);
        rect(239 - x - sw, 40, 1, 150, c, 230);
    }
    for (y = 176; y < H; y++) {                  /* the light on the floor */
        int32_t x0 = 70 + (y - 176) * 3 / 4;
        hspan(x0, x0 + 110, y, 0xfff8e0u, 70);
    }
    a = cm_in(ms, 400u, 250u);
    if (a) {
        jp_mid(JP_CM_DAYS, 122, 33, 0xf0b0c0u, a / 2);
        jp_mid(JP_CM_DAYS, 120, 31, 0xd8507au, a);
    }
    if (ms > 1600u) {                            /* the badge */
        rect(160, 182, 68, 20, 0xffd23au, 256);
        jp_mid(JP_CM_SALE, 194, 197, 0xe0285au, 256);
    }
    a = cm_in(ms, 4300u, 400u);
    if (a)
        jp_mid(JP_CM_NOTHING, 120, 232, 0x7a4a5au, a);
}

/* the night: between records, the station's name; a tower sending out to no one */
static void ident_tower(uint32_t ms)
{
    int32_t y, i, a;
    const float tx = 120.0f, ty = 122.0f;         /* the mast's top */
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x06040fu, 0x120a2au, 0x24123eu), 256);
    for (i = 0; i < 3; i++) {                    /* its waves, going out */
        float q = (float)((ms + (uint32_t)i * 900u) % 2700u) * (1.0f / 2700.0f);
        ellipse(tx, ty, 8.0f + q * 120.0f, 8.0f + q * 120.0f, 0x7ef0ffu, (int32_t)((1.0f - q) * (1.0f - q) * 170.0f));
    }
    for (y = (int32_t)ty; y < 214; y++) {        /* the tower: a lattice, narrowing */
        float u = (float)(y - (int32_t)ty) / (214.0f - ty);
        int32_t w = (int32_t)(2.0f + u * 30.0f);
        hspan(120 - w, 120 - w + 2, y, 0x6a58a8u, 256);
        hspan(120 + w - 2, 120 + w, y, 0x6a58a8u, 256);
    }
    for (i = 0; i < 6; i++) {                    /* its braces */
        float y0 = ty + 6.0f + (float)i * 14.5f, y1 = y0 + 14.5f;
        float w0 = 2.0f + (y0 - ty) / (214.0f - ty) * 30.0f, w1 = 2.0f + (y1 - ty) / (214.0f - ty) * 30.0f;
        line_a(120.0f - w0, y0, 120.0f + w1, y1, 0x6a58a8u, 256);
        line_a(120.0f + w0, y0, 120.0f - w1, y1, 0x6a58a8u, 256);
    }
    rect(0, 214, W, 26, 0x0a0618u, 256);
    a = 90 + (int32_t)(80.0f * (0.5f + 0.5f * fm_sinf((float)ms * 0.0026f)));   /* its light, breathing */
    dot(tx, ty - 2.0f, 1, 0xff5a7au, a);
    a = cm_in(ms, 300u, 700u);
    if (a) {
        jp_mid(JP_TITLE, 121, 71, 0x3a1f6bu, a);
        jp_mid(JP_TITLE, 120, 70, 0xff9ad5u, a);
    }
    a = cm_in(ms, 1300u, 700u);
    if (a)
        jp_mid(JP_SUB, 120, 93, 0x7ef0ffu, a);
}

/* the night: between records, the station's name; an orbit turning slowly about nothing */
static void ident_orbit(uint32_t ms)
{
    int32_t y, a;
    float t = (float)ms * 0.001f, an = t * 0.45f, q;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x06040fu, 0x150c30u, 0x2c1652u), 256);
    a = cm_in(ms, 0u, 900u);
    ellipse(120.0f, 100.0f, 74.0f, 74.0f * fm_fabsf(fm_cosf(an)), 0x7ef0ffu, a * 100 / 256);
    ellipse(120.0f, 100.0f, 74.0f * fm_fabsf(fm_sinf(an * 0.7f + 0.8f)), 74.0f, 0xb9a4ffu, a * 80 / 256);
    q = t * 1.1f;                                /* something going round it */
    dot(120.0f + 74.0f * fm_cosf(q), 100.0f + 74.0f * fm_fabsf(fm_cosf(an)) * fm_sinf(q), 1, 0xffffffu, a);
    a = cm_in(ms, 300u, 700u);
    if (a) {
        jp_mid(JP_TITLE, 121, 107, 0x3a1f6bu, a);
        jp_mid(JP_TITLE, 120, 106, 0xff9ad5u, a);
    }
    a = cm_in(ms, 1300u, 700u);
    if (a)
        jp_mid(JP_SUB, 120, 130, 0x7ef0ffu, a);
}

static void pic_ident(uint32_t ms, int kind)
{
    if (kind)
        ident_tower(ms);
    else
        ident_orbit(ms);
}

/* the morning: the day's weather. Morning, noon and night; the last a weather of its own */
static void fc_icon(int w, int32_t cx, int32_t cy, uint32_t ms)
{
    int32_t i, y;
    float t = (float)ms * 0.001f;
    if (w == 0) {                                /* fine: a sun, its rays turning */
        ellipse_fill(cx, cy, 10, 10, 0xffd84au, 256);
        for (i = 0; i < 8; i++) {
            float a = t * 0.6f + (float)i * 0.785f, c = fm_cosf(a), sn = fm_sinf(a);
            line_a((float)cx + c * 13.0f, (float)cy + sn * 13.0f, (float)cx + c * 18.0f, (float)cy + sn * 18.0f,
                   0xffd84au, 220);
        }
    } else if (w == 1 || w == 2) {               /* cloud; rain under it */
        int32_t dx = (int32_t)(2.0f * fm_sinf(t * 0.9f));
        uint32_t c = w == 1 ? 0xf2f5ffu : 0xc6cde6u;
        ellipse_fill(cx - 7 + dx, cy + 2, 9, 7, c, 256);
        ellipse_fill(cx + 1 + dx, cy - 3, 10, 9, c, 256);
        ellipse_fill(cx + 9 + dx, cy + 3, 8, 6, c, 256);
        if (w == 2)
            for (i = 0; i < 5; i++) {
                float q = (float)((ms + (uint32_t)i * 230u) % 700u) * (1.0f / 700.0f);
                float x = (float)(cx - 10 + i * 5), y0 = (float)cy + 10.0f + q * 12.0f;
                line_a(x, y0, x - 1.5f, y0 + 4.0f, 0x9ad8ffu, (int32_t)((1.0f - q) * 230.0f));
            }
    } else if (w == 3) {                         /* still: a moon (a crescent, row by row: nothing painted over
                                                  * the panel) */
        for (y = -11; y <= 11; y++) {
            int32_t a = 0, b = 0, dy = y + 4;
            while ((a + 1) * (a + 1) + y * y <= 121)
                a++;
            if (dy >= -10 && dy <= 10)
                while ((b + 1) * (b + 1) + dy * dy <= 100)
                    b++;
            if (dy < -10 || dy > 10 || cx + 6 - b > cx + a)
                hspan(cx - a, cx + a + 1, cy + y, 0xfff1b0u, 256);
            else {
                hspan(cx - a, cx + 6 - b, cy + y, 0xfff1b0u, 256);
                hspan(cx + 6 + b + 1, cx + a + 1, cy + y, 0xfff1b0u, 256);
            }
        }
    } else if (w == 4) {                         /* fond: a sun of bands, setting */
        for (y = -11; y <= 3; y++) {
            int32_t hw = 0;
            while ((hw + 1) * (hw + 1) + y * y <= 121)
                hw++;
            if (y > -3 && (y + 12) % 3 == 0)
                continue;
            hspan(cx - hw, cx + hw + 1, cy + y, lerpc(0xffd06au, 0xff4fa0u, (y + 11) * 256 / 15), 256);
        }
    } else {                                     /* far: a star, now and then */
        dot((float)cx, (float)cy, 1, 0xe8f0ffu, 200);
        glint((float)cx, (float)cy, 9, ms % 1900u, 0xffffffu);
    }
}
static void cm_forecast(uint32_t ms, uint32_t seed)
{
    static const int FW[6] = {JP_FC_W0, JP_FC_W1, JP_FC_W2, JP_FC_W3, JP_FC_W4, JP_FC_W5};
    static const int FT[3] = {JP_FC_AM, JP_FC_NOON, JP_FC_EVE};
    const uint32_t BG = 0x16348fu;
    int32_t y, i, a, tw, x0;
    uint32_t h = seed * 2654435761u;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x0a2a8au, 0x3466d4u, 0x7a5ad0u), 256);
    a = cm_in(ms, 150u, 300u);
    if (a) {
        jp_mid(JP_FC_TITLE, 121, 71, 0x061a5au, a);
        jp_mid(JP_FC_TITLE, 120, 70, 0xffffffu, a);
        rect(40, 77, 160, 1, 0xffe58fu, a * 3 / 4);
    }
    for (i = 0; i < 3; i++) {
        int32_t px = 12 + i * 76, cx = px + 32;
        int w = i < 2 ? (int)(h >> (8 + 4 * i) & 3u) % 3 : 3 + (int)((h >> 20) % 3u);
        uint32_t tmp = 17u + (h >> (12 + 3 * i) & 7u) + (i == 1 ? 4u : 0u) - (i == 2 ? 5u : 0u);
        a = cm_in(ms, 500u + (uint32_t)i * 260u, 260u);
        if (!a)
            continue;
        rect(px, 86, 64, 112, BG, a * 7 / 8);
        rect(px, 86, 64, 1, 0x8fb0ffu, a);
        rect(px, 197, 64, 1, 0x8fb0ffu, a);
        jp_mid(FT[i], cx, 101, 0xffe58fu, a);
        if (a == 256)
            fc_icon(w, cx, 130, ms);
        jp_mid(FW[w], cx, 166, 0xffffffu, a);
        x0 = jp_num(JP_N15_0, tmp, 2, cx - 20, 189, 0xffffffu, a);
        jp(JP_FC_DEG, x0, 189, 0xdfe8ffu, a);
    }
    rect(0, 208, W, 18, 0x08164au, 256);
    tw = JP[JP_FC_TICK].w + 24;                  /* (its spaces at the end are not in the image: a gap) */
    x0 = W - (int32_t)((ms * 30u / 1000u) % (uint32_t)tw);
    jp(JP_FC_TICK, x0, 221, 0xffe58fu, 256);
    jp(JP_FC_TICK, x0 - tw, 221, 0xffe58fu, 256);   /* (the one before, still going: no gap at the turn) */
}

static void pic_cm(uint32_t ms, int kind, uint32_t seed)
{
    if (kind == 3)
        cm_forecast(ms, seed);
    else if (kind == 1)
        cm_sphere(ms);
    else if (kind == 2)
        cm_window(ms);
    else
        cm_pedestal(ms);
}

/* CH 03: a song that stays. A dusk, a sun in bands, a floor that runs (to and fro, while a fragment holds), a statue */
#include "bust.h"
/* the statue (bust.h): its light coloured marble, cool in its shade, then the dusk over it (pink on its top, its foot
 * sunk in the dark) */
static void bust_draw(int32_t ox, int32_t oy, uint32_t rim, int32_t rim_a)   /* rim: the light on its edge toward
                                                  * the sun (0: none) */
{
    static const uint32_t RAMP[4][2] = {{0, 0x3c2c5cu}, {5, 0x6e5f8fu}, {11, 0xd8cdefu}, {15, 0xfff3fbu}};
    uint32_t col[16];
    int32_t y, i, k;
    for (i = 0, k = 0; i < 16; i++) {
        while (k < 2 && (int32_t)RAMP[k + 1][0] < i)
            k++;
        col[i] = lerpc(RAMP[k][1], RAMP[k + 1][1],
                       (i - (int32_t)RAMP[k][0]) * 256 / (int32_t)(RAMP[k + 1][0] - RAMP[k][0]));
    }
    for (y = -3; y <= 3; y++) {                  /* its shadow on the floor, soft at the ends */
        int32_t w = (int32_t)(44.0f * fm_sqrtf(1.0f - (float)(y * y) / 16.0f));
        for (i = -w; i <= w; i++) {
            int32_t a = 150 - 150 * i * i / (w * w + 1) - 12 * (y < 0 ? -y : y);
            if (a > 0)                           /* (its ends: nothing, not lighter) */
                pblend(ox + 50 + i, oy + BUST_H - 1 + y, 0x07020fu, a);
        }
    }
    for (y = 0; y < BUST_H; y++) {
        int32_t sy = oy + y, x, v = (sy - 68) * 256 / 140, sa;
        const uint8_t *px = BUST_PX + BUST_ROW[y].at;
        uint32_t sh;
        if (sy + cv_oy < cv_y0 || sy + cv_oy >= cv_y1)
            continue;
        sh = lerpc(0xffbedcu, 0x280a46u, v);
        sa = 90 + 25 * (v < 0 ? 0 : v > 256 ? 256 : v) / 256;
        for (x = 0; x < BUST_ROW[y].n; x++) {
            uint32_t b = px[x], a = b >> 4;
            if (a)
                pblend(ox + BUST_ROW[y].x0 + x, sy, lerpc(col[b & 15u], sh, sa), a >= 3 ? 256 : (int32_t)a * 85);
        }
        if (rim_a > 0) {                         /* the edge toward the sun: its last pixels lit, less lower down */
            int32_t e = BUST_ROW[y].n - 1, ra = rim_a * (BUST_H - y / 2) / BUST_H;
            while (e >= 0 && (px[e] >> 4) < 3)
                e--;
            for (x = 0; x < 3 && e - x >= 0 && (px[e - x] >> 4) >= 3; x++)
                pblend(ox + BUST_ROW[y].x0 + e - x, sy, rim, ra * (3 - x) / 3);
        }
    }
}
/* where the sun stands (its middle; the floor's lines meet under it), where the statue's nose is */
#define SG_SX 146
#define SG_NX 90
static void floor_line(float x0, float y0, float x1, float y1, uint32_t c, int32_t a)   /* (only its part on the
                                                  * screen) */
{
    float t = 1.0f;
    if (x0 < 0.0f || x0 > (float)(W - 1))
        return;
    if (x1 < 0.0f)
        t = (0.0f - x0) / (x1 - x0);
    else if (x1 > (float)(W - 1))
        t = ((float)(W - 1) - x0) / (x1 - x0);
    line_a(x0, y0, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, c, a);
}
static void pic_song(const pic_t *p)
{
    const int32_t hz = 142, sx = SG_SX;
    int32_t y, i;
    float ph;
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, 0x160828u, 0x7a2d7cu, 0xff9a8au), 256);
    if (p->hour == 1)                            /* night: a moon instead */
        moon(150, 50, 18, 9, 0xf4ecffu);
    else
    for (y = hz - 50; y < hz; y++) {             /* the sun: its top half, cut in bands toward the horizon (at
                                                  * the broadcast's end, set: a sliver) */
        int32_t dy = (p->hour == 3 ? hz + 22 : hz - 6) - y, w;
        if (dy < 0 || dy > 44)
            continue;
        w = (int32_t)fm_sqrtf((float)(44 * 44 - dy * dy));
        hspan(sx - w, sx + w, y, lerpc(0xffe58fu, 0xff5fa8u, (y - 70) * 256 / (hz - 70)), 256);
    }
    for (i = 0; i < 6 && p->hour != 1; i++) {
        int32_t yb = hz - 28 + i * 5, hb = 1 + (i * 6) / 10;
        for (y = yb; y < yb + hb; y++)
            hspan(sx - 56, sx + 56, y, grad3(y, 0, hz, 0x160828u, 0x7a2d7cu, 0xff9a8au), 256);
    }
    for (y = hz; y < H; y++)                     /* the floor: lit a little toward the horizon, by the sky */
        hspan(0, W, y, lerpc(p->hour == 1 ? 0x1c0c34u : 0x3a1246u, C24(0x0e, 0x04, 0x18), (y - hz) * 256 / 46), 256);
    if (p->stuck)
        ph = (float)(p->stuck_ms % 250u) / 250.0f;
    else
        ph = (float)(p->t % 2857u) / 2857.0f;    /* 0.35 a second */
    if (p->hour != 1)                            /* the sun on the floor: streaks under it, running with the floor,
                                                  * narrower and fainter coming near (at the end, faint) */
        for (i = 0; i < 20; i++) {
            float z = ((float)i + ph * 2.0f) / 24.0f;
            int32_t yy = hz + 1 + (int32_t)(fm_powf(z, 2.2f) * (float)(H - hz)), w = 34 - (int32_t)(z * 50.0f);
            int32_t a = (int32_t)((1.0f - z * 1.1f) * (p->hour == 3 ? 90.0f : 170.0f));
            uint32_t c = lerpc(0xffc890u, 0xff4f9au, (int32_t)(z * 300.0f));
            if (w > 0 && a > 0) {                /* (two rows: one would hide in a scanline) */
                hspan(sx - w, sx + w, yy, c, a);
                hspan(sx - w + 2, sx + w - 2, yy + 1, c, a * 3 / 4);
            }
        }
    for (i = 0; i < 12; i++) {                   /* (fading into the distance: no band of lines at the horizon) */
        float z = ((float)i + ph) / 12.0f;
        int32_t a = z < 0.3f ? (int32_t)(192.0f * z / 0.3f) : 192;
        if (a > 8) {
            int32_t yy = hz + (int32_t)(fm_powf(z, 2.2f) * (float)(H - hz));
            hspan(0, W, yy, 0x7ef0ffu, a);
            if (z > 0.45f)                       /* (near: a glow under it) */
                hspan(0, W, yy + 1, 0x7ef0ffu, (int32_t)((z - 0.45f) * 120.0f));
        }
    }
    for (i = -14; i <= 14; i++) {                /* (faint where they crowd, near the horizon) */
        const float k = 8.0f / (float)(H - hz);
        float x0 = (float)(sx + i * 4), x1 = (float)(sx + i * 40), xm = x0 + (x1 - x0) * k;
        floor_line(x0, (float)hz, xm, (float)hz + 8.0f, 0xff9ad5u, 45);
        floor_line(xm, (float)hz + 8.0f, x1, (float)H, 0xff9ad5u, 140);
    }
    hspan(0, W, hz, 0xffb0c8u, p->hour == 1 ? 90 : 170);   /* the horizon, lit */
    bust_draw(SG_NX - BUST_NOSE_X, 122 - BUST_NOSE_Y, p->hour == 1 ? 0xc8dcffu : 0xffb48cu,
              p->hour == 1 ? 90 : p->hour == 3 ? 70 : 150);   /* (the sun's light on its edge; the moon's; the
                                                  * afterglow's) */
    glint(p->hour == 1 ? 158.0f : (float)(p->hour == 3 ? sx : sx + 34), p->hour == 1 ? 40.0f : p->hour == 3 ? 123.0f :
          104.0f, 11, p->ring_ms, 0xfffaf0u);   /* (a bell: on the sun, the moon) */
}

/* CH 06: layers in a haze. Windows nobody opened drift over a pale sky, see-through */
static void pic_haze(const pic_t *p)
{
    static const struct {
        int16_t x, y, w, h, title;
    } WIN[4] = {{18, 30, 120, 90, JP_W_UNTITLED}, {90, 70, 130, 96, JP_W_LOOP}, {40, 120, 140, 84, JP_W_SKY},
                {110, 22, 100, 70, JP_W_MEMO}};
    float t = (float)p->t * 0.001f;
    int32_t y, i;
    for (y = 0; y < H; y++)
        hspan(0, W, y, p->hour == 1 ? grad3(y, 0, H, 0x06061au, 0x2b2350u, 0x4a3f8au) :
                                      grad3(y, 0, H, 0x2b2350u, 0x8d7bd6u, 0x9fe8f2u), 256);
    for (i = 0; i < 4; i++) {
        int32_t ox = (int32_t)(fm_sinf(t * 0.11f + (float)i * 2.0f) * 14.0f) + (p->prog * 7 % 20);
        int32_t oy = (int32_t)(fm_cosf(t * 0.07f + (float)i) * 8.0f);
        int32_t X = WIN[i].x + ox, Y = WIN[i].y + oy, ww = WIN[i].w, wh = WIN[i].h;
        const int32_t a = 158;                   /* .62 */
        rect(X, Y, ww, wh, 0xc9c3d6u, a);
        rect_hgrad(X + 2, Y + 2, ww - 4, 11, 0x3a2a8cu, 0xd47ad8u, a);
        if (!under_name(p, X + 5, Y + 1, Y + 13))   /* (a title under the programme's name waits) */
            jp(WIN[i].title, X + 5, Y + 11, 0xffffffu, a);
        rect(X + ww - 12, Y + 4, 8, 7, 0xc9c3d6u, a);
        rect_vgrad(X + 4, Y + 16, ww - 8, wh - 20, i & 1 ? 0x7ef0ffu : 0xff9ad5u, 0x2b1a4au, a);
    }
}

/* CH 09: a shop far off. Skylights, a chequered floor, palms in pots, a fountain whose water stands still; the mist
 * as far as the distance */
static void palm(float px, float py)
{
    int k;
    quad(px, py, px + 6, py - 40, px + 2, py - 70, 2, 0x6a8f8cu, 256);
    for (k = 0; k < 6; k++) {
        float a = -FM_PI / 2.0f + ((float)k - 2.5f) * 0.55f, ca = fm_cosf(a), sa = fm_sinf(a);
        quad(px + 2, py - 70, px + 2 + ca * 22, py - 70 + sa * 14 - 6, px + 2 + ca * 36, py - 62 + fm_fabsf(ca) * 12, 1,
             0x4f8b84u, 256);
    }
    rect((int32_t)px - 10, (int32_t)py - 2, 24, 12, 0xd9a7c7u, 256);
}
static void pic_mall(const pic_t *p)
{
    static const int16_t PIL[4][2] = {{14, 40}, {48, 30}, {176, 30}, {208, 40}};
    int32_t y, i, r, c;
    float d = p->s[2];
    for (y = 0; y < 150; y++)
        hspan(0, W, y, grad3(y, 0, 150, 0xfff1e6u, 0xffc9dfu, 0xe8b7e0u), 256);
    const int shut = p->hour == 3;               /* (at the broadcast's end the mall has closed: the dark in the
                                                  * skylights, a shutter half down, the lights low) */
    for (i = 0; i < 5; i++)                      /* the skylights (at night, the dark) */
        rect(40 + i * 34, 8, 28, 22, p->hour & 1 ? 0x0a0a24u : 0xffffffu, p->hour & 1 ? 256 : 141);
    if (shut) {
        rect(76, 44, 88, 106, 0x6a5878u, 256);   /* the shop behind, its light off */
        for (y = 44; y < 112; y += 4) {          /* the shutter's slats */
            rect(78, y, 84, 3, 0xd8cce0u, 256);
            rect(78, y + 3, 84, 1, 0xa898b8u, 256);
        }
        rect(78, 112, 84, 3, 0x8a7a9au, 256);
        rect(76, 44, 2, 106, 0xc0b0cau, 256);
        rect(162, 44, 2, 106, 0xc0b0cau, 256);
    }
    for (r = 0; r < 9; r++) {                    /* the floor: its squares' sides meeting far off in the middle,
                                                  * to the edges */
        int32_t y0 = 150 + (int32_t)(fm_powf((float)r / 9.0f, 1.8f) * 90.0f);
        int32_t y1 = 150 + (int32_t)(fm_powf((float)(r + 1) / 9.0f, 1.8f) * 90.0f);
        for (y = y0; y <= y1 && y < H; y++) {
            float w = (float)(y - 132) * 0.44f;
            int32_t n = (int32_t)(120.0f / w) + 1;
            for (c = -n; c < n; c++)
                hspan(120 + (int32_t)((float)c * w), 120 + (int32_t)((float)(c + 1) * w), y,
                      (r + c) & 1 ? 0xf0c6dcu : 0xfff7fbu, 256);
        }
    }
    for (i = 0; i < 4; i++)
        rect_hgrad(PIL[i][0], 40, PIL[i][1] / 2, 120, 0xe9c6dcu, 0xfffafcu, 256);
    palm(70, 150);
    palm(170, 150);
    ellipse_fill(120, 168, 40, 9, 0xbfe9eeu, 256);
    {                                            /* the water stands still; at the chime it rises a little and
                                                  * settles, three seconds and a half */
        float f = p->ring_ms < 3500u ? fm_sinf(FM_PI * (float)p->ring_ms * (1.0f / 3500.0f)) : 0.0f;
        for (i = -2; i <= 2; i++)
            quad(120, 166, 120 + (float)i * 10, 118.0f - 16.0f * f, 120 + (float)i * (20.0f + 4.0f * f), 164, 1,
                 0x7ef0ffu, 230);
    }
    for (y = 0; y < H; y++)                      /* the mist */
        hspan(0, W, y, lerpc(0xfff0fau, 0xffdcf0u, y * 256 / H),
              (int32_t)(256.0f * ((0.15f + d * 0.35f) + ((0.05f + d * 0.2f) - (0.15f + d * 0.35f)) * (float)y / (float)H)));
    if (shut)
        for (y = 0; y < H; y++)
            hspan(0, W, y, 0x1a1030u, 70 + y * 40 / H);
}

/* CH 12: a company that is not. A globe turning, its name, graphs of nothing, a ticker that reassures */
static void pic_corp(const pic_t *p)
{
    const float cx = 120, cy = 92, r = 50;
    float t = (float)p->t * 0.001f, a = t * 0.5f;
    int32_t y, k, i, tw, x0;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x06071cu, 0x1c1450u, 0x3a1f6bu), 256);
    ellipse(cx, cy, r, r, 0x7ef0ffu, 218);
    for (k = 0; k < 6; k++)
        ellipse(cx, cy, fm_fabsf(fm_cosf(a + (float)k * FM_PI / 6.0f)) * r, r, 0x7ef0ffu, 218);
    for (k = -2; k <= 2; k++) {
        float yy = cy + (float)k * r / 3.0f, ww = fm_sqrtf(r * r - ((float)k * r / 3.0f) * ((float)k * r / 3.0f));
        ellipse(cx, yy, ww, ww * 0.18f, 0x7ef0ffu, 218);
    }
    glint(cx + 30.0f, cy - 34.0f, 9, p->ring_ms, 0xfffaf0u);   /* (a bell) */
    jp_mid(JP_COMPANY, 120, (int32_t)(cy + r) + 20, 0xff9ad5u, 256);
    for (i = 0; i < 7; i++) {                    /* the figures: they breathe with the sound */
        float sh = (fm_sinf(t * 0.8f + (float)i * 1.3f + (float)p->prog) + 1.0f) * 0.5f;
        int32_t h = 6 + (int32_t)(34.0f * (0.3f + 0.7f * p->lv) * (0.45f + 0.55f * sh));
        rect(20 + i * 12, 196 - h, 8, h, i & 1 ? 0x7ef0ffu : 0xb9a4ffu, 256);
    }
    if (p->lv_hist) {                            /* the chart: the sound's level, sliding to the left (scaled
                                                  * to what it shows, as such charts are) */
        float sc = p->lv_sc, mid = p->lv_mid;
        for (i = 0; i < 9; i++) {
            float xa = 130.0f + ((float)i - p->lv_frac) * 11.0f, xb = xa + 11.0f;
            float ya = 177.0f - ((float)p->lv_hist[i] - mid) * sc, yb = 177.0f - ((float)p->lv_hist[i + 1] - mid) * sc;
            if (xa < 130.0f) {
                ya += (yb - ya) * (130.0f - xa) / 11.0f;
                xa = 130.0f;
            }
            line_a(xa, ya, xb, yb, 0xffe58fu, 256);
        }
    }
    rect(0, 214, W, 16, 0x120a2au, 256);
    {
        const int tk = p->hour == 3 ? JP_TICKER_END : JP_TICKER;   /* (at the broadcast's end, the day's business
                                                  * over) */
        tw = JP[tk].w + 24;                      /* (its spaces at the end are not in the image: a gap) */
        x0 = W - (int32_t)(((p->t / 1000u) * 28u + p->t % 1000u * 28u / 1000u) % (uint32_t)tw);   /* (no overflow
                                                  * in a day or two) */
        jp(tk, x0, 226, 0xffe58fu, 256);
        jp(tk, x0 - tw, 226, 0xffe58fu, 256);    /* (the one before, still going: no gap at the turn) */
    }
}

/* ---------------------------------------------- the other programmes --- */
static uint32_t flat_c;
static int32_t flat_a;
static uint32_t flat_shade(int32_t x, int32_t y, int32_t *a)
{
    (void)x;
    (void)y;
    *a = flat_a;
    return flat_c;
}
/* a shape given in its own coordinates, turned by rot (radians), moved to (ox, oy), filled with one colour */
static void shape(const float (*p)[2], int n, float ox, float oy, float rot, uint32_t c, int32_t a)
{
    int16_t q[16][2];
    float cr = fm_cosf(rot), sr = fm_sinf(rot);
    int i;
    for (i = 0; i < n && i < 16; i++) {
        q[i][0] = (int16_t)(ox + p[i][0] * cr - p[i][1] * sr + 0.5f);
        q[i][1] = (int16_t)(oy + p[i][0] * sr + p[i][1] * cr + 0.5f);
    }
    flat_c = c;
    flat_a = a;
    poly_fill((const int16_t(*)[2])q, n, 0, 0, flat_shade);
}
static float turns(float y, float x)             /* atan2 in turns, 0..1 (to ~0.3 degrees) */
{
    float ax = fm_fabsf(x), ay = fm_fabsf(y), mx = fm_maxf(ax, ay), a, r;
    if (mx < 1e-9f)
        return 0.0f;
    a = fm_minf(ax, ay) / mx;
    {                                            /* atan(a), a 0..1: a polynomial */
        float s2 = a * a;
        r = ((-0.0464964749f * s2 + 0.15931422f) * s2 - 0.327622764f) * s2 * a + a;
    }
    if (ay > ax)
        r = 1.5707963f - r;
    if (x < 0.0f)
        r = 3.14159265f - r;
    if (y < 0.0f)
        r = -r;
    r *= 0.15915494f;
    return r < 0.0f ? r + 1.0f : r;
}
static void thick(float x0, float y0, float x1, float y1, uint32_t c, int32_t a)   /* two pixels wide */
{
    line_a(x0, y0, x1, y1, c, a);
    line_a(x0, y0 + 1.0f, x1, y1 + 1.0f, c, a);
}

/* CH 03 (2): the sunset on the water; now and then a dolphin leaps */
static void pic_water(const pic_t *p)
{
    static const float BODY[12][2] = {{13, 0}, {11, 2}, {7, 3.5f}, {0, 4}, {-7, 3.5f}, {-11, 2}, {-13, 0}, {-11, -2},
                                      {-7, -3.5f}, {0, -4}, {7, -3.5f}, {11, -2}};
    static const float TAIL[3][2] = {{-12, 0}, {-19, -5}, {-19, 5}}, FIN[3][2] = {{-2, -3}, {2, -9}, {4, -3}};
    const int32_t hz = 128;
    float t = (float)p->t * 0.001f, ph;
    int32_t y, i;
    for (y = 0; y < hz; y++)
        hspan(0, 240, y, grad3(y, 0, hz, 0x0d0a2eu, 0x5b2a7au, 0xff8fb0u), 256);
    if (p->hour == 1)                            /* night: a moon high, its road pale */
        moon(120, 46, 16, -8, 0xf4ecffu);
    else
        for (y = hz - 34; y < hz; y++) {         /* (at the broadcast's end, set: a sliver) */
            int32_t dy = (p->hour == 3 ? hz + 18 : hz - 4) - y, w;
            if (dy < 0 || dy > 30)
                continue;
            w = (int32_t)fm_sqrtf((float)(30 * 30 - dy * dy));
            hspan(120 - w, 120 + w, y, 0xffd3a0u, 256);
        }
    for (y = hz; y < 240; y++)
        hspan(0, 240, y, lerpc(0x2b1a5au, 0x07061au, (y - hz) * 256 / (240 - hz)), 256);
    for (i = 0; i < 14; i++) {                   /* the sun's road on the water */
        float w = (float)(52 - i * 3) * (1.0f + 0.25f * fm_sinf(t * 2.0f + (float)i * 1.7f));
        int32_t x0 = (int32_t)(120.0f - w / 2.0f + fm_sinf(t + (float)i) * 3.0f);
        rect(x0, hz + 4 + i * 7, (int32_t)w, 2,
             p->hour == 1 ? 0xd8dcffu : 0xff0000u | (uint32_t)(190 - i * 6) << 8 | (uint32_t)(170 + i * 3),
             (int32_t)((p->hour == 1 ? 0.55f - 0.035f * (float)i : 0.8f - 0.05f * (float)i) *
                       (p->hour == 3 ? 150.0f : 256.0f)));
    }
    if (p->ring_ms < 2600u) {                    /* a bell: rings spread on the water, somewhere near the road */
        uint32_t h = p->rings * 2654435761u;
        float cx = 70.0f + (float)(h >> 24) * (100.0f / 255.0f), cy = 178.0f + (float)(h >> 16 & 0xffu) * (36.0f / 255.0f);
        for (i = 0; i < 3; i++) {
            float q = ((float)p->ring_ms - (float)i * 350.0f) * (1.0f / 2600.0f);
            if (q <= 0.0f || q >= 1.0f)
                continue;
            ellipse(cx, cy, 6.0f + q * 46.0f, (6.0f + q * 46.0f) * 0.22f, p->hour == 1 ? 0xd8dcffu : 0xffc4d8u,
                    (int32_t)((1.0f - q) * (1.0f - q) * 150.0f));
        }
    }
    ph = (float)(p->t % 9000u) / 9000.0f;
    if (ph < 0.35f) {
        float q = ph / 0.35f, dx = 40.0f + q * 150.0f, dy = (float)hz + 6.0f - fm_sinf(q * FM_PI) * 46.0f;
        float rot = -fm_cosf(q * FM_PI) * 0.9f;
        shape(BODY, 12, dx, dy, rot, 0x9fe8f2u, 256);
        shape(TAIL, 3, dx, dy, rot, 0x9fe8f2u, 256);
        shape(FIN, 3, dx, dy, rot, 0x9fe8f2u, 256);
    }
}

/* CH 03 (3): a disc that keeps turning; held, it turns back a little */
static void pic_disc(const pic_t *p)
{
    static const uint32_t RING[6] = {0xffffffu, 0xffb3e0u, 0xb3f0ffu, 0xfff3b0u, 0xd9b3ffu, 0xffffffu};
    float a = p->stuck ? -(float)(p->stuck_ms % 500u) * 0.004f : (float)p->t * 0.0012f;
    float a0 = a * 0.15915494f;
    int32_t y, x, i;
    const int night = p->hour == 1;              /* (at night the room's light off: the disc alone catches what
                                                  * there is) */
    for (y = 0; y < 240; y++)
        hspan(0, 240, y, night ? grad3(y, 0, 240, 0x0c0a26u, 0x1c1446u, 0x2c1a52u) :
                                 grad3(y, 0, 240, 0xffd6eau, 0xc7b5ffu, 0x8fd8f0u), 256);
    for (i = 0; i < 12; i++) {
        hspan(0, 240, i * 20, night ? 0x8f7ac0u : 0xffffffu, night ? 26 : 90);
        rect(i * 20, 0, 1, 240, night ? 0x8f7ac0u : 0xffffffu, night ? 26 : 90);
    }
    if (night)
        for (i = 0; i < 4; i++)
            ellipse_fill(120, 112, 96 - i * 6, 96 - i * 6, 0x6a4ab0u, 22);
    ellipse_fill(126, 198, 64, 8, night ? 0x000000u : 0x3c1e5au, night ? 110 : 64);
    for (y = 112 - 72; y <= 112 + 72; y++) {     /* the disc: its colours round it, turning */
        int32_t dy = y - 112, w;
        if (!pxp(0, y))
            continue;
        w = (int32_t)fm_sqrtf((float)(72 * 72 - dy * dy));
        for (x = 120 - w; x <= 120 + w; x++) {
            float u = turns((float)dy, (float)(x - 120)) - a0, f;
            int32_t k;
            u -= (float)(int32_t)u;
            if (u < 0.0f)
                u += 1.0f;
            f = u * 5.0f;
            k = (int32_t)f;
            pblend(x, y, lerpc(RING[k], RING[k + 1], (int32_t)((f - (float)k) * 256.0f)), 256);
        }
    }
    ellipse_fill(120, 112, 24, 24, 0xffffffu, 154);
    ellipse_fill(120, 112, 9, 9, 0xc7b5ffu, 256);
    jp_mid(p->hour & 1 ? JP_SIDE_B : JP_SIDE_A, 120, 224, night ? 0xb8a8e8u : 0x5b3d8cu, 256);
}

/* CH 06 (2): dialogs, one after another, each done */
static void win(int32_t X, int32_t Y, int32_t w, int32_t h, int title)
{
    rect(X, Y, w, h, 0xc9c3d6u, 256);
    rect(X, Y, w, 1, 0xffffffu, 256);
    rect(X, Y, 1, h, 0xffffffu, 256);
    rect(X, Y + h - 1, w, 1, 0x6e6680u, 256);
    rect(X + w - 1, Y, 1, h, 0x6e6680u, 256);
    rect_hgrad(X + 2, Y + 2, w - 4, 10, 0x3a2a8cu, 0xd47ad8u, 256);
    jp(title, X + 4, Y + 10, 0xffffffu, 256);
}
static void pic_dialogs(const pic_t *p)
{
    static const float WARN[3][2] = {{12, 38}, {20, 22}, {28, 38}};
    int32_t k, ph = (int32_t)(p->t * 6u / 1000u % 12u), n = p->in_bar < 1 ? 1 : p->in_bar > 12 ? 12 : p->in_bar;
                                                  /* one a chime: a bar's chimes, its dialogs */
    rect(0, 0, 240, 240, p->hour == 1 ? 0x10262eu : 0x6fb3b8u, 256);
    for (k = 12 - n; k < 12; k++) {
        int32_t X = -30 + (k * 12 + ph) % 280, Y = -10 + (k * 12 + ph) % 260;
        win(X, Y, 112, 54, JP_D_OK);
        shape(WARN, 3, (float)X, (float)Y, 0, 0xffe58fu, 256);
        jp(JP_D_DONE, X + 36, Y + 32, 0x2b1a4au, 256);
        rect(X + 72, Y + 38, 30, 11, 0xe6e0eeu, 256);
        jp(JP_D_OK, X + 79, Y + 47, 0x2b1a4au, 256);
    }
}

/* CH 06 (3): a desktop of clouds, its icons, a cursor that wanders */
static void pic_desktop(const pic_t *p)
{
    static const uint8_t ICON[4] = {JP_I_DREAM, JP_I_GHOST, JP_I_TRASH, JP_I_SKY};
    static const float ARROW[7][2] = {{0, 0}, {0, 14}, {4, 10}, {8, 16}, {10, 15}, {7, 9}, {12, 9}};
    float t = (float)p->t * 0.001f, cx, cy;
    int32_t y, i, k;
    if (p->hour == 3) {                          /* at the broadcast's end, left on: its screen saver, the
                                                  * station's name drifting, a colour of its own at each key */
        static const uint32_t SC[5] = {0xff9ad5u, 0x7ef0ffu, 0xffe58fu, 0xb9a4ffu, 0x6dff8au};
        int32_t rx = W - JP[JP_TITLE].w - 8, ry = H - JP[JP_TITLE].h - 24, x, yy;
        uint32_t q = p->t / 60u;                 /* (about 17 pixels a second) */
        rect(0, 0, W, H, 0x06030au, 256);
        x = (int32_t)(q % (uint32_t)(2 * rx));
        x = x > rx ? 2 * rx - x : x;
        yy = (int32_t)((q * 7u / 10u) % (uint32_t)(2 * ry));
        yy = yy > ry ? 2 * ry - yy : yy;
        jp(JP_TITLE, x + 4, yy + 12 + JP[JP_TITLE].asc, SC[p->rings % 5u], 230);
        return;
    }
    for (y = 0; y < 240; y++)
        hspan(0, 240, y, p->hour == 1 ? grad3(y, 0, 240, 0x060818u, 0x1c2458u, 0x3a3478u) :
                                        grad3(y, 0, 240, 0x7fb8ffu, 0xb9d8ffu, 0xf3e6ffu), 256);
    if (p->hour == 1)
        moon(196, 34, 12, 6, 0xf4ecffu);
    for (i = 0; i < 6; i++) {
        int32_t ccx = (int32_t)((uint32_t)(i * 67) + p->t * 4u / 1000u) % 320 - 40, ccy = 40 + (i * 53) % 150;
        for (k = 0; k < 4; k++)
            ellipse_fill(ccx + k * 12, ccy - (k % 2) * 6, 16, 10, p->hour == 1 ? 0x8a8ab8u : 0xffffffu,
                         p->hour == 1 ? 90 : 205);
    }
    for (i = 0; i < 4; i++) {
        int32_t iy = 62 + i * 42;
        rect(14, iy, 18, 16, 0xfdf6ffu, 256);
        rect(16, iy + 2, 14, 3, 0x8f7ac0u, 256);
        jp(ICON[i], 10, iy + 28, 0xffffffu, 256);
    }
    cx = 120.0f + fm_sinf(t * 0.23f) * 70.0f + fm_sinf(t * 0.61f) * 12.0f;
    cy = 120.0f + fm_cosf(t * 0.17f) * 60.0f;
    if (p->ring_ms < 500u) {                     /* a bell: it clicks */
        float q = (float)p->ring_ms * (1.0f / 500.0f);
        ellipse(cx, cy, 3.0f + q * 14.0f, 3.0f + q * 14.0f, 0xffffffu, (int32_t)((1.0f - q) * 200.0f));
    }
    shape(ARROW, 7, cx, cy, 0, 0xffffffu, 256);
    for (i = 0; i < 7; i++)
        line_a(cx + ARROW[i][0], cy + ARROW[i][1], cx + ARROW[(i + 1) % 7][0], cy + ARROW[(i + 1) % 7][1], 0x000000u,
               256);
}

/* CH 09 (2): an escalator nobody rides, two of them, going (one up, the other down), seen from the side: the steps,
 * the glass beside them, the handrail over it, turning round at the top, the upper floor they reach */
enum { ES_XF = 190, ES_T = 36, ES_YU = 112, ES_XC = 208, ES_XE = 214, ES_G = 34, ES_P = 12 };
static float esc_y(float x)                      /* the line along the steps' edges: up to the right, then level */
{
    const float k = 0.72f, xf = (float)ES_XF, T = (float)ES_T;
    if (x >= xf)
        return (float)ES_YU;
    if (x >= xf - T)
        return (float)ES_YU + k * (xf - x) * (xf - x) / (2.0f * T);
    return (float)ES_YU + k * T * 0.5f + k * (xf - T - x);
}
static void esc_draw(int32_t up, int dir, float t, int32_t fade)   /* up: drawn higher (the far one, px); dir: the
                                                  * steps going up (1) or down (-1); fade: into the hall's air */
{
    const uint32_t AIR = 0xffd8e8u;
    const uint32_t STEP = lerpc(0x56467au, AIR, fade), EDGE = lerpc(0xffe58fu, AIR, fade),
                   RISE = lerpc(0x3d2b55u, AIR, fade), SKIRT = lerpc(0xf4eefau, AIR, fade),
                   SIDE = lerpc(0xb8acd0u, AIR, fade), SIDE2 = lerpc(0x7c6e9cu, AIR, fade),
                   GLASS = lerpc(0xf2fcffu, AIR, fade), DECK = lerpc(0xbfb3d4u, AIR, fade),
                   RAIL = lerpc(0x2e2340u, AIR, fade), RAIL2 = lerpc(0x7a6a96u, AIR, fade);
    const float P = (float)ES_P, hs = 0.72f * P + 2.0f;
    float ph = t * 10.0f;                        /* (10 px a second) */
    int32_t x, y, yu = ES_YU - up, b0 = cv_y0 - cv_oy, b1 = cv_y1 - cv_oy;   /* b0 .. b1: this band's rows */
    ph -= (float)(int32_t)(ph / P) * P;
    if (dir < 0)
        ph = P - ph;
    for (x = 0; x < ES_XC; x++) {                /* the steps (each its edge lit, its riser dark), the side under */
        float yn = esc_y((float)x) - (float)up, xi = ph + P * (float)((int32_t)(((float)x - ph) / P + 64.0f) - 64);
        int32_t yt = (int32_t)(esc_y(xi) - (float)up + 0.5f), yb = (int32_t)(yn + hs + 0.5f);
        int32_t ye = (int32_t)(yn + hs + 22.0f + 0.5f);
        if (yt >= b1 || ye <= b0)
            continue;
        rect(x, yt, 1, yb - yt, (float)x - xi < 1.0f ? RISE : STEP, 256);
        pblend(x, yt, EDGE, 256);
        pblend(x, yb, SKIRT, 256);
        rect(x, yb + 1, 1, ye - yb - 3, SIDE, 256);
        rect(x, ye - 2, 1, 2, SIDE2, 256);
    }
    for (x = 0; x <= ES_XE; x++) {               /* the glass (its panels' joints), the handrail */
        int32_t n = (int32_t)(esc_y((float)x) - (float)up + 0.5f);
        if (n - ES_G - 4 >= b1 || n <= b0)
            continue;
        rect(x, n - ES_G, 1, ES_G / 2, GLASS, x % 46 == 30 ? 150 : 84);
        rect(x, n - ES_G / 2, 1, ES_G / 2 - 3, GLASS, x % 46 == 30 ? 130 : 52);
        pblend(x, n - 3, DECK, 256);
        rect(x, n - ES_G - 4, 1, 4, RAIL, 256);
        pblend(x, n - ES_G - 4, RAIL2, 256);
    }
    {                                            /* the handrail turning round at the top, the glass's end in it */
        const int32_t ro = 19, ri = 15, cy = yu - 19;
        for (y = -ro; y <= ro && cy - ro < b1 && cy + ro >= b0; y++)
            for (x = 1; x <= ro; x++) {
                int32_t r2 = x * x + y * y;
                if (r2 <= ro * ro)
                    pblend(ES_XE + x, cy + y, r2 >= ri * ri ? RAIL : GLASS, r2 >= ri * ri ? 256 : 70);
            }
    }
}
static void pic_escalator(const pic_t *p)
{
    const int shut = p->hour == 3;               /* (at the broadcast's end, closed: the steps stopped, the
                                                  * windows dark, the lights low) */
    float t = shut ? 1.15f : (float)p->t * 0.001f, d = p->s[2];
    int32_t y, i;
    for (y = 0; y < 240; y++)
        hspan(0, 240, y, grad3(y, 0, 240, 0xfff4eau, 0xffd0e4u, 0xe6c6f0u), 256);
    for (i = 0; i < 4; i++)                      /* the tall windows, behind (at night, the dark) */
        rect(22 + i * 20, 0, 12, 240, p->hour & 1 ? 0x1a1a40u : 0xffffffu, p->hour & 1 ? 180 : 128);
    esc_draw(22, -1, t, 80);                    /* the far one, down */
    rect(ES_XC, ES_YU - 22, 240 - ES_XC, 22, 0xf6eef6u, 256);   /* the upper floor: its top, its edge */
    rect(ES_XC, ES_YU, 240 - ES_XC, 33, 0xb8acd0u, 256);
    hspan(ES_XC, 240, ES_YU, 0xf4eefau, 256);
    rect(ES_XC, ES_YU + 31, 240 - ES_XC, 2, 0x7c6e9cu, 256);
    esc_draw(0, 1, t, 0);                        /* the near one, up */
    palm(205, 230);
    rect(0, 0, 240, 240, 0xfff0fau, (int32_t)((0.2f + d * 0.35f) * 256.0f));
    if (shut)
        for (y = 0; y < 240; y++)
            hspan(0, 240, y, 0x1a1030u, 70 + y * 40 / 240);
}

/* CH 09 (3): inside the lift, the floors going by */
static void pic_elevator(const pic_t *p)
{
    int32_t x, i, sq = (int32_t)(p->rings % 16u), fl = sq < 8 ? 1 + sq : 17 - sq, up = sq < 8;   /* a floor a
                                                  * chime: up to the ninth, down to the first */
    const int night = p->hour == 1;              /* (at night the hall's lights down: the floor's number and the
                                                  * buttons lit) */
    for (x = 0; x < 240; x++) {
        int32_t u = x < 120 ? x * 256 / 120 : (240 - x) * 256 / 120;
        rect(x, 0, 1, 240, night ? lerpc(0x14102au, 0x34304eu, u) : lerpc(0x8c8aa0u, 0xe8e4f2u, u), 256);
    }
    rect(50, 60, 140, 170, night ? 0x48425eu : 0xd9d3e6u, 256);
    rect(119, 60, 2, 170, night ? 0x221e34u : 0xbfb8cfu, 256);
    for (x = 50; x < 190; x++) {                 /* the doors' sheen */
        int32_t u = (x - 50) * 256 / 140, a = u < 77 ? u * 115 / 77 : u < 115 ? (115 - u) * 115 / 38 : 0;
        if (a > 0)
            rect(x, 60, 1, 170, night ? 0x9a94c0u : 0xffffffu, night ? a / 2 : a);
    }
    if (night) {                                 /* the number's light on the wall */
        ellipse_fill(120, 35, 52, 24, 0xff9a6bu, 22);
        ellipse_fill(120, 35, 40, 18, 0xff9a6bu, 22);
        ellipse_fill(215, 134, 16, 32, 0xffd3a0u, 26);
    }
    if (p->hour == 3)                            /* (at the broadcast's end the hall's lights low, the number
                                                  * and the buttons as they are) */
        for (i = 0; i < 240; i++)
            hspan(0, 240, i, 0x1a1030u, 70 + i * 40 / 240);
    if (!under_name(p, 95, 22, 47)) {            /* the floor's number (its left edge clear of the programme's
                                                  * name; a rerun's, longer, it waits for) */
        rect(95, 22, 55, 26, 0x1a1026u, 256);
        x = jp(JP_N15_0 + fl, 102, 41, 0xff9a6bu, 256);
        jp(JP_F, x, 41, 0xff9a6bu, 256);
        jp(up ? JP_UP : JP_DOWN, 133, 41, 0xff9a6bu, 256);
    }
    rect(206, 110, 18, 46, 0x4a3f5cu, 256);
    for (i = 0; i < 4; i++)
        ellipse_fill(215, 118 + i * 11, 3, 3, 0xffd3a0u, 256);
}

/* CH 12 (2): a graph that only rises, and goes on */
static void pic_chart(const pic_t *p)
{
    static const uint32_t LC[3] = {0xff9ad5u, 0x7ef0ffu, 0xffe58fu};
    float t = (float)p->t * 0.001f;
    int32_t i, k, x;
    rect(0, 0, 240, 240, 0x0a0c26u, 256);
    for (i = 0; i < 12; i++)
        hspan(20, 230, 30 + i * 16, 0x7ef0ffu, 38);
    jp_mid(JP_INDEX, 120, 20, 0xb9a4ffu, 256);   /* (the corners: the programme's number, the channel's; the
                                                  * morning's clock) */
    for (k = 0; k < 3; k++) {
        float px = 0, py = 0;
        for (i = 0; i <= 20; i++) {
            float u = (float)i + t * 0.8f;
            float v = (float)i * 7.5f + (fm_sinf(u * 1.9f + (float)k * 2.0f) + fm_sinf(u * 0.7f + (float)k)) * 6.0f -
                      (float)k * 14.0f;
            float X = 20.0f + (float)i * 10.5f, Y = 196.0f - v;
            if (i)
                thick(px, py, X, Y, LC[k], 256);
            px = X;
            py = Y;
        }
    }
    x = jp(JP_RISE, 140, 226, 0x6dff8au, 256);
    x = jp_num(JP_N10_0, 100u + p->t / 1000u % 900u, 3, x, 226, 0x6dff8au, 256);
    jp(JP_PCT, x, 226, 0x6dff8au, 256);
}

/* CH 12 (3): a slide with nothing on it, and a cube */
static void pic_slide(const pic_t *p)
{
    static const int8_t V[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1}, {-1, -1, 1}, {1, -1, 1},
                                   {1, 1, 1}, {-1, 1, 1}};
    static const uint8_t E[12][2] = {{0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6}, {6, 7}, {7, 4}, {0, 4}, {1, 5},
                                     {2, 6}, {3, 7}};
    float a = (float)p->t * 0.0007f, P[8][2], ca = fm_cosf(a), sa = fm_sinf(a), cb = fm_cosf(a * 0.6f), sb = fm_sinf(a * 0.6f);
    float sz = 22.0f * (1.0f + (p->ring_ms < 600u ? 0.12f * (float)(600u - p->ring_ms) / 600.0f : 0.0f));   /* (the
                                                  * transition's chime: it swells a moment) */
    int32_t i;
    const int night = p->hour == 1;              /* (at night, after hours: the slide in its dark colours) */
    const uint32_t ink = night ? 0xd8ccffu : 0x3d2b55u;
    rect(0, 0, 240, 240, night ? 0x141026u : 0xf6f2fbu, 256);
    rect(0, 0, 240, 34, night ? 0x2a1f4au : 0xb9a4ffu, 256);
    rect(0, 34, 240, 3, 0xff9ad5u, 256);
    if (p->hour == 3)                            /* (at the broadcast's end, the last slide) */
        jp_mid(JP_THANKS, 120, 92, ink, 256);
    else {
        jp(JP_AGENDA, 20, 72, ink, 256);
        for (i = 0; i < 3; i++)
            jp(JP_A_1 + i, 24, 104 + i * 24, ink, 256);
    }
    for (i = 0; i < 8; i++) {
        float X = (float)V[i][0] * ca - (float)V[i][2] * sa, Z = (float)V[i][0] * sa + (float)V[i][2] * ca;
        float Y = (float)V[i][1] * cb - Z * sb;
        P[i][0] = 178.0f + X * sz;
        P[i][1] = 170.0f + Y * sz;
    }
    for (i = 0; i < 12; i++)
        thick(P[E[i][0]][0], P[E[i][0]][1], P[E[i][1]][0], P[E[i][1]][1], 0x7ef0ffu, 256);
    glint(200.0f, 146.0f, 10, p->ring_ms, night ? 0x7ef0ffu : 0x3fb8d0u);   /* (on the pale slide, in the cube's
                                                  * colour) */
    jp(JP_PAGE, 204, 230, 0x8f7ac0u, 256);
}

/* ---------------------------------------------------------- the glass --- */
/* CH 02: the room of echoes. A set showing itself: each screen inside the one before, a little turned and off its
 * middle, brighter the deeper; the line sung, coming back, falls down through them */
static uint32_t stops(const uint32_t *s, int32_t n, int32_t u)   /* u 0..256 along n colours */
{
    int32_t k = u * (n - 1) / 256;
    if (k >= n - 1)
        return s[n - 1];
    return lerpc(s[k], s[k + 1], u * (n - 1) - k * 256);
}
static void turned(float cx, float cy, float hw, float hh, float th, uint32_t c1, uint32_t c2)   /* a rectangle turned
                                                  * by th, shaded top to bottom */
{
    float px[4], py[4], cs = fm_cosf(th), sn = fm_sinf(th), y0 = 1e9f, y1 = -1e9f;
    int32_t k, y;
    for (k = 0; k < 4; k++) {
        float x = k == 1 || k == 2 ? hw : -hw, yy = k >= 2 ? hh : -hh;
        px[k] = cx + x * cs - yy * sn;
        py[k] = cy + x * sn + yy * cs;
        y0 = fm_minf(y0, py[k]);
        y1 = fm_maxf(y1, py[k]);
    }
    for (y = (int32_t)y0; y <= (int32_t)y1; y++) {
        float fy = (float)y + 0.5f, x0 = 1e9f, x1 = -1e9f;
        for (k = 0; k < 4; k++) {
            float ax = px[k], ay = py[k], bx = px[(k + 1) & 3], by = py[(k + 1) & 3];
            if ((ay <= fy && by > fy) || (by <= fy && ay > fy)) {
                float x = ax + (fy - ay) * (bx - ax) / (by - ay);
                x0 = fm_minf(x0, x);
                x1 = fm_maxf(x1, x);
            }
        }
        if (x1 > x0)
            hspan((int32_t)(x0 + 0.5f), (int32_t)(x1 + 0.5f), y, lerpc(c1, c2, (int32_t)((fy - y0) * 256.0f / (y1 - y0))),
                  256);
    }
}
static void pic_echo_tv(const pic_t *p)
{
    static const uint32_t SC[4][5] = {
        {0x3b1f6eu, 0xb8459cu, 0xff9ec9u, 0x8ff2ffu, 0xfff4dcu},   /* (as drawn: from violet to a warm white) */
        {0x141238u, 0x2b2f78u, 0x4a64bcu, 0x8ff2ffu, 0xe8f8ffu},   /* night: colder */
        {0x9a8ad0u, 0xf0a8d2u, 0xffd8e8u, 0xc4f6ffu, 0xffffffu},   /* morning: pale */
        {0x2a2632u, 0x4c4656u, 0x726c7cu, 0x9c98a6u, 0xd4d0dau},   /* the broadcast's end: the colour going */
    };
    static const uint32_t ROOM[4][2] = {{0x0e0820u, 0x2a1640u}, {C24(0x04, 0x03, 0x0c), 0x100c24u}, {0x6c6090u, 0xb8acd4u},
                                        {0x0a080eu, 0x1c1822u}};   /* (indoors: at night no stars) */
    const uint32_t *sc = SC[p->hour], *rm = ROOM[p->hour];
    float t = (float)p->t * 0.001f, cx = 120.0f, cy = 112.0f, hw = 104.0f, hh = 80.0f, th = 0.0f,
          step = 0.055f + 0.03f * fm_sinf(t * 0.05f), dx = 4.0f * fm_cosf(t * 0.09f), dy = 3.0f * fm_sinf(t * 0.07f);
    int32_t y, i;
    for (y = 0; y < H; y++)
        hspan(0, W, y, lerpc(rm[0], rm[1], y * 256 / H), 256);
    rect(96, 200, 48, 10, lerpc(rm[1], 0x000000u, 90), 256);   /* the set's foot */
    for (i = 0; i < 11; i++) {
        int32_t u = i * 256 / 10, age = (int32_t)p->ring_ms - i * 90, k = 16 + 6 * i,   /* (faint on the big
                                                  * screens outside, more within: no flash) */
                f = age < 0 || age >= 800 ? 0 : age < 150 ? age * k / 150 : (800 - age) * k / 650;
        uint32_t c = lerpc(stops(sc, 5, u), 0xffffffu, f);
        turned(cx, cy, hw + 6.0f * (hw / 104.0f), hh + 6.0f * (hh / 80.0f), th, lerpc(rm[0], c, 50),
               lerpc(rm[0], c, 30));
        turned(cx, cy, hw, hh, th, c, lerpc(c, 0x000000u, 70));
        cx += dx * hw / 104.0f;
        cy += dy * hw / 104.0f;
        hw *= 0.8f;
        hh *= 0.8f;
        th += step;
    }
    ellipse_fill((int32_t)cx, (int32_t)cy, 4, 3, 0xffffffu, 200);
}

/* CH 02 (2): a city at night as the set gets it: the picture and, to its right, its ghosts (the same come round the
 * towers, later, fainter); the saxophone, coming back, pushes them apart */
static void city(int32_t ox, int32_t a, int hour)
{
    static const int16_t TW[10][3] = {{-4, 30, 70}, {26, 24, 104}, {50, 30, 58}, {80, 20, 118}, {100, 30, 80},
                                      {130, 26, 54}, {156, 22, 72}, {178, 28, 46}, {206, 22, 92}, {228, 30, 64}};
    static const uint32_t MOON[4] = {0xff9fb8u, 0xf0ecffu, 0xfff0c8u, 0x8a7c90u}, TWC[4] = {0x1c1034u, 0x0a0818u,
                                                                                              0x6a6894u, 0x16121cu};
    int32_t i, j, k, r = 28;
    for (j = -r; j <= r; j++) {                  /* the moon, big, over the lower towers (at evening, pink) */
        int32_t w = (int32_t)fm_sqrtf((float)(r * r - j * j));
        hspan(150 - w + ox, 150 + w + ox, 76 + j, hour ? MOON[hour] : lerpc(0xffd9a0u, 0xff6fa8u, (j + r) * 256 / (2 * r)),
              a);
    }
    for (i = 0; i < 10; i++) {
        int32_t x = TW[i][0] + ox, w = TW[i][1], h = TW[i][2];
        rect(x, 200 - h, w, h, TWC[hour], a);
        for (j = 0; j < h / 9 - 1; j++)          /* its windows, some lit */
            for (k = 0; k < w / 7; k++) {
                uint32_t q = (uint32_t)(i * 131 + j * 17 + k * 7) * 2654435761u;
                if (q >> 29 < (hour == 2 ? 0u : 1u))
                    rect(x + 3 + k * 7, 200 - h + 5 + j * 9, 3, 4, q >> 28 & 1u ? 0xffd890u : 0x8ff2ffu,
                         a * (hour == 3 ? 90 : 220) / 256);
            }
    }
}
static void pic_echo_ghost(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x140c38u, 0x5a2a7au, 0xff84a8u}, {C24(0x04, 0x04, 0x1a), 0x14164au, 0x2c2a62u},
                                       {0x8cb2e6u, 0xe6c6e2u, 0xffe6c6u}, {0x120e1cu, 0x262032u, 0x3e3448u}};
    const uint32_t *sk = SKY[p->hour];
    float q = p->ring_ms < 1800u ? 1.0f - (float)p->ring_ms / 1800.0f : 0.0f;
    int32_t y, k, g = 7 + (int32_t)(12.0f * q * q);   /* (the ghosts' spacing: wider as the line comes back) */
    for (y = 0; y < 200; y++)
        hspan(0, W, y, grad3(y, 0, 200, sk[0], sk[1], sk[2]), 256);
    city(0, 256, p->hour);
    for (y = 200; y < H; y++)                    /* the water before it */
        hspan(0, W, y, lerpc(lerpc(sk[2], 0x000000u, 140), 0x000000u, (y - 200) * 200 / 40), 256);
    for (k = 0; k < 9; k++) {                    /* the moon's road */
        int32_t w = 34 - k * 3;
        hspan(150 - w, 150 + w, 203 + k * 4, p->hour ? 0xf0ecffu : 0xff9fb8u, (p->hour == 3 ? 60 : 140) - k * 12);
    }
    for (k = 1; k <= 3; k++)                     /* the ghosts (more of them at the broadcast's end) */
        city(k * g, (p->hour == 3 ? 90 : 64) >> (k - 1), p->hour);
}

/* CH 02 (3): arches into the distance, one inside the next, the evening at the end of them; the piano's figure, coming
 * back, a light running in through them */
static void pic_echo_arches(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x2c2060u, 0xff94bcu, 0xffd6a0u}, {0x06061cu, 0x1c1a4eu, 0x3c3070u},
                                       {0x9cc4ecu, 0xe8eef8u, 0xfff2dcu}, {0x161220u, 0x342c40u, 0x584a5cu}};
    static const uint32_t WALL[4][2] = {{0x4a2c6cu, 0xffa8c8u}, {0x4a4070u, 0x8ff2ffu}, {0xb4aac8u, 0xfffaf0u},
                                        {0x3a3440u, 0x8a7c88u}};   /* the walls near (far: toward the sky); their
                                                  * depth, lit from the end (at night lighter than the sky: no stars on
                                                  * them) */
    const int32_t hz = 150, N = 8;
    const uint32_t *sk = SKY[p->hour];
    int32_t y, i;
    float ob[9][4];                              /* each arch: its opening's half-width, its top (the round's
                                                  * middle), its foot, its scale */
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, sk[0], sk[1], sk[2]), 256);
    if (p->hour == 1)
        moon(120, 112, 12, 6, 0xf4ecffu);
    else
        ellipse_fill(120, hz - 8, 16, 16, p->hour == 2 ? 0xfffaf0u : p->hour == 3 ? 0x9a8890u : 0xffe0a0u, 256);
    for (y = hz; y < H; y++) {                   /* the floor, polished: the end's light in it */
        int32_t w = 10 + (y - hz) * 3 / 8;
        hspan(0, W, y, lerpc(lerpc(sk[2], WALL[p->hour][0], 150), WALL[p->hour][0], (y - hz) * 256 / (H - hz)), 256);
        hspan(120 - w, 120 + w, y, sk[2], 110 - (y - hz) * 100 / (H - hz));
    }
    for (i = 0; i <= N; i++) {
        float s = 1.0f / (1.0f + 0.5f * (float)i);
        ob[i][0] = 56.0f * s;
        ob[i][1] = (float)hz + 90.0f * s - 150.0f * s;
        ob[i][2] = (float)hz + 90.0f * s;
        ob[i][3] = s;
    }
    for (i = N - 1; i >= 0; i--) {               /* far to near, each only within the nearer one's opening */
        int32_t age = (int32_t)p->ring_ms - i * 110, f = age >= 0 && age < 600 ? (600 - age) * 170 / 600 : 0;
        uint32_t wc = lerpc(WALL[p->hour][0], sk[1], i * 24),
                 rv = lerpc(lerpc(wc, WALL[p->hour][1], 110 + i * 12), 0xffffffu, f);
        float rd = 5.0f * ob[i][3];
        for (y = i ? (int32_t)(ob[i - 1][1] - ob[i - 1][0]) : 0; y < (int32_t)ob[i][2]; y++) {
            float fy = (float)y + 0.5f, a0 = 0.0f, a1 = (float)W, hw = -1.0f, d;
            if (i) {                             /* the nearer opening's span here */
                d = fy - ob[i - 1][1];
                if (d < 0.0f) {
                    float r2 = ob[i - 1][0] * ob[i - 1][0] - d * d;
                    if (r2 <= 0.0f)
                        continue;
                    a1 = fm_sqrtf(r2);
                } else
                    a1 = ob[i - 1][0];
                a0 = 120.0f - a1;
                a1 = 120.0f + a1;
            }
            d = fy - ob[i][1];                   /* this one's */
            if (d >= 0.0f)
                hw = ob[i][0];
            else if (ob[i][0] * ob[i][0] - d * d > 0.0f)
                hw = fm_sqrtf(ob[i][0] * ob[i][0] - d * d);
            if (hw < 0.0f) {
                hspan((int32_t)a0, (int32_t)(a1 + 0.5f), y, wc, 256);
                continue;
            }
            hspan((int32_t)a0, (int32_t)(120.0f - hw - rd), y, wc, 256);
            hspan((int32_t)(120.0f + hw + rd + 0.5f), (int32_t)(a1 + 0.5f), y, wc, 256);
            hspan((int32_t)fm_maxf(a0, 120.0f - hw - rd), (int32_t)(120.0f - hw), y, rv, 256);   /* its depth */
            hspan((int32_t)(120.0f + hw + 0.5f), (int32_t)fm_minf(a1 + 0.5f, 120.0f + hw + rd + 0.5f), y, rv, 256);
        }
    }
}

/* CH 62: the melted ending. A sun that does not finish setting: it melts, its drips creeping down toward the horizon
 * and pooling there; a chord struck, a drop lets go */
static void pic_end_sun(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x1a0c3au, 0x7a2a7cu, 0xff8a8au}, {0x06041au, 0x1e1446u, 0x4a2a6au},
                                       {0x8aa8e0u, 0xf0b8d0u, 0xffd8b0u}, {0x161020u, 0x302438u, 0x50404eu}};
    static const uint32_t SUN[4][2] = {{0xffe58fu, 0xff4f9au}, {0xe8e4ffu, 0x9a88e0u}, {0xfff4c8u, 0xffa0b8u},
                                       {0xa89aa0u, 0x705e74u}};   /* (at night the moon melts) */
    const int32_t hz = 172, cx = 120, cy = 88, r = 42;
    const uint32_t *sk = SKY[p->hour], *sn = SUN[p->hour];
    float t = (float)p->t * 0.001f;
    int32_t y, x;
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, sk[0], sk[1], sk[2]), 256);
    for (y = cy - r; y <= cy; y++) {             /* its top, whole */
        int32_t w = (int32_t)fm_sqrtf((float)(r * r - (y - cy) * (y - cy)));
        hspan(cx - w, cx + w + 1, y, lerpc(sn[0], sn[1], (y - cy + r) * 128 / r), 256);
    }
    for (x = cx - r; x <= cx + r; x++) {         /* its lower half running: drips six wide, each lengthening slowly,
                                                  * then short again (a drop let go), rounded at the tip */
        int32_t dx = x - cx, j = (x - cx + r) / 6, b = cy + (int32_t)fm_sqrtf((float)(r * r - dx * dx)), e;
        uint32_t h = (uint32_t)(j + 7) * 2654435761u;
        float u = (float)((x - cx + r) % 6) - 2.5f, ph = (float)(h >> 16) * (1.0f / 65536.0f) +
                  t * (0.012f + (float)(h >> 28) * 0.002f), len;
        ph -= (float)(int32_t)ph;
        len = (6.0f + 58.0f * ph) * (1.0f - u * u * 0.045f) * (0.4f + 0.6f * (float)(r * r - dx * dx) / (float)(r * r));
        e = b + (int32_t)len;
        if (e > hz - 1)
            e = hz - 1;
        for (y = cy; y < e; y++) {
            int32_t a = y < b ? 256 : 256 - (y - b) * 150 / ((int32_t)len + 1);
            pblend(x, y, lerpc(sn[0], sn[1], 128 + (y - cy) * 128 / (hz - cy)), a);
        }
    }
    for (y = hz; y < H; y++)                     /* the water: dark, the sun's colour in it */
        hspan(0, W, y, lerpc(lerpc(sk[1], 0x000000u, 120), 0x000000u, (y - hz) * 200 / (H - hz)), 256);
    hspan(cx - r - 12, cx + r + 13, hz - 1, sn[1], 150);   /* where it pools */
    hspan(cx - r - 4, cx + r + 5, hz, sn[1], 200);
    for (y = 0; y < 8; y++) {                    /* the pool's light in the water */
        int32_t w = r - y * 4 + (int32_t)(fm_sinf(t * 1.3f + (float)y) * 3.0f);
        if (w > 0)
            hspan(cx - w, cx + w, hz + 4 + y * 8, sn[1], (p->hour == 3 ? 70 : 140) - y * 14);
    }
    if (p->ring_ms < 1400u) {                    /* a drop, falling */
        float q = (float)p->ring_ms * (1.0f / 1400.0f), dx = (float)((int32_t)(p->rings * 37u % 61u) - 30);
        float by = (float)cy + fm_sqrtf((float)(r * r) - dx * dx), yy = by + (float)(hz - 4 - by) * q * q;
        ellipse_fill(cx + (int32_t)dx, (int32_t)yy, 3, 4, lerpc(sn[1], sn[0], 90), 240);
    }
}

/* CH 62 (2): under the water: the light from the surface in slow shafts, a column fallen on the sand; the singer's
 * line, now and then, a breath of bubbles off it */
static void pic_end_sea(const pic_t *p)
{
    static const uint32_t SEA[4][3] = {{0x6ad8dcu, 0x2a6a9au, 0x101c48u}, {0x2a4a7au, 0x121e4au, C24(0x04, 0x06, 0x1a)},
                                       {0x9ae8e8u, 0x5aa0c8u, 0x2a4a7au}, {0x3a5a62u, 0x1e2e3eu, 0x0a1018u}};
    static const uint32_t SAND[4] = {0xc8a8b8u, 0x4a4060u, 0xe8d0d0u, 0x5a5058u};
    const uint32_t *sw = SEA[p->hour];
    float t = (float)p->t * 0.001f;
    int32_t y, x, k;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, sw[0], sw[1], sw[2]), 256);
    for (x = 0; x < W; x += 2)                   /* the surface, far above */
        dot((float)x, 7.0f + 2.5f * fm_sinf((float)x * 0.07f + t * 0.8f), 0, 0xffffffu, 90);
    for (k = 0; k < 4; k++) {                    /* the light's shafts, swaying */
        float x0 = 20.0f + (float)k * 62.0f + fm_sinf(t * 0.13f + (float)k * 1.7f) * 10.0f;
        for (y = 10; y < 200; y++) {
            int32_t xc = (int32_t)(x0 + (float)y * 0.3f), w = 6 + y / 14;
            hspan(xc - w, xc + w, y, 0xe8ffffu, (p->hour == 1 ? 16 : 34) * (210 - y) / 200);
        }
    }
    for (y = 196; y < H; y++)                    /* the sand */
        hspan(0, W, y, lerpc(SAND[p->hour], sw[2], (y - 196) * 120 / 44), 256);
    for (x = 0; x < W; x++)                      /* (its edge rippled) */
        hspan(x, x + 1, 194 + (int32_t)(2.0f * fm_sinf((float)x * 0.05f)), SAND[p->hour], 200);
    {                                            /* a column standing, broken, and one fallen across the sand */
        uint32_t lt = lerpc(0xeef4ffu, sw[1], 70), dk = lerpc(0x9aaac8u, sw[2], 110);
        rect(176, 112, 34, 86, lt, 256);
        for (k = 0; k < 5; k++)                  /* its flutes */
            rect(179 + k * 7, 112, 2, 86, dk, 140);
        for (x = 176; x < 210; x++)              /* where it broke */
            hspan(x, x + 1, 108 + (int32_t)((x * 7919u) % 9u), sw[1], 256);
        rect(170, 194, 46, 6, lt, 256);
        turned(98.0f, 184.0f, 62.0f, 15.0f, -0.1f, lt, dk);
        for (k = -2; k <= 2; k++)
            line_a(40.0f, 190.0f + (float)k * 5.0f, 158.0f, 178.0f + (float)k * 5.0f, dk, 110);
        turned(34.0f, 191.0f, 8.0f, 21.0f, -0.1f, lt, dk);   /* its capital */
        ellipse_fill(30, 172, 5, 5, lt, 256);    /* (its scrolls) */
        ellipse_fill(38, 211, 5, 5, lt, 256);
    }
    for (k = 0; k < 7; k++) {                    /* bubbles: a few always, rising off it; more when she sings */
        uint32_t h = (uint32_t)(k + 3) * 2654435761u;
        float sp = 9.0f + (float)(h >> 28), ph = (float)(h >> 12 & 1023u) * (1.0f / 1024.0f) + t * sp / 190.0f, by;
        ph -= (float)(int32_t)ph;
        by = 176.0f - ph * 170.0f;
        ellipse(70.0f + (float)(h >> 24) * 0.4f + fm_sinf(t * 1.1f + (float)k) * 3.0f, by, 2.0f, 2.0f, 0xf0ffffu,
                (int32_t)(150.0f * (1.0f - ph)));
    }
    if (p->ring_ms < 4000u)
        for (k = 0; k < 9; k++) {
            float q = ((float)p->ring_ms - (float)k * 140.0f) * (1.0f / 3200.0f), bx;
            if (q <= 0.0f || q >= 1.0f)
                continue;
            bx = 96.0f + (float)(k * 17 % 40) + fm_sinf(q * 9.0f + (float)k) * 4.0f;
            ellipse(bx, 178.0f - q * 172.0f, 1.0f + (float)(k % 3), 1.0f + (float)(k % 3), 0xffffffu,
                    (int32_t)(190.0f * (1.0f - q)));
        }
}

/* CH 62 (3): a radio in the dark, falling asleep: its dial lit with its sound, the needle drifting off the station and
 * back */
static void pic_end_radio(const pic_t *p)
{
    static const uint32_t ROOM[4][2] = {{0x0c0818u, 0x1a1028u}, {C24(0x04, 0x03, 0x08), 0x0a0812u}, {0x5a5a78u, 0x8a84a0u},
                                        {0x0a080cu, 0x141018u}};
    static const uint32_t BODY[4][2] = {{0x5a3448u, 0x2e1a26u}, {0x3a2030u, 0x1a0e16u}, {0x8a6070u, 0x5a3a48u},
                                        {0x3a3036u, 0x221c20u}};
    const uint32_t *rm = ROOM[p->hour], *bd = BODY[p->hour];
    float t = (float)p->t * 0.001f, lv = p->hour == 3 ? 0.3f * p->lv : 0.25f + 0.75f * p->lv;
    int32_t y, x, k, nx = 156 + (int32_t)(fm_sinf(t * 0.031f) * 11.0f + fm_sinf(t * 0.113f) * 4.0f);
    uint32_t glow = lerpc(0x4a2810u, 0xffc070u, (int32_t)(lv * 256.0f));
    for (y = 0; y < H; y++)
        hspan(0, W, y, lerpc(rm[0], rm[1], y * 256 / H), 256);
    for (k = 0; k < 4; k++)                      /* a window, the night (the morning) in its panes */
        rect(162 + (k & 1) * 25, 16 + (k >> 1) * 25, 23, 23, p->hour == 2 ? 0xf0f4ffu : 0x6a7cb8u,
             p->hour == 2 ? 90 : p->hour == 3 ? 20 : 46);
    for (y = 30; y < 82; y++) {                  /* the dial's light on the wall above, softer the farther */
        int32_t w = 16 + (y - 30) * 6 / 5, a = (int32_t)(lv * 24.0f) * (y - 30) / 52;
        hspan(156 - w - 20, 156 + w + 20, y, glow, a / 2);
        hspan(156 - w, 156 + w, y, glow, a);
    }
    rect(28, 84, 184, 110, bd[1], 256);          /* the set */
    rect(30, 82, 180, 110, bd[0], 256);
    rect(30, 82, 180, 2, lerpc(bd[0], 0xffffffu, 60), 256);
    rect(26, 192, 188, 6, lerpc(bd[1], 0x000000u, 80), 256);   /* the shelf */
    rect(42, 96, 62, 82, lerpc(bd[1], 0x000000u, 60), 256);   /* the speaker's cloth, its slats */
    for (y = 98; y < 176; y += 5)
        rect(44, y, 58, 2, lerpc(bd[0], 0xffffffu, 24), 256);
    rect(114, 98, 86, 44, 0x140a08u, 256);       /* the dial */
    rect(116, 100, 82, 40, glow, 256);
    for (x = 120, k = 0; x < 196; x += 4, k++)   /* its marks; the numbers (76-92 MHz) */
        rect(x, 102, 1, k % 4 ? 4 : 8, lerpc(glow, 0x2a1408u, 170), 256);
    for (k = 0; k < 3; k++)
        jp_num(JP_N10_0, (uint32_t)(76 + 8 * k), 2, 119 + k * 28, 134, lerpc(glow, 0x2a1408u, 190), 256);
    rect(nx, 101, 2, 38, 0xe8403au, p->hour == 3 ? 120 : 230);   /* the needle */
    for (k = 0; k < 2; k++) {                    /* the knobs */
        ellipse_fill(130 + k * 54, 164, 10, 10, lerpc(bd[1], 0x000000u, 40), 256);
        ellipse_fill(130 + k * 54, 163, 8, 8, lerpc(bd[0], 0xffffffu, 30), 256);
        rect(129 + k * 54, 156, 2, 6, lerpc(bd[1], 0x000000u, 80), 256);
    }
}

/* CH 03 (4): the highway at night: the road to where it meets the sky, the lamps coming by on both sides, the city
 * far off; at a section's turn (its bell) a car's lights come the other way and pass */
static void pic_drive(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x140c34u, 0x4a2068u, 0xe86a88u}, {0x02030cu, 0x070a22u, 0x161c44u},
                                       {0x8aa8e0u, 0xe8bcd8u, 0xffe0c4u}, {0x0e1216u, 0x1a2228u, 0x2e383eu}};
    static const uint32_t CITY[4] = {0x1e1030u, 0x0a0c1cu, 0xa898b4u, 0x151a20u};
    static const uint32_t GROUND[4][2] = {{0x1a0e2au, 0x0a0612u}, {C24(0x05, 0x06, 0x0e), 0x020206u}, {0x9a8ca8u, 0x6a6078u},
                                          {0x12161au, 0x080a0cu}};   /* far, near */
    static const uint32_t ROAD[4][2] = {{0x34224au, 0x1a1026u}, {0x10101eu, 0x08080eu}, {0x8c80a0u, 0x625a72u},
                                        {0x1e2428u, 0x101416u}};
    static const uint32_t PAINT[4] = {0xd8b8e8u, 0x9890b0u, 0xf4ecf4u, 0x8a9296u};
    static const uint32_t LAMP[4] = {0xffb868u, 0xffa848u, 0xfff4e0u, 0xc0ac80u};
    static const uint32_t POLE[4] = {0x281a38u, 0x1c1c30u, 0x6a6078u, 0x2a3236u};
    static const int32_t GLOW[4] = {256, 256, 30, 150};   /* (morning: the lamps out) */
    const int32_t hz = 140, cx = 120, F = 50;
    const uint32_t *sk = SKY[p->hour];
    float t = (float)p->t * 0.001f, run = t * 0.55f, fr = run - (float)(int32_t)run;   /* (lamp spacings gone) */
    int32_t y, k, s;
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, sk[0], sk[1], sk[2]), 256);
    for (k = 0; k < 14; k++) {                   /* the city, far: low blocks, a few windows lit */
        uint32_t h = (uint32_t)(k + 11) * 2654435761u;
        int32_t w = 10 + (int32_t)(h >> 28), x0 = k * 18 - 6 + (int32_t)(h >> 25 & 7u),
                ht = 4 + (int32_t)(h >> 20 & 15u) + (k % 5 == 2 ? 10 : 0), i;
        rect(x0, hz - ht, w, ht, CITY[p->hour], 256);
        if (p->hour != 2)
            for (i = 0; i < 6; i++) {
                uint32_t g = (h >> (i * 3)) * 2246822519u;
                if (g >> 29 < 3u)
                    pblend(x0 + 2 + (int32_t)(g >> 16 & 7u) % (w - 3), hz - 2 - (int32_t)(g >> 8 & 31u) % (ht - 2),
                           LAMP[p->hour], p->hour == 3 ? 90 : 170);
            }
    }
    for (y = hz; y < H; y++) {                   /* the ground, the road, its edges, the lane's dashes */
        int32_t d = y - hz + 1, w = d * 5 / 4, u = d * 256 / (H - hz);
        float z = (float)F / (float)d + run;
        hspan(0, W, y, lerpc(GROUND[p->hour][0], GROUND[p->hour][1], u), 256);
        hspan(cx - w, cx + w + 1, y, lerpc(ROAD[p->hour][0], ROAD[p->hour][1], u), 256);
        hspan(cx - w, cx - w + 1 + d / 40, y, PAINT[p->hour], 70 + d);
        hspan(cx + w - d / 40, cx + w + 1, y, PAINT[p->hour], 70 + d);
        if (z * 2.0f - (float)(int32_t)(z * 2.0f) < 0.45f)
            hspan(cx - d / 50, cx + d / 50 + 1, y, PAINT[p->hour], d < 30 ? d * 5 : 150);
    }
    for (k = 9; k >= 1; k--)                     /* the lamps, both sides (the left's half a spacing on), far first */
        for (s = 0; s < 2; s++) {
            float z = (float)k - fr + 0.5f * (float)s, d = (float)F / z, w = d * 1.25f, px, top, hx, hy;
            int32_t a, i, yb = hz - 1 + (int32_t)d, sg = s ? -1 : 1;
            if (z < 0.5f)
                continue;
            a = (int32_t)(fm_clampf((z - 0.5f) * 5.0f, 0, 1) * fm_clampf((9.0f - z) * 0.45f, 0, 1) * 256.0f);
            px = (float)cx + (float)sg * (w + d * 0.5f);   /* (off the side, the nearest, before it fades) */
            top = (float)yb - d * 1.3f;
            hx = px - (float)sg * d * 0.3f;
            hy = top + d * 0.05f;
            line_a(px, (float)yb, px, top, POLE[p->hour], a);
            if (d > 30.0f)
                line_a(px + (float)sg, (float)yb, px + (float)sg, top, POLE[p->hour], a);
            line_a(px, top, hx, hy, POLE[p->hour], a);
            for (i = 0; i < 4; i++) {            /* its light, soft: four rings, each smaller and more */
                float g = 1.0f - 0.22f * (float)i;
                ellipse_fill((int32_t)hx, (int32_t)hy + (int32_t)(d * 0.02f), 2 + (int32_t)(g * (2.0f + d / 4.5f)),
                             1 + (int32_t)(g * (2.0f + d / 6.5f)), LAMP[p->hour],
                             a * GLOW[p->hour] / 256 * (14 + 6 * i + (int32_t)(p->lv * 10.0f)) / 256);
            }
            ellipse_fill((int32_t)hx, (int32_t)hy, 1 + (int32_t)(d / 12.0f), 1 + (int32_t)(d / 40.0f),
                         lerpc(LAMP[p->hour], 0xffffffu, 90), a);
        }
    if (p->ring_ms < 2400u) {                    /* a car the other way: its two lights, near and nearer, gone by */
        float q = (float)p->ring_ms * (1.0f / 2400.0f), z = 12.0f - 11.3f * q, d = (float)F / z, w = d * 1.25f,
              x0 = (float)cx - w * 0.45f, yy = (float)hz - 1.0f + d - d * 0.1f;
        int32_t a = (int32_t)(fm_clampf((1.0f - q) * 10.0f, 0, 1) * fm_clampf(q * 8.0f, 0, 1) * 256.0f), i;
        for (i = -1; i <= 1; i += 2) {
            ellipse_fill((int32_t)(x0 + (float)i * d * 0.16f), (int32_t)yy, 4 + (int32_t)(d / 5.0f),
                         2 + (int32_t)(d / 12.0f), 0xfff8e8u, a * 45 / 256);
            ellipse_fill((int32_t)(x0 + (float)i * d * 0.16f), (int32_t)yy, 2 + (int32_t)(d / 9.0f),
                         1 + (int32_t)(d / 20.0f), 0xfff8e8u, a * 70 / 256);
            ellipse_fill((int32_t)(x0 + (float)i * d * 0.16f), (int32_t)yy, 1 + (int32_t)(d / 26.0f),
                         1 + (int32_t)(d / 50.0f), 0xfffcf4u, a);
        }
        ellipse_fill((int32_t)x0, (int32_t)(yy + d * 0.2f), (int32_t)(d * 0.4f) + 1, (int32_t)(d * 0.07f) + 1,
                     0xfff4e0u, a * 30 / 256);
    }
}

/* CH 06 (4): a screensaver nobody watches: two shapes of four lines going about the dark, each corner bouncing off
 * the screen's edges, their last places fading behind them; at each bell their colours turn, slowly */
static float bounce(float x)                     /* 0..1..0, a corner's way across and back (x >= 0) */
{
    x -= (float)(int32_t)x;
    return x < 0.5f ? 2.0f * x : 2.0f - 2.0f * x;
}
static void line_aa(float x0, float y0, float x1, float y1, uint32_t c, int32_t a)   /* (each step shared by the
                                                  * two pixels it falls between: no stairs creeping as it moves) */
{
    float dx = x1 - x0, dy = y1 - y0, n = fm_maxf(fm_fabsf(dx), fm_fabsf(dy));
    int32_t i, k = (int32_t)n + 1, steep = fm_fabsf(dy) > fm_fabsf(dx);
    for (i = 0; i <= k; i++) {
        float t = (float)i / (float)k, x = x0 + dx * t, y = y0 + dy * t, f;
        int32_t q;
        if (steep) {
            q = (int32_t)x;
            f = x - (float)q;
            pblend(q, (int32_t)(y + 0.5f), c, (int32_t)((float)a * (1.0f - f)));
            pblend(q + 1, (int32_t)(y + 0.5f), c, (int32_t)((float)a * f));
        } else {
            q = (int32_t)y;
            f = y - (float)q;
            pblend((int32_t)(x + 0.5f), q, c, (int32_t)((float)a * (1.0f - f)));
            pblend((int32_t)(x + 0.5f), q + 1, c, (int32_t)((float)a * f));
        }
    }
}
static void pic_saver(const pic_t *p)
{
    static const uint32_t BG[4][2] = {{0x0a0c2au, 0x020310u}, {C24(0x04, 0x04, 0x10), 0x000002u}, {0xc4c0d4u, 0xa8a4bcu},
                                      {0x0e1618u, 0x060a0au}};   /* top, bottom */
    static const uint32_t COL[4] = {0xff7ad8u, 0x6af0ffu, 0xb890ffu, 0xffd090u};
    static const int32_t A[4] = {230, 150, 220, 120};   /* (night dimmer, nobody's; the broadcast's end, faint) */
    static const float V[2][4][2] = {{{.031f, .043f}, {.037f, .029f}, {.026f, .047f}, {.041f, .034f}},
                                     {{.035f, .027f}, {.029f, .039f}, {.044f, .031f}, {.033f, .045f}}};
    float t = (float)p->t * 0.0007f;            /* (slow: nobody is there to hurry it) */
    int32_t y, s, k, j;
    for (y = 0; y < H; y++)
        hspan(0, W, y, lerpc(BG[p->hour][0], BG[p->hour][1], y * 256 / H), 256);
    for (s = 0; s < 2; s++) {
        uint32_t c = COL[(p->rings + 2u * (uint32_t)s) % 4u];
        if (p->ring_ms < 900u)                   /* (the colour before it, giving way) */
            c = lerpc(COL[(p->rings + 3u + 2u * (uint32_t)s) % 4u], c, (int32_t)(p->ring_ms * 256u / 900u));
        if (p->hour == 3)
            c = lerpc(c, 0x8a9a96u, 150);
        else if (p->hour == 2)
            c = lerpc(c, 0x2a2440u, 190);   /* (a pale screen by day: the lines darker) */
        for (k = 5; k >= 0; k--) {               /* its last places, oldest first, fading faster as they go */
            float tk = t + 40.0f - 0.35f * (float)k, x[4], yy[4];
            int32_t a = A[p->hour] * (6 - k) * (6 - k) / 36;
            for (j = 0; j < 4; j++) {
                x[j] = 10.0f + bounce(tk * V[s][j][0] + 0.13f * (float)(j + 4 * s)) * (float)(W - 20);
                yy[j] = 10.0f + bounce(tk * V[s][j][1] + 0.29f * (float)(j + 4 * s) + 0.5f) * (float)(H - 20);
            }
            for (j = 0; j < 4; j++) {
                line_aa(x[j], yy[j], x[(j + 1) % 4], yy[(j + 1) % 4], c, a);
            }
        }
    }
}

/* CH 09 (4): the car park on the roof, after closing. Seen from the aisle: the bays' lines meeting far off, the
 * parapet, the city beyond it; three lamps and their pools, one car left, the stair house's lit door; a horn on the
 * near lamp's post (the shop's music). At the chime a plane's light goes over, slowly (nothing blinks) */
static void roof_pt(float X, float z, float *x, float *y)   /* the deck: a point across, how far (eye heights) */
{
    *x = 120.0f + X * 400.0f / z;
    *y = 128.0f + 400.0f / z;
}
static void pic_roof(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x1a1040u, 0x5a2a78u, 0xf08a9au}, {0x02030cu, 0x080a24u, 0x221c4au},
                                       {0x9ab4e4u, 0xe4c4dcu, 0xffe6ccu}, {0x0c1014u, 0x182026u, 0x2a343au}};
    static const uint32_t CITY[4] = {0x26163au, 0x0c0e20u, 0xa49cb8u, 0x161c22u};
    static const uint32_t WIN[4] = {0xffc878u, 0xffb860u, 0, 0xc8b488u};
    static const uint32_t PAR[4][2] = {{0x4a3a5eu, 0x6a5680u}, {0x14142au, 0x22223eu}, {0xb8b0c4u, 0xd8d2e0u},
                                       {0x22292eu, 0x323a40u}};   /* the wall, its top */
    static const uint32_t DECK[4][2] = {{0x3a2a50u, 0x1e142cu}, {0x10101eu, 0x06060cu}, {0x9a92a8u, 0x787088u},
                                        {0x1c2226u, 0x0e1214u}};   /* far, near */
    static const uint32_t PAINT[4] = {0xd8c0e8u, 0x8a88a8u, 0xf6f0f6u, 0x7a8488u};
    static const uint32_t LAMP[4] = {0xffc070u, 0xffa848u, 0xfff4e0u, 0xc0ac80u};
    static const uint32_t POLE[4] = {0x24183au, 0x1a1a2eu, 0x5a5268u, 0x262e32u};
    static const uint32_t CAR[4][2] = {{0x2a1e40u, 0x5a4a78u}, {0x0c0c18u, 0x2a2a44u}, {0x6a6280u, 0xb4b0c8u},
                                       {0x161c20u, 0x34404au}};   /* its body, the glass (the sky in it) */
    static const float LX[3][2] = {{-2.0f, 20.0f}, {2.6f, 13.0f}, {-1.5f, 8.4f}};   /* the lamps: across, how far */
    static const int32_t GLOW[4][3] = {{256, 256, 256}, {256, 256, 256}, {0, 0, 0}, {0, 0, 150}};   /* (morning:
                                                  * out; the broadcast's end: the near one only, low) */
    const int32_t hz = 140, hr = p->hour;
    const uint32_t *sk = SKY[hr];
    int32_t y, k, i;
    float x0, y0, x1, y1;
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, sk[0], sk[1], sk[2]), 256);
    if (p->ring_ms < 16000u && hr != 2) {        /* a plane's light, high and slow, right to left */
        float q = (float)p->ring_ms * (1.0f / 16000.0f), px = 250.0f - 262.0f * q, py = 34.0f + 6.0f * q;
        int32_t a = (int32_t)(fm_clampf((1.0f - q) * 6.0f, 0, 1) * fm_clampf(q * 6.0f, 0, 1) * 256.0f);
        ellipse_fill((int32_t)px + 1, (int32_t)py, 6, 2, 0xfff4f0u, a * 36 / 256);
        ellipse_fill((int32_t)px + 1, (int32_t)py, 3, 1, 0xfff4f0u, a * 90 / 256);
        hspan((int32_t)px, (int32_t)px + 3, (int32_t)py, 0xfffcf8u, a);
    }
    for (k = 0; k < 13; k++) {                   /* the city beyond: towers, a few windows lit */
        uint32_t h = (uint32_t)(k + 29) * 2654435761u;
        int32_t w = 12 + (int32_t)(h >> 28), xs = k * 19 - 8 + (int32_t)(h >> 25 & 7u),
                ht = 8 + (int32_t)(h >> 20 & 15u) + (k % 4 == 1 ? 22 : 0) + (k == 7 ? 14 : 0), j;
        rect(xs, hz - ht, w, ht, CITY[hr], 256);
        if (hr != 2)
            for (j = 0; j < 9; j++) {
                uint32_t g = (h >> (j * 3)) * 2246822519u;
                if (g >> 29 < (hr == 3 ? 1u : 3u))
                    hspan(xs + 2 + (int32_t)(g >> 16 & 15u) % (w - 4), xs + 3 + (int32_t)(g >> 16 & 15u) % (w - 4),
                          hz - 3 - (int32_t)(g >> 8 & 63u) % (ht - 3), WIN[hr], hr == 3 ? 80 : 160);
            }
    }
    rect(0, hz, W, 6, PAR[hr][0], 256);          /* the parapet */
    hspan(0, W, hz, PAR[hr][1], 256);
    for (y = hz + 6; y < H; y++)                 /* the deck */
        hspan(0, W, y, lerpc(DECK[hr][0], DECK[hr][1], (y - hz - 6) * 256 / (H - hz - 6)), 256);
    for (k = -7; k <= 7; k++) {                  /* the bays: the far row's lines, the near row's, their ends */
        roof_pt(1.56f * (float)k, 21.0f, &x0, &y0);
        roof_pt(1.56f * (float)k, 15.0f, &x1, &y1);
        line_aa(x0, y0, x1, y1, PAINT[hr], 150);
        roof_pt(1.56f * (float)k + 0.78f, 10.0f, &x0, &y0);
        roof_pt(1.56f * (float)k + 0.78f, 4.6f, &x1, &y1);
        line_aa(x0, y0, x1, y1, PAINT[hr], 190);
        line_aa(x0 + 1.0f, y0, x1 + 1.0f, y1, PAINT[hr], 110);
    }
    roof_pt(0, 15.0f, &x0, &y0);
    hspan(0, W, (int32_t)y0, PAINT[hr], 130);
    roof_pt(0, 10.0f, &x0, &y0);
    hspan(0, W, (int32_t)y0, PAINT[hr], 160);
    {                                            /* the stair house, far left, its door lit */
        float bx, by, tx, ty;
        roof_pt(-6.4f, 20.5f, &bx, &by);
        roof_pt(-4.4f, 20.5f, &tx, &ty);
        ty = 128.0f - 0.8f * 400.0f / 20.5f;
        rect((int32_t)bx, (int32_t)ty, (int32_t)(tx - bx), (int32_t)(by - ty), PAR[hr][0], 256);
        hspan((int32_t)bx, (int32_t)tx, (int32_t)ty, PAR[hr][1], 256);
        rect((int32_t)bx + 15, (int32_t)by - 18, 10, 18, hr == 2 ? 0x8a8298u : LAMP[hr], hr == 3 ? 120 : 220);
        if (hr != 2)
            ellipse_fill((int32_t)bx + 20, (int32_t)by + 2, 16, 3, LAMP[hr], hr == 3 ? 16 : 34);
    }
    for (k = 0; k < 3; k++) {                    /* the lamps: the post, the arm, the light and its pool (far first) */
        float bx, by, top, d = 400.0f / LX[k][1];
        int32_t g = GLOW[hr][k];
        roof_pt(LX[k][0], LX[k][1], &bx, &by);
        top = 128.0f - 1.6f * d;
        if (g)
            for (i = 0; i < 4; i++)              /* (the pool: four rings, each smaller and more) */
                ellipse_fill((int32_t)bx, (int32_t)by, (int32_t)((1.0f - 0.2f * (float)i) * 1.5f * d),
                             1 + (int32_t)((1.0f - 0.2f * (float)i) * 0.3f * d), LAMP[hr], g * (8 + 4 * i) / 256);
        line_aa(bx, by, bx, top, POLE[hr], 256);
        if (d > 30.0f)
            line_aa(bx + 1.0f, by, bx + 1.0f, top, POLE[hr], 256);
        line_aa(bx, top, bx + 0.25f * d, top + 0.04f * d, POLE[hr], 256);
        if (k == 2) {                            /* the horn, on the near post, turned to the deck */
            int32_t hx = (int32_t)bx + 2, hy = (int32_t)(top + 0.45f * (by - top));
            for (i = 0; i < 6; i++)
                rect(hx + i, hy - i / 2, 1, 2 + i, POLE[hr], 256);
        }
        if (g) {
            float lx = bx + 0.25f * d, ly = top + 0.06f * d;
            for (i = 0; i < 4; i++) {
                float s = 1.0f - 0.22f * (float)i;
                ellipse_fill((int32_t)lx, (int32_t)ly, 2 + (int32_t)(s * (2.0f + d / 4.5f)),
                             1 + (int32_t)(s * (2.0f + d / 6.5f)), LAMP[hr],
                             g * (14 + 6 * i + (int32_t)(p->lv * 10.0f)) / 256);
            }
            ellipse_fill((int32_t)lx, (int32_t)ly, 1 + (int32_t)(d / 12.0f), 1 + (int32_t)(d / 40.0f),
                         lerpc(LAMP[hr], 0xffffffu, 90), g);
        }
    }
    {                                            /* the car left behind, from the back: the body, the cabin, its glass */
        float cx, cy, d = 400.0f / 8.4f;
        int32_t bw, bh, x, ww;
        roof_pt(1.3f, 8.4f, &cx, &cy);
        bw = (int32_t)(0.56f * d);
        bh = (int32_t)(0.42f * d);
        ellipse_fill((int32_t)cx, (int32_t)cy, bw + 4, 3, 0x000000u, 90);   /* (its shadow) */
        rect((int32_t)cx - bw, (int32_t)cy - bh, 2 * bw, bh - 2, CAR[hr][0], 256);
        rect((int32_t)cx - bw + 3, (int32_t)cy - 2, 6, 2, CAR[hr][0], 256);   /* (the wheels' bottoms) */
        rect((int32_t)cx + bw - 9, (int32_t)cy - 2, 6, 2, CAR[hr][0], 256);
        for (y = 0; y < (int32_t)(0.36f * d); y++) {   /* the cabin, narrowing */
            ww = bw - 5 - y * 7 / (int32_t)(0.36f * d);
            x = (int32_t)cy - bh - y;
            hspan((int32_t)cx - ww, (int32_t)cx + ww, x, CAR[hr][0], 256);
            if (y > 2 && y < (int32_t)(0.36f * d) - 3)
                hspan((int32_t)cx - ww + 3, (int32_t)cx + ww - 3, x, CAR[hr][1], 150);
        }
        hspan((int32_t)cx - bw, (int32_t)cx + bw, (int32_t)cy - bh, lerpc(CAR[hr][0], CAR[hr][1], 120), 256);
        rect((int32_t)cx - bw + 2, (int32_t)cy - bh + 4, 6, 3, 0x6a1a2au, hr == 2 ? 200 : 140);   /* its lamps, unlit */
        rect((int32_t)cx + bw - 8, (int32_t)cy - bh + 4, 6, 3, 0x6a1a2au, hr == 2 ? 200 : 140);
    }
}

/* CH 12 (4): the phone's hold, going on. A desk phone by the window's blinds, the receiver on its cradle, its
 * window counting how long the hold has gone on (the picture's time: back when a loop plays its bars again), the
 * hold lamp lit; at the line's two pips the lamp swells and settles. Morning: the blinds' light across the desk */
static void seg7(int32_t x, int32_t y, int d, uint32_t on, uint32_t off, int32_t a)   /* a figure, 6 by 11 */
{
    static const uint8_t SEG[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    static const int8_t R[7][4] = {{1, 0, 4, 1}, {5, 1, 1, 4}, {5, 6, 1, 4}, {1, 10, 4, 1}, {0, 6, 1, 4}, {0, 1, 1, 4},
                                   {1, 5, 4, 1}};   /* a .. g: x, y, w, h */
    int i;
    for (i = 0; i < 7; i++)
        rect(x + R[i][0], y + R[i][1], R[i][2], R[i][3], SEG[d] >> i & 1 ? on : off, SEG[d] >> i & 1 ? a : a / 8);
}
static void pic_hold(const pic_t *p)
{
    static const uint32_t WALL[4] = {0xc8d4e4u, 0x10142au, 0xf0dcd0u, 0x20282cu};
    static const uint32_t OUT[4][2] = {{0x8ec8f0u, 0xd8f0ffu}, {0x060a20u, 0x18204au}, {0xffd8b0u, 0xfff0d8u},
                                       {0x1a2228u, 0x2a3236u}};   /* beyond the blinds: high, low */
    static const uint32_t SLAT[4] = {0xeef2f8u, 0x2a3050u, 0xfff4e8u, 0x3a4448u};
    static const uint32_t DESK[4][2] = {{0xb8a890u, 0x8c7c66u}, {0x1c1a24u, 0x0e0c14u}, {0xd8c0a8u, 0xb09880u},
                                        {0x262a2cu, 0x161a1cu}};   /* far, near */
    static const uint32_t BODY[4] = {0xe8e0ccu, 0x3a3848u, 0xf4e8d8u, 0x4a4e50u};
    static const uint32_t LCD[4][2] = {{0x9cb090u, 0x1e2a1eu}, {0x0a2a1au, 0x70ffb0u}, {0xa8b89cu, 0x1e2a1eu},
                                       {0x182420u, 0x50a080u}};   /* its ground, its figures */
    const int hr = p->hour;
    const uint32_t bd = BODY[hr], sh = lerpc(bd, 0x000000u, 70), dk = lerpc(bd, 0x000000u, 130);
    uint32_t secs = 47u * 60u + 12u + p->t / 1000u;
    float sw = p->ring_ms < 3000u ? (p->ring_ms < 300u ? (float)p->ring_ms * (1.0f / 300.0f)
                                                       : 1.0f - (float)(p->ring_ms - 300u) * (1.0f / 2700.0f)) : 0.0f;
    int32_t y, i, j, x0, x1;
    for (y = 0; y < 112; y++)                    /* the wall, the window, its blinds */
        hspan(0, W, y, WALL[hr], 256);
    for (y = 10; y < 100; y++) {
        int s = (y - 10) % 6 < 4;
        hspan(28, 212, y, s ? lerpc(SLAT[hr], 0x000000u, (y - 10) % 6 == 3 ? 40 : 0)
                           : lerpc(OUT[hr][0], OUT[hr][1], (y - 10) * 256 / 90), 256);
        if (!s && (hr == 1 || hr == 3))          /* (the city's lights between the slats) */
            for (i = 0; i < 6; i++) {
                uint32_t g = (uint32_t)(y * 7 + i) * 2654435761u;
                if (y > 60 && g >> 29 < 2u)
                    pblend(30 + (int32_t)(g >> 16 & 0xffu) * 180 / 256, y, 0xffd080u, hr == 3 ? 70 : 150);
            }
    }
    rect(24, 6, 192, 4, lerpc(WALL[hr], 0x000000u, 30), 256);   /* the window's frame, the blinds' rail */
    rect(24, 100, 192, 4, lerpc(WALL[hr], 0xffffffu, hr & 1 ? 20 : 90), 256);
    for (y = 112; y < H; y++)                    /* the desk */
        hspan(0, W, y, lerpc(DESK[hr][0], DESK[hr][1], (y - 112) * 256 / (H - 112)), 256);
    hspan(0, W, 112, lerpc(DESK[hr][0], 0xffffffu, 60), 256);
    ellipse_fill(122, 204, 70, 8, 0x000000u, 60);   /* the phone's shadow */
    for (y = 136; y < 200; y++) {                /* the base: wider to the front */
        int32_t w = 50 + (y - 136) * 16 / 64;
        hspan(120 - w, 120 + w, y, lerpc(bd, sh, (y - 136) * 120 / 64), 256);
    }
    rect(54, 200, 132, 6, dk, 256);              /* its front */
    ellipse_fill(76, 136, 13, 5, dk, 256);      /* the cradle's two cups */
    ellipse_fill(164, 136, 13, 5, dk, 256);
    for (y = 0; y < 12; y++)                     /* the receiver on it: a bar, its two ends rounder and fuller */
        hspan(80, 160, 121 + y, y < 5 ? lerpc(bd, 0xffffffu, 50) : bd, 256);
    for (i = 0; i < 2; i++) {
        int32_t cx = i ? 164 : 76;
        ellipse_fill(cx, 129, 15, 9, bd, 256);
        ellipse_fill(cx, 126, 12, 5, lerpc(bd, 0xffffffu, 50), 256);
    }
    for (i = 0; i < 4; i++)                      /* the keys */
        for (j = 0; j < 3; j++) {
            rect(128 + j * 14, 150 + i * 11, 11, 7, lerpc(bd, 0xffffffu, 60), 256);
            hspan(128 + j * 14, 139 + j * 14, 157 + i * 11, dk, 160);
        }
    x0 = 72;                                     /* its window: how long */
    x1 = 152;
    rect(x0 - 2, x1 - 2, 46, 17, dk, 256);
    rect(x0, x1, 42, 13, LCD[hr][0], 256);
    {
        uint32_t m = secs / 60u % 100u, s = secs % 60u, on = LCD[hr][1];
        int32_t a = hr == 3 ? 150 : 256;
        seg7(x0 + 2, x1 + 1, (int)(m / 10u), on, on, a);
        seg7(x0 + 10, x1 + 1, (int)(m % 10u), on, on, a);
        rect(x0 + 18, x1 + 4, 1, 1, on, a);
        rect(x0 + 18, x1 + 8, 1, 1, on, a);
        seg7(x0 + 21, x1 + 1, (int)(s / 10u), on, on, a);
        seg7(x0 + 29, x1 + 1, (int)(s % 10u), on, on, a);
        if (hr == 1)
            ellipse_fill(x0 + 21, x1 + 6, 26, 12, on, 14);
    }
    {                                            /* the hold lamp */
        int32_t a = (int32_t)((hr == 3 ? 120.0f : 190.0f) + 66.0f * sw), g = hr & 1 ? 40 : 18;
        rect(78, 176, 12, 6, dk, 256);
        rect(79, 177, 10, 4, 0xff3a48u, a);
        ellipse_fill(84, 179, 10, 5, 0xff3a48u, (int32_t)((float)g * (1.0f + 1.5f * sw)));
    }
    if (hr == 0 || hr == 2)                      /* the light through the blinds, across the desk and the phone */
        for (y = 112; y < H; y++)
            for (i = 0; i < 7; i++) {
                int32_t xs = -40 + i * 44 + (y - 112) * 3 / 4;
                hspan(xs, xs + 18, y, hr == 2 ? 0xfff0d0u : 0xffffffu, hr == 2 ? 34 : 18);
            }
}

/* CH 02 (4): reversed echoes. A still pool on a terrace, a row of arches far off against the sky, the sky in the
 * water. At the bell its rings go out from the middle, and then come back in, backwards, to where they began; the
 * light in the water trembles with them */
static void pic_rev(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x2c2060u, 0xff94bcu, 0xffd6a0u}, {0x06061cu, 0x1c1a4eu, 0x3c3070u},
                                       {0x9cc4ecu, 0xe8eef8u, 0xfff2dcu}, {0x161220u, 0x342c40u, 0x584a5cu}};
    static const uint32_t WALL[4] = {0x4a2c6cu, 0x2a2650u, 0xb4aac8u, 0x3a3440u};   /* the arches far off */
    static const uint32_t TERR[4][2] = {{0x6a4a7cu, 0x3a2448u}, {0x1a1838u, 0x0c0a1cu}, {0xd8ccdcu, 0xa89cb4u},
                                        {0x3a3440u, 0x1e1a24u}};   /* the terrace: far, near */
    static const uint32_t RIM[4] = {0xe8b8d8u, 0x6a6098u, 0xfff8f4u, 0x8a7c88u};
    static const uint32_t GLINT[4] = {0xffe0b0u, 0xf4ecffu, 0xfffaf0u, 0xc8b8a8u};   /* the sun's, the moon's */
    const int32_t hz = 120, cx = 120, cy = 180, prx = 106, pry = 34, hr = p->hour;
    const uint32_t *sk = SKY[hr];
    float wob = 0.6f, rr[3], ra[3];
    int32_t y, i, k, nr = 0;
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, sk[0], sk[1], sk[2]), 256);
    if (hr == 1)
        moon(120, 50, 10, 5, GLINT[1]);
    else
        ellipse_fill(120, hz - 38, 12, 12, GLINT[hr], hr == 3 ? 150 : 256);   /* (above the arches) */
    rect(0, hz - 24, W, 24, WALL[hr], 256);      /* the arches far off: a wall, its openings the sky */
    for (i = 0; i < 9; i++) {
        int32_t ax = 12 + i * 27;
        for (y = hz - 20; y < hz; y++) {
            int32_t d = y - (hz - 14), w = d >= 0 ? 8 : (int32_t)fm_sqrtf((float)(64 - d * d));
            if (w > 0)
                hspan(ax - w, ax + w, y, grad3(y, 0, hz, sk[0], sk[1], sk[2]), 256);
        }
    }
    hspan(0, W, hz - 24, lerpc(WALL[hr], 0xffffffu, 40), 256);
    for (y = hz; y < H; y++)                     /* the terrace */
        hspan(0, W, y, lerpc(TERR[hr][0], TERR[hr][1], (y - hz) * 256 / (H - hz)), 256);
    if (p->ring_ms < 1600u) {                    /* the rings: out, three, fading as they go */
        float q = (float)p->ring_ms * (1.0f / 1600.0f);
        for (k = 0; k < 3; k++) {
            float r = (q - 0.16f * (float)k) * 1.15f;
            if (r > 0.02f && r < 1.0f) {
                rr[nr] = r;
                ra[nr++] = (1.0f - r) * 200.0f;
            }
        }
        wob += 2.5f * (1.0f - q);
    } else if (p->ring_ms < 3400u) {             /* and back in, backwards: from the edge to the middle, brighter */
        float u = (float)(p->ring_ms - 1600u) * (1.0f / 1800.0f);
        for (k = 0; k < 3; k++) {
            float r = (1.0f - u) * 1.15f - 0.16f * (float)(2 - k) * (1.0f - u * 0.5f);
            if (r > 0.02f && r < 1.0f) {
                rr[nr] = r;
                ra[nr++] = (0.25f + 0.75f * u) * (1.0f - r) * 220.0f + 30.0f;
            }
        }
        wob += 2.5f * u;
    }
    for (y = -pry; y <= pry; y++) {              /* the pool: the sky in it, upside down and darker */
        int32_t w = (int32_t)((float)prx * fm_sqrtf(1.0f - (float)(y * y) / (float)(pry * pry)) + 0.5f),
                sy = hz - 4 - (y + pry) * 2;
        hspan(cx - w, cx + w + 1, cy + y, lerpc(grad3(sy < 0 ? 0 : sy, 0, hz, sk[0], sk[1], sk[2]), 0x000000u, 70), 256);
    }
    for (y = cy - pry + 2; y < cy + pry - 2; y += 2) {   /* the light in it: a column of short strokes, trembling */
        float t = (float)p->t * 0.004f + (float)y * 0.7f, ox = wob * fm_sinf(t), hw = 3.0f + (float)(y - cy + pry) * 0.12f;
        int32_t a = (hr == 2 ? 70 : 120) - (y - cy + pry) * (hr == 2 ? 1 : 2);
        if (a > 0)
            hspan(cx + (int32_t)(ox - hw), cx + (int32_t)(ox + hw) + 1, y, GLINT[hr], a);
    }
    ellipse((float)cx, (float)cy, (float)prx, (float)pry, RIM[hr], 200);   /* its stone edge */
    ellipse((float)cx, (float)cy + 1.0f, (float)prx + 1.0f, (float)pry + 1.0f, RIM[hr], 120);
    for (k = 0; k < nr; k++) {
        ellipse((float)cx, (float)cy, rr[k] * (float)(prx - 4), rr[k] * (float)(pry - 2), GLINT[hr], (int32_t)ra[k]);
        ellipse((float)cx, (float)cy + 1.0f, rr[k] * (float)(prx - 4), rr[k] * (float)(pry - 2), GLINT[hr],
                (int32_t)ra[k] / 3);
    }
}

/* CH 62 (4): a music box running down. On a table by a window, its lid open (a small mirror in it, the window's
 * light), its pinned cylinder and comb: the cylinder turns a step with each note, a tooth of the comb catching the
 * light as it is plucked; as the notes slow, so does it, and when they stop it stands still */
static void pic_box(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x2c2060u, 0xff94bcu, 0xffd6a0u}, {0x06061cu, 0x1c1a4eu, 0x3c3070u},
                                       {0x9cc4ecu, 0xe8eef8u, 0xfff2dcu}, {0x161220u, 0x342c40u, 0x584a5cu}};
    static const uint32_t WALL[4] = {0x3a2440u, 0x0c0c20u, 0xc8b8b0u, 0x1c1a24u};
    static const uint32_t TABLE[4][2] = {{0x6a3c44u, 0x2a1622u}, {0x1a1830u, 0x0a0a18u}, {0xb89070u, 0x7a5844u},
                                         {0x2a2630u, 0x121018u}};   /* far, near */
    static const uint32_t WOOD[4] = {0x8a4a3cu, 0x2a2440u, 0xa86a48u, 0x3a3038u};
    static const uint32_t BRASS[4] = {0xe0a860u, 0x6a6488u, 0xf0c070u, 0x7a6a58u};
    static const uint32_t STEEL[4] = {0xd8d0e0u, 0x8a88b8u, 0xf4f0f0u, 0x8a8890u};
    static const uint32_t LINE[4] = {0xb05a78u, 0x3a2858u, 0xd88c9cu, 0x4a3644u};   /* the lid's lining */
    const int hr = p->hour, cy = 155, cx0 = 76, cx1 = 164;
    const uint32_t *sk = SKY[hr], wd = WOOD[hr], wdk = lerpc(wd, 0x000000u, 110), wlt = lerpc(wd, sk[2], 90);
    float th = 0.41888f * (float)(p->rings % 15u), q = (float)p->ring_ms * (1.0f / 140.0f);   /* (a fifteenth of a
                                                  * turn a step) */
    int32_t y, i;
    if (q < 1.0f)                                /* (the step, eased in over a moment) */
        th -= 0.41888f * (1.0f - q) * (1.0f - q);
    for (y = 0; y < 128; y++)                    /* the wall; the window in it */
        hspan(0, W, y, WALL[hr], 256);
    for (y = 14; y < 104; y++)
        hspan(56, 184, y, grad3(y, 14, 104, sk[0], sk[1], sk[2]), 256);
    if (hr == 1)
        moon(150, 40, 8, 4, 0xf4ecffu);
    else
        ellipse_fill(150, 92, 10, 10, hr == 2 ? 0xfffaf0u : hr == 3 ? 0x9a8890u : 0xffe0a0u, hr == 3 ? 150 : 256);
    rect(52, 10, 136, 4, lerpc(WALL[hr], 0x000000u, 60), 256);   /* its frame, its bars */
    rect(52, 104, 136, 5, lerpc(WALL[hr], 0xffffffu, hr == 1 ? 20 : 60), 256);
    rect(52, 10, 4, 96, lerpc(WALL[hr], 0x000000u, 60), 256);
    rect(184, 10, 4, 96, lerpc(WALL[hr], 0x000000u, 60), 256);
    rect(118, 14, 4, 90, lerpc(WALL[hr], 0x000000u, 40), 256);
    rect(56, 57, 128, 3, lerpc(WALL[hr], 0x000000u, 40), 256);
    for (y = 128; y < H; y++)                    /* the table, the window's light on it */
        hspan(0, W, y, lerpc(TABLE[hr][0], TABLE[hr][1], (y - 128) * 256 / (H - 128)), 256);
    for (y = 128; y < 150; y++) {
        int32_t w = 64 + (y - 128) * 2;
        hspan(120 - w, 120 + w, y, sk[2], (hr == 1 ? 30 : 60) - (y - 128) * 2);
    }
    ellipse_fill(122, 214, 78, 9, 0x000000u, 70);   /* the box's shadow */
    for (y = 94; y < 146; y++) {                 /* the lid, open, leaning back: its edge, its lining, and the small
                                                  * mirror in it */
        int32_t w = 52 + (y - 94) * 8 / 52;
        hspan(120 - w, 120 + w, y, y < 98 ? wlt : wd, 256);
        if (y >= 98)
            hspan(123 - w, 117 + w, y, lerpc(lerpc(LINE[hr], 0x000000u, 90), LINE[hr], (y - 98) * 256 / 48), 256);
    }
    ellipse_fill(120, 118, 22, 14, lerpc(sk[1], sk[2], 120), 230);
    ellipse(120.0f, 118.0f, 23.0f, 15.0f, wlt, 220);
    for (y = 146; y < 170; y++) {                /* its open top: the works' plate, sunk */
        int32_t w = 60 + (y - 146) * 8 / 24;
        hspan(120 - w, 120 + w, y, lerpc(wd, 0x000000u, 160), 256);
    }
    hspan(60, 180, 146, wlt, 256);
    for (y = cy - 8; y <= cy + 8; y++) {         /* the cylinder: brass, rounded by its light */
        int32_t d = y - cy;
        hspan(cx0, cx1, y, lerpc(BRASS[hr], 0x000000u, d * d * 2 + (d > 0 ? d * 7 : 0)), 256);
    }
    rect(cx0 - 5, cy - 8, 5, 16, lerpc(wd, 0x000000u, 60), 256);   /* its bearings */
    rect(cx1, cy - 8, 5, 16, lerpc(wd, 0x000000u, 60), 256);
    for (i = 0; i < 60; i++) {                   /* its pins: those on the side toward us, short bright dashes */
        uint32_t g = (uint32_t)(i + 1) * 2654435761u;
        float a = (float)(g >> 8 & 0xffu) * (6.2832f / 256.0f) + th, ca = fm_cosf(a), sa = fm_sinf(a);
        if (ca > 0.1f) {
            int32_t x = cx0 + 3 + (int32_t)((g >> 16 & 0xffu) * (uint32_t)(cx1 - cx0 - 8) / 256u),
                    yy = cy + (int32_t)(7.5f * sa + (sa < 0.0f ? -0.5f : 0.5f));
            uint32_t pc = lerpc(BRASS[hr], 0xffffffu, 170);
            pblend(x, yy, pc, (int32_t)(ca * 255.0f));
            pblend(x + 1, yy, pc, (int32_t)(ca * 255.0f));
        }
    }
    for (i = 0; i < 18; i++) {                   /* the comb in front of it: its teeth, one caught as it is plucked */
        int32_t x = cx0 + 3 + i * 5, a = 0;
        uint32_t k = ((uint32_t)p->rings * 2654435761u >> 20) % 18u;
        if (p->ring_ms < 600u && (uint32_t)i == k)
            a = 230 - (int32_t)p->ring_ms * 230 / 600;
        rect(x, cy + 7, 2, 8 - i / 6, lerpc(STEEL[hr], 0x000000u, 60), 256);
        if (a)
            rect(x, cy + 7, 2, 8 - i / 6, 0xffffffu, a);
    }
    rect(cx0 - 2, cy + 13, cx1 - cx0 + 4, 3, lerpc(STEEL[hr], 0x000000u, 90), 256);   /* the comb's base */
    for (y = 170; y < 208; y++)                  /* its front */
        hspan(52 - (y - 170) / 12, 188 + (y - 170) / 12, y, lerpc(wd, wdk, (y - 170) * 200 / 38), 256);
    hspan(52, 188, 170, wlt, 256);
    rect(110, 184, 20, 3, lerpc(BRASS[hr], 0x000000u, 80), 256);   /* its keyhole's plate */
    rect(190, 182, 6, 3, lerpc(BRASS[hr], 0x000000u, 60), 256);   /* the key, at its side */
    ellipse_fill(200, 177, 4, 6, lerpc(BRASS[hr], 0x000000u, 40), 256);
    ellipse_fill(200, 189, 4, 6, lerpc(BRASS[hr], 0x000000u, 40), 256);
}

/* CH 03 (5): a song you cannot recall, in a dream. A doorway standing alone on a pale floor, the hour's sky around
 * it. While the line is sung, another place shows through it (a bright day by the sea); as the singing breaks off
 * it fogs, until the doorway frames only what is behind it */
static void pic_dream(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x2c2060u, 0xff94bcu, 0xffd6a0u}, {0x06061cu, 0x1c1a4eu, 0x3c3070u},
                                       {0x9cc4ecu, 0xe8eef8u, 0xfff2dcu}, {0x161220u, 0x342c40u, 0x584a5cu}};
    static const uint32_t FLOOR[4][2] = {{0xe8b0c8u, 0x6a3c70u}, {0x2a2858u, 0x0c0c24u}, {0xf4ece8u, 0xc8b8c4u},
                                         {0x4a4250u, 0x1e1a24u}};   /* far, near */
    static const uint32_t FRAME[4] = {0xfff0f4u, 0x8a88c8u, 0xfffaf4u, 0x9a909cu};
    static float clr;                            /* how clearly it is remembered, 0..1 (eased: in quickly, out slowly) */
    static uint32_t lt;
    const int hr = p->hour, hz = 132, x0 = 92, x1 = 148, y0 = 62, y1 = 172, fw = 6;
    const uint32_t *sk = SKY[hr];
    float dt = fm_clampf((float)(p->t - lt), 0.0f, 200.0f), want = p->ring_ms < 700u ? 1.0f : 0.0f;
    int32_t y, i, a;
    lt = p->t;
    clr += (want - clr) * dt / (dt + (want > clr ? 350.0f : 2600.0f));
    a = (int32_t)(clr * 256.0f);
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, sk[0], sk[1], sk[2]), 256);
    if (hr == 1)
        moon(60, 40, 9, 4, 0xf4ecffu);
    for (y = hz; y < H; y++)                     /* the floor, pale, a faint grid going away */
        hspan(0, W, y, lerpc(FLOOR[hr][0], FLOOR[hr][1], (y - hz) * 256 / (H - hz)), 256);
    for (i = -6; i <= 6; i++) {
        int32_t xb = 120 + i * 44;
        for (y = hz + 1; y < H; y++)
            pblend(120 + (xb - 120) * (y - hz) / (H - hz), y, sk[2], 40);
    }
    for (i = 0; i < 7; i++) {
        int32_t yy = hz + (int32_t)(108.0f * (float)(i * i + i) / 56.0f);
        if (yy < H)
            hspan(0, W, yy, sk[2], 30);
    }
    for (y = y0 + fw; y < y1; y++) {             /* through the doorway: the remembered place, as clear as it is */
        int32_t sea = y0 + fw + (y1 - y0 - fw) * 55 / 100;
        uint32_t m = y < sea ? grad3(y, y0 + fw, sea, 0x6aa8e8u, 0xa8d4f4u, 0xe8f4ffu)
                             : lerpc(0x3a78b8u, 0x205890u, (y - sea) * 256 / (y1 - sea));
        if (a > 0)
            hspan(x0 + fw, x1 - fw, y, m, a);
    }
    if (a > 0) {
        ellipse_fill(128, y0 + fw + 22, 7, 7, 0xfffcf0u, a);
        for (y = y0 + fw + (y1 - y0 - fw) * 55 / 100 + 2; y < y1; y += 3)   /* the sun's path on the sea */
            hspan(124 + (y & 2), 133 - (y & 2), y, 0xfff4d8u, a * 2 / 3);
    }
    rect(x0, y0, fw, y1 - y0, FRAME[hr], 256);   /* the doorway: its posts, its lintel */
    rect(x1 - fw, y0, fw, y1 - y0, FRAME[hr], 256);
    rect(x0 - 3, y0 - 5, x1 - x0 + 6, fw + 5, FRAME[hr], 256);
    rect(x0 + fw - 1, y0 + fw, 1, y1 - y0 - fw, lerpc(FRAME[hr], 0x000000u, 70), 256);
    rect(x1 - 1, y0, 1, y1 - y0, lerpc(FRAME[hr], 0x000000u, 70), 256);
    for (y = 0; y < 26; y++) {                   /* and in the floor, faint */
        int32_t ry = y1 + y, al = 70 - y * 70 / 26;
        if (ry >= H)
            break;
        hspan(x0, x0 + fw, ry, FRAME[hr], al);
        hspan(x1 - fw, x1, ry, FRAME[hr], al);
        if (a > 0)
            hspan(x0 + fw, x1 - fw, ry, 0x6aa8e8u, al * a / 256);
    }
}

/* CH 06 (5): a loading that never ends. In the hour's sky, nothing but a ring of dots going round (a dot on with
 * each note) and under it a thin bar, filled as far as the music has climbed: almost full, then back */
static void pic_load(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x2c2060u, 0xff94bcu, 0xffd6a0u}, {0x06061cu, 0x1c1a4eu, 0x3c3070u},
                                       {0x9cc4ecu, 0xe8eef8u, 0xfff2dcu}, {0x161220u, 0x342c40u, 0x584a5cu}};
    static const uint32_t INK[4] = {0xfff4fau, 0xb8c0ffu, 0x6a7ab0u, 0xc8b8c8u};
    static float fill;                           /* the bar, eased toward how far it has got */
    static uint32_t lt;
    const int hr = p->hour, cx = 120, cy = 104, bx0 = 56, bx1 = 184, by = 168;
    const uint32_t *sk = SKY[hr], ink = INK[hr];
    float dt = fm_clampf((float)(p->t - lt), 0.0f, 200.0f), want = 0.3f + 0.11f * (float)p->load, q;
    int32_t y, i, on = (int32_t)(p->rings % 12u), w;
    lt = p->t;
    fill += (want - fill) * dt / (dt + 900.0f);
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, sk[0], sk[1], sk[2]), 256);
    if (hr == 1)
        moon(196, 36, 8, 4, 0xf4ecffu);
    q = p->ring_ms < 160u ? (float)p->ring_ms * (1.0f / 160.0f) : 1.0f;   /* (the newest dot coming on) */
    for (i = 0; i < 12; i++) {                   /* the ring: the newest dot brightest, the four before it fading */
        float a = (float)i * (6.2832f / 12.0f) - 1.5708f;
        int32_t age = (on - i + 12) % 12, al = age < 5 ? 230 - age * 45 : 30;
        if (age == 0)
            al = 30 + (int32_t)(200.0f * q);
        else if (age < 5)
            al = 230 - age * 45 + (int32_t)(45.0f * (1.0f - q));
        ellipse_fill(cx + (int32_t)(30.0f * fm_cosf(a)), cy + (int32_t)(30.0f * fm_sinf(a)), 4, 4, ink, al);
    }
    rect(bx0 - 1, by - 1, bx1 - bx0 + 2, 8, ink, 90);   /* the bar: its groove, how far it is filled */
    rect(bx0, by, bx1 - bx0, 6, sk[0], 120);
    w = (int32_t)(fill * (float)(bx1 - bx0));
    rect(bx0, by, w, 6, ink, 220);
    rect(bx0, by, w, 2, 0xffffffu, 60);
}

/* CH 09 (5): the atrium where only the fountain moves. From a balcony high up: across the well the floors stacked,
 * every shop shut, the skylight over them; far below, the fountain, its jets rising and falling as high as the
 * music's are this bar (eased), a glint at their tops at each note */
static void pic_fount(const pic_t *p)
{
    static const uint32_t SKY[4][2] = {{0xfffafcu, 0xffd8ecu}, {0x0a0a24u, 0x1c1a4eu}, {0xeef4ffu, 0xfff6e8u},
                                       {0x1a1626u, 0x2e2838u}};   /* the skylight */
    static const uint32_t WALL[4] = {0xf2cce2u, 0x26224au, 0xe4e0eeu, 0x3a3440u};   /* the floors across */
    static const uint32_t SHUT[4][2] = {{0xe0d2e6u, 0xbca8c8u}, {0x343060u, 0x221e44u}, {0xd8d6e4u, 0xb4b0c8u},
                                        {0x4a4450u, 0x302c38u}};  /* the shutters: their slats, between */
    static const uint32_t SLAB[4] = {0xfff7fbu, 0x4a4880u, 0xfafcffu, 0x5a5262u};   /* the balconies' edges */
    static const uint32_t FLOOR[4][2] = {{0xe8bcd6u, 0xfff0f6u}, {0x100e28u, 0x201c44u}, {0xd0d4e4u, 0xf2f2f8u},
                                         {0x24202au, 0x363040u}};  /* the floor far below: far, near */
    static const uint32_t WATER[4] = {0x7ee4f4u, 0x2aa8d0u, 0x3cb0f0u, 0x4a7a8au};
    static const uint32_t JET[4] = {0x40bce0u, 0xb8f4ffu, 0x5aa8e8u, 0xa8c8d0u};   /* (by day deeper than the floor) */
    static const int8_t JX[5] = {-34, -17, 0, 17, 34};
    static const uint8_t JH[5] = {40, 64, 100, 64, 40};   /* (of the middle's, %) */
    static float jh;                             /* the jets' height, eased toward the music's */
    static uint32_t lt;
    const int hr = p->hour, cx = 120, cy = 200;
    float dt = fm_clampf((float)(p->t - lt), 0.0f, 200.0f), gl;
    int32_t y, i, f, k;
    lt = p->t;
    jh += ((float)p->jet * 0.2f - jh) * dt / (dt + 350.0f);
    for (y = 0; y < 24; y++)                     /* the skylight, its frames */
        hspan(0, W, y, lerpc(SKY[hr][0], SKY[hr][1], y * 256 / 24), 256);
    for (i = 0; i < 9; i++)
        rect(i * 30, 0, 2, 24, SLAB[hr], 170);
    rect(0, 11, W, 2, SLAB[hr], 120);
    for (f = 0; f < 3; f++) {                    /* the floors across the well: a row of shut shops, its balcony;
                                                  * each further down a little darker, a little smaller */
        int32_t y0 = 24 + f * 40, sh = 30 - f * 2, n = 5 + f, w = W / n;
        rect(0, y0, W, 40, lerpc(WALL[hr], 0x000000u, f * 22), 256);
        for (i = 0; i < n; i++)
            for (y = y0 + 6; y < y0 + 6 + sh; y += 3) {
                rect(i * w + 4, y, w - 8, 2, lerpc(SHUT[hr][0], 0x000000u, f * 22), 256);
                rect(i * w + 4, y + 2, w - 8, 1, lerpc(SHUT[hr][1], 0x000000u, f * 22), 256);
            }
        rect(0, y0 + 36, W, 4, lerpc(SLAB[hr], 0x000000u, f * 18), 256);   /* the balcony's edge, its glass */
        rect(0, y0 + 28, W, 8, 0xffffffu, hr & 1 ? 14 : 40);
    }
    if (hr != 2)                                 /* the only light on up there: a way out */
        rect(30, 31, 10, 5, 0x3cc878u, hr == 0 ? 200 : 256);
    for (y = 144; y < H; y++)                    /* the floor far below */
        hspan(0, W, y, lerpc(FLOOR[hr][0], FLOOR[hr][1], (y - 144) * 256 / (H - 144)), 256);
    for (k = 0; k < 6; k++)                      /* its tiles' seams, wider apart as they come near */
        hspan(0, W, 148 + k * k * 3, lerpc(FLOOR[hr][0], 0xffffffu, 60), 70);
    ellipse_fill(cx, cy, 58, 14, lerpc(FLOOR[hr][1], 0xffffffu, 90), 256);   /* the basin: its rim, the water */
    ellipse_fill(cx, cy, 54, 11, WATER[hr], 256);
    ellipse_fill(cx, cy - 2, 40, 6, lerpc(WATER[hr], 0xffffffu, 50), 120);
    gl = p->ring_ms < 240u ? 1.0f - (float)p->ring_ms * (1.0f / 240.0f) : 0.0f;
    for (i = 0; i < 5; i++) {                    /* the jets: up, and at the top falling away to both sides */
        float x = (float)(cx + JX[i]), h = (6.0f + 84.0f * jh) * (float)JH[i] * 0.01f, top = (float)cy - 2.0f - h;
        float fw = 4.0f + h * 0.14f;             /* (how far it falls out to the sides) */
        rect((int32_t)x + 1, (int32_t)top + 2, 1, (int32_t)h - 2, lerpc(FLOOR[hr][0], 0x000000u, 90), 70);
        rect((int32_t)x - 1, (int32_t)top, 3, (int32_t)h, JET[hr], 110);
        rect((int32_t)x, (int32_t)top, 1, (int32_t)h, JET[hr], 230);
        if (h > 3.0f) {
            quad(x, top, x - fw * 0.6f, top - 3.0f, x - fw, top + h * 0.45f, 0, JET[hr], 150);
            quad(x, top, x + fw * 0.6f, top - 3.0f, x + fw, top + h * 0.45f, 0, JET[hr], 150);
        }
        if (gl > 0.0f)
            dot(x, top, 1, 0xffffffu, (int32_t)(gl * (i == 2 ? 230.0f : 140.0f)));
    }
    ellipse_fill(cx, cy - 3, 44, 5, JET[hr], (int32_t)(30.0f + 50.0f * jh));   /* the spray over the pool */
    rect(0, 222, W, 3, SLAB[hr], 256);           /* the balcony we stand on: its rail, its glass, its posts */
    rect(0, 225, W, H - 225, 0xffffffu, hr & 1 ? 20 : 50);
    for (i = 0; i < 4; i++)
        rect(i * 79, 222, 3, H - 222, lerpc(SLAB[hr], 0x000000u, 40), 256);
}

/* CH 12 (5): the reception in an afternoon nobody comes. The company's front desk from the visitor's side: its globe
 * and name on the wall behind, a clock, a plant, the bell on the counter (catching the light when the music's bell
 * sounds); the light through the blinds lying slant on the wall, moving slowly as the afternoon goes */
static void pic_desk(const pic_t *p)
{
    static const uint32_t WALL[4][2] = {{0xe8d0b8u, 0xd0b294u}, {0x1c1a3au, 0x121028u}, {0xdce2eau, 0xc8d0dcu},
                                        {0x2a2630u, 0x1e1a24u}};   /* the wall behind: top, bottom */
    static const uint32_t SUN[4] = {0xffe8b0u, 0x8c9cd8u, 0xffffffu, 0};   /* the light through the blinds */
    static const uint32_t TOP[4] = {0xfaf4ecu, 0x3a3866u, 0xffffffu, 0x4a4450u};   /* the counter: its top */
    static const uint32_t FRONT[4][2] = {{0xb89878u, 0x8c7058u}, {0x24203cu, 0x16142au}, {0xc8c4ccu, 0xa8a4b4u},
                                         {0x302a34u, 0x221e26u}};   /* its front: top, bottom */
    static const uint32_t INK[4] = {0x6a8ca8u, 0x7ef0ffu, 0x7a8ca0u, 0x5a6470u};   /* the globe, the name */
    const int hr = p->hour;
    const float gx = 92, gy = 56, gr = 22, ca = 0.55f;
    float drift = (float)(p->t % 3600000u) * (1.0f / 60000.0f);   /* (px: the light's slow way across, an hour round) */
    int32_t y, i, k;
    for (y = 0; y < 150; y++)
        hspan(0, W, y, lerpc(WALL[hr][0], WALL[hr][1], y * 256 / 150), 256);
    if (SUN[hr])                                 /* the blinds' light: slant bands, one under another */
        for (k = 0; k < 7; k++)
            for (y = 0; y < 8; y++) {
                int32_t yy = 18 + k * 16 + y, x0 = -40 + (int32_t)(drift) + (yy - 18) / 2;
                if (yy < 150)
                    hspan(x0, x0 + 110, yy, SUN[hr], hr == 1 ? 26 : 96 - k * 7);
            }
    ellipse(gx, gy, gr, gr, INK[hr], 200);       /* the company's globe, still; its name */
    for (k = 0; k < 6; k++)
        ellipse(gx, gy, fm_fabsf(fm_cosf(ca + (float)k * FM_PI / 6.0f)) * gr, gr, INK[hr], 150);
    for (k = -2; k <= 2; k++) {
        float yy = gy + (float)k * gr / 3.0f, ww = fm_sqrtf(gr * gr - ((float)k * gr / 3.0f) * ((float)k * gr / 3.0f));
        ellipse(gx, yy, ww, ww * 0.18f, INK[hr], 150);
    }
    jp_mid(JP_COMPANY, (int32_t)gx, 100, INK[hr], hr == 3 ? 150 : 230);
    if (!under_name(p, 173, 35, 65)) {           /* the clock: an afternoon's hour, its seconds stepping (away
                                                  * while the programme's name in English runs into it) */
        const float kx = 188, ky = 50, kr = 15;
        float s = (float)((p->t / 1000u) % 60u) * (FM_TWO_PI / 60.0f), m = (float)(p->t % 3600000u) * (FM_TWO_PI / 3600000.0f),
              h = (3.0f + (float)(p->t % 3600000u) * (1.0f / 3600000.0f)) * (FM_TWO_PI / 12.0f);
        ellipse_fill((int32_t)kx, (int32_t)ky, (int32_t)kr, (int32_t)kr, lerpc(TOP[hr], WALL[hr][0], 60), 256);
        ellipse(kx, ky, kr, kr, lerpc(FRONT[hr][1], 0x000000u, 40), 230);
        for (k = 0; k < 12; k++)
            dot(kx + 12.0f * fm_sinf((float)k * FM_TWO_PI / 12.0f), ky - 12.0f * fm_cosf((float)k * FM_TWO_PI / 12.0f), 0,
                FRONT[hr][1], 200);
        line_a(kx, ky, kx + 7.0f * fm_sinf(h), ky - 7.0f * fm_cosf(h), FRONT[hr][1], 256);
        line_a(kx, ky, kx + 11.0f * fm_sinf(m), ky - 11.0f * fm_cosf(m), FRONT[hr][1], 256);
        line_a(kx, ky, kx + 12.0f * fm_sinf(s), ky - 12.0f * fm_cosf(s), 0xc04050u, 200);
    }
    rect(0, 146, W, 10, TOP[hr], 256);           /* the counter: its top, its front, the seams of its panels */
    rect(0, 156, W, 2, lerpc(TOP[hr], 0x000000u, 50), 256);
    for (y = 158; y < H; y++)
        hspan(0, W, y, lerpc(FRONT[hr][0], FRONT[hr][1], (y - 158) * 256 / (H - 158)), 256);
    for (i = 1; i < 4; i++)
        rect(i * 60, 158, 1, H - 158, lerpc(FRONT[hr][1], 0x000000u, 50), 200);
    rect(26, 132, 16, 14, lerpc(FRONT[hr][0], 0x000000u, 30), 256);   /* the plant: its pot, its leaves */
    for (k = 0; k < 5; k++) {
        float a = -FM_PI / 2.0f + ((float)k - 2.0f) * 0.5f;
        quad(34, 132, 34 + fm_cosf(a) * 8.0f, 132 + fm_sinf(a) * 14.0f, 34 + fm_cosf(a) * 16.0f, 126 + fm_sinf(a) * 12.0f,
             1, hr & 1 ? 0x2a5a50u : 0x4f8b74u, 256);
    }
    rect(112, 136, 30, 10, lerpc(TOP[hr], 0x000000u, 25), 256);   /* the name's stand, nobody's name on it */
    rect(112, 136, 30, 2, lerpc(TOP[hr], 0xffffffu, 80), 256);
    ellipse_fill(176, 142, 9, 6, lerpc(TOP[hr], 0x8a7a50u, 140), 256);   /* the bell: its dome, its button, its
                                                  * base */
    ellipse_fill(176, 141, 7, 4, lerpc(TOP[hr], 0xd8c890u, 150), 256);
    rect(175, 134, 2, 3, lerpc(TOP[hr], 0x6a5a40u, 160), 256);
    rect(166, 145, 20, 2, lerpc(TOP[hr], 0x000000u, 60), 256);
    glint(180.0f, 138.0f, 8, p->ring_ms, hr == 1 ? 0xf4ecffu : 0xfffaf0u);
}

/* CH 02 (5): the song in the room beyond the wall. Our room, dim; in its wall the door to the next, shut: the
 * light of the room beyond under it and through its keyhole, as bright as the song is loud, its colours turning;
 * when the door opens (the song all there) its light falls in across the floor, and it shuts again */
static void pic_wall(const pic_t *p)
{
    static const uint32_t WALL[4][2] = {{0x3a2a5cu, 0x2a1e44u}, {0x14142eu, 0x0c0c20u}, {0x8c94b0u, 0x6c7494u},
                                        {0x262230u, 0x1a1822u}};   /* our wall: top, bottom */
    static const uint32_t FLR[4][2] = {{0x241a38u, 0x34264cu}, {0x0a0a18u, 0x14142au}, {0x5c6480u, 0x78809cu},
                                       {0x16141cu, 0x201c28u}};    /* our floor: far, near */
    static const uint32_t DOOR[4] = {0x4c3a70u, 0x20203eu, 0xa4aac4u, 0x34303eu};
    static const uint32_t PARTY[3] = {0xff70c0u, 0xa078ffu, 0x60d8ffu};   /* the light beyond, turning */
    static float dr;                             /* the door: how far open, eased */
    static uint32_t lt;
    const int hr = p->hour;
    const int32_t dx0 = 84, dx1 = 144, dy0 = 58, dy1 = 178;
    float dt = fm_clampf((float)(p->t - lt), 0.0f, 200.0f), u = (float)(p->t % 9000u) * (3.0f / 9000.0f), lv;
    int32_t y, i, k = (int32_t)u, sl, a;
    uint32_t lc = lerpc(PARTY[k % 3], PARTY[(k + 1) % 3], (int32_t)((u - (float)k) * 256.0f));
    lt = p->t;
    dr += ((p->door ? 1.0f : 0.0f) - dr) * dt / (dt + 260.0f);
    lv = (hr == 3 ? 0.5f : 1.0f) * (0.35f + 0.65f * fm_clampf(p->lv, 0.0f, 1.0f));
    for (y = 0; y < dy1; y++)
        hspan(0, W, y, lerpc(WALL[hr][0], WALL[hr][1], y * 256 / dy1), 256);
    for (y = dy1; y < H; y++)
        hspan(0, W, y, lerpc(FLR[hr][0], FLR[hr][1], (y - dy1) * 256 / (H - dy1)), 256);
    if (hr == 2)                                 /* morning: a window's light on our wall, from the right */
        for (y = 30; y < 150; y++)
            hspan(176 + (y - 30) / 4, 232 + (y - 30) / 4, y, 0xfff6e8u, 40);
    rect(172, 72, 36, 46, lerpc(WALL[hr][0], 0x000000u, 60), 256);   /* a frame on our wall, its picture dark */
    rect(175, 75, 30, 40, lerpc(WALL[hr][1], 0xffffffu, 30), 256);
    rect(dx0 - 5, dy0 - 5, dx1 - dx0 + 10, 5, lerpc(DOOR[hr], 0xffffffu, 40), 256);   /* the door's frame */
    rect(dx0 - 5, dy0, 5, dy1 - dy0, lerpc(DOOR[hr], 0xffffffu, 40), 256);
    rect(dx1, dy0, 5, dy1 - dy0, lerpc(DOOR[hr], 0xffffffu, 40), 256);
    sl = dx0 + (int32_t)((float)(dx1 - dx0) * 0.82f * dr);   /* the door: hinged on the right, swinging away */
    if (sl > dx0) {                              /* the room beyond, through the gap: its light */
        rect(dx0, dy0, sl - dx0, dy1 - dy0, lerpc(lc, 0x000000u, 70), 256);
        rect(dx0, dy0, sl - dx0, dy1 - dy0, 0xffffffu, 40);
        for (y = dy1; y < H; y++) {              /* and fallen across our floor, widening */
            int32_t d = y - dy1;
            hspan(dx0 - d * 2 / 3, sl + d / 4, y, lc, (int32_t)(170.0f * dr) - d);
        }
    }
    rect(sl, dy0, dx1 - sl, dy1 - dy0, DOOR[hr], 256);
    if (dx1 - sl > 24) {                         /* its panels, its handle, its keyhole (shut, the light in it) */
        int32_t w = dx1 - sl;
        rect(sl + w / 6, dy0 + 10, w * 2 / 3, 44, lerpc(DOOR[hr], 0x000000u, 40), 256);
        rect(sl + w / 6, dy0 + 64, w * 2 / 3, 44, lerpc(DOOR[hr], 0x000000u, 40), 256);
        rect(sl + 6, 120, 6, 3, lerpc(DOOR[hr], 0xffffffu, 90), 256);
        a = (int32_t)(lv * 256.0f * (1.0f - dr));
        rect(sl + 8, 126, 2, 4, lc, a);
    }
    a = (int32_t)(lv * 256.0f * (1.0f - dr));    /* under it, the light beyond (round its edges a little), and on
                                                  * our floor */
    rect(dx0, dy1 - 3, dx1 - dx0, 3, lc, a);
    rect(dx0, dy1 - 3, dx1 - dx0, 1, 0xffffffu, a / 3);
    rect(sl - 1, dy0, 1, dy1 - dy0, lc, a / 4);
    rect(dx1, dy0, 1, dy1 - dy0, lc, a / 4);
    for (i = 0; i < 16; i++)
        hspan(dx0 - i * 2, dx1 + i * 2, dy1 + i, lc, a * (16 - i) / 40);
}

/* CH 62 (5): the seats after the end credits. A cinema from the back rows: the seats empty, the screen far off; on
 * it the credits rolling up while the music plays; when it ends the screen goes blank in the projector's light, the
 * house lights come up a little, and the credits begin again */
static void pic_seats(const pic_t *p)
{
    static const uint32_t ROOM[4][2] = {{0x2a0e1cu, 0x48182eu}, {0x0a0a1cu, 0x14142eu}, {0x5a4450u, 0x7a5c64u},
                                        {0x16121au, 0x221a24u}};   /* the walls: top, bottom (house lights down) */
    static const uint32_t SEAT[4] = {0x6a1a34u, 0x1e1a40u, 0x8a4a5au, 0x2e2230u};
    static const uint32_t BLANK[4] = {0xe8e4f0u, 0xb8c0e8u, 0xf4f0f0u, 0x8a8494u};   /* the screen, lit, nothing on it */
    static float lit;                            /* the house lights, eased (0 down, 1 up) */
    static uint32_t lt;
    const int hr = p->hour;
    const int32_t sx0 = 40, sx1 = 200, sy0 = 22, sy1 = 102;
    float dt = fm_clampf((float)(p->t - lt), 0.0f, 200.0f), up = hr == 3 ? 0.4f : 1.0f;
    int32_t y, i, r, k, off;
    lt = p->t;
    lit += ((p->roll ? 0.0f : up) - lit) * dt / (dt + 2500.0f);
    for (y = 0; y < H; y++)
        hspan(0, W, y, lerpc(lerpc(ROOM[hr][0], ROOM[hr][1], y * 256 / H), 0xffe8d0u, (int32_t)(lit * 50.0f)), 256);
    rect(sx0 - 3, sy0 - 3, sx1 - sx0 + 6, sy1 - sy0 + 6, 0x000000u, 160);   /* the screen's black border */
    if (p->roll) {                               /* the credits: lines of names rolling up, a gap between groups */
        rect(sx0, sy0, sx1 - sx0, sy1 - sy0, 0x08080cu, 256);
        off = (int32_t)((p->t / 90u) % 1200u);
        for (k = 0; k < 12; k++) {
            int32_t n = off / 10 + k, yy = sy1 - (off % 10) - k * 10 + 4;
            uint32_t h = (uint32_t)n * 2654435761u;
            int32_t w = 12 + (int32_t)(h >> 28) * 3;
            if (n % 7 == 6 || yy < sy0 + 2 || yy > sy1 - 4 || under_name(p, 116 - w, yy, yy + 1))   /* (and
                                                  * behind the programme's name, while it shows) */
                continue;
            if (h >> 26 & 1u) {                  /* a role and a name, apart */
                rect(116 - w, yy, w, 2, 0xd8d4e0u, 190);
                rect(124, yy, w * 3 / 4, 2, 0xf4f0f8u, 230);
            } else
                rect(120 - w / 2, yy, w, 2, 0xf4f0f8u, 230);
        }
    } else
        rect(sx0, sy0, sx1 - sx0, sy1 - sy0, lerpc(0x08080cu, BLANK[hr], (int32_t)(256.0f * lit / up)),
             256);
    for (y = 0; y < 60; y++) {                   /* the projector's light over us, its dust */
        int32_t w = 6 + y * 3;
        hspan(120 - w / 2, 120 + w / 2, H - 1 - y * 2 - 8, 0xfff8f0u, p->roll ? 6 : 10);
    }
    for (r = 0; r < 4; r++) {                    /* the seats: rows of backs, nearer and bigger as they come down */
        int32_t yy = 128 + r * r * 8 + r * 14, sw = 16 + r * 6, sh = 12 + r * 5, n = W / sw + 2;
        uint32_t c = lerpc(SEAT[hr], 0x000000u, 120 - r * 30), rim = lerpc(SEAT[hr], 0xffffffu, 140);
        for (i = 0; i < n; i++) {
            int32_t x = i * sw - (r & 1) * sw / 2;
            ellipse_fill(x + sw / 2, yy, sw / 2 - 1, sh / 3, c, 256);
            rect(x + 1, yy, sw - 2, sh, c, 256);
            rect(x + 3, yy - sh / 3, sw - 6, 1, rim, 90 - r * 15);   /* (the screen's light on its top) */
        }
        rect(0, yy + sh, W, 2, lerpc(c, 0x000000u, 100), 256);
    }
}

/* CH 03 (6): karaoke with no one singing. A ferris wheel turning slowly by the water at dusk, its lights on, a town
 * low beyond; the words below, two lines, coloured in as the line would be sung (two bars a line; no one sings it):
 * the verse's two pairs, the chorus's one; at a song's start, who wrote it (no one) */
static int32_t jp_clip(int id, int32_t x, int32_t base, uint32_t c, int32_t a, int32_t x0, int32_t x1)   /* jp, from x0
                                                  * to x1 only */
{
    int32_t w = JP[id].w, h = JP[id].h, y0 = base - JP[id].asc, i, j, bpr = (w + 1) / 2;
    const uint8_t *d = JP_DATA + JP[id].off;
    if (y0 + h + cv_oy <= cv_y0 || y0 + cv_oy >= cv_y1)
        return x + w;
    for (j = 0; j < h; j++)
        for (i = 0; i < w && x + i < x1; i++) {
            uint32_t v = d[j * bpr + i / 2];
            if (x + i < x0)
                continue;
            v = (i & 1) ? (v & 15u) : (v >> 4);
            if (v)
                pblend(x + i, y0 + j, c, (int32_t)v * a / 15);
        }
    return x + w;
}
static void kara_line(int id, int32_t x, int32_t base, float wipe)   /* a line of the words: edged, white, the sung
                                                  * part pink */
{
    static const int8_t E[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    int k;
    for (k = 0; k < 4; k++)
        jp(id, x + E[k][0], base + E[k][1], 0x1a1040u, 256);
    jp(id, x, base, 0xffffffu, 256);
    if (wipe > 0.0f)
        jp_clip(id, x, base, 0xff5ab4u, 256, x, x + (int32_t)((float)JP[id].w * wipe));
}
static void pic_karaoke(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x2a1f5au, 0xd86fa0u, 0xffb38au}, {0x0a0820u, 0x1a1440u, 0x3a2a6au},
                                       {0x8fc8f0u, 0xffd6e6u, 0xfff0d8u}, {0x2a1f5au, 0xd86fa0u, 0xffb38au}};
    static const uint32_t CAB[6] = {0xff8ac4u, 0x7ad8e0u, 0xffe14au, 0xb9a4ffu, 0xff9a6au, 0x9ff0b0u};
    static const uint8_t TOWN[10] = {10, 16, 8, 22, 12, 18, 9, 24, 13, 7};
    const int hr = p->hour & 3, lit = hr != 2 && hr != 3;   /* (the morning: its lights off; the broadcast's end:
                                                  * closed) */
    const float cx = 150.0f, cy = 88.0f, R = 58.0f, th = (float)p->t * 0.00011f;
    static const uint8_t PAIR[3][2] = {{JP_LY_0, JP_LY_1}, {JP_LY_4, JP_LY_5}, {JP_LY_3, JP_LY_2}};
    uint32_t g = p->kbar % 4u, pr = p->kbar / 8u % 2u ? 2u : p->kbar / 4u % 2u;
    int32_t y, k;
    for (y = 0; y < 150; y++)
        hspan(0, W, y, grad3(y, 0, 150, SKY[hr][0], SKY[hr][1], SKY[hr][2]), 256);
    for (y = 150; y < H; y++)                    /* the water: the sky upside down, darker */
        hspan(0, W, y, lerpc(grad3(299 - y, 0, 150, SKY[hr][0], SKY[hr][1], SKY[hr][2]), 0x0a0820u, 110 + (y - 150)),
              256);
    for (k = 0; k < 10; k++)                     /* the town beyond, low */
        rect(k * 9, 150 - TOWN[k], 9, TOWN[k], 0x1a1030u, 256);
    if (lit)
        for (k = 0; k < 10; k += 2)
            rect(k * 9 + 3, 150 - TOWN[k] + 4, 2, 2, 0xffd08au, 200);
    thick(cx, cy, cx - 30.0f, 150.0f, 0x3a2a5au, 256);   /* its legs */
    thick(cx, cy, cx + 30.0f, 150.0f, 0x3a2a5au, 256);
    for (k = 0; k < 12; k++) {                   /* the spokes, the cars hanging from the rim */
        float a = th + (float)k * 0.5236f, x = cx + R * fm_cosf(a), yy = cy + R * fm_sinf(a);
        line_a(cx, cy, x, yy, 0x4a3a6au, 170);
        rect((int32_t)x - 4, (int32_t)yy + 2, 8, 7, lerpc(CAB[k % 6], 0x2a1f5au, hr == 1 ? 120 : 40), 256);
        rect((int32_t)x, (int32_t)yy, 1, 3, 0x3a2a5au, 256);
    }
    ellipse(cx, cy, R, R, 0x4a3a6au, 256);
    ellipse(cx, cy, R - 3.0f, R - 3.0f, 0x4a3a6au, 200);
    ellipse_fill((int32_t)cx, (int32_t)cy, 5, 5, 0x3a2a5au, 256);
    if (lit)
        for (k = 0; k < 24; k++) {               /* its lights round the rim, chasing */
            float a = th + (float)k * 0.2618f;
            int on = (k + (int)(p->t / 400u)) % 3 == 0;
            dot(cx + (R - 1.5f) * fm_cosf(a), cy + (R - 1.5f) * fm_sinf(a), 0, on ? 0xfff1b0u : 0xff8ac4u, on ? 256 : 110);
        }
    for (y = 156; y < 196; y += 3) {             /* its light on the water, wavering */
        int32_t off = (int32_t)(4.0f * fm_sinf((float)y * 0.3f + (float)p->t * 0.004f));
        hspan((int32_t)cx - 26 + off, (int32_t)cx + 26 + off, y, lit ? 0xffb3d9u : 0xe0d0e8u, (196 - y) * 2);
    }
    if (p->kbar < 2u)                            /* (a song's start: who wrote it) */
        kara_line(JP_CREDIT, 120 - JP[JP_CREDIT].w / 2, 176, 0.0f);
    kara_line(PAIR[pr][0], 14, 204, g < 2u ? ((float)g + p->kfrac) * 0.5f : 1.0f);   /* the words: the first line
                                                  * sung over two bars, the second over the next two, right aligned */
    kara_line(PAIR[pr][1], 226 - JP[PAIR[pr][1]].w, 226, g < 2u ? 0.0f : ((float)(g - 2u) + p->kfrac) * 0.5f);
}
/* CH 09 (6): the waltz before closing. A shop's front, its shutter half down, its light still on inside (shelves, a
 * mannequin), its glow on the polished floor; the ceiling's lights above; on the sign, the day's thanks going by.
 * Night: half the ceiling's lights off, the shop dimmer; morning: light; the broadcast's end: all off but the exit's
 * green sign */
static void pic_waltz(const pic_t *p)
{
    static const uint32_t WALL[4][2] = {{0x2e2650u, 0x54407au}, {0x120e24u, 0x221a3cu}, {0xa89ccau, 0xd8cceau},
                                        {0x0c0a16u, 0x141020u}};
    static const uint32_t SHOP[4][2] = {{0xffa8d0u, 0xffdcb4u}, {0xa8608cu, 0xc08870u}, {0xfff0f4u, 0xfff4e4u},
                                        {0x1a1220u, 0x1a1220u}};
    const int hr = p->hour & 3, dark = hr == 3;
    const int32_t top = 54, sh = 56, bot = 176;
    int32_t y, k;
    for (y = 0; y < bot; y++)
        hspan(0, W, y, lerpc(WALL[hr][0], WALL[hr][1], y * 256 / bot), 256);
    for (k = 0; k < 4; k++) {                    /* the ceiling's lights, their light falling */
        int32_t x = 30 + 60 * k;
        if (dark || (hr == 1 && (k & 1)))
            continue;
        for (y = 4; y < 34; y++)
            hspan(x - 3 - (y - 4) / 2, x + 3 + (y - 4) / 2, y, 0xfff0e0u, (34 - y) * 2);
        ellipse_fill(x, 4, 7, 2, 0xfff8ecu, 256);
    }
    rect(22, 20, 196, 26, 0x3a3048u, 256);       /* the sign: the day's thanks going by */
    rect(24, 22, 192, 22, 0x0a0608u, 256);
    if (!dark) {
        int32_t w = JP[JP_SIGN].w, x = 214 - (int32_t)((p->t / 24u) % (uint32_t)(w + 190));
        jp_clip(JP_SIGN, x, 38, 0xff7a3au, 256, p->osd_x > 26 ? p->osd_x + 6 : 26, 214);   /* (the words
                                                  * from right of the programme's name, while it shows) */
    }
    for (y = top; y < bot; y++)                  /* the shop inside, its light */
        hspan(36, 204, y, lerpc(SHOP[hr][0], SHOP[hr][1], (y - top) * 256 / (bot - top)), 256);
    if (!dark) {
        uint32_t sil = hr == 2 ? 0xc8a8c8u : 0x7a4a78u;
        rect(46, 122, 44, 54, sil, 170);         /* shelves, a mannequin */
        for (k = 0; k < 3; k++)
            rect(46, 130 + 15 * k, 44, 2, lerpc(sil, 0xffffffu, 60), 200);
        rect(150, 116, 46, 60, sil, 170);
        ellipse_fill(120, 118, 6, 7, sil, 220);
        rect(113, 126, 14, 30, sil, 220);
        rect(115, 156, 3, 20, sil, 220);
        rect(122, 156, 3, 20, sil, 220);
    }
    for (y = top; y < top + sh; y++) {           /* the shutter, half down */
        uint32_t c = (y - top) % 4 == 3 ? 0x5a5070u : (y - top) % 4 < 2 ? 0xbab2cau : 0x9a92b0u;
        hspan(36, 204, y, dark ? lerpc(c, 0x0c0a16u, 200) : hr == 1 ? lerpc(c, 0x120e24u, 120) : c, 256);
    }
    rect(36, top + sh, 168, 4, dark ? 0x1a1626u : 0x4a4262u, 256);
    rect(28, top - 6, 8, bot - top + 6, dark ? 0x16121eu : 0x8a7aa8u, 256);   /* its frame */
    rect(204, top - 6, 8, bot - top + 6, dark ? 0x16121eu : 0x8a7aa8u, 256);
    rect(28, top - 8, 184, 4, dark ? 0x16121eu : 0x9a8ab8u, 256);
    for (y = bot; y < H; y++)                    /* the floor, polished: the shop's light in it */
        hspan(0, W, y, lerpc(WALL[hr][1], 0x0a0814u, 70 + (y - bot) * 2), 256);
    for (k = 0; k < 5; k++)
        hspan(0, W, bot + 3 + k * (k + 3), 0x000000u, 50);
    if (!dark)
        for (y = bot + 1; y < H; y++)
            hspan(36, 204, y, SHOP[hr][(y & 1)], (H - y) * ((y & 1) ? 1 : 2));
    if (dark) {                                  /* only the exit's sign */
        rect(14, 62, 24, 12, 0x2ad070u, 256);
        rect(18, 64, 5, 8, 0xe8fff0u, 256);
        rect(25, 66, 9, 2, 0xe8fff0u, 256);
        for (y = 74; y < 110; y++)
            hspan(4, 48, y, 0x2ad070u, (110 - y) / 2);
    }
}
/* CH 62 (6): the planetarium before dawn. The dome's sky turning slowly about its pole, the projector's dark
 * dumbbell in the middle, the seats' backs low; the dawn's glow coming up the dome over eight bars as the strings
 * swell, and falling back (it never comes). Night: the stars brighter, the glow less; morning: the house lights
 * half up, the stars faint; the broadcast's end: the projector off, the dome dark, only the exit's green */
static void pic_dome(const pic_t *p)
{
    static const uint32_t SKY[4][2] = {{0x070a26u, 0x1c1a4au}, {0x03040fu, 0x0c0c28u}, {0x4a4a72u, 0x6e6488u},
                                       {0x060608u, 0x0c0a10u}};
    const int hr = p->hour & 3, off = hr == 3;
    const float th = (float)p->t * 0.00002f, px = 150.0f, py = 18.0f;
    float dawn = off ? 0.0f : ((float)(p->kbar % 8u) + p->kfrac) / 8.0f;
    int32_t y, k, hz = 168, ga;
    dawn = dawn * dawn * (hr == 1 ? 0.6f : 1.0f);
    for (y = 0; y < hz; y++) {                   /* the dome; the dawn's glow from its foot */
        uint32_t c = lerpc(SKY[hr][0], SKY[hr][1], y * 256 / hz);
        ga = y > hz - 70 ? (int32_t)(dawn * (float)((y - (hz - 70)) * 3)) : 0;
        hspan(0, W, y, ga > 0 ? lerpc(c, y > hz - 25 ? 0xff9a6au : 0xd86fa0u, ga) : c, 256);
    }
    if (!off)
        for (k = 0; k < 160; k++) {              /* the stars, turning about the pole */
            uint32_t h = (uint32_t)(k + 1) * 2654435761u;
            h ^= h >> 15;
            h *= 0x2c1b3c6du;
            h ^= h >> 12;
            float r = 6.0f + (float)(h >> 24) * 0.66f, a = (float)(h & 0xffffu) * 0.0000959f + th;
            float x = px + r * fm_cosf(a), yy = py + r * fm_sinf(a) * 0.8f;
            int32_t al = (int32_t)((h >> 20) & 3u) * 55 + 110;
            if (yy < 0.0f || yy >= (float)(hz - 6) || x < 0.0f || x >= (float)W)
                continue;
            al = hr == 2 ? al / 3 : hr == 1 ? al + 40 : al;
            al -= (int32_t)(dawn * (float)al * fm_clampf((yy - 60.0f) / 100.0f, 0.0f, 1.0f));
            if (al > 0)
                dot(x, yy, (h >> 18 & 7u) < 2 ? 1 : 0, (h >> 17 & 1u) ? 0xfff4e0u : 0xd8e4ffu, al > 256 ? 256 : al);
        }
    for (y = hz; y < H; y++)                     /* the floor, the seats' backs in rows */
        hspan(0, W, y, lerpc(SKY[hr][0], 0x000000u, 160), 256);
    ellipse(120.0f, (float)hz + 60.0f, 170.0f, 64.0f, lerpc(SKY[hr][1], 0x000000u, 80), 256);   /* the dome's rim */
    for (k = 0; k < 2; k++) {
        int32_t yy = hz + 16 + k * 34, sw = 24 + k * 16, n = W / sw + 2, i;
        uint32_t c = lerpc(SKY[hr][1], 0x000000u, 150 - k * 30), rim = lerpc(SKY[hr][1], 0xffb08au,
                                                                                   (int32_t)(dawn * 200.0f) + 40);
        for (i = 0; i < n; i++) {
            int32_t x = i * sw - (k & 1) * sw / 2;
            ellipse_fill(x + sw / 2, yy, sw / 2 - 1, 7 + 4 * k, c, 256);
            rect(x + 1, yy, sw - 2, 40, c, 256);
            rect(x + 6, yy - 6 - 4 * k, sw - 12, 1, rim, off ? 0 : 110);   /* (the glow on its top) */
        }
    }
    {                                            /* the projector: two globes on a bar, on its stand */
        uint32_t c = 0x06060cu, rim = lerpc(SKY[hr][1], 0xffffffu, off ? 20 : 60);
        rect(116, 150, 8, 46, c, 256);
        rect(108, 192, 24, 6, c, 256);
        thick(96.0f, 140.0f, 144.0f, 140.0f, c, 256);
        ellipse_fill(92, 138, 13, 13, c, 256);
        ellipse_fill(148, 138, 13, 13, c, 256);
        ellipse_fill(120, 146, 7, 7, c, 256);
        ellipse(92.0f, 138.0f, 13.0f, 13.0f, rim, 120);
        ellipse(148.0f, 138.0f, 13.0f, 13.0f, rim, 120);
        if (!off)
            for (k = 0; k < 16; k++) {           /* (its lenses, faint) */
                float lx = (float)(k % 4) * 6.0f - 9.0f, ly = (float)(k / 4) * 6.0f - 9.0f;
                if (lx * lx + ly * ly > 100.0f)
                    continue;
                dot(92.0f + lx, 138.0f + ly, 0, 0xfff0d0u, 80);
                dot(148.0f + lx, 138.0f + ly, 0, 0xfff0d0u, 80);
            }
    }
    if (off) {                                   /* only the exit's sign */
        rect(14, 150, 22, 10, 0x2ad070u, 200);
        rect(17, 152, 4, 6, 0xe8fff0u, 220);
    }
}
/* CH 12 (6): the night the security cameras show. Four views in green-grey, each with its camera's name and the
 * time: a corridor, the lifts' hall, the desks (one screen left on), the lobby; a line of interference rolling down
 * each; now and then a lift's doors open, and no one comes out. Night: darker; morning: the lights on; the broadcast's
 * end: one camera gone (NO SIGNAL) */
static uint32_t cc_mono(int32_t v, int hr)        /* (the cameras' green-grey, 0..255) */
{
    v = hr == 1 ? v * 3 / 4 : hr == 2 ? 60 + v * 3 / 4 : v;
    return lerpc(0x08100cu, 0xc4dcc8u, v > 255 ? 255 : v < 0 ? 0 : v);
}
static void pic_cctv(const pic_t *p)
{
    static const char *const CAM[4] = {"CAM1", "CAM2", "CAM3", "CAM4"};
    static const uint8_t HR0[4] = {23, 2, 0, 4};
    const int hr = p->hour & 3;
    uint32_t cyc = p->t % 40000u, sec = p->t / 1000u + 13u * 60u;
    if (hr == 2)                                 /* (the morning: the time the clock in the corner says) */
        sec = morning_min(5, p->now) * 60u + p->now / 1000u % 60u;
    float op = cyc < 20000u ? 0.0f : cyc < 21500u ? (float)(cyc - 20000u) / 1500.0f : cyc < 26000u ? 1.0f
             : cyc < 27500u ? 1.0f - (float)(cyc - 26000u) / 1500.0f : 0.0f;
    char ts[9];
    int32_t v, k, x0, y0, y;
    rect(0, 0, W, H, 0x000000u, 256);
    for (v = 0; v < 4; v++) {
        x0 = (v & 1) * 122;
        y0 = (v >> 1) * 122;
        if (hr == 3 && v == 2) {                 /* (a camera gone) */
            rect(x0, y0, 118, 118, 0x10204au, 256);
            cv_text(x0 + 30, y0 + 54, &FONT_XS, "NO SIGNAL", RGB(200, 210, 230));
            continue;
        }
        rect(x0, y0, 118, 118, cc_mono(70, hr), 256);
        if (v == 0) {                            /* a corridor, far down */
            for (y = 0; y < 118; y++) {
                int32_t d = y < 52 ? 52 - y : y - 66, w = d > 0 ? d * 59 / 52 : 0;
                if (y < 52)
                    hspan(x0 + 59 - 15 - w, x0 + 59 + 15 + w, y0 + y, cc_mono(110, hr), 256);
                else if (y > 66)
                    hspan(x0 + 59 - 15 - w, x0 + 59 + 15 + w, y0 + y, cc_mono(50, hr), 256);
            }
            rect(x0 + 44, y0 + 52, 30, 14, cc_mono(30, hr), 256);
            for (k = 0; k < 4; k++) {            /* its ceiling's lights */
                int32_t ly = 6 + k * 11 + k * k, lw = 20 - k * 4;
                rect(x0 + 59 - lw / 2, y0 + 52 - (52 - ly), lw, 3 - k / 2, cc_mono(hr == 1 ? 120 : 230, hr), 256);
            }
            for (k = 0; k < 3; k++) {            /* doors along it */
                int32_t dx = 6 + k * 12, dh = 40 - k * 10;
                rect(x0 + dx, y0 + 59 - dh / 2, 4, dh, cc_mono(40, hr), 256);
                rect(x0 + 112 - dx, y0 + 59 - dh / 2, 4, dh, cc_mono(40, hr), 256);
            }
        } else if (v == 1) {                     /* the lifts' hall: two doors, one opening now and then */
            rect(x0, y0 + 96, 118, 22, cc_mono(45, hr), 256);
            for (k = 0; k < 2; k++) {
                int32_t dx = x0 + 14 + k * 54, g = k ? (int32_t)(op * 18.0f) : 0;
                rect(dx - 3, y0 + 26, 42, 72, cc_mono(60, hr), 256);
                if (g)
                    rect(dx + 18 - g, y0 + 30, 2 * g, 66, cc_mono(hr == 1 ? 170 : 240, hr), 256);   /* (lit, empty) */
                rect(dx, y0 + 30, 18 - g, 66, cc_mono(110, hr), 256);
                rect(dx + 18 + g, y0 + 30, 18 - g, 66, cc_mono(100, hr), 256);
                rect(dx + 14, y0 + 18, 8, 4, cc_mono(k && op > 0.0f ? 240 : 90, hr), 256);
            }
        } else if (v == 2) {                     /* the desks: rows, their screens; one left on */
            rect(x0, y0 + 60, 118, 58, cc_mono(55, hr), 256);
            for (k = 0; k < 6; k++) {
                int32_t r = k / 3, dx = x0 + 6 + (k % 3) * 38 + r * 4, dy = y0 + 54 + r * 28, dw = 30 + r * 4;
                rect(dx, dy + 10, dw, 6, cc_mono(150, hr), 256);
                rect(dx + dw / 2 - 7, dy - 4, 14, 12, k == 4 ? cc_mono(200 + (int32_t)(p->t / 700u % 2u) * 40, hr)
                                                           : cc_mono(30, hr), 256);
                rect(dx + dw / 2 - 1, dy + 8, 2, 2, cc_mono(30, hr), 256);
            }
            for (k = 0; k < 5; k++)              /* the windows behind, the city's few lights */
                rect(x0 + 4 + k * 23, y0 + 8, 19, 30, cc_mono(hr == 2 ? 170 : 25, hr), 256);
        } else {                                 /* the lobby: the counter, a plant, the glass doors */
            rect(x0 + 30, y0 + 20, 58, 56, cc_mono(hr == 2 ? 200 : 35, hr), 256);
            rect(x0 + 58, y0 + 20, 2, 56, cc_mono(90, hr), 256);
            rect(x0, y0 + 76, 118, 42, cc_mono(60, hr), 256);
            rect(x0 + 10, y0 + 70, 60, 22, cc_mono(140, hr), 256);
            rect(x0 + 10, y0 + 70, 60, 3, cc_mono(190, hr), 256);
            ellipse_fill(x0 + 96, y0 + 66, 12, 16, cc_mono(40, hr), 256);
            rect(x0 + 90, y0 + 80, 12, 14, cc_mono(100, hr), 256);
        }
        y = (int32_t)((p->t / 30u + (uint32_t)v * 37u) % 118u);   /* a line of interference rolling down */
        rect(x0, y0 + y, 118, 2, 0xffffffu, 36);
        cv_text(x0 + 4, y0 + 4, &FONT_XS, CAM[v], RGB(220, 236, 222));
        ts[0] = (char)('0' + (HR0[hr] + sec / 3600u) % 24u / 10u);
        ts[1] = (char)('0' + (HR0[hr] + sec / 3600u) % 24u % 10u);
        ts[2] = ':';
        ts[3] = (char)('0' + sec / 600u % 6u);
        ts[4] = (char)('0' + sec / 60u % 10u);
        ts[5] = ':';
        ts[6] = (char)('0' + sec % 60u / 10u);
        ts[7] = (char)('0' + sec % 10u);
        ts[8] = 0;
        cv_text(x0 + 66, y0 + 106, &FONT_XS, ts, RGB(220, 236, 222));
    }
    if (p->t / 600u % 2u)                        /* recording */
        ellipse_fill(108, 9, 3, 3, 0xff3030u, 256);
}
/* CH 02 (6): the pool under the skylight. An indoor pool from its end: the tiled walls, the skylight's light coming
 * down in shafts, the lanes' ropes running away, the water's light wavering on the far wall; an empty lifeguard's
 * chair. Night: the skylight dark, the pool lit from under the water; morning: the sun strong; the broadcast's end:
 * the water dark, only the exit's green */
static void pic_pool(const pic_t *p)
{
    static const uint32_t WALL[4] = {0x9cc4d4u, 0x2a3a5au, 0xc8e0e8u, 0x141a24u};
    static const uint32_t WATER[4][2] = {{0x58c8d8u, 0x1e8aa8u}, {0x3ad8f0u, 0x0e4a78u}, {0x7ae0e8u, 0x2aa0c0u},
                                         {0x0e2230u, 0x060c14u}};
    const int hr = p->hour & 3, off = hr == 3;
    const float t = (float)p->t * 0.001f;
    const int32_t fy = 112;                      /* the far edge of the water */
    int32_t y, k, x;
    uint32_t sky = hr == 1 || off ? 0x0a1028u : hr == 2 ? 0xfffcf0u : 0xd8eef8u;
    for (y = 0; y < 34; y++)                     /* the roof, its skylight */
        hspan(0, W, y, lerpc(WALL[hr], 0x000000u, 60), 256);
    for (k = 0; k < 4; k++)
        rect(28 + k * 48, 6, 40, 22, sky, 256);
    for (y = 34; y < fy; y++)                    /* the walls, tiled */
        hspan(0, W, y, (y - 34) % 6 == 5 ? lerpc(WALL[hr], 0x000000u, 40) : WALL[hr], 256);
    for (x = 3; x < W; x += 6)
        rect(x, 34, 1, fy - 34, lerpc(WALL[hr], 0x000000u, 40), 256);
    rect(0, fy - 9, W, 6, off ? 0x2a1a24u : hr == 1 ? 0x8a4a8au : 0xf4a6c8u, 256);   /* a band of pink tiles */
    for (x = 3; x < W; x += 6)
        rect(x, fy - 9, 1, 6, lerpc(off ? 0x2a1a24u : 0xf4a6c8u, 0x000000u, 50), 256);
    if (!off)                                    /* the water's light on the far wall, wavering */
        for (y = 50; y < fy; y += 3) {
            int32_t o = (int32_t)(10.0f * fm_sinf((float)y * 0.21f + t * 1.3f));
            for (x = -20 + o + (y % 2) * 14; x < W; x += 28)
                hspan(x, x + 9 + (int32_t)(4.0f * fm_sinf((float)x * 0.1f + t)), y,
                      hr == 1 ? 0x6ae8ffu : 0xffffffu, hr == 1 ? 80 : 90);
        }
    for (y = fy; y < H; y++) {                   /* the water: the near end deep */
        int32_t w = 60 + (y - fy) * 150 / (H - fy);
        hspan(0, W, y, lerpc(WALL[hr], 0x000000u, 30), 256);   /* (its side, the floor) */
        hspan(120 - w, 120 + w, y, lerpc(WATER[hr][0], WATER[hr][1], (y - fy) * 256 / (H - fy)), 256);
        if (!off && (y & 1))                     /* (its surface, glinting) */
            hspan(120 - w + (int32_t)(6.0f * fm_sinf((float)y * 0.5f + t * 2.0f)) + w / 2,
                  120 - w + (int32_t)(6.0f * fm_sinf((float)y * 0.5f + t * 2.0f)) + w / 2 + w / 3, y, 0xffffffu,
                  hr == 1 ? 50 : 60);
    }
    for (k = 1; k < 5; k++) {                    /* the lanes' ropes, running away */
        float xf = 60.0f + (float)k * 24.0f, xn = -30.0f + (float)k * 60.0f;
        line_a(xf, (float)fy, xn, (float)H, off ? 0x1a2430u : 0xe8f4ffu, 200);
        line_a(xf + 1.0f, (float)fy, xn + 2.0f, (float)H, off ? 0x1a2430u : 0xff6a7au, 120);
    }
    if (!off && hr != 1)                         /* the skylight's light coming down */
        for (k = 0; k < 4; k++)
            for (y = 28; y < 200; y += 2) {
                int32_t x0 = 28 + k * 48 + (y - 28) / 4, w = 40 + (y - 28) / 6;
                hspan(x0, x0 + w, y, 0xffffffu, hr == 2 ? 30 : 22);
            }
    {                                            /* a palm in a pot by the water */
        uint32_t pc = off ? 0x0e1a14u : hr == 1 ? 0x1a3a3au : 0x2a7a5au;
        rect(16, 98, 18, 14, off ? 0x2a2024u : 0xe8d0c0u, 256);
        thick(24.0f, 98.0f, 27.0f, 64.0f, pc, 256);
        thick(26.0f, 98.0f, 29.0f, 64.0f, pc, 256);
        for (k = 0; k < 7; k++) {
            float a = -2.9f + (float)k * 0.72f, ex = 28.0f + 22.0f * fm_cosf(a), ey = 70.0f + 10.0f * fm_sinf(a) + 8.0f;
            thick(28.0f, 64.0f, (28.0f + ex) * 0.5f, 62.0f + (ey - 64.0f) * 0.2f, pc, 256);
            thick((28.0f + ex) * 0.5f, 62.0f + (ey - 64.0f) * 0.2f, ex, ey, pc, 256);
            thick((28.0f + ex) * 0.5f, 63.0f + (ey - 64.0f) * 0.2f, ex, ey + 2.0f, pc, 256);
        }
    }
    rect(196, 70, 3, 52, lerpc(WALL[hr], 0x000000u, 160), 256);   /* the lifeguard's chair, empty */
    rect(214, 70, 3, 52, lerpc(WALL[hr], 0x000000u, 160), 256);
    rect(194, 66, 25, 4, lerpc(WALL[hr], 0x000000u, 160), 256);
    rect(196, 52, 21, 3, lerpc(WALL[hr], 0x000000u, 140), 256);
    rect(196, 52, 2, 14, lerpc(WALL[hr], 0x000000u, 140), 256);
    rect(215, 52, 2, 14, lerpc(WALL[hr], 0x000000u, 140), 256);
    if (!under_name(p, 33, 50, 59)) {            /* the clock (its lower half: under the name's English, away
                                                  * while it shows) */
        ellipse_fill(40, 52, 7, 7, lerpc(WALL[hr], 0xffffffu, 120), 256);
        ellipse(40.0f, 52.0f, 7.0f, 7.0f, lerpc(WALL[hr], 0x000000u, 160), 256);
        line_a(40.0f, 52.0f, 40.0f + 4.0f * fm_sinf(t * 0.01f), 52.0f - 4.0f * fm_cosf(t * 0.01f), 0x202020u, 256);
        line_a(40.0f, 52.0f, 40.0f + 5.5f * fm_sinf(t * 0.12f), 52.0f - 5.5f * fm_cosf(t * 0.12f), 0x202020u, 256);
    }
    if (off) {                                   /* only the exit's sign */
        rect(14, 74, 22, 10, 0x2ad070u, 220);
        rect(17, 76, 4, 6, 0xe8fff0u, 230);
    }
}
/* CH 06 (6): the island in a CD-ROM. A window on a teal desktop: in it, a tropical island to tour (a sea, sand,
 * two palms, a hut), a hand pointer drifting between the places to click, ◀ ▶ below. Night: the island at night,
 * a moon; morning: bright; the broadcast's end: the window not responding (its title says so, it fades white) */
static void isle_palm(float x, float y, float h, float lean, uint32_t c, uint32_t tc)   /* c: its leaves; tc: its
                                                  * trunk */
{
    static const int8_t FR[8][3] = {{-19, -3, 8}, {-15, -7, 1}, {-8, -9, -5}, {-1, -10, -9}, {6, -9, -6},
                                    {14, -7, 0}, {19, -3, 7}, {9, -1, 11}};   /* each leaf: how far out, how
                                                  * high its arch, where its tip falls (from the crown) */
    int k, s;
    float px = x, py = y;
    for (s = 1; s <= 4; s++) {                   /* the trunk, bowed */
        float u = (float)s * 0.25f, qx = x + lean * u * u, qy = y - h * u;
        thick(px, py, qx, qy, tc, 256);
        px = qx;
        py = qy;
    }
    for (k = 0; k < 8; k++) {                    /* its leaves: arching out, the tips falling */
        float cx = px + (float)FR[k][0] * 0.45f, cy = py + 2.0f * (float)FR[k][1] - 0.5f * (float)FR[k][2];
        float lx = px, ly = py;
        for (s = 1; s <= 5; s++) {
            float u = (float)s * 0.2f, v = 1.0f - u;
            float qx = v * v * px + 2.0f * v * u * cx + u * u * (px + (float)FR[k][0]);
            float qy = v * v * py + 2.0f * v * u * cy + u * u * (py + (float)FR[k][2]);
            if (s <= 3)
                thick(lx, ly, qx, qy, c, 256);
            else
                line_a(lx, ly, qx, qy, c, 256);
            lx = qx;
            ly = qy;
        }
    }
}
static void pic_isle(const pic_t *p)
{
    static const uint32_t SKY[4][2] = {{0x7ad0f0u, 0xe0f6ffu}, {0x0c1440u, 0x2a3070u}, {0xa8e4ffu, 0xf4fcffu},
                                       {0x7ad0f0u, 0xe0f6ffu}};
    static const uint32_t SEA[4][2] = {{0x2ac8c8u, 0x0a7aa8u}, {0x123a6au, 0x081a3au}, {0x4ad8d8u, 0x1a8ab8u},
                                       {0x2ac8c8u, 0x0a7aa8u}};
    static const int16_t HOT[4][2] = {{84, 128}, {150, 118}, {120, 150}, {178, 140}};
    const int hr = p->hour & 3, hung = hr == 3;
    const int32_t wx0 = 14, wy0 = 22, wx1 = 226, wy1 = 210, cy0 = wy0 + 16, cy1 = wy1 - 24, hz = 108;
    uint32_t seg = hung ? 0u : p->t / 4000u, ph = hung ? 0u : p->t % 4000u;
    float f = (float)ph / 4000.0f, mx, my;
    int32_t y, k;
    rect(0, 0, W, H, 0x2a8a8au, 256);            /* the desktop */
    rect(wx0 + 4, wy0 + 4, wx1 - wx0, wy1 - wy0, 0x000000u, 90);   /* (the window's shadow) */
    rect(wx0, wy0, wx1 - wx0, wy1 - wy0, 0xc8c8c8u, 256);
    for (y = wy0 + 2; y < wy0 + 14; y++)         /* its title bar */
        hspan(wx0 + 2, wx1 - 2, y, lerpc(hung ? 0x7a7a7au : 0x0a246au, hung ? 0xb4b4b4u : 0xa6caf0u,
                                           (y - wy0) * 18), 256);
    if (!p->osd_x)                               /* (the title: the programme's name stands in it while it shows) */
        cv_text(wx0 + 6, wy0 + 3, &FONT_XS, "ISLAND", RGB(255, 255, 255));
    if (hung && !p->osd_x)
        jp(JP_HUNG, wx0 + 52, wy0 + 12, 0xffffffu, 256);
    rect(wx1 - 13, wy0 + 3, 10, 9, 0xc8c8c8u, 256);
    line_a((float)(wx1 - 11), (float)(wy0 + 5), (float)(wx1 - 6), (float)(wy0 + 10), 0x000000u, 256);
    line_a((float)(wx1 - 6), (float)(wy0 + 5), (float)(wx1 - 11), (float)(wy0 + 10), 0x000000u, 256);
    for (y = cy0; y < hz; y++)                   /* the island's sky, its sea */
        hspan(wx0 + 3, wx1 - 3, y, lerpc(SKY[hr][0], SKY[hr][1], (y - cy0) * 256 / (hz - cy0)), 256);
    for (y = hz; y < cy1; y++)
        hspan(wx0 + 3, wx1 - 3, y, lerpc(SEA[hr][0], SEA[hr][1], (y - hz) * 256 / (cy1 - hz)), 256);
    if (hr == 1)
        ellipse_fill(186, 62, 9, 9, 0xfff4d0u, 256);
    else
        ellipse_fill(186, 62, 10, 10, 0xfffae0u, 200);
    for (y = hz + 6; y < cy1; y += 7)            /* the sea's glints */
        hspan(wx0 + 20 + (int32_t)(y * 37 % 140), wx0 + 34 + (int32_t)(y * 37 % 140), y, 0xffffffu, 90);
    ellipse_fill(120, 140, 70, 16, hr == 1 ? 0x6a6a5au : 0xf4e4b0u, 256);   /* the sand */
    ellipse_fill(120, 136, 54, 9, hr == 1 ? 0x4a6a3au : 0x6ac46au, 256);
    rect(140, 116, 22, 14, hr == 1 ? 0x4a3a2au : 0xb08050u, 256);           /* the hut */
    line_a(136.0f, 117.0f, 151.0f, 106.0f, hr == 1 ? 0x3a2a1au : 0x8a5a2au, 256);
    line_a(151.0f, 106.0f, 166.0f, 117.0f, hr == 1 ? 0x3a2a1au : 0x8a5a2au, 256);
    for (y = 107; y < 117; y++)
        hspan(151 - (y - 106) * 15 / 11, 151 + (y - 106) * 15 / 11, y, hr == 1 ? 0x3a2a1au : 0x8a5a2au, 256);
    isle_palm(92.0f, 136.0f, 34.0f, -7.0f, hr == 1 ? 0x1a2a1au : 0x2a7a3au, hr == 1 ? 0x2a2018u : 0x7a5228u);
    isle_palm(110.0f, 138.0f, 26.0f, 6.0f, hr == 1 ? 0x1a2a1au : 0x2a7a3au, hr == 1 ? 0x2a2018u : 0x7a5228u);
    rect(wx0 + 3, cy1, wx1 - wx0 - 6, wy1 - 3 - cy1, 0xc8c8c8u, 256);   /* the tour's buttons */
    for (k = 0; k < 2; k++) {
        int32_t bx = k ? wx1 - 34 : wx0 + 8;
        rect(bx, cy1 + 4, 26, 15, 0xe4e4e4u, 256);
        rect(bx, cy1 + 18, 26, 1, 0x6a6a6au, 256);
        for (y = 0; y < 9; y++) {
            int32_t w = 2 * (4 - (y < 4 ? 4 - y : y - 4));
            hspan(k ? bx + 10 : bx + 16 - w, k ? bx + 10 + w : bx + 16, cy1 + 7 + y, 0x0a246au, 256);
        }
    }
    mx = (float)HOT[seg % 4u][0] + ((float)HOT[(seg + 1u) % 4u][0] - (float)HOT[seg % 4u][0]) * fm_clampf(f * 1.6f, 0, 1);
    my = (float)HOT[seg % 4u][1] + ((float)HOT[(seg + 1u) % 4u][1] - (float)HOT[seg % 4u][1]) * fm_clampf(f * 1.6f, 0, 1);
    if (hung) {                                  /* (not responding: an hourglass, still) */
        rect((int32_t)mx - 1, (int32_t)my, 10, 2, 0x000000u, 256);
        rect((int32_t)mx - 1, (int32_t)my + 12, 10, 2, 0x000000u, 256);
        for (k = 0; k < 5; k++) {
            hspan((int32_t)mx + k, (int32_t)mx + 8 - k, (int32_t)my + 2 + k, 0x000000u, 256);
            hspan((int32_t)mx + k + 1, (int32_t)mx + 7 - k, (int32_t)my + 2 + k, k < 2 ? 0xffffffu : 0xe8c890u, 256);
            hspan((int32_t)mx + 4 - k, (int32_t)mx + 4 + k + 1, (int32_t)my + 7 + k, 0x000000u, 256);
            hspan((int32_t)mx + 5 - k, (int32_t)mx + 4 + k, (int32_t)my + 7 + k, k > 2 ? 0xe8c890u : 0xffffffu, 256);
        }
        rect(wx0 + 2, wy0 + 15, wx1 - wx0 - 4, wy1 - wy0 - 17, 0xffffffu, 120);   /* (the window clouding white) */
    } else {
        for (k = 0; k < 10; k++) {               /* the pointer, going from place to place, opening none */
            int32_t w = k < 8 ? k : 7 - 2 * (k - 7);
            hspan((int32_t)mx, (int32_t)mx + w + 1, (int32_t)my + k, 0x000000u, 256);
            if (w > 1)
                hspan((int32_t)mx + 1, (int32_t)mx + w, (int32_t)my + k, 0xffffffu, 256);
        }
        rect((int32_t)mx + 3, (int32_t)my + 8, 3, 5, 0x000000u, 256);
        rect((int32_t)mx + 4, (int32_t)my + 8, 1, 4, 0xffffffu, 256);
    }
}

/* CH 24, the city, always from inside: a platform's roof, a high window, a car, a commercial's dark, a shop's glass, a
 * curtain's gap. Its lights: small, warm and cold, some of them going out and on (a window's own, slowly) */
static const uint32_t CT_LT[4] = {0xffd890u, 0xff9ac8u, 0x8ff2ffu, 0xfff4e0u};
static void ct_skyline(int32_t x0, int32_t x1, int32_t base, int32_t hmax, uint32_t c, uint32_t seed, int32_t la,
                       uint32_t t)               /* towers from x0 to x1, standing at base; la: their windows' light */
{
    int32_t x = x0, k = 0, i, j;
    while (x < x1) {
        uint32_t h = (uint32_t)(k + 1) * 2654435761u + seed * 2246822519u;
        int32_t w, ht;
        h ^= h >> 15;
        w = 9 + (int32_t)(h & 15u);
        ht = hmax / 3 + (int32_t)((h >> 8 & 255u) * (uint32_t)(hmax * 2 / 3) / 255u);
        if (x + w > x1)
            w = x1 - x;
        rect(x, base - ht, w, ht, c, 256);
        if (la > 0)
            for (j = 4; j < ht - 3; j += 6)
                for (i = 2; i < w - 2; i += 4) {
                    uint32_t q = (h + (uint32_t)(j * 131 + i * 17)) * 2654435761u;
                    q ^= q >> 13;
                    if ((q & 7u) < 3u && ((t / 1000u + (q >> 8 & 63u)) % 64u) > 9u)
                        rect(x + i, base - ht + j, 2, 2, CT_LT[q >> 20 & 3u], la);
                }
        x += w + (int32_t)(h >> 28 & 1u);
        k++;
    }
}
static void ct_bokeh(int32_t cx, int32_t cy, int32_t r, uint32_t c, int32_t a)   /* a light out of focus */
{
    ellipse_fill(cx, cy, r, r, c, a / 2);
    ellipse_fill(cx, cy, r - 2, r - 2, c, a / 3);
    ellipse((float)cx, (float)cy, (float)r, (float)r, lerpc(c, 0xffffffu, 90), a / 2);
}
static void seg7n(int32_t x, int32_t y, int32_t s, int d, uint32_t on, int32_t a)   /* a figure s times seg7's */
{
    static const uint8_t SEG[10] = {0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7d, 0x07, 0x7f, 0x6f};
    static const int8_t R[7][4] = {{1, 0, 4, 1}, {5, 1, 1, 4}, {5, 6, 1, 4}, {1, 10, 4, 1}, {0, 6, 1, 4}, {0, 1, 1, 4},
                                   {1, 5, 4, 1}};
    int i;
    for (i = 0; i < 7; i++)
        rect(x + R[i][0] * s, y + R[i][1] * s, R[i][2] * s, R[i][3] * s, on, SEG[d] >> i & 1 ? a : a / 10);
}

/* CH 24 (1): the platform after the last train. From its bench: the roof's lights running away, the yellow line, the
 * rails, the city across them; the board says it is over for today; the clock. At the bells for a train the rails
 * catch a light, and none comes. Morning: the sun under the roof; the broadcast's end: one light left */
static void pic_platform(const pic_t *p)
{
    static const uint32_t SKY[4][2] = {{0x140e34u, 0x7a3a78u}, {0x02040eu, 0x141a40u}, {0x9cc0f0u, 0xffe0ccu},
                                       {0x0c1016u, 0x222a34u}};
    static const uint32_t CITY[4] = {0x1c1238u, 0x080a1au, 0xa69cbcu, 0x12161cu};
    static const uint32_t FLOOR[4][2] = {{0x5a4a6au, 0x8a7a92u}, {0x2a2c48u, 0x484a68u}, {0xb8b0b8u, 0xe0d8d4u},
                                         {0x20242au, 0x343a40u}};
    static const uint32_t ROOF[4] = {0x241a34u, 0x0e1020u, 0x7a7488u, 0x0e1114u};
    static const uint32_t TUBE[4] = {0xfff0f8u, 0xd0ecffu, 0xf4f0ecu, 0xb8c8c8u};
    const int hr = p->hour & 3;
    const int32_t hz = 122, vx = 70;             /* where it all runs to */
    int32_t y, k, i;
    for (y = 0; y < hz; y++)
        hspan(0, W, y, lerpc(SKY[hr][0], SKY[hr][1], y * 256 / hz), 256);
    ct_skyline(0, 150, hz + 2, 58, CITY[hr], 24u, hr == 2 ? 0 : hr == 3 ? 80 : 210, p->t);
    for (y = hz; y < H; y++) {                   /* the track's bed on the left, the platform on the right */
        int32_t d = y - hz, e = vx + d * 5 / 12;   /* (the platform's edge) */
        hspan(0, e, y, lerpc(hr == 2 ? 0x8a8490u : 0x1a1622u, 0x08080cu, hr == 2 ? 60 : d * 2), 256);
        hspan(e, W, y, lerpc(FLOOR[hr][0], FLOOR[hr][1], d * 256 / (H - hz)), 256);
        hspan(e, e + 1 + d / 14, y, lerpc(FLOOR[hr][0], 0xffffffu, 110), 256);
        hspan(e + d / 7, e + d / 7 + 1 + d / 9, y, hr == 3 ? 0x6a6030u : 0xf2c83au,
              hr == 1 ? 190 : 240);              /* the yellow line */
    }
    for (k = 0; k < 2; k++) {                    /* the rails */
        float xn = k ? 62.0f : -30.0f;
        int32_t a = hr == 3 ? 90 : 170;
        line_a((float)vx - 2.0f, (float)hz, xn, (float)H, 0xb8b8d0u, a);
        line_a((float)vx - 2.0f, (float)hz, xn + 1.0f, (float)H, 0xb8b8d0u, a / 2);
    }
    if (p->ring_ms < 3200u) {                    /* the light on them, coming; going */
        float q = (float)p->ring_ms * (1.0f / 3200.0f), g = fm_sinf(q * FM_PI);
        int32_t a = (int32_t)(g * 150.0f);
        ellipse_fill(vx - 2, hz, 10 + (int32_t)(g * 14.0f), 5 + (int32_t)(g * 6.0f), 0xfff4d8u, a / 2);
        ellipse_fill(vx - 2, hz, 4, 3, 0xffffffu, a);
        for (k = 0; k < 2; k++)
            line_a((float)vx - 2.0f, (float)hz, k ? 62.0f : -30.0f, (float)H, 0xfff4d8u, a);
    }
    for (y = 0; y < 100; y++) {                  /* the roof: its edge running down to the far end */
        int32_t e = vx - 6 - (100 - y) * 7 / 10;
        if (y < 62)
            hspan(e < 0 ? 0 : e, W, y, lerpc(ROOF[hr], 0x000000u, (62 - y)), 256);
        else
            hspan(vx + (y - 62) / 2, W, y, lerpc(ROOF[hr], FLOOR[hr][0], 60 + y / 2), 256);
    }
    rect(vx + 19, 100, W - vx - 19, hz - 100, lerpc(ROOF[hr], FLOOR[hr][0], 130), 256);   /* (the wall behind) */
    for (k = 0; k < 4; k++) {                    /* the lights under the roof, one after another */
        static const int16_t L[4][4] = {{150, 8, 66, 5}, {122, 28, 40, 4}, {106, 43, 24, 3}, {96, 54, 14, 2}};
        int32_t a = hr == 3 ? (k == 1 ? 200 : 16) : hr == 2 ? 110 : 256;
        if (hr == 1 && k == 2 && (p->t / 90u * 2654435761u >> 28) < 3u && p->t / 2000u % 4u == 1u)
            a = 60;                              /* (one of them failing) */
        rect(L[k][0], L[k][1], L[k][2], L[k][3], TUBE[hr], a);
        if (hr != 2)
            for (i = 1; i <= 3; i++)
                rect(L[k][0] - 3 * i, L[k][1] - i, L[k][2] + 6 * i, L[k][3] + 2 * i, TUBE[hr], a / 14);
        ellipse_fill(L[k][0] + L[k][2] / 2, 232 - k * 27, L[k][2] * 2 / 3, 8 - 2 * k, TUBE[hr], a / 9);   /* (its
                                                  * light on the floor) */
    }
    for (k = 0; k < 2; k++) {                    /* the pillars */
        int32_t x = k ? 206 : 128, w = k ? 12 : 6, y1 = k ? 206 : 150;
        rect(x, k ? 14 : 48, w, y1 - (k ? 14 : 48), lerpc(ROOF[hr], 0xffffffu, 36), 256);
        rect(x, k ? 14 : 48, w / 3, y1 - (k ? 14 : 48), lerpc(ROOF[hr], 0xffffffu, 80), 256);
    }
    {                                            /* the board: over for today */
        int32_t bw = JP[JP_BOARD].w + 14, bx = 232 - bw;
        rect(bx, 72, bw, 22, 0x0a0a12u, 256);
        rect(bx, 72, bw, 1, 0x5a5a70u, 256);
        rect(bx + 10, 64, 2, 8, 0x30303eu, 256);
        rect(bx + bw - 12, 64, 2, 8, 0x30303eu, 256);
        jp(JP_BOARD, bx + 7, 87, 0xffa838u, hr == 3 ? 110 : p->ring_ms < 1200u && p->ring_ms / 150u % 2u ? 90 : 256);
    }
    {                                            /* the bench, nobody on it */
        uint32_t c = lerpc(hr == 2 ? 0x4a7ab8u : 0x2a5a98u, 0x000000u, hr == 3 ? 150 : hr == 1 ? 80 : 20);
        for (k = 0; k < 3; k++) {
            rect(150 + k * 17, 148, 15, 14, c, 256);
            rect(149 + k * 17, 163, 17, 5, lerpc(c, 0xffffffu, 50), 256);
        }
        rect(152, 168, 2, 12, 0x20202au, 256);
        rect(195, 168, 2, 12, 0x20202au, 256);
        ellipse_fill(175, 181, 32, 3, 0x000000u, 60);
    }
}

/* CH 24 (2): the lounge on a high floor. A tall window, the city far below to the edge of the dark; a table by it, a
 * glass, a candle that goes with the sound; two chairs. Morning: the city pale, the candle out */
static void pic_lounge(const pic_t *p)
{
    static const uint32_t SKY[4][3] = {{0x100a30u, 0x5a2468u, 0xff9a78u}, {0x02030cu, 0x080c28u, 0x1e2458u},
                                       {0x88b8ecu, 0xf0ccdcu, 0xffe8ccu}, {0x0a0e14u, 0x141c24u, 0x24303au}};
    static const uint32_t GR[4][2] = {{0x2a1838u, 0x0e0818u}, {0x0c1024u, C24(0x04, 0x04, 0x0c)}, {0xb8acc0u, 0x8c8498u},
                                      {0x141a20u, 0x080a0cu}};
    const int hr = p->hour & 3;
    const int32_t hz = 84, la = hr == 2 ? 0 : hr == 3 ? 70 : 230;
    const uint32_t in = hr == 2 ? 0x5a4a58u : hr == 3 ? 0x0a0a0cu : 0x120a14u;   /* the room's dark */
    float fl = 0.75f + 0.15f * fm_sinf((float)p->t * 0.011f) + 0.1f * fm_sinf((float)p->t * 0.027f);
    int32_t y, i, k;
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, SKY[hr][0], SKY[hr][1], SKY[hr][2]), 256);
    ct_skyline(0, W, hz + 2, 16, lerpc(GR[hr][0], SKY[hr][2], 50), 7u, la / 2, p->t);
    for (y = hz; y < 190; y++)
        hspan(0, W, y, lerpc(GR[hr][0], GR[hr][1], (y - hz) * 256 / 106), 256);
    if (la)
        for (i = 0; i < 210; i++) {              /* the streets' lights, rows running away, nearer: farther apart */
            uint32_t h = (uint32_t)(i + 3) * 2654435761u;
            float z = 1.0f + (float)(i / 14) * 0.62f, d = 100.0f / z;
            int32_t x, yy = hz + 2 + (int32_t)d;
            h ^= h >> 14;
            x = 120 + (int32_t)(((float)(i % 14) - 6.5f + (float)(h >> 24) * (0.5f / 256.0f)) * 44.0f / z);
            if (((p->t / 700u + (h >> 9 & 31u)) & 31u) == 0u)
                continue;
            rect(x, yy, z < 3.0f ? 2 : 1, z < 3.0f ? 2 : 1, CT_LT[h >> 12 & 3u], la * 3 / 4);
        }
    ct_skyline(-4, 66, 192, 96, lerpc(GR[hr][1], 0x000000u, 40), 31u, la, p->t);   /* the near towers, below */
    ct_skyline(178, 244, 192, 74, lerpc(GR[hr][1], 0x000000u, 40), 12u, la, p->t);
    if (la)                                      /* one more's red lamp */
        ellipse_fill(34, 92, 2, 2, 0xff3a4au, (int32_t)(120.0f + 110.0f * fm_sinf((float)p->t * 0.0022f)));
    for (k = 0; k < 4; k++)                      /* the window's frames */
        rect(k * 80 - 2, 0, 4, 190, in, 256);
    rect(0, 0, W, 5, in, 256);
    if (hr != 2)                                 /* the room in the glass: the lamps behind, faint */
        for (k = 0; k < 3; k++)
            ellipse_fill(56 + k * 66, 58, 13, 5, 0xffc890u, hr == 3 ? 10 : 30);
    for (y = 186; y < H; y++)                    /* the floor */
        hspan(0, W, y, lerpc(in, 0x000000u, (y - 186) * 2), 256);
    for (k = 0; k < 2; k++) {                    /* the chairs, their backs round */
        int32_t cx = k ? 204 : 36;
        uint32_t c = lerpc(hr == 2 ? 0xa85a6au : 0x6a1e38u, 0x000000u, hr == 3 ? 150 : 30);
        ellipse_fill(cx, 182, 28, 30, lerpc(c, 0x000000u, 90), 256);
        ellipse_fill(cx + (k ? 3 : -3), 184, 25, 26, c, 256);
        rect(cx - 26, 196, 52, 20, lerpc(c, 0x000000u, 50), 256);
    }
    ellipse_fill(120, 204, 50, 11, 0x000000u, 120);   /* the table */
    ellipse_fill(120, 200, 48, 10, hr == 2 ? 0x8a7078u : 0x3a2230u, 256);
    ellipse_fill(120, 199, 45, 8, hr == 2 ? 0xa88c90u : 0x4e3040u, 256);
    rect(117, 210, 6, 30, lerpc(in, 0xffffffu, 24), 256);
    if (hr < 2) {                                /* the candle, its light on the table and the glass */
        int32_t a = (int32_t)((fl * 0.7f + p->lv * 0.5f) * 120.0f);
        ellipse_fill(142, 197, 26, 7, 0xffb050u, a / 3);
        ellipse_fill(142, 186, 13, 14, 0xffb050u, a / 4);
        ellipse_fill(142, 184, 3, 5, 0xffd070u, 256);
        ellipse_fill(142, 185, 1, 3, 0xfffbe8u, 256);
    }
    rect(137, 190, 11, 9, hr == 2 ? 0xe8e0dcu : 0xa8443au, hr == 3 ? 90 : 200);
    for (y = 0; y < 15; y++) {                   /* the glass: a cocktail's, what is left in it */
        int32_t w = 13 - y * 13 / 15;
        hspan(98 - w, 98 + w + 1, 168 + y, y > 3 ? 0xff7a9au : 0xe8f4ffu, y > 3 ? (hr == 3 ? 80 : 190) : 40);
        pblend(98 - w, 168 + y, 0xffffffu, 190);
        pblend(98 + w, 168 + y, 0xffffffu, 190);
    }
    rect(98, 183, 1, 14, 0xffffffu, 170);
    ellipse(98.0f, 198.0f, 8.0f, 2.0f, 0xffffffu, 170);
    glint(110.0f, 169.0f, 6, p->t % 5200u, 0xffffffu);
}

/* CH 24 (3): the taxi in the rain. From its back seat: the windscreen, the city's lights gone soft in the wet, the
 * wipers clearing it on the one and the three; the drops; the meter's figures climbing, nobody at the wheel; the
 * radio lit. Morning: a grey street; the broadcast's end: parked, the wipers still, the meter dark */
static void pic_taxi(const pic_t *p)
{
    static const uint32_t SKY[4][2] = {{0x1a1038u, 0x5a2c60u}, {C24(0x04, 0x06, 0x14), 0x141c44u}, {0x98a8c0u, 0xd0d4dcu},
                                       {0x0c1014u, 0x1c242au}};
    static const uint32_t CAR[4] = {0x120c18u, 0x07070eu, 0x3a3640u, 0x08090au};
    const int hr = p->hour & 3, off = hr == 3;
    const uint32_t cr = CAR[hr];
    const int32_t top = 26, bot = 158;
    float t = (float)p->t * 0.001f, w = off ? 0.0f : p->kfrac * 2.0f, wa;
    int32_t y, k, i, la = off ? 60 : hr == 2 ? 130 : 200;
    w -= (float)(int32_t)w;                      /* (half a bar across and back, then a rest) */
    wa = w < 0.7f ? fm_sinf(w * (FM_PI / 0.7f)) : 0.0f;
    for (y = top; y < bot; y++)
        hspan(0, W, y, lerpc(SKY[hr][0], SKY[hr][1], (y - top) * 256 / (bot - top)), 256);
    ct_skyline(0, W, 128, 70, lerpc(SKY[hr][0], 0x000000u, hr == 2 ? 50 : 70), 91u, la / 3, p->t);
    for (y = 128; y < bot; y++)                  /* the wet street */
        hspan(0, W, y, lerpc(lerpc(SKY[hr][1], 0x000000u, 120), 0x000000u, (y - 128) * 3), 256);
    for (k = 0; k < 12; k++) {                   /* the lights ahead, out of focus, coming by; their marks on the wet */
        uint32_t h = (uint32_t)(k + 5) * 2654435761u;
        float z = (float)(h >> 24) * (1.0f / 256.0f) + (off ? 0.0f : t * 0.05f), sd = k & 1 ? 1.0f : -1.0f, q, x;
        int32_t r, yy, a;
        z -= (float)(int32_t)z;
        q = z * z;
        x = 120.0f + sd * (16.0f + (float)(h >> 16 & 31u) + q * 150.0f);
        yy = 112 - (int32_t)(q * 62.0f) - (int32_t)(h >> 12 & 7u);
        r = 4 + (int32_t)(q * 15.0f);
        a = (int32_t)(fm_minf(1.0f, z * 6.0f) * (float)la);
        ct_bokeh((int32_t)x, yy, r, k % 3 == 2 ? 0xff5a6au : CT_LT[h >> 9 & 3u], a);
        rect((int32_t)x - r / 3, 130, 1 + r * 2 / 3, 10 + r, CT_LT[h >> 9 & 3u], a / 6);
    }
    for (k = 0; k < 2; k++)                      /* the car in front: its two lamps, always as far */
        ct_bokeh(108 + k * 24, 130, 6, 0xff2a3au, off ? 30 : 220);
    for (i = 0; i < 90; i++) {                   /* the rain on the glass: more the longer since the blade */
        uint32_t h = (uint32_t)(i + 1) * 2654435761u + (off ? 0u : (p->t / 900u + (uint32_t)i) / 5u) * 40503u;
        int32_t x, yy;
        h ^= h >> 15;
        x = (int32_t)(h % 240u);
        yy = top + (int32_t)((h >> 9) % (uint32_t)(bot - top - 4));
        if (!off && w < 0.7f && (i & 3))         /* (wiped) */
            continue;
        pblend(x, yy, 0xffffffu, 150);
        pblend(x, yy + 1, 0xffffffu, 90);
        pblend(x + 1, yy, 0xffffffu, 70);
        if (h >> 29 == 0u)
            rect(x, yy + 2, 1, 7, 0xffffffu, 50);
    }
    for (k = 0; k < 2; k++) {                    /* the wipers */
        float bx = k ? 150.0f : 62.0f, a = 0.12f + wa * 1.75f, ex = bx - 74.0f * fm_cosf(a) * -1.0f,
              ey = 157.0f - 74.0f * fm_sinf(a);
        thick(bx, 157.0f, ex, ey, C24(0x04, 0x04, 0x06), 256);
    }
    for (y = 0; y < top + 14; y++) {             /* the roof, its corners round; the mirror */
        int32_t e = y < top ? 120 : 0, c = y - top;
        if (y >= top)
            e = (14 - c) * (14 - c) / 7;
        if (y < top)
            hspan(0, W, y, lerpc(cr, 0xffffffu, 8), 256);
        else {
            hspan(0, e, y, lerpc(cr, 0xffffffu, 8), 256);
            hspan(W - e, W, y, lerpc(cr, 0xffffffu, 8), 256);
        }
    }
    rect(118, top, 4, 8, cr, 256);
    rect(92, top + 7, 56, 15, cr, 256);
    rect(94, top + 9, 52, 11, lerpc(SKY[hr][1], 0x000000u, 90), 256);
    for (y = bot; y < H; y++)                    /* the dash */
        hspan(0, W, y, lerpc(lerpc(cr, 0xffffffu, 26), cr, (y - bot) * 5), 256);
    rect(0, bot, W, 1, lerpc(cr, 0xffffffu, 60), 256);
    ellipse(186.0f, 198.0f, 40.0f, 34.0f, lerpc(cr, 0xffffffu, 44), 256);   /* the wheel, nobody at it */
    ellipse(186.0f, 198.0f, 39.0f, 33.0f, lerpc(cr, 0xffffffu, 34), 256);
    ellipse(186.0f, 198.0f, 38.0f, 32.0f, lerpc(cr, 0xffffffu, 24), 256);
    rect(150, 196, 72, 5, lerpc(cr, 0xffffffu, 26), 256);
    ellipse_fill(186, 199, 11, 9, lerpc(cr, 0xffffffu, 30), 256);
    rect(84, 164, 58, 30, C24(0x05, 0x05, 0x07), 256);       /* the meter */
    rect(84, 164, 58, 1, 0x4a4a56u, 256);
    jp(JP_HIRED, 88, 176, 0xff4a3au, off ? 40 : 256);
    {
        uint32_t yen = 730u + 90u * (p->t / 21000u % 90u);
        for (i = 0; i < 4; i++) {
            static const uint32_t D[4] = {1000, 100, 10, 1};
            if (yen >= D[i])
                seg7n(110 + i * 7, 180, 1, (int)(yen / D[i] % 10u), 0xff4a3au, off ? 26 : 256);
        }
    }
    rect(84, 200, 58, 13, C24(0x05, 0x05, 0x07), 256);       /* the radio */
    rect(87, 203, 52, 7, 0x5affb0u, off ? 10 : 50 + (int32_t)(p->lv * 90.0f));
    for (i = 0; i < 12; i++)
        rect(90 + i * 4, 204, 1, i % 4 ? 2 : 4, 0x063020u, 256);
    rect(118, 203, 1, 7, 0xff5a4au, off ? 40 : 256);
    for (k = 0; k < 2; k++) {                    /* the front seats' backs */
        int32_t x = k ? 146 : 12;
        rect(x + 22, 188, 38, 20, lerpc(cr, 0x000000u, 90), 256);
        ellipse_fill(x + 41, 190, 19, 8, lerpc(cr, 0x000000u, 90), 256);
        ellipse_fill(x + 41, 240, 46, 28, lerpc(cr, 0x000000u, 110), 256);
    }
}

/* CH 24 (4): a perfume's commercial that never says its name. A bottle on black, gold in it, the city soft behind; a
 * light crossing the glass; two lines of words: the second is to be the name, and before it, black, and the first
 * again (four bars: the music's, its loops' too). Morning: on cream; the broadcast's end: the bottle empty */
static void pic_perfume(const pic_t *p)
{
    static const uint32_t BG[4][2] = {{0x080408u, 0x4a0c1cu}, {0x030308u, 0x1a1040u}, {0xf0dcc8u, 0xc88a6au},
                                      {0x060608u, 0x16181cu}};
    static const uint32_t GOLD[4][2] = {{0xffe0a0u, 0xb05a18u}, {0xffd8b8u, 0x8a4a5au}, {0xffecc0u, 0xd08a3au},
                                        {0x5a6068u, 0x2a2e34u}};
    const int hr = p->hour & 3;
    float q = (float)(p->kbar % 4u) + p->kfrac, sw = 40.0f + 160.0f * q * (1.0f / 3.0f);   /* (where in the four) */
    const int32_t bx = 120, y0 = 92, y1 = 186, hw = 34;
    int32_t y, k, x, a;
    if (q >= 3.12f) {                            /* where the name would be */
        rect(0, 0, W, H, hr == 2 ? 0xf8f0e8u : 0x000000u, 256);
        return;
    }
    for (y = 0; y < H; y++)
        hspan(0, W, y, lerpc(BG[hr][0], BG[hr][1], y * 256 / H), 256);
    if (hr != 3)
        for (k = 0; k < 13; k++) {               /* the city behind, soft, drifting */
            uint32_t h = (uint32_t)(k + 2) * 2654435761u;
            h ^= h >> 13;
            ct_bokeh((int32_t)(h % 260u) - 10 + (int32_t)(q * 5.0f), 40 + (int32_t)((h >> 9) % 110u), 7 + (int32_t)(h >> 28),
                     k % 3 ? 0xffb868u : 0xff5a7au, hr == 2 ? 70 : 90);
        }
    for (y = 187; y < H; y++)                    /* the black glass it stands on */
        hspan(0, W, y, hr == 2 ? 0xa86a50u : 0x000000u, 110 + (y - 187));
    for (y = y0; y < y1; y++) {                  /* the bottle: thick glass, the gold in it, lit from the left */
        int32_t cut = y < y0 + 10 ? 10 - (y - y0) : y > y1 - 5 ? 5 - (y1 - y) : 0;
        for (x = -hw + cut; x <= hw - cut; x++) {
            int32_t in = x > -hw + 6 && x < hw - 6 && y > y0 + 20 && y < y1 - 9;
            float d = (float)(x + bx) - sw - (float)(y - 140) * 0.35f;
            uint32_t c = in ? lerpc(GOLD[hr][0], GOLD[hr][1], (x + hw) * 256 / (2 * hw))
                            : lerpc(hr == 2 ? 0xfff8f0u : 0xb8a8b0u, BG[hr][1], 110 + (x + hw) * 100 / (2 * hw));
            pblend(bx + x, y, c, in ? (hr == 3 ? 60 : 245) : 170);
            if (d > -9.0f && d < 9.0f)           /* the light crossing */
                pblend(bx + x, y, 0xffffffu, (int32_t)((9.0f - fm_fabsf(d)) * 18.0f));
        }
    }
    line_a((float)(bx - hw), (float)(y0 + 10), (float)(bx - hw), (float)(y1 - 5), 0xffffffu, 170);
    line_a((float)(bx - hw + 10), (float)y0, (float)(bx + hw - 10), (float)y0, 0xffffffu, 200);
    rect(bx - 17, 134, 34, 22, hr == 2 ? 0xfff8f0u : 0x140a0cu, 220);   /* its label, nothing on it */
    ellipse(120.0f, 145.0f, 12.0f, 7.0f, 0xd8a860u, 90);
    rect(bx - 9, y0 - 8, 18, 8, 0xd8a860u, hr == 3 ? 110 : 256);   /* the collar, the stopper */
    rect(bx - 9, y0 - 8, 4, 8, 0xfff0c8u, hr == 3 ? 60 : 200);
    for (y = 0; y < 22; y++)
        hspan(bx - 15 + (y < 4 ? 4 - y : 0), bx + 16 - (y < 4 ? 4 - y : 0), y0 - 30 + y,
              lerpc(hr == 2 ? 0x8a4a3au : 0x2a1418u, 0x000000u, y * 6), 256);
    rect(bx - 12, y0 - 26, 2, 16, 0xffffffu, 130);
    for (y = 0; y < 34; y++) {                   /* its reflection */
        a = (34 - y) * 3;
        hspan(bx - hw, bx + hw, 188 + y, GOLD[hr][1], hr == 3 ? a / 3 : a);
    }
    a = (int32_t)(fm_clampf((q - 0.35f) * 1.6f, 0, 1) * fm_clampf((1.75f - q) * 3.0f, 0, 1) * 256.0f);
    if (a > 0)
        jp_mid(JP_PF_0, 120, 222, hr == 2 ? 0x5a2018u : 0xfff0d8u, a);
    a = (int32_t)(fm_clampf((q - 2.1f) * 1.8f, 0, 1) * 256.0f);
    if (a > 0)
        jp_mid(JP_PF_1, 120, 222, hr == 2 ? 0x5a2018u : 0xfff0d8u, a);
    glint(138.0f, 98.0f, 9, p->ring_ms, 0xffffffu);
}

/* CH 24 (5): a launderette late at night. A wall of dryers, one going round, someone's things in it; the neon in the
 * window, its light on the steel; the minutes left: one. Its bell: the figure blinks, and it goes on. Morning: the
 * sun in the glass; the broadcast's end: the drum still, the neon out */
static void pic_laundry(const pic_t *p)
{
    static const uint32_t WALL[4][2] = {{0x5a6a8au, 0x3a4464u}, {0x28305au, 0x161a38u}, {0xe0e8e8u, 0xbccaccu},
                                        {0x1c2224u, 0x0e1214u}};
    static const uint32_t ST[4] = {0xd4dce8u, 0x7a88b8u, 0xf8fafau, 0x3a4246u};
    static const uint32_t CL[5] = {0xff7aa8u, 0xffe08au, 0x7ae0e8u, 0xf4f0ffu, 0x8a7ae8u};
    const int hr = p->hour & 3, off = hr == 3;
    const uint32_t nc = 0xff4a9au;
    float t = (float)p->t * 0.001f, th = off ? 0.6f : t * 5.46f;   /* (once round in 1.15 s: its sound's) */
    int32_t y, k, i, na = off ? 14 : hr == 2 ? 100 : 230 + (int32_t)(26.0f * fm_sinf(t * 31.0f));
    for (y = 0; y < H; y++)
        hspan(0, W, y, lerpc(WALL[hr][0], WALL[hr][1], y * 256 / H), 256);
    rect(0, 0, W, 48, hr == 2 ? 0xc8e4f4u : 0x080818u, 256);   /* the window over them: the street, the neon */
    ct_skyline(0, W, 48, 34, hr == 2 ? 0x9cb0c4u : 0x14122cu, 55u, hr == 2 ? 0 : off ? 60 : 170, p->t);
    if (hr != 2 && !p->osd_x) {                  /* (dark while the channel's number has the corner; in the
                                                  * morning, its clock) */
        int32_t w = JP[JP_NEON].w, x = 226 - w;
        rect(x - 7, 8, w + 14, 24, 0x06060cu, off ? 160 : 120);
        rect(x - 7, 8, w + 14, 1, nc, na);
        rect(x - 7, 31, w + 14, 1, nc, na);
        jp(JP_NEON, x + 1, 25, nc, na / 2);
        jp(JP_NEON, x - 1, 25, nc, na / 2);
        jp(JP_NEON, x, 25, 0xffd8ecu, na);
    }
    rect(0, 48, W, 3, lerpc(ST[hr], 0x000000u, 80), 256);
    for (k = 0; k < 3; k++) {                    /* the machines: the middle one large */
        int32_t x = k == 1 ? 60 : k ? 184 : -64, w = 120, cx = x + 60, cy = 142, r = 44;
        rect(x + 1, 52, w - 2, 170, ST[hr], 256);
        rect(x + 1, 52, 2, 170, lerpc(ST[hr], 0xffffffu, 120), 256);
        rect(x + w - 4, 52, 3, 170, lerpc(ST[hr], 0x000000u, 70), 256);
        rect(x + 8, 60, w - 16, 24, lerpc(ST[hr], 0x000000u, 50), 256);   /* its panel */
        if (!off && hr != 2)
            for (y = 52; y < 120; y++)           /* the neon on the steel */
                hspan(x + 3, x + w - 4, y, nc, (120 - y) * 2 / 3);
        ellipse_fill(cx, cy, r + 8, r + 8, lerpc(ST[hr], 0x000000u, 60), 256);
        ellipse_fill(cx, cy, r + 5, r + 5, lerpc(ST[hr], 0xffffffu, 90), 256);
        ellipse_fill(cx, cy, r, r, 0x0a0a14u, 256);
        if (k != 1) {
            ellipse_fill(cx, cy, r - 4, r - 4, 0x16182au, 256);
            continue;
        }
        ellipse_fill(cx, cy, r - 3, r - 3, off ? 0x101218u : 0x4a3a30u, 256);   /* its lamp on; the drum's holes */
        for (i = 0; i < 24; i++) {
            float a = th + (float)i * (FM_TWO_PI / 8.0f) + (float)(i / 8) * 0.26f, q = 14.0f + 11.0f * (float)(i / 8);
            pblend(cx + (int32_t)(q * fm_cosf(a)), cy + (int32_t)(q * fm_sinf(a)), 0x000000u, 200);
        }
        for (i = 0; i < 3; i++) {                /* its three fins */
            float a = th + (float)i * (FM_TWO_PI / 3.0f);
            thick((float)cx + 40.0f * fm_cosf(a), (float)cy + 40.0f * fm_sinf(a), (float)cx + 29.0f * fm_cosf(a),
                  (float)cy + 29.0f * fm_sinf(a), 0x9a8a80u, 256);
        }
        for (i = 0; i < 5; i++) {                /* the washing: carried up the side, falling across */
            float u = off ? 0.05f * (float)i : t * 0.87f + (float)i * 0.21f, a, x0, yy;
            int32_t rx = 12 - i % 3 * 2, ry = 8 + i % 2 * 3;
            u -= (float)(int32_t)u;
            if (off) {
                x0 = -18.0f + 9.0f * (float)i;
                yy = 27.0f - (float)(i % 2) * 5.0f;
            } else if (u < 0.6f) {               /* (from the bottom up the left, over the top) */
                a = 1.75f + u * (1.0f / 0.6f) * 3.1f;
                x0 = 27.0f * fm_cosf(a);
                yy = 27.0f * fm_sinf(a);
            } else {
                float f = (u - 0.6f) * 2.5f;
                x0 = 27.0f * fm_cosf(4.85f) * (1.0f - f) + 27.0f * fm_cosf(1.75f) * f;
                yy = 27.0f * fm_sinf(4.85f) + (27.0f * fm_sinf(1.75f) - 27.0f * fm_sinf(4.85f)) * f * f;
            }
            ellipse_fill(cx + (int32_t)x0, cy + (int32_t)yy, rx, ry, lerpc(CL[i], 0x000000u, off ? 150 : 40), 256);
            ellipse_fill(cx + (int32_t)x0 - 2, cy + (int32_t)yy - 2, rx / 2, ry / 2, lerpc(CL[i], 0xffffffu, 50),
                         off ? 60 : 200);
        }
        for (i = 0; i < 9; i++)                  /* the door's glass: the window in it */
            line_a((float)(cx - 32 + i), (float)(cy - 12 + i / 3), (float)(cx - 12 + i), (float)(cy - 34 + i / 3),
                   hr == 2 || off ? 0xffffffu : nc, off ? 14 : 46);
        rect(cx + r + 1, cy - 8, 5, 16, lerpc(ST[hr], 0x000000u, 100), 256);
        rect(cx - 16, 63, 32, 18, 0x080a08u, 256);   /* the minutes left */
        if (!(p->ring_ms < 2400u && p->ring_ms / 300u % 2u)) {
            seg7n(cx - 9, 66, 1, 0, 0x6aff9au, off ? 30 : 256);
            seg7n(cx + 2, 66, 1, 1, 0x6aff9au, off ? 30 : 256);
        }
        ellipse_fill(cx + 34, 72, 3, 3, off ? 0x3a1a1au : 0xff6a4au, 256);
    }
    for (y = 222; y < H; y++)                    /* the floor, the neon's light in it */
        hspan(0, W, y, lerpc(WALL[hr][1], 0x000000u, 120), 256);
    if (!off && hr != 2)
        ellipse_fill(150, 232, 80, 7, nc, 40);
}

/* CH 24 (6): the answering machine and its old messages. A dark room, the city's light in through the curtains' gap and
 * across the wall; the machine on its table: a small cassette's window, its reels going while a message plays, how many
 * there are, in red, blinking while it waits. Four messages, always */
static void pic_tape(const pic_t *p)
{
    static const uint32_t ROOM[4][2] = {{0x2a2046u, 0x4a3058u}, {0x141a3cu, 0x242c5cu}, {0x8a7e90u, 0xb8a6a4u},
                                        {0x12161au, 0x20262au}};
    static const uint32_t OUT[4] = {0xff9a7au, 0x6a8affu, 0xfff4d8u, 0x4a5a60u};
    static const uint32_t BD[4][2] = {{0x7a6e86u, 0x4a4258u}, {0x565c88u, 0x323658u}, {0xd8d0ccu, 0xa49c9cu},
                                      {0x343a3eu, 0x1c2022u}};
    const int hr = p->hour & 3, sb = (int)(p->kbar % 8u), n = (int)(p->kbar / 8u % 4u), pl = sb <= 6 && hr != 3;
    const uint32_t *bd = BD[hr], red = 0xff3a3au;
    const float t = (float)p->t * 0.001f;
    int32_t y, k, i, on;
    for (y = 0; y < H; y++)
        hspan(0, W, y, lerpc(ROOM[hr][0], ROOM[hr][1], y * 256 / H), 256);
    rect(168, 0, 72, 128, lerpc(OUT[hr], 0x000000u, hr == 2 ? 0 : 150), 256);   /* the window, the city in the gap */
    ct_skyline(168, 240, 128, 84, hr == 2 ? 0xa898a8u : 0x0a0816u, 77u, hr == 2 ? 0 : hr == 3 ? 60 : 220, p->t);
    for (i = 0; i < 2; i++)                      /* the curtains, their folds */
        for (k = 0; k < 34; k++) {
            int32_t x = i ? 206 + k : 160 + k, f = (k * 5 + (int32_t)(3.0f * fm_sinf(t * 0.5f + (float)k * 0.2f))) % 24;
            rect(x, 0, 1, 138, lerpc(ROOM[hr][1], 0x000000u, 40 + (f < 12 ? f : 24 - f) * 7), 256);
        }
    for (y = 34; y < 134; y++) {                 /* the gap's light across the wall, a car's now and then in it */
        int32_t x = 40 + (y - 34) * 2 / 5, c = (int32_t)(t * 26.0f) % 420;
        if (under_name(p, x, y, y))
            continue;
        hspan(x, x + 16, y, OUT[hr], hr == 3 ? 14 : 64);
        if (hr != 3 && c < 150)
            hspan(x + c - 20, x + c + 14, y, 0xfff0d0u, 36);
    }
    for (y = 178; y < H; y++)                    /* the table */
        hspan(0, W, y, lerpc(lerpc(ROOM[hr][1], hr == 2 ? 0x8a5a4au : 0x3a2030u, 150), 0x000000u, (y - 178) * 2), 256);
    rect(0, 178, W, 1, lerpc(ROOM[hr][1], 0xffffffu, 40), 256);
    ellipse_fill(116, 208, 88, 7, 0x000000u, 110);
    for (y = 0; y < 26; y++)                     /* the machine: its top sloping to us, its front */
        hspan(40 - y / 3, 192 + y / 3, 126 + y, lerpc(bd[0], 0xffffffu, 26 - y), 256);
    rect(31, 152, 170, 54, bd[1], 256);
    rect(31, 152, 170, 1, lerpc(bd[0], 0xffffffu, 70), 256);
    for (k = 0; k < 6; k++)                      /* its speaker */
        rect(150, 132 + k * 3, 34, 1, lerpc(bd[0], 0x000000u, 110), 256);
    rect(46, 158, 74, 42, lerpc(bd[1], 0x000000u, 110), 256);   /* the cassette, behind its door */
    rect(50, 162, 66, 34, hr == 2 ? 0x5a5458u : 0x2a2632u, 256);
    rect(54, 165, 58, 9, hr == 3 ? 0x5a5a5au : 0xe8dcc8u, hr == 1 ? 130 : 220);
    rect(62, 177, 42, 15, 0x0c0a10u, 256);
    for (k = 0; k < 2; k++) {                    /* its reels: one filling */
        int32_t cx = k ? 95 : 71, r = k ? 5 + n : 9 - n;
        float a = pl ? t * (k ? 2.6f : 2.0f) : 0.4f;
        ellipse_fill(cx, 184, r > 7 ? 7 : r, r > 7 ? 7 : r, 0x5a4034u, 256);
        ellipse_fill(cx, 184, 4, 4, 0xe8e4e0u, hr == 3 ? 90 : 240);
        for (i = 0; i < 3; i++)
            pblend(cx + (int32_t)(2.6f * fm_cosf(a + (float)i * 2.094f) + 0.5f),
                   184 + (int32_t)(2.6f * fm_sinf(a + (float)i * 2.094f) + 0.5f), 0x101010u, 256);
    }
    line_a(46.0f, 192.0f, 62.0f, 158.0f, 0xffffffu, 26);
    line_a(50.0f, 192.0f, 66.0f, 158.0f, 0xffffffu, 26);
    rect(130, 158, 34, 40, 0x0a0406u, 256);      /* how many; which, while it plays */
    on = hr == 3 ? 40 : pl ? 256 : (p->t / 500u & 1u) ? 256 : 40;
    ellipse_fill(147, 178, 24, 25, red, on / 8);
    seg7n(138, 161, 3, pl ? n + 1 : 4, red, on);
    jp(JP_MSGS, 169, 168, lerpc(bd[0], 0xffffffu, 120), 230);
    for (k = 0; k < 3; k++) {                    /* its keys; the one for clearing them, dusty */
        rect(169, 174 + k * 9, 24, 6, lerpc(bd[0], 0xffffffu, k == 2 ? 10 : 34), 256);
        if (!k)
            ellipse_fill(174, 177, 1, 1, pl ? 0x5aff8au : 0x1a3a24u, 256);
    }
    if (hr != 3)                                 /* the red on the table */
        ellipse_fill(147, 212, 30, 4, red, on / 5);
}
/* the eye-catch (OCT): a card between, then the programme. Flat shapes, near, nothing far off: not a programme */
static void ec_sun(uint32_t ms)                  /* a sun of bands on a pink sky, its bands rising */
{
    const int32_t R = 62, CY = 106;
    int32_t y, a, off = (int32_t)(ms / 90u % 12u);
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0xffa8d8u, 0xffd2ecu, 0xc6b4ffu), 256);
    for (y = -R; y <= R; y++) {
        int32_t hw = 0;
        while ((hw + 1) * (hw + 1) + y * y <= R * R)
            hw++;
        if (y > -8 && (y + 8 + off) % 12 < 1 + (y + 8) / 12)   /* (below its middle the gaps, wider down) */
            continue;
        hspan(120 - hw, 120 + hw + 1, CY + y, lerpc(0xffe14au, 0xff4fa0u, (y + R) * 256 / (2 * R)), 256);
    }
    a = cm_in(ms, 250u, 400u);
    if (a) {
        jp_mid(JP_TITLE, 121, 207, 0xffffffu, a);
        jp_mid(JP_TITLE, 120, 206, 0x7a2f8au, a);
    }
}
static void ec_shapes(uint32_t ms)               /* a teal ground; a square turning, a disc, a line of zigzags */
{
    int32_t y, i, a;
    float t = (float)ms * 0.001f, z = (float)(ms % 1000u) * 0.016f;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x1fa6b0u, 0x4cd3d6u, 0x8ef2f0u), 256);
    turned(88.0f, 96.0f, 44.0f, 44.0f, 0.3f + t * 0.35f, 0xff8ac4u, 0xff4fa0u);
    ellipse_fill(152, 122, 36, 36, 0xffe14au, 256);
    for (i = -1; i < 16; i++) {                  /* (drifting left, a step a second) */
        float x0 = (float)i * 16.0f - z, x1 = x0 + 8.0f;
        thick(x0, 176.0f, x1, 166.0f, 0x2a1a5au, 256);
        thick(x1, 166.0f, x0 + 16.0f, 176.0f, 0x2a1a5au, 256);
    }
    a = cm_in(ms, 250u, 400u);
    if (a) {
        jp_mid(JP_TITLE, 121, 215, 0x0f5a60u, a);
        jp_mid(JP_TITLE, 120, 214, 0xffffffu, a);
    }
}
static void ec_window(uint32_t ms)               /* a window on a violet ground: the next one loading */
{
    int32_t y, i, n;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x2a1f6bu, 0x4a3a9au, 0x7a5ac8u), 256);
    for (i = 0; i < W; i += 24)                  /* (a faint grid) */
        rect(i, 0, 1, H, 0xb9a4ffu, 26);
    for (y = 12; y < H; y += 24)
        hspan(0, W, y, 0xb9a4ffu, 26);
    rect(12, 80, 216, 82, 0xc9c3d6u, 256);       /* the window, its title bar, its words, its bar */
    rect(12, 80, 216, 1, 0xffffffu, 256);
    rect(12, 80, 1, 82, 0xffffffu, 256);
    rect(12, 161, 216, 1, 0x6e6680u, 256);
    rect(227, 80, 1, 82, 0x6e6680u, 256);
    rect_hgrad(14, 82, 212, 12, 0x3a2a8cu, 0xd47ad8u, 256);
    jp_mid(JP_TITLE, 120, 124, 0x2a1f6bu, 256);
    rect(40, 136, 160, 14, 0x8f86a8u, 256);
    rect(41, 137, 158, 12, 0xf4f0ffu, 256);
    n = (int32_t)(ms * 16u / (NC_EC_MS - 300u));
    for (i = 0; i < 16 && i < n; i++)
        rect(43 + i * 10, 139, 8, 8, 0x3a2a8cu, 256);
}
static void ec_tape(uint32_t ms)                 /* a cassette, its reels turning, on a peach ground */
{
    int32_t y, k, i, a;
    float t = (float)ms * 0.004f;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0xffe8d0u, 0xffc8b8u, 0xf2a8cau), 256);
    rect(36, 58, 168, 112, 0x2a2440u, 256);      /* the shell, its label (two bands), its window */
    rect(44, 66, 152, 70, 0xf4efe6u, 256);
    rect(44, 72, 152, 8, 0xff7ab8u, 256);
    rect(44, 82, 152, 4, 0x4cd3d6u, 256);
    rect(72, 98, 96, 30, 0x1a1428u, 256);
    rect(98, 106, 44, 14, 0x5a3a2au, 256);       /* (the tape between) */
    for (k = 0; k < 2; k++) {
        float cx = k ? 150.0f : 90.0f, cy = 113.0f;
        ellipse_fill((int32_t)cx, (int32_t)cy, 13, 13, 0xf4efe6u, 256);
        ellipse_fill((int32_t)cx, (int32_t)cy, 5, 5, 0x1a1428u, 256);
        for (i = 0; i < 3; i++) {                /* its teeth */
            float an = t + (float)i * 2.094f;
            line_a(cx + fm_cosf(an) * 5.0f, cy + fm_sinf(an) * 5.0f, cx + fm_cosf(an) * 9.0f, cy + fm_sinf(an) * 9.0f,
                   0x2a2440u, 256);
        }
    }
    rect(60, 150, 120, 20, 0x3a3456u, 256);      /* the foot, its holes */
    for (i = 0; i < 4; i++)
        ellipse_fill(78 + i * 28, 160, 3, 3, 0x1a1428u, 256);
    a = cm_in(ms, 250u, 400u);
    if (a) {
        jp_mid(JP_TITLE, 121, 207, 0xffffffu, a);
        jp_mid(JP_TITLE, 120, 206, 0x5a2a6au, a);
    }
}
static void ec_nest(uint32_t ms)                 /* a set, in its screen the set, in its screen the set .. coming
                                                  * nearer */
{
    int32_t k;
    float u = (float)ms * (1.0f / (float)NC_EC_MS), s = 0.8f * fm_exp2f(0.6f * u), cx = 120.0f, cy = 108.0f;
    rect(0, 0, W, H, 0xc6b4ffu, 256);
    for (k = 0; k < 7 && s > 0.03f; k++) {
        float w = 200.0f * s, h = 150.0f * s, x = cx - 0.5f * w, y = cy - 0.5f * h, m = 12.0f * s, sw = w - 2.0f * m - 26.0f * s,
              sh = h - 2.0f * m;
        int32_t r = (int32_t)(5.0f * s) + 1;
        rect((int32_t)x, (int32_t)y, (int32_t)w, (int32_t)h, k & 1 ? 0xffb3d9u : 0xf4efe6u, 256);   /* the cabinet, its
                                                  * screen, its knobs */
        rect((int32_t)(x + m), (int32_t)(y + m), (int32_t)sw, (int32_t)sh, 0x1a1430u, 256);
        ellipse_fill((int32_t)(x + w - m - 8.0f * s), (int32_t)(y + h / 3.0f), r, r, 0x5a4f7fu, 256);
        ellipse_fill((int32_t)(x + w - m - 8.0f * s), (int32_t)(y + 2.0f * h / 3.0f), r, r, 0x5a4f7fu, 256);
        cx = x + m + 0.5f * sw;                  /* (the next in this one's screen) */
        cy = y + m + 0.5f * sh;
        s *= 0.62f;
    }
    rect(0, 196, W, 44, 0xc6b4ffu, 256);
    jp_mid(JP_TITLE, 121, 223, 0xffffffu, cm_in(ms, 250u, 400u));
    jp_mid(JP_TITLE, 120, 222, 0x3a2a8cu, cm_in(ms, 250u, 400u));
}
static void ec_wait(uint32_t ms)                 /* a flower in a vase, please wait */
{
    int32_t y, i;
    float sway = 3.0f * fm_sinf((float)ms * 0.0019f), fx = 124.0f + sway, fy = 62.0f;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0xc4e8ffu, 0xe8eeffu, 0xffe0f0u), 256);
    rect(0, 170, W, 70, 0xe6d2c0u, 256);         /* the table */
    hspan(0, W, 170, 0xffffffu, 120);
    quad(120.0f, 140.0f, 118.0f + sway * 0.4f, 100.0f, fx, fy, 1, 0x3f8f6au, 256);   /* the stem, a leaf */
    quad(119.0f, 112.0f, 106.0f, 104.0f, 100.0f, 94.0f, 1, 0x3f8f6au, 256);
    for (i = 0; i < 6; i++) {                    /* the petals, the middle */
        float an = (float)i * 1.047f + sway * 0.05f;
        ellipse_fill((int32_t)(fx + fm_cosf(an) * 9.0f), (int32_t)(fy + fm_sinf(an) * 9.0f), 7, 7, 0xff7ab8u, 256);
    }
    ellipse_fill((int32_t)fx, (int32_t)fy, 6, 6, 0xffe14au, 256);
    for (y = 0; y < 44; y++) {                   /* the vase: round below, a neck */
        float q = (float)y / 44.0f;
        int32_t w = y < 10 ? 7 : (int32_t)(7.0f + 16.0f * fm_sinf((q - 0.22f) / 0.78f * 2.6f));
        hspan(120 - w, 120 + w + 1, 128 + y, lerpc(0x5ad2dcu, 0x2a8a9au, y * 256 / 44), 256);
    }
    ellipse_fill(120, 172, 24, 3, 0xb89a8au, 140);
    rect(32, 196, 176, 26, 0xffffffu, 200);
    jp_mid(JP_EC_WAIT, 120, 214, 0x4a3a8au, cm_in(ms, 150u, 300u));
}
static void ec_moon(uint32_t ms)                 /* a crescent, clouds going by in front */
{
    static const int16_t ST[7][2] = {{24, 30}, {62, 18}, {196, 26}, {214, 70}, {30, 92}, {176, 40}, {104, 14}};
    int32_t y, i, k;
    float t = (float)ms * 0.001f;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x0e0a2au, 0x2a1f5au, 0x5a3a8au), 256);
    for (i = 0; i < 7; i++)
        dot((float)ST[i][0], (float)ST[i][1], 0, 0xfff1b0u,
            150 + (int32_t)(90.0f * fm_sinf(t * 1.3f + (float)i * 1.7f)));
    moon(120, 92, 46, 34, 0xfff1b0u);
    for (k = 0; k < 3; k++) {                    /* the clouds: three rows, each its own speed */
        int32_t x = (int32_t)((ms * (uint32_t)(14 + 9 * k) / 1000u + (uint32_t)(70 * k) + 260u) % 340u) - 60;
        int32_t cy = 112 + k * 26;
        uint32_t c = k == 0 ? 0xb9a4ffu : k == 1 ? 0xd8b4f0u : 0xffb3d9u;
        ellipse_fill(x, cy, 30, 10, c, 256);
        ellipse_fill(x + 22, cy - 6, 20, 10, c, 256);
        ellipse_fill(x - 20, cy + 2, 18, 7, c, 256);
    }
    jp_mid(JP_TITLE, 120, 212, 0xfff1b0u, cm_in(ms, 250u, 400u));
}
static void ec_globe(uint32_t ms)                /* a globe of lines turning, on a mint ground */
{
    const float R = 62.0f, cx = 120.0f, cy = 104.0f;
    int32_t y, k;
    float t = (float)ms * 0.0009f;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0xa8f0dcu, 0x7ad8d0u, 0x4ab0c0u), 256);
    ellipse_fill((int32_t)cx, 188, 44, 6, 0x2a7a8au, 120);   /* its shadow */
    ellipse_fill((int32_t)cx, (int32_t)cy, (int32_t)R, (int32_t)R, 0xf4fffcu, 70);
    for (k = -2; k <= 2; k++) {                  /* the parallels */
        float a = (float)k * 0.52f, yy = cy + R * fm_sinf(a), hw = R * fm_cosf(a);
        line_a(cx - hw, yy, cx + hw, yy, 0x2a4f8au, 200);
    }
    for (k = 0; k < 6; k++) {                    /* the meridians, turning */
        float rx = R * fm_fabsf(fm_sinf(t + (float)k * 0.5236f));
        ellipse(cx, cy, rx, R, 0x2a4f8au, 200);
    }
    ellipse(cx, cy, R, R, 0x1a2f6au, 256);
    jp_mid(JP_TITLE, 121, 221, 0xffffffu, cm_in(ms, 250u, 400u));
    jp_mid(JP_TITLE, 120, 220, 0x1a3f6au, cm_in(ms, 250u, 400u));
}
static void ec_column(uint32_t ms)              /* a column on a chequered floor, clouds going by behind */
{
    static const uint32_t SKY = 0xffd2eau;
    int32_t y, k, x, a;
    for (y = 0; y < 146; y++)
        hspan(0, W, y, grad3(y, 0, 146, 0x9fd8ffu, 0xd6e2ffu, SKY), 256);
    for (k = 0; k < 2; k++) {                    /* the clouds, slow */
        int32_t cx = (int32_t)((ms * (uint32_t)(10 + 8 * k) / 1000u + (uint32_t)(150 * k) + 40u) % 340u) - 60,
                cy = 52 + 40 * k;
        ellipse_fill(cx, cy, 28, 9, 0xffffffu, 230);
        ellipse_fill(cx + 20, cy - 6, 18, 9, 0xffffffu, 230);
        ellipse_fill(cx - 18, cy + 2, 16, 6, 0xffffffu, 230);
    }
    for (y = 146; y < H; y++) {                  /* the floor: its squares nearer down the screen, coming on slowly
                                                  * (far off, the sky's haze over them) */
        int32_t dy = y - 144, m, iz, mist = dy >= 40 ? 0 : (40 - dy) * 256 / 40;
        float w = (float)dy * 0.55f, q = 30.0f / (float)dy + (float)ms * 0.0006f;
        iz = (int32_t)q;
        for (m = -(int32_t)(120.0f / w) - 1; 120.0f + (float)m * w < (float)W; m++) {
            int32_t x0 = (int32_t)(120.0f + (float)m * w), x1 = (int32_t)(120.0f + (float)(m + 1) * w);
            uint32_t c = (m + iz) & 1 ? 0x6a5ad0u : 0xf4f0ffu;
            hspan(x0 < 0 ? 0 : x0, x1 > W ? W : x1, y, lerpc(c, SKY, mist), 256);
        }
    }
    ellipse_fill(134, 172, 40, 5, 0x2a1a5au, 90);   /* its shadow */
    for (x = 103; x < 137; x++) {                /* the shaft: round, lit from the right, fluted */
        float n = (float)(x - 120) / 17.0f;
        int32_t l = 150 + (int32_t)(90.0f * n), g = (x - 103) % 6 == 0 ? 40 : 0;
        rect(x, 58, 1, 102, lerpc(0x8a7aa8u, 0xfff8f0u, l - g < 0 ? 0 : l - g > 256 ? 256 : l - g), 256);
    }
    rect(100, 51, 40, 7, 0xf4eee8u, 256);        /* the capital: its cushion, its slab, its scrolls */
    rect(96, 45, 48, 6, 0xfff8f0u, 256);
    rect(96, 50, 48, 1, 0xb8a8c8u, 256);
    for (k = 0; k < 2; k++) {
        int32_t vx = k ? 141 : 99;
        ellipse_fill(vx, 58, 8, 8, 0xfff8f0u, 256);
        ellipse((float)vx, 58.0f, 8.0f, 8.0f, 0xa898c0u, 256);
        ellipse((float)vx + (k ? -1.0f : 1.0f), 58.0f, 5.0f, 5.0f, 0xa898c0u, 200);
        ellipse((float)vx + (k ? -2.0f : 2.0f), 58.0f, 2.0f, 2.0f, 0xa898c0u, 160);
    }
    rect(98, 160, 44, 6, 0xf4eee8u, 256);        /* the base, its plinth */
    rect(94, 166, 52, 8, 0xe2d8e8u, 256);
    rect(94, 173, 52, 1, 0x8a7aa8u, 256);
    a = cm_in(ms, 250u, 400u);
    if (a) {
        jp_mid(JP_TITLE, 121, 223, 0x2a1a5au, a);
        jp_mid(JP_TITLE, 120, 222, 0xffffffu, a);
    }
}
static void ec_pool(uint32_t ms)                 /* a pool at night from above: the light's net on its floor, a ring
                                                  * drifting, a ladder, neon round its edge */
{
    int32_t y, i, k, a;
    float t = (float)ms * 0.001f, fx = 92.0f + 10.0f * fm_sinf(t * 0.8f), fy = 112.0f + 6.0f * fm_sinf(t * 0.6f);
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x221a48u, 0x1a1438u, 0x120e28u), 256);
    for (i = 0; i < W; i += 20)                  /* (the deck's tiles) */
        rect(i, 0, 1, H, 0x8a7ad8u, 24);
    for (y = 10; y < H; y += 20)
        hspan(0, W, y, 0x8a7ad8u, 24);
    for (k = 0; k < 3; k++) {                    /* the neon's glow, the neon, the coping: rims, each inside the last */
        int32_t e = 24 + 2 * k, w = 192 - 4 * k, h = 162 - 4 * k, th = k == 2 ? 4 : 2, al = k == 0 ? 60 : k == 1 ? 220 : 256;
        uint32_t c = k == 2 ? 0xd8d0e8u : 0xff4fd0u;
        rect(e, e + 10, w, th, c, al);
        rect(e, e + 10 + h - th, w, th, c, al);
        rect(e, e + 10 + th, th, h - 2 * th, c, al);
        rect(e + w - th, e + 10 + th, th, h - 2 * th, c, al);
    }
    for (y = 42; y < 188; y++)                   /* the water */
        hspan(32, 208, y, grad3(y, 42, 188, 0x3ae0e8u, 0x22a8dcu, 0x1a62b8u), 256);
    ellipse_fill(120, 178, 44, 14, 0x9ff8ffu, 36);   /* (the lamp in its wall, its light) */
    ellipse_fill(120, 185, 9, 3, 0xe8ffffu, 230);
    ellipse_fill((int32_t)fx + 8, (int32_t)fy + 10, 19, 17, 0x0a2a6au, 60);   /* the ring's shadow below */
    for (k = 0; k < 6; k++) {                    /* the light's net: wavy lines both ways, moving */
        float b = 54.0f + (float)k * 24.0f, px = 32.0f, py = b + 5.0f * fm_sinf(t * 1.6f + (float)k * 1.3f);
        float qx = 44.0f + (float)k * 30.0f, qy = 42.0f, qq = qx + 5.0f * fm_sinf(t * 1.3f + (float)k * 0.9f);
        for (i = 1; i <= 16; i++) {
            float x = 32.0f + (float)i * 11.0f, yy = b + 5.0f * fm_sinf(x * 0.07f + t * 1.6f + (float)k * 1.3f) +
                                                   3.0f * fm_sinf(x * 0.13f - t * 1.1f + (float)k);
            float y2 = 42.0f + (float)i * 9.125f, xx = qx + 5.0f * fm_sinf(y2 * 0.08f + t * 1.3f + (float)k * 0.9f) +
                                                     3.0f * fm_sinf(y2 * 0.12f - t * 0.9f + (float)k * 2.0f);
            line_a(px, py, x, yy, 0xd8ffffu, 120);
            line_a(qq, qy, xx, y2, 0xd8ffffu, 120);
            px = x;
            py = yy;
            qq = xx;
            qy = y2;
        }
    }
    for (k = 13; k <= 19; k++)                   /* the ring, its shine */
        ellipse(fx, fy, (float)k, (float)k, k == 13 || k == 19 ? 0xd84f98u : 0xff8ac4u, 256);
    ellipse(fx - 2.0f, fy - 2.0f, 16.0f, 16.0f, 0xffd8ecu, 90);
    for (k = 0; k < 2; k++) {                    /* the ladder: its rails over the edge, its steps */
        float lx = 172.0f + 22.0f * (float)k;
        quad(lx, 30.0f, lx, 44.0f, lx, 70.0f, 1, 0xe8f0ffu, 256);
    }
    for (k = 0; k < 2; k++)
        rect(172, 52 + 14 * k, 23, 2, 0xc8d8f0u, 200);
    a = cm_in(ms, 250u, 400u);
    if (a) {
        jp_mid(JP_TITLE, 121, 224, 0xff4fd0u, a);
        jp_mid(JP_TITLE, 120, 223, 0xffffffu, a);
    }
}
static void frond(float x0, float y0, float cx, float cy, float x1, float y1, float len)   /* a palm frond's shadow:
                                                  * its rib, its leaves both sides, drooping, shorter to the tip */
{
    int32_t i, k;
    quad(x0, y0, cx, cy, x1, y1, 1, 0x3a2a5au, 90);
    for (i = 2; i < 24; i++) {
        float t = (float)i / 24.0f, u = 1.0f - t, bx = u * u * x0 + 2.0f * u * t * cx + t * t * x1,
              by = u * u * y0 + 2.0f * u * t * cy + t * t * y1, tx = 2.0f * u * (cx - x0) + 2.0f * t * (x1 - cx),
              ty = 2.0f * u * (cy - y0) + 2.0f * t * (y1 - cy), n = fm_sqrtf(tx * tx + ty * ty) + 0.001f,
              l = len * (1.0f - 0.65f * t) * (i & 1 ? 0.85f : 1.0f);
        tx /= n;
        ty /= n;
        for (k = -1; k <= 1; k += 2) {
            float dx = 0.5f * tx - (float)k * ty, dy = 0.5f * ty + (float)k * tx, m = fm_sqrtf(dx * dx + dy * dy);
            dx /= m;
            dy /= m;
            quad(bx, by, bx + dx * l * 0.5f, by + dy * l * 0.5f + l * 0.05f, bx + dx * l, by + dy * l + l * 0.45f, 1, 0x3a2a5au,
                 60);
        }
    }
}
static void ec_blinds(uint32_t ms)               /* a wall in the late afternoon: the sun through the blinds in bars,
                                                  * a palm's shadow swaying over them */
{
    int32_t y, k, a;
    float t = (float)ms * 0.001f, ph = t * 4.0f, sw = 0.05f * fm_sinf(t * 1.7f);
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x7a6aa8u, 0x9a7eb4u, 0xc094acu), 256);
    for (y = 18; y < 196; y++) {                 /* the window's light, slanting down the wall, in bars */
        float xl = 36.0f + 0.5f * (float)(y - 18), xr = xl + 128.0f;
        for (k = -2; k < 20; k++) {              /* (lit where y - x/4 + ph falls in a slat's gap) */
            float x0 = ((float)y + ph - (float)k * 18.0f - 10.0f) * 4.0f, x1 = x0 + 40.0f;
            if (x0 < xl)
                x0 = xl;
            if (x1 > xr)
                x1 = xr;
            if (x1 > x0)
                hspan((int32_t)x0, (int32_t)x1, y, 0xffd08au, 150);
        }
    }
    frond(-10.0f, 176.0f, 60.0f, 104.0f, 156.0f, 118.0f + 10.0f * sw, 36.0f);   /* the palm's shadow: two fronds */
    frond(-6.0f, 236.0f, 40.0f, 168.0f, 116.0f + 8.0f * sw, 150.0f, 28.0f);
    a = cm_in(ms, 250u, 400u);
    if (a) {
        jp_mid(JP_TITLE, 121, 223, 0xffe0b0u, a);
        jp_mid(JP_TITLE, 120, 222, 0x3a2a5au, a);
    }
}
static void pic_catch(uint32_t ms, int kind)
{
    static void (*const EC[EC_NKIND])(uint32_t) = {ec_sun, ec_shapes, ec_window, ec_tape, ec_nest, ec_wait, ec_moon,
                                                   ec_globe, ec_column, ec_pool, ec_blinds};
    EC[kind % EC_NKIND](ms);
}

/* what the set does to the picture, each frame: the programme's hour (a grade: a colour for each lightness, over the
 * picture's own), the pages' settings as the picture's (the grain: fewer colours, bigger dots; the drive: more colour;
 * the band: the colour smeared along the row; the dust: specks; the wow, the flutter, the drift: the rows swaying; a
 * drag: a band of rows torn sideways; the room: a ghost; far: a mist; the width: red and blue apart, or, narrowed to
 * one, grey; the haze: the darks lifted), the record's fading, then the glass itself (scan lines, a dark rim and,
 * worn, a pale band rolling down). Each starts past where its setting starts: there, the picture as drawn */
typedef struct {
    int32_t gk;                                  /* the grade's share (of 256; 0: none) */
    int32_t pmask;                               /* the grain: the bits of each colour kept (0xff: all) */
    int32_t blk;                                 /* the grain: the dots' size (1: as drawn) */
    int32_t sat, con;                            /* the colour (256: as is, 0: grey); contrast added (of 256) */
    int32_t bleed;                               /* the colour's smear along a row: its step (of 256; 256: none) */
    int32_t split;                               /* red and blue apart (pixels) */
    int32_t gd, ga;                              /* a ghost: how far to the right; how strong (of 256) */
    int32_t fog, lift;                           /* the mist; the darks lifted (of 256) */
    uint32_t fog_c, lift_c;
    int32_t keep;                                /* the picture's level (of 256: the record ending, the muffle; past
                                                  * 256, EDIT's brightness) */
    int32_t scan;                                /* the scan lines: the dark rows' darkening (of 256) */
    int32_t soft;                                /* a smear of the picture along a row (the hidden state's far), its
                                                  * step (of 256; 256: none) */
    int32_t bend;                                /* EDIT's よれ: the top rows bent sideways, the top one this far
                                                  * (pixels; 0: none) */
    float wob, wob_ph, jit, jit_ph, sway;        /* the rows moved: the wow's wave (pixels) and its phase (turns); the
                                                  * flutter's; the drift's (all rows alike) */
    int32_t tear_y, tear_h, tear_dx;             /* a drag: rows torn sideways */
    int32_t track_y;                             /* a pass played again: a line of noise rolling up (-1: none) */
    int32_t dust;                                /* a speck's chance a row (of 256) */
    int32_t snow;                                /* the broadcast's end: a little snow over it all (of 256) */
    int32_t band_y, band_h, band_a;              /* the wear's pale band */
    int32_t neg;                                 /* a key's: the negative (of 256) */
    int32_t mirror, mir_x;                       /* a key's: the left side again, turned over, right of mir_x */
    int32_t comb;                                /* a key's: every other row moved (pixels) */
} look_t;
static void look_clear(look_t *lk)
{
    lk->gk = 0;
    lk->pmask = 0xff;
    lk->blk = 1;
    lk->sat = 256;
    lk->con = 0;
    lk->bleed = 256;
    lk->split = lk->gd = lk->ga = 0;
    lk->fog = lk->lift = 0;
    lk->fog_c = lk->lift_c = 0u;
    lk->keep = 256;
    lk->scan = 56;                               /* (.22) */
    lk->soft = 256;
    lk->bend = 0;
    lk->wob = lk->wob_ph = lk->jit = lk->jit_ph = lk->sway = 0.0f;
    lk->tear_y = lk->tear_h = lk->tear_dx = 0;
    lk->track_y = -1;
    lk->dust = lk->snow = 0;
    lk->band_y = lk->band_h = lk->band_a = 0;
    lk->neg = lk->mirror = lk->mir_x = lk->comb = 0;
}
static uint32_t grade_lut[256];                  /* the grade: a colour for each lightness */
static int grade_of;
static void grade_make(int v)                    /* the hours: 1 night (violet to ice), 2 morning (rose to cream),
                                                  * 3 the broadcast's end (teal to pink), 4 the rerun (a tape's faded
                                                  * plum to its yellowed white) */
{
    static const uint32_t STOP[4][4] = {{0x0a0820u, 0x4a2f8au, 0x7fd8f0u, 0xf0f8ffu},
                                        {0x2e2140u, 0xc77a9au, 0xffc8a8u, 0xfff6e6u},
                                        {0x061418u, 0x2a6f80u, 0xff7ab8u, 0xfff0f8u},
                                        {0x140e1au, 0x5a4664u, 0xd8a0a4u, 0xf4e8d2u}};
    static const int16_t AT[4] = {0, 90, 180, 255};
    int l, k;
    if (v == grade_of || v < 1 || v > 4)
        return;
    grade_of = v;
    for (l = 0; l < 256; l++) {
        for (k = 0; k < 2 && l > AT[k + 1]; k++)
            ;
        grade_lut[l] = lerpc(STOP[v - 1][k], STOP[v - 1][k + 1], (l - AT[k]) * 256 / (AT[k + 1] - AT[k]));
    }
}

#define RIM_N 226                                /* to the corners: 2 x 120 x 120 / 128 */
static uint8_t rim[RIM_N];                       /* the darkening by the distance from the middle, squared / 128 */
static void glass_init(void)
{
    int i;
    for (i = 0; i < RIM_N; i++) {               /* none but toward the corners, faint, smoothly */
        float d = fm_sqrtf((float)i * 128.0f), a = (d - 105.0f) / (170.0f - 105.0f);
        a = a <= 0.0f ? 0.0f : a >= 1.0f ? 1.0f : a;
        rim[i] = (uint8_t)(a * a * (3.0f - 2.0f * a) * 115.0f);   /* smoothstep: no edge anywhere */
    }
}
#define GP 32                                    /* a row's margins: what a sway, a ghost or a split reads past its
                                                  * ends (black) */
static uint8_t RR[W + 2 * GP], GG[W + 2 * GP], BB[W + 2 * GP];
static uint32_t gl_rng = 0x2545f491u;
static uint32_t glrnd(void)
{
    gl_rng = gl_rng * 1664525u + 1013904223u;
    return gl_rng >> 8;
}
#define BEND_H 48                                /* EDIT's よれ: the rows it bends */
static int32_t row_off(const look_t *lk, int32_t y)
{
    float o = lk->sway;
    if (lk->wob > 0.0f)
        o += lk->wob * fm_sinf(FM_TWO_PI * (lk->wob_ph + (float)y * (1.0f / 300.0f)));
    if (lk->jit > 0.0f)
        o += lk->jit * fm_sinf(FM_TWO_PI * (lk->jit_ph + (float)y * (1.0f / 37.0f)));
    if (lk->tear_dx && y >= lk->tear_y && y < lk->tear_y + lk->tear_h)
        o += (float)lk->tear_dx * (float)(y - lk->tear_y + 4) / (float)(lk->tear_h + 4);   /* (most at its foot) */
    if (lk->bend && y < BEND_H) {                /* (a hook: most at the top, soon less, gone BEND_H rows down) */
        float q = (float)(BEND_H - y) * (1.0f / (float)BEND_H);
        o += (float)lk->bend * q * q * q;
    }
    if (y & 1)
        o += (float)lk->comb;
    return (int32_t)(o < 0.0f ? o - 0.5f : o + 0.5f);
}
static inline int32_t clamp255(int32_t v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static void glass_dust(uint16_t *row, const look_t *lk)   /* a speck, pale (now and then dark) */
{
    int32_t x, sx, n;
    int dk;
    if (!lk->dust || (int32_t)(glrnd() & 255u) >= lk->dust)
        return;
    sx = (int32_t)(glrnd() % (uint32_t)W);
    n = 1 + (int32_t)(glrnd() & 1u);
    dk = (glrnd() & 3u) == 0u;
    for (x = sx; x < sx + n && x < W; x++)
        row[x] = dk ? swap16(RGB(24, 16, 32)) : swap16(RGB(232, 224, 240));
}
static void glass_row(uint16_t *row, int32_t y, const look_t *lk, int32_t inb, int32_t trk)   /* a row as drawn,
                                                  * graded or not (the usual: the quick way) */
{
    const int32_t gk = lk->gk, sn = lk->snow, keep = lk->keep, dy2 = (y - 120) * (y - 120);
    const int32_t base = 256 - ((y & 1) ? 0 : lk->scan), ba = inb ? lk->band_a : 0;
    int32_t x;
    for (x = 0; x < W; x++) {
        uint32_t c = swap16(row[x]);
        int32_t r = (int32_t)((c >> 11) << 3), g = (int32_t)(((c >> 5) & 63u) << 2), b = (int32_t)((c & 31u) << 3);
        int32_t d2 = ((x - 120) * (x - 120) + dy2) >> 7, dark;
        if (gk) {
            uint32_t q = grade_lut[(r * 77 + g * 150 + b * 29) >> 8];
            r += ((int32_t)(q >> 16) - r) * gk >> 8;
            g += ((int32_t)(q >> 8 & 255u) - g) * gk >> 8;
            b += ((int32_t)(q & 255u) - b) * gk >> 8;
        }
        if (sn) {
            int32_t n = ((int32_t)(glrnd() & 255u) - 128) * sn >> 8;
            r = clamp255(r + n);
            g = clamp255(g + n);
            b = clamp255(b + n);
        }
        if (ba | trk) {
            int32_t a = ba + (trk ? (int32_t)(glrnd() & 127u) : 0);
            r += (255 - r) * a >> 8;
            g += (255 - g) * a >> 8;
            b += (255 - b) * a >> 8;
        }
        dark = (base - rim[d2 < RIM_N ? d2 : RIM_N - 1]) * keep >> 8;
        if (dark < 0)
            dark = 0;
        r = r * dark >> 8;
        g = g * dark >> 8;
        b = b * dark >> 8;
        if (keep > 256) {                        /* (brighter than drawn: no further than white) */
            r = r > 255 ? 255 : r;
            g = g > 255 ? 255 : g;
            b = b > 255 ? 255 : b;
        }
        row[x] = swap16(RGB((uint32_t)r, (uint32_t)g, (uint32_t)b));
    }
}
static void glass(int32_t y0, int32_t h, const look_t *lk)
{
    int32_t x, y, i;
    const int plain_f = lk->blk == 1 && !lk->split && !lk->ga && lk->bleed >= 256 && lk->sway == 0.0f &&
                        lk->wob == 0.0f && lk->jit == 0.0f && !lk->tear_dx && !lk->mirror && !lk->comb;
    const int tone = lk->pmask != 0xff || lk->bleed < 256 || lk->sat != 256 || lk->con || lk->gk || lk->fog || lk->lift ||
                     lk->soft < 256 || lk->neg;
    const int quick_f = plain_f && lk->pmask == 0xff && lk->bleed >= 256 && lk->sat == 256 && !lk->con && !lk->fog &&
                        !lk->lift && lk->soft >= 256 && !lk->neg;
    for (y = y0; y < y0 + h; y++) {
        const int bent = lk->bend && y < BEND_H;  /* (EDIT's よれ: only the rows it bends moved) */
        const int plain = plain_f && !bent, quick = quick_f && !bent;
        uint16_t *row = &cv_px[(uint32_t)(y - y0) * 240u];
        int32_t dy = y - 120, scan = (y & 1) ? 0 : lk->scan;
        int32_t inb = lk->band_a && y >= lk->band_y && y < lk->band_y + lk->band_h;
        int32_t ar = 0, ag = 0, ab = 0;          /* the smear's colour so far (of the lightness) */
        int32_t sr = 0, sg = 0, sb = 0;          /* the smear along the row so far */
        int32_t trk = lk->track_y >= 0 && y >= lk->track_y && y < lk->track_y + 3;
        if (quick) {
            glass_row(row, y, lk, inb, trk);
            glass_dust(row, lk);
            continue;
        }
        if (!plain && (lk->blk == 1 || y % lk->blk == 0)) {   /* the row read once, moved (in a block of dots, its
                                                  * first row's, which the rest take again) */
            int32_t o = row_off(lk, y);
            for (i = 0; i < W + 2 * GP; i++) {
                int32_t xo = i - GP, sx;
                if (lk->mirror && xo > lk->mir_x)    /* (a key's: turned over about mir_x) */
                    xo = 2 * lk->mir_x - xo;
                sx = (lk->blk > 1 ? xo - (xo + 4 * W) % lk->blk : xo) - o;
                if (sx >= 0 && sx < W) {
                    uint32_t c = swap16(row[sx]);
                    RR[i] = (uint8_t)((c >> 11) << 3);
                    GG[i] = (uint8_t)(((c >> 5) & 63u) << 2);
                    BB[i] = (uint8_t)((c & 31u) << 3);
                } else
                    RR[i] = GG[i] = BB[i] = 0;
            }
        }
        for (x = 0; x < W; x++) {
            int32_t r, g, b, d2, dark;
            if (plain) {
                uint32_t c = swap16(row[x]);
                r = (int32_t)((c >> 11) << 3);
                g = (int32_t)(((c >> 5) & 63u) << 2);
                b = (int32_t)((c & 31u) << 3);
            } else {
                i = x + GP;
                r = RR[i - lk->split];
                g = GG[i];
                b = BB[i + lk->split];
                if (lk->ga) {
                    r += (RR[i - lk->split - lk->gd] - r) * lk->ga >> 8;
                    g += (GG[i - lk->gd] - g) * lk->ga >> 8;
                    b += (BB[i + lk->split - lk->gd] - b) * lk->ga >> 8;
                }
            }
            if (tone) {
                int32_t Y;
                if (lk->soft < 256) {            /* the smear: each dot partly the one before's */
                    if (!x) {
                        sr = r;
                        sg = g;
                        sb = b;
                    }
                    sr += (r - sr) * lk->soft >> 8;
                    sg += (g - sg) * lk->soft >> 8;
                    sb += (b - sb) * lk->soft >> 8;
                    r = sr;
                    g = sg;
                    b = sb;
                }
                r &= lk->pmask;
                g &= lk->pmask;
                b &= lk->pmask;
                Y = (r * 77 + g * 150 + b * 29) >> 8;
                if (lk->bleed < 256) {           /* the colour smeared along, the lightness kept */
                    if (!x) {
                        ar = r - Y;
                        ag = g - Y;
                        ab = b - Y;
                    }
                    ar += (r - Y - ar) * lk->bleed >> 8;
                    ag += (g - Y - ag) * lk->bleed >> 8;
                    ab += (b - Y - ab) * lk->bleed >> 8;
                    r = Y + ar;
                    g = Y + ag;
                    b = Y + ab;
                }
                if (lk->sat != 256) {
                    r = Y + ((r - Y) * lk->sat >> 8);
                    g = Y + ((g - Y) * lk->sat >> 8);
                    b = Y + ((b - Y) * lk->sat >> 8);
                }
                if (lk->con) {
                    r += (r - 128) * lk->con >> 8;
                    g += (g - 128) * lk->con >> 8;
                    b += (b - 128) * lk->con >> 8;
                }
                r = clamp255(r);
                g = clamp255(g);
                b = clamp255(b);
                if (lk->gk) {                    /* the hour */
                    uint32_t q = grade_lut[clamp255(Y)];
                    r += ((int32_t)(q >> 16) - r) * lk->gk >> 8;
                    g += ((int32_t)(q >> 8 & 255u) - g) * lk->gk >> 8;
                    b += ((int32_t)(q & 255u) - b) * lk->gk >> 8;
                }
                if (lk->fog) {
                    r += ((int32_t)(lk->fog_c >> 16) - r) * lk->fog >> 8;
                    g += ((int32_t)(lk->fog_c >> 8 & 255u) - g) * lk->fog >> 8;
                    b += ((int32_t)(lk->fog_c & 255u) - b) * lk->fog >> 8;
                }
                if (lk->lift) {                  /* the darker, the more */
                    int32_t a = lk->lift * (255 - clamp255(Y)) >> 8;
                    r += ((int32_t)(lk->lift_c >> 16) - r) * a >> 8;
                    g += ((int32_t)(lk->lift_c >> 8 & 255u) - g) * a >> 8;
                    b += ((int32_t)(lk->lift_c & 255u) - b) * a >> 8;
                }
                if (lk->neg) {                   /* (a key's: the negative) */
                    r += (255 - 2 * r) * lk->neg >> 8;
                    g += (255 - 2 * g) * lk->neg >> 8;
                    b += (255 - 2 * b) * lk->neg >> 8;
                }
            }
            if (lk->snow) {
                int32_t n = ((int32_t)(glrnd() & 255u) - 128) * lk->snow >> 8;
                r = clamp255(r + n);
                g = clamp255(g + n);
                b = clamp255(b + n);
            }
            if (inb || trk) {
                int32_t a = inb ? lk->band_a : 0;
                if (trk)
                    a += (int32_t)(glrnd() & 127u);   /* (the tracking line: noise) */
                r += (255 - r) * a >> 8;
                g += (255 - g) * a >> 8;
                b += (255 - b) * a >> 8;
            }
            {
                int32_t dx = x - 120;
                d2 = (dx * dx + dy * dy) >> 7;
            }
            dark = (256 - scan - rim[d2 < RIM_N ? d2 : RIM_N - 1]) * lk->keep >> 8;
            if (dark < 0)
                dark = 0;
            r = r * dark >> 8;
            g = g * dark >> 8;
            b = b * dark >> 8;
            if (lk->keep > 256) {
                r = r > 255 ? 255 : r;
                g = g > 255 ? 255 : g;
                b = b > 255 ? 255 : b;
            }
            row[x] = swap16(RGB((uint32_t)r, (uint32_t)g, (uint32_t)b));
        }
        glass_dust(row, lk);
    }
}
#undef W
#undef H
