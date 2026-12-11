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
static void text_dim(int32_t x, int32_t y, const felucca_font_t *f, const char *s, uint32_t c)
{
    cv_text(x, y, f, s, c565(c));
}

/* ------------------------------------------------------------- scenes --- */
/* each draws the whole picture; the band clips. t: the picture's time, ms; prog: the programme; s: the hidden state */
typedef struct {
    uint32_t t;
    int prog, stuck;
    uint32_t stuck_ms;                           /* how long the fragment has held */
    const float *s;
} pic_t;

/* CH 03: a song that stays. A dusk, a sun in bands, a floor that runs (to and fro, while a fragment holds), a statue */
static const int16_t BUST[22][2] = {{30, 200}, {30, 172}, {27, 150}, {25, 128}, {29, 101}, {39, 83}, {55, 74},
                                    {71, 76}, {81, 87}, {84, 99}, {89, 109}, {96, 121}, {88, 124}, {89, 130},
                                    {86, 134}, {88, 138}, {83, 144}, {80, 151}, {70, 155}, {68, 168}, {90, 184},
                                    {106, 200}};
#define BUST_DX 18
#define BUST_DY 8
static uint32_t bust_shade(int32_t x, int32_t y, int32_t *a)
{
    int32_t gx = (x - 25 - BUST_DX) * 256 / 75;  /* lit from the right */
    uint32_t c = gx < 128 ? lerpc(0x6e5f8fu, 0xd8cdefu, gx * 2) : lerpc(0xd8cdefu, 0xfff3fbu, (gx - 128) * 2);
    int32_t v = (y - 60 - BUST_DY) * 256 / 140;  /* the sunset on its top, its foot sunk */
    uint32_t sh = lerpc(0xffbedcu, 0x280a46u, v);
    int32_t sa = (90 + (115 - 90) * (v < 0 ? 0 : v > 256 ? 256 : v) / 256);
    *a = 256;
    return lerpc(c, sh, sa);
}
static void pic_song(const pic_t *p)
{
    const int32_t hz = 142;
    int32_t y, i;
    float ph;
    for (y = 0; y < hz; y++)
        hspan(0, W, y, grad3(y, 0, hz, 0x160828u, 0x7a2d7cu, 0xff9a8au), 256);
    for (y = hz - 50; y < hz; y++) {             /* the sun: its top half, cut in bands toward the horizon */
        int32_t dy = hz - 6 - y, w;
        if (dy < 0 || dy > 44)
            continue;
        w = (int32_t)fm_sqrtf((float)(44 * 44 - dy * dy));
        hspan(132 - w, 132 + w, y, lerpc(0xffe58fu, 0xff5fa8u, (y - 70) * 256 / (hz - 70)), 256);
    }
    for (i = 0; i < 6; i++) {
        int32_t yb = hz - 28 + i * 5, hb = 1 + (i * 6) / 10;
        for (y = yb; y < yb + hb; y++)
            hspan(80, 190, y, grad3(y, 0, hz, 0x160828u, 0x7a2d7cu, 0xff9a8au), 256);
    }
    rect(0, hz, W, H - hz, 0x14061fu, 256);
    if (p->stuck)
        ph = (float)(p->stuck_ms % 250u) / 250.0f;
    else
        ph = (float)(p->t % 2857u) / 2857.0f;    /* 0.35 a second */
    for (i = 0; i < 12; i++) {
        float z = ((float)i + ph) / 12.0f;
        hspan(0, W, hz + (int32_t)(fm_powf(z, 2.2f) * (float)(H - hz)), 0x7ef0ffu, 192);
    }
    for (i = -10; i <= 10; i++)
        line_a((float)(120 + i * 4), (float)hz, (float)(120 + i * 40), (float)H, 0xff9ad5u, 140);
    poly_fill(BUST, 22, BUST_DX, BUST_DY, bust_shade);
    quad(74 + BUST_DX, 102 + BUST_DY, 79 + BUST_DX, 99 + BUST_DY, 83 + BUST_DX, 103 + BUST_DY, 0, 0x462864u, 115);
}

