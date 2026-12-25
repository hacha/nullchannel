/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 hacha */
/* NULL CHANNEL's app: the panel, the screen, the lights, and the engine (dsp/nc.c) in the audio interrupt. Part of
 * the unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c and announce.c are in scope.
 *
 * ALGO turns the channel, PRESET the programme. The other knobs move a hidden state (nc_state) through a mixing that
 * itself turns slowly, so no knob keeps one meaning. The keys leave a mark on the picture (SEL's page). PLAY switches
 * the set on and off. FX, LFO, ENV, SEQ, ARP and EDIT open a page along the bottom (EDIT's the picture's), GLO the
 * settings (and the load): while one is open, K1..K4 set its four things plainly, SELECT turns through the pages, and
 * the page's button is lit; left a while, it closes. HOME takes away at once what is drawn over the picture, or
 * (nothing there) shows the programme and the channel, as a change of either does: the programme's number and name top
 * left, the channel's top right. SAVE keeps the set as it is, and a power-on starts there; SAVE held forgets it, GLO's
 * settings with it: a power-on at CH 03 again, GLO's settings as they start; nothing changes now. REC catches the
 * bars from the next and plays them over till pressed again. OCT+ goes to a channel and a programme by chance, OCT- to
 * another programme of this channel, an eye-catch between.
 * Left alone, the set changes channel by itself (GLO, K1: how often); touched, less often; never while a page is
 * open. On a whim (GLO, K2: how much) it moves the pages' settings too, a few at a time, slowly, not far from where
 * each starts. The keys light now and then, each channel its own way (GLO, K3: how much). */
#include <stddef.h>
#include "fastmath.h"
#if defined PLAT_HOST && !defined __EMSCRIPTEN__
#include <stdlib.h>
#endif

static const uint8_t CH_NUM[] = {3, 6, 9, 12, 2, 62, 24}; /* a channel's number (by its index: its kinds, its seeds) */
/* the channels as ALGO meets them, low to high (not their indices': a channel added later keeps the others') */
static const uint8_t CH_ORD[] = {4, 0, 1, 2, 3, 6, 5};
/* the pictures with no sky: no stars at night (the room where a set shows itself; under the water; the radio's room;
 * the screensaver's screen; the office with the phone) */
static int indoors(int pic)
{
    return pic == 12 || pic == 16 || pic == 17 || pic == 19 || pic == 21 || pic == 23 || pic == 26 || pic == 27 || pic == 28 || pic == 29 ||
           pic == 31 || pic == 32 || pic == 33 || pic == 34 || pic == 35 ||
           pic >= 36;                            /* (CH 24: all, a roof over each) */
}
typedef char ch_rows[sizeof CH_NUM == NC_NCH && sizeof CH_ORD == NC_NCH ? 1 : -1];
static int ch_turn(int ch, int32_t d)           /* the channel d along the dial from ch (round) */
{
    int i = 0;
    while (i < NC_NCH - 1 && CH_ORD[i] != ch)
        i++;
    return CH_ORD[((i + d) % NC_NCH + NC_NCH) % NC_NCH];
}

/* -------------------------------------------------------------- settings --- */
#define SET_MAGIC 0x4E434836u                    /* "NCH6" (NCH1 had a level: MASTER's, not the set's; NCH2 where a
                                                  * power-on started; NCH3 four steps, the lights on or off; NCH4 no
                                                  * 筋書き; NCH5 no language, 8 bytes) */
#define SET_MAGIC3 0x4E434833u
#define SET_MAGIC4 0x4E434834u
#define SET_MAGIC5 0x4E434835u
#define GLO_MAX 8                                /* GLO's settings: 0 none, 1 .. 8 */
typedef struct {
    uint32_t magic;
    uint8_t autozap;                             /* how often it changes by itself: 0 never .. 8 (4 where it starts) */
    uint8_t lights;                              /* how much the keys' lights come on: 0 never .. 8 (4) */
    uint8_t tweak;                               /* how much it moves the pages' settings by itself: 0 never .. 8 */
    uint8_t form;                                /* (筋書き was here, 0 .. 8, until it went to SEQ's K2: read once, to
                                                  * carry it into a SAVE kept before; else unused) */
    uint8_t lang;                                /* GLO's K4, 英語: the words on the screen in Japanese only (0), or
                                                  * with English under them (1) */
} settings_t;
static settings_t set;
static void settings_defaults(void)
{
    set.magic = SET_MAGIC;
    set.autozap = 4;
    set.lights = 4;
    set.tweak = 4;
    set.form = 4;
    set.lang = 0;
}

/* the pages' settings: the engine's (FX, LFO, ENV, SEQ, ARP), then EDIT's, the picture's own (brightness, colour,
 * the top bent, the lines; where each starts: the picture as it was), then SEL's, the keys' marks (how strong, how fast, how
 * far into the sound, how long they linger: touch.c) */
#define NPV (NC_NPARAM + 8)
#define PV_PIC NC_NPARAM
#define PV_KEY (NC_NPARAM + 4)
static const float PIC_DEF[8] = {0.5f, 0.5f, 0.0f, 0.4f, 0.5f, 0.5f, 0.35f, 0.35f};
static float pv_def(int id) { return id < NC_NPARAM ? nc_param_def[id] : PIC_DEF[id - NC_NPARAM]; }

/* the set as SAVE kept it: the channel, the programme, the knobs' hidden state, the pages' settings */
#define SAVED_MAGIC 0x4E435335u                  /* "NCS5" (NCS1: no ARP, no EDIT; NCS2: no SEL; NCS3: the
                                                  * programmes five kinds an hour, a sixth kind's five hours after;
                                                  * NCS4: SEQ's K2 刻み, 筋書き GLO's K4) */
#define SAVED_MAGIC2 0x4E435332u
#define SAVED_MAGIC3 0x4E435333u
#define SAVED_MAGIC4 0x4E435334u
typedef struct {
    uint32_t magic;
    uint8_t ch, prog, rsv[2];
    float s[4];
    float pv[NPV];
} saved_t;
static int saved_load(saved_t *sv)               /* 1: one kept, whole and sound */
{
    int i, n = plat_store_load(OBJ_SAVED, sv, sizeof *sv);
    if (n == (int)(offsetof(saved_t, pv) + sizeof(float) * (NPV - 4)) && sv->magic == SAVED_MAGIC2) {   /* (kept
                                                  * before SEL had a page: its settings where they start) */
        for (i = NPV - 4; i < NPV; i++)
            sv->pv[i] = pv_def(i);
        sv->magic = SAVED_MAGIC3;
        n = (int)sizeof *sv;
    }
    if (n == (int)sizeof *sv && sv->magic == SAVED_MAGIC3 && sv->ch < NC_NCH && sv->prog < 30) {   /* (kept when
                                                  * the programmes were numbered five kinds an hour, a sixth kind's
                                                  * five hours after the 25: the same programme as numbered now) */
        int p = sv->prog, h = p < 25 ? p / 5 : (p - 25) % 5, k = p < 25 ? p % 5 : 5;
        if (k < nc_kn[sv->ch]) {
            sv->prog = (uint8_t)nc_prog(sv->ch, h, k);
            sv->magic = SAVED_MAGIC4;
        }
    }
    if (n == (int)sizeof *sv && sv->magic == SAVED_MAGIC4) {   /* (kept when SEQ's K2 was 刻み: 筋書き there now,
                                                  * as GLO had it; 刻み follows the loops) */
        sv->pv[NC_P_FORM] = set.form <= GLO_MAX ? (float)set.form / (float)GLO_MAX : pv_def(NC_P_FORM);
        sv->magic = SAVED_MAGIC;
    }
    if (n != (int)sizeof *sv || sv->magic != SAVED_MAGIC || sv->ch >= NC_NCH || sv->prog >= nc_progs(sv->ch))
        return 0;
    for (i = 0; i < 4; i++)
        if (!(sv->s[i] >= 0.0f && sv->s[i] <= 1.0f))
            return 0;
    for (i = 0; i < NPV; i++)
        if (!(sv->pv[i] >= 0.0f && sv->pv[i] <= 1.0f))
            return 0;
    return 1;
}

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
#define EC_NKIND 11u                             /* the eye-catch's cards (scenes.c) */
static struct {
    int ch, prog, on;
    float s[4];                                  /* the hidden state */
    uint32_t touched;                            /* when a hand was last on it */
    uint32_t next_zap;                           /* when it changes channel by itself */
    int zap_wait;                                /* a change made, its song not begun: the next by itself counted
                                                  * from when it does */
    uint32_t btn, keys;
    uint32_t osd_until, roll_until, bars_until, bar_until;
    float bar_v;                                 /* MASTER: the volume's bar, how far (0..1) */
    int32_t vol_seen;                            /* MASTER as last shown (-1: not read yet) */
    uint32_t hid_at;                             /* K1..K4 with no page: last turned (0: not yet), for the picture */
    uint32_t last_draw, frame;
    uint32_t boot_until;                         /* the set warming up: the snow and its name */
    int page, page_last;                         /* the page open along the bottom (-1: none); the last one */
    uint32_t page_until;                         /* it closes then */
    int page_row;                                /* the column turned last (-1: none) */
    float pv[NPV];                               /* the pages' settings: the engine's, then EDIT's (SAVE keeps them) */
    uint8_t set_dirty;
    uint32_t off_at;                             /* switched off: the picture shrinks to a line */
    char msg[2][24];
    uint32_t msg_until;
    uint32_t saved_until;                        /* SAVE kept the set (or forgot it): its word shown, its button lit,
                                                  * till then */
    int saved_word;                              /* (which: 1 kept, 2 forgotten) */
    uint8_t save_wait;                           /* SAVE down: kept on its release, forgotten once held */
    uint32_t save_at;
    uint8_t rec_wait;                            /* REC down: a catch on its release (from when it went down), the
                                                  * section forgotten once held */
    uint32_t rec_at;
    uint32_t rec_shown;                          /* REC let go (a catch): its mark shown a moment from then, however
                                                  * short what it takes */
    uint32_t ec_at, ec_until;                    /* OCT: the eye-catch's card, from, till */
    int ec_kind;                                 /* (which card: never the last one again) */
} ui;
static uint32_t ui_rng = 0x1234567u;
#ifdef PLAT_HOST
static int ec_force;                             /* (a test's: the next eye-catch's card, plus one) */
#endif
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
    saved_t sv;
    int n = plat_store_load(OBJ_SETTINGS, &set, sizeof set), got = n == (int)sizeof set || n == 8;   /* (8: kept
                                                  * before the language, NCH5 and before) */
    if (got && set.magic == SET_MAGIC3 && set.autozap <= 3u && set.lights <= 1u && set.tweak <= 3u) {   /* (kept as
                                                  * four steps: the same steps among eight) */
        set.magic = SET_MAGIC;
        set.autozap = (uint8_t)(set.autozap * 2u);
        set.tweak = (uint8_t)(set.tweak * 2u);
        set.lights = set.lights ? 4u : 0u;
        set.magic = SET_MAGIC4;
    }
    if (got && set.magic == SET_MAGIC4) {        /* (no 筋書き then: as it starts) */
        set.magic = SET_MAGIC5;
        set.form = 4;
    }
    if (got && n == 8 && set.magic == SET_MAGIC5) {   /* (no language then: Japanese) */
        set.magic = SET_MAGIC;
        set.lang = 0;
    }
    if (!got || set.magic != SET_MAGIC || set.autozap > GLO_MAX || set.lights > GLO_MAX || set.tweak > GLO_MAX ||
        set.form > GLO_MAX || set.lang > 1u)
        settings_defaults();
    nc_snow(1);
    ui.ch = 0;
    ui.prog = 0;
    ui.on = 1;
    ui.vol_seen = -1;
    for (i = 0; i < 4; i++)
        ui.s[i] = 0.4f;
    for (i = 0; i < NE; i++)
    ui.page = -1;
    for (i = 0; i < NPV; i++)
        ui.pv[i] = pv_def(i);
    if (saved_load(&sv)) {                       /* where SAVE left it (none kept: CH 03) */
        ui.ch = sv.ch;
        ui.prog = sv.prog;
        for (i = 0; i < 4; i++)
            ui.s[i] = sv.s[i];
        for (i = 0; i < NPV; i++)
            ui.pv[i] = sv.pv[i];
    }
    for (i = 0; i < NC_NPARAM; i++)
        nc_param(i, ui.pv[i]);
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
    if (ann_on()) {                              /* and to a screen reader (announce.c, fm1-reader) */
        char t[2 * 24];
        uint32_t n = 0;
        for (i = 0; ui.msg[0][i]; i++)
            t[n++] = ui.msg[0][i];
        if (ui.msg[1][0])
            t[n++] = ' ';
        for (i = 0; ui.msg[1][i]; i++)
            t[n++] = ui.msg[1][i];
        t[n] = 0;
        ann_say(t, 0, ANN_NOW);
    }
}

static void zap_next(uint32_t now)               /* the next change by itself: later while a hand is near */
{
    static const float OFTEN[GLO_MAX + 1] = {1, 3.9f, 2.5f, 1.6f, 1, 0.63f, 0.4f, 0.27f, 0.18f};   /* (0: never;
                                                  * app_frame. 2, 4, 6: the four steps' rarely, now and then, often) */
    float secs = (40.0f + 70.0f * ufrand()) * OFTEN[set.autozap > GLO_MAX ? 0 : set.autozap];
    if (now - ui.touched < 20000u)
        secs *= 2.5f;
    ui.next_zap = now + (uint32_t)(secs * 1000.0f);
}

