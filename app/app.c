/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 hacha */
/* NULL CHANNEL's app: the panel, the screen, the lights, and the engine (dsp/nc.c) in the audio interrupt. Part of
 * the unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope.
 *
 * ALGO turns the channel, PRESET the programme. The other knobs move a hidden state (nc_state) through a mixing that
 * itself turns slowly, so no knob keeps one meaning. The keys may catch a fragment, or not. PLAY switches the set on
 * and off; GLO (for now) shows the CPU's load. Left alone, the set changes channel by itself; touched, less often. */
#include <stddef.h>
#include "fastmath.h"

#define NPROG 12                                 /* programmes a channel (three kinds, each again in other colours) */
static const uint8_t CH_NUM[NC_NCH] = {3, 6, 9, 12};

/* ------------------------------------------------------------------ audio --- */
static float eng_l[APP_BLOCK], eng_r[APP_BLOCK], gain_now;
static volatile uint32_t st_last, st_peak, st_sum, st_n, st_over;
#ifdef PLAT_HOST
static uint32_t host_nonfinite;
static double host_peak, host_sq;
static uint32_t host_samples;
#endif

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i, t0 = plat_ticks24(), pct, budget;
    float gain = (float)master_q12 / 4096.0f * 8388000.0f;
    nc_render(eng_l, eng_r, n);
    budget = n * 1000000u / 44100u * PLAT_TICKS_PER_US;
    pct = (plat_ticks24() - t0) * 1000u / budget;   /* per mille of the block's time */
    st_last = pct;
    if (pct > st_peak)
        st_peak = pct;
    if (pct > 900u)
        st_over++;
    st_sum += pct;
    st_n++;
#ifdef PLAT_HOST
    for (i = 0; i < n; i++) {
        float a = eng_l[i], b = eng_r[i];
        if (!(a - a == 0.0f) || !(b - b == 0.0f))
            host_nonfinite++;
        a = fm_fabsf(a);
        if (a > host_peak)
            host_peak = a;
        host_sq += (double)a * a;
        host_samples++;
    }
#endif
    for (i = 0; i < n; i++) {
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * i] = (int32_t)(eng_l[i] * gain_now);
        lr[2 * i + 1] = (int32_t)(eng_r[i] * gain_now);
    }
}

void app_panic(void) { nc_mute(1); }

/* --------------------------------------------------------------- the set --- */
static struct {
    int ch, prog, on, cpu_shown;
    float s[4];                                  /* the hidden state */
    uint32_t touched;                            /* when a hand was last on it */
    uint32_t next_zap;                           /* when it changes channel by itself */
    uint32_t btn, keys;
    uint32_t osd_until, roll_until, slip_until, bars_until, bar_until;
    int32_t slip, slip_y, slip_h;
    float kv[NE], bar_v;                         /* the knobs' own values, for their bar only */
    uint32_t last_draw, frame;
    char msg[2][24];
    uint32_t msg_until;
} ui;
static uint32_t ui_rng = 0x1234567u;
static uint32_t urnd(void)
{
    ui_rng = ui_rng * 1664525u + 1013904223u;
    return ui_rng >> 8;
}
static float ufrand(void) { return (float)urnd() * (1.0f / 16777216.0f); }

void app_init(void)
{
    int i;
    nc_init();
    ui.ch = 0;
    ui.prog = 0;
    ui.on = 1;
    for (i = 0; i < 4; i++)
        ui.s[i] = 0.4f;
    for (i = 0; i < NE; i++)
        ui.kv[i] = 0.5f;
    nc_state(ui.s);
    nc_channel(ui.ch, ui.prog);
}

void app_splash(void) {}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
}

static void zap_next(uint32_t now)               /* the next change by itself: later while a hand is near */
{
    float secs = 40.0f + 70.0f * ufrand();
    if (now - ui.touched < 20000u)
        secs *= 2.5f;
    ui.next_zap = now + (uint32_t)(secs * 1000.0f);
}

static void tune(int ch, int prog, uint32_t now)
{
    if (ch != ui.ch)
        ui.bars_until = now + 900u;              /* the static, then the colour bars */
    else
        ui.roll_until = now + 400u;              /* the picture rolls */
    ui.ch = ch;
    ui.prog = prog;
    ui.osd_until = now + 2500u;
    nc_channel(ch, prog);
}

