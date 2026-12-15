/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 hacha */
/* NULL CHANNEL's keys: each pressed leaves a mark on the picture, one of many kinds by chance (never the one just
 * left, nor one on the screen already), and touches the sound a little, one of the pages' settings nudged; held, it
 * stays (the moving ones keep moving); let go, it fades. SEL's page sets them: how strong (濃さ), how fast the moving
 * ones move (速さ), how far into the sound (音にも), how long one lingers once let go (余韻). Up to three at once, a
 * fourth key taking the oldest's place. #included by app.c, after scenes.c; their own chances */
enum { KF_TEAR, KF_WAVE, KF_SHAKE, KF_SPLIT, KF_GHOST, KF_MOSAIC, KF_POSTER, KF_GREY, KF_VIVID, KF_GLARE, KF_FOG,
       KF_SNOW, KF_TRACK, KF_HOUR, KF_NEG, KF_MIRROR, KF_ROLL, KF_COMB, KF_NKIND };
static const struct {
    int8_t p;                                    /* the sound: which page setting (nudged up) */
    uint8_t mag;                                 /* how far, of 100, with 音にも all the way */
} KF_SOUND[KF_NKIND] = {
    {NC_P_WOW, 20},     {NC_P_WOW, 25},    {NC_P_FLUTTER, 25}, {NC_P_WIDE, 40},   {NC_P_ROOM, 40},  {NC_P_GRIT, 30},
    {NC_P_GRIT, 25},    {NC_P_NARROW, 40}, {NC_P_DRIVE, 30},   {NC_P_HAZE, 40},   {NC_P_FAR, 40},   {NC_P_DUST, 30},
    {NC_P_DUST, 25},    {NC_P_HAZE, 30},   {NC_P_NARROW, 35},  {NC_P_ROOM, 30},   {NC_P_WOW, 20},   {NC_P_FLUTTER, 20},
};
#define KF_N 3
static struct {
    uint8_t kind[KF_N];                          /* the kind + 1 (0: none) */
    int8_t key[KF_N];                            /* the key holding it */
    uint32_t t0[KF_N], rel[KF_N];                /* begun; let go (0: held) */
    float e[KF_N], e_rel[KF_N];                  /* how strong now, 0..1; when let go */
    uint32_t seed[KF_N];
    uint8_t last[2];                             /* the last two kinds begun (+ 1) */
    uint32_t rng;
    float off[NC_NPARAM];                        /* the sound's nudges now */
    uint8_t sent[NC_NPARAM];                     /* (a nudge the engine has) */
    int32_t roll;                                /* the picture rolled (px) */
#ifdef PLAT_HOST
    int force;                                   /* (a test: the next kind + 1) */
#endif
} kf = {{0}, {0}, {0}, {0}, {0}, {0}, {0}, {0}, 0x13579bdu, {0}, {0}, 0
#ifdef PLAT_HOST
        , 0
#endif
};
static uint32_t kf_rnd(void)
{
    kf.rng = kf.rng * 1664525u + 1013904223u;
    return kf.rng >> 8;
}
static float kf_out(int id)                      /* a page's setting as the engine is to have it: the hand's and
                                                  * the whim's, nudged by the keys */
{
    return id < NC_NPARAM && kf.off[id] != 0.0f ? fm_clampf(ui.pv[id] + kf.off[id], 0.0f, 1.0f) : ui.pv[id];
}
static void kf_press(int key, uint32_t now)
{
    int i, s = 0, tries;
    uint32_t k;
    kf.rng ^= now * 2654435761u;                 /* (the moment of the press stirred in: not the same kinds in the same
                                                  * order after each power-on) */
    for (i = 0; i < KF_N; i++) {                 /* a slot free, else the oldest */
        if (!kf.kind[i]) {
            s = i;
            break;
        }
        if ((int32_t)(kf.t0[i] - kf.t0[s]) < 0)
            s = i;
    }
    kf.kind[s] = 0;
    for (tries = 0;; tries++) {                  /* by chance; not one on the screen, nor one just left */
        int clash = 0;
        k = kf_rnd() % KF_NKIND + 1u;
        for (i = 0; i < KF_N; i++)
            clash |= kf.kind[i] == k;
        clash |= kf.last[0] == k || kf.last[1] == k;
        if (!clash || tries > 12)
            break;
    }
#ifdef PLAT_HOST
    if (kf.force)
        k = (uint32_t)kf.force;
    kf.force = 0;
#endif
    kf.last[1] = kf.last[0];
    kf.last[0] = (uint8_t)k;
    kf.kind[s] = (uint8_t)k;
    kf.key[s] = (int8_t)key;
    kf.t0[s] = now;
    kf.rel[s] = 0;
    kf.e[s] = 0.0f;
    kf.seed[s] = kf_rnd();
}
static void kf_update(uint32_t now, uint32_t held)   /* each frame: how strong each is; the sound's nudges */
{
    const float ear = ui.pv[PV_KEY + 2], tail = 120.0f * fm_expf(ui.pv[PV_KEY + 3] * 3.2f);   /* (0.12 .. 3 s) */
    int i, p;
    for (p = 0; p < NC_NPARAM; p++)
        kf.off[p] = 0.0f;
    for (i = 0; i < KF_N; i++) {
        if (!kf.kind[i])
            continue;
        if (!kf.rel[i] && !(held >> kf.key[i] & 1u)) {   /* let go */
            kf.rel[i] = now ? now : 1u;
            kf.e_rel[i] = fm_maxf(kf.e[i], 0.6f);   /* (a quick touch: still seen) */
        }
        if (!kf.rel[i])
            kf.e[i] = fm_minf(1.0f, (float)(now - kf.t0[i]) * (1.0f / 60.0f));   /* (in over 60 ms) */
        else {
            float u = (float)(now - kf.rel[i]) / tail;
            if (u >= 1.0f) {
                kf.kind[i] = 0;
                kf.e[i] = 0.0f;
                continue;
            }
            kf.e[i] = kf.e_rel[i] * (1.0f - u) * (1.0f - u);
        }
        kf.off[KF_SOUND[kf.kind[i] - 1].p] += (float)KF_SOUND[kf.kind[i] - 1].mag * 0.01f * ear * kf.e[i];
    }
    for (p = 0; p < NC_NPARAM; p++)              /* (each frame while nudged, so the whim's and SAVE's don't undo
                                                  * it; once at the end, the page's own again; none pressed: none) */
        if (kf.off[p] != 0.0f || kf.sent[p]) {
            kf.sent[p] = kf.off[p] != 0.0f;
            nc_param(p, kf_out(p));
        }
}
static float kf_wave(uint32_t ms, float sp, uint32_t period, uint32_t seed)   /* -1..1, at the speed (ms: since it
                                                  * began) */
{
    uint32_t q = (uint32_t)((float)ms * sp) + seed;
    return fm_sinf(FM_TWO_PI * (float)(q % period) / (float)period);
}
static void kf_look(look_t *lk, uint32_t now)    /* the marks, on the picture's look */
{
    static const uint32_t TINT[4] = {0xff9ad5u, 0x7ef0ffu, 0xb9a4ffu, 0xffc8a8u};
    const float depth = 0.4f + 1.2f * ui.pv[PV_KEY], sp = fm_expf((ui.pv[PV_KEY + 1] - 0.5f) * 2.77f);   /* (濃さ: x .4
                                                  * .. 1.6, at 0 still seen; 速さ: x 1/4 .. 4) */
    int i;
    kf.roll = 0;
    for (i = 0; i < KF_N; i++) {
        float a = kf.e[i] * depth;
        uint32_t sd = kf.seed[i], ms = now - kf.t0[i];
        if (!kf.kind[i] || a < 0.02f)
            continue;
        switch (kf.kind[i] - 1) {
        case KF_TEAR: {                          /* a strip torn sideways, now here, now there */
            uint32_t h = ((uint32_t)((float)ms * sp * (1.0f / 220.0f)) + sd) * 2654435761u;
            int32_t dx = (int32_t)(8.0f + 30.0f * a);
            lk->tear_y = (int32_t)((h >> 4) % 190u);
            lk->tear_h = 24 + (int32_t)((h >> 13) % 60u);
            lk->tear_dx = h >> 28 & 1u ? dx : -dx;
            break;
        }
        case KF_WAVE:                            /* the rows waving */
            lk->wob += 3.0f + 12.0f * a;
            lk->wob_ph = (float)((uint32_t)((float)ms * sp) % 1200u) * (1.0f / 1200.0f);
            break;
        case KF_SHAKE:                           /* shaking, finely */
            lk->jit += 1.0f + 4.0f * a;
            lk->jit_ph = (float)((uint32_t)((float)ms * sp) % 120u) * (1.0f / 120.0f);
            break;
        case KF_SPLIT:                           /* red and blue apart, breathing */
            lk->split += (int32_t)((1.5f + 7.0f * a) * (0.75f + 0.25f * kf_wave(ms, sp, 900u, sd)) + 0.5f);
            break;
        case KF_GHOST: {                         /* a second picture beside it */
            int32_t d = 8 + (int32_t)(22.0f * a);
            lk->gd = lk->gd > d ? lk->gd : d;
            lk->ga = (int32_t)fm_minf(230.0f, fm_maxf((float)lk->ga, 50.0f + 130.0f * a));
            break;
        }
        case KF_MOSAIC: {                        /* in blocks, their size breathing */
            int32_t b = 3 + (int32_t)(6.0f * a * (0.65f + 0.35f * kf_wave(ms, sp, 1400u, sd)) + 0.5f);
            lk->blk = lk->blk > b ? lk->blk : b;
            break;
        }
        case KF_POSTER:                          /* fewer colours */
            lk->pmask &= a > 1.2f ? 0xc0 : 0xe0;
            break;
        case KF_GREY:                            /* the colour drained, the hour's tint too */
            a = fm_minf(1.0f, 0.9f * a);
            lk->sat = (int32_t)((float)lk->sat * (1.0f - a));
            lk->gk = (int32_t)((float)lk->gk * (1.0f - a));
            break;
        case KF_VIVID:                           /* the colour too much, out from under the hour's tint */
            lk->sat = (int32_t)((float)lk->sat * (1.0f + a));
            lk->con += (int32_t)(50.0f * a);
            lk->gk = (int32_t)((float)lk->gk * (1.0f - fm_minf(1.0f, 0.6f * a)));
            break;
        case KF_GLARE:                           /* too bright, the darks pale */
            lk->keep = (int32_t)((float)lk->keep * (1.0f + 0.5f * a));
            lk->lift += (int32_t)(90.0f * a);
            lk->lift_c = 0xffe0f0u;
            break;
        case KF_FOG:                             /* a coloured mist */
            lk->fog = (int32_t)fm_minf(220.0f, fm_maxf((float)lk->fog, 50.0f + 140.0f * a));
            lk->fog_c = TINT[sd % 4u];
            break;
        case KF_SNOW:                            /* snow */
            lk->snow += (int32_t)(30.0f + 120.0f * a);
            break;
        case KF_TRACK: {                         /* a line of noise rolling up, over and over; a pale band with it */
            uint32_t per = (uint32_t)(1500.0f / sp);
            lk->track_y = 240 - (int32_t)(ms % per * 280u / per);
            lk->band_y = lk->track_y - 14;
            lk->band_h = 30;
            lk->band_a = (int32_t)fm_maxf((float)lk->band_a, 30.0f + 50.0f * fm_minf(1.0f, a));
            break;
        }
        case KF_HOUR: {                          /* another hour's colours */
            int v = nc_hour(ui.ch, ui.prog), w = 1 + (int)((sd + (uint32_t)v) % 3u);
            if (w == v)
                w = w % 3 + 1;
            grade_make(w);
            lk->gk = (int32_t)fm_minf(240.0f, 80.0f + 150.0f * a);
            break;
        }
        case KF_NEG:                             /* the negative */
            lk->neg = (int32_t)fm_minf(256.0f, fm_maxf((float)lk->neg, 100.0f + 150.0f * a));
            break;
        case KF_MIRROR:                          /* one side again, turned over, about a line that wanders */
            lk->mirror = 1;
            lk->mir_x = 120 + (int32_t)(50.0f * kf_wave(ms, sp, 2400u, sd));
            break;
        case KF_ROLL: {                          /* the picture rolling, not held */
            int32_t r = (int32_t)((10.0f + 70.0f * a) * (0.55f + 0.45f * kf_wave(ms, sp, 1600u, sd)));
            kf.roll = kf.roll > r ? kf.roll : r;
            break;
        }
        case KF_COMB: {                          /* the rows apart, every other one */
            int32_t c = 2 + (int32_t)((3.0f + 9.0f * a) * (0.6f + 0.4f * kf_wave(ms, sp, 700u, sd)));
            lk->comb = lk->comb > c ? lk->comb : c;
            break;
        }
        }
    }
    if (lk->split > 12)                          /* (the row's margins: a split and a ghost together no further than
                                                  * glass reads past its ends) */
        lk->split = 12;
    if (lk->gd > GP - lk->split)
        lk->gd = GP - lk->split;
}