static int prog_on(int ch, int from, int prog)   /* the programme on ch at the same hour, the same place (or the
                                                  * last kind's) as prog on from */
{
    int k = nc_place(from, prog);
    return nc_prog(ch, nc_hour(from, prog), k < nc_kn[ch] ? k : nc_kn[ch] - 1);
}
#ifdef PLAT_HOST
/* (a video's: the script's "spread N") a programme by chance is never of a kind among the last N shown, the one on
 * now with them: N others at least between two of a kind; another channel if none is left here (0: as the device
 * does). What is shown, watched: the fewest others between two of a kind (expect kind_gap_min; -1: none again yet) */
#define SH_RING 64u
#define SPREAD_MAX 24                            /* (another channel's kinds outnumber them: one is always left) */
static int spread_n;
static uint8_t sh_kind[SH_RING];                 /* the kinds shown, in turn */
static uint32_t sh_n;                            /* (since boot) */
static int sh_gap_min = -1, sh_ch = -1, sh_prog = -1;
static void shown_watch(void)
{
    uint32_t i;
    int k;
    if (ui.ch == sh_ch && ui.prog == sh_prog)
        return;
    sh_ch = ui.ch;
    sh_prog = ui.prog;
    k = nc_kind(ui.ch, ui.prog);
    for (i = 1; i <= sh_n && i < SH_RING; i++)
        if (sh_kind[(sh_n - i) % SH_RING] == k) {
            if (sh_gap_min < 0 || (int)i - 1 < sh_gap_min)
                sh_gap_min = (int)i - 1;
            break;
        }
    sh_kind[sh_n++ % SH_RING] = (uint8_t)k;
}
static int spread_bars(int k)                    /* k among the last N shown */
{
    uint32_t i;
    for (i = 1; i <= sh_n && i <= (uint32_t)spread_n; i++)
        if (sh_kind[(sh_n - i) % SH_RING] == k)
            return 1;
    return 0;
}
static int spread_pick(int far, int *ch, int *prog)
{
    static uint16_t cand[NC_NCH * NC_PROGS_MAX];
    int n, c, p, tries;
    if (!spread_n)
        return 0;
    for (tries = 0; tries < 2; tries++, far = 1) {
        n = 0;
        for (c = 0; c < NC_NCH; c++)
            if (far ? c != ui.ch : c == ui.ch)
                for (p = 0; p < nc_progs(c); p++)
                    if (!(c == ui.ch && p == ui.prog) && !spread_bars(nc_kind(c, p)))
                        cand[n++] = (uint16_t)(c * NC_PROGS_MAX + p);
        if (n) {
            int v = cand[urnd() % (uint32_t)n];
            *ch = v / NC_PROGS_MAX;
            *prog = v % NC_PROGS_MAX;
            return 1;
        }
    }
    return 0;
}
#endif
static void pick(int far, int *ch, int *prog)   /* by chance: another channel and any of its programmes (far), or
                                                  * another programme of this one */
{
#ifdef PLAT_HOST
    if (spread_pick(far, ch, prog))
        return;
#endif
    if (far) {
        *ch = (ui.ch + 1 + (int)(urnd() % (NC_NCH - 1))) % NC_NCH;   /* (one draw a statement: in order) */
        *prog = (int)(urnd() % (uint32_t)nc_progs(*ch));
    } else {
        *ch = ui.ch;
        *prog = (ui.prog + 1 + (int)(urnd() % (uint32_t)(nc_progs(ui.ch) - 1))) % nc_progs(ui.ch);
    }
}
#define OSD_MS 3500u                             /* a change shown: the channel this long, the programme (its
                                                  * number, its name) 1.2 s less */
static int pic_ready(uint32_t now)               /* the programme's picture on (not the static, nor the colour bars
                                                  * after it) */
{
    return !nc_static && now >= ui.bars_until;
}
static int osd_on(uint32_t now)                  /* the channel and the programme shown (not over the static, an
                                                  * eye-catch, nor what comes before a programme tuned in: shown when
                                                  * its picture begins) */
{
    return now < ui.osd_until && pic_ready(now) && now >= ui.ec_until && !nc_first && !nc_asked();
}
static int prog_on_screen(uint32_t now)          /* the programme's line (its number, its name) */
{
    return osd_on(now) && ui.osd_until - now > 1200u;
}
static int vcr_on(uint32_t now)                  /* the rerun: the tape deck's ▶ 再生 as a song starts (not over a
                                                  * page or MASTER's bar) */
{
    return osd_on(now) && !nc_static && nc_hour(ui.ch, ui.prog) == NC_RERUN && ui.page < 0 && now >= ui.bar_until;
}
static void tune(int ch, int prog, uint32_t now)
{
    if (ch != ui.ch)
        ui.bars_until = now + 900u;              /* the static, then the colour bars */
    else
        ui.roll_until = now + 400u;              /* the picture rolls */
    ui.ch = ch;
    ui.prog = prog;
    ui.osd_until = now + OSD_MS;
    ui.zap_wait = 1;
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
    ui.hid_at = now ? now : 1u;
}

/* the pages: FX the record's grain, LFO its wavering, ENV the room, SEQ what is caught, ARP the chord spilled, EDIT
 * the picture; GLO the set's settings */
#define NPAGE 8
#define PG_SEL 6
#define PG_GLO 7
#define PAGE_MS 8000u
static const uint8_t PAGE_BTN[NPAGE] = {B_FX, B_LFO, B_ENV, B_SEQ, B_ARP, B_EDIT, B_SEL, B_GLO};
typedef char pg_rows[PG_GLO * 4 == NPV ? 1 : -1];
static uint32_t page_buttons(void)
{
    uint32_t m = 0;
    int p;
    for (p = 0; p < NPAGE; p++)
        m |= 1u << PAGE_BTN[p];
    return m;
}

static void page_close(uint32_t now)
{
    if (ui.page < 0)
        return;
    if (ui.page == PG_GLO && ui.set_dirty) {     /* GLO's settings kept as it closes */
        ui.set_dirty = 0;
        plat_store_save(OBJ_SETTINGS, &set, sizeof set);
    }
    ui.page = -1;
    zap_next(now);                               /* (a change by itself not at once after: a hand was just here) */
}

static void page_open(int p, uint32_t now)
{
    if (ui.page != p)
        page_close(now);
    if (p == PG_GLO && ui.page != PG_GLO) {
        st_peak = 0;                             /* (the load: from here) */
        st_sum = st_n = 0;
    }
    ui.page = ui.page_last = p;
    ui.page_until = now + PAGE_MS;
    ui.page_row = -1;
}

static void save_said(int word, uint32_t now)   /* SAVE's word, its button lit (with the channel and its programme:
                                                  * what was kept, or is no longer) */
{
    ui.saved_word = word;
    ui.saved_until = now + 1800u;
    ui.osd_until = now + 1800u + 1200u;
}