/* the knobs: each turn moves the four hidden states, each by its own share; the shares turn slowly */
static void knob(int k, int32_t d, uint32_t now)
{
    int i;
    float t = (float)now * 0.00001f;
    for (i = 0; i < 4; i++) {
        float w = fm_sinf(t * (1.0f + 0.37f * (float)k) + (float)(k * 4 + i) * 1.7f);
        ui.s[i] = fm_clampf(ui.s[i] + (float)d * 0.012f * w, 0.0f, 1.0f);
    }
    nc_state(ui.s);
    ui.kv[k] = fm_clampf(ui.kv[k] + (float)d * 0.02f, 0.0f, 1.0f);
    ui.bar_v = ui.kv[k];
    ui.bar_until = now + 1200u;
}

static void input(uint32_t now)
{
    uint32_t b = plat_buttons(), k = plat_keys(), down = b & ~ui.btn, kd = k & ~ui.keys;
    int e, i;
    int32_t d;
    ui.btn = b;
    ui.keys = k;
    if ((d = plat_enc(EN_ALGO)) != 0) {
        tune((int)(((ui.ch + d) % NC_NCH + NC_NCH) % NC_NCH), ui.prog, now);
        ui.touched = now;
    }
    if ((d = plat_enc(EN_PRESET)) != 0) {
        tune(ui.ch, (int)(((ui.prog + d) % NPROG + NPROG) % NPROG), now);
        ui.touched = now;
    }
    for (e = EN_SELECT; e < NE; e++) {
        if (e == EN_ALGO || e == EN_PRESET)
            continue;
        if ((d = plat_enc(e)) != 0) {
            knob(e, d, now);
            ui.touched = now;
        }
    }
    if (kd) {
        for (i = 0; i < NKEYS; i++)
            if (kd >> i & 1u)
                nc_key(i);
        ui.slip = (int32_t)(urnd() % 30u) - 15;
        if (!ui.slip)
            ui.slip = 7;
        ui.slip_y = (int32_t)(urnd() % 230u);
        ui.slip_h = 2 + (int32_t)(urnd() % 14u);
        ui.slip_until = now + 120u + urnd() % 200u;
        ui.touched = now;
    }
    if (down & (1u << B_PLAY)) {
        ui.on = !ui.on;
        nc_mute(!ui.on);
        ui.touched = now;
    }
    if (down & (1u << B_GLO)) {                  /* (for now) the load: from here */
        ui.cpu_shown = !ui.cpu_shown;
        st_peak = 0;
        st_sum = st_n = 0;
    }
    if (down & ~((1u << B_PLAY) | (1u << B_GLO))) {   /* the other buttons: a small thing, or nothing */
        if (urnd() & 1u)
            ui.roll_until = now + 150u;
        ui.touched = now;
    }
    if (b | k)
        ui.touched = now;
}

void app_input_only(void) { input(plat_ms()); }

/* ---------------------------------------------------------------- screen --- */
static void num_text(char *t, uint32_t v, int w)
{
    int i;
    for (i = w - 1; i >= 0; i--) {
        t[i] = (char)('0' + v % 10u);
        v /= 10u;
    }
    t[w] = 0;
}

#include "scenes.c"

static void pic_static(void)                     /* the snow between channels */
{
    int32_t x, y;
    for (y = 0; y < (int32_t)cv_h; y++)
        for (x = 0; x < 240; x += 2) {
            uint32_t v = urnd() & 255u;
            uint16_t c = swap16(RGB(v, v, v));
            cv_px[(uint32_t)y * 240u + (uint32_t)x] = c;
            cv_px[(uint32_t)y * 240u + (uint32_t)x + 1u] = c;
        }
}
static void pic_bars(void)                       /* the colour bars, a moment after the snow */
{
    static const uint32_t BAR[7] = {0xc0c0c0u, 0xc0c000u, 0x00c0c0u, 0x00c000u, 0xc000c0u, 0xc00000u, 0x0000c0u};
    int32_t i;
    for (i = 0; i < 7; i++)
        rect(i * 240 / 7, 0, 240 / 7 + 1, 173, BAR[i], 256);
    rect(0, 173, 240, 67, 0x101010u, 256);
}
static void osd_text(int32_t x, int32_t y, const felucca_font_t *f, const char *s)   /* green, a shadow under it */
{
    cv_text(x + 1, y + 1, f, s, RGB(0, 0, 0));
    cv_text(x, y, f, s, RGB(109, 255, 138));
}