/* CH 06: layers in a haze. Windows nobody opened drift over a pale sky, see-through */
static void pic_haze(const pic_t *p)
{
    static const struct {
        int16_t x, y, w, h;
        const char *title;
    } WIN[4] = {{18, 30, 120, 90, "UNTITLED"}, {90, 70, 130, 96, "LOOP_02"}, {40, 120, 140, 84, "SKY.BMP"},
                {110, 22, 100, 70, "memo"}};
    float t = (float)p->t * 0.001f;
    int32_t y, i;
    for (y = 0; y < H; y++)
        hspan(0, W, y, grad3(y, 0, H, 0x2b2350u, 0x8d7bd6u, 0x9fe8f2u), 256);
    for (i = 0; i < 4; i++) {
        int32_t ox = (int32_t)(fm_sinf(t * 0.11f + (float)i * 2.0f) * 14.0f) + (p->prog * 7 % 20);
        int32_t oy = (int32_t)(fm_cosf(t * 0.07f + (float)i) * 8.0f);
        int32_t X = WIN[i].x + ox, Y = WIN[i].y + oy, ww = WIN[i].w, wh = WIN[i].h;
        const int32_t a = 158;                   /* .62 */
        rect(X, Y, ww, wh, 0xc9c3d6u, a);
        rect_hgrad(X + 2, Y + 2, ww - 4, 11, 0x3a2a8cu, 0xd47ad8u, a);
        text_dim(X + 5, Y + 1, &FONT_T, WIN[i].title, 0xf0ecf6u);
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
    for (i = 0; i < 5; i++)
        rect(40 + i * 34, 8, 28, 22, 0xffffffu, 141);
    for (r = 0; r < 9; r++) {
        int32_t y0 = 150 + (int32_t)(fm_powf((float)r / 9.0f, 1.8f) * 90.0f);
        int32_t y1 = 150 + (int32_t)(fm_powf((float)(r + 1) / 9.0f, 1.8f) * 90.0f);
        for (c = -8; c < 8; c++) {
            int32_t a = 120 + c * (8 + r * 5), b = 120 + (c + 1) * (8 + r * 5);
            rect(a, y0, b - a, y1 - y0 + 1, (r + c) & 1 ? 0xf6d4e6u : 0xfff7fbu, 256);
        }
    }
    for (i = 0; i < 4; i++)
        rect_hgrad(PIL[i][0], 40, PIL[i][1] / 2, 120, 0xe9c6dcu, 0xfffafcu, 256);
    palm(70, 150);
    palm(170, 150);
    ellipse_fill(120, 168, 40, 9, 0xbfe9eeu, 256);
    for (i = -2; i <= 2; i++)
        quad(120, 166, 120 + (float)i * 10, 118, 120 + (float)i * 20, 164, 1, 0x7ef0ffu, 230);
    for (y = 0; y < H; y++)                      /* the mist */
        hspan(0, W, y, lerpc(0xfff0fau, 0xffdcf0u, y * 256 / H),
              (int32_t)(256.0f * ((0.15f + d * 0.35f) + ((0.05f + d * 0.2f) - (0.15f + d * 0.35f)) * (float)y / (float)H)));
}

/* CH 12: a company that is not. A globe turning, its name, graphs of nothing, a ticker that reassures */
static void pic_corp(const pic_t *p)
{
    static const char MSG[] = "HAVE A COMFORTABLE DAY TODAY      EVERYTHING IS PROCEEDING      THE ONE WATCHING IS YOU      ";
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
    tw = text_w(&FONT_B, "THE COMPANY");
    text_dim(120 - tw / 2, (int32_t)(cy + r) + 8, &FONT_B, "THE COMPANY", 0xff9ad5u);
    for (i = 0; i < 7; i++) {
        int32_t h = 8 + (int32_t)((fm_sinf(t * 0.8f + (float)i * 1.3f + (float)p->prog) + 1.0f) * 0.5f * 30.0f);
        rect(20 + i * 12, 196 - h, 8, h, i & 1 ? 0x7ef0ffu : 0xb9a4ffu, 256);
    }
    for (i = 0; i < 8; i++)
        line_a((float)(130 + i * 11), 190.0f - (fm_cosf(t * 0.6f + (float)i) + 1.0f) * 14.0f, (float)(130 + (i + 1) * 11),
               190.0f - (fm_cosf(t * 0.6f + (float)(i + 1)) + 1.0f) * 14.0f, 0xffe58fu, 256);
    rect(0, 214, W, 16, 0x120a2au, 256);
    tw = text_w(&FONT_T, MSG);
    x0 = W - (int32_t)((p->t * 28u / 1000u) % (uint32_t)tw);
    text_dim(x0, 216, &FONT_T, MSG, 0xffe58fu);
    text_dim(x0 + tw, 216, &FONT_T, MSG, 0xffe58fu);
}

/* a programme with no picture yet: a grey that breathes */
static void pic_empty(const pic_t *p)
{
    int32_t v = 20 + (int32_t)(10.0f * fm_sinf((float)p->t * 0.001f));
    rect(0, 0, W, H, (uint32_t)(v << 16 | v << 8 | (v + 6)), 256);
}

/* ---------------------------------------------------------- the glass --- */
/* the programme's colours turned (programmes 4 and on: the same picture in other colours), scan lines, a dark rim,
 * and, worn, a pale band rolling down */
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
static void glass(int32_t y0, int32_t h, int hue, float wear, uint32_t t)
{
    int32_t x, y, by = (int32_t)((t * 22u / 1000u) % (H + 60u)) - 30, bh = 10 + (int32_t)(wear * 14.0f);
    int32_t ba = wear > 0.35f ? (int32_t)((wear - 0.35f) * 0.18f * 256.0f) : 0;
    for (y = y0; y < y0 + h; y++) {
        uint16_t *row = &cv_px[(uint32_t)(y - y0) * 240u];
        int32_t dy = y - 120, scan = (y & 1) ? 0 : 56;   /* .22 */
        int32_t inb = ba && y >= by && y < by + bh;
        for (x = 0; x < W; x++) {
            uint32_t c = swap16(row[x]), r = (c >> 11) << 3, g = ((c >> 5) & 63u) << 2, b = (c & 31u) << 3, k;
            int32_t dx = x - 120, d2 = (dx * dx + dy * dy) >> 7, dark;
            if (hue == 1) {                      /* other colours: the channels turned */
                k = r;
                r = g;
                g = b;
                b = k;
            } else if (hue == 2) {
                k = b;
                b = g;
                g = r;
                r = k;
            } else if (hue == 3) {
                k = g;
                g = b;
                b = k;
            }
            if (inb) {
                r += (255u - r) * (uint32_t)ba / 256u;
                g += (255u - g) * (uint32_t)ba / 256u;
                b += (255u - b) * (uint32_t)ba / 256u;
            }
            dark = 256 - scan - rim[d2 < RIM_N ? d2 : RIM_N - 1];
            if (dark < 0)
                dark = 0;
            r = r * (uint32_t)dark >> 8;
            g = g * (uint32_t)dark >> 8;
            b = b * (uint32_t)dark >> 8;
            row[x] = swap16(RGB(r, g, b));
        }
    }
}
#undef W
#undef H