static float kf_out(int id);
static void kf_press(int key, uint32_t now);
static void kf_update(uint32_t now, uint32_t held);
static void input(uint32_t now)
{
    uint32_t b = plat_buttons(), k = plat_keys(), down = b & ~ui.btn, kd = k & ~ui.keys;
    int e, i;
    int32_t d;
    ui.btn = b;
    ui.keys = k;
    {   /* MASTER turned: the set's volume shown, a bar along the bottom, as a TV shows it (its noise, a step or two,
         * not) */
        int32_t m = (int32_t)plat_master();
        if (ui.vol_seen < 0)
            ui.vol_seen = m;
        else if (m - ui.vol_seen >= 24 || ui.vol_seen - m >= 24) {
            ui.vol_seen = m;
            ui.bar_until = now + 1500u;
        }
        if (now < ui.bar_until)
            ui.bar_v = fm_clampf((float)m / 4096.0f, 0.0f, 1.0f);
    }
    if ((d = plat_enc(EN_ALGO)) != 0) {
        int ch = ch_turn(ui.ch, d);
        tune(ch, prog_on(ch, ui.ch, ui.prog), now);
        ui.touched = now;
    }
    if ((d = plat_enc(EN_PRESET)) != 0) {
        int n = nc_progs(ui.ch);
        tune(ui.ch, (int)(((ui.prog + d) % n + n) % n), now);
        ui.touched = now;
    }
    if ((d = plat_enc(EN_SELECT)) != 0) {        /* SELECT: through the pages (closed: the last one opens) */
        ui.touched = now;
        page_open(ui.page < 0 ? ui.page_last : (int)(((ui.page + d) % NPAGE + NPAGE) % NPAGE), now);
    }
    for (e = EN_K1; e <= EN_K4; e++) {
        if ((d = plat_enc(e)) != 0) {
            int col = e - EN_K1;
            ui.touched = now;
            if (ui.page == PG_GLO) {             /* GLO's settings, each under its knob: K1 how often it changes
                                                  * channel by itself, K2 how much the settings move by themselves,
                                                  * K3 how much the keys light; K4 English under the words, or not
                                                  * (right: する, left: しない) */
                uint8_t *v = col == 0 ? &set.autozap : col == 1 ? &set.tweak : col == 2 ? &set.lights : 0;
                if (col == 3) {
                    if (set.lang != (d > 0)) {
                        set.lang = (uint8_t)(d > 0);
                        ui.set_dirty = 1;
                    }
                } else if (v) {
                    int n = (int)*v + (int)d;
                    *v = (uint8_t)(n < 0 ? 0 : n > GLO_MAX ? GLO_MAX : n);
                    ui.set_dirty = 1;
                }
            } else if (ui.page >= 0) {           /* a page's setting, plainly: 40 steps across */
                int id = ui.page * 4 + col;
                ui.pv[id] = fm_clampf(ui.pv[id] + (float)d * 0.025f, 0.0f, 1.0f);
                if (fm_fabsf(ui.pv[id] - pv_def(id)) < 0.01f)   /* (where it starts, exactly) */
                    ui.pv[id] = pv_def(id);
                if (id < NC_NPARAM)
                    nc_param(id, kf_out(id));
            } else {
                knob(e, d, now);
                continue;
            }
            ui.page_row = col;
            ui.page_until = now + PAGE_MS;
        }
    }
    if (kd) {                                    /* a key: a mark on the picture (touch.c) */
        for (i = 0; i < NKEYS; i++)
            if (kd >> i & 1u)
                kf_press((int)i, now);
        ui.touched = now;
    }
    if (down & (1u << B_PLAY)) {
        ui.on = !ui.on;
        nc_mute(!ui.on);
        ui.off_at = ui.on ? 0u : (now ? now : 1u);
        ui.touched = now;
    }
    for (i = 0; i < NPAGE; i++)                  /* a page's button: it opens, or (open) closes */
        if (down & (1u << PAGE_BTN[i])) {
            ui.touched = now;
            if (ui.page == i)
                page_close(now);
            else
                page_open(i, now);
        }
    if (down & (1u << B_HOME)) {                 /* HOME: what is drawn over the picture, gone at once (the page, the
                                                  * channel and the programme, MASTER's bar, a word); the broadcast's
                                                  * own (a commercial, the station's name, the test card) stays.
                                                  * Nothing there: the programme and the channel shown, a while */
        if (ui.page >= 0 || osd_on(now) || now < ui.bar_until || (ui.msg_until && now < ui.msg_until) ||
            now < ui.saved_until) {
            page_close(now);
            ui.osd_until = ui.bar_until = ui.msg_until = ui.saved_until = 0;
        } else if (now >= ui.ec_until)
            ui.osd_until = now + 3000u + 1200u;
        ui.touched = now;
    }
    if (down & (1u << B_SAVE)) {                 /* SAVE: tapped, the set kept on its release; held, forgotten */
        ui.save_wait = 1;
        ui.save_at = now;
        ui.touched = now;
    }
    if (ui.save_wait && (b >> B_SAVE & 1u) && now - ui.save_at >= 700u) {   /* held: what was kept, forgotten (a
                                                  * power-on at CH 03), at once */
        settings_t keep = set;
        ui.save_wait = 0;
        settings_defaults();                     /* (GLO's settings as they start, stored for the next power-on only:
                                                  * what is set now stays; a closing GLO has nothing old to save) */
        ui.set_dirty = 0;
        plat_store_save(OBJ_SETTINGS, &set, sizeof set);
        set = keep;
        if (plat_store_save(OBJ_SAVED, &ui, 0) == 0)   /* (an empty object: none) */
            save_said(2, now);
    }
    if (ui.save_wait && !(b >> B_SAVE & 1u)) {   /* released before: the set as it is, kept (the one kept before,
                                                  * gone) */
        saved_t sv;
        int i;
        ui.save_wait = 0;
        sv.magic = SAVED_MAGIC;
        sv.ch = (uint8_t)ui.ch;
        sv.prog = (uint8_t)ui.prog;
        sv.rsv[0] = sv.rsv[1] = 0;
        for (i = 0; i < 4; i++)
            sv.s[i] = ui.s[i];
        for (i = 0; i < NPV; i++)
            sv.pv[i] = ui.pv[i];
        if (plat_store_save(OBJ_SAVED, &sv, sizeof sv) == 0)
            save_said(1, now);
    }
    if (down & (1u << B_REC)) {                  /* REC: tapped, a section caught; held, forgotten */
        nc_rec_down();
        ui.rec_wait = 1;
        ui.rec_at = now;
        ui.touched = now;
    }
    if (ui.rec_wait && (b >> B_REC & 1u) && now - ui.rec_at >= 700u) {   /* held: at once */
        ui.rec_wait = 0;
        nc_rec_clear();
    }
    if (ui.rec_wait && !(b >> B_REC & 1u)) {     /* released before */
        ui.rec_wait = 0;
        ui.rec_shown = now;
        nc_rec_catch();
    }
    if (down & ((1u << B_OCTDN) | (1u << B_OCTUP))) {   /* the octaves: OCT+ a channel and a programme by chance,
                                                  * OCT- another programme here; an eye-catch first (again during
                                                  * it: from its start) */
        int ch, pr;
        pick(!!(down & (1u << B_OCTUP)), &ch, &pr);
        ui.ch = ch;
        ui.prog = pr;
        ui.ec_at = now;
        ui.ec_until = now + NC_EC_MS;
        ui.ec_kind = (ui.ec_kind + 1 + (int)(urnd() % (EC_NKIND - 1u))) % EC_NKIND;
#ifdef PLAT_HOST
        if (ec_force)                            /* (a test: this card) */
            ui.ec_kind = ec_force - 1;
        ec_force = 0;
#endif
        ui.bars_until = ui.roll_until = 0;
        ui.osd_until = ui.ec_until + OSD_MS;
        ui.zap_wait = 1;
        nc_catch(ch, pr);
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
#include "touch.c"

static void pic_static(uint32_t level)           /* the snow between channels; level of 256 */
{
    int32_t x, y;
    for (y = 0; y < (int32_t)cv_h; y++)
        for (x = 0; x < 240; x += 2) {
            uint32_t v = (urnd() & 255u) * level >> 8;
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

static void testcard(int32_t a, int kind)        /* the broadcast's end, between records: the bars (or a pattern),
                                                  * the night's last words */
{
    static const uint32_t BAR[7] = {0xc0c0c0u, 0xc0c000u, 0x00c0c0u, 0x00c000u, 0xc000c0u, 0xc00000u, 0x0000c0u},
                          LOW[7] = {0x0000c0u, 0x101010u, 0xc000c0u, 0x101010u, 0x00c0c0u, 0x101010u, 0xc0c0c0u};
    int32_t i, x;
    if (kind) {                                  /* the other: a pattern, a circle, its greys and its fine lines */
        rect(0, 0, 240, 186, 0x5a5a5au, a);
        for (i = 0; i <= 12; i++) {
            rect(i * 20, 0, 1, 186, 0xd0d0d0u, a * 3 / 5);
            if (i * 16 < 186)
                rect(0, i * 16 + 6, 240, 1, 0xd0d0d0u, a * 3 / 5);
        }
        ellipse_fill(120, 94, 76, 76, 0x262626u, a);
        for (i = 0; i < 6; i++)                  /* the greys */
            rect(66 + i * 18, 52, 18, 22, 0x101010u + 0x2a2a2au * (uint32_t)i, a);
        for (x = 50; x < 190; x++)               /* the lines, finer to the right */
            if ((x - 50) % (x < 96 ? 6 : x < 142 ? 4 : 2) == 0)
                rect(x, 82, 1, 22, 0xe0e0e0u, a);
        rect(56, 112, 128, 22, 0x808080u, a);
        rect(120, 18, 1, 152, 0xe0e0e0u, a / 2);
        rect(44, 94, 152, 1, 0xe0e0e0u, a / 2);
        ellipse(120.0f, 94.0f, 76.0f, 76.0f, 0xf0f0f0u, a);
        ellipse(120.0f, 94.0f, 75.0f, 75.0f, 0xf0f0f0u, a);
        for (i = 0; i < 4; i++)                  /* its corners */
            ellipse((float)(i & 1 ? 216 : 24), (float)(i & 2 ? 162 : 24), 13.0f, 13.0f, 0xf0f0f0u, a * 3 / 4);
        rect(0, 186, 240, 54, 0x101010u, a);
        jp_mid(JP_END, 120, 216, 0xd8d8d8u, a);
        return;
    }
    for (i = 0; i < 7; i++) {
        rect(i * 240 / 7, 0, 240 / 7 + 1, 150, BAR[i], a);
        rect(i * 240 / 7, 150, 240 / 7 + 1, 18, LOW[i], a);
    }
    rect(0, 168, 240, 72, 0x101010u, a);
    jp_mid(JP_END, 120, 210, 0xd8d8d8u, a);
}

/* the picture follows the record: its time runs as fast as the record plays (slower, slowing to a stop), goes back
 * when a loop plays its bars again; the record's ending fades it, a muffle dims it, a drag tears it */
static struct {
    uint32_t t;                                  /* the picture's own time (ms) */
    float frac;
    uint32_t t0, last, again_at;                 /* a loop's start, to go back to; a pass again: when */
    uint32_t rec_n, again_n, backs;              /* (backs: times it went back, for the tests) */
    float lv, lv_mid, lv_sc;                     /* the sound's level, eased; the chart's middle and scale */
    uint8_t lv_hist[10];                         /* the chart's points, 0.8 s apart */
    uint32_t lv_at;                              /* when the last point was taken */
    uint32_t bells, rings, ring_at, bell_last;   /* the sounds the picture answers (the bells; the water's cymbal,
                                                  * the desktop's keys) heard; their rings (within a moment of
                                                  * each other, one); when the last ring began; the last heard */
    int32_t tear_y, tear_h, tear_s;
    uint8_t dragging;
    float card;                                  /* the broadcast's end: the test card between records, 0..1 */
    uint8_t blue;                                /* the rerun: the deck's blue between records (the tape blank) */
    uint32_t blue_off;                           /* (when it went: the picture rolling in) */
    uint32_t card_seq;                           /* (the cards shown: the bars and the pattern in turn) */
    int src;                                     /* the picture whose sounds are counted */
    uint32_t bars;                               /* the bars begun, seen */
    int32_t in_bar;                              /* the sounds heard since this bar began */
    uint32_t cm_at;                              /* the morning: a commercial began (0: none on) */
    uint32_t cm_seq;                             /* the commercials seen: each the next of three (from a chance one) */
    int cm_kind;                                 /* (0-2 the commercials; 3 the weather) */
    uint32_t cm_seed;
    uint32_t cms;                                /* the commercials begun, seen */
    uint32_t id_at, ids, id_seq;                 /* the night: its station's name began (0: none on); those seen */
    int id_kind;
} pc;
static void picture_time(uint32_t now)
{
    float rdt = fm_minf((float)(now - pc.last), 400.0f), dt = (float)(now - pc.last) * fm_clampf(nc_speed, 0.0f, 2.0f) + pc.frac;
    pc.last = now;
    if (dt > 400.0f)
        dt = 400.0f;
    pc.t += (uint32_t)dt;
    pc.frac = dt - (float)(uint32_t)dt;
    if (pc.rec_n != nc_pass_rec) {
        pc.rec_n = nc_pass_rec;
        pc.t0 = pc.t;
    }
    {                                            /* the level: eased over ~0.3 s; a chart point every 0.8 s */
        float m = fm_clampf((nc_level - 0.08f) * (1.0f / 0.3f), 0.0f, 1.0f);
        pc.lv += (m - pc.lv) * fm_minf(1.0f, rdt * (1.0f / 300.0f));   /* (in the room's time: it hears the
                                                  * record slow, not slowly) */
        if (now - pc.lv_at >= 800u) {
            int i;
            for (i = 0; i < 9; i++)
                pc.lv_hist[i] = pc.lv_hist[i + 1];
            pc.lv_hist[9] = (uint8_t)(pc.lv * 255.0f);
            pc.lv_at = now - (now - pc.lv_at) % 800u;
        }
        {                                        /* the chart's scale: fitted to its points, eased over ~0.4 s */
            int32_t i, lo = 255, hi = 0;
            float k = fm_minf(1.0f, rdt * (1.0f / 400.0f));
            for (i = 0; i < 10; i++) {
                lo = pc.lv_hist[i] < lo ? pc.lv_hist[i] : lo;
                hi = pc.lv_hist[i] > hi ? pc.lv_hist[i] : hi;
            }
            pc.lv_mid += ((float)(hi + lo) * 0.5f - pc.lv_mid) * k;
            pc.lv_sc += (30.0f / (float)(hi - lo < 50 ? 50 : hi - lo) - pc.lv_sc) * k;
        }
    }
    {                                            /* (the card: in over 1.2 s once the record has gone quiet, out
                                                  * over 0.4 s as the next begins) */
        int on = ((nc_between && nc_fade < 0.1f) || nc_card) && nc_hour(ui.ch, ui.prog) == 3;
        if (on && pc.card <= 0.0f)
            pc.card_seq++;
        pc.card = fm_clampf(pc.card + (on ? rdt / 1200.0f : -rdt / 400.0f), 0.0f, 1.0f);
    }
    {                                            /* (the rerun's blue: cut in once the record has gone quiet, cut out
                                                  * as the next begins) */
        int on = nc_between && nc_fade < 0.1f && nc_hour(ui.ch, ui.prog) == NC_RERUN;
        if (!on && pc.blue)
            pc.blue_off = now;
        pc.blue = (uint8_t)on;
    }
    {
        int pic = nc_kind(ui.ch, ui.prog), hr = nc_hour(ui.ch, ui.prog);   /* (the water: its cymbal, at night when it rests every fourth bar;
                                                  * the desktop: its keys; the room of echoes: its moment, sung, on the
                                                  * saxophone, on the piano; the melted sun: its chords; under the
                                                  * water and the dream: the singer's line; the music box: its notes, each; the loading, the fountain: the vibraphone's;
                                                  * the rest, bells) */
        uint32_t heard = pic == 1 ? (hr == 1 ? nc_bars / 4u : nc_crashes) :
                         pic == 5 || pic == 14 || pic == 15 ? nc_keys : pic == 12 || pic == 16 || pic == 24 || pic == 28 ? nc_sung :
                         pic == 13 || pic == 25 || pic == 26 ? nc_leads : nc_bells,
                 apart = pic == 5 ? 200u : pic == 23 || pic == 24 || pic == 25 || pic == 26 ? 60u : 1500u;   /* (the music
                                                  * box, the loading: each note a step; the dream: each syllable) */
        if (pic + NC_NKIND * hr != pc.src) {     /* (another picture, or hour: its own sounds from now) */
            pc.src = pic + NC_NKIND * hr;
            pc.bells = heard;
            pc.ring_at = 0;
            pc.in_bar = 0;
        }
        if (pc.bars != nc_bars) {
            pc.bars = nc_bars;
            pc.in_bar = 0;
        }
        pc.in_bar += (int32_t)(heard - pc.bells);
        if (pc.bells != heard) {
            pc.bells = heard;
            if (now - pc.bell_last > apart) {
                pc.rings++;
                pc.ring_at = now;
            }
            pc.bell_last = now;
        }
    }
    if (nc_cm && (!pc.cm_at || pc.cms != nc_cms)) {   /* (one begun: one cut off for another, too) */
        pc.cms = nc_cms;
        pc.cm_at = now ? now : 1u;
        pc.cm_seed = glrnd();
        if (nc_fc)                               /* the day's weather */
            pc.cm_kind = 3;
        else {
            if (!pc.cm_seq)
                pc.cm_seq = 1u + glrnd() % 3u;
            pc.cm_kind = (int)(pc.cm_seq++ % 3u);
        }
    }
    else if (!nc_cm)
        pc.cm_at = 0;
    if (nc_id && (!pc.id_at || pc.ids != nc_ids)) {
        pc.ids = nc_ids;
        pc.id_at = now ? now : 1u;
        pc.id_kind = (int)(pc.id_seq++ & 1u);    /* (the orbit, the tower, in turn) */
    } else if (!nc_id)
        pc.id_at = 0;
    if (pc.again_n != nc_pass_again) {
        pc.again_n = nc_pass_again;
        pc.backs += pc.t != pc.t0;
        pc.t = pc.t0;
        if (!nc_chop)                            /* (a chop's passes go back without the line: too often) */
            pc.again_at = now;
    }
}
static float up(int id)                          /* a page's setting past where it starts, 0..1 */
{
    float d = pv_def(id);
    return ui.pv[id] > d ? (ui.pv[id] - d) / (1.0f - d) : 0.0f;
}
static float down(int id)                        /* below where it starts, 0..1 */
{
    float d = pv_def(id);
    return ui.pv[id] < d ? (d - ui.pv[id]) / d : 0.0f;
}
static void look_make(look_t *lk, uint32_t now)
{
    int v = nc_hour(ui.ch, ui.prog);
    float u, w = ui.s[3];
    look_clear(lk);
    if (v && now >= ui.ec_until) {               /* the programme's hour (not over an eye-catch) */
        grade_make(v);
        lk->gk = v != NC_RERUN ? 176 : pc.blue ? 0 : 165;   /* (the deck's blue: not on the tape, not worn) */
        if (v == 3) {                            /* (more while the signal is weak; the hour's tint goes with its
                                                  * colour: grey) */
            lk->snow = 22 + (int32_t)(fm_clampf(nc_weak, 0.0f, 1.0f) * 110.0f);
            lk->gk = 176 - (int32_t)(fm_clampf(nc_weak, 0.0f, 1.0f) * 150.0f);
        }
    }
    u = up(NC_P_GRIT);                           /* FX */
    if (u > 0.0f) {
        lk->pmask = 0xff << (4 + (int)(u * 1.99f)) & 0xff;   /* 4, then 3 bits (5 is as drawn) */
        lk->blk = u < 0.45f ? 1 : u < 0.8f ? 2 : 3;
    }
    u = up(NC_P_DRIVE);
    lk->sat = 256 + (int32_t)(u * 200.0f);
    lk->con = (int32_t)(u * 90.0f);
    lk->bleed = 256 - (int32_t)(up(NC_P_NARROW) * 215.0f);
    u = up(NC_P_DUST);
    lk->dust = (int32_t)(u * u * 40.0f);
    lk->wob = up(NC_P_WOW) * 7.0f;               /* LFO */
    lk->wob_ph = (float)(now % 2000u) * (1.0f / 2000.0f);
    lk->jit = fm_maxf(up(NC_P_FLUTTER) * 2.5f, fm_clampf(nc_weak, 0.0f, 1.0f) * 2.0f);   /* (a weak signal shakes) */
    lk->jit_ph = (float)(now % 164u) * (1.0f / 164.0f);
    u = up(NC_P_SWELL);
    if (u > 0.0f)
        lk->sway = u * 12.0f * fm_sinf(FM_TWO_PI * (float)(now % 7692u) * (1.0f / 7692.0f));
    if (nc_drag > 0.02f) {                       /* a drag, as the record's */
        if (!pc.dragging) {
            pc.dragging = 1;
            pc.tear_y = 20 + (int32_t)(glrnd() % 180u);   /* (the picture's own chance: not the set's, which
                                                  * picks the channels) */
            pc.tear_h = 16 + (int32_t)(glrnd() % 40u);
            pc.tear_s = glrnd() & 1u ? 1 : -1;
        }
        lk->tear_y = pc.tear_y;
        lk->tear_h = pc.tear_h;
        lk->tear_dx = (int32_t)(nc_drag * (3.0f + up(NC_P_DRAG) * 14.0f) * (1.0f - down(NC_P_DRAG)) + 0.5f) * pc.tear_s;
    } else
        pc.dragging = 0;
    u = up(NC_P_ROOM);                           /* ENV */
    if (u > 0.0f) {
        lk->gd = 6 + (int32_t)(u * 10.0f);
        lk->ga = (int32_t)(u * 90.0f);
    }
    lk->fog = (int32_t)(up(NC_P_FAR) * 150.0f);
    lk->fog_c = 0x4a4262u;
    lk->con += (int32_t)(down(NC_P_FAR) * 40.0f);
    lk->sat = lk->sat * (int32_t)(256.0f - down(NC_P_WIDE) * 256.0f) >> 8;
    lk->sat = lk->sat * (int32_t)(256.0f - fm_clampf(nc_weak, 0.0f, 1.0f) * 190.0f) >> 8;   /* (a weak signal: its
                                                  * colour goes too, for a moment) */
    lk->split = (int32_t)(up(NC_P_WIDE) * 4.0f + 0.5f);
    lk->lift = (int32_t)(up(NC_P_HAZE) * 120.0f);
    lk->lift_c = 0xd8c8ffu;
    {                                            /* the muffle, as the picture takes it: not in one frame (the
                                                  * sound's closes in a moment and opens soon after; the picture
                                                  * dims over a tenth of a second, brightens over a quarter) */
        static float muf;
        static uint32_t mt;
        float dt = fm_clampf((float)(now - mt), 0.0f, 200.0f), m = nc_muf;
        mt = now;
        muf += (m - muf) * dt / (dt + (m > muf ? 100.0f : 250.0f));
        if (muf < 0.002f && m == 0.0f)
            muf = 0.0f;
        lk->keep = (int32_t)(256.0f * (0.3f + 0.7f * fm_clampf(fm_maxf(fm_maxf(nc_fade, pc.card * 0.85f), pc.cm_at || pc.id_at || pc.blue ? 1.0f : 0.0f), 0.0f, 1.0f)) *
                             (1.0f - 0.35f * muf));
        if (muf > 0.05f && lk->bleed > 256 - (int32_t)(muf * 150.0f))
            lk->bleed = 256 - (int32_t)(muf * 150.0f);
    }
    {                                            /* EDIT: the brightness (darker to half, brighter by half), the
                                                  * colour (grey to twice), the top bent sideways (a tape's skew,
                                                  * breathing), the lines (none to deep) */
        float v = ui.pv[PV_PIC], k = v == 0.5f ? 1.0f : v < 0.5f ? 0.45f + 1.1f * v : 0.5f + v;
        if (k != 1.0f)
            lk->keep = (int32_t)((float)lk->keep * k);
        v = ui.pv[PV_PIC + 1];
        if (v != 0.5f)
            lk->sat = (int32_t)((float)lk->sat * 2.0f * v);
        v = ui.pv[PV_PIC + 2];
        if (v > 0.0f)                            /* (breathing, and a little unsteady frame to frame) */
            lk->bend = (int32_t)(v * (28.0f * (0.8f + 0.2f * fm_sinf(FM_TWO_PI * (float)(now % 2700u) * (1.0f / 2700.0f))) +
                                      (float)((now / 40u * 2654435761u) >> 30)) + 0.5f);
        lk->scan = (int32_t)(ui.pv[PV_PIC + 3] * 140.0f + 0.5f);
    }
    lk->band_y = (int32_t)((now * 22u / 1000u) % 300u) - 30;   /* the wear */
    lk->band_h = 10 + (int32_t)(w * 14.0f);
    lk->band_a = w > 0.35f ? (int32_t)((w - 0.35f) * 0.18f * 256.0f) : 0;
    {   /* the hidden state, as the picture takes it: faintly, what is above where it starts; turned, and two seconds
         * after, all of it, plainly. Sink: darker; linger: a trail to the right; far: the mist and a smear; wear:
         * its band stronger, specks, a shake. (Where it starts, not turned: nothing of it, the picture as it was) */
        float f = 0.0f, e[4];                    /* (drawn: the trail and the mist as ENV's own; the darkness, the
                                                  * band and the specks next to nothing) */
        int i;
        if (ui.hid_at) {
            uint32_t k = now - ui.hid_at;
            f = k < 300u ? 1.0f : k < 2300u ? 1.0f - (float)(k - 300u) * (1.0f / 2000.0f) : 0.0f;
        }
        for (i = 0; i < 4; i++) {
            float n = fm_maxf(0.0f, ui.s[i] - 0.4f) * (0.45f / 0.6f);
            e[i] = n + (fm_maxf(ui.s[i], n) - n) * f;
        }
        if (e[0] > 0.0f)
            lk->keep = (int32_t)((float)lk->keep * (1.0f - 0.45f * e[0]));
        if (e[1] > 0.0f && (int32_t)(e[1] * 150.0f) > lk->ga) {
            lk->ga = (int32_t)(e[1] * 150.0f);
            lk->gd = 6 + (int32_t)(e[1] * 16.0f);
        }
        if (e[2] > 0.0f) {
            if ((int32_t)(e[2] * 170.0f) > lk->fog) {
                lk->fog = (int32_t)(e[2] * 170.0f);
                lk->fog_c = 0x4a4262u;
            }
            if (256 - (int32_t)(e[2] * 140.0f) < lk->soft)
                lk->soft = 256 - (int32_t)(e[2] * 140.0f);
        }
        if (e[3] > 0.0f) {
            if ((int32_t)(e[3] * 36.0f) > lk->dust)
                lk->dust = (int32_t)(e[3] * 36.0f);
            if (f > 0.0f && (int32_t)(e[3] * f * 200.0f) > lk->band_a)
                lk->band_a = (int32_t)(e[3] * f * 200.0f);
            if (e[3] * f * 1.6f > lk->jit)       /* (the shake turned only: a fifth more drawing) */
                lk->jit = e[3] * f * 1.6f;
        }
    }
    if (pc.again_at && now - pc.again_at < 500u)
        lk->track_y = 240 - (int32_t)((now - pc.again_at) * 260u / 500u);
    if (v == NC_RERUN && pc.blue_off && now - pc.blue_off < 600u)   /* (the rerun's next record: in, rolling up) */
        lk->track_y = 240 - (int32_t)((now - pc.blue_off) * 260u / 600u);
    if (v == NC_RERUN && now >= ui.ec_until && !pc.blue) {   /* the rerun: a worn tape's picture, whatever the pages ask (its
                                                  * colours come apart, a little unsteady, the wear's band rolling up
                                                  * all the while; faded by its grade. The smear, the colour taken
                                                  * down and snow too were a third of its drawing more, unseen) */
        if (lk->split < 2)
            lk->split = 2;
        if (lk->wob < 1.2f)
            lk->wob = 1.2f;
        if (lk->jit < 0.6f)
            lk->jit = 0.6f;
        if (lk->band_a < 64) {
            lk->band_a = 64;
            lk->band_h = 18;
        }
    }
    kf_look(lk, now);                            /* the keys' marks */
}

/* the pages' names and their settings' (each under its knob), drawn and said */
static const uint8_t PAGE_NAME[NPAGE] = {JP_P_FX, JP_P_LFO, JP_P_ENV, JP_P_SEQ, JP_P_ARP, JP_P_EDIT, JP_P_SEL, JP_GLO};
static const uint8_t PV_LABEL[NPV] = {JP_K_GRIT, JP_K_DRIVE, JP_K_NARROW, JP_K_DUST,
                                      JP_K_WOW, JP_K_FLUTTER, JP_K_SWELL, JP_K_DRAG,
                                      JP_K_ROOM, JP_K_FAR, JP_K_WIDE, JP_K_HAZE,
                                      JP_K_LOOP, JP_K_FORM, JP_K_FRAG, JP_K_SLOW,
                                      JP_K_SPILL, JP_K_SPEED, JP_K_HIGH, JP_K_TAIL,
                                      JP_K_BRIGHT, JP_K_COLOUR, JP_K_SKEW, JP_K_LINES,
                                      JP_K_DEPTH, JP_K_SPEED, JP_K_EAR, JP_K_TAIL};
static const uint8_t GLO_LABEL[4] = {JP_G_AUTO, JP_G_WHIM, JP_G_LIGHT, JP_G_LANG};

static uint32_t draw_ms;
#if defined PLAT_HOST
static look_t lk_seen;                           /* (a test: the last frame's look) */
#endif
#if defined PLAT_HOST && !defined __EMSCRIPTEN__
#include <time.h>
static double dr_ns[NC_NCH * NC_PROGS_MAX + 7 + EC_NKIND];   /* (after the programmes: the commercials' three, the
                                                  * station's name, the test card, the weak signal, the weather;
                                                  * the eye-catch's cards) */
static uint32_t dr_n[NC_NCH * NC_PROGS_MAX + 7 + EC_NKIND];
#endif
static void draw(uint32_t now)
{
    static uint32_t stuck_since, stuck_t0;
    static uint8_t was_stuck;
    int32_t band, roll = now < ui.roll_until ? (int32_t)((ui.roll_until - now) / 3u) : 0;
    pic_t p;
    look_t lk;
    picture_time(now);
    if (nc_stuck && !was_stuck) {                /* a fragment caught: the picture holds too, a moment over and over */
        stuck_since = now;
        stuck_t0 = pc.t;
    }
    was_stuck = nc_stuck;
    p.stuck = nc_stuck;
    p.stuck_ms = nc_stuck ? now - stuck_since : 0u;
    p.t = nc_stuck ? stuck_t0 + p.stuck_ms % 500u : pc.t;
    p.now = now;
    look_make(&lk, now);
#if defined PLAT_HOST
    lk_seen = lk;
#endif
    roll = (roll + kf.roll) % 240;               /* (a key's mark: rolling) */
    p.prog = nc_as(nc_hour(ui.ch, ui.prog)) * 3 + nc_place(ui.ch, ui.prog);   /* (as numbered when a channel had three
                                                  * kinds: a picture's own touches stay where they were) */
    p.hour = nc_as(nc_hour(ui.ch, ui.prog));     /* (the rerun: the picture as written, worn by the glass below) */
    p.lv = pc.lv;
    p.lv_hist = pc.lv_hist;
    p.lv_mid = pc.lv_mid;
    p.lv_sc = pc.lv_sc;
    p.lv_frac = fm_clampf((float)(now - pc.lv_at) * (1.0f / 800.0f), 0.0f, 1.0f);
    p.bells = pc.bells;
    p.rings = pc.rings;
    p.ring_ms = pc.ring_at ? now - pc.ring_at : 100000u;
    p.in_bar = pc.in_bar;
    p.load = nc_load;
    p.jet = nc_jet;
    p.door = nc_door;
    p.roll = nc_roll;
    p.osd_x = 0;                                 /* (the programme's line: where its name ends, while it shows) */
    if (prog_on_screen(now)) {
        int nm = JP_KIND_0 + nc_kind(ui.ch, ui.prog);
        p.osd_x = 15 + JP[nm].w + (nc_hour(ui.ch, ui.prog) == NC_RERUN ? JP[JP_RERUN].w : 0);
        if (set.lang && 15 + gl_w(nm) > p.osd_x)   /* (its English under it, wider) */
            p.osd_x = 15 + gl_w(nm);
    }
    p.osd_y1 = set.lang ? 60 : 49;
    {                                            /* (CH 03's karaoke: the song's bar, how far through it) */
        static uint32_t kb, kb_at, ks, kp, kp_at;   /* (each bar begun, the song's or a loop's again: its line from
                                                  * the left again. A bar is made a quarter second before it is
                                                  * heard: till then, the bar before) */
        uint32_t nb = nc_bars, bl = nc_sbar_ms, at;
        if (nb != kb) {
            kb = nb;
            kp = ks;
            kp_at = kb_at;
            ks = nc_sbar;
            kb_at = now;
        }
        at = now - kb_at >= 250u ? kb_at : kp_at;
        p.kbar = now - kb_at >= 250u ? ks : kp;
        p.kfrac = bl ? fm_clampf((float)(int32_t)(now - at - 250u) / (float)bl, 0.0f, 1.0f) : 0.0f;
    }
    p.s = ui.s;
    for (band = 0; band < 2; band++) {
        int32_t y0 = band * 120;
        band_begin(y0, 120);
        if (!ui.on) {                            /* off: the picture shrinks to a line, a dot, then dark */
            uint32_t k = now - ui.off_at;
            if (ui.off_at && k < 400u) {
                int32_t hw = k < 250u ? 120 - (int32_t)(k * 110u / 250u) : (int32_t)(10u - (k - 250u) * 10u / 150u);
                int32_t hh = k < 120u ? 120 - (int32_t)(k * 119u / 120u) : 1;
                rect(120 - hw, 120 - hh, 2 * hw, 2 * hh, 0xe8f4ffu, 256);
            }
            cv_blit(0, (uint32_t)y0);
            continue;
        }
        if (now < ui.boot_until) {               /* warming up: the snow, the name */
            look_t lk0;
            look_clear(&lk0);
            pic_static(140);
            glass(y0, 120, &lk0);
            jp_shadow(JP_TITLE, 120 - JP[JP_TITLE].w / 2, 112, 0xff9ad5u);
            jp_shadow(JP_SUB, 120 - JP[JP_SUB].w / 2, 136, 0x7ef0ffu);
            cv_blit(0, (uint32_t)y0);
            continue;
        }
        if (nc_static)
            pic_static(256);
        else if (now < ui.bars_until && ui.bars_until - now < 300u)
            pic_bars();
        else {
            cv_oy = -((y0 + roll) % 240);        /* rolling: the picture slides up, black where it has run out */
            static void (*const PIC[])(const pic_t *) = {pic_song, pic_water, pic_disc, pic_haze,
                pic_dialogs, pic_desktop, pic_mall, pic_escalator, pic_elevator, pic_corp, pic_chart, pic_slide, pic_echo_tv,
                pic_echo_ghost, pic_echo_arches, pic_end_sun, pic_end_sea, pic_end_radio,
                                 pic_drive, pic_saver, pic_roof, pic_hold, pic_rev, pic_box, pic_dream, pic_load, pic_fount, pic_desk, pic_wall, pic_seats,
                                 pic_karaoke, pic_waltz, pic_dome,
                                 pic_cctv, pic_pool, pic_isle,
                                 pic_platform, pic_lounge, pic_taxi, pic_perfume, pic_laundry, pic_tape};
            (void)sizeof(char[sizeof PIC / sizeof PIC[0] == NC_NKIND ? 1 : -1]);   /* (all of them) */
            if (now < ui.ec_until)               /* OCT: the eye-catch's card */
                pic_catch(now - ui.ec_at, ui.ec_kind);
            else if (pc.card >= 1.0f)            /* the test card, whole: nothing under it drawn */
                testcard(256, (int)((pc.card_seq + 1u) & 1u));
            else if (pc.blue)                    /* the rerun between records: the deck's blue, the tape blank */
                rect(0, 0, 240, 240, 0x1430c8u, 256);
            else {
                if (pc.cm_at)                    /* the morning's commercial: a cut to it, and back */
                    pic_cm(now - pc.cm_at, pc.cm_kind, pc.cm_seed);
                else if (pc.id_at)               /* the night's station name */
                    pic_ident(now - pc.id_at, pc.id_kind);
                else
                    PIC[nc_kind(ui.ch, ui.prog)](&p);
                if (p.hour == 1 && (pc.cm_at || pc.id_at || !indoors(nc_kind(ui.ch, ui.prog))))   /* the hour's
                                                  * own (not indoors) */
                    stars(p.t);
                else if (p.hour == 2) {
                    rays(p.t);
                    if (!pc.cm_at && !osd_on(now))   /* (the morning's programmes keep a clock in the corner;
                                                  * the commercials don't; the channel's number takes the corner
                                                  * while it shows) */
                        morning_clock(nc_place(ui.ch, ui.prog), now);
                }
                if (pc.card > 0.0f)
                    testcard((int32_t)(pc.card * pc.card * 256.0f), (int)((pc.card_seq + 1u) & 1u));
            }
            cv_oy = -y0;
        }
        glass(y0, 120, &lk);
        if (band == 0 && osd_on(now)) {          /* green: the programme top left, as PRESET is the left knob (its
                                                  * name under it), the channel top right, as ALGO the right */
            uint32_t cn = CH_NUM[ui.ch];
            int32_t x = 226 - JP[JP_CH].w - (JP[JP_N14_0 + (int)(cn / 10u % 10u)].w + 1) -
                        (JP[JP_N14_0 + (int)(cn % 10u)].w + 1);
            jp_num(JP_N14_0, cn, 2, jp(JP_CH, x + 1, 27, 0x000000u, 154), 27, 0x000000u, 154);
            jp_num(JP_N14_0, cn, 2, jp(JP_CH, x, 26, 0x6dff8au, 256), 26, 0x6dff8au, 256);
            if (prog_on_screen(now)) {           /* the programme: its number, its name under it */
                int nm = JP_KIND_0 + nc_kind(ui.ch, ui.prog);
                x = jp(JP_PROG, 15, 27, 0x000000u, 154);
                jp_num(JP_N11_0, (uint32_t)(ui.prog + 1), 2, x, 27, 0x000000u, 154);
                x = jp(JP_PROG, 14, 26, 0x6dff8au, 256);
                jp_num(JP_N11_0, (uint32_t)(ui.prog + 1), 2, x, 26, 0x6dff8au, 256);
                x = jp(nm, 15, 45, 0x000000u, 154);
                if (nc_hour(ui.ch, ui.prog) == NC_RERUN)   /* (the rerun: （再）, as a paper's listings mark
                                                  * one) */
                    jp(JP_RERUN, x, 45, 0x000000u, 154);
                x = jp(nm, 14, 44, 0x6dff8au, 256);
                if (nc_hour(ui.ch, ui.prog) == NC_RERUN)
                    jp(JP_RERUN, x, 44, 0x6dff8au, 256);
                if (set.lang) {                  /* (in English too: under it, smaller, fainter) */
                    gl_over(nm, 14, 55, 0x6dff8au);
                }
            }
            if (now < ui.saved_until) {          /* SAVE: kept (or forgotten), under the name (and its English) */
                int32_t y = set.lang ? 74 : 62;
                int wd = ui.saved_word == 2 ? JP_CLEARED : JP_SAVED;
                x = jp(wd, 15, y + 1, 0x000000u, 154);
                jp(wd, 14, y, 0x6dff8au, 256);
                if (set.lang) {                  /* (its English after it) */
                    gl_over(wd, x + 4, y, 0x6dff8au);
                }
            }
        }
        if (band == 0 && (nc_held == 1 || nc_held == 2 || (ui.rec_shown && now - ui.rec_shown < 800u))) {   /* REC:
                                                  * being caught (and a moment from its letting go, however short
                                                  * what it takes), as a deck shows it recording (top left, white,
                                                  * its dot red, blinking; under the programme's name while that
                                                  * shows) */
            static const uint8_t DOT[11] = {2, 4, 4, 5, 5, 5, 5, 5, 4, 4, 2};   /* (a disc: half widths, row by row) */
            int kd = nc_kind(ui.ch, ui.prog);
            int32_t ry = prog_on_screen(now) ? (now < ui.saved_until ? 80 : 62) + (set.lang ? 12 : 0) :
                         kd == 31 ? 62 : kd == 33 ? 46 : 26, x, k;   /* (the waltz's sign, the cameras' CAM1: under
                                                  * them) */
            if (now % 1000u < 650u || now - ui.rec_shown < 800u)
                for (k = 0; k < 11; k++) {
                    hspan(20 - DOT[k], 20 + DOT[k] + 1, ry - 14 + k, 0x000000u, 154);
                    hspan(19 - DOT[k], 19 + DOT[k], ry - 15 + k, 0xff3030u, 256);
                }
            x = 30;
            jp(JP_REC, x + 1, ry + 1, 0x000000u, 154);
            jp(JP_REC, x, ry, 0xffffffu, 256);
        }
        if (band == 1 && vcr_on(now)) {          /* the rerun: the tape deck's own, as the song starts (white, not
                                                  * the station's green) */
            int32_t y;
            for (y = 0; y < 13; y++) {           /* ▶ */
                int32_t w = (y < 7 ? y : 12 - y) * 11 / 6 + 1;
                hspan(15, 15 + w, 211 + y, 0x000000u, 154);
                hspan(14, 14 + w, 210 + y, 0xffffffu, 256);
            }
            jp(JP_PLAY, 31, 223, 0x000000u, 154);
            jp(JP_PLAY, 30, 222, 0xffffffu, 256);
        }
        if (band == 1 && now < ui.bar_until) {   /* MASTER: 音量 and its bar (above a page, if one is open) */
            int32_t i, n = (int32_t)(ui.bar_v * 16.0f + 0.5f), y = ui.page >= 0 ? (set.lang ? 150 : 158) : 216,
                    x = 14 + JP[JP_VOL].w + 8;
            jp(JP_VOL, 15, y + 1, 0x000000u, 154);
            jp(JP_VOL, 14, y, 0x6dff8au, 256);
            if (set.lang) {                      /* (its English under it) */
                gl_over(JP_VOL, 14, y + 11, 0x6dff8au);
            }
            for (i = 0; i < 16; i++) {
                rect(x + i * 10 + 1, y - 10 + 1, 7, 10, 0x000000u, i < n ? 120 : 0);
                rect(x + i * 10, y - 10, 7, 10, 0x6dff8au, i < n ? 256 : 46);
            }
        }
        if (ui.page >= 0) {                      /* a page along the bottom: its name, where it is among them, and
                                                  * its settings, each under its knob (K1..K4) */
            const uint8_t *NAME = PAGE_NAME;
            int32_t p;
            rect(0, 168, 240, 72, 0x080410u, 225);
            hspan(0, 240, 168, 0xb9a4ffu, 120);
            jp_shadow(NAME[ui.page], 8, 186, 0xb9a4ffu);
            if (set.lang)                        /* (its English after it) */
                gl(NAME[ui.page], 8 + JP[NAME[ui.page]].w + 6, 186, 0x8f86a8u, 256);
            for (p = 0; p < NPAGE; p++)          /* the pages, a bar each (this one bright and tall) */
                if (p == ui.page)
                    rect(193 + p * 6, 186, 3, 7, 0xffffffu, 256);
                else
                    rect(193 + p * 6, 189, 3, 4, 0x5a4f7fu, 256);
        }
        if (ui.page >= 0 && ui.page < PG_GLO) {  /* FX .. SEL: a bar each, a mark where it starts */
            const uint8_t *LABEL = PV_LABEL;
            int32_t col;
            for (col = 0; col < 4; col++) {
                int id = ui.page * 4 + col;
                int32_t cx = 30 + col * 60, w = (int32_t)(ui.pv[id] * 44.0f + 0.5f);
                uint32_t vc = col == ui.page_row ? 0xffffffu : 0xb9a4ffu;
                if (col)
                    rect(col * 60, 196, 1, 36, 0x3a2f4fu, 256);
                jp_mid(LABEL[id], cx, set.lang ? 205 : 210, 0xd9d2eau, 256);
                if (set.lang)                    /* (its English under it) */
                    gl_mid(LABEL[id], cx, 217, 0x8f86a8u, 256);
                rect(cx - 22, 226, 44, 4, 0x3a2f4fu, 256);
                rect(cx - 22, 226, w, 4, vc, 256);
                rect(cx - 22 + (int32_t)(pv_def(id) * 44.0f + 0.5f), 223, 1, 10, 0x8f86a8u, 256);
            }
        }
        if (ui.page == PG_GLO) {                 /* GLO: the set's settings; the load above them */
            const uint8_t *LABEL = GLO_LABEL;
            const uint8_t val[3] = {set.autozap, set.tweak, set.lights}, def[3] = {4, 4, 4};
            int32_t col;
            {
                char t[40];
                uint32_t v[4], i, n = 0;
                v[0] = st_n ? st_sum / st_n / 10u : 0u;   /* the audio's mean and peak (%), underruns, the drawing (ms) */
                v[1] = st_peak / 10u;
                v[2] = plat_xruns();
                v[3] = draw_ms;
                for (i = 0; i < 4u; i++) {
                    num_text(t + n, v[i] > 999u ? 999u : v[i], 3);
                    n += 3;
                    t[n++] = i < 3u ? ' ' : 0;
                }
                jp(JP_G_LOAD, 120, 184, 0x8f86a8u, 256);
                if (set.lang)                    /* (its English before it) */
                    gl(JP_G_LOAD, 116 - gl_w(JP_G_LOAD), 184, 0x6a6284u, 256);
                cv_text(142, 174, &FONT_T, t, RGB(143, 134, 168));
            }
            for (col = 0; col < 3; col++) {
                int32_t cx = 30 + col * 60;
                uint32_t vc = col == ui.page_row ? 0xffffffu : 0xb9a4ffu;
                if (col)
                    rect(col * 60, 196, 1, 36, 0x3a2f4fu, 256);
                jp_mid(LABEL[col], cx, set.lang ? 205 : 210, 0xd9d2eau, 256);   /* its name; none, or a notch bar
                                                  * rising, 1 .. 8 (a mark under where it starts) */
                if (set.lang)
                    gl_mid(LABEL[col], cx, 217, 0x8f86a8u, 256);
                if (!val[col]) {
                    jp_mid(JP_G_OFF, cx, set.lang ? 228 : 230, vc, 256);
                    if (set.lang)
                        gl_mid(JP_G_OFF, cx, 237, 0x8f86a8u, 256);
                } else {
                    int32_t i;
                    for (i = 0; i < GLO_MAX; i++)
                        rect(cx - 19 + i * 5, 227 - i, 4, 3 + i, i < val[col] ? vc : 0x3a2f4fu, 256);
                    if (def[col])
                        rect(cx - 19 + (def[col] - 1) * 5 + 1, 232, 2, 2, 0x8f86a8u, 256);
                }
            }
            {                                    /* K4: English under the words, しない or する (as the other
                                                  * columns, its English only when the English is on) */
                uint32_t vc = ui.page_row == 3 ? 0xffffffu : 0xb9a4ffu;
                int wd = set.lang ? JP_G_ON : JP_G_OFF;
                rect(180, 196, 1, 36, 0x3a2f4fu, 256);
                jp_mid(GLO_LABEL[3], 210, set.lang ? 205 : 210, 0xd9d2eau, 256);
                jp_mid(wd, 210, set.lang ? 228 : 230, vc, 256);
                if (set.lang) {
                    gl_mid(GLO_LABEL[3], 210, 217, 0x8f86a8u, 256);
                    gl_mid(wd, 210, 237, 0x8f86a8u, 256);
                }
            }
        }
        if (band == 0 && ui.msg_until && now < ui.msg_until)
            cv_text(10, 80, &FONT_XS, ui.msg[0], RGB(255, 255, 255));
        cv_blit(0, (uint32_t)y0);
    }
}

/* the keys' lights: now and then one comes on, mostly faint, and goes; a little more often as the sound is louder.
 * Each channel its own way (LCH), GLO's K3 how much (how often, how many at once, how bright). While a fragment is
 * caught they hold as they are (their clock stopped). Their own chances: the set's others' untouched */
enum { LK_FLICK, LK_BLINK, LK_SWELL, LK_ECHO, LK_PULSE };
static const struct {
    float rate;                                  /* how often, against CH 03's */
    uint16_t len0, len1;                         /* how long, ms: len0 + up to len1 */
    uint8_t kind;                                /* on, then off; a blink; up and down slowly; again fainter, a
                                                  * moment after; on and off evenly a while */
    int8_t bright;                               /* brighter (+) or fainter (-) than the setting's own */
    uint8_t many;                                /* how many at once, in quarters of the setting's */
} LCH[NC_NCH] = {
    {1.0f, 300, 2500, LK_FLICK, 0, 4},           /* CH 03 */
    {2.5f, 50, 170, LK_BLINK, 1, 4},             /* CH 06: a computer's lamp */
    {0.6f, 1500, 3000, LK_SWELL, 0, 4},          /* CH 09 */
    {0.35f, 3000, 5000, LK_PULSE, 0, 2},         /* CH 12: a call held */
    {0.8f, 400, 1200, LK_ECHO, 1, 4},            /* CH 02: its echo */
    {0.3f, 2500, 4500, LK_SWELL, -1, 2},         /* CH 62 */
    {0.7f, 3000, 7000, LK_FLICK, 0, 4},          /* CH 24: a window lit, a long while, then not */
};
static struct {
    uint32_t t0[NKEYS], len[NKEYS];              /* (on the lights' clock) */
    uint8_t peak[NKEYS], kind[NKEYS], echo[NKEYS];   /* peak: 0 off, 1 faint, 2 half, 3 lit */
    uint32_t clock, last, rng;
    uint32_t shown_b, shown_k, shown_d, shown_m;
} lt = {{0}, {0}, {0}, {0}, {0}, 0, 0, 0x2468aceu, 0, 0, 0, 0};
#ifdef PLAT_HOST
static int lt_max;
#endif
static uint32_t lt_rnd(void)
{
    lt.rng = lt.rng * 1664525u + 1013904223u;
    return lt.rng >> 8;
}
static int lt_level(uint32_t i)                  /* a key's light now: 0 .. 3 */
{
    uint32_t u = lt.clock - lt.t0[i];
    if (!lt.peak[i] || (int32_t)(lt.clock - lt.t0[i]) < 0)
        return 0;
    if (lt.kind[i] == LK_SWELL) {                /* (up, then down) */
        float q = (float)u / (float)lt.len[i], tri = 1.0f - fm_fabsf(2.0f * q - 1.0f);
        return (int)(tri * (float)lt.peak[i] + 0.5f);
    }
    if (lt.kind[i] == LK_PULSE)
        return u % 1200u < 600u ? lt.peak[i] : 0;
    return lt.peak[i];
}
static void lights(uint32_t now)
{
    static const float RATE[GLO_MAX + 1] = {0, .25f, .45f, .7f, 1, 1.4f, 2, 2.8f, 4};
    static const uint8_t MAXN[GLO_MAX + 1] = {0, 1, 2, 3, 4, 5, 6, 8, 10};
    uint32_t i, lit = 0, dim = 0, mid = 0, b = (ui.on ? LED_PLAY_GREEN : 0u) | (ui.page >= 0 ? 1u << PAGE_BTN[ui.page] : 0u) |
                                               (now < ui.saved_until ? 1u << B_SAVE : 0u) | (nc_held ? 1u << B_REC : 0u);
    int n = 0, lv = set.lights > GLO_MAX ? 0 : set.lights, c = ui.ch < 0 || ui.ch >= NC_NCH ? 0 : ui.ch;
    uint32_t dt = now - lt.last;
    lt.last = now;
    if (!nc_stuck) {
        lt.clock += dt > 200u ? 200u : dt;
        for (i = 0; i < NKEYS; i++)
            if (lt.peak[i]) {
                if ((int32_t)(lt.clock - (lt.t0[i] + lt.len[i])) >= 0) {
                    if (lt.echo[i] && lt.peak[i] > 1u) {   /* (its echo: fainter, a moment after) */
                        lt.echo[i] = 0;
                        lt.peak[i]--;
                        lt.t0[i] = lt.clock + 150u + lt_rnd() % 450u;
                        n++;
                    } else
                        lt.peak[i] = 0;
                } else
                    n++;
            }
        if (ui.on && lv && n < (MAXN[lv] * LCH[c].many + 3) / 4 && (float)(lt_rnd() & 0xffffu) * (1.0f / 65536.0f) <
                                               (0.015f + nc_level * 0.06f) * LCH[c].rate * RATE[lv]) {
            uint32_t k = lt_rnd() % NKEYS;
            int bl = lv + LCH[c].bright;         /* how bright: faint mostly, less so the more */
            float r = (float)(lt_rnd() & 0xffffu) * (1.0f / 65536.0f);
            float f1 = 0.55f - 0.08f * (float)(bl - 4), f2 = 0.9f - 0.06f * (float)(bl - 4);
            if (!lt.peak[k]) {
                uint32_t pk = r < f1 ? 1u : r < f2 ? 2u : 3u, cap = bl <= 2 ? 1u : bl == 3 ? 2u : 3u;
                lt.peak[k] = (uint8_t)(pk < cap ? pk : cap);
                lt.kind[k] = LCH[c].kind;
                lt.echo[k] = LCH[c].kind == LK_ECHO;
                lt.t0[k] = lt.clock;
                lt.len[k] = LCH[c].len0 + lt_rnd() % (uint32_t)LCH[c].len1;
            }
        }
    }
    if (ui.on && lv)
        for (i = 0; i < NKEYS; i++) {
            int l = lt_level(i);
            if (l == 3)
                lit |= 1u << i;
            else if (l == 2)
                mid |= 1u << i;
            else if (l == 1)
                dim |= 1u << i;
        }
    else
        for (i = 0; i < NKEYS; i++)
            lt.peak[i] = 0;
#ifdef PLAT_HOST
    if (__builtin_popcount(lit | mid | dim) > lt_max)   /* (a test: the most lit at once since "mark") */
        lt_max = __builtin_popcount(lit | mid | dim);
#endif
    if (ui.on)                                   /* a key whose mark is on the picture: lit while held, then softer as
                                                  * the mark fades (whatever 明かり is: the hand's, not the set's) */
        for (i = 0; i < KF_N; i++)
            if (kf.kind[i]) {
                uint32_t m = 1u << kf.key[i];
                lit &= ~m;
                mid &= ~m;
                dim &= ~m;
                if (!kf.rel[i])
                    lit |= m;
                else if (kf.e[i] > 0.3f)
                    mid |= m;
                else
                    dim |= m;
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
    zap_next(plat_ms());
    if (!ui.frame) {                             /* the first screen since power-on: the set warms up */
        ui.boot_until = plat_ms() + 3000u;
#if defined PLAT_HOST && !defined __EMSCRIPTEN__
        if (!getenv("NC_BOOT"))                  /* (the host's tests start at the channel) */
            ui.boot_until = 0;
#endif
        if (!ui.boot_until) {
            nc_snow(0);
            ui.osd_until = plat_ms() + OSD_MS;
        }
    }
}

/* on a whim (GLO, K2): the pages' settings moved by themselves, one to three at a time, each over half a minute or so
 * (eased: no step to hear or see), to somewhere near where it starts (nearer the less the whim), or back there; one set far by a hand is left as
 * it is. Not while a page is open (what moves stops where it is), nor soon after a hand; nothing drawn of the set's
 * chance while it is off */
#define TW_N 3
#define TW_NPV (NC_NPARAM + 4)                   /* (the settings it moves: not SEL's) */
static struct {
    int id[TW_N];                                /* the setting moving (-1: none) */
    float from[TW_N], to[TW_N];
    uint32_t t0[TW_N], len[TW_N];
    uint32_t next, last;                         /* the next to begin (0: not planned); the last step */
    uint32_t begun;                              /* (since boot) */
    float jump;                                  /* (the most a setting has moved in one step) */
} tw = {{-1, -1, -1}, {0}, {0}, {0}, {0}, 0, 0, 0, 0.0f};
static void pv_set(int id, float v)
{
    float j = fm_fabsf(v - ui.pv[id]);
    if (j > tw.jump)
        tw.jump = j;
    ui.pv[id] = v;
    if (id < NC_NPARAM)
        nc_param(id, kf_out(id));
}
static void tweak(uint32_t now)
{
    static const float GAP[GLO_MAX + 1] = {0, 360, 240, 150, 90, 55, 35, 22, 14};   /* seconds between, about (2, 4,
                                                  * 6: the four steps' rarely, now and then, often) */
    static const float FAR[GLO_MAX + 1] = {0, .45f, .6f, .8f, 1, 1.15f, 1.3f, 1.5f, 1.7f};   /* how far (x SPAN) */
    static const uint8_t AT_ONCE[GLO_MAX + 1] = {0, 1, 1, 2, 2, 2, 2, 3, 3};
    static const float SPAN[TW_NPV] = {.3f, .25f, .3f, .3f, .3f, .3f, .3f, .3f, .3f, .25f, .3f, .3f, .3f, .2f, .3f, .12f,
                                    .5f, .3f, .25f, .3f, .12f, .25f, .35f, .2f};   /* how far from where it starts
                                                  * (the slowness least: the engine takes it a bar at a time; 筋書き
                                                  * a little: the songs that keep a form keep it mostly) */
    int i;
    if (!set.tweak || set.tweak > GLO_MAX || !ui.on || ui.boot_until || ui.page >= 0) {   /* (what moves stops where
                                                  * it is) */
        for (i = 0; i < TW_N; i++)
            tw.id[i] = -1;
        tw.next = 0;
        return;
    }
    if (now - tw.last < 100u)
        return;
    tw.last = now;
    for (i = 0; i < TW_N; i++)
        if (tw.id[i] >= 0) {
            float u = fm_clampf((float)(now - tw.t0[i]) / (float)tw.len[i], 0.0f, 1.0f);
            pv_set(tw.id[i], tw.from[i] + (tw.to[i] - tw.from[i]) * u * u * (3.0f - 2.0f * u));
            if (u >= 1.0f)
                tw.id[i] = -1;
        }
    if (!tw.next)
        tw.next = now + (uint32_t)(GAP[set.tweak] * (0.3f + 0.4f * ufrand()) * 1000.0f);   /* (the first sooner) */
    if ((int32_t)(now - tw.next) < 0 || now - ui.touched < 20000u)
        return;
    for (i = 0; i < AT_ONCE[set.tweak] && tw.id[i] >= 0; i++)
        ;
    if (i < AT_ONCE[set.tweak]) {
        int id = (int)(urnd() % (uint32_t)TW_NPV), k;
        float d, lo, hi, span;
        for (k = 0; k < TW_N; k++)               /* (one moving already: another) */
            if (tw.id[k] == id)
                id = (id + 1 + (int)(urnd() % (uint32_t)(TW_NPV - 1))) % TW_NPV;
        d = pv_def(id);
        span = SPAN[id] * FAR[set.tweak];
        lo = fm_maxf(0.0f, d - span);
        hi = fm_minf(1.0f, d + span);
        if (ui.pv[id] >= lo - 0.001f && ui.pv[id] <= hi + 0.001f) {   /* (set far by a hand: left so) */
            float off = (0.4f + 0.6f * ufrand()) * span, to;
            if (fm_fabsf(ui.pv[id] - d) > 0.02f && ufrand() < 0.5f)
                to = d;                          /* away: half the time back where it starts */
            else {                               /* else somewhere else near it, one side or the other */
                if (urnd() & 1u)
                    off = -off;
                to = d + off;
                if (to < 0.0f || to > 1.0f)
                    to = d - off;
            }
            tw.id[i] = id;
            tw.from[i] = ui.pv[id];
            tw.to[i] = fm_clampf(to, lo, hi);
            tw.t0[i] = now;
            tw.len[i] = 20000u + urnd() % 25000u;
            if (id == NC_P_SLOW)                 /* (and slowest: a step a bar under a tenth of a semitone) */
                tw.len[i] *= 2u;
            tw.begun++;
        }
    }
    tw.next = now + (uint32_t)(GAP[set.tweak] * (0.6f + 0.8f * ufrand()) * 1000.0f);
}

/* ---------------------------------------------------------------- reader --- */
/* a screen reader on the computer (fm1-reader, over USB; announce.c): the screen's words as they come, in their
 * English (GL_TEXT; the reader takes 7-bit text). The channel and the programme as they show; a page as it opens, a
 * setting as it is turned; MASTER's volume; SAVE's word; REC's mark; the set switched off and on. A reader just come
 * (or asking): all of it. Nothing is sent while none listens */
static const char *const PAGE_TAG[NPAGE] = {"FX", "LFO", "ENV", "SEQ", "ARP", "EDIT", "SEL", "GLO"};
static void sp_cat(char *d, const char *s)
{
    uint32_t n = 0;
    while (d[n])
        n++;
    while (*s && n < ANN_MAX)
        d[n++] = *s++;
    d[n] = 0;
}

static void sp_num(char *d, uint32_t v)
{
    char b[12];
    int i = 11;
    b[i] = 0;
    do {
        b[--i] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v && i);
    sp_cat(d, b + i);
}

static const char *sp_en(int line) { return JP_GL[line] ? GL_TEXT[JP_GL[line] - 1u] : ""; }

static void sp_prog(char *t)                     /* "CH 3, programme 2: the turning disc" */
{
    sp_cat(t, "CH ");
    sp_num(t, CH_NUM[ui.ch]);
    sp_cat(t, ", programme ");
    sp_num(t, (uint32_t)(ui.prog + 1));
    sp_cat(t, ": ");
    sp_cat(t, sp_en(JP_KIND_0 + nc_kind(ui.ch, ui.prog)));
    if (nc_hour(ui.ch, ui.prog) == NC_RERUN)
        sp_cat(t, " (rerun)");
}

static int sp_value(int col)                     /* the open page's column: a setting in percent; GLO's 0 .. 8, its
                                                  * English 0 or 1 */
{
    if (ui.page == PG_GLO)
        return col == 0 ? set.autozap : col == 1 ? set.tweak : col == 2 ? set.lights : set.lang;
    return (int)(ui.pv[ui.page * 4 + col] * 100.0f + 0.5f);
}

static void sp_col(char *t, int col)             /* "grit 50"; GLO's "by itself 4 of 8", "whim never", "english on" */
{
    int v = sp_value(col);
    sp_cat(t, sp_en(ui.page == PG_GLO ? GLO_LABEL[col] : PV_LABEL[ui.page * 4 + col]));
    sp_cat(t, " ");
    if (ui.page != PG_GLO)
        sp_num(t, (uint32_t)v);
    else if (col == 3 || !v)
        sp_cat(t, sp_en(v ? JP_G_ON : JP_G_OFF));
    else {
        sp_num(t, (uint32_t)v);
        sp_cat(t, " of ");
        sp_num(t, GLO_MAX);
    }
}

static void sp_page(char *t)                     /* "FX texture: grit 50, heat 20, narrow 0, dust 40" */
{
    int col;
    sp_cat(t, PAGE_TAG[ui.page]);
    if (JP_GL[PAGE_NAME[ui.page]]) {
        sp_cat(t, " ");
        sp_cat(t, sp_en(PAGE_NAME[ui.page]));
    }
    sp_cat(t, ": ");
    for (col = 0; col < 4; col++) {
        if (col)
            sp_cat(t, ", ");
        sp_col(t, col);
    }
}

static void speak(uint32_t now)
{
    static int prog_seen = -1, page_seen = -1, vol_seen = -1, val_seen[4], mark_seen, on_seen = -1;
    static uint32_t saved_seen;
    char t[ANN_MAX + 1];
    uint32_t fl = ANN_NOW;                       /* (the first said cuts off what was being said; the rest follow) */
    int ps = prog_on_screen(now) ? ui.ch * 64 + ui.prog : -1, vs = now < ui.bar_until ? (int)(ui.bar_v * 100.0f + 0.5f) : -1,
        mk = nc_held == 1 || nc_held == 2 || (ui.rec_shown && now - ui.rec_shown < 800u), col;
    if (ann_on() && ann_where()) {               /* all of it */
        t[0] = 0;
        sp_cat(t, ui.on ? "NULL CHANNEL. " : "NULL CHANNEL, off. ");
        sp_prog(t);
        if (ui.page >= 0) {
            sp_cat(t, ". ");
            sp_page(t);
        }
        if (vs >= 0) {
            sp_cat(t, ". ");
            sp_cat(t, sp_en(JP_VOL));
            sp_cat(t, " ");
            sp_num(t, (uint32_t)vs);
        }
        ann_say(t, 0, ANN_NOW);
    } else if (ann_on()) {                       /* what changed */
        if (ui.on != on_seen && on_seen >= 0) {
            ann_say(ui.on ? "on" : "off", 0, fl);
            fl = 0;
        }
        if (ps >= 0 && ps != prog_seen) {
            t[0] = 0;
            sp_prog(t);
            ann_say(t, 0, fl);
            fl = 0;
        }
        if (ui.page >= 0 && ui.page != page_seen) {
            t[0] = 0;
            sp_page(t);
            ann_say(t, 0, fl);
            fl = 0;
        } else if (ui.page >= 0)
            for (col = 0; col < 4; col++)
                if (sp_value(col) != val_seen[col]) {   /* (turned: said once it settles) */
                    t[0] = 0;
                    sp_col(t, col);
                    ann_later(t, ANN_NOW, 300u, now);
                }
        if (vs >= 0 && vs != vol_seen) {
            t[0] = 0;
            sp_cat(t, sp_en(JP_VOL));
            sp_cat(t, " ");
            sp_num(t, (uint32_t)vs);
            ann_later(t, ANN_NOW, 300u, now);
        }
        if (ui.saved_until != saved_seen && now < ui.saved_until) {
            ann_say(sp_en(ui.saved_word == 2 ? JP_CLEARED : JP_SAVED), 0, fl);
            fl = 0;
        }
        if (mk && !mark_seen)
            ann_say("REC", 0, fl);
    }
    on_seen = ui.on;
    prog_seen = ps;
    page_seen = ui.page;
    for (col = 0; ui.page >= 0 && col < 4; col++)
        val_seen[col] = sp_value(col);
    vol_seen = vs;
    saved_seen = ui.saved_until;
    mark_seen = mk;
    ann_tick(now);
}

void app_frame(void)
{
    uint32_t now = plat_ms();
    input(now);
    if (ui.boot_until && now >= ui.boot_until) {   /* warmed up: the channel */
        ui.boot_until = 0;
        nc_snow(0);
        ui.osd_until = now + OSD_MS;
    }
    if (ui.page >= 0 && (int32_t)(now - ui.page_until) >= 0)
        page_close(now);
    tweak(now);
    {
        static uint32_t records;
        static uint8_t first;
        if (records != nc_records || (first && !nc_first)) {   /* the programme's next record, or its first after
                                                  * what came before it: its channel and number, a moment */
            records = nc_records;
            if (ui.on && !ui.boot_until)
                ui.osd_until = now + OSD_MS;
        }
        first = nc_first;
    }
    {
        static uint8_t ready = 1;
        int r = pic_ready(now);
        if (r && !ready && ui.on && !ui.boot_until && ui.osd_until)   /* a channel's picture begun (after the
                                                  * static and the bars): its channel and programme from here (not
                                                  * if HOME took them away meanwhile) */
            ui.osd_until = now + OSD_MS;
        ready = (uint8_t)r;
    }
    if (!set.autozap)
        ui.next_zap = now + 60000u;
    if ((ui.page >= 0 || nc_held == 1 || nc_held == 2) && (int32_t)(ui.next_zap - now) < 5000)   /* (not while a
                                                  * page is open, nor while REC catches; a section kept does not hold
                                                  * it: a change by itself forgets it, as one by hand) */
        ui.next_zap = now + 5000u;
    {
        static uint8_t held;
        if (held != nc_held && (nc_held == 0 || nc_held == 3))   /* REC's catch done, or what it kept forgotten:
                                                  * counted again from here (a hand was just here) */
            zap_next(now);
        held = nc_held;
    }
    if (ui.zap_wait && !nc_asked() && !nc_first && !nc_static && now >= ui.ec_until) {   /* a change's song begun
                                                  * (after the static, the eye-catch, what came first): the next
                                                  * change by itself counted from here, by hand or not */
        ui.zap_wait = 0;
        zap_next(now);
    }
    if (ui.on && !ui.boot_until && !ui.zap_wait && (int32_t)(now - ui.next_zap) >= 0 &&   /* left alone, it changes
                                                  * by itself, */
        (!nc_busy || (int32_t)(now - ui.next_zap) >= 120000)) {   /* between things (a loop's end; two minutes at most) */
        int ch, pr;
        pick(ufrand() < 0.6f, &ch, &pr);
        tune(ch, pr, now);
    }
#ifdef PLAT_HOST
    shown_watch();
#endif
    kf_update(now, ui.keys);                     /* the keys' marks: how strong; the sound's nudges */
    if (now - ui.last_draw >= 40u) {
#if defined PLAT_HOST && !defined __EMSCRIPTEN__
        struct timespec t0, t1;
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t0);
#endif
        ui.last_draw = now;
        ui.frame++;
        draw(now);
        draw_ms = plat_ms() - now;
#if defined PLAT_HOST && !defined __EMSCRIPTEN__
        clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t1);   /* (the drawing's time on the host, by programme: drawstats) */
        if (ui.on && !ui.boot_until && !nc_static) {
            const int X0 = NC_NCH * NC_PROGS_MAX;
            int k = now < ui.ec_until ? X0 + 7 + ui.ec_kind : pc.cm_at ? X0 + (pc.cm_kind == 3 ? 6 : pc.cm_kind) :
                    pc.id_at ? X0 + 3 : pc.card > 0.0f ? X0 + 4 : nc_weak > 0.01f ? X0 + 5 : ui.ch * NC_PROGS_MAX + ui.prog;
            dr_ns[k] += (double)(t1.tv_sec - t0.tv_sec) * 1e9 + (double)(t1.tv_nsec - t0.tv_nsec);
            dr_n[k]++;
        }
#endif
        lights(now);
    }
    speak(now);
}

/* ------------------------------------------------------------------ host --- */
#ifdef PLAT_HOST
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static uint32_t lingers0, loops0, notes0, passes0;
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "ch"))
        *got = ui.ch;
    else if (!strcmp(what, "prog"))
        *got = ui.prog;
    else if (!strcmp(what, "notes"))
        *got = (int)nc_notes;
    else if (!strcmp(what, "notes_new"))         /* notes struck, since the last "mark" */
        *got = (int)(nc_notes - notes0);
    else if (!strcmp(what, "lingers"))
        *got = (int)nc_lingers;
    else if (!strcmp(what, "lingers_new"))       /* since the last "mark" */
        *got = (int)(nc_lingers - lingers0);
    else if (!strcmp(what, "caught_new"))        /* fragments and loops, since the last "mark" */
        *got = (int)(nc_lingers - lingers0 + nc_loops - loops0);
    else if (!strcmp(what, "loops_new"))
        *got = (int)(nc_loops - loops0);
    else if (!strcmp(what, "stuck"))
        *got = nc_stuck;
    else if (!strcmp(what, "static"))
        *got = nc_static;
    else if (!strcmp(what, "steals"))
        *got = (int)nc_steals;
    else if (!strcmp(what, "loops"))
        *got = nc_loops;
    else if (!strcmp(what, "lights"))
        *got = set.lights;
    else if (!strcmp(what, "keys_lit"))          /* the keys lit now (any brightness) */
        *got = __builtin_popcount(lt.shown_k | lt.shown_d | lt.shown_m);
    else if (!strcmp(what, "keys_lit_max"))      /* the most lit at once since "mark" */
        *got = lt_max;
    else if (!strcmp(what, "autozap"))
        *got = set.autozap;
    else if (!strcmp(what, "lang"))              /* GLO's K4: English under the words (1) */
        *got = set.lang;
    else if (!strcmp(what, "kind_gap_min"))      /* the fewest others shown between two of a kind (-1: none again) */
        *got = sh_gap_min;
    else if (!strcmp(what, "kinds_shown"))       /* programmes shown, since boot */
        *got = (int)sh_n;
    else if (!strcmp(what, "tweak"))
        *got = set.tweak;
    else if (!strcmp(what, "form"))              /* SEQ's 筋書き, in eighths (4 where it starts) */
        *got = (int)(ui.pv[NC_P_FORM] * 8.0f + 0.5f);
    else if (!strcmp(what, "tw_begun"))          /* settings begun moving on a whim, since boot */
        *got = (int)tw.begun;
    else if (!strcmp(what, "tw_moving"))
        *got = (tw.id[0] >= 0) + (tw.id[1] >= 0);
    else if (!strcmp(what, "tw_jump"))           /* the most one moved in a step, per mille */
        *got = (int)(tw.jump * 1000.0f + 0.5f);
    else if (!strcmp(what, "glo"))
        *got = ui.page == PG_GLO;
    else if (!strcmp(what, "kf_on")) {           /* the keys' marks on the screen now */
        int i;
        *got = 0;
        for (i = 0; i < KF_N; i++)
            *got += kf.kind[i] != 0;
    } else if (!strcmp(what, "kf_nudge")) {      /* the sound's nudges now, all told, per mille */
        int i;
        float t = 0.0f;
        for (i = 0; i < NC_NPARAM; i++)
            t += fm_fabsf(kf.off[i]);
        *got = (int)(t * 1000.0f + 0.5f);
    }
    else if (!strcmp(what, "level_pm"))          /* (the output's level lately, per mille) */
        *got = (int)(nc_level * 1000.0f);
    else if (!strcmp(what, "cms"))               /* (the morning's commercials, since boot) */
        *got = (int)nc_cms;
    else if (!strcmp(what, "cm"))                /* (one on now) */
        *got = nc_cm;
    else if (!strcmp(what, "fc"))                /* (the day's weather on now) */
        *got = nc_fc;
    else if (!strcmp(what, "ids"))               /* (the night's station names, since boot) */
        *got = (int)nc_ids;
    else if (!strcmp(what, "id"))                /* (one on now) */
        *got = nc_id;
    else if (!strcmp(what, "rings"))             /* (the bells' rings the picture has heard) */
        *got = (int)pc.rings;
    else if (!strcmp(what, "card"))              /* (the test card shown now, 0..100) */
        *got = (int)(pc.card * 100.0f);
    else if (!strcmp(what, "weaks"))             /* the broadcast's end's weak moments, since boot */
        *got = (int)nc_weaks;
    else if (!strcmp(what, "rs_plays"))          /* loops of the set's own played with REC's section, since boot */
        *got = (int)nc_rs_plays;
    else if (!strcmp(what, "offbeats"))          /* fragments planned off the beat, since boot */
        *got = (int)nc_offbeats;
    else if (!strcmp(what, "chorus"))            /* the chords' chorus now, per mille (LFO's うねり) */
        *got = nc_chorus;
    else if (!strcmp(what, "fm_on"))             /* this record's loops follow a form (筋書き) */
        *got = nc_fm_on;
    else if (!strcmp(what, "busy"))              /* a loop, a fragment or the like playing now */
        *got = nc_busy;
    else if (!strcmp(what, "rs_ms"))             /* REC's section kept: its length (ms) */
        *got = (int)nc_rs_ms;
    else if (!strcmp(what, "passes"))            /* passes played again (loops', chops'), since boot */
        *got = (int)nc_pass_again;
    else if (!strcmp(what, "passes_new"))        /* since the last "mark" */
        *got = (int)(nc_pass_again - passes0);
    else if (!strcmp(what, "pic_backs"))         /* the picture gone back with a loop, since boot */
        *got = (int)pc.backs;
    else if (!strcmp(what, "look_ga"))           /* the last frame's look: the trail (of 256) */
        *got = lk_seen.ga;
    else if (!strcmp(what, "look_fog"))          /* the mist (of 256) */
        *got = lk_seen.fog;
    else if (!strcmp(what, "look_keep"))         /* the level (of 256) */
        *got = lk_seen.keep;
    else if (!strcmp(what, "look_dust"))         /* the specks' chance (of 256) */
        *got = lk_seen.dust;
    else if (!strcmp(what, "look_jit"))          /* the shake (pixels, per cent) */
        *got = (int)(lk_seen.jit * 100.0f);
    else if (!strcmp(what, "look_band"))         /* the wear's band (of 256) */
        *got = lk_seen.band_a;
    else if (!strcmp(what, "look_bend"))         /* EDIT's よれ: the top row moved (pixels) */
        *got = lk_seen.bend;
    else if (!strcmp(what, "pic_slow"))          /* the picture's time against the clock's, per cent */
        *got = (int)(pc.t * 100.0 / (double)(plat_ms() ? plat_ms() : 1u));
    else if (!strcmp(what, "page"))
        *got = ui.page;
    else if (!strcmp(what, "lit_page")) {        /* the page whose button is lit (-1: none) */
        int p;
        *got = -1;
        for (p = 0; p < NPAGE; p++)
            if (lit_btn >> PAGE_BTN[p] & 1u)
                *got = p;
    }
    else if (what[0] == 'p' && what[1] == 'v' && what[2] >= '0' && what[2] <= '9') {   /* pvN: setting N, percent */
        int id = atoi(what + 2);
        if (id >= NPV)
            return 0;
        *got = (int)(ui.pv[id] * 100.0f + 0.5f);
    }
    else if (!strcmp(what, "on"))
        *got = ui.on;
    else if (!strcmp(what, "blue"))              /* the rerun's blue between records shown */
        *got = pc.blue;
    else if (!strcmp(what, "vcr"))               /* the rerun's ▶ 再生 shown */
        *got = vcr_on(plat_ms());
    else if (!strcmp(what, "osd"))               /* the channel's number shown */
        *got = plat_ms() < ui.osd_until && osd_on(plat_ms());
    else if (!strcmp(what, "bar"))               /* MASTER's bar shown */
        *got = plat_ms() < ui.bar_until;
    else if (!strcmp(what, "saved"))             /* SAVE's word shown */
        *got = plat_ms() < ui.saved_until;
    else if (!strcmp(what, "lit_save"))
        *got = (int)(lit_btn >> B_SAVE & 1u);
    else if (!strcmp(what, "saved_word"))        /* SAVE's word: 1 kept, 2 forgotten (0: none shown) */
        *got = plat_ms() >= ui.saved_until ? 0 : ui.saved_word;
    else if (!strcmp(what, "name"))              /* the programme's name shown: the kind's (-1: none) */
        *got = prog_on_screen(plat_ms()) ? nc_kind(ui.ch, ui.prog) : -1;
    else if (!strcmp(what, "ec"))                /* the eye-catch: its card shown; its sting heard */
        *got = plat_ms() < ui.ec_until;
    else if (!strcmp(what, "ec_sting"))
        *got = nc_ec;
    else if (!strcmp(what, "ec_kind"))
        *got = ui.ec_kind;
    else if (!strcmp(what, "ecs"))
        *got = (int)nc_ecs;
    else if (!strcmp(what, "held"))
        *got = nc_held;
    else if (!strcmp(what, "lit_rec"))
        *got = (int)(lit_btn >> B_REC & 1u);
    else if (!strcmp(what, "saved_same")) {      /* what SAVE kept is the set as it is now */
        saved_t sv;
        int i, same = saved_load(&sv) && sv.ch == ui.ch && sv.prog == ui.prog;
        for (i = 0; same && i < 4; i++)
            same = sv.s[i] == ui.s[i];
        for (i = 0; same && i < NPV; i++)
            same = sv.pv[i] == ui.pv[i];
        *got = same;
    }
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
void app_host_reboot(void)                       /* (the host: a restart forgets the RAM, as the device's does) */
{
    memset(&ui, 0, sizeof ui);
    memset(&pc, 0, sizeof pc);
}
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d)
{
    (void)c;
    (void)d;
    if (!strcmp(cmd, "mark")) {                  /* the counts and the level from here */
        lingers0 = nc_lingers;
        loops0 = nc_loops;
        notes0 = nc_notes;
        passes0 = nc_pass_again;
        host_peak = host_sq = 0.0;
        host_samples = 0;
        lt_max = 0;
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
    if (!strcmp(cmd, "spread")) {                /* spread N: (a video's) N others at least between two programmes
                                                  * of a kind chosen by chance (0: off) */
        int n = a ? atoi(a) : 0;
        spread_n = n < 0 ? 0 : n > SPREAD_MAX ? SPREAD_MAX : n;
        return 1;
    }
    if (!strcmp(cmd, "reclot")) {                /* reclot U: REC's lot fixed at U percent (-1: drawn again) */
        nc_rec_lot = a ? atoi(a) : -1;
        return 1;
    }
    if (!strcmp(cmd, "param")) {                 /* param N V: page setting N to V percent */
        int id = atoi(a);
        if (id < 0 || id >= NPV || !b)
            return 0;
        ui.pv[id] = fm_clampf((float)atoi(b) / 100.0f, 0.0f, 1.0f);
        if (id < NC_NPARAM)
            nc_param(id, ui.pv[id]);
        return 1;
    }
    if (!strcmp(cmd, "settings_nch5")) {         /* settings_nch5 A T L: (a test) GLO's settings kept as before the
                                                  * language ("NCH5", 8 bytes): how often, how much, the lights */
        settings_t s5;
        memset(&s5, 0, sizeof s5);
        s5.magic = SET_MAGIC5;
        s5.autozap = (uint8_t)atoi(a);
        s5.tweak = (uint8_t)atoi(b);
        s5.lights = (uint8_t)atoi(c);
        s5.form = 4;
        return plat_store_save(OBJ_SETTINGS, &s5, 8u) == 0;
    }
    if (!strcmp(cmd, "saved_ncs3") || !strcmp(cmd, "saved_ncs4")) {   /* saved_ncs3 P: (a test) the set kept as
                                                  * when the programmes were numbered five kinds an hour, a sixth's
                                                  * after ("NCS3"), at P; saved_ncs4: as when SEQ's K2 was 刻み
                                                  * ("NCS4"), here */
        saved_t sv;
        int i;
        memset(&sv, 0, sizeof sv);
        sv.magic = cmd[9] == '3' ? SAVED_MAGIC3 : SAVED_MAGIC4;
        sv.ch = (uint8_t)ui.ch;
        sv.prog = (uint8_t)(cmd[9] == '3' && a ? atoi(a) : ui.prog);
        for (i = 0; i < 4; i++)
            sv.s[i] = ui.s[i];
        for (i = 0; i < NPV; i++)
            sv.pv[i] = ui.pv[i];
        return plat_store_save(OBJ_SAVED, &sv, (uint32_t)sizeof sv) == 0;
    }
    if (!strcmp(cmd, "saved_old")) {            /* (a test: the set kept as before SEL had a page, "NCS2") */
        saved_t sv;
        int i;
        sv.magic = SAVED_MAGIC2;
        sv.ch = (uint8_t)ui.ch;
        sv.prog = (uint8_t)ui.prog;
        sv.rsv[0] = sv.rsv[1] = 0;
        for (i = 0; i < 4; i++)
            sv.s[i] = ui.s[i];
        for (i = 0; i < NPV - 4; i++)
            sv.pv[i] = ui.pv[i];
        return plat_store_save(OBJ_SAVED, &sv, (uint32_t)(offsetof(saved_t, pv) + sizeof(float) * (NPV - 4))) == 0;
    }
    if (!strcmp(cmd, "kf")) {                    /* kf K: the next key's mark is kind K (touch.c, from 0) */
        kf.force = atoi(a) % KF_NKIND + 1;
        return 1;
    }
    if (!strcmp(cmd, "ec")) {                    /* ec K: the next eye-catch shows card K */
        ec_force = (atoi(a) % (int)EC_NKIND) + 1;
        return 1;
    }
    if (!strcmp(cmd, "ring")) {                  /* (a test: the picture hears a bell now) */
        pc.bells++;
        pc.rings++;
        pc.ring_at = pc.bell_last = plat_ms();
        return 1;
    }
    if (!strcmp(cmd, "drawstats")) {             /* the drawing's mean time on the host, by programme (us) */
#if !defined __EMSCRIPTEN__
        int k;
        static const char *const X[7] = {"cm pedestal", "cm sphere", "cm window", "station name", "test card",
                                         "weak signal", "weather"};
        for (k = 0; k < NC_NCH * NC_PROGS_MAX + 7 + (int)EC_NKIND; k++)
            if (dr_n[k] && k < NC_NCH * NC_PROGS_MAX)
                printf("draw ch %d prog %2d: %6.0f us over %u\n", k / NC_PROGS_MAX, k % NC_PROGS_MAX, dr_ns[k] / dr_n[k] / 1000.0,
                       dr_n[k]);
            else if (dr_n[k] && k < NC_NCH * NC_PROGS_MAX + 7)
                printf("draw %s: %6.0f us over %u\n", X[k - NC_NCH * NC_PROGS_MAX], dr_ns[k] / dr_n[k] / 1000.0, dr_n[k]);
            else if (dr_n[k])
                printf("draw eye-catch %d: %6.0f us over %u\n", k - NC_NCH * NC_PROGS_MAX - 7, dr_ns[k] / dr_n[k] / 1000.0,
                       dr_n[k]);
#endif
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