static uint32_t draw_ms;
static void draw(uint32_t now)
{
    static uint32_t stuck_since, stuck_t0;
    static uint8_t was_stuck;
    int32_t band, roll = now < ui.roll_until ? (int32_t)((ui.roll_until - now) / 3u) : 0;
    pic_t p;
    if (nc_stuck && !was_stuck) {                /* a fragment caught: the picture holds too, a moment over and over */
        stuck_since = now;
        stuck_t0 = now;
    }
    was_stuck = nc_stuck;
    p.stuck = nc_stuck;
    p.stuck_ms = nc_stuck ? now - stuck_since : 0u;
    p.t = nc_stuck ? stuck_t0 + p.stuck_ms % 500u : now;
    p.prog = ui.prog;
    p.s = ui.s;
    for (band = 0; band < 2; band++) {
        int32_t y0 = band * 120;
        band_begin(y0, 120);
        if (!ui.on) {
            cv_blit(0, (uint32_t)y0);
            continue;
        }
        if (nc_static)
            pic_static();
        else if (now < ui.bars_until && ui.bars_until - now < 300u)
            pic_bars();
        else {
            cv_oy = -((y0 + roll) % 240);        /* rolling: the picture slides up, black where it has run out */
            if (ui.prog % 3 != 0)
                pic_empty(&p);
            else if (ui.ch == 0)
                pic_song(&p);
            else if (ui.ch == 1)
                pic_haze(&p);
            else if (ui.ch == 2)
                pic_mall(&p);
            else
                pic_corp(&p);
            cv_oy = -y0;
        }
        if (now < ui.slip_until) {               /* a key: a strip of the picture slips sideways for a moment */
            int32_t y, x;
            for (y = ui.slip_y; y < ui.slip_y + ui.slip_h; y++) {
                uint16_t *row = pxp(0, y);
                if (!row)
                    continue;
                if (ui.slip > 0)
                    for (x = 0; x < 240 - ui.slip; x++)
                        row[x] = row[x + ui.slip];
                else
                    for (x = 239; x >= -ui.slip; x--)
                        row[x] = row[x + ui.slip];
            }
        }
        glass(y0, 120, (ui.prog / 3) % 4, ui.s[3], now);
        if (band == 0 && (now < ui.osd_until || nc_static)) {   /* the channel, green, top left */
            char t[8];
            t[0] = 'C';
            t[1] = 'H';
            t[2] = ' ';
            num_text(t + 3, CH_NUM[ui.ch], 2);
            osd_text(14, 12, &FONT_B, t);
            if (nc_static || ui.osd_until - now > 1200u) {
                num_text(t, (uint32_t)(ui.prog + 1), 2);
                osd_text(14, 32, &FONT_XS, t);
            }
        }
        if (band == 1 && now < ui.bar_until) {   /* a knob: a bar with no name */
            int32_t i, n = (int32_t)(ui.bar_v * 16.0f + 0.5f);
            for (i = 0; i < 16; i++)
                rect(40 + i * 10, 206, 7, 10, 0x6dff8au, i < n ? 256 : 46);
        }
        if (band == 1 && ui.cpu_shown) {         /* the load (% of the block's time): now, the mean and the peak since
                                                  * GLO, blocks over 90 %; the audio's underruns since boot */
            static const char *const LBL[6] = {"NOW", "MEAN", "PEAK", "OVER", "XRUN", "DRAW"};
            uint32_t v[6], i;
            v[0] = st_last / 10u;
            v[1] = st_n ? st_sum / st_n / 10u : 0u;
            v[2] = st_peak / 10u;
            v[3] = st_over;
            v[4] = plat_xruns();
            v[5] = draw_ms;                      /* the last picture's drawing, ms */
            cv_rect(0, 150, 240, 50, C_BLACK);
            for (i = 0; i < 6u; i++) {
                char t[8];
                cv_text(6 + 39 * (int32_t)i, 154, &FONT_XS, LBL[i], RGB(160, 160, 160));
                num_text(t, v[i] > 9999u ? 9999u : v[i], v[i] > 999u ? 4 : 3);
                cv_text(6 + 39 * (int32_t)i, 172, &FONT_B, t, RGB(255, 255, 255));
            }
        }
        if (band == 0 && ui.msg_until && now < ui.msg_until)
            cv_text(10, 80, &FONT_XS, ui.msg[0], RGB(255, 255, 255));
        cv_blit(0, (uint32_t)y0);
    }
}

/* the keys' lights: now and then one comes on, mostly faint, stays a while and goes; a few at most, a little more
 * often as the sound is louder. While a fragment is caught they hold as they are */
static struct {
    uint32_t until[NKEYS];
    uint8_t lv[NKEYS];                           /* 0 off, 1 faint, 2 half, 3 lit */
    uint32_t shown_b, shown_k, shown_d, shown_m;
} lt;
static void lights(uint32_t now)
{
    uint32_t i, lit = 0, dim = 0, mid = 0, b = ui.on ? LED_PLAY_GREEN : 0u;
    int n = 0;
    if (!nc_stuck) {
        for (i = 0; i < NKEYS; i++)
            if (lt.lv[i]) {
                if ((int32_t)(now - lt.until[i]) >= 0)
                    lt.lv[i] = 0;
                else
                    n++;
            }
        if (ui.on && n < 4 && ufrand() < 0.015f + nc_level * 0.06f) {
            uint32_t k = urnd() % NKEYS;
            float r = ufrand();
            if (!lt.lv[k]) {
                lt.lv[k] = r < 0.55f ? 1u : r < 0.9f ? 2u : 3u;
                lt.until[k] = now + 300u + urnd() % 2200u;
            }
        }
    }
    if (ui.on)
        for (i = 0; i < NKEYS; i++) {
            if (lt.lv[i] == 3u)
                lit |= 1u << i;
            else if (lt.lv[i] == 2u)
                mid |= 1u << i;
            else if (lt.lv[i] == 1u)
                dim |= 1u << i;
        }
    if (b != lt.shown_b || lit != lt.shown_k || dim != lt.shown_d || mid != lt.shown_m) {
        lt.shown_b = b;
        lt.shown_k = lit;
        lt.shown_d = dim;
        lt.shown_m = mid;
        plat_lights(b, lit, 0u, dim, 1);
        plat_lights_mid(0u, mid);
    }
}

void app_ui_init(void)
{
    glass_init();
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.osd_until = plat_ms() + 2500u;
    zap_next(plat_ms());
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    input(now);
    if (ui.on && (int32_t)(now - ui.next_zap) >= 0) {   /* left alone, it changes by itself */
        /* (so far each channel's first kind of programme has a sound: left alone, the set stays among those) */
        if (ufrand() < 0.6f)
            tune((ui.ch + 1 + (int)(urnd() % (NC_NCH - 1))) % NC_NCH, 3 * (int)(urnd() % 4u), now);
        else
            tune(ui.ch, (ui.prog - ui.prog % 3 + 3 * (1 + (int)(urnd() % 3u))) % NPROG, now);
        zap_next(now);
    }
    if (now - ui.last_draw >= 40u) {
        ui.last_draw = now;
        ui.frame++;
        draw(now);
        draw_ms = plat_ms() - now;
        lights(now);
    }
}

/* ------------------------------------------------------------------ host --- */
#ifdef PLAT_HOST
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static uint32_t lingers0;
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "ch"))
        *got = ui.ch;
    else if (!strcmp(what, "prog"))
        *got = ui.prog;
    else if (!strcmp(what, "notes"))
        *got = (int)nc_notes;
    else if (!strcmp(what, "lingers"))
        *got = (int)nc_lingers;
    else if (!strcmp(what, "lingers_new"))       /* since the last "mark" */
        *got = (int)(nc_lingers - lingers0);
    else if (!strcmp(what, "stuck"))
        *got = nc_stuck;
    else if (!strcmp(what, "static"))
        *got = nc_static;
    else if (!strcmp(what, "steals"))
        *got = (int)nc_steals;
    else if (!strcmp(what, "on"))
        *got = ui.on;
    else if (!strcmp(what, "nonfinite"))
        *got = (int)host_nonfinite;
    else if (!strcmp(what, "peak_pm"))           /* the engine's peak, per mille of full scale */
        *got = (int)(host_peak * 1000.0);
    else if (!strcmp(what, "rms_pm"))
        *got = host_samples ? (int)(1000.0 * __builtin_sqrt(host_sq / (double)host_samples)) : 0;
    else
        return 0;
    return 1;
}
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d)
{
    (void)b;
    (void)c;
    (void)d;
    if (!strcmp(cmd, "mark")) {                  /* the counts and the level from here */
        lingers0 = nc_lingers;
        host_peak = host_sq = 0.0;
        host_samples = 0;
        return 1;
    }
    if (!strcmp(cmd, "state")) {                 /* state A B C D: the hidden state, percent */
        float s[4];
        int i;
        const char *p = plat_host_line;
        while (*p && *p != ' ')
            p++;
        for (i = 0; i < 4; i++)
            s[i] = (float)strtol(p, (char **)&p, 10) / 100.0f;
        for (i = 0; i < 4; i++)
            ui.s[i] = s[i];
        nc_state(s);
        return 1;
    }
    if (!strcmp(cmd, "load")) {                  /* the render's share of the time, as measured on the host */
        printf("load now %u mean %u peak %u (per mille) over %u\n", st_last, st_n ? st_sum / st_n : 0u, st_peak,
               st_over);
        return 1;
    }
    (void)a;
    return 0;
}
#endif
