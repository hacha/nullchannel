/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 hacha */
/* NULL CHANNEL's engine (nc.h). One compilation unit, -O2. The plate (plate.c) is AMB-1's, under MPL-2.0 with its
 * own notice; the rest is this file.
 *
 * The chain: the source (FM voices and drums, made already slowed: every pitch, tempo, envelope, filter and vibrato
 * times r, as a tape played slow) -> the wow (a short line, its delay wandering) -> the tape's warmth (a soft
 * saturation) -> the tape: one loop of up to 5.6 s at a quarter rate, the echo in the ordinary way; when a fragment
 * catches, its input stops and it feeds itself whole, replacing the source, while the song goes on unheard ->
 * the room (the plate, the distance's lowpass) -> the record's crackle, the hiss -> the soft clip. The tape and the
 * room are not slowed. */
#include "nc.h"
#if defined NC_DEBUG
#include <stdio.h>
#endif
#include "fastmath.h"

#if defined PLAT_HOST
#define EN_POOL
#else
#define EN_POOL __attribute__((section(".pool")))
#endif
#define SR 44100.0f
#define BLK 32u

#include "plate.c"

/* ---------------------------------------------------------- the basics --- */
#define SN 1024
static float sint[SN + 1];
static inline float sine(float ph)              /* ph in turns, >= 0 */
{
    float x = (ph - (float)(int)ph) * (float)SN;
    int i = (int)x;
    float f = x - (float)i;
    return sint[i] + (sint[i + 1] - sint[i]) * f;
}
static uint32_t rng = 0x2545F491u;              /* the music's chance */
static uint32_t rnd(void)
{
    uint32_t x = rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return rng = x;
}
static float frand(void) { return (float)(rnd() >> 8) * (1.0f / 16777216.0f); }
static int irand(int n) { return n > 0 ? (int)((rnd() >> 8) % (uint32_t)n) : 0; }
static uint32_t nz_seed = 0x68E31DA4u;          /* the noises' (apart from the music's) */
static inline float noise(void)
{
    nz_seed = nz_seed * 1664525u + 1013904223u;
    return (float)(int32_t)nz_seed * (1.0f / 2147483648.0f);
}
static float mtof(float m) { return 440.0f * fm_exp2f((m - 69.0f) * (1.0f / 12.0f)); }
static float tc(float secs) { return 1.0f - fm_expf(-1.0f / fm_maxf(secs * SR, 1.0f)); }   /* a one-pole's step */
static const int8_t SCALE[7] = {0, 2, 4, 5, 7, 9, 11}, PENT[5] = {0, 2, 4, 7, 9};
static int tone(int d, int k) { return SCALE[(d + k) % 7] + 12 * ((d + k) / 7); }
static int fold(int m, int lo, int hi)
{
    while (m < lo)
        m += 12;
    while (m > hi)
        m -= 12;
    return m;
}

/* a state-variable filter, trapezoidal (Zavalishin, "The Art of VA Filter Design", 2012): stable at any tuning */
typedef struct {
    float a1, a2, a3, k, ic1, ic2;
} svf_t;
static void svf_set(svf_t *s, float fc, float Q)
{
    float g = fm_tanf(FM_PI * fm_minf(fc, 16000.0f) / SR);
    s->k = 1.0f / Q;
    s->a1 = 1.0f / (1.0f + g * (g + s->k));
    s->a2 = g * s->a1;
    s->a3 = g * s->a2;
}
static inline float svf_run(svf_t *s, float x, int hp)   /* hp 0: the band, 1: the highs */
{
    float v3 = x - s->ic2, v1 = s->a1 * s->ic1 + s->a2 * v3, v2 = s->ic2 + s->a2 * s->ic1 + s->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    return hp ? x - s->k * v1 - v2 : v1;
}
static inline float svf_bp(svf_t *s, float x) { return svf_run(s, x, 0); }
static inline float svf_lp(svf_t *s, float x)    /* the lows (a resonance at fc, Q high; the lows as they are) */
{
    float v3 = x - s->ic2, v1 = s->a1 * s->ic1 + s->a2 * v3, v2 = s->ic2 + s->a2 * s->ic1 + s->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    return v2;
}

/* ------------------------------------------------------------ FM voices --- */
/* a carrier, its modulator (an index that moves from i0 toward i1) and a second, decaying one (a piano's tine);
 * an attack, a decay to the sustain, a release at the gate's end; a vibrato that comes in; a tremolo. Times are the
 * unslowed ones, divided by r when a note starts */
typedef struct {
    float ratio, i0, i1, it;                     /* the index: from i0 toward i1, its time (s) */
    float t2r, t2i, t2d;                         /* the tine: its ratio, index, decay (s); t2i 0: none */
    float a, d, s, rel, amp;                     /* attack (s), decay (s), sustain (of the peak), release (s), level */
    float vibr, vibd, vibt;                      /* vibrato: rate (Hz), depth (of the pitch), coming in over (s) */
    float trr, trd;                              /* tremolo: rate (Hz), depth */
    float sct;                                   /* coming up into the note (from how far under: the note's own), over
                                                  * (s); 0: none */
    float mp, m2p;                               /* the modulators' phases at its start, 1 .. 2 (0: the first by chance,
                                                  * the second none): the same tone each note, chosen by its partials */
    float t2s, sv, sk, br;                       /* the second modulator's index held (0: a tine, to nothing); how much
                                                  * the indices follow the note's strength, its pitch (a high one's
                                                  * less); a breath in it */
} patch_t;
static const patch_t EP = {1, 2.4f, .35f, .3f, 14, .8f, .04f, .004f, 1.1f, 0, .25f, .1f, 0, 0, 0, 0, 0};
static const patch_t BASS = {1, 5, .7f, .05f, 3, 1.4f, .015f, .003f, .3f, .3f, .06f, .2f, 0, 0, 0, 0, 0};
static const patch_t LEAD = {1, .5f, 2.1f, .12f, 0, 0, 0, .05f, .5f, .8f, .12f, .075f, 5.2f, .006f, .3f, 0, 0};
static const patch_t PAD = {2, .9f, .45f, 1.4f, 0, 0, 0, .9f, 2, .7f, 1.2f, .028f, 0, 0, 0, 0, 0};
static const patch_t BELL = {3.5f, 3, 0, .5f, 0, 0, 0, .002f, 1.4f, 0, .5f, .045f, 0, 0, 0, 0, 0};
static const patch_t BASS2 = {1, 1.4f, .5f, .15f, 0, 0, 0, .01f, .6f, .5f, .1f, .19f, 0, 0, 0, 0, 0};
static const patch_t VIB = {4, 1.1f, .15f, .2f, 0, 0, 0, .003f, 1.5f, 0, .6f, .07f, 0, 0, 0, 5.5f, .35f};
static const patch_t MAR = {4, 2.2f, 0, .035f, 10, .4f, .01f, .002f, .22f, 0, .08f, .12f, 0, 0, 0, 0, 0};
static const patch_t BRASS = {1, .5f, 2.6f, .07f, 0, 0, 0, .05f, .4f, .65f, .14f, .045f, 0, 0, 0, 0, 0};
static const patch_t BOX = {1, .5f, .05f, .12f, 6.3f, .7f, .012f, .001f, 1.6f, 0, .4f, .06f, 0, 0, 0, 0, 0};   /* a
                                                  * music box's tooth: near a sine, its pluck a moment of metal */
static const patch_t SAX = {1, 1.1f, 2.4f, .07f, 2, .7f, .07f, .028f, .9f, .86f, .1f, .088f, 5.0f, .008f, .45f, 0, 0,
                            .05f, 1.562f, 1.938f, 1.6f, .5f, .45f, .035f};   /* CH 24's saxophone: a reed's
                                                  * partials (even and odd, falling from the third), brighter the
                                                  * harder it is blown */
static const patch_t FRET = {1, 1.8f, .8f, .25f, 0, 0, 0, .008f, 1.4f, .5f, .1f, .19f, 4.6f, .005f, .35f, 0, 0,
                             .05f, 1, 0, 0, .7f, 0, 0};   /* a fretless bass: rounder, sliding up */
static const patch_t KEYS = {1, 2.4f, .4f, .35f, 14, .7f, .04f, .003f, 1.3f, 0, .2f, .1f, 0, 0, 0, 0, 0,
                             0, 0, 0, 0, .9f, 0, 0};   /* its electric piano: struck harder, it barks */
static const patch_t TONE = {1, 0, 0, .1f, 0, 0, 0, .004f, .5f, 1, .02f, .05f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};   /* an answering
                                                  * machine's: a sine, held */
enum { P_EP, P_BASS, P_LEAD, P_PAD, P_BELL, P_BASS2, P_VIB, P_MAR, P_BRASS, P_BOX, P_SAX, P_FRET, P_TONE, P_KEYS };
static const patch_t *const PATCH[14] = {&EP, &BASS, &LEAD, &PAD, &BELL, &BASS2, &VIB, &MAR, &BRASS, &BOX, &SAX, &FRET,
                                         &TONE, &KEYS};

typedef struct {
    float cph, cinc, mph, minc, m2ph, m2inc;
    float idx, idx_t, idx_k, t2, t2_k;
    float env, peak, a_inc, d_k, sus, r_k;
    float vph, vinc, vdep, vg, vg_inc, tph, tinc, tdep;
    float sc, sck;                               /* how far under its note still; its closing (a sample) */
    float t2_t, br, bl, fall;                    /* the second index held at; the breath, its lowpass; let go, how fast
                                                  * it falls (a sample) */
    const patch_t *pt;
    uint32_t gate;
    int32_t wait;
    uint8_t on, stage, bus, ens;                 /* ens: the chords, chorused as well (a song that stays) */
    uint8_t low;                                 /* ARP's: the first to give way */
} voice_t;
#define NTAIL 4
static voice_t vo[NC_NVOICE + NTAIL];             /* the voices, then the tails: a voice taken for a new note while
                                                  * it still sounded goes on there, let go in 3 ms (not cut) */
volatile uint32_t nc_steals;
static uint8_t ens_on, ens_up;                   /* (the programme's chords chorused; うねり above the middle: every
                                                  * programme's) */
static uint8_t vs_low;                           /* (the voice started now is ARP's) */
static uint32_t vs_art;                          /* (its way: CH 24's, K_NOTE's aux) */
/* a note's way: from how far under it is come up into, tenths of a semitone (the low byte); the last one still
 * sounding taken on to it, no new breath; let go falling */
#define ART_LEG 256u
#define ART_FALL 512u

static void voice_start(const patch_t *p, float midi, float vel, float r, uint32_t dur, int32_t wait, int bus,
                        uint32_t sd)
{
    int i, best = 0;
    float lo = 1e9f;
    uint32_t h = (sd + 1u) * 2654435761u;        /* its chance: the event's own (played again, the same) */
    voice_t *v;
    if (vs_art & ART_LEG)
        for (i = 0; i < NC_NVOICE; i++) {        /* the last one of its kind still held: on to this note, gliding, as
                                                  * strong as it is to be; its tone as it was blown */
            float ci = mtof(midi) * r * (1.0f / SR), k;
            v = &vo[i];
            if (!v->on || v->stage > 1 || v->pt != p || v->bus != bus)
                continue;
            k = ci / v->cinc;
            v->sc = 1.0f - v->cinc * (1.0f - v->sc) / ci;
            v->cinc = ci;
            v->minc *= k;
            v->m2inc *= k;
            v->sck = r / (0.018f * SR);
            v->peak = p->amp * vel;
            v->sus = v->peak * p->s;
            v->stage = 1;
            v->gate = dur;
            v->fall = vs_art & ART_FALL ? 0.16f * r / (0.1f * SR) : 0.0f;
            return;
        }
    for (i = 0; i < NC_NVOICE; i++) {            /* a free voice, or the quietest (a released one first, or ARP's) */
        float e = vo[i].on ? vo[i].env + (vo[i].stage < 2 && !vo[i].low ? 1.0f : 0.0f) : -1.0f;
        if (e < lo) {
            lo = e;
            best = i;
        }
    }
    v = &vo[best];
    if (v->on && v->stage < 2 && !v->low)
        nc_steals++;                             /* a note still held, cut for this one (the song's) */
    if (v->on && v->env > 1e-3f) {               /* what it still sounds goes on as a tail (the quietest one's place) */
        voice_t *t = &vo[NC_NVOICE];
        for (i = 1; i < NTAIL; i++)
            if (!vo[NC_NVOICE + i].on || (t->on && vo[NC_NVOICE + i].env < t->env))
                t = &vo[NC_NVOICE + i];
        *t = *v;
        t->stage = 2;
        t->r_k = tc(0.003f);
        t->wait = 0;
        t->gate = 0;
    }
    v->cinc = mtof(midi) * r * (1.0f / SR) * (1.0f + 0.001f * ((float)((h >> 8) & 0xFFFFu) * (2.0f / 65536.0f) - 1.0f));
    v->minc = v->cinc * p->ratio;
    v->m2inc = v->cinc * p->t2r;
    v->cph = 0.0f;
    v->mph = (float)(h >> 24) * (1.0f / 256.0f);
    v->m2ph = 0.0f;
    v->idx = p->i0 * (1.0f / FM_TWO_PI);
    v->idx_t = p->i1 * (1.0f / FM_TWO_PI);
    v->idx_k = tc(p->it / r);
    v->t2 = p->t2i * (1.0f / FM_TWO_PI);
    v->t2_k = p->t2i > 0.0f ? 1.0f - tc(p->t2d / r) : 0.0f;
    v->env = 0.0f;
    v->peak = p->amp * vel;
    v->a_inc = v->peak / fm_maxf(p->a / r * SR, 1.0f);
    v->d_k = tc(p->d / r);
    v->sus = v->peak * p->s;
    v->r_k = tc(p->rel / r);
    v->vph = 0.0f;
    v->vinc = p->vibr * r * (1.0f / SR);
    v->vdep = p->vibd;
    v->vg = 0.0f;
    v->vg_inc = p->vibt > 0.0f ? 1.0f / (p->vibt / r * SR) : 1.0f;
    v->tph = 0.0f;
    v->tinc = p->trr * r * (1.0f / SR);
    v->tdep = p->trd;
    v->pt = p;
    v->sc = p->sct > 0.0f ? 0.0058f * (float)(vs_art & 255u) : 0.0f;
    v->sck = p->sct > 0.0f ? r / (p->sct * SR) : 0.0f;
    v->fall = vs_art & ART_FALL ? 0.16f * r / (0.1f * SR) : 0.0f;
    v->t2_t = 0.0f;
    v->br = p->br;
    v->bl = 0.0f;
    if (p->mp > 0.0f) {
        v->mph = p->mp - 1.0f;
        v->m2ph = p->m2p > 0.0f ? p->m2p - 1.0f : 0.0f;
    }
    if (p->sv > 0.0f) {                          /* (its indices, by how hard and how high) */
        float g = 1.0f + p->sv * (vel - 0.8f);
        if (p->sk > 0.0f)
            g *= fm_expf(-0.05776f * p->sk * (midi - 72.0f));   /* (at 1: halved an octave up) */
        g = fm_clampf(g, 0.4f, 1.1f);
        v->idx *= g;
        v->idx_t *= g;
        v->t2 *= g;
        v->t2_t = p->t2s * g * (1.0f / FM_TWO_PI);
    }
    v->gate = dur;
    v->wait = wait;
    v->stage = 0;
    v->bus = (uint8_t)bus;
    v->low = vs_low;
    v->ens = (uint8_t)((ens_on || ens_up) && !bus && (p == &EP || p == &PAD || p == &KEYS));
    v->on = 1;
}

static void voices_render(float *src, float *jb, float *en, uint32_t n)
{
    int i;
    for (i = 0; i < NC_NVOICE + NTAIL; i++) {
        voice_t *v = &vo[i];
        float *o = v->bus ? jb : src, *oe = v->ens ? en : 0;
        float cinc = v->cinc, minc = v->minc, m2inc = v->m2inc, tg = 1.0f;
        uint32_t j = 0;
        if (!v->on)
            continue;
        if (v->wait >= (int32_t)n) {
            v->wait -= (int32_t)n;
            continue;
        }
        if (v->wait > 0) {
            j = (uint32_t)v->wait;
            v->wait = 0;
        }
        if (v->vdep > 0.0f) {                    /* the vibrato, once a chunk */
            float w;
            v->vg = fm_minf(1.0f, v->vg + v->vg_inc * (float)n);
            v->vph += v->vinc * (float)n;
            if (v->vph >= 1.0f)
                v->vph -= 1.0f;
            w = 1.0f + v->vdep * v->vg * sine(v->vph);
            cinc *= w;
            minc *= w;
            m2inc *= w;
        }
        if (v->fall > 0.0f && v->stage == 2) {   /* let go: falling */
            v->sc = fm_minf(v->sc + v->fall * (float)n, 0.3f);   /* (a fourth or so, no further) */
            v->sck = 0.0f;
        }
        if (v->sc != 0.0f) {                     /* coming up into the note (or down, from the last), once a chunk */
            float w = 1.0f - v->sc;
            v->sc -= v->sc * fm_minf(1.0f, v->sck * (float)n);
            if (fm_fabsf(v->sc) < 1e-4f)
                v->sc = 0.0f;
            cinc *= w;
            minc *= w;
            m2inc *= w;
        }
        if (v->tdep > 0.0f) {                    /* the tremolo, once a chunk */
            v->tph += v->tinc * (float)n;
            if (v->tph >= 1.0f)
                v->tph -= 1.0f;
            tg = 1.0f - 0.5f * v->tdep + 0.5f * v->tdep * sine(v->tph);
        }
        if (v->br > 0.0f) {                      /* the breath: over ~2 kHz, as loud as the note */
            uint32_t k;
            for (k = j; k < n; k++) {
                float z = noise();
                v->bl += 0.25f * (z - v->bl);
                o[k] += (z - v->bl) * v->br * v->env;
            }
        }
        for (; j < n; j++) {
            float m = sine(v->mph) * v->idx, x;
            if (v->t2 > 1e-5f)
                m += sine(v->m2ph) * v->t2;
            x = sine(v->cph + m + 4.0f) * v->env * tg;
            o[j] += x;
            if (oe)
                oe[j] += x;
            if (v->stage == 0) {
                v->env += v->a_inc;
                if (v->env >= v->peak) {
                    v->env = v->peak;
                    v->stage = 1;
                }
            } else if (v->stage == 1) {
                v->env += (v->sus - v->env) * v->d_k;
            } else {
                v->env -= v->env * v->r_k;
            }
            if (v->stage < 2) {
                if (v->gate)
                    v->gate--;
                else
                    v->stage = 2;
            }
            v->idx += (v->idx_t - v->idx) * v->idx_k;
            if (v->t2_t > 0.0f)
                v->t2 += (v->t2_t - v->t2) * v->idx_k;
            else
                v->t2 *= v->t2_k;
            v->cph += cinc;
            v->mph += minc;
            v->m2ph += m2inc;
            if (v->cph >= 1.0f)
                v->cph -= 1.0f;
            if (v->mph >= 1.0f)
                v->mph -= 1.0f;
            if (v->m2ph >= 1.0f)
                v->m2ph -= 1.0f;
        }
        if (v->env < 1e-4f && (v->stage == 2 || (v->stage == 1 && v->sus < 1e-4f)))
            v->on = 0;
    }
}

/* ------------------------------------------------------------ the voice --- */
/* a woman singing, slowed with the rest: a glottal source (a band-limited saw, a breath of noise) through three
 * formants: the vowel's two and the singer's ring, all times r, so the slower it is played, the darker and more
 * drawn the voice. One voice, a line: a note arriving while one sounds glides to it (a melisma on the same vowel; a
 * new vowel is a new syllable: a dip, the formants moving); the vibrato comes in on a held note */
static const float VOW[5][2] = {{850, 1220}, {560, 900}, {380, 1300}, {550, 2100}, {330, 2700}};   /* a o u e i */
/* a syllable's onset: where the formants start before gliding to the vowel (a nasal n/m, a y, a w), or none */
static const float ONSET[3][2] = {{280, 1300}, {300, 2400}, {320, 700}};
typedef struct {
    svf_t b1, b2, b3, bf;
    float fr, fr_t, fr_k;                        /* a consonant's hiss (an s, a sh): its level, its target falling */
    float ph, inc, inc_t, gk;                    /* the pitch (turns a sample), its target, the glide */
    float f1, f2, f1_t, f2_t, fk;                /* the formants (Hz, slowed), their targets, their glide */
    float env, peak, a_inc, r_k, dip;
    float vph, vinc, vdep, vg, vg_inc;
    float r, lp, lpk;                            /* the source's softening (a one-pole, ~2.4 kHz times r) */
    uint32_t gate, nz;
    int32_t wait;
    uint8_t on, stage, vow, cut;                 /* cut: a seam since (the next note starts afresh) */
    uint8_t dip_up;                              /* the dip going down (6 ms: at once, it clicked) */
    float cg, cg_t;                              /* her level held even (the note's own, gliding to it) */
    uint8_t hum;                                 /* a song that stays: a human voice, slowed (the formants one after
                                                  * another, not side by side; a breath with each cycle; her pitch
                                                  * and level never quite still) */
    float jt, sh, jk;                            /* (hum) the pitch's and the level's wander; its pace */
} vox_t;
static vox_t vx, vt;                             /* the voice; its last note's tail, let go in 3 ms when a fresh note
                                                  * starts while it still sounds */
static vox_t vh, vht;                            /* a song that stays: the chorus sung in thirds, a second voice
                                                  * under the first; her tail */
static vox_t vc, vct;                            /* the morning's commercials' singer, through the set; her tail */
static vox_t vb[2], vbt[2];                      /* a song that stays: the chorus's backing voices, two, held (an oo,
                                                  * an oh or an ah); their tails */
static uint8_t vox_even;                         /* (the programme's singer is held even: a song that stays) */
static uint8_t vox_hum;                          /* (the programme's singer a human voice: a song that stays, a record
                                                  * that skips; the morning's commercials' always) */
#define VOX_HG 2.4f                              /* (hum) her level, held even: a song that stays; */
#define VOX_HG_DISC 3.2f                         /* a record that skips, the commercials' (as loud, on average, as the */
#define VOX_HG_CM 3.8f                           /* bands' voice before: its notes' power averaged) */
/* how loud the formants make a note: a saw's harmonics (softened) through the three bands, summed. The bands are
 * narrow, so a harmonic on a formant's peak comes out up to 18 dB above one between them: a held note could stand
 * far over the band, the next sink into it. The singer is held even as a record's would be */
static float vox_loud(float f0, float f1, float f2, float f3, float lpf)
{
    static const float K[3] = {1.0f / 6.0f, 1.0f / 9.0f, 1.0f / 7.0f}, A[3] = {1.0f, 0.7f, 0.3f};
    float fc[3], s = 0.0f;
    int h, i;
    fc[0] = f1;
    fc[1] = f2;
    fc[2] = f3;
    for (h = 1; h <= 48; h++) {
        float f = f0 * (float)h, re = 0.0f, im = 0.0f;
        if (f > 9000.0f)
            break;
        for (i = 0; i < 3; i++) {                /* a band's response: (k x^2 + j x (1 - x^2)) / den */
            float x = f / fc[i], u = 1.0f - x * x, d = A[i] / (u * u + K[i] * K[i] * x * x);
            re += K[i] * x * x * d;
            im += x * u * d;
        }
        s += (re * re + im * im) / ((float)(h * h) * (1.0f + f * f / (lpf * lpf)));
    }
    return fm_sqrtf(s);
}
/* (hum) the first two formants one after another, as a throat's: each a resonance over the lows as they are, so the
 * harmonics between and under them stay (side by side, the bands kept two or three and the voice was a whistle);
 * the third beside them, its band (after two, the highs fell too fast: the voice went dull over 1.5 kHz) */
#define HQ1 5.0f
#define HQ2 6.0f
#define HQ3 4.0f
#define HA3 0.85f
static float vox_loud_h(float f0, float f1, float f2, float f3, float lpf)
{
    float s = 0.0f;
    int h;
    for (h = 1; h <= 48; h++) {
        float f = f0 * (float)h, x, u, k, d, re, im, pr, pi, t;
        if (f > 9000.0f)
            break;
        x = f / f1, u = 1.0f - x * x, k = x / HQ1, d = u * u + k * k;   /* the lows' resonances: 1 / (u + j k) */
        pr = u / d, pi = -k / d;
        x = f / f2, u = 1.0f - x * x, k = x / HQ2, d = u * u + k * k;
        re = u / d, im = -k / d;
        t = pr * re - pi * im;
        pi = pr * im + pi * re;
        pr = t;
        x = f / f3, u = 1.0f - x * x, k = x / HQ3, d = u * u + k * k;   /* the band: j x / (u + j k) */
        pr += HA3 * x * k / d;
        pi += HA3 * x * u / d;
        s += (pr * pr + pi * pi) / ((float)(h * h) * (1.0f + f * f / (lpf * lpf)));
    }
    return fm_sqrtf(s);
}
static void vox_start_on(vox_t *x, vox_t *t, float midi, float vel, float r, uint32_t dur, int32_t wait, int vow,
                         uint32_t sd, uint32_t sdc)   /* a voice (x), its tail (t); sdc: whose consonants (the
                                                  * syllable's: a second voice sings the first's) */
{
    float inc = mtof(midi) * r * (1.0f / SR);
    int legato = x->on && !x->cut && (x->stage < 2 || x->env > 0.3f * x->peak);
    uint32_t h = (sd + 11u) * 2246822519u, hc = (sdc + 11u) * 2246822519u;   /* the note's own chance; the
                                                  * syllable's */
    int on = (int)(hc >> 29);                    /* 0..7: an onset for some (0-2), none for the rest */
    x->cut = 0;
    int bk = x == &vb[0] || x == &vb[1];         /* (a backing voice: in slowly, a smaller vibrato) */
    x->hum = (vox_hum && (x == &vx || x == &vh || bk)) || x == &vc;
    if (vow < 0 || vow > 4)
        vow = 0;
    x->inc_t = inc;
    x->f1_t = (x == &vc ? fm_maxf(VOW[vow][0], 1.2f * mtof(midi)) : VOW[vow][0]) * r;   /* (the commercials' singer
                                                  * high: her first formant over her pitch, as a soprano's) */
    x->f2_t = VOW[vow][1] * r;
    x->r = r;
    if (!legato) {                               /* a breath, then the note */
        if (x->on && x->env > 1e-4f) {           /* what still sounds goes on as the tail, let go */
            *t = *x;
            t->stage = 2;
            t->r_k = tc(0.003f);
            t->wait = 0;
            t->fr_t = 0.0f;
        }
        x->inc = inc * 0.972f;                   /* a scoop up into the note (half a semitone) */
        x->f1 = x->f1_t;
        x->f2 = x->f2_t;
        x->env = 0.0f;
        x->vg = 0.0f;
        x->ph = 0.0f;
        x->b1.ic1 = x->b1.ic2 = x->b2.ic1 = x->b2.ic2 = x->b3.ic1 = x->b3.ic2 = 0.0f;
        svf_set(&x->b1, x->f1, x->hum ? HQ1 : 6.0f);
        svf_set(&x->b2, x->f2, x->hum ? HQ2 : 9.0f);
        svf_set(&x->b3, 2900.0f * r, x->hum ? HQ3 : 7.0f);
        x->jt = x->sh = 0.0f;
        x->nz = (sd + 3u) * 2891336453u + 1u;
        x->lp = 0.0f;
        x->lpk = 1.0f - fm_expf(-FM_TWO_PI * 3600.0f * r / SR);
    } else if (vow != x->vow)
        x->dip_up = 1;                           /* a new syllable: a consonant's dip */
    if (!legato || vow != x->vow) {              /* a consonant's hiss for some syllables: an s, a sh */
        int fr = (int)((hc >> 3) & 7u);
        if (fr < 3) {
            svf_set(&x->bf, (fr < 2 ? 5200.0f : 2700.0f) * r, fr < 2 ? 1.6f : 1.3f);
            x->bf.ic1 = x->bf.ic2 = 0.0f;
            x->fr = 0.0f;
            x->fr_t = 0.16f * vel * (fr < 2 ? 1.1f : 0.8f);
            x->fr_k = tc(0.07f / r);
        }
    }
    if ((!legato || vow != x->vow) && on < 3) {  /* the onset: the formants start there and glide to the vowel */
        x->f1 = ONSET[on][0] * r;
        x->f2 = ONSET[on][1] * r;
        svf_set(&x->b1, x->f1, x->hum ? HQ1 : 6.0f);
        svf_set(&x->b2, x->f2, x->hum ? HQ2 : 9.0f);
    }
    x->vow = (uint8_t)vow;
    x->gk = tc(0.07f / r);
    x->fk = tc(0.05f / r);
    x->peak = 0.16f * vel;
    x->cg_t = 1.0f;
    if (x->hum) {                                /* her level held even: as loud as a note at the bands' middle (the
                                                  * formants one after another swing more than the bands did) */
        float f0 = mtof(midi) * r, g = x == &vc ? VOX_HG_CM : vox_even ? VOX_HG : VOX_HG_DISC;
        x->cg_t = fm_clampf(g / vox_loud_h(f0, x->f1_t, x->f2_t, 2900.0f * r, 3600.0f * r), 0.05f, 2.0f);
    } else if (vox_even && (x == &vx || x == &vh))
        x->cg_t = fm_clampf(2.4f / vox_loud(mtof(midi) * r, x->f1_t, x->f2_t, 2900.0f * r, 3600.0f * r), 0.3f, 2.0f);
    if (!legato)
        x->cg = x->cg_t;
    x->a_inc = x->peak / ((bk ? 0.3f : 0.06f) / r * SR);
    x->r_k = tc(0.16f / r);
    x->vinc = (4.8f + (float)((h >> 8) & 255u) * (1.2f / 255.0f)) * r * (1.0f / SR);   /* each note its own vibrato */
    x->vdep = (0.009f + (float)((h >> 16) & 255u) * (0.008f / 255.0f)) * (bk ? 0.5f : 1.0f);
    x->vg_inc = 1.0f / (0.35f / r * SR);
    x->jk = 0.05f * r;                           /* (the wander's pace: ~15 ms, slowed) */
    if (!legato)
        x->vph = 0.0f;
    x->gate = dur;
    x->wait = legato ? 0 : wait;
    x->stage = 0;
    x->on = 1;
}
static void vox_start(float midi, float vel, float r, uint32_t dur, int32_t wait, int vow, uint32_t sd)
{
    vox_start_on(&vx, &vt, midi, vel, r, dur, wait, vow, sd, sd);
}
static inline float blep(float t, float dt)      /* the saw's corner smoothed (polyBLEP) */
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
static void vox_render(vox_t *v, float *src, uint32_t n)
{
    uint32_t j = 0;
    float inc, w, cg, dcg;
    if (!v->on)
        return;
    if (v->wait >= (int32_t)n) {
        v->wait -= (int32_t)n;
        return;
    }
    if (v->wait > 0) {
        j = (uint32_t)v->wait;
        v->wait = 0;
    }
    /* once a chunk: the glides, the formants' tuning, the vibrato */
    v->inc += (v->inc_t - v->inc) * fm_minf(1.0f, v->gk * (float)n);
    if (fm_fabsf(v->f1 - v->f1_t) > 2.0f || fm_fabsf(v->f2 - v->f2_t) > 2.0f) {
        float k = fm_minf(1.0f, v->fk * (float)n);
        v->f1 += (v->f1_t - v->f1) * k;
        v->f2 += (v->f2_t - v->f2) * k;
        svf_set(&v->b1, v->f1, v->hum ? HQ1 : 6.0f);
        svf_set(&v->b2, v->f2, v->hum ? HQ2 : 9.0f);
    }
    v->vg = fm_minf(1.0f, v->vg + v->vg_inc * (float)n);
    v->vph += v->vinc * (float)n;
    if (v->vph >= 1.0f)
        v->vph -= 1.0f;
    inc = v->inc * (1.0f + v->vdep * v->vg * sine(v->vph));
    cg = v->cg * (1.0f + v->sh);                 /* her level: to the note's (~30 ms), sample by sample */
    v->cg += (v->cg_t - v->cg) * fm_minf(1.0f, 0.0007f * (float)n);
    if (v->hum) {                                /* her pitch and level wander a little (a third of a percent, three):
                                                  * no throat holds a note still */
        uint32_t a = v->nz * 2654435761u + 0x9E3779B9u, b = a * 2654435761u + 0x9E3779B9u;
        v->jt += (0.0325f * ((float)(int32_t)a * (1.0f / 2147483648.0f)) - v->jt) * v->jk;
        v->sh += (0.32f * ((float)(int32_t)b * (1.0f / 2147483648.0f)) - v->sh) * v->jk;
        v->nz = b;
        inc *= 1.0f + v->jt;
    }
    dcg = (v->cg * (1.0f + v->sh) - cg) / (float)n;
    cg += dcg * (float)j;
    for (; j < n; j++) {
        float x, nz;
        v->ph += inc;
        if (v->ph >= 1.0f)
            v->ph -= 1.0f;
        v->nz = v->nz * 1664525u + 1013904223u;
        nz = (float)(int32_t)v->nz * (1.0f / 2147483648.0f);
        if (v->hum) {                            /* the breath: with the cycle, most while the throat is open */
            x = (2.0f * v->ph - 1.0f - blep(v->ph, inc)) + (v->ph < 0.45f ? 0.3f : 0.1f) * nz;
            v->lp += v->lpk * (x - v->lp);
            w = svf_lp(&v->b2, svf_lp(&v->b1, v->lp)) + HA3 * svf_bp(&v->b3, v->lp);
        } else {
            x = (2.0f * v->ph - 1.0f - blep(v->ph, inc)) + 0.25f * nz;
            v->lp += v->lpk * (x - v->lp);
            x = v->lp;
            w = svf_bp(&v->b1, x) + 0.7f * svf_bp(&v->b2, x) + 0.3f * svf_bp(&v->b3, x);
        }
        src[j] += w * v->env * cg * (1.0f - 0.6f * v->dip);
        cg += dcg;
        if (v->fr_t > 1e-4f) {                   /* the hiss: in at once (8 ms), out slowly */
            v->fr += (v->fr_t - v->fr) * 0.003f;
            v->fr_t -= v->fr_t * v->fr_k;
            src[j] += svf_bp(&v->bf, nz) * v->fr * 2.0f;
        }
        if (v->dip_up) {
            v->dip += (1.0f - v->dip) * 0.012f;
            if (v->dip > 0.95f)
                v->dip_up = 0;
        } else
            v->dip *= 0.9985f;
        if (v->stage == 0) {
            v->env += v->a_inc;
            if (v->env >= v->peak) {
                v->env = v->peak;
                v->stage = 1;
            }
        } else if (v->stage == 2)
            v->env -= v->env * v->r_k;
        if (v->stage < 2) {
            if (v->gate)
                v->gate--;
            else
                v->stage = 2;
        }
    }
    if (v->stage == 2 && v->env < 1e-4f)
        v->on = 0;
}

/* ---------------------------------------------------------------- drums --- */
static struct {
    float ph, f, f1, fk, amp, ak;
    int32_t wait;
} kick;
static struct {                                  /* the snare's tone (its noise is a hit, below) */
    float tri, tinc, tamp, tk;
    int32_t wait;
} snare;
/* hits of noise through a filter: a level falling toward a third of itself, then to nothing (after the gate, fast;
 * else after its own time, as slowly): the hat, the snare's noise, the brush, the clap, the shaker */
#define NHIT 7
static struct {
    svf_t f;
    float amp, floor_, k1, k2;
    uint32_t hold, nz;                           /* nz: its own noise (seeded by the event: a replay, the same) */
    int32_t wait;
    uint8_t hp, on;
} hit[NHIT];
enum { H_HAT, H_SNARE, H_BRUSH, H_CLAP, H_CLAP2, H_SHAKER, H_CRASH, H_RIM, H_OPEN, H_RIDE };
static void hit_start(int kind, float r, float g, int32_t wait, uint32_t sd)
{
    /* the type, the tuning (unslowed), Q, the level, the fall (s), the gate (s, 0 none) */
    static const struct {
        uint8_t hp;
        float fc, q, g, dec, gate;
    } H[10] = {{1, 6500, .5f, .11f, .022f, 0}, {0, 1900, .8f, .55f, .05f, .15f}, {0, 3200, .5f, .045f, .09f, 0},
              {0, 1400, 1.2f, .22f, .006f, 0}, {0, 1400, 1.2f, .3f, .06f, 0}, {1, 7500, .7f, .035f, .022f, 0},
              {1, 4800, .4f, .07f, .9f, 0},
              {0, 1750, 7, .55f, .012f, 0}, {1, 6200, .6f, .07f, .09f, 0}, {1, 7000, .9f, .045f, .16f, 0}};   /* (CH 24's:
                                                  * a stick on the rim, an open hat, a ride) */
    int i, best = 0;
    float lo = 1e9f;
    for (i = 0; i < NHIT; i++) {                 /* a free one, or the quietest */
        float a = hit[i].on ? hit[i].amp : -1.0f;
        if (a < lo) {
            lo = a;
            best = i;
        }
    }
    svf_set(&hit[best].f, H[kind].fc * r, H[kind].q);
    hit[best].f.ic1 = hit[best].f.ic2 = 0.0f;
    hit[best].hp = H[kind].hp;
    hit[best].amp = H[kind].g * g;
    hit[best].floor_ = hit[best].amp * 0.3f;
    hit[best].k1 = tc(H[kind].dec / r);
    hit[best].k2 = 1.0f - tc(H[kind].gate > 0.0f ? 0.006f : H[kind].dec / r);
    hit[best].hold = (uint32_t)((H[kind].gate > 0.0f ? H[kind].gate : H[kind].dec) / r * SR);
    hit[best].wait = wait;
    hit[best].nz = (sd + 7u) * 747796405u + 2891336453u;
    hit[best].on = 1;
}

static void kick_start(float r, float g, int32_t wait)
{
    kick.ph = 0.0f;
    kick.f = 120.0f * r;
    kick.f1 = 42.0f * r;
    kick.fk = 1.0f - tc(0.045f / r);
    kick.amp = g;
    kick.ak = 1.0f - tc(0.09f / r);
    kick.wait = wait;
}
static void snare_start(float r, int32_t wait, uint32_t sd)   /* a gated snare: a band of noise held, then cut, and
                                                  * a tone */
{
    hit_start(H_SNARE, r, 1.0f, wait, sd);
    snare.tri = 0.0f;
    snare.tinc = 185.0f * r / SR;
    snare.tamp = 0.3f;
    snare.tk = 1.0f - tc(0.05f / r);
    snare.wait = wait;
}
static void drums_render(float *src, uint32_t n)
{
    uint32_t j;
    int i;
    for (j = 0; j < n; j++) {
        float x = 0.0f;
        if (kick.wait > 0)
            kick.wait--;
        else if (kick.amp > 1e-4f) {
            kick.ph += kick.f * (1.0f / SR);
            if (kick.ph >= 1.0f)
                kick.ph -= 1.0f;
            x += sine(kick.ph) * kick.amp * 0.8f;
            kick.f = kick.f1 + (kick.f - kick.f1) * kick.fk;
            kick.amp *= kick.ak;
        }
        if (snare.wait > 0)
            snare.wait--;
        else if (snare.tamp > 1e-4f) {
            float t;
            snare.tri += snare.tinc;
            if (snare.tri >= 1.0f)
                snare.tri -= 1.0f;
            t = snare.tri < 0.5f ? 4.0f * snare.tri - 1.0f : 3.0f - 4.0f * snare.tri;
            x += t * snare.tamp;
            snare.tamp *= snare.tk;
        }
        src[j] += x;
    }
    for (i = 0; i < NHIT; i++) {
        uint32_t j0 = 0;
        if (!hit[i].on)
            continue;
        if (hit[i].wait >= (int32_t)n) {
            hit[i].wait -= (int32_t)n;
            continue;
        }
        if (hit[i].wait > 0) {
            j0 = (uint32_t)hit[i].wait;
            hit[i].wait = 0;
        }
        for (j = j0; j < n; j++) {
            float nzv;
            hit[i].nz = hit[i].nz * 1664525u + 1013904223u;
            nzv = (float)(int32_t)hit[i].nz * (1.0f / 2147483648.0f);
            src[j] += svf_run(&hit[i].f, nzv, hit[i].hp) * hit[i].amp;
            if (hit[i].hold) {
                hit[i].hold--;
                hit[i].amp += (hit[i].floor_ - hit[i].amp) * hit[i].k1;
            } else
                hit[i].amp *= hit[i].k2;
        }
        if (hit[i].amp < 1e-5f && !hit[i].hold)
            hit[i].on = 0;
    }
}

/* ------------------------------------------------------------- the tape --- */
/* a quarter rate (11.025 kHz), 16-bit, mono: 5.6 s. Ordinarily an echo (the source written, read back late and
 * fed back darker); a fragment caught: the input stops, the loop's length jumps to the fragment's, it feeds itself
 * whole and is heard in the source's place */
#define TAPE_N 62000
#define TAPE_SR 11025.0f
static int16_t tape[TAPE_N] EN_POOL;
static int tape_w, tape_ph;
static float tape_acc, tape_lp, tape_c0, tape_c1, tape_len, tape_len_t;
/* the haze: two more heads on the same tape, each sliding slowly later (so a little lower), fading in and out of
 * each slide; always read (their cost is the same whether heard or not), heard by the channel's share */
static float hz_d[2] = {2000.0f, 30000.0f}, hz_c[2], hz_p[2], hz_lp;
static const float HZ_K[2] = {0.021f, 0.037f};   /* the slide, tape samples a tape sample: a pitch that much lower */
#define HZ_LO 3000.0f
#define HZ_HI 58000.0f
static float g_haze;                             /* the haze's share (the channel's) */
/* a fragment caught: the tape is no longer written; its last L samples (the window) are read whole, again and again,
 * the same each time, with a 3-ms seam. A burst switches between the window and its first half by a pattern; a gap
 * leaves every other pass half silent; stretched, four grains (Hann, a quarter grain apart, each started a little
 * off the others) read it at its own speed while their starting point creeps along it (the same pitch, the time
 * drawn out: a smear) */
#define NGR 4
static int frz, frz_s0, frz_len[2], frz_cur, frz_pass, frz_gap, frz_rev, frz_dec;   /* dec: slowing to a stop */
static uint8_t frz_pat;
static float frz_pos, frz_q, frz_rate = 1.0f, frz_vs = 1.0f, gr_s[NGR], gr_a[NGR], gr_len;
static uint32_t gr_rnd;                          /* the grains' starts' jitter (seeded: a replay, the same) */   /* vs: read slower still (the
                                                  * window drawn out and lower) */
static int frz_xf;                               /* let go: the window still read a moment, fading (tape samples) */
static float stop_g = 1.0f;                      /* a stop's level (the haze's heads on the same tape, slowing) */
static void frz_begin(int L, int flags, int pat, int skew)   /* skew: the window this much further back (tape
                                                  * samples): off the beat */
{
    if (L > TAPE_N - 8)
        L = TAPE_N - 8;
    if (L < 64)
        L = 64;
    if (skew > TAPE_N - 8 - L)
        skew = TAPE_N - 8 - L;
    if (skew < 0)
        skew = 0;
    frz = 1;
    frz_len[1] = L;
    frz_len[0] = flags & 1 ? L / 2 : L;
    frz_s0 = tape_w - L + 1 - skew;
    if (frz_s0 < 0)
        frz_s0 += TAPE_N;
    frz_pos = 0.0f;
    frz_pass = 0;
    frz_pat = (uint8_t)(flags & 1 ? pat : 0xFF);
    frz_cur = frz_pat & 1;
    frz_gap = (flags & 2) != 0;
    frz_rev = (flags & 8) != 0;                  /* backwards, every other pass */
#if defined NC_DEBUG
    fprintf(stderr, "fragment flags %d (L %d)\n", flags, (int)L);
#endif
    frz_vs = flags & 16 ? 0.78f + 0.0015f * (float)(pat & 63) : 1.0f;
    frz_dec = (flags & 32) != 0;
    if (frz_dec) {                               /* a stop: the window once, slowing to nothing */
        frz_vs = 1.0f;
        frz_pat = 0xFF;
        frz_len[0] = frz_len[1];
        frz_gap = frz_rev = 0;
        frz_rate = 1.0f;
    }
    frz_rate = flags & 4 ? 0.08f + 0.0035f * (float)(pat & 63) : 1.0f;
    gr_len = 2600.0f + 14.0f * (float)(pat & 127);
    if (gr_len > 0.45f * (float)L)
        gr_len = 0.45f * (float)L;
    {
        int k;
        for (k = 0; k < NGR; k++) {
            gr_a[k] = (float)k * gr_len * (1.0f / NGR);
            gr_s[k] = 0.0f;
        }
    }
    frz_q = 0.0f;
    gr_rnd = (uint32_t)pat * 2654435761u + 1u;
}
static inline float frz_tap(int i)
{
    i += frz_s0;
    if (i >= TAPE_N)
        i -= TAPE_N;
    return (float)tape[i];
}
static float frz_read(void)                      /* one tape sample of the frozen window */
{
    float y = 0.0f;
    if (frz_rate < 1.0f) {                       /* stretched */
        int k, L = frz_len[1];
        for (k = 0; k < NGR; k++) {
            float u = gr_a[k] / gr_len, w = 0.5f - 0.5f * sine(u + 0.25f);
            int i = (int)(gr_s[k] + gr_a[k]);
            while (i >= L)
                i -= L;
            while (i < 0)
                i += L;
            y += frz_tap(i) * w;
            gr_a[k] += 1.0f;
            if (gr_a[k] >= gr_len) {             /* a new grain: from where the smear is now, a little off */
                gr_a[k] = 0.0f;
                gr_rnd = gr_rnd * 1664525u + 1013904223u;
                gr_s[k] = frz_q + (float)(int32_t)gr_rnd * (0.35f * gr_len / 2147483648.0f);
            }
        }
        frz_q += frz_rate;
        if (frz_q >= (float)L)
            frz_q -= (float)L;
        return y * (0.5f / 12000.0f);            /* (four Hann a quarter apart: twice as loud) */
    }
    {
        float L = (float)frz_len[frz_cur], La = frz_gap && (frz_pass & 1) ? 0.5f * L : L, g = 1.0f, fd = 33.0f;
        if (frz_pos >= La)
            g = 0.0f;
        else if (frz_pos < fd)
            g = frz_pos / fd;
        else if (La - frz_pos < fd)
            g = (La - frz_pos) / fd;
        {
            int i0 = (int)frz_pos, i1;
            float f = frz_pos - (float)i0, a, b;
            if (frz_rev && (frz_pass & 1)) {     /* backwards */
                i0 = (int)L - 1 - i0;
                i1 = i0 > 0 ? i0 - 1 : 0;
            } else
                i1 = i0 + 1 < (int)L ? i0 + 1 : i0;
            a = frz_tap(i0);
            b = frz_tap(i1);
            y = (a + (b - a) * f) * g * (1.0f / 12000.0f);
            if (frz_dec) {                       /* a stop: quieter as it slows, nothing at the end */
                stop_g = fm_clampf((frz_vs - 0.04f) * (1.0f / 0.12f), 0.0f, 1.0f);
                y *= stop_g;
            }
        }
        frz_pos += frz_vs;
        if (frz_dec) {
            frz_vs *= 0.99975f;                  /* ~0.4 s to a third of the speed, ~1.2 s to a stop */
            if (frz_vs < 0.04f || frz_pos >= L - 1.0f) {
                frz_vs = 0.0f;
                frz_pos = L - 1.0f;
                return 0.0f;
            }
        }
        if (frz_pos >= L) {
            frz_pos = 0.0f;
            frz_pass++;
            frz_cur = (frz_pat >> (frz_pass & 7)) & 1;
        }
    }
    return y;
}
static float g_wr = 1.0f, g_fb = 0.28f, g_dry = 1.0f, g_rd = 0.2f;   /* now (they glide to the targets) */
static int wipe_n, wipe_p;                       /* the tape being cleared for a next record (samples left, where) */
static float t_wr = 1.0f, t_fb = 0.28f, t_dry = 1.0f, t_rd = 0.2f;
static inline float tape_read(float d)
{
    int k = (int)d, i0, i1;
    float f = d - (float)k;
    i0 = tape_w - k;
    i1 = i0 - 1;
    if (i0 < 0)
        i0 += TAPE_N;
    if (i1 < 0)
        i1 += TAPE_N;
    return ((float)tape[i0] + ((float)tape[i1] - (float)tape[i0]) * f) * (1.0f / 12000.0f);
}
static inline float tape_tick(float in)          /* one sample at 44.1 kHz: the tape's output */
{
    float f;
    tape_acc += in;
    if (++tape_ph >= 4) {
        float d, h, w;
        tape_ph = 0;
        tape_len += (tape_len_t - tape_len) * 0.002f;
        if (frz)
            h = frz_read();                      /* frozen: the window, not written */
        else {
            d = fm_clampf(tape_len, 4.0f, (float)(TAPE_N - 4));
            h = tape_read(d);
            tape_lp += 0.8f * (h - tape_lp);     /* the echo: each time round, a little darker */
            w = tape_acc * 0.25f * g_wr + (wipe_n > 0 ? 0.0f : g_fb) * tape_lp;
            if (++tape_w >= TAPE_N)
                tape_w = 0;
            w *= 12000.0f;
            tape[tape_w] = (int16_t)(w > 32767.0f ? 32767.0f : w < -32767.0f ? -32767.0f : w);
            if (frz_xf > 0) {                    /* just let go: from the window to the echo (6 ms) */
                h += (frz_read() - h) * (float)frz_xf * (1.0f / 64.0f);
                frz_xf--;
            }
        }
        tape_acc = 0.0f;
        tape_c0 = tape_c1;
        tape_c1 = h;
        {
            int k;
            for (k = 0; k < 2; k++) {
                float u, e;
                hz_d[k] += HZ_K[k];
                if (hz_d[k] > HZ_HI)
                    hz_d[k] = HZ_LO;
                u = (hz_d[k] - HZ_LO) * (1.0f / (HZ_HI - HZ_LO));   /* 0..1 through the slide: a fade in and out */
                e = u * (1.0f - u) * 4.0f;
                hz_p[k] = hz_c[k];
                hz_c[k] = tape_read(hz_d[k]) * e * (frz && frz_dec ? stop_g : 1.0f);
            }
        }
    }
    f = (float)tape_ph * 0.25f;                  /* between the tape's samples, a line */
    {
        float hz = (hz_p[0] + (hz_c[0] - hz_p[0]) * f) + (hz_p[1] + (hz_c[1] - hz_p[1]) * f);
        hz_lp += 0.4f * (hz - hz_lp);            /* darker: ~3.5 kHz */
    }
    return tape_c0 + (tape_c1 - tape_c0) * f;
}

/* the reversed echoes: a head on the same tape reading the last two beats backwards (from the bar's grid: what was
 * heard in the two beats before a boundary, heard after it from the end back, so that it swells to where it began
 * and is cut at the next boundary; a few ms in and out) */
static uint32_t rev_t0;                          /* the grid: a boundary (samples), every rev_L */
static float rev_L = 44100.0f, g_rev;            /* (g_rev: its share, in and out with the kind) */
static inline float rev_tick(uint32_t t)
{
    float p = (float)(int32_t)(t - rev_t0), w;
    p -= rev_L * fm_floorf(p / rev_L);
    w = fm_minf(1.0f, fm_minf(p, rev_L - p) * (1.0f / (0.006f * SR)));
    return tape_read(fm_minf(4.0f + p * (2.0f * TAPE_SR / SR), (float)(TAPE_N - 4))) * w;   /* (2p late: p
                                                  * before the boundary) */
}

/* the wow: a short line read at a wandering delay, for the whole source */
static float tape_wow, tape_wow_r;               /* its swing now, seconds (set once a chunk); the right's, apart */
/* a drag: now and then the tape is held back for a moment (a finger on the reel): the delay grows and returns, the
 * pitch sags then catches up */
static float drag_ph = 1.0f, drag_inc, drag_dep;
static void drag_start(float depth_s, float secs)
{
    if (drag_ph < 1.0f)
        return;
    drag_ph = 0.0f;
    drag_inc = 1.0f / (secs * SR);
    drag_dep = depth_s;
}
#define WOW_N 2048
static float wowb[WOW_N];                        /* (not the pool: .bss has room) */
static int wow_w;
#ifndef XF_N
#define XF_N 256
#endif
static int xf_n;                                 /* a pass's seam: the old heads fading out (samples left) */
static float xf_l, xf_r;                         /* their wow */
static inline float wow_tap(float d)             /* the wow's line, d samples back (between two, linear) */
{
    int k, a, b;
    if (d > (float)(WOW_N - 2))                  /* (every swing at its most and a drag on its crest: no further
                                                  * back than the line holds) */
        d = (float)(WOW_N - 2);
    k = (int)d;
    a = wow_w - k;
    b = a - 1;
    float f = d - (float)k;
    if (a < 0)
        a += WOW_N;
    if (b < 0)
        b += WOW_N;
    return wowb[a] + (wowb[b] - wowb[a]) * f;
}
static float wow_ph, flut_ph;
/* the chords' chorus (an ensemble of the time: a short line swung slowly, the left and the right in turn): the
 * chords alone, on the same wow as the rest */
static float ensb[WOW_N];
static float g_ens, ens_dl, ens_dr, xf_el, xf_er; /* its level; its taps (samples back, from the wow's); a seam's */
static inline float ens_tap(float d)
{
    int k, a, b;
    if (d > (float)(WOW_N - 2))
        d = (float)(WOW_N - 2);
    k = (int)d;
    a = wow_w - k;
    b = a - 1;
    float f = d - (float)k;
    if (a < 0)
        a += WOW_N;
    if (b < 0)
        b += WOW_N;
    return ensb[a] + (ensb[b] - ensb[a]) * f;
}
/* the source's own clock: the wow's swing is read from it, and a loop's pass sets it back to the loop's start, so
 * the wow is part of what is kept (each pass wavers the same way) */
static uint32_t src_clk, pr_clk0;

/* ----------------------------------------------------------- the songs --- */
#define GT_N 4                                   /* (a song that stays) the rhythm guitar's strings */
enum { K_NOTE, K_KICK, K_SNARE, K_HIT, K_GTR, K_VOX, K_LINGER, K_DROP, K_JINGLE, K_SEAM, K_MUF, K_SET, K_SETVOX, K_PIC, K_SPILL };
typedef struct {
    uint32_t t, dur, aux;
    float r, vel;
    uint8_t kind, p, note;                       /* p: the patch (K_NOTE) or the hit (K_HIT) */
    uint16_t sd;                                 /* its chance (a voice's detune, a hit's noise) */
} ev_t;
#define EVN 256
static ev_t ev[EVN];
static int ev_n;
static uint32_t ev_sd = 1u;
static void ev_push(const ev_t *e)
{
    if (ev_n < EVN)
        ev[ev_n++] = *e;                         /* full: dropped */
}

/* the sampled loop: the bars just played are kept (as their events, at their offsets from the loop's start) and
 * played again whole, the same each time, cut hard where the loop ends. Up to LOGB bars, LOGN events */
#define LOGN 640
#define LOGB 16
static ev_t lg[LOGN];
#define HRN 256
static ev_t hr[HRN];                             /* what was lately heard (the song's, a loop's alike), as it fired:
                                                  * what rang as REC went down, and what played since */
static uint8_t hr_i;
static int hr_cnt;                               /* (how many of them are there: none since a new channel) */
static int rs_n;                                 /* REC's section: its events (lg from 0; 0: none) */
static uint32_t rs_len;                          /* its length */
static uint8_t rs_pending;                       /* the loop being kept becomes REC's section when whole */
static uint8_t pr_rs;                            /* the loop now: REC's own (1), or the set's with the section (2) */
volatile uint32_t nc_rs_plays;                   /* loops of the set's own played with REC's section, since boot */
volatile uint32_t nc_rs_ms;                      /* (REC's section kept: its length, ms) */
static int rs_skip = -1;                         /* (the bar a loop of the set's began on with the section: not again
                                                  * at once, when the song goes on from it) */
static int lg_n, lg_nb;
static uint16_t lg_bar[LOGB + 1];                /* where each kept bar starts in lg */
static uint32_t lg_bt[LOGB + 1];                 /* and in time, from the loop's start */
static uint32_t lg_sb[LOGB + 1];                 /* (and which of the song's bars it was: the karaoke's words) */
enum { PR_PLAY, PR_REC, PR_LOOP };
static int pr_mode, pr_bars, pr_passes, pr_pass, pr_qbar;
/* a chop: the passes alternate the kept bars whole and their first half, by a pattern (1); the half may be followed
 * by a silence as long as the other half (2); cut in time, not at a bar: the window and its first pr_hl (4); too
 * short for the room's wobble to fit, left free (8) */
static int pr_chop;
static uint8_t pr_win;                           /* REC's: a window from where it was pressed, played again whole each
                                                  * pass (not bar by bar) */
static uint8_t pr_pat;
static uint32_t pr_hl;
static float pr_drag;                            /* the loop's seams: a drag of this depth each time round (0: none) */
static uint32_t pr_base;                         /* the pass now: its start */
static uint32_t pr_t0, pr_len, gen_limit;        /* the loop's first pass, its length; nothing made from the cut on */
static uint8_t rr, rr_last;                      /* REC's own section in play (caught, or played over); its last time
                                                  * round queued */
static uint32_t rr_t0, rr_wend, rr_end;          /* its start, where its first time round ends, where its last does */
volatile uint32_t nc_loops;
static float muf_t;                              /* the muffle's cutoff wanted (Hz; 0: open) */
static uint32_t busy_until;                      /* a loop's last pass plays until */
static float g_air;                              /* the programme's air (AIR) */
/* the records: each programme plays one, three to six minutes, then it ends (a fade, or the tape stopped), a breath
 * of silence, and the programme's next record (a new song of the same kind) */
#define NSLOT (NC_NCH * NC_PROGS_MAX)
static uint16_t trk[NSLOT];                      /* each programme's record now */
static int rec_slot, rec_ending;
static uint32_t rec_end, rec_next;               /* when this record starts to end; when the next starts (0: none) */
static float g_rec = 1.0f, rec_fall;             /* the record's level; its fall a sample while ending */
static float g_end = 1.0f, g_end_t = 1.0f;       /* the tape's reads, gone once a stopped tape has stopped */
static float end_fall, g_wx;                     /* a dissolve's slow fade (a sample; 0: none); the smear's room */
static uint32_t rec_dis;                         /* when a dissolve starts to fade (0: none) */
static uint8_t tape_stale;                       /* a fragment just let go: the tape not yet written again (its last
                                                  * seconds the fragment's own): no ending off it until stale_end */
static uint32_t stale_end;
enum { PV_LOAD, PV_JET, PV_DOOR, PV_ROLL };     /* (K_PIC's: which) */
static int musical(int kind) { return kind <= K_VOX || kind == K_PIC || kind == K_SPILL; }   /* (K_PIC: a picture's
                                                  * value, kept with its bar: a loop plays it again; K_SPILL: ARP's
                                                  * notes) */

static void ev_add(uint32_t t, int kind, int p, int note, uint32_t dur, float vel, float r, uint32_t aux)
{
    ev_t *e;
    if (musical(kind) && gen_limit && (int32_t)(t + (uint32_t)(0.01f * SR) - gen_limit) >= 0)
        return;                                  /* past where the loop is cut, or just before it (it would only
                                                  * click): never heard */
    if (ev_n >= EVN)
        return;                                   /* full: dropped */
    ev_sd = ev_sd * 1103515245u + 12345u;
    e = &ev[ev_n++];
    e->sd = (uint16_t)(ev_sd >> 16);
    e->t = t;
    e->kind = (uint8_t)kind;
    e->p = (uint8_t)p;
    e->note = (uint8_t)note;
    e->dur = dur;
    e->vel = vel;
    e->r = r;
    e->aux = aux;
    if (pr_mode == PR_REC && musical(kind) && lg_n < LOGN) {
        lg[lg_n] = *e;
        lg[lg_n++].t = t - pr_t0;
    }
}

/* the programmes' ways (three kinds a channel): the tempo (as written, before the slowing), the progressions (scale
 * degrees), how slow, the room (its share, how far: the lowpass), the haze's heads, the murmur, how readily a
 * fragment catches, how long (in beats) and how long it holds (of the usual), the swing (of a beat, the off eighths
 * late), and whether the key climbs (two semitones every four bars) */
typedef struct {
    uint8_t t0, t1, nprog;
    uint8_t progn[4];
    int8_t progs[4][8];
    float r0, r1, wet, dist, heads, murmur, lp, swing, hold;
    uint8_t nlens, lens[4], rise;
} style_t;
enum { ST_SONG, ST_WATER, ST_DISC, ST_HAZE, ST_DIALOGS, ST_DESKTOP, ST_MALL, ST_ESCALATOR, ST_ELEVATOR, ST_CORP,
       ST_CHART, ST_SLIDE, ST_ECHO_SUNG, ST_ECHO_SAX, ST_ECHO_KEYS,
       ST_END_CHORD, ST_END_CHOIR, ST_END_RADIO, ST_DRIVE, ST_SAVER, ST_ROOF, ST_HOLD, ST_REV, ST_BOX, ST_DREAM, ST_LOAD, ST_FOUNT, ST_DESK, ST_WALL, ST_SEATS, ST_KARAOKE,
       ST_WALTZ, ST_DOME, ST_CCTV, ST_POOL, ST_ISLE,
       ST_PLATFORM, ST_LOUNGE, ST_TAXI, ST_PERFUME, ST_LAUNDRY, ST_TAPE, ST_N };
/* a table a kind a row, written whole (a short one would be filled with nothing, and say nothing) */
#define ST_ROWS(a) typedef char a##_rows[sizeof a / sizeof a[0] == ST_N ? 1 : -1]
typedef char st_chans[ST_N == NC_NKIND ? 1 : -1];
/* the channels' kinds (a kind added to a channel later goes at its end: the others keep their places, their songs) */
const uint8_t nc_kn[NC_NCH] = {6, 6, 6, 6, 6, 6, 6};
const uint8_t nc_kind_of[NC_NCH][NC_KMAX] = {{ST_SONG, ST_WATER, ST_DISC, ST_DRIVE, ST_DREAM, ST_KARAOKE},
                                             {ST_HAZE, ST_DIALOGS, ST_DESKTOP, ST_SAVER, ST_LOAD, ST_ISLE},
                                             {ST_MALL, ST_ESCALATOR, ST_ELEVATOR, ST_ROOF, ST_FOUNT, ST_WALTZ},
                                             {ST_CORP, ST_CHART, ST_SLIDE, ST_HOLD, ST_DESK, ST_CCTV},
                                             {ST_ECHO_SUNG, ST_ECHO_SAX, ST_ECHO_KEYS, ST_REV, ST_WALL, ST_POOL},
                                             {ST_END_CHORD, ST_END_CHOIR, ST_END_RADIO, ST_BOX, ST_SEATS, ST_DOME},
                                             {ST_PLATFORM, ST_LOUNGE, ST_TAXI, ST_PERFUME, ST_LAUNDRY, ST_TAPE}};
/* a kind's chorus on its chords (the electric piano, the pad): its share (0: none). The song that stays, the slow jam
 * by the water, the mall's three: as much */
static const float ENS_KG[] = {0.7f, 0.7f, 0, 0, 0, 0, 0.7f, 0.7f, 0.7f, 0, 0, 0, 0.7f, 0.7f, 0.7f, 0.7f, 0.7f, 0.5f,
                               0.7f, 0, 0.7f, 0, 0.7f, 0.5f, 0.7f, 0, 0.7f, 0, 0, 0.7f, 0.7f, 0.7f,
                               0.7f, 0, 0.7f, 0,
                            0.6f, 0.5f, 0.7f, 0.7f, 0.4f, 0.7f};
ST_ROWS(ENS_KG);
static float ens_amt;
static const style_t STYLE[] = {
    /* CH 03: a song that stays; a slow jam by the water; a record that skips */
    {114, 128, 4, {4, 4, 4, 8}, {{3, 4, 2, 5}, {1, 4, 0, 5}, {0, 3, 2, 5}, {3, 4, 2, 5, 1, 4, 0, 0}},
     .62f, .78f, .25f, 12000, 0, 0, 1, .09f, 1, 4, {1, 2, 4, 8}, 0},   /* (a quick song slowed deep: heard 70-100) */
    {88, 96, 3, {4, 4, 4}, {{1, 4, 0, 5}, {5, 1, 4, 0}, {3, 4, 2, 5}}, .55f, .72f, .35f, 6500, .15f, 0, 1.3f, .06f,
     1.2f, 2, {4, 8}, 0},
    {108, 118, 3, {4, 4, 4}, {{5, 5, 5, 5}, {1, 1, 4, 4}, {0, 0, 5, 5}}, .76f, .86f, .2f, 12000, 0, 0, 4, .1f, .35f, 3,
     {1, 1, 2}, 0},
    /* CH 06: layers in a haze; dialogs piling up; a desktop of clouds */
    {76, 86, 3, {4, 4, 4}, {{0, 5, 3, 4}, {5, 3, 0, 4}, {1, 4, 2, 5}}, .68f, .84f, .38f, 7000, .42f, 0, .6f, 0, 1, 3,
     {2, 4, 8}, 0},
    {72, 80, 3, {4, 4, 4}, {{0, 3, 4, 0}, {5, 3, 4, 4}, {0, 5, 3, 4}}, .72f, .86f, .45f, 8000, .5f, 0, .5f, 0, 1, 2,
     {2, 4}, 0},
    {60, 70, 3, {4, 4, 4}, {{0, 0, 3, 3}, {5, 5, 1, 1}, {0, 0, 4, 4}}, .6f, .76f, .55f, 6000, .65f, 0, .35f, 0, 1.5f, 2,
     {4, 8}, 0},
    /* CH 09: a shop far off; an escalator nobody rides; inside the lift */
    {88, 96, 3, {4, 4, 4}, {{1, 4, 0, 5}, {2, 5, 1, 4}, {3, 2, 1, 4}}, .78f, .9f, .6f, 3200, 0, .05f, .4f, .12f, 1, 3,
     {2, 4, 8}, 0},
    {120, 132, 3, {4, 4, 4}, {{1, 4, 0, 0}, {0, 5, 1, 4}, {3, 2, 1, 4}}, .8f, .9f, .55f, 3600, 0, .07f, .4f, 0, 1, 2,
     {2, 4}, 0},
    {84, 92, 3, {4, 4, 4}, {{0, 5, 1, 4}, {3, 4, 0, 0}, {1, 4, 2, 5}}, .82f, .92f, .3f, 2600, 0, 0, .3f, .1f, 1, 3,
     {2, 4, 8}, 0},
    /* CH 12: a company that is not; a graph that only rises; a slide with nothing on it */
    {116, 124, 3, {4, 4, 4}, {{0, 4, 5, 3}, {0, 3, 4, 0}, {5, 3, 0, 4}}, .7f, .8f, .22f, 9500, 0, 0, 1.5f, 0, 1, 3,
     {1, 1, 2}, 0},
    {120, 128, 2, {4, 4}, {{0, 4, 5, 3}, {0, 3, 4, 4}}, .72f, .82f, .2f, 9500, 0, 0, 1.5f, 0, .6f, 2, {1, 2}, 1},
    {92, 100, 2, {4, 4}, {{0, 4, 0, 4}, {3, 4, 0, 0}}, .7f, .8f, .3f, 9000, 0, 0, .8f, 0, 1, 2, {2, 4}, 0},
    /* CH 02: the room of echoes: a moment caught (a line sung, a saxophone's, a piano's figure) */
    {96, 104, 3, {4, 4, 4}, {{0, 5, 3, 4}, {3, 4, 2, 5}, {1, 4, 0, 5}}, .66f, .78f, .4f, 7500, .35f, 0, .8f, .05f,
     1.5f, 2, {2, 4}, 0},
    {84, 92, 3, {4, 4, 4}, {{1, 4, 0, 5}, {3, 2, 1, 4}, {0, 3, 4, 0}}, .7f, .8f, .38f, 7000, .25f, 0, .8f, .08f, 1.5f,
     2, {2, 4}, 0},
    {100, 108, 3, {4, 4, 4}, {{0, 3, 4, 5}, {5, 3, 0, 4}, {3, 4, 0, 0}}, .62f, .74f, .4f, 8000, .4f, 0, .8f, 0, 1.5f,
     2, {2, 4}, 0},
    /* CH 62: the melted ending: the last chord, not ending; a choir under the water; a radio falling asleep */
    {70, 76, 3, {4, 4, 4}, {{3, 4, 0, 0}, {1, 4, 0, 0}, {5, 3, 4, 0}}, .5f, .6f, .5f, 6000, .5f, 0, 1.6f, 0, 2.5f, 3,
     {1, 2, 3}, 0},
    {72, 80, 3, {4, 4, 4}, {{0, 5, 3, 4}, {0, 3, 0, 4}, {5, 1, 4, 0}}, .55f, .65f, .45f, 2400, .45f, 0, 1.2f, 0, 2, 3,
     {1, 2, 3}, 0},
    {84, 92, 3, {4, 4, 4}, {{1, 4, 0, 5}, {0, 5, 3, 4}, {3, 4, 2, 5}}, .62f, .72f, .3f, 2800, .2f, 0, .6f, .08f, 1.2f,
     2, {2, 4}, 0},
    /* CH 03 (4): the highway at night (even, unswung: the road's) */
    {100, 108, 3, {4, 4, 4}, {{3, 2, 1, 4}, {0, 5, 3, 4}, {1, 4, 2, 5}}, .7f, .82f, .28f, 9000, .1f, 0, .9f, 0, 1, 3,
     {2, 4, 8}, 0},
    /* CH 06 (4): a screensaver nobody watches (two chords, each two bars, never resolving) */
    {92, 100, 3, {4, 4, 4}, {{3, 3, 2, 2}, {0, 0, 5, 5}, {3, 3, 4, 4}}, .66f, .8f, .5f, 6500, .5f, 0, .4f, 0, 1.2f, 2,
     {2, 4}, 0},
    /* CH 09 (4): the car park on the roof, after closing (out of doors: a small room; the wind for the murmur) */
    {96, 104, 3, {4, 4, 4}, {{0, 5, 1, 4}, {3, 4, 2, 5}, {5, 3, 1, 4}}, .78f, .88f, .3f, 3000, 0, .07f, .4f, .1f, 1, 3,
     {2, 4, 8}, 0},
    /* CH 12 (4): the phone's hold, going on (cheerful, every four bars home and round again; down the line: its
     * highs gone, a small room) */
    {112, 120, 3, {4, 4, 4}, {{0, 3, 4, 0}, {0, 5, 1, 4}, {3, 4, 0, 0}}, .82f, .9f, .12f, 2800, 0, 0, .3f, 0, 1, 3,
     {1, 2, 4}, 0},
    /* CH 02 (4): reversed echoes (a moment a bar, its echo coming back backwards into the next; two bars a chord) */
    {88, 96, 3, {4, 4, 4}, {{0, 5, 3, 4}, {1, 4, 0, 5}, {3, 2, 1, 4}}, .66f, .76f, .4f, 6000, .3f, 0, .8f, 0, 1.5f, 2,
     {2, 4}, 0},
    /* CH 62 (4): a music box running down (a chord a bar; its tune the same each time it is wound) */
    {92, 100, 3, {4, 4, 4}, {{0, 5, 3, 4}, {3, 4, 0, 0}, {5, 3, 1, 4}}, .58f, .66f, .5f, 5000, .35f, 0, .6f, 0, 2, 3,
     {1, 2, 3}, 0},
    /* CH 03 (5): a song you cannot recall, in a dream (its hook tried again and again; no drums) */
    {100, 110, 3, {4, 4, 4}, {{0, 3, 4, 5}, {3, 4, 2, 5}, {5, 3, 0, 4}}, .62f, .72f, .45f, 7000, .45f, 0, 1, .06f,
     1.2f, 2, {2, 4}, 0},
    /* CH 06 (5): a loading that never ends (over a pedal on the fifth: never home) */
    {96, 104, 3, {4, 4, 4}, {{3, 4, 1, 4}, {1, 4, 3, 4}, {5, 3, 1, 4}}, .68f, .78f, .38f, 7000, .4f, 0, .5f, 0, 1, 2,
     {2, 4}, 0},
    /* CH 09 (5): the atrium where only the fountain moves (a tall room; the fountain's water for the murmur) */
    {84, 92, 3, {4, 4, 4}, {{0, 3, 5, 4}, {3, 4, 0, 5}, {1, 4, 0, 0}}, .74f, .84f, .55f, 3400, 0, .06f, .4f, 0, 1.2f, 2,
     {2, 4}, 0},
    /* CH 12 (5): the reception in an afternoon nobody comes (a lobby's bossa, lightly swung) */
    {108, 116, 3, {4, 4, 4}, {{0, 3, 1, 4}, {0, 5, 3, 4}, {3, 2, 1, 4}}, .72f, .82f, .22f, 8500, 0, 0, .8f, .08f, 1, 2,
     {2, 4}, 0},
    /* CH 02 (5): the song in the room beyond the wall (a party's: our room small around it) */
    {112, 120, 3, {4, 4, 4}, {{0, 5, 3, 4}, {5, 3, 0, 4}, {3, 4, 5, 0}}, .76f, .86f, .25f, 8000, .25f, 0, .8f, .05f,
     1.5f, 2, {2, 4}, 0},
    /* CH 62 (5): the seats after the end credits (a big room; the projector for the murmur) */
    {72, 80, 3, {4, 4, 4}, {{0, 4, 5, 3}, {0, 5, 3, 4}, {3, 4, 0, 5}}, .55f, .65f, .5f, 4200, .4f, .05f, 1.2f, 0, 2, 3,
     {1, 2, 3}, 0},
    /* CH 03 (6): karaoke with no one singing (a ballad's backing, as a machine plays it; heard 70-90) */
    {98, 108, 3, {4, 8, 4}, {{3, 4, 2, 5}, {0, 4, 5, 2, 3, 0, 3, 4}, {5, 3, 4, 0}}, .7f, .82f, .3f, 9000, 0, 0, .8f, .05f,
     1, 3, {2, 4, 8}, 0},
    /* CH 09 (6): the waltz before closing (two bars of three in each bar: a chord to two of them; through the ceiling's
     * speakers, far down the hall; few left to murmur) */
    {88, 96, 3, {4, 4, 4}, {{0, 5, 1, 4}, {0, 3, 4, 0}, {5, 1, 4, 0}}, .8f, .9f, .55f, 3600, 0, .03f, .4f, 0, 1, 2,
     {2, 4}, 0},
    /* CH 62 (6): the planetarium before dawn (never the home chord: the dawn not come; the dome for the room, the
     * biggest; no one to murmur) */
    {76, 84, 3, {4, 4, 4}, {{3, 4, 2, 5}, {1, 4, 2, 5}, {3, 4, 5, 5}}, .55f, .65f, .5f, 5000, .3f, 0, 1.2f, 0, 2, 3,
     {1, 2, 3}, 0},
    /* CH 12 (6): the night the security cameras show (the building's music to empty floors: an office, small) */
    {92, 100, 3, {4, 4, 4}, {{0, 2, 3, 4}, {5, 3, 4, 4}, {0, 5, 1, 4}}, .72f, .82f, .25f, 8000, 0, 0, 1, 0, 1, 2,
     {2, 4}, 0},
    /* CH 02 (6): the pool under the skylight (a radio's ballad in a tiled hall; the water lapping for the murmur) */
    {80, 88, 3, {4, 4, 4}, {{0, 3, 0, 4}, {5, 4, 3, 4}, {1, 4, 0, 0}}, .66f, .76f, .5f, 6000, .2f, .06f, .8f, 0, 1.5f,
     2, {2, 4}, 0},
    /* CH 06 (6): the island in a CD-ROM (a bright tropic of the computer's: its haze light) */
    {96, 104, 3, {4, 4, 4}, {{0, 4, 3, 0}, {3, 0, 1, 4}, {0, 5, 3, 4}}, .7f, .82f, .35f, 8000, .25f, 0, .8f, 0, 1, 2,
     {2, 4}, 0},
    /* CH 24: the platform after the last train (a quick record slowed deep, as the song that stays); the lounge (hardly
     * slowed); the taxi's radio (small, its highs gone; the rain for the murmur); the perfume's commercial; the
     * launderette (its machine for the murmur); the answering machine. (Their progressions: CT_PG, not these) */
    {112, 124, 4, {4, 4, 4, 4}, {{3, 2, 1, 4}, {1, 4, 0, 5}, {3, 4, 2, 5}, {5, 1, 3, 4}}, .6f, .72f, .24f, 9500, .1f, 0,
     1.6f, .08f, 1, 3, {1, 1, 2}, 0},
    {88, 96, 4, {8, 8, 4, 8}, {{3, 2, 1, 4, 0, 5, 1, 4}, {1, 4, 0, 3, 1, 4, 0, 0}, {3, 4, 2, 5},
     {5, 1, 4, 0, 3, 2, 1, 4}}, .82f, .92f, .24f, 12000, 0, 0, .3f, .07f, 1, 2, {4, 8}, 0},
    {90, 100, 3, {8, 8, 8}, {{0, 5, 1, 4, 3, 2, 1, 4}, {3, 4, 2, 5, 1, 2, 3, 4}, {5, 3, 0, 4, 5, 3, 1, 4}}, .68f, .8f, .2f,
     3400, 0, .06f, 1, .05f, 1, 3, {1, 2, 4}, 0},
    {84, 94, 3, {4, 4, 4}, {{3, 2, 1, 4}, {0, 5, 1, 4}, {5, 3, 1, 4}}, .64f, .76f, .42f, 9000, .25f, 0, .8f, 0, 1, 3,
     {1, 2, 4}, 0},
    {104, 114, 4, {4, 4, 2, 4}, {{1, 4, 0, 5}, {3, 2, 3, 2}, {1, 4}, {5, 3, 1, 4}}, .74f, .84f, .2f, 6500, 0, .05f, .6f,
     .09f, 1.4f, 2, {2, 4}, 0},
    {88, 98, 3, {4, 4, 4}, {{3, 4, 2, 5}, {5, 3, 0, 4}, {1, 4, 0, 5}}, .62f, .72f, .26f, 6000, .2f, 0, 1, .05f, 1.2f, 3,
     {1, 2, 4}, 0},};
ST_ROWS(STYLE);
/* the source's level a programme (those without drums a little up, to sit near the others) */
/* the record's air: a second lift above ~3.5 kHz (the hats, the breath: an old record's top, slowed) */
static const float AIR[] = {1, .4f, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, .4f, 0, 0, 0, 0, 0, .4f, 0, 0, 0, 0, 0,
                            0, 0, 0, 0, 0, 0,
                            .6f, .5f, 0, 0, 0, 0};
ST_ROWS(AIR);
static const float LVL[] = {.57f, .68f, .68f, 1.35f, 1.7f, 1.5f, 1, 1, 1.35f, 1, 1, 1.45f, 1.35f, 2, 2, 2.4f, .85f, 1.2f, 1.6f, 1.5f, 1.8f, 3.2f, 2, 2.3f, .62f, 2, 1.95f, 1.5f, 1.15f, 2,
                            1.03f, 1.19f, 2.08f, 1.92f, 1.8f, 1.9f,
                            1.05f, 1.33f, 1.15f, 1.5f, 1.7f, 1.2f};
ST_ROWS(LVL);
/* and each programme's own (a kind at its hour), on the whole of it (its dust and air too, as it was mixed; not the
 * set's sounds): all as loud as the song that stays at the same hour (BS.1770, gated, ten minutes of each from
 * power-on; the song's own as they were; the rerun's, as their as written, but where seven minutes of the two were
 * more than a decibel apart: the mirrors' screen) */
static const float LVT[][NC_NHOUR] = {
    {1, 1, 1, 1, 1},
    {1.015f, 0.965f, 1.049f, 1.232f, 1.015f},
    {0.910f, 0.851f, 0.846f, 0.939f, 0.910f},
    {1.365f, 1.408f, 1.483f, 1.309f, 1.365f},
    {1.372f, 1.238f, 1.431f, 1.432f, 1.372f},
    {1.543f, 1.254f, 1.539f, 1.415f, 1.543f},
    {1.255f, 1.274f, 1.185f, 1.220f, 1.255f},
    {1.180f, 1.146f, 1.205f, 1.250f, 1.180f},
    {1.244f, 1.252f, 1.167f, 1.192f, 1.244f},
    {1.317f, 1.158f, 1.327f, 1.477f, 1.317f},
    {1.415f, 1.367f, 1.339f, 1.714f, 1.415f},
    {1.457f, 1.632f, 1.441f, 1.581f, 1.457f},
    {0.798f, 0.823f, 0.851f, 0.878f, 0.895f},
    {1.301f, 1.187f, 1.173f, 1.201f, 1.301f},
    {1.121f, 1.074f, 1.050f, 1.008f, 1.121f},
    {1.033f, 1.040f, 0.969f, 0.991f, 1.033f},
    {0.907f, 0.747f, 0.769f, 0.827f, 0.907f},
    {0.826f, 1.026f, 0.941f, 1.237f, 0.826f},
    {1.060f, 1.072f, 0.987f, 1.036f, 1.060f},
    {1.267f, 1.282f, 1.317f, 1.344f, 1.267f},
    {1.276f, 1.283f, 1.145f, 1.329f, 1.276f},
    {1.534f, 1.580f, 1.327f, 1.604f, 1.534f},
    {1.155f, 1.104f, 1.247f, 1.234f, 1.155f},
    {1.107f, 1.103f, 1.120f, 1.166f, 1.107f},
    {0.886f, 0.784f, 0.888f, 0.843f, 0.886f},
    {1.373f, 1.322f, 1.191f, 1.364f, 1.373f},
    {1.331f, 1.267f, 1.215f, 1.088f, 1.331f},
    {1.531f, 1.501f, 1.488f, 1.566f, 1.531f},
    {0.796f, 0.797f, 0.750f, 0.868f, 0.796f},
    {0.857f, 0.895f, 0.899f, 0.956f, 0.857f},
    {1, 1.072f, 0.955f, 1.012f, 1},
    {1, 1.012f, 0.966f, 1.109f, 1},
    {1, 1.023f, 1.023f, 1.012f, 1.012f},
    {1, 0.977f, 0.944f, 1.047f, 0.955f},
    {1, 0.989f, 1.035f, 0.923f, 0.881f},
    {1, 1.072f, 1.047f, 0.977f, 1.023f},
    {0.922f, 1.024f, 1.011f, 0.978f, 0.934f},
    {1.012f, 1.059f, 1.148f, 1.084f, 1.023f},
    {0.977f, 1.047f, 0.944f, 1.035f, 0.977f},
    {0.923f, 0.933f, 0.977f, 0.955f, 0.891f},
    {1.084f, 1.084f, 1.084f, 1.188f, 1.071f},
    {0.956f, 0.923f, 0.977f, 1.011f, 0.933f},
};
ST_ROWS(LVT);
/* the hand at the controls, a programme: how readily it keeps the bars to come and plays them again (a bar's
 * chance), how many bars (two choices), how often such a loop is cut off the beat; and of the fragments the tape
 * catches, how many are bursts (the window and its first half by turns), how many leave gaps, how many are stretched */
typedef struct {
    float loop;
    uint8_t bars[2];
    float odd, chop, gap, stretch, muf;          /* muf: how often a loop starts muffled (as if through a wall),
                                                  * opening later */
} prod_t;
static const prod_t PROD[] = {
    {.07f, {4, 8}, .2f, .5f, .15f, .15f, .3f}, {.06f, {4, 8}, .1f, .3f, .1f, .45f, .35f},
    {.08f, {2, 4}, .3f, .8f, .45f, .1f, .2f},  {.04f, {4, 8}, .1f, .2f, .05f, .5f, .3f},
    {.05f, {2, 4}, .1f, .3f, .1f, .2f, .2f},   {.04f, {4, 8}, 0, .2f, 0, .5f, .2f},
    {.05f, {4, 8}, .1f, .3f, .05f, .25f, .35f}, {.05f, {4, 8}, .1f, .3f, .05f, .2f, .3f},
    {.04f, {4, 8}, 0, .2f, 0, .3f, .2f},       {.06f, {2, 4}, .2f, .6f, .2f, .1f, .2f},
    {.05f, {2, 4}, .1f, .4f, .1f, .1f, .15f},  {.05f, {4, 8}, .1f, .3f, .1f, .3f, .25f},
    {.03f, {4, 8}, 0, .1f, 0, .6f, .2f},       {.03f, {4, 8}, 0, .1f, 0, .5f, .2f},
    {.03f, {4, 8}, 0, .15f, 0, .6f, .2f},      {.02f, {2, 4}, 0, 0, 0, .9f, .1f},
    {.02f, {2, 4}, 0, 0, 0, .8f, .3f},         {.04f, {4, 8}, 0, .1f, .05f, .3f, .3f},
    {.06f, {4, 8}, .1f, .3f, .1f, .3f, .3f},  {.05f, {4, 8}, 0, .2f, 0, .4f, .2f},
    {.05f, {4, 8}, .1f, .3f, .05f, .25f, .35f},
    {.06f, {2, 4}, .1f, .4f, .1f, .2f, .2f},
    {.03f, {4, 8}, 0, .1f, 0, .5f, .2f},
    {.02f, {2, 4}, 0, 0, 0, .5f, .1f},
    {.05f, {4, 8}, .1f, .3f, .1f, .4f, .3f},
    {.04f, {4, 8}, 0, .2f, 0, .4f, .2f},
    {.04f, {4, 8}, .1f, .3f, .05f, .25f, .3f},
    {.05f, {4, 8}, .1f, .3f, .1f, .25f, .25f},
    {.03f, {4, 8}, 0, .1f, 0, .5f, .2f},
    {.02f, {2, 4}, 0, 0, 0, .8f, .1f},
    {.06f, {4, 8}, .1f, .3f, .1f, .2f, .3f},
    {.05f, {4, 8}, .1f, .3f, .05f, .25f, .35f},
    {.03f, {4, 8}, 0, .1f, 0, .5f, .2f},
    {.05f, {4, 8}, .1f, .3f, .1f, .3f, .25f},
    {.03f, {4, 8}, 0, .1f, 0, .6f, .2f},
    {.04f, {4, 8}, 0, .2f, 0, .5f, .2f},
    /* (CH 24: the hand's own channel: short loops, chopped; the lounge hardly, the launderette round and round) */
    {.1f, {1, 2}, .35f, .8f, .2f, .15f, .25f},
    {.03f, {4, 8}, 0, .15f, 0, .2f, .15f},
    {.09f, {1, 2}, .3f, .7f, .15f, .2f, .3f},
    {.08f, {2, 4}, .2f, .6f, .35f, .3f, .2f},
    {.09f, {2, 4}, 0, .2f, 0, .2f, .3f},
    {.06f, {2, 4}, .3f, .6f, .3f, .3f, .2f},};
ST_ROWS(PROD);
/* a fragment off the beat (of those caught), a kind: the songs' and the office's the most, the mall's and the
 * endings' the least; the song that stays none (as it was heard and kept) */
static const float OFFB[] = {
    0, .5f, .5f, .25f, .25f, .25f, .2f, .2f, .2f, .4f, .4f, .4f, .3f, .3f, .3f, .15f, .15f, .15f,
    .5f, .25f, .2f, .4f, .3f, .15f, .5f, .25f, .2f, .4f, .3f, .15f, .5f, .2f, .15f, .4f, .3f, .25f,
    .5f, .1f, .4f, .3f, .1f, .5f};
ST_ROWS(OFFB);
/* the programmes' hours: each hour a channel's kinds (1-6 as written, 7-12 night, 13-18 morning ..). Night: slower, a bigger and
 * darker room, the haze's heads, half time, the chords moved (the tonic to the sixth, most others a third below;
 * the second up to the fourth, so none lands on the seventh's), the brass and marimba softer; morning: a little less slowed, a smaller and brighter room, the tonic
 * and the fourth exchanged, the line on the vibraphone; the broadcast's end: far and dull, the kick gone, caught and
 * chopped more; the rerun, after it: the records as written again (their songs the same), off a worn tape, a little
 * slow and dull, the hats and the cymbals down, caught and muffled more (the wear's own below). r: the slowing (times); wet, heads, swing: added; dist, lp (a fragment's chance), loop, chop, muf,
 * lvl: times; the drums' levels (0: gone); deg: the chords' degrees mapped */
typedef struct {
    float r, wet, dist, heads, swing, lp, loop, chop, muf, lvl;
    float kick, snare, hat, crash;
    int8_t deg[7], key;
} hour_t;
static const hour_t HOUR[NC_NHOUR] = {
    {1, 0, 1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, {0, 1, 2, 3, 4, 5, 6}, 0},
    {.9f, .12f, .65f, .1f, .03f, 1, 1.2f, 1, 1.5f, .92f, .85f, .75f, .55f, 0, {5, 3, 0, 1, 2, 3, 4}, -2},
    {1.07f, -.06f, 1.4f, -.1f, -.02f, .8f, .8f, .8f, .5f, 1, 1, .9f, 1, .8f, {3, 1, 2, 0, 4, 5, 6}, 1},
    {.95f, .05f, .5f, .1f, 0, 2, 1.3f, 1.5f, 1.2f, 1, 0, .85f, .7f, .6f, {0, 1, 2, 3, 4, 5, 6}, -1},
    {.97f, 0, .62f, 0, 0, 1.4f, 1, 1, 1.4f, 1, 1, 1, .8f, .8f, {0, 1, 2, 3, 4, 5, 6}, 0},
};
static int hour;                                 /* the programme's (0: as written) */
static uint32_t cm_end;                          /* the morning: a commercial plays until (0: none) */
static uint8_t cm_had;                           /* (this gap has had one) */
static uint32_t card_until;                      /* the broadcast's end, tuned in: the test card until (0: none) */
static uint32_t first_until;                     /* tuned in, something first: the record from (0: nothing first) */
static uint8_t cm_id;                            /* (what plays: 0 a commercial, 1 the night's station name, 2 the
                                                  * eye-catch's sting) */
static float jb_g = 0.9f;                        /* the set's sounds' level (a commercial's: as a record's) */
#define JB_LP_HZ 2100.0f                         /* the set's speaker: its highs taken down after its band (two
                                                  * poles; its bells were sharp beside the records) */
#define JB_MAKEUP 1.12f                          /* (its level made up for what that takes: 1 dB, as loud as it was
                                                  * for the most of them, the sharpest a little under) */
static float jb_k, jb_l1, jb_l2;
static float cm_g;                               /* (the level it takes when the commercial begins) */
static uint32_t cm_from;                         /* when it begins: the set's speaker widens then, not before (a
                                                  * jingle's fragment before it stays as it was) */
static uint8_t cm_on;
static float jb_g0, jb_down;                     /* the set's level at the chunk's start; going down by (a sample),
                                                  * back to a jingle's after a commercial (0: not going) */
static uint32_t weak_at, weak_len;               /* the broadcast's end: the signal weak from, for (0: none) */
static float weak, weak0;                        /* how weak now, 0..1; at the chunk's start */
static float rf_ph[2];                           /* (the radio falling asleep) its station's swells, turns */
volatile float nc_weak;
volatile uint32_t nc_weaks;
/* the hours' records may take a progression of these instead of their kind's own (the kinds that walk through four
 * chords; not the vamp, the dialogs' or the climbing graph's): falling, the turnaround, the fifties', from the sixth,
 * from the fourth, rising */
static const int8_t PX[6][4] = {{3, 2, 1, 0}, {1, 4, 2, 5}, {0, 5, 3, 4}, {5, 3, 0, 4}, {3, 0, 4, 5}, {1, 2, 3, 4}};
#define PX_KINDS (1u << 0 | 1u << 1 | 1u << 3 | 1u << 6 | 1u << 7 | 1u << 8 | 1u << 9 | 7u << ST_ECHO_SUNG | 3u << ST_END_CHOIR | 1u << ST_DRIVE | 1u << ST_ROOF | 1u << ST_REV | 1u << ST_DREAM | 1u << ST_FOUNT | 1u << ST_DESK | 1u << ST_WALL | 1u << ST_SEATS | 1u << ST_KARAOKE | 1u << ST_WALTZ)
                                                  /* song, water, haze, mall, escalator, elevator, the company, the
                                                  * echoes, the choir, the radio, the highway, the roof, the
                                                  * reversed echoes */
static style_t st_x;                             /* a style at its hour */
static prod_t pd_x;
static const prod_t *pd_cur = &PROD[0];
static float g_lvl = 1.0f;
static float g_trim = 1.0f, t_trim = 1.0f;          /* the programme's own level (LVT), going to */
static const style_t *st_cur = &STYLE[0];
static int st_kind;

typedef struct {
    float r;                                     /* how slow it is played: its own, kept (a record is not retuned) */
    int key, tempo, nprog;
    int8_t prog[8];
    int8_t motif[16];                            /* pentatonic degrees, -1 rests */
    int8_t vs[2][10][4];                         /* the sung lines (0 the hook, 1 the verse): a syllable's start and
                                                  * length (eighths of two bars), its pentatonic degree, its vowel */
    uint8_t vn[2];
    uint8_t groove;                              /* (a song that stays) its sixteenths: bit 0 the verse's too, bit 1
                                                  * a shaker's (else the hats'), bit 2 the bass's (from the seed: no
                                                  * draw) */
    uint8_t bvow;                                /* (a song that stays) its backing voices' vowel (from the seed) */
    uint8_t gpat;                                /* (a song that stays) its guitar's (from the seed) */
} song_t;
static song_t song;
static uint32_t ct_sd;                           /* the record's seed (CH 24's own choices: none of the song's drawn) */
static void song_make(uint32_t seed, const style_t *st)
{
    int i, d, p;
    rng = seed * 2654435761u + 0x9E3779B9u;
    if (!rng)
        rng = 1;
    ct_sd = seed;
    song.groove = (uint8_t)((seed * 2246822519u + 0x165667B1u) >> 29);
    {
        static const uint8_t BV[4] = {2, 2, 1, 0};   /* oo (most), oh, ah */
        song.bvow = BV[(seed * 668265263u + 0x27D4EB2Fu) >> 30];
        song.gpat = (uint8_t)((seed * 374761393u + 0x7F4A7C15u) >> 31);
    }
    for (i = 0; i < 4; i++)
        rnd();
    song.key = 48 + irand(6);
    song.tempo = st->t0 + irand(st->t1 - st->t0);
    song.r = st->r0 + frand() * (st->r1 - st->r0);
    p = irand(st->nprog);
    song.nprog = st->progn[p];
    for (i = 0; i < 8; i++)
        song.prog[i] = st->progs[p][i];
    if (nc_as(hour)) {                           /* (the same draws: 1-3 exactly as they were; the rerun's, the
                                                  * records as written) */
        if ((uint64_t)PX_KINDS >> st_kind & 1u && frand() < 0.5f) {   /* (st_kind: set before, by tune_in) */
            int q = irand(6);
            song.nprog = 4;
            for (i = 0; i < 8; i++)
                song.prog[i] = PX[q][i & 3];
        }
        for (i = 0; i < 8; i++)
            song.prog[i] = HOUR[hour].deg[song.prog[i] % 7];
        if (st_kind == ST_DOME)                  /* (the planetarium comes home at no hour: the tonic the sixth) */
            for (i = 0; i < 8; i++)
                if (!song.prog[i])
                    song.prog[i] = 5;
        song.key += HOUR[hour].key;
    }
    d = 3 + irand(3);
    for (i = 0; i < 16; i++) {
        static const int8_t STEP[7] = {-2, -1, -1, 0, 1, 1, 2};
        if (frand() < 0.42f || i % 8 == 7) {
            song.motif[i] = -1;
            continue;
        }
        d += STEP[irand(7)];
        d = d < 0 ? 0 : d > 9 ? 9 : d;
        song.motif[i] = (int8_t)d;
    }
    {   /* the sung lines: the hook, a short figure sung twice (the second time it may end elsewhere); the verse, two
         * bars of shorter syllables with a breath in the middle. Each ends on a held note, then rests */
        static const int8_t LEN[6] = {1, 1, 1, 2, 2, 3};
        static const int8_t VW[20] = {0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 4, 4};
        int k;
        for (k = 0; k < 2; k++) {
            int pos = irand(2), n = 0, v = VW[irand(20)], want = k ? 6 + irand(4) : 3 + irand(3), half = 0;
            d = 4 + irand(3);
            while (n < want && n < 10) {
                int len = n == want - 1 ? 2 + irand(3) : LEN[irand(6)], lim = k ? 16 : 8;
                if (pos >= lim - 1)
                    break;
                if (k && !half && pos >= 6 && n >= want / 2) {   /* the verse's breath */
                    pos += 1 + irand(2);
                    half = 1;
                    if (pos >= lim - 1)
                        break;
                }
                if (pos + len > lim)
                    len = lim - pos;
                d += irand(5) - 2;
                d = d < 2 ? 2 : d > 8 ? 8 : d;
                if (frand() < 0.7f)
                    v = VW[irand(20)];          /* else the same vowel: the line goes on, a melisma */
                song.vs[k][n][0] = (int8_t)pos;
                song.vs[k][n][1] = (int8_t)len;
                song.vs[k][n][2] = (int8_t)d;
                song.vs[k][n][3] = (int8_t)v;
                n++;
                pos += len;
            }
            if (!k) {                            /* the hook: the same figure again, its end maybe elsewhere */
                int m = n;
                for (i = 0; i < m && n < 10; i++, n++) {
                    song.vs[0][n][0] = (int8_t)(song.vs[0][i][0] + 8);
                    song.vs[0][n][1] = song.vs[0][i][1];
                    song.vs[0][n][2] = song.vs[0][i][2];
                    song.vs[0][n][3] = song.vs[0][i][3];
                }
                if (n > m && frand() < 0.6f)
                    song.vs[0][n - 1][2] = (int8_t)(song.vs[0][n - 1][2] > 3 ? song.vs[0][n - 1][2] - 2 :
                                                    song.vs[0][n - 1][2] + 2);
            }
            song.vn[k] = (uint8_t)n;
        }
    }
}

static volatile float S[4] = {0.4f, 0.4f, 0.4f, 0.4f};
/* the pages' settings: P as the UI set them (the loops and the fragments read these), Q the sound's, following */
const float nc_param_def[NC_NPARAM] = {0.3f, 0.6f, 0.35f, 0.5f, 0.5f, 0.6f, 0.5f, 0.5f,
                                       0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f,
                                       0.0f, 0.5f, 0.5f, 0.5f};
static volatile float P[NC_NPARAM];
static float Q[NC_NPARAM];
static float pmul(float v, float top)            /* 0..1: none .. as it was (the middle, exactly) .. top times */
{
    return v < 0.5f ? 2.0f * v : 1.0f + (top - 1.0f) * 2.0f * (v - 0.5f);
}
static float rate_now(void)                      /* the record's speed (the hidden state's sink, then SLOW's) */
{
    float r = fm_clampf(song.r * (1.0f + (0.4f - S[0]) * 0.25f), 0.45f, 0.97f), v = P[NC_P_SLOW];
    if (v != 0.5f)
        r = fm_clampf(r * (v < 0.5f ? 1.0f + (0.5f - v) * 0.4f : 1.0f - (v - 0.5f) * 0.4f), 0.38f, 0.99f);
    return r;
}
static uint32_t now, next_bar, linger_plan;      /* samples; the last planned fragment's end */
static int intro_bar;                            /* no loop nor fragment of the hand's own before this bar (the
                                                  * record's start heard as it is) */
static int bar, playing_ok = 1;
static volatile int rec_downs, rec_catches, rec_clears;   /* (UI) REC down; let go soon after (a catch); held (the
                                                  * section forgotten) */
static int rec_want;                             /* REC: a loop to start at the next bar it can */
volatile uint8_t nc_held;
static int lingering;
static float echo_t = 0.5f;
/* the tape's echo, a kind's: its delay (beats), how much comes round again, how much is heard. The same for all but
 * the room of echoes' (a moment's echoes are what it is) and the roof's (the wall across: a slap, off the beat) */
static const float ECHO_B[] = {1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1, 1.5f, .75f,
                               1.5f, 1.5f, 1.5f, 1.5f, 1.5f, .4f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f,
                               1.5f, 1.5f, 1.5f, 1.5f, 1.5f, 1.5f,
                               .75f, 1.5f, 1.5f, 1, 1.5f, .75f};
ST_ROWS(ECHO_B);
static const float ECHO_FB[] = {.28f, .28f, .28f, .28f, .28f, .28f, .28f, .28f, .28f, .28f, .28f, .28f, .55f, .5f, .6f,
                                .28f, .28f, .28f, .28f, .28f, .18f, .28f, .2f, .28f, .35f, .28f, .28f, .28f, .3f, .28f,
                                .28f, .28f, .28f, .28f, .35f, .28f,
                                .4f, .25f, .28f, .45f, .2f, .4f};
ST_ROWS(ECHO_FB);
static const float ECHO_RD[] = {.2f, .2f, .2f, .2f, .2f, .2f, .2f, .2f, .2f, .2f, .2f, .2f, .55f, .5f, .55f,
                                .2f, .2f, .2f, .2f, .2f, .3f, .2f, .1f, .2f, .3f, .2f, .2f, .2f, .2f, .2f,
                                .2f, .2f, .2f, .2f, .35f, .2f,
                                .28f, .15f, .2f, .35f, .14f, .32f};
ST_ROWS(ECHO_RD);
static float echo_fb = 0.28f, echo_rd = 0.2f;

/* the bar being written: its start, its beat (samples), the slowing, the chord's degree, the key */
static struct {
    uint32_t t0;
    float beat, r;
    int deg, key;
} c;
static int sp_deg;                               /* the chord heard this bar (its degree): c.deg's, or an
                                                  * arrangement's own (ARP spills it) */
static float sw(float b)                         /* the off eighths a little late */
{
    float x = b * 2.0f;
    return (x - (float)(int)x == 0.0f && ((int)x & 1)) ? b + st_cur->swing : b;
}
static uint32_t at(float beats) { return c.t0 + (uint32_t)(beats * c.beat); }
static void note(float b, int patch, int m, float len, float vel)   /* at beat b, len beats */
{
    if (hour == 1 && (patch == P_BRASS || patch == P_MAR)) {   /* night, softer: the brass on the piano, the marimba
                                                  * on the vibraphone (as loud as they were) */
        vel *= patch == P_BRASS ? 0.45f : 1.7f;
        patch = patch == P_BRASS ? P_EP : P_VIB;
    } else if (hour == 2 && patch == P_LEAD) {   /* morning: the line on the vibraphone */
        vel *= 1.07f;
        patch = P_VIB;
    }
    ev_add(at(b), K_NOTE, patch, m, (uint32_t)(len * c.beat), vel, c.r, 0);
}
static void drum(float b, int kind, int p, float vel, float late)   /* late: seconds after the beat, unslowed */
{
    if (hour == 1) {                             /* night: half time (the backbeat on the third beat only, the kick
                                                  * at the bar's start and after it, the hats on the beats) */
        int back = kind == K_SNARE || (kind == K_HIT && (p == H_CLAP || p == H_CLAP2 || p == H_RIM));
        if (back && b >= 0.75f && b < 1.75f)
            return;
        if (back && b >= 2.75f && b < 3.75f)
            b -= 1.0f;
        if (kind == K_KICK && b > 0.1f && b < 2.4f)
            return;
        if (kind == K_HIT && (p == H_HAT || p == H_SHAKER || p == H_BRUSH || p == H_OPEN || p == H_RIDE) && b - (float)(int)b > 0.01f)
            return;
        if (kind == K_HIT && p == H_BRUSH && b >= 0.75f) {   /* brushes on the beats: the second and third gone,
                                                  * the fourth's to the third (its backbeat) */
            if (b < 2.75f)
                return;
            b -= 1.0f;
        }
    }
    if (hour) {                                  /* the hour's drums */
        const hour_t *h = &HOUR[hour];
        vel *= kind == K_KICK ? h->kick : kind == K_SNARE ? h->snare : kind != K_HIT ? 1.0f :
               p == H_CRASH ? h->crash : p == H_HAT || p == H_SHAKER || p == H_OPEN || p == H_RIDE ? h->hat : 1.0f;
        if (vel <= 0.0f)
            return;
    }
    ev_add(at(b) + (uint32_t)(late / c.r * SR), kind, p, 0, 0, vel, c.r, 0);
}
static void lead(int patch, int base, float vel)  /* the song's two-bar motif */
{
    int half = (bar % 2) * 8, i;
    for (i = 0; i < 8; i++) {
        int d = song.motif[half + i], k = 1;
        if (d < 0)
            continue;
        while (i + k < 8 && song.motif[half + i + k] < 0 && k < 3)
            k++;
        note(sw(0.5f * (float)i), patch, base + PENT[d % 5] + 12 * (d / 5), (float)k * 0.5f * 0.95f, vel);
    }
}

static int vox_upto = 16;                        /* (sung only to this eighth: the room of echoes' moment) */
static void vox(int k, int base, float vel)      /* this bar of a sung line (0 the hook, 1 the verse) */
{
    int half = (bar % 2) * 8, i;
    for (i = 0; i < song.vn[k]; i++) {
        const int8_t *y = song.vs[k][i];
        int d = y[2];
        if (y[0] < half || y[0] >= half + 8 || y[0] >= vox_upto)
            continue;
        int n0 = ev_n;
        ev_add(at(sw(0.5f * (float)(y[0] - half))), K_VOX, 0, base + PENT[d % 5] + 12 * (d / 5),
               (uint32_t)(0.5f * (float)y[1] * 0.97f * c.beat), vel, c.r, (uint32_t)y[3]);
        if (!k && vox_even && ev_n > n0) {       /* the chorus in thirds: a second voice a third under (in the
                                                  * scale), softer, singing the first's consonants */
            static const int8_t ST5[5] = {0, 1, 2, 4, 5};
            int st = ST5[d % 5] + 7 * (d / 5) - 2, h = SCALE[(st + 7) % 7] + 12 * ((st + 7) / 7 - 1);
            ev_add(at(sw(0.5f * (float)(y[0] - half))), K_VOX, 1, base + h,
                   (uint32_t)(0.5f * (float)y[1] * 0.97f * c.beat), vel * 0.5f, c.r,
                   (uint32_t)y[3] | (uint32_t)ev[ev_n - 1].sd << 8);
        }
    }
}
static int chorus(void) { return (bar / 8) & 1; }   /* eight bars a verse, eight a chorus */

static float sw16(float b)                       /* (a song that stays) the off eighths late, the sixteenths between
                                                  * them half as late */
{
    float x = b * 4.0f;
    if (x - (float)(int)x != 0.0f)
        return b;
    return (int)x % 4 == 2 ? b + st_cur->swing : (int)x & 1 ? b + 0.5f * st_cur->swing : b;
}
static int bk_near(int deg, int key, int want, int lo, int hi)   /* the chord's tone (its root, third, fifth or
                                                  * seventh) nearest want, in lo..hi */
{
    int k, o, best = lo, bd = 99;
    for (k = 0; k < 7; k += 2)
        for (o = -1; o <= 3; o++) {
            int m = key + tone(deg, k) + 12 * o, d = m > want ? m - want : want - m;
            if (m >= lo && m <= hi && d < bd) {
                bd = d;
                best = m;
            }
        }
    return best;
}
static void guitar(int deg, int key)            /* (a song that stays) the rhythm guitar's bar: its chops (the verse
                                                  * only those), the scratches between (the chorus) */
{
    static const uint8_t GP[2][16] = {
        {0, 0, 0, 1, 2, 0, 1, 0, 0, 0, 0, 1, 2, 0, 1, 0},   /* the backbeat chopped, a scratch before it and after */
        {0, 0, 2, 1, 0, 1, 2, 0, 0, 0, 2, 1, 0, 1, 2, 1},   /* the off eighths chopped, the scratches between */
    };
    int m[GT_N], i, k;
    uint32_t pk = 0;
    for (i = 0; i < GT_N; i++) {                 /* the chord, its root, third, fifth and seventh, low to high */
        int t = fold(key + tone(deg, 2 * i), 55, 70);
        for (k = i; k > 0 && m[k - 1] > t; k--)
            m[k] = m[k - 1];
        m[k] = t;
    }
    for (i = 0; i < GT_N; i++)
        pk |= (uint32_t)m[i] << (8 * i);
    for (i = 0; i < 16; i++) {
        int g = GP[song.gpat][i];
        if (hour == 1)                           /* (night: half time; a chop on the third beat only) */
            g = i == 8 ? 2 : 0;
        if (!g || (g == 1 && !chorus()) || (bar % 8 == 7 && i >= 12))   /* (the last beat: the snare's fill) */
            continue;
        ev_add(at(sw16(0.25f * (float)i)), K_GTR, g == 2, m[0], 0, g == 2 ? 0.9f : 0.5f, c.r, pk);
    }
}
static void arr_song(void)                       /* a song that stays: AOR, a quick one, slowed deep */
{
    static int bkm[2];
    static const float EPH[3][2] = {{0, 1.4f}, {1.5f, 0.9f}, {3, 0.9f}};
    static const float BP[6][3] = {{0, 0, .5f}, {.75f, 0, .2f}, {1.5f, 12, .4f}, {2.5f, 0, .4f}, {3, 7, .4f}, {3.5f, 12, .3f}};
    static const float BQ[8][4] = {{0, 0, .4f, 1}, {.75f, 0, .2f, .7f}, {1.5f, 12, .2f, .8f}, {1.75f, 0, .15f, .45f},
                                   {2.5f, 0, .4f, .9f}, {3, 7, .2f, .8f}, {3.25f, 7, .15f, .45f}, {3.5f, 12, .3f, .7f}};
    int ep[3], i, b, root, deg = c.deg, key = c.key, bq = song.groove >> 2 & 1, nb = bq ? 8 : 6;
    uint32_t sd;
    ep[0] = fold(key + 12 + tone(deg, 2), 57, 74);
    ep[1] = fold(key + 12 + tone(deg, 6), 57, 74);
    ep[2] = fold(key + 12 + tone(deg, 8), 57, 74);
    for (i = 0; i < 3; i++)
        for (b = 0; b < 3; b++)
            note(sw(EPH[i][0]), P_EP, ep[b], EPH[i][1], 0.9f + 0.2f * frand());
    note(0, P_PAD, fold(key + 12 + tone(deg, 4), 64, 82), 3.6f, 1);
    note(0, P_PAD, fold(key + 24 + tone(deg, 2), 64, 82), 3.6f, 1);
    root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (i = 0; i < nb; i++) {                   /* (some songs' bass in sixteenths: pushed, its ghosts) */
        int m = root + (int)(bq ? BQ[i][1] : BP[i][1]), nd = song.prog[(bar + 1) % song.nprog];
        if (i == nb - 1 && nd != deg) {          /* the last eighth walks into the next chord: a step under its root */
            int t = fold(key - 12 + tone(nd, 0), 33, 45);
            m = t - (SCALE[nd % 7] - SCALE[(nd + 6) % 7] + 12) % 12;
        }
        if (bq)
            note(sw16(BQ[i][0]), P_BASS, m, BQ[i][2], BQ[i][3]);
        else
            note(sw(BP[i][0]), P_BASS, m, BP[i][2], BP[i][0] - (float)(int)BP[i][0] > 0.0f ? 0.7f : 1.0f);
    }
    drum(0, K_KICK, 0, 0.8f, 0);
    drum(2.5f, K_KICK, 0, 0.8f, 0);
    drum(1, K_SNARE, 0, 1, 0);
    drum(3, K_SNARE, 0, 1, 0);
    for (i = 0; i < 8; i++)
        if (bar % 8 != 7 || i < 6)
            drum(sw(0.5f * (float)i), K_HIT, H_HAT, i & 1 ? 0.5f : 0.8f, 0);
    if (chorus() || (song.groove & 1)) {         /* the sixteenths between, soft: a quick song's, slowed (the chorus
                                                  * always; the verse in some songs) */
        int sh = song.groove >> 1 & 1;
        for (i = 0; i < 8; i++)
            if (bar % 8 != 7 || i < 6)
                drum(sw16(0.25f + 0.5f * (float)i), K_HIT, sh ? H_SHAKER : H_HAT, sh ? 0.55f : 0.3f, 0);
    }
    if (bar % 8 == 7) {                          /* into the next section: the snare's last beat in sixteenths */
        static const float FB[3] = {3.25f, 3.5f, 3.75f}, FV[3] = {.5f, .65f, .85f};
        for (i = 0; i < 3; i++)
            drum(FB[i], K_HIT, H_SNARE, FV[i], 0);
        drum(3.0f, K_KICK, 0, 0.6f, 0);       /* (on the beat: at 3.5 the next bar's cut it still sounding) */
    }
    if (bar % 8 == 0)                            /* a cymbal at a section's start */
        drum(0, K_HIT, H_CRASH, 1, 0);
    sd = ev_sd;                                  /* (the guitar's and the backing voices' chances their own: the rest
                                                  * of the bar's, as before they came) */
    ev_sd = (uint32_t)bar * 2654435761u + 0x5BD1E995u;
    guitar(deg, key);
    if (chorus()) {                              /* the backing voices: the chord held, each to its nearest tone (they
                                                  * glide to it), in again at the chorus's start; a breath before the
                                                  * verse */
        if (bar % 8 == 0) {
            bkm[0] = 70;
            bkm[1] = 64;
        }
        bkm[0] = bk_near(deg, key, bkm[0], 62, 76);
        bkm[1] = bk_near(deg, key, bkm[1], 57, bkm[0] - 3);
        for (i = 0; i < 2; i++)
            ev_add(at(0), K_VOX, 2 + i, bkm[i], (uint32_t)((bar % 8 == 7 ? 3.4f : 4.1f) * c.beat),
                   i ? 0.24f : 0.28f, c.r, (uint32_t)song.bvow | 4u << 8);   /* (4: no consonant) */
    }
    ev_sd = sd;
    if (chorus())                                /* (sung where a woman sings, as written: slowed, lower) */
        vox(0, key, 1);
    else if (bar % 4 < 2)
        vox(1, key, 0.9f);
    else
        lead(P_LEAD, key + 12, 1);
    if (bar % 8 == 7 && frand() < 0.6f)
        note(3, P_BELL, fold(key + 24 + tone(deg, 4), 76, 90), 2, 1);
}
static void guide(int k, int base, float vel)    /* (karaoke) this bar of the sung line, on the guide's soft lead where
                                                  * the voice would be */
{
    int half = (bar % 2) * 8, i;
    for (i = 0; i < song.vn[k]; i++) {
        const int8_t *y = song.vs[k][i];
        int d = y[2];
        if (y[0] < half || y[0] >= half + 8)
            continue;
        note(sw(0.5f * (float)(y[0] - half)), P_LEAD, base + PENT[d % 5] + 12 * (d / 5), 0.5f * (float)y[1] * 0.9f, vel);
    }
}
static void arr_karaoke(void)                    /* karaoke with no one singing: a ballad's backing as a machine plays
                                                  * it (the piano's chord on one and three, strings held, the bass on
                                                  * the beats, plain drums), the singer's line on a soft lead */
{
    int ep[3], i, b, root, deg = c.deg, key = c.key, nd = song.prog[(bar + 1) % song.nprog];
    ep[0] = fold(key + 12 + tone(deg, 2), 57, 74);
    ep[1] = fold(key + 12 + tone(deg, 4), 57, 74);
    ep[2] = fold(key + 12 + tone(deg, 6), 57, 74);
    for (i = 0; i < 2; i++)
        for (b = 0; b < 3; b++)
            note(sw(2.0f * (float)i), P_EP, ep[b], 1.9f, 0.7f + 0.15f * frand());
    note(0, P_PAD, fold(key + 12 + tone(deg, 0), 60, 76), 3.8f, 0.75f);
    note(0, P_PAD, fold(key + 12 + tone(deg, 2), 64, 80), 3.8f, 0.75f);
    root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (i = 0; i < 4; i++)                      /* the bass: the root, the fifth on three */
        note(sw((float)i), P_BASS, i == 2 ? root + 7 : root, i == 3 && nd != deg ? 0.45f : 0.85f, i ? 0.75f : 1.0f);
    if (nd != deg) {                             /* (walking into the next chord: a step under its root) */
        int t = fold(key - 12 + tone(nd, 0), 33, 45);
        note(sw(3.5f), P_BASS, t - (SCALE[nd % 7] - SCALE[(nd + 6) % 7] + 12) % 12, 0.45f, 0.7f);
    }
    drum(0, K_KICK, 0, 0.75f, 0);
    drum(2, K_KICK, 0, 0.7f, 0);
    drum(1, K_SNARE, 0, 0.85f, 0);
    drum(3, K_SNARE, 0, 0.85f, 0);
    for (i = 0; i < 8; i++)
        if (bar % 8 != 7 || i < 6)
            drum(sw(0.5f * (float)i), K_HIT, H_HAT, i & 1 ? 0.24f : 0.44f, 0);
    if (chorus()) {                              /* (the chorus: a tambourine on two and four) */
        drum(1, K_HIT, H_SHAKER, 0.5f, 0);
        drum(3, K_HIT, H_SHAKER, 0.5f, 0);
    }
    if (bar % 8 == 7) {                          /* into the next section: the snare in eighths */
        drum(3.0f, K_HIT, H_SNARE, 0.55f, 0);
        drum(3.5f, K_HIT, H_SNARE, 0.75f, 0);
    }
    if (bar % 8 == 0)
        drum(0, K_HIT, H_CRASH, 0.8f, 0);
    if (chorus())                                /* the line where the voice would be: the hook, the verse, the motif
                                                  * between */
        guide(0, key + 12, 0.8f);
    else if (bar % 4 < 2)
        guide(1, key + 12, 0.75f);
    else
        lead(P_LEAD, key + 12, 0.7f);
}

static int wz_last;                              /* (the waltz's tune: its last note, where the motif rests) */
static int wz_deg(int i0, int i1)                /* the motif's first note from i0 to i1 (this bar's eighths) */
{
    int half = (bar % 2) * 8, i;
    for (i = i0; i <= i1; i++)
        if (song.motif[half + i] >= 0)
            return wz_last = song.motif[half + i];
    return wz_last;
}
static void wz_note(float b, int base, int d, float len)   /* a note of the waltz's tune: the soft lead, the
                                                  * vibraphone under it */
{
    note(b, P_LEAD, base + PENT[d % 5] + 12 * (d / 5), len, 0.75f);
    note(b, P_VIB, base + PENT[d % 5] + 12 * (d / 5), len, 0.3f);
}
static void arr_waltz(void)                      /* the waltz before closing: in each bar two of three (the bass on
                                                  * one, the piano's chord on two and three, brushes), strings held;
                                                  * the song's motif as a waltz's tune (a long note and a short; three
                                                  * steps and a long one) */
{
    const float W = 2.0f / 3.0f;
    int ch[3], i, w, deg = c.deg, key = c.key, root;
    for (i = 0; i < 3; i++)
        ch[i] = fold(key + 12 + tone(deg, 2 + 2 * i), 57, 74);
    root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (w = 0; w < 2; w++) {
        float t = 2.0f * (float)w;
        note(t, P_BASS2, w ? root + tone(deg, 4) - tone(deg, 0) : root, 1.2f, 1);
        for (i = 0; i < 3; i++) {
            note(t + W, P_EP, ch[i], W * 0.8f, 0.5f);
            note(t + 2.0f * W, P_EP, ch[i], W * 0.8f, 0.42f);
        }
        drum(t, K_HIT, H_BRUSH, 0.6f, 0);
        drum(t + W, K_HIT, H_BRUSH, 0.3f, 0);
        drum(t + 2.0f * W, K_HIT, H_BRUSH, 0.3f, 0);
    }
    note(0, P_PAD, fold(key + 12 + tone(deg, 0), 60, 76), 3.8f, 0.7f);
    note(0, P_PAD, fold(key + 12 + tone(deg, 4), 64, 80), 3.8f, 0.7f);
    if (bar % 2 == 0) {                          /* a long note and a short; then one held */
        wz_note(0, key + 12, wz_deg(0, 2), 2.0f * W * 0.95f);
        wz_note(2.0f * W, key + 12, wz_deg(3, 3), W * 0.9f);
        wz_note(2.0f, key + 12, wz_deg(4, 7), 3.0f * W * 0.95f);
    } else {                                     /* three steps; then one held */
        wz_note(0, key + 12, wz_deg(0, 1), W * 0.9f);
        wz_note(W, key + 12, wz_deg(2, 2), W * 0.9f);
        wz_note(2.0f * W, key + 12, wz_deg(3, 3), W * 0.9f);
        wz_note(2.0f, key + 12, wz_deg(4, 7), 3.0f * W * 0.95f);
    }
}

static void arr_dome(void)                       /* the planetarium before dawn: strings held, swelling over eight
                                                  * bars as the dawn comes up the dome, and back (it does not come);
                                                  * the electric piano's chord rising and falling in eighths; the bass
                                                  * held; the tune now and then on the soft lead. Never the home chord */
{
    static const int8_t ARP[8] = {0, 2, 4, 7, 9, 7, 4, 2};
    int i, deg = c.deg, key = c.key;
    float sv = 0.5f + 0.045f * (float)(bar % 8);
    note(0, P_PAD, fold(key + 12 + tone(deg, 2), 60, 77), 3.9f, sv);
    note(0, P_PAD, fold(key + 12 + tone(deg, 4), 60, 77), 3.9f, sv);
    note(0, P_PAD, fold(key + 12 + tone(deg, 8), 64, 81), 3.9f, sv * 0.8f);
    note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 3.9f, 0.7f);
    for (i = 0; i < 8; i++)
        note(0.5f * (float)i, P_EP, fold(key + 12 + tone(deg, ARP[i]), 55, 79), 0.9f, i ? 0.3f : 0.42f);
    if (bar % 4 >= 2)
        lead(P_LEAD, key + 12, 0.5f);
}

static void arr_cctv(void)                       /* the night the security cameras show: the building's music playing to
                                                  * empty floors (the electric piano's chord ahead of the beat, the
                                                  * bass, a soft kick, brushes; the tune on the marimba now and then) */
{
    int i, deg = c.deg, key = c.key, root;
    note(0, P_PAD, fold(key + 12 + tone(deg, 2), 60, 77), 3.8f, 0.6f);
    note(0, P_PAD, fold(key + 12 + tone(deg, 4), 60, 77), 3.8f, 0.6f);
    for (i = 0; i < 3; i++) {
        int m = fold(key + 12 + tone(deg, 2 + 2 * i), 57, 74);
        note(0, P_EP, m, 1.2f, 0.45f);
        note(1.5f, P_EP, m, 1.6f, 0.4f);
    }
    root = fold(key - 12 + tone(deg, 0), 33, 45);
    note(0, P_BASS2, root, 1.4f, 0.9f);
    note(2.5f, P_BASS2, root + tone(deg, 4) - tone(deg, 0), 1.0f, 0.75f);
    drum(0, K_KICK, 0, 0.45f, 0);
    drum(2.5f, K_KICK, 0, 0.35f, 0);
    drum(1, K_HIT, H_BRUSH, 0.4f, 0);
    drum(3, K_HIT, H_BRUSH, 0.4f, 0);
    if (bar % 4 < 2)
        lead(P_MAR, key + 12, 0.55f);
}

static void arr_pool(void)                       /* the pool under the skylight: a radio's ballad by the water (the
                                                  * electric piano's chords, the bass, the tune on the vibraphone), and
                                                  * now and then a drop into the water (the marimba, far) */
{
    int i, deg = c.deg, key = c.key;
    for (i = 0; i < 3; i++) {
        int m = fold(key + 12 + tone(deg, 2 * i), 57, 74);
        note(0, P_EP, m, 1.9f, 0.5f);
        note(2, P_EP, m, 1.8f, 0.35f);
    }
    note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 3.5f, 0.6f);
    if (bar % 8 != 7)
        lead(P_VIB, key + 12, 0.7f);
    if (bar % 4 == 3)
        note(3.5f, P_MAR, key + 24 + PENT[(bar / 4) % 5], 0.3f, 0.35f);
}

static void arr_isle(void)                       /* the island in a CD-ROM: its tour's music (strings held, the marimba
                                                  * off the beats, the bass, the tune on the soft lead, the vibraphone
                                                  * going up the chord at each second bar's end) */
{
    int i, deg = c.deg, key = c.key;
    note(0, P_PAD, fold(key + 12 + tone(deg, 0), 60, 77), 3.8f, 0.7f);
    note(0, P_PAD, fold(key + 12 + tone(deg, 4), 60, 77), 3.8f, 0.7f);
    for (i = 0; i < 4; i++)
        note(0.5f + (float)i, P_MAR, fold(key + 12 + tone(deg, 2 * (i % 3)), 60, 76), 0.4f, 0.4f);
    note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 1.5f, 0.85f);
    note(2, P_BASS2, fold(key - 12 + tone(deg, 4), 33, 47), 1.5f, 0.7f);
    lead(P_LEAD, key + 12, 0.65f);
    if (bar % 2)
        for (i = 0; i < 4; i++)
            note(3.0f + 0.25f * (float)i, P_VIB, fold(key + 24 + tone(deg, 2 * i), 67, 86), 0.5f, 0.3f);
}

/* CH 24, the city: what a smooth record is, and what a hand does with one line of it. Its own harmony: a chord is a
 * root over the key and a kind (its four notes over the root, none the root itself: the bass has it), a bar may have
 * two; its progressions written out, eight bars each, with their dominants, their borrowed chords. The tunes: phrases
 * of two bars, written as a shape (when, how long, how high about), each note then the nearest that fits the chord
 * under it: a held one a note of the chord, a passing one of its scale. So a shape said again over other chords is
 * the same tune, elsewhere, and nothing held rubs */
enum { CQ_M9, CQ_69, CQ_MI9, CQ_MI11, CQ_13, CQ_ALT, CQ_SUS, CQ_HD, CQ_N };
static const int8_t CQ_T[CQ_N][4] = {{4, 7, 11, 14}, {4, 7, 9, 14}, {3, 7, 10, 14}, {3, 7, 10, 17},
                                     {4, 9, 10, 14}, {4, 8, 10, 15}, {5, 7, 10, 14}, {3, 6, 10, 12}};
#define B1(a) (1u << (a))
static const uint16_t CQ_HELD[CQ_N] = {           /* what a held note may be (bit n: n semitones over the root) */
    B1(2) | B1(4) | B1(7) | B1(9) | B1(11), B1(0) | B1(2) | B1(4) | B1(7) | B1(9),
    B1(0) | B1(2) | B1(3) | B1(7) | B1(10), B1(0) | B1(3) | B1(5) | B1(7) | B1(10),
    B1(2) | B1(4) | B1(7) | B1(9), B1(3) | B1(4) | B1(8) | B1(10), B1(0) | B1(2) | B1(5) | B1(7) | B1(9),
    B1(0) | B1(3) | B1(6) | B1(10)};
static const uint16_t CQ_PASS[CQ_N] = {           /* a passing one */
    B1(0) | B1(2) | B1(4) | B1(7) | B1(9) | B1(11), B1(0) | B1(2) | B1(4) | B1(7) | B1(9) | B1(11),
    B1(0) | B1(2) | B1(3) | B1(5) | B1(7) | B1(10), B1(0) | B1(3) | B1(5) | B1(7) | B1(10),
    B1(0) | B1(2) | B1(4) | B1(7) | B1(9) | B1(10), B1(0) | B1(1) | B1(3) | B1(4) | B1(6) | B1(8) | B1(10),
    B1(0) | B1(2) | B1(5) | B1(7) | B1(9) | B1(10), B1(0) | B1(3) | B1(5) | B1(6) | B1(8) | B1(10)};
#undef B1
#define CC(q, r) (uint8_t)(CQ_##q << 4 | (r))
#define QH 0xFF                                  /* (the bar's second half: the chord held) */
static const uint8_t CT_PG[][8][2] = {
    /* 0-4 as written: the fourth down to the second by way of the third, and into the fourth again */
    {{CC(M9, 5), QH}, {CC(13, 7), QH}, {CC(MI11, 4), QH}, {CC(MI9, 9), QH}, {CC(MI9, 2), QH}, {CC(SUS, 7), CC(13, 7)},
     {CC(M9, 0), QH}, {CC(MI9, 7), CC(13, 0)}},
    {{CC(M9, 5), QH}, {CC(ALT, 4), QH}, {CC(MI9, 9), QH}, {CC(MI9, 7), CC(13, 0)}, {CC(M9, 5), QH}, {CC(ALT, 4), QH},
     {CC(MI9, 9), QH}, {CC(MI9, 2), CC(SUS, 7)}},
    {{CC(M9, 0), QH}, {CC(MI9, 9), QH}, {CC(MI9, 2), QH}, {CC(SUS, 7), CC(ALT, 7)}, {CC(MI11, 4), QH}, {CC(ALT, 9), QH},
     {CC(MI9, 2), QH}, {CC(13, 1), QH}},
    {{CC(MI9, 9), QH}, {CC(MI9, 2), QH}, {CC(13, 7), QH}, {CC(M9, 0), QH}, {CC(M9, 5), QH}, {CC(HD, 11), QH},
     {CC(ALT, 4), QH}, {CC(MI9, 9), QH}},
    {{CC(M9, 5), QH}, {CC(MI9, 5), CC(13, 10)}, {CC(MI11, 4), QH}, {CC(ALT, 9), QH}, {CC(MI9, 2), QH}, {CC(SUS, 7), QH},
     {CC(69, 0), QH}, {CC(MI9, 7), CC(13, 0)}},
    /* 5, 6 night: about the sixth */
    {{CC(MI9, 9), QH}, {CC(M9, 5), QH}, {CC(HD, 11), CC(ALT, 4)}, {CC(MI9, 9), QH}, {CC(MI9, 2), QH}, {CC(MI9, 9), QH},
     {CC(M9, 5), QH}, {CC(ALT, 4), QH}},
    {{CC(MI9, 9), QH}, {CC(13, 2), QH}, {CC(MI9, 9), QH}, {CC(13, 2), QH}, {CC(M9, 5), QH}, {CC(MI11, 4), QH},
     {CC(MI9, 2), QH}, {CC(ALT, 4), QH}},
    /* 7, 8 morning: the tonic and the fourth */
    {{CC(M9, 0), QH}, {CC(M9, 5), QH}, {CC(M9, 0), QH}, {CC(M9, 5), QH}, {CC(MI9, 2), QH}, {CC(SUS, 7), QH},
     {CC(MI11, 4), QH}, {CC(MI9, 2), CC(SUS, 7)}},
    {{CC(M9, 5), QH}, {CC(SUS, 7), QH}, {CC(M9, 0), QH}, {CC(MI9, 9), QH}, {CC(M9, 5), QH}, {CC(SUS, 7), QH},
     {CC(69, 0), QH}, {CC(69, 0), QH}},
    /* 9-11 the other section: a third up, and home by its dominant; another way round; night's */
    {{CC(M9, 8), QH}, {CC(13, 10), QH}, {CC(M9, 3), QH}, {CC(MI9, 0), QH}, {CC(M9, 8), QH}, {CC(13, 10), QH},
     {CC(SUS, 7), QH}, {CC(ALT, 7), QH}},
    {{CC(MI9, 2), QH}, {CC(SUS, 7), CC(13, 7)}, {CC(MI11, 4), QH}, {CC(ALT, 9), QH}, {CC(MI9, 2), QH},
     {CC(MI9, 5), CC(13, 10)}, {CC(M9, 0), QH}, {CC(ALT, 7), QH}},
    {{CC(MI9, 2), QH}, {CC(MI9, 9), QH}, {CC(M9, 5), QH}, {CC(ALT, 4), QH}, {CC(MI9, 2), QH}, {CC(13, 2), QH},
     {CC(M9, 5), QH}, {CC(ALT, 4), QH}},
    /* 12-15 the launderette's: two bars each */
    {{CC(MI9, 2), QH}, {CC(MI9, 2), QH}, {CC(13, 7), QH}, {CC(13, 7), QH}, {CC(M9, 0), QH}, {CC(M9, 0), QH},
     {CC(ALT, 9), QH}, {CC(ALT, 9), QH}},
    {{CC(M9, 5), QH}, {CC(M9, 5), QH}, {CC(MI11, 4), QH}, {CC(MI11, 4), QH}, {CC(M9, 5), QH}, {CC(M9, 5), QH},
     {CC(MI9, 9), QH}, {CC(MI9, 9), QH}},
    {{CC(MI9, 9), QH}, {CC(MI9, 9), QH}, {CC(13, 2), QH}, {CC(13, 2), QH}, {CC(MI9, 9), QH}, {CC(MI9, 9), QH},
     {CC(M9, 5), QH}, {CC(ALT, 4), QH}},
    {{CC(M9, 5), QH}, {CC(M9, 5), QH}, {CC(13, 10), QH}, {CC(13, 10), QH}, {CC(MI11, 4), QH}, {CC(MI11, 4), QH},
     {CC(MI9, 9), QH}, {CC(MI9, 9), QH}},
    /* 16-18 the perfume's: fours, each left on what should go home; the last night's */
    {{CC(M9, 5), QH}, {CC(MI11, 4), CC(ALT, 9)}, {CC(MI9, 2), QH}, {CC(SUS, 7), QH}, {CC(M9, 5), QH}, {CC(MI9, 5), QH},
     {CC(MI9, 2), QH}, {CC(13, 1), QH}},
    {{CC(M9, 0), QH}, {CC(M9, 3), QH}, {CC(M9, 8), QH}, {CC(13, 1), QH}, {CC(M9, 0), QH}, {CC(MI9, 9), QH},
     {CC(MI9, 2), QH}, {CC(ALT, 7), QH}},
    {{CC(MI9, 9), QH}, {CC(M9, 5), QH}, {CC(MI9, 2), QH}, {CC(ALT, 4), QH}, {CC(MI9, 9), QH}, {CC(HD, 6), QH},
     {CC(M9, 5), QH}, {CC(ALT, 4), QH}},
    /* 19-21 the taxi's: a ballad's, always up to its dominant; the last night's */
    {{CC(M9, 0), QH}, {CC(HD, 11), CC(ALT, 4)}, {CC(MI9, 9), QH}, {CC(MI9, 7), CC(13, 0)}, {CC(M9, 5), QH},
     {CC(MI11, 4), CC(ALT, 9)}, {CC(MI9, 2), QH}, {CC(SUS, 7), QH}},
    {{CC(69, 0), QH}, {CC(MI9, 9), QH}, {CC(MI9, 2), QH}, {CC(13, 7), QH}, {CC(MI11, 4), QH}, {CC(MI9, 9), QH},
     {CC(M9, 5), CC(MI9, 5)}, {CC(SUS, 7), QH}},
    {{CC(MI9, 9), QH}, {CC(M9, 5), QH}, {CC(M9, 0), QH}, {CC(ALT, 4), QH}, {CC(MI9, 9), QH}, {CC(13, 2), QH},
     {CC(MI9, 2), QH}, {CC(ALT, 4), QH}},
};
#undef CC
/* which of them: a kind, at the hour (as written; night; morning), three for its first section, two for its other */
static const uint8_t CT_SEL[6][3][5] = {
    {{0, 1, 3, 9, 10}, {5, 6, 5, 11, 11}, {7, 8, 0, 10, 9}},        /* the platform */
    {{0, 2, 4, 9, 10}, {5, 6, 3, 11, 9}, {8, 7, 4, 10, 9}},         /* the lounge */
    {{19, 20, 2, 19, 20}, {21, 5, 21, 21, 21}, {20, 19, 8, 20, 19}},   /* the taxi */
    {{16, 17, 17, 16, 17}, {18, 18, 18, 18, 18}, {17, 16, 17, 17, 16}},   /* the perfume */
    {{12, 13, 15, 13, 15}, {14, 14, 13, 14, 14}, {13, 15, 12, 13, 13}},   /* the launderette */
    {{4, 2, 3, 10, 0}, {5, 21, 6, 11, 11}, {8, 7, 20, 0, 10}},      /* the answering machine */
};

/* the phrases: each note's start and length (sixteenths of two bars), its height (semitones over the tune's lowest) */
enum { FS_HOOK = 0, FS_ANS = 5, FS_END = 8, FS_HIGH = 10, FS_REPLY = 12, FV_LINE = 13, FV_UP = 16, FV_END = 17,
       FV_HOOK = 18, F_VIB = 19 };
typedef struct {
    uint8_t n, e[10][3];
} ct_ph_t;
static const ct_ph_t CT_PH[] = {
    /* the saxophone's hooks */
    {8, {{0, 3, 9}, {3, 3, 12}, {6, 2, 14}, {8, 6, 12}, {14, 1, 9}, {15, 1, 7}, {16, 10, 9}, {29, 3, 5}}},
    {7, {{0, 2, 5}, {2, 2, 7}, {4, 8, 12}, {12, 2, 14}, {14, 2, 12}, {16, 6, 9}, {22, 8, 5}}},
    {9, {{0, 2, 16}, {2, 2, 17}, {4, 2, 16}, {6, 3, 12}, {9, 3, 9}, {12, 4, 12}, {16, 3, 9}, {19, 3, 7}, {22, 7, 4}}},
    {9, {{0, 2, 7}, {2, 1, 9}, {3, 3, 12}, {6, 1, 9}, {7, 3, 12}, {10, 4, 14}, {16, 2, 12}, {18, 1, 9}, {19, 9, 7}}},
    {8, {{0, 2, 12}, {3, 3, 12}, {6, 4, 14}, {10, 2, 12}, {14, 8, 9}, {24, 2, 7}, {26, 2, 9}, {28, 3, 12}}},
    /* what answers them: down; down, shorter; a run up to a held one */
    {6, {{2, 2, 12}, {4, 3, 9}, {7, 1, 7}, {8, 5, 5}, {14, 2, 7}, {16, 11, 4}}},
    {5, {{4, 2, 14}, {6, 2, 12}, {8, 3, 9}, {11, 3, 7}, {14, 11, 9}}},
    {9, {{8, 1, 4}, {9, 1, 5}, {10, 1, 7}, {11, 1, 9}, {12, 2, 12}, {14, 10, 16}, {24, 2, 14}, {26, 2, 12}, {28, 3, 9}}},
    /* their ends */
    {5, {{0, 2, 9}, {2, 2, 7}, {4, 4, 9}, {8, 2, 5}, {10, 14, 7}}},
    {5, {{0, 3, 14}, {3, 3, 12}, {6, 3, 9}, {9, 3, 7}, {12, 14, 9}}},
    /* the other section's, high */
    {7, {{0, 10, 17}, {10, 2, 16}, {12, 2, 14}, {14, 8, 16}, {24, 2, 14}, {26, 2, 12}, {28, 3, 14}}},
    {8, {{2, 2, 14}, {4, 2, 16}, {6, 6, 19}, {14, 2, 16}, {16, 8, 14}, {26, 1, 9}, {27, 1, 12}, {28, 3, 14}}},
    /* a reply in one bar (either of the two) */
    {6, {{8, 2, 9}, {10, 2, 12}, {12, 4, 14}, {24, 2, 14}, {26, 2, 12}, {28, 4, 9}}},
    /* the singer's lines; up to the chorus; an end; the chorus's */
    {8, {{0, 3, 5}, {3, 3, 7}, {6, 4, 9}, {10, 2, 7}, {12, 6, 5}, {20, 2, 4}, {22, 2, 5}, {24, 6, 7}}},
    {7, {{2, 2, 9}, {4, 2, 9}, {6, 2, 12}, {8, 6, 9}, {16, 2, 7}, {18, 2, 5}, {20, 8, 4}}},
    {5, {{4, 2, 4}, {6, 2, 5}, {8, 4, 7}, {12, 2, 9}, {14, 10, 7}}},
    {6, {{0, 2, 5}, {2, 2, 7}, {4, 2, 9}, {6, 6, 12}, {14, 2, 9}, {16, 10, 10}}},
    {4, {{2, 4, 9}, {6, 2, 7}, {8, 2, 5}, {10, 12, 4}}},
    {7, {{0, 6, 12}, {6, 2, 11}, {8, 4, 9}, {12, 2, 7}, {14, 6, 9}, {22, 2, 7}, {24, 6, 5}}},
    /* the launderette's vibraphone: a turn, the same each bar */
    {8, {{0, 3, 12}, {3, 3, 9}, {6, 4, 14}, {11, 3, 9}, {16, 3, 12}, {19, 3, 9}, {22, 4, 16}, {27, 3, 12}}},
};
static struct {
    int pos, b;                                  /* the bar in the form; its other section */
    float mid;                                   /* the piano's middle (a record slowed more is written higher: half
                                                  * of what it sinks) */
} ct;
static uint32_t ct_mix(uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ x >> 16;
}
static int ct_pick(int what, int n)              /* the record's choice of n */
{
    return (int)(ct_mix(ct_sd * 2654435761u + (uint32_t)what * 40503u) % (uint32_t)n);
}
static float ct_rnd(int i)                       /* this bar's chance, the i-th */
{
    return (float)(ct_mix(ct_sd * 2654435761u ^ (uint32_t)(bar * 977 + i * 131071)) >> 8) * (1.0f / 16777216.0f);
}
static void ct_begin(int pos, int b)             /* the bar: where in the form, which section */
{
    float x = 1.0f / song.r;
    int o = 0;
    ct.pos = pos;
    ct.b = b;
    while (x > 1.0595f) {                        /* (semitones it sinks) */
        x *= 0.94387f;
        o++;
    }
    ct.mid = 64.5f + 0.5f * (float)o;
}
static uint8_t ct_chd(int pos, int b, int q)     /* the chord at a sixteenth of a bar (a next bar's: q from 16) */
{
    const uint8_t *e;
    int k = st_kind - ST_PLATFORM, h = nc_as(hour);
    pos += q / 16;
    e = CT_PG[CT_SEL[k][h == 1 ? 1 : h == 2 ? 2 : 0][b ? 3 + ct_pick(2, 2) : ct_pick(1, 3)]][pos & 7];
    return q % 16 >= 8 && e[1] != QH ? e[1] : e[0];
}
static int ct_two(void)                          /* this bar has two */
{
    return ct_chd(ct.pos, ct.b, 0) != ct_chd(ct.pos, ct.b, 8);
}
static void ct_voices(uint8_t ch, int *m)        /* the chord on the piano: its four notes, low to high, turned so
                                                  * they lie about the same place whatever the chord (each voice a
                                                  * step or none from one to the next); no semitone on top */
{
    int s[4], i, j, k, t;
    float best = 1e9f;
    for (i = 0; i < 4; i++) {
        t = CQ_T[ch >> 4][i] % 12;
        for (j = i; j > 0 && s[j - 1] > t; j--)
            s[j] = s[j - 1];
        s[j] = t;
    }
    for (k = 0; k < 4; k++)
        for (j = 0; j < 3; j++) {
            int v[4], base = c.key + (ch & 15) + 12 * (j - (c.key + (ch & 15) > 59));
            float x = 0.0f;
            for (i = 0; i < 4; i++) {
                v[i] = base + s[(k + i) % 4] + 12 * ((k + i) / 4);
                x += 0.25f * (float)v[i];
            }
            x = fm_fabsf(x - ct.mid) + (v[3] - v[2] == 1 ? 4.0f : 0.0f) + (v[1] - v[0] == 1 ? 1.5f : 0.0f);
            if (x < best) {
                best = x;
                for (i = 0; i < 4; i++)
                    m[i] = v[i];
            }
        }
}
static float ct_t(int q)                         /* a sixteenth's place in beats: the odd ones late */
{
    return 0.25f * (float)q + (q & 1 ? 0.5f * st_cur->swing : 0.0f);
}
static void ct_note(int q, int patch, int m, float len, float vel, uint32_t art, float late)   /* len: beats; late: s */
{
    if (hour == 2 && patch == P_SAX) {           /* (morning: the line on the vibraphone, as note()'s) */
        patch = P_VIB;
        art = 0;
        len = fm_maxf(0.1f, len - 0.08f);        /* (each let go before the next: struck, not blown on) */
    }
    ev_add(at(ct_t(q)) + (uint32_t)(late / c.r * SR), K_NOTE, patch, m, (uint32_t)(len * c.beat), vel, c.r, art);
}
static void ct_ep(int q, int l, uint8_t ch, int up, float vel)   /* the electric piano's: rolled a little, its top
                                                  * and bottom over the middle */
{
    static const float V[4] = {0.9f, 0.76f, 0.8f, 1.0f};
    int m[4], i;
    float len = ct_t(q + l) - ct_t(q) - 0.06f;
    ct_voices(ch, m);
    for (i = 0; i < 4; i++)
        ct_note(q, P_KEYS, m[i] + up, len, vel * V[i] * (0.95f + 0.1f * ct_rnd(q * 4 + i)), 0,
                (float)i * (q ? 0.003f : 0.006f) + 0.004f * ct_rnd(300 + q));
}
static void ct_comp(const uint8_t p[4][3], float vel, int into)   /* a bar of its chords: each start, length,
                                                  * strength (percent); a bar of two chords struck at each; into: the
                                                  * next one's, a semitone over it, just before it */
{
    uint8_t nx = ct_chd(ct.pos, ct.b, 16), ch = ct_chd(ct.pos, ct.b, 8);
    int i;
    if (ct_two()) {
        ct_ep(0, 7, ct_chd(ct.pos, ct.b, 0), 0, vel);
        ct_ep(8, 6, ch, 0, vel * 0.86f);
    } else
        for (i = 0; i < 4 && p[i][2]; i++)
            ct_ep(p[i][0], into && nx != ch && p[i][0] + p[i][1] > 14 ? 14 - p[i][0] : p[i][1], ch, 0,
                  vel * 0.01f * (float)p[i][2]);
    if (into && nx != ch)
        ct_ep(14, 2, nx, 1, vel * 0.66f);
}
/* the fretless: a bar's notes: start, length, which (the root, the fifth, the octave, the seventh or the sixth; into
 * the next chord), strength (percent) */
enum { BR, BF, BO, BS, BN };
typedef struct {
    uint8_t e[7][4];
} ct_bs_t;
static const ct_bs_t CT_BS[] = {
    {{{0, 6, BR, 100}, {6, 1, BR, 42}, {7, 3, BF, 72}, {10, 3, BO, 78}, {14, 2, BN, 74}}},   /* 0-3 the lounge's */
    {{{0, 3, BR, 100}, {3, 1, BR, 46}, {6, 5, BR, 86}, {12, 2, BS, 70}, {14, 2, BN, 76}}},
    {{{0, 7, BR, 100}, {8, 2, BO, 74}, {10, 3, BF, 72}, {14, 2, BN, 74}}},
    {{{0, 5, BR, 100}, {6, 2, BO, 70}, {8, 2, BS, 72}, {10, 2, BF, 74}, {12, 2, BR, 78}, {14, 2, BN, 80}}},
    {{{0, 3, BR, 100}, {3, 2, BO, 64}, {6, 4, BR, 88}, {10, 3, BF, 78}, {14, 2, BN, 80}}},   /* 4-7 the platform's */
    {{{0, 3, BR, 100}, {3, 1, BR, 44}, {4, 2, BO, 66}, {7, 3, BR, 84}, {10, 3, BO, 80}, {13, 1, BF, 50}, {14, 2, BN, 80}}},
    {{{0, 3, BR, 100}, {3, 2, BO, 64}, {6, 4, BR, 88}, {10, 2, BS, 74}, {12, 2, BF, 74}, {14, 2, BN, 82}}},
    {{{0, 5, BR, 100}, {6, 1, BR, 46}, {7, 3, BO, 80}, {11, 2, BF, 74}, {14, 2, BN, 80}}},
    {{{0, 10, BR, 100}, {10, 3, BF, 64}, {14, 2, BN, 66}}},      /* 8, 9 a ballad's */
    {{{0, 7, BR, 100}, {7, 1, BR, 40}, {8, 5, BO, 70}, {14, 2, BN, 70}}},
    {{{0, 3, BR, 100}, {3, 2, BR, 62}, {6, 4, BF, 82}, {11, 2, BO, 70}, {14, 2, BF, 62}}},   /* 10 the launderette's */
    {{{0, 6, BR, 100}, {8, 5, BR, 90}, {14, 2, BN, 74}}},        /* 11 a bar of two chords */
};
static void ct_bass(int pat, float vel)
{
    const ct_bs_t *p = &CT_BS[ct_two() && pat != 10 ? 11 : pat];
    int i, lo = (int)(2.0f * (ct.mid - 64.5f)) + 32, root, last = 0;   /* (no lower, heard, than 49 Hz) */
    for (i = 0; i < 7 && p->e[i][3]; i++) {
        const uint8_t *e = p->e[i];
        uint8_t ch = ct_chd(ct.pos, ct.b, e[0]);
        int q7 = ch >> 4, m, fifth = q7 == CQ_HD ? 6 : q7 == CQ_ALT ? 8 : 7;
        uint32_t art = 3;
        root = fold(c.key + (ch & 15) - 12, lo, lo + 11);
        m = root;
        if (e[2] == BF)
            m = root + fifth - (root + fifth > lo + 14 ? 12 : 0);
        else if (e[2] == BO)
            m = root + 12;
        else if (e[2] == BS)                     /* (under the octave: the seventh, a sixth where it is bright) */
            m = root + (q7 == CQ_M9 || q7 == CQ_69 ? 9 : 10);
        else if (e[2] == BN) {                   /* (from a semitone over or under, or its fifth; it stays: this one's) */
            uint8_t nx = ct_chd(ct.pos, ct.b, 16);
            int nr = fold(c.key + (nx & 15) - 12, lo, lo + 11);
            m = nx == ch ? root + fifth - (root + fifth > lo + 14 ? 12 : 0) : nr + (nr > root || ct_rnd(40) < 0.3f ? -1 : 1);
        }
        if (i == 0)
            art = ct_rnd(41) < 0.35f ? 18 : 6;   /* (slid into) */
        else if (e[1] >= 4)
            art = 12;
        if (i && last == e[0] && e[2] == BO)     /* (up the string, not struck) */
            art = ART_LEG;
        last = e[0] + e[1];
        ct_note(e[0], P_FRET, m, ct_t(last) - ct_t(e[0]) - (e[1] < 2 ? 0.1f : 0.03f), vel * 0.01f * (float)e[3], art,
                0.003f * ct_rnd(50 + i));
    }
}
static int ct_arp(int i)                         /* (ARP) the bar's chord's i-th note, over the key */
{
    uint8_t ch = ct_chd(ct.pos, ct.b, 0);
    return (ch & 15) + CQ_T[ch >> 4][i];
}
static int ct_fit(uint8_t ch, int want, int held, int prev, int dir)   /* the nearest to want that fits; not the last
                                                  * one again where the shape moves */
{
    uint16_t mask = held ? CQ_HELD[ch >> 4] : CQ_PASS[ch >> 4];
    int d, s, root = c.key + (ch & 15);
    for (d = 0; d < 8; d++)
        for (s = 0; s < 2; s++) {
            int m = want + ((s == 0) == (dir >= 0) ? d : -d);
            if ((mask >> ((m - root + 120) % 12) & 1) && !(dir && m == prev))
                return m;
        }
    return want;
}
#define CT_VOX 99
static void ct_say(int who, int ph, int half, int to, int from, int lo, float vel, int orn)   /* one bar (half) of a
                                                  * phrase, its notes before the sixteenth to, from the sixteenth
                                                  * from; lo: the tune's lowest; orn: its long notes turned at their
                                                  * ends */
{
    static const int8_t TURN[4][4] = {{2, 4, 2, -2}, {-2, 0, 3, 5}, {3, 1, 0, -3}, {5, 3, 2, 0}};
    struct {
        int q, l, m, h;
    } n[20];
    const ct_ph_t *f = &CT_PH[ph];
    int i, j, nn = 0, prev = -1, ph0 = 0;
    for (i = 0; i < f->n; i++) {
        int q = f->e[i][0], l = f->e[i][1], h = f->e[i][2], qc = q, m, tl;
        if (q % 8 >= 6 && q + l >= q / 8 * 8 + 10)   /* (ahead of its chord: the next one's already) */
            qc = q / 8 * 8 + 8;
        m = ct_fit(ct_chd(ct.pos - half, ct.b, qc), lo + h, l >= 3 || q % 4 == 0, prev, prev < 0 ? 0 : h - ph0);
        tl = orn && l >= 8 && ct_mix(ct_sd ^ (uint32_t)((bar - half) * 977 + i * 31)) % 10u < 7u ? 4 : 0;
        n[nn].q = q;
        n[nn].l = l - tl;
        n[nn].h = h;
        n[nn++].m = prev = m;
        ph0 = h;
        for (j = 0; j < tl; j++) {
            int k = TURN[(ct_pick(9, 4) + i + ct.pos / 2) & 3][j];
            n[nn].q = q + l - tl + j;
            n[nn].l = 1;
            n[nn].h = h + k;
            n[nn].m = prev = ct_fit(ct_chd(ct.pos - half, ct.b, n[nn].q), m + k, 0, prev, k);
            nn++;
        }
    }
    for (i = 0; i < nn; i++) {
        int q = n[i].q, l = n[i].l, leg = i && n[i - 1].q + n[i - 1].l == q && !(q % 8 == 0 && l >= 4) && n[i].m != n[i - 1].m,
            nleg = i + 1 < nn && q + l == n[i + 1].q && !(n[i + 1].q % 8 == 0 && n[i + 1].l >= 4) && n[i + 1].m != n[i].m;
        float len, v;
        uint32_t art;
        if (q / 16 != half || q % 16 >= to)
            continue;
        len = ct_t(q + l) - ct_t(q);
        q = q % 16 + from;
        v = vel * (l >= 4 ? 1.0f : q % 4 == 0 ? 0.9f : q & 1 ? 0.72f : 0.8f) * (1.0f + 0.008f * (float)(n[i].h - 10)) *
            (0.95f + 0.1f * ct_rnd(80 + i));
        if (who == CT_VOX) {                     /* (the words the phrase's own, the same when it comes again) */
            static const uint8_t VW[10] = {0, 0, 0, 1, 1, 2, 2, 3, 3, 4};
            ev_add(at(ct_t(q)), K_VOX, 0, n[i].m, (uint32_t)(len * 0.95f * c.beat), v, c.r,
                   VW[ct_mix(ct_sd ^ (uint32_t)(ph * 64 + i * 5 + 3)) % 10u]);
            continue;
        }
        art = leg && q != from ? ART_LEG : i == 0 || n[i - 1].q + n[i - 1].l < n[i].q ? 9u + (uint32_t)(ct_rnd(90 + i) * 7.0f) :
              l >= 6 ? 12u : 3u;
        if (who != P_SAX)
            art = 0;
        else if (i == nn - 1 && l <= 8 && l >= 3 && ct_rnd(99) < 0.4f)
            art |= ART_FALL;
        ct_note(q, who, n[i].m, who == P_SAX && nleg ? len + 0.05f : len * (l < 2 ? 0.8f : 0.92f), v, art,
                who == P_SAX ? 0.008f : 0.0f);   /* (a little behind) */
    }
}
static void ct_up(int patch, int q, int step, int n, int from, float v0, float v1, float len)   /* the chord run up, each
                                                  * note over the last: from the first at or over from */
{
    uint8_t ch = ct_chd(ct.pos, ct.b, q);
    int i, m = from;
    for (i = 0; i < n; i++, m++) {
        for (; !(CQ_HELD[ch >> 4] >> ((m - c.key - (ch & 15) + 120) % 12) & 1); m++)
            ;
        ct_note(q + i * step, patch, m, i == n - 1 ? 2.5f * len : len, v0 + (v1 - v0) * (float)i / (float)(n > 1 ? n - 1 : 1),
                0, 0);
    }
}
static void ct_dr(int q, int kind, int p, float vel, float late)   /* a drum on a sixteenth */
{
    drum(ct_t(q), kind, p, vel, late);
}
static void ct_hats(const char *s, float vel, int h)   /* a bar of them, a digit each: how hard (0: none) */
{
    int i;
    for (i = 0; i < 16; i++)
        if (s[i] > '0')
            ct_dr(i, K_HIT, h, vel * (float)(s[i] - '0') * (0.19f + 0.03f * ct_rnd(110 + i)), 0.002f * ct_rnd(130 + i));
}
static void ct_kick(uint32_t on, float vel)      /* a bar of them: bit n, the sixteenth n */
{
    int i;
    for (i = 0; i < 16; i++)
        if (on >> i & 1u)
            ct_dr(i, K_KICK, 0, vel * (i == 0 ? 1.0f : i & 1 ? 0.62f : 0.86f), 0);
}
static void ct_gtr(const char *s, float vel)     /* the rhythm guitar's bar: 2 a chop, 1 a scratch */
{
    int i, k, j;
    for (i = 0; i < 16; i++) {
        uint8_t ch = ct_chd(ct.pos, ct.b, i);
        int g = hour == 1 ? (i == 8 ? 2 : 0) : s[i] - '0', m[GT_N];
        uint32_t pk = 0;
        if (g <= 0)
            continue;
        for (k = 0; k < GT_N; k++) {
            int t = fold(c.key + (ch & 15) + CQ_T[ch >> 4][k], (int)ct.mid - 5, (int)ct.mid + 8);
            for (j = k; j > 0 && m[j - 1] > t; j--)
                m[j] = m[j - 1];
            m[j] = t;
        }
        for (k = 0; k < GT_N; k++)
            pk |= (uint32_t)m[k] << (8 * k);
        ev_add(at(ct_t(i)), K_GTR, g == 2, m[0], 0, vel * (g == 2 ? 0.85f + 0.15f * ct_rnd(150 + i) : 0.5f), c.r, pk);
    }
}
static int ct_theme(int s, int b)                /* the section's phrase in its bars 2s, 2s+1 (b: the other section) */
{
    static const uint8_t ANS[3] = {FS_ANS, FS_ANS + 1, FS_ANS + 2};
    if (b)
        return s == 3 ? FS_END + 1 : s == 1 ? ANS[ct_pick(5, 2)] : FS_HIGH + ((s >> 1) ^ ct_pick(6, 2));
    return s == 3 ? FS_END + ct_pick(7, 2) : s == 1 ? ANS[ct_pick(5, 3)] : FS_HOOK + ct_pick(4, 5);
}

static void arr_platform(void)                   /* the platform after the last train: a whole band. Its tune, eight
                                                  * bars; again, turned; then only the tune's first bar, whole and its
                                                  * first half twice, over the chords going on; the other section.
                                                  * Every eighth bar the band out from under it; every sixteenth, the
                                                  * platform's bells for a train there is not */
{
    static const int8_t CHIME[6] = {0, 4, 2, 7, 5, 11};
    static const uint8_t CP[4][4][3] = {{{0, 5, 100}, {6, 4, 78}, {11, 2, 62}}, {{0, 3, 84}, {3, 6, 80}, {11, 2, 60}},
                                        {{0, 5, 100}, {6, 7, 80}}, {{2, 3, 66}, {6, 3, 84}, {10, 3, 70}}};
    static const char *const HT[2] = {"7253725372537243", "7253726372537052"};
    static const uint16_t KK[4] = {0x0481, 0x0409, 0x0481, 0x0449};
    int i, s = bar % 8, f = bar / 8 % 4, lo;
    ct_begin(bar, f == 3);
    lo = (int)ct.mid + 1;
    if (s == 7) {
        ct_ep(0, ct_two() ? 7 : 14, ct_chd(ct.pos, ct.b, 0), 0, 0.6f);
        if (ct_two())
            ct_ep(8, 7, ct_chd(ct.pos, ct.b, 8), 0, 0.5f);
        ct_bass(ct_two() ? 11 : 8, 0.85f);
        ct_dr(13, K_HIT, H_SNARE, 0.3f, 0);
        ct_dr(14, K_HIT, H_SNARE, 0.45f, 0);
        ct_dr(15, K_HIT, H_SNARE, 0.62f, 0);
    } else {
        ct_comp(CP[s % 4], 0.6f, s & 1);
        ct_bass(4 + (s % 4), 0.95f);
        ct_kick(KK[s % 4], 0.75f);
        ct_dr(4, K_SNARE, 0, 0.7f, 0.006f);
        ct_dr(12, K_SNARE, 0, 0.7f, 0.006f);
        ct_hats(HT[s & 1], 0.55f, H_HAT);
        if (s & 1)
            ct_dr(13, K_HIT, H_OPEN, 0.5f, 0);
        if (f)
            ct_gtr(s & 1 ? "0021002000210201" : "0020012000200120", f == 3 ? 0.8f : 0.65f);
    }
    if (f == 3 && s != 7)                        /* (strings, over the other section) */
        ct_note(0, P_PAD, ct_fit(ct_chd(ct.pos, 1, 0), (int)ct.mid + 9, 1, -1, 0), 3.7f, 1.7f, 0, 0);
    if (f == 2) {
        ct_say(P_SAX, ct_theme(0, 0), 0, s & 1 ? 8 : 16, 0, lo, 0.92f, 0);
        if (s & 1)
            ct_say(P_SAX, ct_theme(0, 0), 0, 8, 8, lo, 0.78f, 0);
    } else
        ct_say(P_SAX, ct_theme(s / 2, f == 3), s & 1, 16, 0, lo, 0.95f, f == 1);
    if (bar % 16 == 15)
        for (i = 0; i < 6; i++)
            ct_note(2 * i, P_BELL, ct_fit(ct_chd(ct.pos, ct.b, 2 * i), c.key + 24 + CHIME[i], 1, -1, 0), 0.9f, 0.5f, 0,
                    0);
    if (s == 0)
        ct_dr(0, K_HIT, H_CRASH, f == 3 ? 0.6f : 0.45f, 0);
}

static void arr_lounge(void)                     /* the lounge on a high floor: the record itself, hardly touched. Four
                                                  * bars of the band; the tune; the tune turned, the guitar in; the
                                                  * other section, on the ride; eight bars the piano's and the
                                                  * saxophone's by turns; the tune home */
{
    static const uint8_t CP[4][4][3] = {{{0, 6, 100}, {7, 3, 66}, {11, 3, 74}}, {{0, 3, 86}, {6, 6, 82}},
                                        {{0, 7, 100}, {8, 2, 60}, {11, 3, 76}}, {{0, 2, 70}, {3, 5, 84}, {10, 3, 66}}};
    static const char *const HT[2] = {"6142614261426143", "6142615261426032"};
    static const uint16_t KK[4] = {0x0401, 0x0481, 0x0401, 0x0C01};
    int pos = bar + 4, s = pos % 8, f = pos < 8 ? -1 : (pos / 8 - 1) % 5, lo;
    ct_begin(pos, f == 2);
    lo = (int)ct.mid + 2;
    ct_comp(CP[s % 4], f == 2 ? 0.56f : 0.52f, s & 1);
    ct_bass(s % 4, 0.8f);
    if (f == 1 || f == 2 || f == 4)
        ct_gtr(f == 2 ? "0020012000200120" : "0000200000002010", 0.75f);
    ct_kick(KK[s % 4], 0.55f);
    if (f == 2) {
        ct_dr(4, K_HIT, H_SNARE, 0.42f, 0.01f);
        ct_dr(12, K_HIT, H_SNARE, 0.42f, 0.01f);
        ct_hats("8030803080308030", 0.7f, H_RIDE);
    } else {
        ct_dr(4, K_HIT, H_RIM, 0.45f, 0.01f);
        ct_dr(12, K_HIT, H_RIM, 0.45f, 0.01f);
        ct_dr(4, K_HIT, H_BRUSH, 0.7f, 0.01f);
        ct_dr(12, K_HIT, H_BRUSH, 0.7f, 0.01f);
        ct_hats(HT[s & 1], 0.55f, H_HAT);
        if (s & 1)
            ct_dr(13, K_HIT, H_OPEN, 0.35f, 0);
        if (ct_rnd(1) < 0.5f)                    /* (the snare just touched) */
            ct_dr(ct_rnd(2) < 0.5f ? 7 : 9, K_HIT, H_SNARE, 0.08f, 0);
    }
    if (s == 7 && f != -1) {                     /* into the next section */
        ct_dr(13, K_HIT, H_SNARE, 0.16f, 0);
        ct_dr(14, K_HIT, H_SNARE, 0.26f, 0);
        ct_dr(15, K_HIT, H_SNARE, 0.36f, 0);
    }
    if (s == 0 && f != 3)
        ct_dr(0, K_HIT, H_CRASH, f == 2 ? 0.55f : 0.4f, 0);
    if (f == -1) {
        if (s & 1)
            ct_up(P_VIB, 8, 2, 4, (int)ct.mid + 3, 0.4f, 0.55f, 0.6f);
    } else if (f == 3) {                         /* the piano two bars, the saxophone two */
        if (s % 4 < 2)
            ct_say(P_KEYS, s < 4 ? FS_ANS + 2 : FS_HOOK + 3, s & 1, 16, 0, lo + 5, 0.72f, 1);
        else
            ct_say(P_SAX, s < 4 ? FS_ANS : FS_END, s & 1, 16, 0, lo, 0.8f, 1);
    } else {
        ct_say(P_SAX, ct_theme(s / 2, f == 2), s & 1, 16, 0, lo, f == 2 ? 0.92f : 0.84f, f == 1 || f == 4);
        if (s == 7 || (s == 3 && f))             /* (the vibraphone where it breathes) */
            ct_up(P_VIB, 10, 2, 3, (int)ct.mid + 7, 0.36f, 0.5f, 0.6f);
    }
}

static void arr_taxi(void)                       /* the taxi in the rain: a ballad on its radio, sung; always about to
                                                  * come to its chorus: the bar before it caught, its first beat four
                                                  * times, and the verse again (the other words; a saxophone after
                                                  * her). The wipers, on one and three */
{
    static const uint8_t CP[2][4][3] = {{{0, 8, 100}, {8, 7, 80}}, {{0, 6, 96}, {6, 2, 56}, {8, 7, 82}}};
    int i, s = bar % 8, v = bar / 8 % 2, lo;
    uint8_t ch;
    ct_begin(bar, 0);
    lo = (int)ct.mid - 10;
    ct_dr(0, K_HIT, H_BRUSH, 0.45f, 0);
    ct_dr(8, K_HIT, H_BRUSH, 0.32f, 0);
    ch = ct_chd(ct.pos, 0, 0);
    if (s == 7) {
        for (i = 0; i < 4; i++) {
            float g = 1.0f - 0.14f * (float)i;
            ct_ep(4 * i, 3, ch, 0, 0.62f * g);
            ct_note(4 * i, P_FRET, fold(c.key + (ch & 15) - 12, (int)(2.0f * (ct.mid - 64.5f)) + 32,
                                        (int)(2.0f * (ct.mid - 64.5f)) + 43), 0.7f, 0.85f * g, 3, 0);
            ct_dr(4 * i, K_KICK, 0, 0.6f * g, 0);
            ct_dr(4 * i, K_HIT, H_OPEN, 0.4f * g, 0);
            ev_add(at((float)i), K_VOX, 0, ct_fit(ch, lo + 11, 1, -1, 0), (uint32_t)(0.62f * c.beat), 0.4f * g, c.r, 0);
        }
        return;
    }
    ct_comp(CP[s & 1], 0.6f, s == 3);
    ct_note(0, P_PAD, ct_fit(ch, (int)ct.mid + 8, 1, -1, 0), 3.8f, s >= 4 ? 2.2f : 1.5f, 0, 0);
    ct_bass(8 + (s & 1), 0.85f);
    ct_kick(s & 1 ? 0x0181 : 0x0101, 0.6f);
    ct_dr(4, K_SNARE, 0, 0.5f, 0.008f);
    ct_dr(12, K_SNARE, 0, 0.5f, 0.008f);
    if (s >= 4)                                  /* (on the way up to it) */
        ct_hats("6030603060306030", 0.55f, H_HAT);
    if (s == 6)
        for (i = 0; i < 6; i++)
            ct_dr(i < 2 ? 8 + 2 * i : 10 + i, K_HIT, H_SNARE, 0.2f + 0.08f * (float)i, 0);
    ct_say(CT_VOX, s >= 6 ? FV_UP : s >= 4 ? FV_HOOK : s >= 2 ? FV_LINE + 2 : FV_LINE + (v ^ ct_pick(3, 2)), s & 1, 16, 0, lo,
           s >= 4 ? 0.42f : 0.37f, 0);
    if (v && (s == 3 || s == 5))
        ct_say(P_SAX, FS_REPLY, s == 5, 16, 0, (int)ct.mid + 1, 0.55f, 0);
    else if (s == 1 || s == 3)
        ct_up(P_KEYS, 10, 2, 3, (int)ct.mid + 9, 0.3f, 0.4f, 0.5f);
}

static void arr_perfume(void)                    /* a perfume's commercial that never says its name: four bars: the
                                                  * strings and the saxophone's line, the run up to the name, and
                                                  * where the name would be, nothing; from the top. Each time round
                                                  * more of it, over sixteen bars */
{
    int i, s = bar % 4, n = bar / 4 % 4, lo;
    uint8_t ch;
    ct_begin(bar, 0);
    lo = (int)ct.mid + 2;
    ch = ct_chd(ct.pos, 0, 0);
    if (s == 3) {                                /* (the run's last chord, cut at once; a breath) */
        ct_ep(0, 1, ch, 0, 0.75f);
        ct_note(0, P_FRET, fold(c.key + (ch & 15) - 12, (int)(2.0f * (ct.mid - 64.5f)) + 32,
                                (int)(2.0f * (ct.mid - 64.5f)) + 43), 0.35f, 0.9f, 0, 0);
        ct_note(0, P_BELL, ct_fit(ch, (int)ct.mid + 19, 1, -1, 0), 0.3f, 0.7f, 0, 0);
        ct_dr(0, K_KICK, 0, 0.6f, 0);
        return;
    }
    for (i = 0; i < 2; i++)
        ct_note(0, P_PAD, ct_fit(ch, (int)ct.mid + 2 + 6 * i, 1, -1, 0), s == 2 ? 3.9f : 3.7f, (n ? 0.9f : 0.7f) + 0.2f * (float)s,
                0, 0);
    ct_bass(8, 0.72f);
    ct_kick(0x0005, 0.5f);                       /* (a heart's two) */
    if (n)
        ct_dr(8, K_HIT, H_RIM, 0.45f, 0);
    if (n >= 2) {
        ct_hats("0030003000300030", 0.4f, H_HAT);
        ct_gtr("0000000000200000", 0.6f);
    }
    if (s < 2) {
        ct_up(P_KEYS, 2, 2, n & 1 ? 5 : 4, (int)ct.mid - 8, 0.4f, 0.34f, 0.8f);
        ct_say(P_SAX, n == 3 ? FS_HIGH : n == 1 ? FS_ANS : FS_HOOK + ct_pick(4, 5), s, 16, 0, lo, n == 3 ? 0.85f : 0.72f, n == 2);
    } else {
        ct_up(P_VIB, 6, 1, 6, (int)ct.mid - 6, 0.45f, 0.85f, 0.35f);   /* the run: up through the chord, louder, */
        ct_up(P_BELL, 12, 1, 4, (int)ct.mid + 12, 0.55f, 0.85f, 0.4f);   /* to its bells; a cymbal swelling under it */
        for (i = 8; i < 16; i++)
            ct_dr(i, K_HIT, H_RIDE, 0.06f * (float)(i - 6), 0);
        ct_note(0, P_SAX, ct_fit(ch, lo + (n == 3 ? 16 : 12), 1, -1, 0), 1.4f, 0.6f, 12, 0);
    }
}

static void arr_laundry(void)                    /* a launderette late at night: one bar's groove, the same each time
                                                  * round as the drum is (two bars a chord); over it, by eights, the
                                                  * vibraphone's turn, then the guitar with it, then neither; every
                                                  * sixteenth bar the machine's bell, and it goes on */
{
    static const uint8_t RQ[6] = {0, 3, 6, 8, 11, 14}, RI[6] = {0, 2, 3, 1, 3, 2}, RV[6] = {100, 74, 88, 70, 84, 66};
    int i, m[4], f = bar / 8 % 4, s = bar % 8;
    uint8_t ch;
    ct_begin(bar, 0);
    ch = ct_chd(ct.pos, 0, 0);
    ct_voices(ch, m);
    for (i = 0; i < 6; i++) {                    /* the riff, turning over */
        ct_note(RQ[i], P_KEYS, m[RI[i]], 0.62f, 0.0062f * (float)RV[i], 0, 0.003f * ct_rnd(i));
        if (i == 0 || i == 2)
            ct_note(RQ[i], P_KEYS, m[1 - i / 2], 0.6f, 0.42f, 0, 0.005f);
    }
    if (!(f == 3 && s >= 4))
        ct_bass(10, 0.8f);
    ct_kick(0x0901, 0.5f);
    ct_dr(4, K_HIT, H_CLAP2, 0.5f, 0.007f);
    ct_dr(12, K_HIT, H_CLAP2, 0.5f, 0.007f);
    ct_dr(7, K_HIT, H_RIM, 0.32f, 0);
    ct_dr(10, K_HIT, H_RIM, 0.44f, 0);
    ct_hats("5274527452745274", 0.8f, H_SHAKER);
    if (f == 1 || f == 2)
        ct_say(P_VIB, F_VIB, s & 1, 16, 0, (int)ct.mid + 1, 0.8f, 0);
    if (f == 2)
        ct_gtr("0020012000200120", 0.6f);
    if (bar % 16 == 15)
        for (i = 0; i < 3; i++)
            ct_note(8 + 2 * i, P_BELL, ct_fit(ch, (int)ct.mid + 17, 1, -1, 0), 0.4f, 0.55f, 0, 0);
}

static void arr_tape(void)                       /* the answering machine and its old messages: a tone, then someone's
                                                  * song left on it, cut off as the tape ran out of message; four
                                                  * messages, each lower and duller than the last (her verse; its
                                                  * chorus; the saxophone; her voice and the piano, no band); then the
                                                  * first again */
{
    static const uint16_t DULL[4] = {5200, 3000, 1700, 1000};
    static const uint8_t CP[2][4][3] = {{{0, 7, 100}, {8, 7, 80}}, {{0, 5, 92}, {6, 2, 58}, {8, 7, 84}}};
    int s = bar % 8, n = bar / 8 % 4, lo;
    float r0 = c.r;
    uint8_t ch;
    ct_begin(bar, n == 1);
    lo = (int)ct.mid - 10;
    if (s == 7) {                                /* the machine's own: a click, its tone, not the message's */
        drum(0.5f, K_HIT, H_CLAP, 0.3f, 0);
        note(1.5f, P_TONE, 83, 1.2f, 1.3f);
        drum(3.25f, K_HIT, H_CLAP, 0.25f, 0);
        return;
    }
    c.r = r0 * (1.0f - 0.03f * (float)n);        /* (half a semitone lower each) */
    ch = ct_chd(ct.pos, ct.b, 0);
    if (s == 0)
        ev_add(at(0), K_MUF, 0, 0, 0, 1, 1, DULL[n]);
    if (s == 6) {                                /* cut, a syllable begun */
        ct_ep(0, 4, ch, 0, 0.62f);
        ct_dr(0, K_KICK, 0, 0.55f, 0);
        if (n < 3)
            ct_note(0, P_FRET, fold(c.key + (ch & 15) - 12, (int)(2.0f * (ct.mid - 64.5f)) + 32,
                                    (int)(2.0f * (ct.mid - 64.5f)) + 43), 0.9f, 0.85f, 3, 0);
        if (n == 2)
            ct_note(2, P_SAX, ct_fit(ch, (int)ct.mid + 10, 1, -1, 0), 0.45f, 0.7f, 12, 0);
        else
            ev_add(at(0.5f), K_VOX, 0, ct_fit(ch, lo + 9, 1, -1, 0), (uint32_t)(0.45f * c.beat), 0.42f, c.r, 0);
        ev_add(at(1.5f), K_MUF, 0, 0, 0, 1, 1, 0);   /* (the room again: open by its tone) */
    } else {
        ct_comp(CP[s & 1], n == 3 ? 0.68f : 0.6f, 0);
        if (n < 3) {
            ct_bass(8 + (s & 1), 0.85f);
            ct_kick(s & 1 ? 0x0401 : 0x0001, 0.55f);
            ct_dr(8, K_HIT, H_SNARE, 0.3f, 0.008f);
            ct_hats("6000400060004030", 0.5f, H_HAT);
        }
        if (n == 2)
            ct_say(P_SAX, s >= 4 ? FS_ANS + 1 : s >= 2 ? FS_ANS + 2 : FS_HOOK + ct_pick(4, 5), s & 1, 16, 0,
                   (int)ct.mid + 1, 0.8f, 1);
        else
            ct_say(CT_VOX, n == 1 ? (s >= 4 ? FV_UP : s >= 2 ? FV_LINE + 1 : FV_HOOK) :
                   s >= 4 ? FV_END : s >= 2 ? FV_LINE + 2 : FV_LINE + ct_pick(3, 2), s & 1, 16, 0, lo, 0.42f, 0);
    }
    c.r = r0;
}

static void arr_haze(void)                       /* layers in a haze: a ballad without drums; the layering is the
                                                  * tape's heads */
{
    int i, deg = c.deg, key = c.key;
    for (i = 0; i < 3; i++)
        note(0.75f * (float)i, P_EP, fold(key + 12 + tone(deg, 2 + 2 * i), 55, 72), 3.6f - 0.75f * (float)i, 0.7f);
    if (bar % 2 == 0) {
        note(0, P_PAD, fold(key + 12 + tone(deg, 4), 62, 80), 7.6f, 1);
        note(0, P_PAD, fold(key + 24 + tone(deg, 2), 62, 80), 7.6f, 1);
    }
    note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 3.5f, 0.8f);
    if (bar % 4 == 3)
        lead(P_EP, key + 24, 0.6f);
}

static void arr_mall(void)                       /* a shop far off: vibraphone, electric piano, a walking bass, brushes */
{
    static const int8_t CHIME[4] = {4, 1, 5, 2};  /* a far chime (four notes of its own) */
    int i, deg = c.deg, key = c.key, root, nx;
    for (i = 0; i < 2; i++) {
        int m = fold(key + 12 + tone(deg, i ? 6 : 2), 55, 70);
        note(sw(1.5f), P_EP, m, 0.5f, 0.6f);
        note(sw(3.5f), P_EP, m, 0.4f, 0.6f);
    }
    root = fold(key - 12 + tone(deg, 0), 33, 45);
    nx = fold(key - 12 + tone(song.prog[(bar + 1) % song.nprog], 0), 33, 45);
    note(0, P_BASS2, root, 0.9f, 1);
    note(1, P_BASS2, root + tone(deg, 2) - tone(deg, 0), 0.9f, 0.8f);
    note(2, P_BASS2, root + tone(deg, 4) - tone(deg, 0), 0.9f, 0.8f);
    note(3, P_BASS2, nx + (nx > root ? -1 : 1), 0.9f, 0.8f);
    for (i = 0; i < 4; i++) {
        drum((float)i, K_HIT, H_BRUSH, i & 1 ? 1.0f : 0.7f, 0);
        drum(sw((float)i + 0.5f), K_HIT, H_BRUSH, 0.4f, 0);
    }
    lead(P_VIB, key + 12, 1);
    if (bar % 16 == 15)
        for (i = 0; i < 4; i++)
            note(2.0f + 0.5f * (float)i, P_BELL, key + 24 + SCALE[CHIME[i]], 1.5f, 0.8f);
}

static void arr_corp(void)                       /* a company that is not: marimba, synth brass, an optimist's chords,
                                                  * never rising */
{
    static const uint8_t PAT[8] = {0, 1, 2, 1, 0, 2, 1, 2};
    int ch[3], i, k, root, deg = c.deg, key = c.key;
    for (i = 0; i < 3; i++)
        ch[i] = fold(key + 12 + tone(deg, 2 * i), 60, 76);
    for (i = 0; i < 8; i++)
        note(0.5f * (float)i, P_MAR, ch[PAT[i]] + (i % 4 == 3 ? 12 : 0), 0.45f, i & 1 ? 0.7f : 1.0f);
    if (bar % 2 == 0)
        for (k = 0; k < 3; k++) {
            note(0, P_BRASS, fold(ch[k], 55, 72), 0.4f, 1);
            note(1.5f, P_BRASS, fold(ch[k], 55, 72), 0.6f, 1);
        }
    root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (i = 0; i < 8; i++)
        note(0.5f * (float)i, P_BASS2, root + (i & 1 ? 12 : 0), 0.4f, i & 1 ? 0.6f : 0.9f);
    for (i = 0; i < 4; i++)
        drum((float)i, K_KICK, 0, 0.5f, 0);
    for (i = 1; i < 4; i += 2) {
        drum((float)i, K_HIT, H_CLAP, 1, 0);
        drum((float)i, K_HIT, H_CLAP, 1, 0.012f);
        drum((float)i, K_HIT, H_CLAP2, 1, 0.024f);
    }
    for (i = 0; i < 16; i++)
        drum(0.25f * (float)i, K_HIT, H_SHAKER, i % 4 ? 0.6f : 1.0f, 0);
    if (bar % 4 == 3)
        note(3, P_BELL, fold(key + 24 + tone(deg, 4), 76, 90), 1, 0.8f);
}

static void arr_water(void)                      /* a slow jam by the water: held chords, a sax-like line, soft drums */
{
    int i, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (i = 0; i < 3; i++) {
        int m = fold(key + 12 + tone(deg, 2 + 2 * i), 55, 72);
        note(0, P_EP, m, 1.9f, 0.7f);
        note(sw(2), P_EP, m, 1.8f, 0.6f);
    }
    note(0, P_BASS2, root, 2, 1);
    note(sw(2.5f), P_BASS2, root + 7, 1.4f, 0.8f);
    drum(0, K_KICK, 0, 0.6f, 0);
    drum(2.75f, K_KICK, 0, 0.5f, 0);
    drum(1, K_HIT, H_BRUSH, 1, 0);
    drum(3, K_HIT, H_BRUSH, 1, 0);
    for (i = 0; i < 8; i++)
        drum(sw(0.5f * (float)i), K_HIT, H_HAT, 0.4f, 0);
    if (bar % 8 == 0)                            /* a soft cymbal (a ride's swell) */
        drum(0, K_HIT, H_CRASH, 0.5f, 0);
    if (bar % 4 < 2)
        vox(chorus() ? 0 : 1, key + 12, 0.9f);
    else
        lead(P_LEAD, key + 12, 0.9f);
}

static void arr_disc(void)                       /* a record that skips: a vamp on one chord, stabs, a slapped bass */
{
    static const float STAB[4] = {.5f, 1.5f, 2.75f, 3.5f};
    static const float BP[6][2] = {{0, 0}, {.75f, 12}, {1.5f, 0}, {1.75f, 12}, {2.5f, 7}, {3.25f, 12}};
    int i, b, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (i = 0; i < 4; i++)
        for (b = 0; b < 3; b++)
            note(sw(STAB[i]), P_EP, fold(key + 12 + tone(deg, 2 + 2 * b), 60, 76), 0.25f, 0.9f);
    for (i = 0; i < 6; i++)
        note(sw(BP[i][0]), P_BASS, root + (int)BP[i][1], 0.3f, BP[i][1] > 0.0f ? 0.7f : 1.0f);
    drum(0, K_KICK, 0, 0.8f, 0);
    drum(1.75f, K_KICK, 0, 0.6f, 0);
    drum(2.5f, K_KICK, 0, 0.7f, 0);
    drum(1, K_SNARE, 0, 1, 0);
    drum(3, K_SNARE, 0, 1, 0);
    for (i = 0; i < 16; i++)
        drum(sw(0.25f * (float)i), K_HIT, H_HAT, i % 4 == 2 ? 0.8f : 0.45f, 0);
    if (bar % 8 == 0)
        drum(0, K_HIT, H_CRASH, 1, 0);
    if (chorus() || bar % 2 == 0)                /* (sung where a woman sings, as written: slowed, lower) */
        vox(0, key, 1);
}

static void arr_drive(void)                      /* the highway at night: the chords held, the bass in even eighths as
                                                  * the road goes by, the piano's chord broken over them like the lamps
                                                  * passing; in the chorus a synth's line; a bell at each section's
                                                  * turn (the picture's car the other way) */
{
    static const int8_t ARP[8] = {0, 2, 4, 6, 4, 2, 4, 6};
    int i, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 33, 45),
        base = fold(key + 12 + tone(deg, 0), 60, 71), nd = song.prog[(bar + 1) % song.nprog];
    note(0, P_PAD, fold(key + 12 + tone(deg, 2), 57, 74), 3.85f, 1);
    note(0, P_PAD, fold(key + 12 + tone(deg, 6), 57, 74), 3.85f, 1);
    for (i = 0; i < 8; i++)                      /* (the chord's root, third, fifth, seventh, up and down) */
        note(0.5f * (float)i, P_EP, base + tone(deg, ARP[i]) - tone(deg, 0), 0.42f,
             (i & 1 ? 0.5f : 0.65f) * (chorus() ? 0.75f : 1.0f));
    for (i = 0; i < 8; i++) {                    /* the octave above now and then; the last eighth walks into the next
                                                  * chord: a step under its root */
        int m = root + (i == 3 || i == 6 ? 12 : 0);
        if (i == 7 && nd != deg) {
            int t = fold(key - 12 + tone(nd, 0), 33, 45);
            m = t - (SCALE[nd % 7] - SCALE[(nd + 6) % 7] + 12) % 12;
        }
        note(0.5f * (float)i, P_BASS, m, 0.42f, i & 1 ? 0.36f : 0.5f);   /* (under the rest: it runs on) */
    }
    drum(0, K_KICK, 0, 0.33f, 0);                 /* (the drums far under the rest: the road's, not a dance's) */
    drum(2, K_KICK, 0, 0.3f, 0);
    drum(1, K_SNARE, 0, 0.55f, 0);
    drum(3, K_SNARE, 0, 0.55f, 0);
    for (i = 0; i < 8; i++)
        drum(0.5f * (float)i, K_HIT, H_HAT, i & 1 ? 0.35f : 0.22f, 0);
    if (bar % 8 == 0)
        drum(0, K_HIT, H_CRASH, 0.45f, 0);
    if (chorus())
        lead(P_LEAD, key + 12, 0.85f);
    if (bar % 8 == 7)
        note(3, P_BELL, fold(key + 24 + tone(deg, 4), 76, 90), 2, 0.9f);
}

static void arr_saver(void)                      /* a screensaver nobody watches: a chord held two bars, a vibraphone's
                                                  * three notes going round in eighths (three in a bar of eight: the
                                                  * figure falls anew each bar, never settling), a bell every fourth */
{
    int i, deg = c.deg, key = c.key, fig[3];
    fig[0] = fold(key + 12 + tone(deg, 0), 62, 73);   /* (its root, fifth and ninth, rising) */
    fig[1] = fig[0] + tone(deg, 4) - tone(deg, 0);
    fig[2] = fig[0] + tone(deg, 8) - tone(deg, 0);
    if (bar % 2 == 0) {
        note(0, P_PAD, fold(key + 12 + tone(deg, 2), 57, 74), 7.8f, 1);
        note(0, P_PAD, fold(key + 12 + tone(deg, 6), 57, 74), 7.8f, 1);
        note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 7.5f, 0.45f);
    }
    for (i = 0; i < 8; i++)
        note(0.5f * (float)i, P_VIB, fig[(bar * 8 + i) % 3], 0.9f, i & 1 ? 0.62f : 0.78f);
    if (bar % 4 == 3)                            /* (the picture's colours turn) */
        note(2, P_BELL, fold(key + 24 + tone(deg, 4), 76, 90), 2, 0.8f);
}

static void arr_dialogs(void)                    /* dialogs piling up: a chime more each bar, over a held pad */
{
    int i, n = 1 + bar % 8, deg = c.deg, key = c.key;
    note(0, P_PAD, fold(key + 12 + tone(deg, 2), 62, 80), 3.8f, 1);
    note(0, P_PAD, fold(key + 12 + tone(deg, 4), 62, 80), 3.8f, 1);
    note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 3.8f, 0.6f);
    for (i = 0; i < n; i++)
        note(0.5f * (float)i, P_BELL, key + 24 + tone(deg, 2 * i) - (2 * i >= 7 ? 12 : 0), 0.5f, 0.45f);   /* (soft,
                                                  * as the slide's: up to eight a bar, high, sharp on a small speaker) */
}

static void arr_desktop(void)                    /* a desktop of clouds: long chords, a cursor wandering over the keys */
{
    int i, deg = c.deg, key = c.key;
    if (bar % 2 == 0) {
        for (i = 0; i < 3; i++)
            note(0, P_PAD, fold(key + 12 + tone(deg, 2 * i), 60, 79), 7.8f, 1);
        note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 7.5f, 0.6f);
    }
    for (i = 0; i < 2 + irand(2); i++)
        note((float)irand(8) * 0.5f, P_EP, key + 12 + PENT[irand(5)] + 12 * irand(2), 1.5f, 0.5f);
}

static void arr_escalator(void)                  /* an escalator nobody rides: a bossa, a flute, the murmur */
{
    static const float COMP[5] = {0, .75f, 1.5f, 2.5f, 3.25f};
    int i, b, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (i = 0; i < 5; i++)
        for (b = 0; b < 3; b++)
            note(COMP[i], P_EP, fold(key + 12 + tone(deg, 2 + 2 * b), 55, 70), 0.4f, 0.5f);
    note(0, P_BASS2, root, 1.4f, 1);
    note(1.5f, P_BASS2, root + 7, 0.5f, 0.8f);
    note(2, P_BASS2, root, 1.4f, 0.9f);
    note(3.5f, P_BASS2, root + 7, 0.5f, 0.8f);
    for (i = 0; i < 8; i++)
        drum(0.5f * (float)i, K_HIT, H_SHAKER, i & 1 ? 0.6f : 1.0f, 0);
    drum(0.75f, K_HIT, H_CLAP2, 0.3f, 0);
    drum(2.5f, K_HIT, H_CLAP2, 0.3f, 0);
    if (bar % 4 >= 2)
        lead(P_LEAD, key + 12, 0.7f);
}

static void arr_elevator(void)                   /* inside the lift: strings, a vibraphone, a walking bass; a floor's
                                                  * chime every eight bars */
{
    int i, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (i = 0; i < 3; i++)
        note(0, P_PAD, fold(key + 12 + tone(deg, 2 * i), 60, 79), 3.8f, 1);
    for (i = 0; i < 4; i++)
        note(sw((float)i), P_BASS2, root + tone(deg, i == 3 ? 4 : 2 * i) - tone(deg, 0), 0.9f, i ? 0.7f : 0.9f);
    lead(P_VIB, key + 12, 1);
    if (bar % 8 == 7) {
        note(2, P_BELL, key + 28, 1.5f, 0.9f);
        note(2.5f, P_BELL, key + 24, 2, 0.9f);
    }
}

static void arr_roof(void)                       /* the car park on the roof, after closing: the shop's music still
                                                  * going out of a horn on a lamp post to nobody: an electric piano,
                                                  * a bass that walks slowly, a flute's line, a rim; every eighth bar
                                                  * the chime before an announcement, and none comes */
{
    static const int8_t CHIME[4] = {0, 4, 7, 12};
    int i, b, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 33, 45), nx;
    for (b = 0; b < 3; b++) {
        int m = fold(key + 12 + tone(deg, 2 + 2 * b), 55, 70);
        note(0, P_EP, m, 1.4f, 0.55f);
        note(sw(2.5f), P_EP, m, 1.2f, 0.45f);
    }
    nx = fold(key - 12 + tone(song.prog[(bar + 1) % song.nprog], 0), 33, 45);
    note(0, P_BASS2, root, 1.4f, 0.9f);
    note(2, P_BASS2, root + tone(deg, 4) - tone(deg, 0), 1.4f, 0.75f);
    note(sw(3.5f), P_BASS2, nx + (nx > root ? -1 : 1), 0.45f, 0.6f);
    for (i = 0; i < 4; i++)
        drum((float)i, K_HIT, H_BRUSH, i & 1 ? 0.8f : 0.55f, 0);
    drum(1, K_HIT, H_CLAP2, 0.25f, 0);
    drum(3, K_HIT, H_CLAP2, 0.25f, 0);
    if (bar % 8 == 7)                            /* (the picture's plane) */
        for (i = 0; i < 4; i++)
            note(0.75f * (float)i, P_BELL, key + 24 + CHIME[i], 2, 0.75f);
    else
        lead(P_LEAD, key + 12, 0.75f);
}

static void arr_hold(void)                       /* the phone's hold, going on: a cheap organ's oom-pah (the bass on
                                                  * the one and the three, the chord on the two and the four), a
                                                  * music box's tune high on the vibraphone; every eighth bar the
                                                  * line's two pips */
{
    int i, b, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 36, 48);
    for (i = 0; i < 4; i += 2) {
        note((float)i, P_BASS2, i ? root + tone(deg, 4) - tone(deg, 0) : root, 0.8f, 0.8f);
        for (b = 0; b < 3; b++)
            note((float)(i + 1), P_EP, fold(key + 12 + tone(deg, 2 * b), 57, 72), 0.45f, 0.5f);
    }
    lead(P_VIB, key + 24, 0.7f);
    if (bar % 8 == 7) {                          /* (the picture's lamp) */
        note(3, P_BELL, fold(key + 36, 84, 95), 0.15f, 0.6f);
        note(3.5f, P_BELL, fold(key + 36, 84, 95), 0.15f, 0.6f);
    }
}

static void arr_rev(void)                        /* reversed echoes: a moment a bar (the first of two a bell and a
                                                  * vibraphone's three, rising; the second an electric piano's chord),
                                                  * then little: each comes back backwards in the bar's second half,
                                                  * swelling to where it began, cut as the next is struck. Under it
                                                  * the chords, two bars each */
{
    int i, key = c.key, deg = song.prog[(bar / 2) % song.nprog], root = fold(key - 12 + tone(deg, 0), 33, 45);
    sp_deg = deg;
    rev_t0 = c.t0 + (uint32_t)(0.03f * SR);      /* (the wow's line: the tape hears the bar that much later) */
    rev_L = 2.0f * c.beat;
    if (rev_L > (float)(TAPE_N - 16) * (SR / (2.0f * TAPE_SR)))   /* (two beats too long for the tape to read back
                                                  * twice as far, as slowed as SLOW can make it: one) */
        rev_L = c.beat;
    if (bar % 2 == 0) {
        for (i = 0; i < 3; i++)
            note(0, P_PAD, fold(key + 12 + tone(deg, 2 * i), 60, 79), 7.6f, 0.25f);
        note(0, P_BASS2, root, 7.5f, 0.35f);
        note(0, P_BELL, fold(key + 12 + tone(deg, 0), 62, 74), 1.5f, 0.9f);
        for (i = 0; i < 3; i++)
            note(0.5f * (float)i, P_VIB, fold(key + 12 + tone(deg, 2 * i), 58, 77), 1.2f, 0.75f);
    } else
        for (i = 0; i < 3; i++)
            note(0, P_EP, fold(key + 12 + tone(deg, 2 + 2 * i), 57, 74), 1.6f, 0.6f);
}

/* the music box's spring: its speed b beats since it was wound, of n bars (steady but for a slight sag; in its last
 * three bars running down to near nothing); the time (in beats as wound) x of its beats take from b0 */
static float box_s(float b, float n)
{
    float B = 4.0f * n, u = (b - (B - 12.0f)) * (1.0f / 12.0f);
    return 1.0f - 0.1f * b / B - (u > 0.0f ? 0.75f * u * fm_sqrtf(u) : 0.0f);
}
static float box_t(float b0, float x, float n)
{
    float t = 0.0f, h = x * (1.0f / 16.0f);
    int i;
    for (i = 0; i < 16; i++)
        t += h / box_s(b0 + h * ((float)i + 0.5f), n);
    return t;
}
static int box_b = -1, box_n = 7;                /* its bar since wound (-1: to be wound); how many it plays */
static void arr_box(void)                        /* a music box running down: wound (a crank's clicks), its tune
                                                  * from the top, then in its last three bars slower and slower until it
                                                  * stops between two notes; wound again. The tune the same each
                                                  * time (the record's: a chord a bar, the melody its motif's, the low
                                                  * tines on the first and third beats, the middle on the second and
                                                  * fourth) */
{
    int i, key = c.key, deg, half;
    float n, T, B, xs = 4.0f;
    if (bar == 0)
        box_b = -1;
    if (box_b < 0) {                             /* wound: three turns of the crank, its ratchet's clicks */
        for (i = 0; i < 24; i++)
            ev_add(at(0.25f) + (uint32_t)((0.9f * (float)(i / 8) + 0.055f * (float)(i % 8)) * SR), K_HIT, H_CLAP, 0,
                   0, 0.3f - 0.015f * (float)(i % 8), c.r * 2.2f, (uint32_t)bar * 64u + (uint32_t)i);
        box_n = 5 + irand(3);
        box_b = 0;
        return;
    }
    n = (float)box_n;
    B = 4.0f * (float)box_b;
    T = box_t(B, 4.0f, n);
    if (box_b == box_n - 1)                      /* the last: it stops after a note */
        xs = 2.5f + 0.5f * (float)irand(3);
    deg = song.prog[box_b % song.nprog];
    sp_deg = deg;
    half = (box_b % 2) * 8;
    c.beat *= T * 0.25f;                         /* (the bar as long as the spring makes it) */
    for (i = 0; i < 8; i++) {
        float x = 0.5f * (float)i, xw = box_t(B, x, n) * 4.0f / T;
        int d = song.motif[half + i];
        if (x > xs)
            break;
        if (d >= 0)
            note(xw, P_BOX, fold(key + 24 + PENT[d % 5] + 12 * (d / 5), 72, 88), 1, 0.7f);
        if (i == 0 || i == 4)
            note(xw, P_BOX, fold(key + 12 + tone(deg, i ? 4 : 0), i ? 58 : 55, i ? 70 : 67), 1.5f, 0.6f);
        if (i == 2 || i == 6)
            note(xw, P_BOX, fold(key + 12 + tone(deg, 2), 62, 74), 1, 0.45f);
    }
    if (xs < 4.0f) {                             /* stopped: the works settling, once */
        ev_add(at(box_t(B, xs + 0.4f, n) * 4.0f / T), K_HIT, H_CLAP, 0, 0, 0.45f, c.r * 0.8f, (uint32_t)bar * 64u);
        box_b = -1;
    } else
        box_b++;
}

static void dream_line(int k, int e0, int e1, int h0, int voice, float vel)   /* the sung line k's eighths e0..e1
                                                  * (of its two bars), eighth h0 on this bar's first beat: the first
                                                  * voice sings them as remembered, words and all; the second hums
                                                  * them, the words gone */
{
    int i;
    for (i = 0; i < song.vn[k]; i++) {
        const int8_t *y = song.vs[k][i];
        int d = y[2];
        float b = 0.5f * (float)(y[0] - h0);
        if (y[0] < e0 || y[0] >= e1 || b < 0.0f || b >= 4.0f)
            continue;
        ev_add(at(sw(b)), K_VOX, voice, c.key + PENT[d % 5] + 12 * (d / 5),
               (uint32_t)(0.5f * (float)y[1] * 0.97f * c.beat), vel, c.r, voice ? (uint32_t)y[3] | 4u << 8 : (uint32_t)y[3]);
    }
}
static int dr_mode, dr_s;                        /* the dream: this try's way, where it slips (an eighth) */
static void arr_dream(void)                      /* a song you cannot recall, in a dream: two bars a try at its hook.
                                                  * Now and then it comes whole; more often it breaks off and starts
                                                  * again from the top, a little further; or turns into another tune,
                                                  * hummed; or only the hum is left. Under it the chords, held, the
                                                  * bass; no drums */
{
    int i, key = c.key, deg = c.deg;
    for (i = 0; i < 3; i++) {
        int m = fold(key + 12 + tone(deg, 2 + 2 * i), 57, 74);
        note(0.08f * (float)i, P_EP, m, 3.4f, 0.6f);
        note(2.5f, P_EP, m, 1.4f, 0.3f);
    }
    note(0, P_PAD, fold(key + 12 + tone(deg, 4), 64, 80), 3.8f, 0.7f);
    note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 3.6f, 0.95f);
    if (bar % 2 == 0) {                          /* a try: whole (seldom, but the first), again from the top, off into
                                                  * another tune, or the hum alone */
        float u = frand();
        dr_mode = bar == 0 ? 1 : u < 0.2f ? 0 : u < 0.55f ? 1 : u < 0.85f ? 2 : 3;
        dr_s = 3 + irand(4);
        switch (dr_mode) {
        case 0: dream_line(0, 0, 8, 0, 0, 0.9f); break;
        case 1: dream_line(0, 0, dr_s, 0, 0, 0.9f); break;
        case 2:
            dream_line(0, 0, dr_s, 0, 0, 0.9f);
            dream_line(1, dr_s, 8, 0, 1, 0.55f);
            break;
        default: dream_line(0, 0, 8, 0, 1, 0.5f); break;
        }
    } else
        switch (dr_mode) {
        case 0: dream_line(0, 8, 16, 8, 0, 0.9f); break;
        case 1:                                  /* from the top again, a little further; then the hum */
            dream_line(0, 0, dr_s + 2, 0, 0, 0.85f);
            dream_line(0, dr_s + 2, 8, 0, 1, 0.5f);
            break;
        case 2: dream_line(1, 8, 16, 8, 1, 0.5f); break;
        default: dream_line(0, 8, 12, 8, 1, 0.4f); break;
        }
}

volatile uint8_t nc_door;                        /* (the picture's door) */
static int wl_open, wl_shut;                     /* the door: bars it stays open; the times it stayed shut */
static void arr_wall(void)                       /* the song in the room beyond the wall: a party's pop song (a kick,
                                                  * a snare, the bass in eighths, the piano on the off beats, the
                                                  * singer: the verse eight bars, the hook eight), heard through the
                                                  * wall, its highs gone; now and then the door opens a bar or two and
                                                  * it is all there, then it shuts */
{
    int i, b, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 33, 45), h = (bar % 2) * 8;
    for (i = 0; i < 8; i++)
        note(0.5f * (float)i, P_BASS2, root + (i == 7 ? 7 : 0), 0.4f, i & 1 ? 0.6f : 0.85f);
    for (i = 0; i < 4; i++)
        for (b = 0; b < 3; b++)
            note(sw(0.5f + (float)i), P_EP, fold(key + 12 + tone(deg, 2 + 2 * b), 57, 72), 0.3f, 0.5f);
    drum(0, K_KICK, 0, 0.9f, 0);
    drum(1.5f, K_KICK, 0, 0.6f, 0);
    drum(2, K_KICK, 0, 0.9f, 0);
    drum(1, K_SNARE, 0, 0.8f, 0);
    drum(3, K_SNARE, 0, 0.8f, 0);
    for (i = 0; i < 8; i++)
        drum(0.5f * (float)i, K_HIT, H_HAT, i & 1 ? 0.5f : 0.7f, 0);
    dream_line((bar / 8) % 2 ? 0 : 1, h, h + 8, h, 0, (bar / 8) % 2 ? 0.9f : 0.8f);
    if (wl_open > 0)
        wl_open--;
    else if (bar % 4 == 0 && (irand(3) == 0 || wl_shut >= 3)) {   /* (now and then: never shut for long) */
        wl_open = 1 + irand(2);
        wl_shut = 0;
    } else if (bar % 4 == 0)
        wl_shut++;
    ev_add(at(0), K_PIC, PV_DOOR, wl_open > 0, 0, 0, 0, 0);
}

volatile uint8_t nc_roll;                        /* (the picture's credits) */
static void arr_seats(void)                      /* the seats after the end credits: the credits' music, five bars
                                                  * (strings held, the bass, its tune on the electric piano), its last
                                                  * chord home and held a bar, a bell; then two bars of the house,
                                                  * only the projector still running, and the tune once more, soft
                                                  * and far, as someone leaving might hum it; and the credits again */
{
    int i, key = c.key, deg = c.deg, sb = bar % 8;
    if (sb < 5) {
        for (i = 0; i < 3; i++)
            note(0, P_PAD, fold(key + 12 + tone(deg, 2 * i), 60, 79), 3.8f, 0.8f);
        note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 3.8f, 0.8f);
        lead(P_EP, key + 12, 0.8f);
    } else if (sb == 5) {                        /* the last chord, home */
        for (i = 0; i < 4; i++)
            note(0.06f * (float)i, P_PAD, fold(key + 12 + tone(0, 2 * i), 57, 79), 7.5f, 0.85f);
        note(0, P_BASS2, fold(key - 12, 33, 45), 7.5f, 0.85f);
        for (i = 0; i < 3; i++)
            note(0.1f * (float)i, P_EP, fold(key + 12 + tone(0, 2 * i), 57, 74), 6, 0.6f);
        note(0.3f, P_BELL, fold(key + 19, 72, 84), 3, 0.55f);   /* (on the fifth: the root, over the strings'
                                                  * seventh, would rub) */
    } else if (sb == 7)                          /* someone leaving */
        lead(P_EP, key, 0.3f);
    ev_add(at(0), K_PIC, PV_ROLL, sb < 6, 0, 0, 0, 0);
}

volatile uint8_t nc_load;                        /* (the picture's bar) */
static int ld_p, ld_hang, ld_hn;                 /* the loading: how far up (a step a bar); bars hung at the top, and
                                                  * how many it will */
static void arr_load(void)                       /* a loading that never ends: over a pedal on the fifth (never the
                                                  * home chord), a run up the scale each bar, each a step higher toward
                                                  * the octave; a step short of it, it hangs (its last note pulsing, a
                                                  * bar or three), falls back a few steps and climbs again */
{
    int i, key = c.key, deg = c.deg, top;
    if (bar == 0) {
        ld_p = 0;
        ld_hang = 0;
    }
    note(0, P_PAD, fold(key + 12 + tone(deg, 2), 60, 77), 3.8f, 0.8f);
    note(0, P_PAD, fold(key + 12 + tone(deg, 4), 60, 77), 3.8f, 0.8f);
    note(0, P_BASS2, fold(key - 12 + 7, 33, 45), 3.8f, 0.5f);   /* (the fifth, always) */
    top = 1 + ld_p;                              /* (in steps of the scale: 7 the octave, never reached) */
    if (top < 7) {                               /* a run, eight eighths, up to the step it has got to */
        for (i = 0; i < 8; i++)
            note(0.5f * (float)i, P_VIB, key + 12 + tone(0, top + i), 0.6f, i == 7 ? 0.75f : 0.5f + 0.02f * (float)i);
        ld_p++;
        if (ld_p == 6)
            ld_hn = 1 + irand(3);
    } else {                                     /* hung: its last note, pulsing, softer */
        for (i = 0; i < 4; i++)
            note((float)i, P_VIB, key + 12 + tone(0, 13), 0.4f, 0.55f - 0.07f * (float)i);
        if (++ld_hang >= ld_hn) {                /* and back a few steps */
            ld_hang = 0;
            ld_p = 1 + irand(3);
        }
    }
    ev_add(at(0), K_PIC, PV_LOAD, ld_p > 6 ? 6 : ld_p, 0, 0, 0, 0);
}

volatile uint8_t nc_jet;                         /* (the picture's jets) */
volatile uint32_t nc_sbar, nc_sbar_ms;            /* (the song's bar now made, its length: the karaoke's words) */
static int ft_rubs(int deg, int j)              /* a step of the scale a semitone from the strings' third or fifth? (a
                                                  * major chord's eleventh, a minor's ninth) */
{
    int i, d;
    for (i = 2; i <= 4; i += 2) {
        d = ((tone(deg, j) - tone(deg, i)) % 12 + 12) % 12;
        if (d == 1 || d == 11)
            return 1;
    }
    return 0;
}
static void ft_arc(float t0, int deg, int lo, int h, float vel)   /* a jet: from the chord's note lo (0 its root, 1
                                                  * its third, 2 its fifth) h of its notes up and down again, as
                                                  * water rises and falls: slowing to its top, quickening down, back
                                                  * into the pool on the note it left */
{
    float T = 1.0f + 0.4f * (float)h;            /* (beats, up and down) */
    int k, b0 = fold(c.key + 12 + tone(deg, 2 * lo), 53, 65);
    for (k = 0; k <= h; k++) {
        float s = fm_sqrtf(1.0f - (float)k / (float)h), q = (float)k / (float)h;
        int j = 2 * lo + 2 * k, m;
        if (ft_rubs(deg, j))                     /* (not a semitone from the strings: the next note up) */
            j++;
        m = b0 + tone(deg, j) - tone(deg, 2 * lo);
        note(t0 + 0.5f * T * (1.0f - s), P_VIB, m, 0.4f, vel * (0.7f + 0.3f * q));
        if (k < h)
            note(t0 + 0.5f * T * (1.0f + s), P_VIB, m, 0.4f, vel * (0.5f + 0.3f * q));
    }
}
static void arr_fount(void)                      /* the atrium where only the fountain moves: its show, over and over,
                                                  * four bars: low jets, higher, three at once, the tall one in the
                                                  * middle; now and then only the pool, dripping. Each jet's notes
                                                  * rise up the chord and fall back as water does. Under it the
                                                  * chords held, a soft bass; nothing else moves */
{
    int i, key = c.key, deg = c.deg, sb = bar % 4, h, lo, v;
    for (i = 1; i < 3; i++)                      /* (the third and the fifth: the root is the bass's, and the
                                                  * jets want the voices) */
        note(0, P_PAD, fold(key + 12 + tone(deg, 2 * i), 60, 76), 3.8f, 0.6f);
    note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 3.6f, 0.6f);
    lo = irand(2);
    v = irand(2);
    if (sb == 1 && irand(4) == 0) {              /* the pool only: drips */
        for (i = 0; i < 3; i++) {
            float t = 0.5f + 1.2f * (float)i;
            t += 0.25f * (float)irand(3);
            note(t, P_VIB, fold(key + 12 + tone(deg, 2 * (i + lo)), 53, 67), 0.6f, 0.35f);
        }
        h = 0;
    } else if (sb == 0) {
        ft_arc(0, deg, lo, 2, 0.6f);
        ft_arc(2, deg, 1 - lo, 2 + v, 0.5f);
        h = 2 + v;
    } else if (sb == 1) {
        ft_arc(0, deg, lo, 3, 0.6f);
        ft_arc(1.5f, deg, 2, 3, 0.5f);
        h = 3;
    } else if (sb == 2) {
        ft_arc(0, deg, 0, 3 + v, 0.65f);
        ft_arc(1, deg, 1, 3, 0.45f);
        ft_arc(2.5f, deg, 2, 3, 0.45f);
        h = 3 + v;
    } else {                                     /* the tall one, and two low beside it */
        ft_arc(0, deg, 0, 5, 0.7f);
        ft_arc(1, deg, 1 + lo, 2, 0.4f);
        ft_arc(2, deg, 2 - lo, 2, 0.4f);
        h = 5;
    }
    ev_add(at(0), K_PIC, PV_JET, h, 0, 0, 0, 0);
}

static void arr_desk(void)                       /* the reception in an afternoon nobody comes: a lobby's bossa,
                                                  * soft (an electric piano, a bass on the one and the three), the
                                                  * wall clock ticking through it; every fourth bar the company's
                                                  * three notes on the marimba and the counter's bell, as if for
                                                  * someone; between, its tune on the vibraphone, then a bar of
                                                  * nothing but the chords and the clock */
{
    static const float COMP[4] = {0, 1.5f, 2.5f, 3.25f};
    static const int8_t SIGN[3] = {4, 2, 0};      /* (the company's: down to home) */
    int i, b, deg = c.deg, key = c.key, root = fold(key - 12 + tone(deg, 0), 33, 45), sb = bar % 4;
    uint32_t t;
    for (i = 0; i < 4; i++)
        for (b = 0; b < 2; b++)
            note(sw(COMP[i]), P_EP, fold(key + 12 + tone(deg, 2 + 2 * b), 55, 70), 0.45f, i ? 0.38f : 0.5f);
    note(0, P_BASS2, root, 1.4f, 0.75f);
    note(2, P_BASS2, root + tone(deg, 4) - tone(deg, 0), 1.4f, 0.6f);
    /* the clock: a small dry tick each second, as heard (not the music's: in and out of step) */
    for (t = c.t0 + ((uint32_t)SR - c.t0 % (uint32_t)SR); (int32_t)(at(4) - t) > 0; t += (uint32_t)SR)
        ev_add(t, K_HIT, H_CLAP, 0, 0, 0.12f, c.r * 3.0f, t / (uint32_t)SR);
    if (sb == 0) {
        for (i = 0; i < 3; i++)
            note(0.5f * (float)i, P_MAR, fold(key + 24 + SCALE[SIGN[i]], 67, 82), 0.6f, 0.7f);
        note(1.75f, P_BELL, fold(key + 36, 84, 95), 1.5f, 0.45f);
    } else if (sb < 3)
        lead(P_VIB, key + 12, 0.55f);
}

static void arr_chart(void)                      /* a graph that only rises: brass on every beat, climbing; marimba */
{
    int i, k, ch[3], deg = c.deg, key = c.key, root;
    for (i = 0; i < 3; i++)
        ch[i] = fold(key + 12 + tone(deg, 2 * i), 58, 74);
    for (i = 0; i < 4; i++)
        for (k = 0; k < 2; k++)
            note((float)i, P_BRASS, ch[(i + k) % 3] + ((i + k) >= 3 ? 12 : 0), 0.35f, 0.8f + 0.1f * (float)i);
    for (i = 0; i < 8; i++)
        note(0.5f * (float)i + 0.25f, P_MAR, fold(key + 24 + tone(deg, i), 72, 88), 0.2f, 0.35f);   /* (soft:
                                                  * its click high and on every off sixteenth) */
    root = fold(key - 12 + tone(deg, 0), 33, 45);
    for (i = 0; i < 8; i++)
        note(0.5f * (float)i, P_BASS2, root + (i & 1 ? 12 : 0), 0.4f, i & 1 ? 0.6f : 0.9f);
    for (i = 0; i < 4; i++)
        drum((float)i, K_KICK, 0, 0.5f, 0);
    for (i = 1; i < 4; i += 2) {
        drum((float)i, K_HIT, H_CLAP, 1, 0);
        drum((float)i, K_HIT, H_CLAP2, 1, 0.02f);
    }
    for (i = 0; i < 16; i++)
        drum(0.25f * (float)i, K_HIT, H_SHAKER, i % 4 ? 0.5f : 0.9f, 0);
}

static void arr_slide(void)                      /* a slide with nothing on it: a chord that swells, a transition's
                                                  * chime, little else */
{
    int i, deg = c.deg, key = c.key;
    if (bar % 2 == 0) {
        for (i = 0; i < 3; i++)
            note(0, P_BRASS, fold(key + 12 + tone(deg, 2 * i), 55, 72), 3.5f, 0.8f);
        note(0, P_PAD, fold(key + 24 + tone(deg, 2), 64, 82), 7.6f, 1);
    } else
        for (i = 0; i < 4; i++)
            note(3.0f + 0.25f * (float)i, P_BELL, fold(key + 24 + tone(deg, 2 * i), 72, 96), 1, 0.45f);   /* (soft:
                                                  * high, four quick, they were sharp on the small speaker) */
    note(0, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 1.8f, 0.8f);
    note(2, P_BASS2, fold(key - 12 + tone(deg, 0), 33, 45), 1.8f, 0.7f);
    drum(0, K_KICK, 0, 0.4f, 0);
    drum(2, K_KICK, 0, 0.35f, 0);
}

static void arr_echo(void)                       /* the room of echoes: a moment of the record caught (the hook's first
                                                  * breath, the saxophone's first notes, the piano's figure) comes back
                                                  * every two bars into its own echoes, a little lower each time; four
                                                  * times, then another. Under it the chords, two bars each */
{
    int i, k = st_kind - ST_ECHO_SUNG, cyc = bar / 8, n = (bar / 2) % 4, key = c.key,
        deg = song.prog[(bar / 2) % song.nprog], d0 = song.prog[(cyc * 4) % song.nprog],
        root = fold(key - 12 + tone(deg, 0), 33, 45);
    sp_deg = deg;
    float r0 = c.r;
    if (bar % 2)
        return;
    if (k == 1) {                                /* the saxophone's: a piano's chords, struck twice */
        for (i = 0; i < 3; i++) {
            int m = fold(key + 12 + tone(deg, 2 + 2 * i), 55, 72);
            note(0, P_EP, m, 3.8f, 0.55f);
            note(4, P_EP, m, 3.6f, 0.4f);
        }
    } else
        for (i = 0; i < 3; i++)
            note(0, P_PAD, fold(key + 12 + tone(deg, k ? 2 + 2 * i : 2 * i), 60, 79), 7.6f, k ? 0.7f : 1);
    note(0, P_BASS2, root, 7.5f, 0.5f);
    c.r = r0 * (1.0f - 0.009f * (float)n);      /* each time back ~15 cents lower */
    if (k == 0) {                                /* the line's first two beats (the hook, then the verse) */
        vox_upto = 4;
        vox(cyc & 1, key + 12, 0.6f);
        vox_upto = 16;
    } else if (k == 1) {                         /* the line's first notes */
        int h = (cyc & 1) * 8;
        for (i = 0; i < 5; i++) {
            int d = song.motif[h + i], m = 1;
            if (d < 0)
                continue;
            while (i + m < 5 && song.motif[h + i + m] < 0 && m < 3)
                m++;
            note(sw(0.5f * (float)i), P_LEAD, key + 12 + PENT[d % 5] + 12 * (d / 5), (float)m * 0.5f * 0.95f, 0.9f);
        }
    } else                                       /* a chord's tones, rising, the last held */
        for (i = 0; i < 4; i++)
            note(0.5f * (float)i, P_EP, fold(key + 12 + tone(d0, 2 * i), 58 + 3 * i, 74 + 3 * i), i == 3 ? 1.6f : 0.45f,
                 0.75f);
    c.r = r0;
}

static void arr_end(void)                        /* the melted ending: the last chord, struck and left to ring; a choir
                                                  * under the water, a chord a breath; a radio falling asleep, a slow
                                                  * song through it. Two bars a chord, but the radio's */
{
    static int chm[3];
    int i, k = st_kind - ST_END_CHORD, key = c.key, deg = song.prog[(bar / 2) % song.nprog],
        root = fold(key - 12 + tone(deg, 0), 33, 45);
    sp_deg = deg;
    if (k == 2) {                                /* the radio: a piano's chords, a line sung or on the vibraphone */
        deg = c.deg;
        for (i = 0; i < 3; i++) {
            int m = fold(key + 12 + tone(deg, 2 + 2 * i), 55, 72);
            note(0, P_EP, m, 1.8f, 0.5f);
            note(2, P_EP, m, 1.8f, 0.42f);
        }
        note(0, P_BASS2, fold(key + tone(deg, 0), 40, 52), 3.5f, 0.45f);   /* (a small radio: no low end) */
        if (bar % 4 < 2)
            vox(chorus() ? 0 : 1, key + 12, 0.8f);
        else
            lead(P_VIB, key + 12, 0.6f);
        return;
    }
    if (bar % 2)
        return;
    if (k == 0) {                                /* the chord, rolled a little, the pad under it */
        for (i = 0; i < 4; i++)
            note(0.06f * (float)i, P_EP, fold(key + 12 + tone(deg, 2 * i), 55, 76), 7.5f, 0.6f);
        for (i = 0; i < 2; i++)
            note(0, P_PAD, fold(key + 12 + tone(deg, 2 + 2 * i), 62, 80), 7.8f, 0.8f);
        note(0, P_BASS2, root, 7.5f, 0.55f);
        return;
    }
    if (bar == 0) {                              /* the choir: three voices, each to the chord's tone nearest its
                                                  * last; the singer's line over them now and then */
        chm[0] = 74;
        chm[1] = 67;
        chm[2] = 60;
    }
    chm[0] = bk_near(deg, key, chm[0], 67, 79);
    chm[1] = bk_near(deg, key, chm[1], 60, chm[0] - 3);
    chm[2] = bk_near(deg, key, chm[2], 53, chm[1] - 3);
    for (i = 0; i < 3; i++)
        ev_add(at(0), K_VOX, 1 + i, chm[i], (uint32_t)(7.6f * c.beat), i ? 0.3f : 0.26f, c.r,
               (uint32_t)song.bvow | 4u << 8);   /* (4: no consonant) */
    note(0, P_PAD, fold(key + tone(deg, 0), 45, 57), 7.8f, 0.5f);
    if (bar % 4 == 0)
        vox(0, key + 12, 0.45f);
}

/* the form (a song that stays, as written): its loops not drawn at each phrase but placed, record by record, as a
 * track cut by hand has them. A long one, twice or three times, on a chorus; a long one again, a bar (or a beat and
 * a half) short; a short one many times; a stretch cut in threes (six beats and their first three by turns: the
 * bar's four heard as three); and, one record in two, a stutter to close (three quarters of a beat and its first
 * two, by turns), the tape stopped or the record dissolved after it (else it ends as any). Plain bars between, spread over the record's length. The plan is the record's own chance
 * (fm_r: the song's notes as they would be); SEQ's LOOP draws the gaps in or out (none at all at 0), its CHOP keeps
 * or drops the threes and the stutter; the hidden linger adds a pass to the long and the short ones */
enum { FM_LONG, FM_SHORT, FM_THREE, FM_STUT };
typedef struct {
    uint8_t kind, w, passes, gap;                /* bars kept, times round, plain bars before it */
    uint8_t cut;                                 /* the window this much short of the bars, in quarter beats */
} fsec_t;
#define FM_MAX 4
static fsec_t fm_sec[FM_MAX], fm_stut;
static int fm_on, fm_n, fm_i, fm_from, fm_cur = -1, fm_close;
static int fm_closed;                            /* 1: the close come (2: the stutter played: the tape
                                                  * stopped after it) */
static uint32_t fm_r;
static int fm_irand(int n)
{
    fm_r = fm_r * 1664525u + 1013904223u;
    return (int)((fm_r >> 8) % (uint32_t)n);
}
static float fm_frand(void)
{
    fm_r = fm_r * 1664525u + 1013904223u;
    return (float)(fm_r >> 8) * (1.0f / 16777216.0f);
}
static float fm_est(const fsec_t *s, float bar_s)   /* a section's length (s), about */
{
    float win = ((float)s->w - (float)s->cut * 0.0625f) * bar_s;
    if (s->kind == FM_THREE)                     /* (the window and its half by turns: three quarters of it) */
        win *= 0.75f;
    else if (s->kind == FM_STUT)                 /* (and two thirds: five sixths) */
        win *= 0.8333f;
    return win * (float)s->passes;
}
static void fm_sec_set(fsec_t *s, int kind, int w, int cut, int passes)
{
    s->kind = (uint8_t)kind;
    s->w = (uint8_t)w;
    s->cut = (uint8_t)cut;
    s->passes = (uint8_t)passes;
    s->gap = 0;
}
static int fm_kind(int k)                        /* a kind whose loops are placed: CH 03's (all, but the dream: its
                                                  * song breaks off by itself), most; CH 12's, less; CH 09's, least;
                                                  * CH 24's, the most of all (but the answering machine: its
                                                  * messages break off by themselves).
                                                  * CH 06, 02 and 62 keep theirs by chance: the computer idling, the
                                                  * rooms' echoes (a loop of their own), the endings held */
{
    return k == ST_SONG || k == ST_WATER || k == ST_DISC || k == ST_DRIVE || k == ST_KARAOKE || k == ST_CORP ||
           k == ST_CHART || k == ST_SLIDE || k == ST_HOLD || k == ST_DESK || k == ST_MALL || k == ST_ESCALATOR ||
           k == ST_ELEVATOR || k == ST_ROOF || k == ST_FOUNT || k == ST_WALTZ || k == ST_CCTV ||
           (k >= ST_PLATFORM && k <= ST_LAUNDRY);
}
static int fm_pick(int kind, uint32_t seed)      /* this record's loops placed? The kinds above, always (筋書き where
                                                  * it starts); the others now and then, faintly (the dream the
                                                  * least): a record in five or ten. Drawn from the record's seed
                                                  * (nothing else draws) */
{
    float base = fm_kind(kind) ? 1.0f : kind == ST_DREAM ? 0.1f : 0.2f, p, v = P[NC_P_FORM];
    uint32_t x = seed;
    p = v <= 0.5f ? base * 2.0f * v : base + (1.0f - base) * 2.0f * (v - 0.5f);   /* (0 none, the middle as each
                                                  * kind, 1 every record) */
    if (p >= 1.0f || p <= 0.0f)
        return p >= 1.0f;
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return (float)(x >> 8) * (1.0f / 16777216.0f) < p;
}
static int fm_plan(int kind, int k)              /* the records other than the song: each kind its own way of being
                                                  * cut (the song's below); their sections, the close's chance.
                                                  * Returns how many */
{
    fsec_t *s = fm_sec;
    int n = 0, i;
    fm_sec_set(&fm_stut, FM_STUT, 1, 13, 8 + fm_irand(5));
    if (kind == ST_DISC) {                       /* a record that skips: a bar caught early and round and round, a long
                                                  * one, then a skip and the threes in either order; it mostly ends
                                                  * skipping */
        fm_sec_set(&s[n], FM_SHORT, 1, 0, 6 + fm_irand(4));
        s[n++].gap = 8;
        fm_sec_set(&s[n++], FM_LONG, k, 0, 2);
        i = fm_irand(2);
        fm_sec_set(&s[n + i], FM_STUT, 1, 13, 6 + fm_irand(4));
        fm_sec_set(&s[n + 1 - i], FM_THREE, 2, 8, 8 + fm_irand(5));
        n += 2;
        fm_close = fm_frand() < 0.7f;
    } else if (kind == ST_DRIVE) {               /* the road: a long one many times round, the lamps (a short one), the
                                                  * long one again; no close, it runs on to its end */
        fm_sec_set(&s[n], FM_LONG, k, 0, k == 8 ? 3 : 3 + fm_irand(2));   /* (eight bars: three times, the most) */
        s[n++].gap = (uint8_t)(8 + 8 * fm_irand(2));
        fm_sec_set(&s[n++], FM_SHORT, 2, 0, 4 + fm_irand(3));
        i = fm_frand() < 0.5f ? 0 : 16;          /* (whole, or a bar short) */
        fm_sec_set(&s[n++], FM_LONG, k, i, 2 + fm_irand(2));
        fm_close = 0;
    } else if (kind == ST_WATER || kind == ST_KARAOKE) {   /* by the water: long ones like the swell (dragged more
                                                  * often, as the tape sags), a short one between; seldom a close.
                                                  * The karaoke: so too (a short one: a line of its words again) */
        fm_sec_set(&s[n], FM_LONG, k, 0, 2 + (fm_frand() < 0.4f));
        s[n++].gap = (uint8_t)(8 + 8 * fm_irand(2));
        fm_sec_set(&s[n++], FM_SHORT, 2, 0, 4 + fm_irand(3));
        fm_sec_set(&s[n++], FM_LONG, k, fm_frand() < 0.6f ? 16 : 8, 2);
        fm_close = fm_frand() < 0.25f;
    } else if (kind == ST_HOLD) {                /* CH 12, less of a hand: the hold music, one stretch round and round,
                                                  * then a bar or two of it; nothing cut across */
        fm_sec_set(&s[n], FM_LONG, k, 0, 3 + fm_irand(3));
        s[n++].gap = (uint8_t)(8 + 8 * fm_irand(2));
        fm_sec_set(&s[n++], FM_SHORT, 2, 0, 4 + fm_irand(3));
        fm_close = 0;
    } else if (kind == ST_CORP || kind == ST_CHART || kind == ST_SLIDE || kind == ST_DESK || kind == ST_CCTV) {
                                                 /* the office's: tidy, a long one, a short one, the long one again;
                                                  * no threes, no close */
        fm_sec_set(&s[n], FM_LONG, k, 0, 2 + (fm_frand() < 0.3f));
        s[n++].gap = (uint8_t)(8 + 8 * fm_irand(2));
        fm_sec_set(&s[n++], FM_SHORT, 2, 0, 4 + fm_irand(3));
        fm_sec_set(&s[n++], FM_LONG, k, 0, 2);
        fm_close = 0;
    } else if (kind == ST_PLATFORM || kind == ST_TAXI || kind == ST_PERFUME) {   /* CH 24: one line of the record and
                                                  * no other: a bar or two caught early and round and round, a skip in
                                                  * it, the same length again, longer still, then the threes; it
                                                  * mostly ends skipping. (The commercial: its four bars whole) */
        int w = kind == ST_PERFUME ? 4 : 1 + fm_irand(2);
        fm_sec_set(&s[n], FM_SHORT, w, 0, w == 1 ? 10 + fm_irand(5) : w == 2 ? 7 + fm_irand(4) : 4 + fm_irand(2));
        s[n++].gap = 8;
        fm_sec_set(&s[n++], FM_STUT, 1, 13, 6 + fm_irand(5));
        fm_sec_set(&s[n++], FM_SHORT, 2, fm_frand() < 0.4f ? 2 : 0, 7 + fm_irand(5));
        fm_sec_set(&s[n++], FM_THREE, 2, 8, 8 + fm_irand(5));
        fm_close = fm_frand() < 0.7f;
    } else if (kind == ST_LAUNDRY) {             /* the machine: round and round, whole bars, nothing cut across */
        fm_sec_set(&s[n], FM_SHORT, 2, 0, 8 + fm_irand(4));
        s[n++].gap = 8;
        fm_sec_set(&s[n++], FM_LONG, k, 0, 3);
        fm_sec_set(&s[n++], FM_SHORT, 2, 0, 8 + fm_irand(5));
        fm_close = 0;
    } else {                                     /* CH 09 (and the lounge), the least of a hand: the shop's music now and then going
                                                  * over a stretch again, a long one twice or three times, later
                                                  * another; nothing short, nothing cut */
        fm_sec_set(&s[n], FM_LONG, k, 0, 2 + fm_irand(2));
        s[n++].gap = (uint8_t)(16 + 8 * fm_irand(2));
        fm_sec_set(&s[n++], FM_LONG, k, 0, 2);
        fm_close = 0;
    }
    return n;
}
static void fm_make(uint32_t seed, float bar_s, float secs, int kind)   /* the record's plan */
{
    static const uint8_t WT[4] = {3, 2, 2, 2};   /* (the plain bars before a long one, a short one, the threes,
                                                  * a skip) */
    fsec_t *s = fm_sec;
    int n = 0, i, k = 8.0f * bar_s > 28.0f ? 4 : 8, three, pb, ws = 1;
    float used = 0.0f, avail;
    fm_r = seed * 2654435761u ^ 0x2545f491u;
    fm_i = fm_from = fm_closed = 0;
    fm_cur = -1;
    if (kind != ST_SONG)
        n = fm_plan(kind, k);
    else {
        s[n].kind = FM_LONG;                     /* on the first chorus, or the second */
        s[n].w = (uint8_t)k;
        s[n].cut = 0;
        s[n].gap = (uint8_t)(8 + 8 * fm_irand(2));
        s[n].passes = 2;
        if (fm_frand() < 0.25f)
            s[n].passes++;
        n++;
        s[n].kind = FM_LONG;                     /* again, short of its bars */
        s[n].w = (uint8_t)k;
        s[n].cut = fm_frand() < 0.7f ? 16 : 6;
        s[n].passes = (uint8_t)(2 + (fm_frand() < 0.3f));
        n++;
        three = fm_irand(2);                     /* the short one and the threes, in either order */
        for (i = 0; i < 2; i++, n++) {
            int th = i == three;
            s[n].kind = th ? FM_THREE : FM_SHORT;
            s[n].w = 2;
            s[n].cut = th ? 8 : 0;
            s[n].passes = (uint8_t)(th ? 8 + fm_irand(5) : 5 + fm_irand(3));
        }
        fm_stut.kind = FM_STUT;
        fm_stut.w = 1;
        fm_stut.cut = 13;
        fm_stut.gap = 0;
        fm_stut.passes = (uint8_t)(8 + fm_irand(5));
        fm_close = fm_frand() < 0.5f;            /* (the stutter to close: one record in two) */
    }
    avail = secs - (float)(s[0].gap + 8) * bar_s - (kind == ST_SONG || fm_close ? fm_est(&fm_stut, bar_s) : 0.0f);
    /* (eight plain bars before the close) */
    for (i = 0; i < n; i++)
        used += fm_est(&s[i], bar_s);
    while (n > 2 && used + 8.0f * bar_s * (float)(n - 1) > avail) {   /* a short record: the song's second long one
                                                  * goes, then the last (the others': the last) */
        int d = kind == ST_SONG && n == 4 ? 1 : n - 1;
        used -= fm_est(&s[d], bar_s);
        for (i = d; i < n - 1; i++)
            s[i] = s[i + 1];
        n--;
    }
    pb = (int)((avail - used) / bar_s);
    for (i = 1; i < n; i++)
        ws += WT[s[i].kind];
    for (i = 1; i < n; i++) {                    /* the plain bars spread, in fours */
        int g = ((pb > 0 ? pb : 0) * WT[s[i].kind] / ws + 2) / 4 * 4;
        s[i].gap = (uint8_t)(g < 8 ? 8 : g > 64 ? 64 : g);
    }
    fm_n = n;
#if defined NC_DEBUG
    fprintf(stderr, "form:");
    for (i = 0; i < n; i++)
        fprintf(stderr, " [%d: gap %d, %d bars - %d/4 beat, %d passes]", s[i].kind, s[i].gap, s[i].w, s[i].cut, s[i].passes);
    fprintf(stderr, " close %d passes (%s); %.0f s, bar %.2f s\n", fm_stut.passes, fm_close ? "on" : "off", (double)secs,
            (double)bar_s);
#endif
}
static int fm_due(uint32_t t0)                   /* a section from this bar? (fm_cur: which; FM_MAX: the close) */
{
    float bar_s = 4.0f * c.beat / SR, lp = pmul(P[NC_P_LOOP], 3.0f), ch = pmul(P[NC_P_LOOP], 2.5f),
          left = (float)(int32_t)(rec_end - t0) / SR;
    fm_cur = -1;
    if (fm_closed || lp <= 0.0f)
        return 0;
    if (fm_close && left < fm_est(&fm_stut, bar_s) + bar_s) {   /* the close */
        fm_closed = 1;
        if (ch <= 0.0f)
            return 0;
        fm_closed = 2;
        fm_cur = FM_MAX;
        return 1;
    }
    while (fm_i < fm_n) {
        const fsec_t *s = &fm_sec[fm_i];
        if (bar % 4 != 0 || bar < fm_from + (int)((float)s->gap / fm_clampf(lp, 0.33f, 3.0f) + 0.5f))
            return 0;
        if (fm_est(s, bar_s) + fm_est(&fm_stut, bar_s) + 2.0f * bar_s > left) {   /* (no room left for it) */
            fm_i++;
            continue;
        }
        if ((s->kind == FM_THREE || s->kind == FM_STUT) && fm_frand() >= ch) {   /* (CHOP down: the threes and the
                                                  * skips the less often, none at 0) */
            fm_i++;
            continue;
        }
        fm_cur = fm_i++;
        return 1;
    }
    return 0;
}
static void fm_begin(uint32_t t0)                /* the section fm_cur from here */
{
    const fsec_t *s = fm_cur == FM_MAX ? &fm_stut : &fm_sec[fm_cur];
    float b4 = 4.0f * (float)s->w - 0.25f * (float)s->cut;   /* (the window, in beats) */
    pr_chop = s->kind == FM_THREE ? 1 | 4 : s->kind == FM_STUT ? 1 | 4 | 8 : 0;
    pr_win = 0;
    pr_pat = (uint8_t)fm_irand(256);
    if (pr_pat == 0 || pr_pat == 255)
        pr_pat = 0x5A;
    pr_bars = s->w;
    pr_len = (uint32_t)(b4 * c.beat) & ~(BLK - 1u);
    pr_hl = (uint32_t)((float)pr_len * (s->kind == FM_STUT ? 0.6667f : 0.5f)) & ~(BLK - 1u);
    pr_drag = 0.0f;
    if (s->kind == FM_LONG && fm_frand() < (st_kind == ST_WATER ? 0.9f : 0.6f) * pmul(P[NC_P_DRAG], 1.6f))
        pr_drag = 0.003f + 0.004f * fm_frand();
    pr_passes = s->passes + (s->kind <= FM_SHORT && S[1] > 0.6f ? 1 : 0);
    pr_t0 = t0;
    gen_limit = t0 + pr_len;
    lg_n = lg_nb = 0;
    pr_mode = PR_REC;
    nc_loops++;
    if (s->kind == FM_LONG && fm_frand() < pd_cur->muf) {   /* muffled from here, open within half a minute */
        int k = 1 + fm_irand(pr_passes - 1);
        while (k > 1 && (float)k * (float)pr_len > 30.0f * SR)
            k--;
        ev_add(t0, K_MUF, 0, 0, 0, 1, 1, (uint32_t)(450 + fm_irand(500)));
        ev_add(t0 + (uint32_t)k * pr_len, K_MUF, 0, 0, 0, 1, 1, 0);
    }
#if defined NC_DEBUG
    fprintf(stderr, "loop at %.1f s: %d bars, len %.2f s, %d passes, chop %d pat %02x beat %.4f odd %.2f drag %.4f "
            "bar %d form %d\n", t0 / SR, s->w, pr_len / SR, pr_passes, pr_chop, pr_pat, c.beat / SR,
            (float)s->w * 4.0f - (float)pr_len / c.beat, pr_drag, bar, s->kind);
#endif
}

static void loop_begin(uint32_t t0)              /* keep the bars from here: a loop of 11-28 s or so, as played */
{
    const prod_t *pd = pd_cur;
    float bar_s = 4.0f * c.beat / SR;
    int w;
    if (fm_cur >= 0) {                           /* (the form's) */
        fm_begin(t0);
        return;
    }
    w = pd->bars[irand(2)];
    while (w > 1 && (float)w * bar_s > 28.0f)
        w /= 2;
    while (w < 8 && (float)w * bar_s < 6.0f)
        w *= 2;
    pr_chop = 0;
    pr_win = 0;
    if (frand() < pd->chop * 0.5f * pmul(P[NC_P_LOOP], 2.5f)) {   /* a chop: two bars (four if fast), many times
                                                  * (as often as the loops: SEQ's K1) */
        pr_chop = 1 | (frand() < pd->gap ? 2 : 0);
        w = bar_s < 1.6f ? 4 : 2;
        pr_pat = (uint8_t)irand(256);
        if (pr_pat == 0 || pr_pat == 255)
            pr_pat = 0x5A;
    }
    pr_bars = w;
    pr_len = (uint32_t)((float)w * 4.0f * c.beat);
    if (frand() < pd->odd)                       /* cut off the beat: the meter limps where it starts again */
        pr_len -= (uint32_t)((0.5f + 0.5f * (float)irand(3)) * c.beat);
    pr_len &= ~(BLK - 1u);                       /* whole chunks: each time round on the same grid (the voice's
                                                  * glides and vibrato step once a chunk: off it, they came out
                                                  * a little different every time) */
    pr_drag = !pr_chop && frand() < 0.6f * pmul(P[NC_P_DRAG], 1.6f) ? 0.003f + 0.004f * frand() : 0.0f;   /* a splice that drags, the same
                                                  * every time round */
    pr_passes = pr_chop ? 6 + irand(7) : 2 + irand(3) + (S[1] > 0.6f ? 1 : 0);
    if (!pr_chop && frand() < 0.2f + 0.2f * S[1])   /* sometimes it just goes on (a minute and more) */
        pr_passes += 2 + irand(4);
    pr_t0 = t0;
    gen_limit = t0 + pr_len;
    lg_n = lg_nb = 0;
    pr_mode = PR_REC;
    nc_loops++;
    if (!pr_chop && frand() < pd->muf) {         /* muffled from here, opening at a later pass's start */
        int k = 1 + irand(pr_passes - 1);
        if (st_kind == ST_SONG)                  /* (a song that stays: open within half a minute) */
            while (k > 1 && (float)k * (float)pr_len > 30.0f * SR)
                k--;
        ev_add(t0, K_MUF, 0, 0, 0, 1, 1, (uint32_t)(450 + irand(500)));
        ev_add(t0 + (uint32_t)k * pr_len, K_MUF, 0, 0, 0, 1, 1, 0);
    }
#if defined NC_DEBUG
    fprintf(stderr, "loop at %.1f s: %d bars, len %.2f s, %d passes, chop %d pat %02x beat %.4f odd %.2f drag %.4f "
            "bar %d form -1\n", t0 / SR, w, pr_len / SR, pr_passes, pr_chop, pr_pat, c.beat / SR,
            (float)w * 4.0f - (float)pr_len / c.beat, pr_drag, bar);   /* (as the form's: the spec's tools read both) */
#endif
}

static int rec_passes(uint32_t len)             /* REC: the section's times round as it is caught (the first, as it
                                                  * was, with them): about six, so a short one is soon done; 1.5 s in
                                                  * all at the least (a stammer), 20 s at the most; twice at least */
{
    float s = (float)len / SR, all = fm_clampf(6.0f * s, 1.5f, 20.0f);
    int n = (int)(all / s + 0.5f);
    return n < 2 ? 2 : n > 32 ? 32 : n;
}
#if defined PLAT_HOST
int nc_rec_lot = -1;                             /* (a test: REC's lot, fixed, percent; -1: drawn) */
#endif
static uint32_t rec_len(void)                    /* REC: how much it takes, by lot: mostly short (a stammer, half a
                                                  * beat, a beat), now and then two beats, a bar, two; 7 s at the
                                                  * most (halved till it fits) */
{
    float b = c.beat / SR, s, u = frand();
#if defined PLAT_HOST
    if (nc_rec_lot >= 0)
        u = (float)nc_rec_lot / 100.0f;
#endif
    if (u < 0.30f) {                             /* a stammer: a sixteenth or a thirty-second, in 0.08 .. 0.3 s */
        s = b * (irand(2) ? 0.25f : 0.125f);
        while (s > 0.3f)
            s *= 0.5f;
        while (s < 0.08f)
            s *= 2.0f;
    } else
        s = b * (u < 0.50f ? 0.5f : u < 0.70f ? 1.0f : u < 0.82f ? 2.0f : u < 0.94f ? 4.0f : 8.0f);
    while (s > 7.0f)
        s *= 0.5f;
    return (uint32_t)(s * SR) & ~(BLK - 1u);
}
static void loop_catch(uint32_t t0)              /* REC (where it can't be at once): from this bar, as much as the lot
                                                  * says, the section, played over as it was (no chop, no drag, no
                                                  * muffle) */
{
    pr_chop = 0;
    pr_win = 1;
    pr_bars = 1;
    pr_len = rec_len();
    pr_drag = 0.0f;
    pr_passes = rec_passes(pr_len);
    rs_n = 0;
    rs_pending = 1;
    pr_rs = 1;
    pr_t0 = t0;
    gen_limit = t0 + pr_len;
    rr = 1;
    rr_last = 0;
    rr_t0 = t0;
    rr_wend = gen_limit;
    lg_n = lg_nb = 0;
    pr_mode = PR_REC;
    nc_loops++;
#if defined NC_DEBUG
    fprintf(stderr, "caught at %.1f s: len %.3f s\n", t0 / SR, pr_len / SR);
#endif
}

static void seam_at(uint32_t t, uint32_t clk)     /* clk 1: the loop's start (its clock noted), 2: a pass (the clock
                                                  * set back) */
{
    ev_t e;
    e.t = t;
    e.dur = 0;
    e.aux = clk;
    e.r = e.vel = 0.0f;
    e.kind = K_SEAM;
    e.p = e.note = 0;
    e.sd = 0;
    ev_push(&e);
}
extern volatile uint32_t nc_bars;              /* (bars begun, for the picture: each bar queued, made or
                                                  * played again) */
static void loop_last(uint32_t base, uint32_t plen)   /* the last time round: the song goes on after it */
{
    if (pr_rs == 1) {
        rr_last = 1;
        rr_end = base + plen;
    }
    seam_at(base + plen, 0);
    busy_until = base + plen;
    if (!(pr_chop & 8) && frand() < 0.18f && !lingering &&   /* sometimes the tape is stopped first (its last
                                                  * moment, slowing; */
        (int32_t)(base + plen + (uint32_t)(4.0f * SR) - rec_end) < 0 &&   /* not where the record ends; REC's section,
                                                  * short, only if it is still to come) */
        (!pr_rs || (int32_t)(base + plen - (uint32_t)(1.25f * SR) - now) >= 0))
        ev_add(base + plen - (uint32_t)(1.25f * SR), K_LINGER, 32, 0, (uint32_t)(1.25f * SR), 1, 1,
               (uint32_t)(0.4f * TAPE_SR));   /* (1.2 s to come to rest) */
#if defined NC_DEBUG
    fprintf(stderr, "loop ends at %.1f s (bars %d)\n", (base + plen) / SR, lg_nb);
#endif
    pr_mode = PR_PLAY;
    pr_win = 0;
    pr_rs = 0;
    gen_limit = 0;
    fm_from = bar;                               /* (the form's next: plain bars from here) */
}
static void loop_end_now(void)                   /* (REC held: the section forgotten) whole passes queued: the loop
                                                  * ends where the one queued ends */
{
    seam_at(pr_base, 0);
    busy_until = pr_base;
    pr_mode = PR_PLAY;
    pr_win = 0;
    pr_rs = 0;
    gen_limit = 0;
    fm_from = bar;
}
static void rs_store(void)                       /* the loop kept, whole: REC's section from now */
{
    rs_n = lg_n;
    rs_len = pr_len;
    nc_rs_ms = (uint32_t)((float)pr_len * (1000.0f / SR) + 0.5f);
    rs_pending = 0;
    if (nc_held == 2)
        nc_held = 3;
}
static uint32_t loop_queue_cut(void)             /* a chop cut in time: a pass, the window whole or its first part */
{
    uint32_t base = pr_base, plen = (pr_pat >> (pr_pass & 7)) & 1 ? pr_len : pr_hl;
    int i;
    nc_bars++;
    seam_at(base, 2);
    for (i = 0; i < lg_n; i++)
        if (lg[i].t < plen) {
            ev_t e = lg[i];
            e.t += base;
            ev_push(&e);
        }
    pr_base = base + plen;
    if (++pr_pass >= pr_passes)
        loop_last(base, plen);
    return base + plen;
}
static uint32_t loop_queue_win(void)             /* REC's window, a pass: what rang as it was pressed struck again
                                                  * at the seam (a splice), then the rest as it was */
{
    uint32_t base = pr_base;
    int i;
    nc_bars++;
    seam_at(base, 2);
    for (i = 0; i < lg_n; i++)
        if (lg[i].t < pr_len) {
            ev_t e = lg[i];
            e.t += base;
            ev_push(&e);
        }
    pr_base = base + pr_len;
    if (++pr_pass >= pr_passes)
        loop_last(base, pr_len);
    return base + pr_len;
}
static uint32_t loop_queue(void);
static void rec_now(uint32_t ts)                 /* REC: from when it went down (just now), wherever in the bar it
                                                  * falls, whatever plays (the song, a loop, REC's own again), as much
                                                  * as the lot says: the section, played over a few times. The first
                                                  * time round goes on as it was (to where REC was let go, if the
                                                  * section was over by then); from the second, what rang as it was
                                                  * pressed rings again from the start, cut where the section ends */
{
    int i;
    uint32_t len = rec_len(), lo = (uint32_t)(0.06f * SR) & ~(BLK - 1u);
    if (pr_mode == PR_LOOP && (int32_t)(ts + len - next_bar) > 0)   /* (a loop's: its next queued, to take from) */
        next_bar = loop_queue();
    if (pr_mode == PR_LOOP)                      /* (and no further than it is queued: halved till it fits) */
        while ((int32_t)(ts + len - next_bar) > 0 && len > lo)
            len = (len / 2u) & ~(BLK - 1u);
    pr_chop = 0;
    pr_win = 1;
    pr_bars = 1;
    pr_len = len;
    pr_drag = 0.0f;
    pr_passes = rec_passes(pr_len);
    rs_n = 0;
    rs_pending = 1;
    rec_want = 0;
    pr_rs = 1;
    pr_t0 = ts;
    gen_limit = (int32_t)(ts + pr_len - now) > 0 ? ts + pr_len : now;   /* (over already: again from now) */
    rr = 1;
    rr_last = 0;
    rr_t0 = ts;
    rr_wend = gen_limit;
    lg_n = lg_nb = 0;
    for (i = 0; i < hr_cnt; i++) {               /* what was queued before now: ringing as it went down (struck again
                                                  * at each pass's start, for what is left), or played since */
        const ev_t *h = &hr[i];
        int32_t a = (int32_t)(h->t - ts);
        if (lg_n >= LOGN || (int32_t)(h->t - now) >= 0)   /* (still queued: below) */
            continue;
        if (a < 0) {
            if ((h->kind == K_NOTE || h->kind == K_VOX || h->kind == K_GTR) &&
                (int32_t)(h->t + h->dur - ts) > (int32_t)(0.08f * SR)) {
                lg[lg_n] = *h;
                lg[lg_n].dur = h->t + h->dur - ts;
                lg[lg_n++].t = 0;
            }
        } else if (a < (int32_t)pr_len) {
            lg[lg_n] = *h;
            lg[lg_n++].t = (uint32_t)a;
        }
    }
    for (i = 0; i < ev_n;) {                     /* queued from here: kept (past the window's end: never heard) */
        if (musical(ev[i].kind) && (int32_t)(ev[i].t - ts) >= 0) {
            if ((int32_t)(ev[i].t + (uint32_t)(0.01f * SR) - gen_limit) >= 0) {
                ev[i] = ev[--ev_n];
                continue;
            }
            if (lg_n < LOGN) {
                lg[lg_n] = ev[i];
                lg[lg_n++].t = ev[i].t - ts;
            }
        }
        i++;
    }
    for (i = 0; i < ev_n;) {                     /* (a loop's seams and a tape's stopping queued: let go; REC's own
                                                  * from here) */
        if (ev[i].kind == K_SEAM || ev[i].kind == K_LINGER) {
            ev[i] = ev[--ev_n];
            continue;
        }
        i++;
    }
    if ((int32_t)(next_bar - gen_limit) > 0)     /* (the bars made already go past the window's end: the next looked
                                                  * at from there, so the first pass again is queued in time) */
        next_bar = gen_limit;
    pr_mode = PR_REC;
    pr_pass = 0;
    pr_qbar = 0;
    nc_loops++;
    seam_at(ts, 3);                              /* the loop's start (nothing cut: the first time round as it is) */
#if defined NC_DEBUG
    fprintf(stderr, "caught now at %.2f s (from %.2f s): len %.3f s, %d passes, %d kept so far\n", now / SR,
            ts / SR, pr_len / SR, pr_passes, lg_n);
#endif
}
static void rs_play(uint32_t t0)                 /* a loop of the set's own begun at t0 (its passes, chop, drag and
                                                  * muffle drawn), played with REC's section: as long in all, near
                                                  * enough (a chop too); a chop cut in time */
{
    int n = (int)((float)pr_passes * (float)pr_len / (float)rs_len + 0.5f);
    pr_passes = n < 2 ? 2 : n > 16 ? 16 : n;
    if (pr_chop) {
        pr_chop = 1 | 4;
        pr_hl = (rs_len / 2u) & ~(BLK - 1u);
        pr_win = 0;
    } else
        pr_win = 1;
    pr_len = rs_len;
    lg_n = rs_n;
    lg_nb = 0;
    pr_rs = 2;
    nc_rs_plays++;
    pr_mode = PR_LOOP;
    pr_pass = 0;
    pr_qbar = 0;
    pr_base = t0;
    gen_limit = t0;
#if defined NC_DEBUG
    fprintf(stderr, "loop at %.1f s with REC's section: len %.2f s, %d passes, chop %d\n", t0 / SR, pr_len / SR,
            pr_passes, pr_chop);
#endif
}
static void ev_drop(uint32_t from, uint32_t to, int seams)   /* (REC) the music queued from, up to to (0: on), never
                                                  * heard; with seams, the seams and the tape's stopping too, to to
                                                  * itself (a loop's end) */
{
    int i;
    for (i = 0; i < ev_n;) {
        int k = ev[i].kind, sm = k == K_SEAM || k == K_LINGER;
        int32_t a = (int32_t)(ev[i].t - from), b = to ? (int32_t)(ev[i].t - to) : -1;
        if (a >= 0 && ((musical(k) && b < 0) || (seams && sm && b <= 0))) {
            ev[i] = ev[--ev_n];
            continue;
        }
        i++;
    }
}
static void rec_stop(uint32_t t)                 /* REC held as its section is caught or plays over: the song again
                                                  * from here */
{
    if (pr_rs == 1) {                            /* (times round queued ahead: none of them heard) */
        ev_drop(t, 0, 1);
        pr_mode = PR_PLAY;
        pr_win = 0;
        pr_rs = 0;
        gen_limit = 0;
        fm_from = bar;
        next_bar = t;
    } else if (rr_last) {                        /* (its last time round queued: the rest of it, its end) */
        ev_drop(t, rr_end, 1);
        if (next_bar == rr_end)                  /* (the song's next bar not made yet: from here) */
            next_bar = t;
    }
    rr = 0;
    rr_last = 0;
    seam_at(t, 0);
    busy_until = t;
#if defined NC_DEBUG
    fprintf(stderr, "REC held as its section plays, at %.2f s: the song again\n", t / SR);
#endif
}
static uint32_t loop_queue(void)                 /* the next kept bar, played again; returns when the next is due */
{
    uint32_t base = pr_base, plen = pr_len;
    int i, half = lg_nb / 2, nb = lg_nb;
    if (pr_win)
        return loop_queue_win();
    if (pr_chop & 4)
        return loop_queue_cut();
    nc_bars++;
    if (pr_chop && half > 0 && !((pr_pat >> (pr_pass & 7)) & 1)) {   /* a chop: this pass the first half */
        nb = half;
        plen = pr_chop & 2 ? pr_len : lg_bt[half] & ~(BLK - 1u);
    }
    if (pr_qbar == 0)
        seam_at(base, 2);
#if defined NC_DEBUG
    if (pr_qbar == 0)
        fprintf(stderr, "pass %d at %.2f s (now %.2f)\n", pr_pass, base / SR, now / SR);
#endif                        /* the loop starts again: what rang is cut */
    nc_sbar = lg_sb[pr_qbar];                    /* (the words: this bar's line again) */
    for (i = lg_bar[pr_qbar]; i < lg_bar[pr_qbar + 1]; i++) {
        ev_t e = lg[i];
        e.t += base;
        ev_push(&e);
    }
    if (++pr_qbar < nb)
        return base + lg_bt[pr_qbar];
    pr_qbar = 0;
    if (nb < lg_nb && plen > lg_bt[half])        /* the half, then a silence */
        seam_at(base + lg_bt[half], 0);
    pr_base = base + plen;
    if (++pr_pass >= pr_passes)
        loop_last(base, plen);
    return base + plen;
}

/* ARP: the chord heard spilled now and then, broken, up or down (or up and back), by its kind's own instrument; its
 * own chance (the song's as it was: none spilled, nothing of it drawn) */
static const uint8_t SPILL_P[NC_NKIND] = {
    P_EP, P_EP, P_EP, P_EP, P_BELL, P_EP,        /* the face's */
    P_VIB, P_EP, P_VIB, P_MAR, P_MAR, P_BELL,    /* the mall's, the office's */
    P_EP, P_EP, P_EP, P_EP, P_VIB, P_EP,         /* the echoes', the endings' */
    P_EP, P_VIB, P_EP, P_VIB, P_EP, P_BOX,       /* the night's */
    P_EP, P_VIB, P_VIB, P_VIB, P_EP, P_EP,       /* the rest */
    P_EP, P_EP, P_EP, P_EP, P_EP, P_EP,
    P_EP, P_VIB, P_EP, P_VIB, P_VIB, P_EP,       /* the city's */
};
static uint32_t sp_r = 0x5f1e3a2bu;
static float sp_rand(void)
{
    sp_r = sp_r * 1664525u + 1013904223u;
    return (float)(sp_r >> 8) * (1.0f / 16777216.0f);
}
static void spill_note(float b, int patch, int m, float len, float vel)   /* (the hour's instruments, as note()'s) */
{
    if (hour == 1 && patch == P_MAR) {
        vel *= 1.7f;
        patch = P_VIB;
    }
    ev_add(at(b), K_SPILL, patch, m, (uint32_t)(len * c.beat), vel, c.r, 0);
}
static void spill(void)
{
    static const float STEP[8] = {1.0f, 0.75f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f, 1.0f / 12.0f};
    float a = P[NC_P_SPILL], step = STEP[(int)(P[NC_P_SPEED] * 7.99f)], b, len;
    int m[16], nm = 0, k, o, i, n, at, dir, s, mid = 48 + (int)(P[NC_P_HIGH] * 36.0f + 0.5f);
    uint32_t sd = ev_sd;
    if (sp_rand() >= 0.12f + 0.88f * a)          /* a bar in eight, a little; every bar, all the way */
        return;
    for (o = -1; o <= 3; o++)                    /* the chord's tones about its middle, low to high */
        for (k = 0; k < 7; k += 2) {
            int t = c.key + (st_kind >= ST_PLATFORM ? ct_arp(k / 2) : tone(sp_deg, k)) + 12 * o, j;
            if (t < mid - 8 || t > mid + 15 || nm >= 16)
                continue;
            for (j = nm; j > 0 && m[j - 1] > t; j--)
                m[j] = m[j - 1];
            m[j] = t;
            nm++;
        }
    if (nm < 2)
        return;
    n = 3 + (int)(sp_rand() * (1.0f + 5.0f * a));   /* 3 .. 8 notes (a bar's worth at most) */
    if ((float)n * step > 4.5f)
        n = (int)(4.5f / step);
    dir = (int)(sp_rand() * 3.0f);               /* up, down, up and back */
    b = 0.5f * (float)(int)(sp_rand() * 6.0f);   /* (from an eighth of the bar's first three beats) */
    len = fm_minf(4.0f, step * (0.6f + 6.0f * P[NC_P_TAIL]));
    at = dir == 1 ? nm - 1 : 0;
    s = dir == 1 ? -1 : 1;
    for (i = 0; i < n; i++) {
        spill_note(b + step * (float)i, SPILL_P[st_kind], m[at], len, (i ? 0.36f : 0.44f) * (1.0f - 0.04f * (float)i));
        if (dir == 2 && i == (n - 1) / 2)
            s = -s;
        at += s;
        if (at < 0 || at >= nm) {                /* (an end: back the other way) */
            s = -s;
            at += 2 * s;
        }
    }
    ev_sd = sd;                                  /* (the song's notes as they were) */
}

/* one bar of the channel's song; returns its length in samples */
static uint32_t bar_next(uint32_t t0)
{
    nc_bars++;
    const style_t *st = st_cur;
    uint32_t len;
    int b;
    if (pr_mode == PR_REC && pr_win && (int32_t)(t0 - gen_limit) >= 0) {   /* (REC's window ended before this bar:
                                                  * it plays again from its end, nothing of this bar made) */
        if (rs_pending)
            rs_store();
        pr_mode = PR_LOOP;
        pr_pass = 1;
        pr_qbar = 0;
        pr_base = gen_limit;
        return gen_limit - t0;
    }
    c.t0 = t0;
    c.r = rate_now();
    c.beat = 60.0f / (float)song.tempo / c.r * SR;
    c.deg = song.prog[bar % song.nprog];
    sp_deg = c.deg;
    c.key = song.key;
    if (st->rise) {                              /* the key climbs, and, an octave up, starts again lower */
        c.key += 2 * ((bar / 4) % 6);
        if (c.key > 59)
            c.key -= 12;
    }
    echo_t = fm_minf(5.5f, c.beat * ECHO_B[st_kind] / SR);
    if (!lingering)
        tape_len_t = echo_t * TAPE_SR;
    if (rec_want && pr_mode == PR_PLAY && !lingering && !rec_ending) {   /* REC: from this bar, whatever bar */
        rec_want = 0;
        nc_held = 2;
        loop_catch(t0);
        seam_at(t0, 1);
    } else if (pr_mode == PR_PLAY && bar > 1 && (fm_on || bar % 4 == 0) && !lingering && !rec_ending &&
        (int32_t)(t0 - rec_end) < 0 && (int32_t)(t0 - linger_plan) > 0 && bar >= intro_bar && bar != rs_skip &&
        (fm_on ? fm_due(t0) :                    /* (the form's: placed) */
                 frand() < pd_cur->loop * 0.55f * (4.0f * c.beat / SR) * (0.5f + S[1]) * (bar % 8 == 0 ? 5.0f : 3.0f) *
                               pmul(P[NC_P_LOOP], 3.0f))) {
        /* at a phrase's start (most at a section's), by the bar's length (slow programmes as readily, a second, as
         * fast ones) */
        loop_begin(t0);
        if (rs_n > 0) {                          /* REC's section kept: the loop is it, from here (this bar made
                                                  * after it) */
            rs_play(t0);
            rs_skip = bar;
            return 0;
        }
        seam_at(t0, 1);                          /* the loop's start: a cut, the clock noted */
    }
    if (pr_mode == PR_REC) {
        if (lg_n + 64 > LOGN || lg_nb >= LOGB) { /* no more room: the loop ends here, at a bar */
            pr_len = t0 - pr_t0;
            gen_limit = t0;
            if (pr_rs == 1)
                rr_wend = t0;
            lg_bar[lg_nb] = (uint16_t)lg_n;
            if (rs_pending)
                rs_store();
            pr_mode = PR_LOOP;
            pr_pass = 1;
            pr_qbar = 0;
            pr_base = t0;
            return 0;
        }
        lg_bar[lg_nb] = (uint16_t)lg_n;
        lg_bt[lg_nb] = t0 - pr_t0;
        lg_sb[lg_nb] = (uint32_t)bar;
        lg_nb++;
    }
    switch (st_kind) {
    case ST_SONG: arr_song(); break;
    case ST_WATER: arr_water(); break;
    case ST_DISC: arr_disc(); break;
    case ST_HAZE: arr_haze(); break;
    case ST_DIALOGS: arr_dialogs(); break;
    case ST_DESKTOP: arr_desktop(); break;
    case ST_MALL: arr_mall(); break;
    case ST_ESCALATOR: arr_escalator(); break;
    case ST_ELEVATOR: arr_elevator(); break;
    case ST_CORP: arr_corp(); break;
    case ST_CHART: arr_chart(); break;
    case ST_SLIDE: arr_slide(); break;
    case ST_ECHO_SUNG:
    case ST_ECHO_SAX:
    case ST_ECHO_KEYS: arr_echo(); break;
    case ST_DRIVE: arr_drive(); break;
    case ST_SAVER: arr_saver(); break;
    case ST_ROOF: arr_roof(); break;
    case ST_HOLD: arr_hold(); break;
    case ST_REV: arr_rev(); break;
    case ST_BOX: arr_box(); break;
    case ST_DREAM: arr_dream(); break;
    case ST_LOAD: arr_load(); break;
    case ST_FOUNT: arr_fount(); break;
    case ST_DESK: arr_desk(); break;
    case ST_WALL: arr_wall(); break;
    case ST_SEATS: arr_seats(); break;
    case ST_KARAOKE: arr_karaoke(); break;
    case ST_WALTZ: arr_waltz(); break;
    case ST_DOME: arr_dome(); break;
    case ST_CCTV: arr_cctv(); break;
    case ST_POOL: arr_pool(); break;
    case ST_ISLE: arr_isle(); break;
    case ST_PLATFORM: arr_platform(); break;
    case ST_LOUNGE: arr_lounge(); break;
    case ST_TAXI: arr_taxi(); break;
    case ST_PERFUME: arr_perfume(); break;
    case ST_LAUNDRY: arr_laundry(); break;
    case ST_TAPE: arr_tape(); break;
    default: arr_end(); break;
    }
    if (P[NC_P_SPILL] > 0.0f)                    /* ARP */
        spill();
    if (pr_mode == PR_PLAY && !rec_ending && (int32_t)(t0 - rec_end) < 0 &&   /* a fragment may catch: on a beat,
                                               * a whole number of beats long, as long as the tape (not once the
                                               * record is to end: its ending would wait for it; */
        (!fm_on || !fm_close || (int32_t)(rec_end - t0) > (int32_t)(30.0f * SR))) {   /* nor, in the form, where it would be in
                                               * the close's way) */
        float p = (0.004f + S[1] * 0.025f) * st->lp * pmul(P[NC_P_FRAG], 3.0f);   /* (rarer than the loops: they
                                                  * are the main thing) */
        for (b = 0; b < 4; b++) {
            uint32_t ts = at((float)b);
            int ok = (int32_t)(ts - linger_plan) > (int32_t)(2.0f * SR) && bar >= intro_bar,
                want = frand() < p;
            int nl = 0, k, loops;
            float L, D;
            if (!ok || !want)
                continue;
            for (k = 0; k < st->nlens; k++)
                if ((float)st->lens[k] * c.beat / SR <= 5.5f)
                    nl = k + 1;
            k = nl ? (int)(frand() * (float)nl * (0.4f + S[1] * 0.6f)) : 0;
            if (nl && k >= nl)
                k = nl - 1;
            L = nl ? (float)st->lens[k] * c.beat : c.beat;
            if (L > 5.5f * SR)
                L = 5.5f * SR;
            loops = 3 + (int)(frand() * (4.0f + S[1] * 10.0f));
            D = fm_minf(L * (float)loops, fm_maxf(3.0f * L, (8.0f + S[1] * 16.0f) * st->hold * SR));
            {
                const prod_t *pd = pd_cur;
                int fl = (frand() < pd->chop ? 1 : 0) | (frand() < pd->gap ? 2 : 0) | (frand() < pd->stretch ? 4 : 0) |
                         (frand() < 0.12f ? 8 : 0) | (frand() < 0.2f ? 16 : 0);   /* some backwards; some slower */
                int pat = irand(256);
                uint32_t late = 0;
                float skew = 0.0f;
                if ((float)((pat * 73 + 41) & 255) < 256.0f * OFFB[st_kind]) {   /* off the beat (by its own chance,
                                                  * a sixteenth, an eighth or three): caught on the beat, the window a
                                                  * little further back (the repeats' beat off the song's); or caught
                                                  * that much after it (the beat kept, the seam in a note) */
                    float off = 0.25f * (float)(1 + pat % 3) * c.beat;
                    if (pat & 128)
                        skew = off / SR * TAPE_SR;
                    else
                        late = (uint32_t)off;
                }
                ev_add(ts + late, K_LINGER, fl, pat, (uint32_t)D, 1.0f + skew, c.r, (uint32_t)(L / SR * TAPE_SR));
                linger_plan = ts + late + (uint32_t)D;
                if (late || skew > 0.0f)
                    nc_offbeats++;
#if defined NC_DEBUG
                if (late || skew > 0.0f)
                    fprintf(stderr, "fragment off the beat at %.2f s: %s %.2f beat\n", ts / SR, late ? "late" : "back",
                            (late ? (float)late : skew * SR / TAPE_SR) / c.beat);
#endif
            }
            break;
        }
    }
    if ((hour == 3 || st_kind == ST_END_RADIO || hour == NC_RERUN) && !weak_len &&
        frand() < 4.0f * c.beat / SR * (1.0f / 70.0f)) {   /* the broadcast's end, and the radio falling asleep: now
                                                  * and then the signal weakens a moment (about once a minute); the
                                                  * rerun: its tracking lost a moment */
        weak_at = at((float)irand(4));
        weak_len = (uint32_t)((0.2f + 0.4f * frand()) * SR);
        nc_weaks++;
    }
    if (frand() < S[3] * 0.4f + (hour == NC_RERUN ? 0.12f : 0.0f))   /* the wear: now and then the sound drops out
                                                  * (the rerun's tape: more often) */
        ev_add(at((float)irand(4)), K_DROP, 0, 0, (uint32_t)((0.06f + 0.15f * frand()) * SR), 1, c.r, 0);
    nc_sbar = (uint32_t)bar;
    bar++;
    len = (uint32_t)(4.0f * c.beat);
    nc_sbar_ms = (uint32_t)((float)len * (1000.0f / SR));
    if (pr_mode == PR_REC && (int32_t)(t0 + len + 64u - gen_limit) >= 0) {   /* the last kept bar: from the loop's end, it
                                                  * plays again */
        lg_bar[lg_nb] = (uint16_t)lg_n;
        if (rs_pending)
            rs_store();
        pr_mode = PR_LOOP;
        pr_pass = 1;
        pr_qbar = 0;
        pr_base = gen_limit;
#if defined NC_DEBUG
        fprintf(stderr, "kept %d bars, %d events; replay from %.2f s\n", lg_nb, lg_n, gen_limit / SR);
#endif
        return gen_limit - t0;
    }
    return len;
}

/* --------------------------------------------------------- the channels --- */
static volatile int req_ch = 0, req_prog = 0, req_n;   /* the UI's request (req_n counts them) */
static volatile int req_ec;                      /* (with the eye-catch first) */
static uint32_t ec_open;                         /* the eye-catch: the record's sound shut till then (0: not shut) */
static float g_ec = 1.0f;                        /* (the shutting, followed) */
static int cur_ch = -1, cur_prog = -1, seen_n = -1;
static uint32_t static_end, gate_open_at;
static float g_src, t_src;                       /* the source's gate (off between channels, and where nothing plays) */
static svf_t st_bp, jb_bp, mur_bp, wd_bp, ft_bp, pj_bp;
static float g_mur, mur_ph, wd_ph[2], pl_ph;        /* (the roof's wind: its two swells) */
static float g_ft, ft_e;                     /* (the fountain: how high its water, as heard; its splash's flicker) */
static float g_wl, wl_k = 1.0f, wl_g = 1.0f, wl_l[2], wl_r[2];   /* (the wall: the door, as heard; its lowpass; its
                                                  * level; its state) */
static float pj_ph;                          /* (the projector: its frames going by) */
static float g_drop = 1.0f, t_drop = 1.0f;
static uint32_t drop_end;
static uint32_t linger_end;
static int muted;
static float g_out = 0.0f;

volatile uint8_t nc_stuck, nc_static, nc_busy, nc_chop;
volatile uint32_t nc_lingers, nc_notes, nc_offbeats;
volatile uint8_t nc_fm_on;
volatile uint16_t nc_chorus;
volatile float nc_level, nc_speed = 1.0f, nc_fade = 1.0f, nc_drag, nc_muf;
volatile uint32_t nc_pass_rec, nc_pass_again, nc_records, nc_bells, nc_keys, nc_crashes, nc_bars, nc_sung, nc_leads;
volatile uint8_t nc_between, nc_card, nc_first;

static int playable(int ch, int prog) { (void)ch; (void)prog; return 1; }


static void linger_stop(void)
{
    lingering = 0;
    if (frz)
        frz_xf = 64;
    frz = 0;
    tape_stale = 1;
    stale_end = now + (uint32_t)(4.0f * SR);
    t_wr = 1.0f;
    t_fb = echo_fb;
    t_dry = 1.0f;
    t_rd = echo_rd;
    tape_len_t = echo_t * TAPE_SR;
    nc_stuck = 0;
    if (rec_ending)                              /* the record's tape stopped: nothing more off it (at once: what
                                                  * the echo would read now is the record's last bars again) */
        g_end = g_end_t = 0.0f;
}

/* ------------------------------------------------ the record's own room --- */
/* the hall that was on the record before it was slowed (a song that stays's; a kind's own, by the table below): its lengths, its fall and its colour the
 * slowing's (longer, lower, darker with it), inside the record (it wobbles, loops and fades with it). A pre-delay, two
 * diffusers, four lines mixed (Hadamard), at a quarter of the rate (a slowed tail is dark), kept as 16 bits in the
 * pool. At a loop's seam it is cut with the rest (the record jumps: what rang is gone, its last 3 ms let go); tuned
 * away, too (a tuning is a seam): it runs on 4 s, silent, then rests */
#define RM_DIV 4
#define RM_SR (SR / (float)RM_DIV)
#define RM_RMIN 0.55f                            /* (slower than this, it stretches no further) */
#define RM_SC 4096.0f
/* a kind's room: its share (0: none) and its fall (s, on the record). A song that stays: its tail ~7.5 dB under the
 * record; the slow jam's as much and longer (slowed, ~3 s heard); the skipping record's a funk's tight room (cut with
 * each skip). CH 06's none (inside a computer, it was never in a room). CH 09's (under the mall's own air, which was
 * there already): the shop's hall, the escalator's a little smaller, the lift's a short box. CH 12's a corporate
 * video's bright hall: the graph's shorter (it hurries), the empty slide's longer (its chords and bells in an empty
 * hall). CH 02's a hall, as big as the shop's (its echoes ring in it). CH 62's the biggest (the chord and the choir
 * left to ring), the radio's a small room. Its lengths are the same for all (slowed deeper,
 * they would not fit) */
static const float RM_KG[] = {0.27f, 0.25f, 0.2f, 0, 0, 0, 0.2f, 0.18f, 0.15f, 0.2f, 0.18f, 0.22f, 0.3f, 0.25f, 0.25f,
                              0.35f, 0.35f, 0.15f, 0.22f, 0, 0.18f, 0, 0.25f, 0.35f, 0.3f, 0, 0.22f, 0.2f, 0.18f, 0.35f,
                              0.3f, 0.2f, 0.35f, 0.2f, 0.35f, 0,
                              0.27f, 0.2f, 0.12f, 0.3f, 0.15f, 0.12f};
ST_ROWS(RM_KG);
static const float RM_KT[] = {1.6f, 2.0f, 1.2f, 0, 0, 0, 2.4f, 2.0f, 1.0f, 1.8f, 1.5f, 2.2f, 2.4f, 2.0f, 2.4f, 2.4f, 2.4f,
                              1.0f, 1.8f, 0, 2.0f, 0, 2.0f, 2.4f, 2.2f, 0, 2.6f, 2.0f, 1.0f, 2.4f, 2.0f,
                              2.4f, 2.4f, 1.8f, 2.6f, 0,
                              2.2f, 1.8f, 1.0f, 2.4f, 1.0f, 1.0f};
ST_ROWS(RM_KT);
static float rm_amt, rm_rt;
#define RM_MOD 6.0f                              /* the lines' sway (samples): its modes smeared, not a ringing */
static const float RM_MS[7] = {8.0f, 4.3f, 6.7f, 29.3f, 34.7f, 41.0f, 45.7f};   /* the pre-delay, the diffusers,
                                                  * the lines (ms, unslowed) */
static const uint16_t RM_LEN[7] = {165, 91, 139, 600, 708, 834, 929};   /* (ms * RM_SR / 1000 / RM_RMIN, + 4;
                                                  * the lines + 8 more, their sway) */
static const uint32_t RM_PER[4] = {57771, 76293, 93051, 113337};   /* the sways' periods (1.3-2.6 s; on the source's
                                                  * clock: a loop's passes sway the same) */
static const uint16_t RM_OFF[7] = {0, 165, 256, 395, 995, 1703, 2537};   /* (where each starts) */
#define RM_TOT 3466
static int16_t rm_buf[RM_TOT] EN_POOL;
static uint16_t rm_w[7];
static float rm_c[7], rm_d[7], rm_g[4], rm_lp[4], rm_hp, rm_a, rm_hk, rm_acc, rm_y0, rm_y1, rm_out, rm_hold;
static int rm_ph;
static uint8_t rm_on, rm_run, rm_cut;
static uint32_t rm_left;
static float rm_rd(int k, float d)               /* line k, d samples back (between two, linear) */
{
    int o = RM_OFF[k], a, b, n = RM_LEN[k];
    float f;
    a = (int)rm_w[k] - (int)d;
    f = d - (float)(int)d;
    b = a - 1;
    if (a < 0)
        a += n;
    if (b < 0)
        b += n;
    return ((float)rm_buf[o + a] * (1.0f - f) + (float)rm_buf[o + b] * f) * (1.0f / RM_SC);
}
static void rm_wr(int k, float x)
{
    int o = RM_OFF[k];
    x *= RM_SC;
    x = x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x;
    rm_buf[o + rm_w[k]] = (int16_t)x;
    if (++rm_w[k] >= RM_LEN[k])
        rm_w[k] = 0;
}
static float rm_tick(float u)
{
    float s0, s1, s2, s3, h[4], v, y;
    int k;
    rm_hp += rm_hk * (u - rm_hp);                /* (no lows into it) */
    u -= rm_hp;
    v = rm_rd(0, rm_d[0]);
    rm_wr(0, u);
    for (k = 1; k < 3; k++) {                    /* the diffusers */
        float dd = rm_rd(k, rm_d[k]), w = v + 0.6f * dd;
        rm_wr(k, w);
        v = dd - 0.6f * w;
    }
    s0 = rm_rd(3, rm_d[3]);
    s1 = rm_rd(4, rm_d[4]);
    s2 = rm_rd(5, rm_d[5]);
    s3 = rm_rd(6, rm_d[6]);
    h[0] = 0.5f * (s0 + s1 + s2 + s3);
    h[1] = 0.5f * (s0 - s1 + s2 - s3);
    h[2] = 0.5f * (s0 + s1 - s2 - s3);
    h[3] = 0.5f * (s0 - s1 - s2 + s3);
    for (k = 0; k < 4; k++) {
        rm_lp[k] += rm_a * (h[k] - rm_lp[k]);    /* the walls take the highs */
        rm_wr(3 + k, (k & 1 ? -0.5f : 0.5f) * v + rm_g[k] * rm_lp[k]);
    }
    y = s0 - s1 + s2 - s3 + 0.6f * v;            /* the lines, and the diffused first of it */
    return y;
}
static void rm_clear(void)
{
    int k;
    for (k = 0; k < RM_TOT; k++)
        rm_buf[k] = 0;
    for (k = 0; k < 7; k++)
        rm_w[k] = 0;
    for (k = 0; k < 4; k++)
        rm_lp[k] = 0.0f;
    rm_ph = 0;
    rm_acc = rm_y0 = rm_y1 = rm_hp = 0.0f;
}
static void room_render(float *src, uint32_t n)
{
    uint32_t j;
    float r, re, rt;
    int k;
    if (!rm_on && !rm_run) {
        rm_cut = 0;
        return;
    }
    if (!rm_run) {                               /* (from rest: its lengths at once) */
        rm_run = 1;
        rm_left = 0;
        rm_clear();
        rm_out = rm_hold = 0.0f;
        for (k = 0; k < 7; k++)
            rm_c[k] = -1.0f;
    }
    if (rm_cut) {                                /* a seam: what rang is gone (its last let go, 3 ms) */
        rm_cut = 0;
        rm_clear();
        rm_hold = rm_out;
    }
    r = rate_now();
    re = fm_maxf(r, RM_RMIN);
    rt = rm_rt / r;                              /* its fall: on the record, slowed */
    for (k = 0; k < 7; k++) {
        float d = RM_MS[k] * (RM_SR / 1000.0f) / re;
        rm_c[k] = rm_c[k] < 0.0f ? d : rm_c[k] + (d - rm_c[k]) * 0.05f;   /* (a speed changed: it glides, as a
                                                  * record's would) */
        rm_d[k] = rm_c[k];
        if (k >= 3)                              /* the lines sway */
            rm_d[k] += RM_MOD * sine((float)(src_clk % RM_PER[k - 3]) / (float)RM_PER[k - 3] + 0.25f * (float)k);
        if (rm_d[k] > (float)(RM_LEN[k] - 2))
            rm_d[k] = (float)(RM_LEN[k] - 2);
    }
    for (k = 0; k < 4; k++)
        rm_g[k] = fm_expf(-6.9078f * rm_c[3 + k] / (RM_SR * rt));
    rm_a = 1.0f - fm_expf(-FM_TWO_PI * 4500.0f * r / RM_SR);
    rm_hk = 1.0f - fm_expf(-FM_TWO_PI * 250.0f * r / RM_SR);
    if (!rm_on) {                                /* off: ringing out */
        if (rm_left <= n) {
            rm_run = 0;
            rm_clear();
            return;
        }
        rm_left -= n;
    }
    for (j = 0; j < n; j++) {
        if (rm_on)
            rm_acc += src[j];
        if (++rm_ph == RM_DIV) {                 /* a quarter's sample: in, and the next out */
            rm_y0 = rm_y1;
            rm_y1 = rm_tick(rm_acc * (1.0f / (float)RM_DIV));
            rm_acc = 0.0f;
            rm_ph = 0;
        }
        rm_out = rm_y0 + (rm_y1 - rm_y0) * (float)rm_ph * (1.0f / (float)RM_DIV) + rm_hold;
        rm_hold *= 0.9925f;
        src[j] += rm_amt * rm_out;
    }
}

/* ---------------------------------------------------- the rhythm guitar --- */
/* (a song that stays) a clean guitar's chops, and between them its muted scratches: four strings plucked (a burst of
 * soft noise round a loop, a little darker each time round), a downstroke's few ms between them, all slowed (its
 * pitch, its fall). A chop rings (0.35 s to nothing, slowed), a scratch is muted (60 ms) and mostly the pick. Through
 * the chords' chorus as well. 16 bits, in the pool; cut at a loop's seam with the rest */
#define GT_LEN 512
#define GT_SC 8192.0f
#define GT_G 0.32f                               /* its share (its chops ~6 dB under the instruments' peaks) */
static int16_t gt_buf[GT_N][GT_LEN] EN_POOL;
static struct {
    float d, g, a, lp, ba, nl, nl2, nk, pk, y;
    uint32_t bn, bn0, left, nz;
    int32_t wait;
    uint16_t w;
} gs[GT_N];
static float gt_hold;
static void gtr_mute(int i)                      /* a string stilled: what rang is gone, its last let go (3 ms) */
{
    int k;
    if (gs[i].left)
        gt_hold += GT_G * gs[i].y;
    for (k = 0; k < GT_LEN; k++)
        gt_buf[i][k] = 0;
    gs[i].left = gs[i].bn = 0;
    gs[i].lp = gs[i].nl = gs[i].nl2 = gs[i].y = 0.0f;
}
static void gtr_start(uint32_t notes, int chop, float vel, float r, int32_t wait, uint32_t sd)
{
    int i;
    for (i = 0; i < GT_N; i++) {
        float f = mtof((float)((notes >> (8 * i)) & 255u)) * r, t = (chop ? 0.35f : 0.06f) / r,
              a = 1.0f - fm_expf(-FM_TWO_PI * 3000.0f * r / SR);   /* (each time round a little darker; the same
                                                  * for a scratch: its loop the same length, the string not stopped) */
        while (SR / f > (float)(GT_LEN - 4))   /* (too low for its loop: an octave up) */
            f *= 2.0f;
        if (gs[i].left && fm_fabsf(SR / f - (1.0f - a) / a - gs[i].d) > 0.25f)
            gtr_mute(i);                         /* (another note on it: the hand lifts first; its loop changed
                                                  * while ringing, it clicked) */
        gs[i].a = a;
        gs[i].d = SR / f - (1.0f - a) / a;       /* (the softening delays it: its share off) */
        gs[i].g = fm_expf(-6.9078f * gs[i].d / (SR * t));
        gs[i].bn0 = gs[i].bn = (uint32_t)(gs[i].d * (chop ? 1.0f : 0.5f));
        gs[i].nl = gs[i].nl2 = 0.0f;
        gs[i].ba = vel * (chop ? 1.0f : 0.7f);
        gs[i].pk = chop ? 0.1f : 0.35f;          /* the pick heard (a scratch: mostly) */
        gs[i].nk = 1.0f - fm_expf(-FM_TWO_PI * 2200.0f * r / SR);   /* (the pick's noise: soft, two poles (one
                                                  * left it crisp, a click), slowed; the stroke's own, so a loop's
                                                  * passes pluck the same) */
        gs[i].nz = (sd * 4u + (uint32_t)i + 5u) * 2891336453u + 1u;
        gs[i].wait = wait + (int32_t)((float)i * (chop ? 0.007f : 0.004f) / r * SR);   /* (till then it rings on:
                                                  * only the pick waits) */
        gs[i].left = (uint32_t)gs[i].wait + gs[i].bn + (uint32_t)(t * SR);
    }
}
static void gtr_seam(void)                       /* a loop's seam: all four stilled */
{
    int i;
    for (i = 0; i < GT_N; i++)
        gtr_mute(i);
}
static void gtr_render(float *src, float *en, uint32_t n)
{
    uint32_t j;
    int i;
    if (gt_hold != 0.0f) {
        for (j = 0; j < n; j++) {
            src[j] += gt_hold;
            en[j] += gt_hold;                    /* (its chorus too: it clicked there) */
            gt_hold *= 0.9925f;
        }
        if (fm_fabsf(gt_hold) < 1e-6f)
            gt_hold = 0.0f;
    }
    for (i = 0; i < GT_N; i++) {
        int16_t *b = gt_buf[i];
        if (!gs[i].left)
            continue;
        for (j = 0; j < n; j++) {
            float rp = (float)gs[i].w - gs[i].d, f, y, x, o;
            int ia, ib;
            if (rp < 0.0f)
                rp += (float)GT_LEN;
            ia = (int)rp;
            f = rp - (float)ia;
            ib = ia + 1 < GT_LEN ? ia + 1 : 0;
            y = ((float)b[ia] + ((float)b[ib] - (float)b[ia]) * f) * (1.0f / GT_SC);
            gs[i].lp += gs[i].a * (y - gs[i].lp);
            x = gs[i].lp * gs[i].g;
            o = y;
            if (gs[i].wait > 0)
                gs[i].wait--;
            else if (gs[i].bn) {                 /* the pluck: soft noise into the loop, and the pick's own; in and
                                                  * out over its length (a half sine: cut, it clicked, and the click
                                                  * went round) */
                float v = 2.3f * gs[i].ba * sine(0.5f * (float)(gs[i].bn0 - gs[i].bn) / (float)gs[i].bn0);
                gs[i].nz = gs[i].nz * 1664525u + 1013904223u;
                gs[i].nl += gs[i].nk * ((float)(int32_t)gs[i].nz * (1.0f / 2147483648.0f) - gs[i].nl);
                gs[i].nl2 += gs[i].nk * (gs[i].nl - gs[i].nl2);
                x += v * gs[i].nl2;
                o += gs[i].pk * v * gs[i].nl2;
                gs[i].bn--;
            }
            x *= GT_SC;
            b[gs[i].w] = (int16_t)(x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x);
            if (++gs[i].w >= GT_LEN)
                gs[i].w = 0;
            gs[i].y = o;
            src[j] += GT_G * o;
            en[j] += GT_G * o;
            if (!--gs[i].left)
                break;
        }
    }
}

static void seam(void);
static void tune_in(int ch, int prog, uint32_t when)   /* a new song from when on */
{
#if defined NC_DEBUG
    fprintf(stderr, "tune in %d/%d at %.1f s%s\n", ch, prog, (double)when / SR, pr_mode != PR_PLAY ? " (mid-loop)" : "");
#endif
    int same = ch == cur_ch && (prog % nc_progs(ch) + nc_progs(ch)) % nc_progs(ch) == cur_prog;   /* (the next
                                                  * record: the same programme) */
    ev_n = 0;
    if (lingering)
        linger_stop();
    pr_mode = PR_PLAY;
    pr_win = 0;
    pr_rs = 0;
    gen_limit = 0;
    rr = rr_last = 0;
    hr_cnt = 0;                                  /* (nothing queued before is to be heard) */
    hr_i = 0;
    if (!same) {                                 /* REC: the section, and a catch waited for, let go with the channel
                                                  * or the programme */
        rec_want = 0;
        rs_n = 0;
        nc_held = 0;
    } else if (rs_pending) {                     /* (being kept: not whole, gone) */
        rs_pending = 0;
        nc_held = rs_n ? 3 : rec_want ? 1 : 0;
    }
    rs_skip = -1;
    busy_until = when;
    lg_n = lg_nb = 0;
    seam();                                      /* whatever still sounds is let go (3 ms) */
    muf_t = 0.0f;
    linger_plan = when;
    prog = (prog % nc_progs(ch) + nc_progs(ch)) % nc_progs(ch);
    st_kind = nc_kind(ch, prog);
    vox_even = st_kind == ST_SONG;
    vox_hum = st_kind == ST_SONG || st_kind == ST_DISC || st_kind == ST_ECHO_SUNG || st_kind == ST_END_CHOIR ||
              st_kind == ST_DREAM || st_kind == ST_WALL || st_kind == ST_TAXI || st_kind == ST_TAPE;
    if (st_kind == ST_WALL) {                    /* (the wall: shut, its filter empty, not as it was left) */
        nc_door = 0;
        wl_open = wl_shut = 0;
        g_wl = 0.0f;
        wl_l[0] = wl_l[1] = wl_r[0] = wl_r[1] = 0.0f;
    }
    rf_ph[0] = rf_ph[1] = 0.0f;
    echo_fb = t_fb = ECHO_FB[st_kind];
    echo_rd = t_rd = ECHO_RD[st_kind];
    if (rm_on && !(RM_KG[st_kind] > 0.0f))       /* (the record's own room: rings out) */
        rm_left = (uint32_t)(4.0f * SR);
    rm_on = RM_KG[st_kind] > 0.0f;
    if (rm_on) {
        rm_amt = RM_KG[st_kind];
        rm_rt = RM_KT[st_kind];
    }
    ens_on = ENS_KG[st_kind] > 0.0f;
    ens_amt = ENS_KG[st_kind];
    st_cur = &STYLE[st_kind];
    pd_cur = &PROD[st_kind];
    hour = nc_hour(ch, prog);
    if (cm_end) {                                /* (a commercial cut off: its notes let go, 30 ms; the set's level
                                                  * down in 60 ms, before a jingle's fragment could come) */
        int i;
        for (i = 0; i < NC_NVOICE + NTAIL; i++)
            if (vo[i].on && vo[i].bus) {
                vo[i].stage = 2;
                vo[i].r_k = tc(0.03f);
            }
        if (vc.on) {
            vc.stage = 2;
            vc.r_k = tc(0.03f);
        }
        vct.on = 0;
        cm_end = 0;
        cm_on = 0;
        if (jb_g > 0.9f)
            jb_down = (jb_g - 0.9f) / (0.06f * SR);
    }
    cm_had = 0;
    card_until = 0;
    weak_len = 0;                                /* (a weak moment planned is the last programme's) */
    weak = weak0 = 0.0f;
    if (hour) {                                  /* the kind at its hour */
        const hour_t *h = &HOUR[hour];
        st_x = STYLE[st_kind];
        if (h->r > 1.0f)                         /* less slowed: from the slowest end only (never less than the
                                                  * kind at its least: the slowing is the thing) */
            st_x.r0 = fm_minf(st_x.r1, st_x.r0 * h->r);
        else {
            st_x.r0 *= h->r;
            st_x.r1 *= h->r;
        }
        st_x.wet = fm_clampf(st_x.wet + h->wet, 0.1f, 0.75f);
        st_x.dist = fm_maxf(fm_minf(1800.0f, st_x.dist), st_x.dist * h->dist);
        st_x.heads = fm_clampf(st_x.heads + h->heads, 0.0f, 0.8f);
        st_x.swing = fm_clampf(st_x.swing + h->swing, 0.0f, 0.15f);
        st_x.lp *= h->lp;
        st_cur = &st_x;
        pd_x = PROD[st_kind];
        pd_x.loop *= h->loop;
        pd_x.chop = fm_minf(0.9f, pd_x.chop * h->chop);
        pd_x.muf = fm_minf(0.8f, pd_x.muf * h->muf);
        pd_cur = &pd_x;
    }
    g_haze = st_cur->heads;
    g_lvl = LVL[st_kind] * HOUR[hour].lvl;
    t_trim = LVT[st_kind][hour];
    g_air = AIR[st_kind];
    rec_slot = ch * NC_PROGS_MAX + prog;
    {                                            /* (its song's seed: the first three kinds' as when a channel had
                                                  * three, hour by hour; a kind added after, its own) */
        int k = nc_place(ch, prog), sd = k < 3 ? nc_as(hour) * 3 + k : 12 + (k - 3) * 4 + nc_as(hour);
        song_make((uint32_t)(ch * 100 + sd + 1) + 7919u * trk[rec_slot], st_cur);
    }
    intro_bar = st_kind == ST_SONG ? 8 : 0;      /* a song that stays: its first verse heard as it is, the hand in
                                                  * from the chorus (a loop may start on it; a key still catches) */
    rec_end = when + (uint32_t)((180.0f + 180.0f * frand()) * SR);
    fm_cur = -1;
    fm_closed = 0;
    {
        int k = nc_place(ch, prog), sd = k < 3 ? nc_as(hour) * 3 + k : 12 + (k - 3) * 4 + nc_as(hour);
        uint32_t seed = (uint32_t)(ch * 100 + sd + 1) + 7919u * trk[rec_slot];
        fm_on = fm_pick(st_kind, seed);
        nc_fm_on = (uint8_t)fm_on;
        if (fm_on)
            fm_make(seed, 240.0f / (float)song.tempo / rate_now(), (float)(rec_end - when) / SR, st_kind);
#if defined NC_DEBUG
        fprintf(stderr, "form %s (kind %d, 筋書き %.2f)\n", fm_on ? "on" : "off", st_kind, (double)P[NC_P_FORM]);
#endif
    }
    rec_next = 0;
    rec_ending = 0;
    g_rec = 1.0f;
    rec_fall = 0.0f;
    end_fall = 0.0f;
    if (!wipe_n)                                 /* (the tape being cleared: it is read again once it is) */
        g_end = g_end_t = 1.0f;
    rec_dis = 0;
    tape_stale = 0;
    bar = 0;
    next_bar = when;
    playing_ok = playable(ch, prog);
}

volatile uint8_t nc_cm;
volatile uint32_t nc_cms, nc_ids;
volatile uint8_t nc_id;
volatile uint32_t nc_ecs;
volatile uint8_t nc_ec;

static uint32_t cm_r;                            /* the commercial's own chance (not the record's: a record after
                                                  * one is as it would be without) */
static int cm_irand(int n)
{
    cm_r = cm_r * 1664525u + 1013904223u;
    return (int)((cm_r >> 8) % (uint32_t)n);
}
static float cm_frand(void)
{
    cm_r = cm_r * 1664525u + 1013904223u;
    return (float)(cm_r >> 8) * (1.0f / 16777216.0f);
}

static uint8_t cm_fc;                            /* the one on is the day's weather */
volatile uint8_t nc_fc;
static int cm_is_fc(uint32_t seed)               /* a third of the morning's: the weather, not a commercial */
{
    return (seed * 2246822519u >> 16) % 3u == 0u;
}
static float cm_secs(uint32_t seed, int tempo)   /* how long it plays */
{
    return cm_is_fc(seed) ? 15.0f * 60.0f / ((float)tempo * 0.75f) : 13.5f * 60.0f / (float)tempo;
}

static void fc_play(uint32_t t0, int tempo, uint32_t seed)   /* the morning: the day's weather, through the set (a
                                                  * smooth bed, slower: six chords, the last held; 15 beats) */
{
    static const int8_t FP[3][6] = {{0, 5, 1, 4, 2, 5}, {3, 2, 1, 4, 0, 5}, {0, 3, 2, 5, 1, 4}};
    static const int8_t STEP[5] = {-2, -1, 1, 1, 2};
    int i, k, b, q, key, d;
    uint32_t sd = ev_sd, te;
    float bt = 60.0f / ((float)tempo * 0.75f) * SR;
    cm_r = seed ^ 0x9e3779b9u;
    q = cm_irand(3);
    key = 53 + cm_irand(7);
    d = 4 + cm_irand(3);
    for (b = 0; b < 6; b++) {                    /* a chord each two beats (its third, fifth and seventh: the bass
                                                  * has the root), pushed; the vibraphone's slow line over */
        int deg = FP[q][b];
        uint32_t tb = t0 + (uint32_t)(bt * 2.0f * (float)b);
        for (k = 1; k < 4; k++) {
            int m = fold(key + tone(deg, 2 * k), 57, 76);
            ev_add(tb, K_SET, P_EP, m, (uint32_t)(bt * 1.0f), 0.5f, 1, 0);
            ev_add(tb + (uint32_t)(bt * 1.5f), K_SET, P_EP, m, (uint32_t)(bt * 0.35f), 0.35f, 1, 0);
        }
        ev_add(tb, K_SET, P_BASS2, fold(key - 12 + tone(deg, 0), 36, 48), (uint32_t)(bt * 1.3f), 0.85f, 1, 0);
        ev_add(tb + (uint32_t)(bt * 1.5f), K_SET, P_BASS2, fold(key - 12 + tone(deg, 4), 36, 50), (uint32_t)(bt * 0.4f),
               0.6f, 1, 0);
        for (i = 0; i < 2; i++)
            if (cm_frand() < 0.75f) {
                d += STEP[cm_irand(5)];
                d = d < 2 ? 2 : d > 8 ? 8 : d;
                ev_add(tb + (uint32_t)(bt * (float)i), K_SET, P_VIB, key + 12 + PENT[d % 5] + 12 * (d / 5),
                       (uint32_t)(bt * 0.9f), 0.6f, 1, 0);
            }
    }
    te = t0 + (uint32_t)(bt * 12.0f);            /* the end: home, with its ninth, held */
    for (k = 1; k < 5; k++)
        ev_add(te, K_SET, P_PAD, fold(key + tone(0, 2 * k), 57, 79), (uint32_t)(bt * 2.5f), 1.0f, 1, 0);
    ev_add(te, K_SET, P_BASS2, fold(key - 12, 36, 48), (uint32_t)(bt * 2.5f), 0.85f, 1, 0);
    ev_add(te, K_SET, P_VIB, key + 24 + tone(0, 4), (uint32_t)(bt * 2.0f), 0.5f, 1, 0);
    cm_end = t0 + (uint32_t)(bt * 15.0f);
    cm_from = t0;
    cm_g = 7.2f;
    cm_id = 0;
    cm_fc = 1;
    ev_sd = sd;
    nc_cms++;
}

static void cm_play(uint32_t t0, int tempo, uint32_t seed)   /* the morning: a commercial from t0, through the set
                                                  * (13.5 beats: two bars, a tag, the chord held), or the weather */
{
    static const int8_t PR[4][4] = {{0, 3, 4, 0}, {0, 5, 3, 4}, {3, 4, 2, 5}, {0, 2, 3, 4}};
    static const int8_t TAG[4][4] = {{0, 4, 7, 12}, {7, 4, 7, 12}, {0, 7, 12, 16}, {4, 7, 9, 12}};
    int i, k, b, q, tg, key, d;
    uint32_t sd = ev_sd;                         /* (the record's events after: their chances as without) */
    if (cm_is_fc(seed)) {
        fc_play(t0, tempo, seed);
        return;
    }
    cm_r = seed;
    q = cm_irand(4);
    tg = cm_irand(4);
    key = 53 + cm_irand(7);
    d = 2 + cm_irand(3);
    float bt = 60.0f / (float)tempo * SR;        /* a beat (samples) */
    for (b = 0; b < 4; b++) {                    /* the two bars: a chord each two beats, the bass under, a bell
                                                  * figure over */
        int deg = PR[q][b], root = fold(key - 12 + tone(deg, 0), 36, 48);
        uint32_t tb = t0 + (uint32_t)(bt * 2.0f * (float)b);
        for (k = 0; k < 3; k++) {
            int m = fold(key + tone(deg, 2 * k), 58, 74);
            ev_add(tb, K_SET, P_EP, m, (uint32_t)(bt * 0.45f), 0.75f, 1, 0);
            ev_add(tb + (uint32_t)(bt * 1.5f), K_SET, P_EP, m, (uint32_t)(bt * 0.4f), 0.6f, 1, 0);
        }
        ev_add(tb, K_SET, P_BASS, root, (uint32_t)(bt * 0.45f), 0.9f, 1, 0);
        ev_add(tb + (uint32_t)bt, K_SET, P_BASS, root + 12, (uint32_t)(bt * 0.4f), 0.7f, 1, 0);
        for (i = 0; i < 4; i++)
            if (cm_frand() < 0.7f) {
                static const int8_t STEP[5] = {-2, -1, 1, 1, 2};
                d += STEP[cm_irand(5)];
                d = d < 0 ? 0 : d > 7 ? 7 : d;
                ev_add(tb + (uint32_t)(bt * 0.5f * (float)i), K_SET, P_BELL, key + 24 + PENT[d % 5] + 12 * (d / 5),
                       (uint32_t)(bt * 0.4f), 0.5f, 1, 0);
            }
    }
    {                                            /* the tag: four bells up, the chord held */
        uint32_t tt = t0 + (uint32_t)(bt * 8.0f);
        static const int8_t SUNG[4][4] = {{0, 0, 0, 0}, {0, 1, 0, 0}, {3, 0, 3, 0}, {4, 0, 1, 0}};   /* la la la
                                                  * laa: the vowels */
        int sv = cm_irand(4), sk = key + 12;
        while (sk + TAG[tg][3] > 84)             /* the line whole an octave down if it goes too
                                                  * high (one note at a time, it fell apart) */
            sk -= 12;
        sk -= 12;                                /* (and an octave under the bells: a voice, not a whistle) */
        for (i = 0; i < 4; i++) {
            ev_add(tt + (uint32_t)(bt * 0.5f * (float)i), K_SET, P_BELL, key + 24 + TAG[tg][i], (uint32_t)(bt * 0.45f),
                   0.7f, 1, 0);
            ev_add(tt + (uint32_t)(bt * 0.5f * (float)i), K_SETVOX, 0, sk + TAG[tg][i],
                   (uint32_t)(bt * (i < 3 ? 0.42f : 2.6f)), 0.22f, 1, (uint32_t)SUNG[sv][i]);
        }
        for (k = 0; k < 3; k++)
            ev_add(tt + (uint32_t)(bt * 2.0f), K_SET, P_PAD, fold(key + tone(0, 2 * k), 58, 74), (uint32_t)(bt * 3.0f),
                   0.8f, 1, 0);
        ev_add(tt + (uint32_t)(bt * 2.0f), K_SET, P_BASS, fold(key - 12, 36, 48), (uint32_t)(bt * 2.0f), 0.9f, 1, 0);
        cm_end = tt + (uint32_t)(bt * 5.5f);
    }
    cm_from = t0;                                /* (the set's speaker then: wider than a jingle's fragment) */
    cm_g = 6.3f;
    cm_id = 0;
    cm_fc = 0;
    ev_sd = sd;
    nc_cms++;
}

static void id_play(uint32_t t0, uint32_t seed)  /* the night: the station's name, through the set (a slow chord
                                                  * of bells up, held; four seconds or so) */
{
    static const int8_t ID[3][5] = {{0, 7, 12, 16, 19}, {0, 4, 11, 14, 19}, {2, 9, 12, 16, 21}};
    int i, q, key;
    uint32_t sd = ev_sd;
    cm_r = seed;
    q = cm_irand(3);
    key = 51 + cm_irand(6);
    for (i = 0; i < 5; i++)
        ev_add(t0 + (uint32_t)(0.32f * SR * (float)i), K_SET, P_BELL, key + 24 + ID[q][i], (uint32_t)(0.5f * SR), 0.55f,
               1, 0);
    for (i = 0; i < 3; i++)
        ev_add(t0, K_SET, P_PAD, fold(key + 12 + ID[q][i], 58, 74), (uint32_t)(3.2f * SR), 0.7f, 1, 0);
    cm_end = t0 + (uint32_t)(4.4f * SR);
    cm_id = 1;
    cm_from = t0;
    cm_g = 14.0f;
    ev_sd = sd;
    nc_ids++;
}

static void ec_play(uint32_t t0, uint32_t seed)  /* the eye-catch: a sting through the set, two seconds or so (a run
                                                  * of bells up to a chord; two notes down and a chord; a chord
                                                  * struck twice, a bell over it; the bass walking up to a chord; a
                                                  * marimba's run; a chord swelling, two bells high over it) */
{
    static const int8_t UP[6] = {0, 4, 7, 11, 14, 19}, CH[4] = {0, 7, 11, 16}, CH2[4] = {0, 4, 9, 14},
                        WALK[3] = {-12, -5, 0}, RUN[6] = {0, 2, 4, 7, 9, 12};
    int i, q, key;
    uint32_t sd = ev_sd, h = (uint32_t)(0.42f * SR);
    cm_r = seed;
    q = cm_irand(6);
    key = 53 + cm_irand(7);
    if (q == 0) {
        for (i = 0; i < 6; i++)
            ev_add(t0 + (uint32_t)(0.065f * SR * (float)i), K_SET, P_BELL, key + 24 + UP[i], (uint32_t)(0.3f * SR), 0.45f,
                   1, 0);
        for (i = 0; i < 4; i++)
            ev_add(t0 + h, K_SET, P_PAD, fold(key + CH[i], 58, 76), (uint32_t)(1.5f * SR), 0.7f, 1, 0);
        ev_add(t0 + h, K_SET, P_VIB, key + 24 + 14, (uint32_t)(1.2f * SR), 0.5f, 1, 0);
    } else if (q == 1) {
        h = (uint32_t)(0.8f * SR);
        ev_add(t0, K_SET, P_VIB, key + 28, (uint32_t)(0.5f * SR), 0.6f, 1, 0);
        ev_add(t0 + (uint32_t)(0.36f * SR), K_SET, P_VIB, key + 21, (uint32_t)(0.5f * SR), 0.55f, 1, 0);
        for (i = 0; i < 5; i++)
            ev_add(t0 + h + (uint32_t)(0.02f * SR * (float)i), K_SET, P_EP, fold(key + UP[i], 55, 74), (uint32_t)(1.2f * SR),
                   0.5f, 1, 0);
    } else if (q == 2) {
        for (i = 0; i < 4; i++) {
            ev_add(t0, K_SET, P_EP, fold(key + CH2[i], 55, 74), (uint32_t)(0.2f * SR), 0.55f, 1, 0);
            ev_add(t0 + (uint32_t)(0.3f * SR), K_SET, P_EP, fold(key + CH2[i], 55, 74), (uint32_t)(1.3f * SR), 0.5f, 1, 0);
        }
        ev_add(t0 + (uint32_t)(0.9f * SR), K_SET, P_BELL, key + 36, (uint32_t)(0.8f * SR), 0.4f, 1, 0);
    } else if (q == 3) {
        h = (uint32_t)(0.66f * SR);
        for (i = 0; i < 3; i++)
            ev_add(t0 + (uint32_t)(0.22f * SR * (float)i), K_SET, P_BASS2, fold(key + WALK[i], 36, 55),
                   (uint32_t)(0.2f * SR), 0.75f, 1, 0);
        for (i = 0; i < 4; i++)
            ev_add(t0 + h, K_SET, P_EP, fold(key + UP[i], 55, 74), (uint32_t)(1.3f * SR), 0.5f, 1, 0);
        ev_add(t0 + h, K_SET, P_VIB, key + 31, (uint32_t)(1.1f * SR), 0.45f, 1, 0);
    } else if (q == 4) {
        h = (uint32_t)(0.5f * SR);
        for (i = 0; i < 6; i++)
            ev_add(t0 + (uint32_t)(0.08f * SR * (float)i), K_SET, P_MAR, key + 24 + RUN[i], (uint32_t)(0.15f * SR), 0.5f,
                   1, 0);
        for (i = 0; i < 3; i++)
            ev_add(t0 + h, K_SET, P_PAD, fold(key + CH2[i], 58, 76), (uint32_t)(1.5f * SR), 0.7f, 1, 0);
    } else {
        h = 0;
        for (i = 0; i < 4; i++)
            ev_add(t0, K_SET, P_PAD, fold(key + CH[i], 58, 76), (uint32_t)(1.8f * SR), 0.9f, 1, 0);
        ev_add(t0 + (uint32_t)(0.55f * SR), K_SET, P_BELL, key + 36, (uint32_t)(0.6f * SR), 0.35f, 1, 0);
        ev_add(t0 + (uint32_t)(0.8f * SR), K_SET, P_BELL, key + 43, (uint32_t)(0.7f * SR), 0.3f, 1, 0);
    }
    ev_add(t0 + h, K_SET, P_BASS2, fold(key - 12, 36, 48), (uint32_t)(1.3f * SR), 0.8f, 1, 0);
    cm_end = t0 + (uint32_t)(2.3f * SR);
    cm_id = 2;
    cm_from = t0;
    cm_g = 9.0f;
    ev_sd = sd;
    nc_ecs++;
}

static void zap(int ch, int prog, uint32_t late) /* the static, a jingle's fragment, then the next channel (its
                                                  * record late samples later) */
{
    static const int8_t SH[5][4] = {{0, 7, 12, -1}, {0, 4, 9, -1}, {12, 7, 4, -1}, {0, 5, 9, 12}, {7, 12, 16, -1}};
    int s = irand(5), base = 72 + irand(8), cut = 1 + irand(4), i;
    uint32_t j0 = now + (uint32_t)((0.12f + 0.2f * frand()) * SR);
    static_end = now + (uint32_t)(0.6f * SR);
    gate_open_at = now + (uint32_t)(0.7f * SR);
    t_src = 0.0f;
    g_src = 0.0f;
    tune_in(ch, prog, gate_open_at + late);
    for (i = 0; i < cut && SH[s][i] >= 0; i++)
        ev_add(j0 + (uint32_t)(0.09f * SR * (float)i), K_JINGLE, P_BELL, base + SH[s][i], (uint32_t)(0.08f * SR), 1.4f, 1,
               0);
}

static void seam(void)                           /* a loop's seam: everything still sounding stops (3 ms) */
{
    int i;
    float k = 1.0f - tc(0.003f);
    for (i = 0; i < NC_NVOICE + NTAIL; i++)
        if (vo[i].on && !vo[i].bus) {
            vo[i].stage = 2;
            vo[i].r_k = tc(0.003f);
        }
    for (i = 0; i < NHIT; i++) {
        hit[i].hold = 0;
        hit[i].k2 = k;
    }
    kick.ak = k;
    snare.tk = k;
    if (vx.on) {
        vx.stage = 2;
        vx.r_k = tc(0.003f);
    }
    vx.cut = 1;
    if (vh.on) {
        vh.stage = 2;
        vh.r_k = tc(0.003f);
    }
    vh.cut = 1;
    for (i = 0; i < 2; i++) {
        if (vb[i].on) {
            vb[i].stage = 2;
            vb[i].r_k = tc(0.003f);
        }
        vb[i].cut = 1;
    }
    rm_cut = 1;
    gtr_seam();
}

static void fire(const ev_t *e, int32_t wait)
{
    switch (e->kind) {
    case K_PIC:                                  /* a picture's value, as its bar is heard */
        if (e->p == PV_LOAD)
            nc_load = e->note;
        else if (e->p == PV_JET)
            nc_jet = e->note;
        else if (e->p == PV_DOOR)
            nc_door = e->note;
        else
            nc_roll = e->note;
        break;
    case K_NOTE:
        vs_art = e->aux;
        voice_start(PATCH[e->p], e->note, e->vel, e->r, e->dur, wait, 0, e->sd);
        vs_art = 0;
        nc_notes++;
        if (e->p == P_BELL || e->p == P_BOX)     /* (the music box's notes: its picture's steps) */
            nc_bells++;
        else if (e->p == P_EP || e->p == P_KEYS)
            nc_keys++;
        else if (e->p == P_LEAD || e->p == P_VIB || e->p == P_SAX)
            nc_leads++;
        break;
    case K_SPILL: {                              /* ARP's note: only on a voice free (or letting go), none of the
                                                  * song's cut for it; nothing of the picture's */
        int i;
        for (i = 0; i < NC_NVOICE && vo[i].on && vo[i].stage < 2; i++)
            ;
        if (i < NC_NVOICE) {
            vs_low = 1;
            voice_start(PATCH[e->p], e->note, e->vel, e->r, e->dur, wait, 0, e->sd);
            vs_low = 0;
            nc_notes++;
        }
        break;
    }
    case K_JINGLE: voice_start(&BELL, e->note, e->vel, 1, e->dur, wait, 1, 0); break;
    case K_SET: voice_start(PATCH[e->p], e->note, e->vel, 1, e->dur, wait, 1, e->sd); break;
    case K_SETVOX:                               /* (each syllable afresh: la la la, not one aaa) */
        vc.cut = 1;
        vox_start_on(&vc, &vct, e->note, e->vel, 1.0f, e->dur, wait, (int)e->aux, e->sd, e->sd);
        break;
    case K_KICK: kick_start(e->r, e->vel, wait); break;
    case K_SNARE: snare_start(e->r, wait, e->sd); break;
    case K_HIT:
        hit_start(e->p, e->r, e->vel, wait, e->sd);
        if (e->p == H_CRASH)
            nc_crashes++;
        break;
    case K_SEAM: seam(); break;
    case K_MUF:
        muf_t = e->aux ? (float)e->aux : 0.0f;
#if defined NC_DEBUG
        fprintf(stderr, "muffle %u at %.2f s\n", (unsigned)e->aux, (double)e->t / SR);
#endif
        break;
    case K_GTR:
        gtr_start(e->aux, e->p, e->vel, e->r, wait, e->sd);
        break;
    case K_VOX:
        if (e->p)                                /* (the second voice; the backing voices) */
            vox_start_on(e->p == 1 ? &vh : &vb[e->p - 2], e->p == 1 ? &vht : &vbt[e->p - 2], e->note, e->vel, e->r,
                         e->dur, wait, (int)(e->aux & 255u), e->sd, e->aux >> 8);
        else {
            vox_start(e->note, e->vel, e->r, e->dur, wait, (int)e->aux, e->sd);
            nc_sung++;
        }
        break;
    case K_DROP:
        t_drop = 0.2f;
        drop_end = e->t + e->dur;
        break;
    case K_LINGER:
        if (!lingering && playing_ok) {
            lingering = 1;
            linger_end = e->t + e->dur;
#if defined NC_DEBUG
            fprintf(stderr, "fragment at %.1f s for %.1f s: ", (double)e->t / SR, (double)e->dur / SR);
#endif
            frz_begin((int)e->aux, e->p, e->note, (int)(e->vel - 1.0f));   /* (vel: 1 and the skew) */   /* the tape stops: its last stretch, again and again */
            t_dry = 0.0f;
            t_rd = 1.0f;
            nc_stuck = 1;
            nc_lingers++;
            if (rec_ending)                      /* the record's end: the source gone (the tape heard in its place) */
                rec_fall = 1.0f;
        }
        break;
    }
}

/* ------------------------------------------------------------ the room --- */
static float rr_lp;                              /* the rerun's hiss: duller (a videotape's sound track) */
static float dist_l, dist_r, crk, crk_s, rum, hiss_lp, tilt_lp, air_lp, horn_lp, horn_lp2, g_horn, horn_k, g_mono, ph_lp[2];
static int horn_two;
/* the muffle: two more poles after the distance, at muf_hz (gliding; 0 open) */
static float muf_hz = 20000.0f, mf_l[2], mf_r[2];
static int mf_on;
static float mf_g;                               /* its makeup, back to 1 as it opens */
static float sat_norm;
/* the grain (FX): the record sampled again, coarser, slower and in fewer steps, no filter before (the highs fold
 * back); its clock from a loop's seam, so each pass is grained the same */
static float gr_ph = 1.0f, gr_l, gr_r;
/* the band (FX): a cassette's, its lows (one pole) and highs (two) taken away */
static float nw_hl, nw_hr, nw_l1, nw_l2, nw_r1, nw_r2;

void nc_init(void)
{
    int i;
    for (i = 0; i <= SN; i++)
        sint[i] = fm_sinf((float)i * (FM_TWO_PI / (float)SN));
    plate_init();
    for (i = 0; i < TAPE_N; i++)
        tape[i] = 0;
    for (i = 0; i < WOW_N; i++)
        wowb[i] = 0.0f;
    for (i = 0; i < NC_NVOICE + NTAIL; i++)
        vo[i].on = 0;
    sat_norm = 1.0f / fm_tanhf(2.2f);
    for (i = 0; i < NC_NPARAM; i++)
        P[i] = Q[i] = nc_param_def[i];
    svf_set(&st_bp, 2600.0f, 0.35f);
    svf_set(&jb_bp, 1800.0f, 1.4f);
    jb_k = 1.0f - fm_expf(-FM_TWO_PI * JB_LP_HZ / SR);
    jb_l1 = jb_l2 = 0.0f;
    svf_set(&mur_bp, 650.0f, 0.7f);
    svf_set(&wd_bp, 420.0f, 0.6f);
    svf_set(&ft_bp, 900.0f, 0.5f);
    svf_set(&pj_bp, 700.0f, 0.9f);
    tape_len = tape_len_t = 0.5f * TAPE_SR;
    now = 0;
    static_end = gate_open_at = 0;               /* (the clock from 0 again: no static left from before) */
    req_n = 0;
    seen_n = -1;
}

void nc_channel(int ch, int prog)
{
    req_ec = 0;
    req_ch = ch;
    req_prog = prog;
    req_n++;
}
int nc_asked(void) { return seen_n != req_n; }
void nc_catch(int ch, int prog)
{
    req_ec = 1;
    req_ch = ch;
    req_prog = prog;
    req_n++;
}
void nc_state(const float s[4])
{
    int i;
    for (i = 0; i < 4; i++)
        S[i] = fm_clampf(s[i], 0.0f, 1.0f);
}
void nc_rec_down(void) { rec_downs++; }
void nc_rec_catch(void) { rec_catches++; }
void nc_rec_clear(void) { rec_clears++; }
void nc_mute(int on) { muted = on; }
void nc_param(int id, float v)
{
    if (id >= 0 && id < NC_NPARAM)
        P[id] = fm_clampf(v, 0.0f, 1.0f);
}
static volatile int snow;
void nc_snow(int on) { snow = on; }

static void chunk(float *l, float *r, uint32_t n)
{
    static float src[BLK], jb[BLK], en[BLK];
    uint32_t j;
    int i;
    float s0 = S[0], s2 = S[2], s3 = S[3];
    float wet, dk, mk, mur, wowd, hiss, crackle, rr_hiss = 0.0f;
    float sat_k, sat_o, gr_rate, gr_q, gr_iq, hzm, wd, nw_ah, nw_al;
    (void)s0;
    {   /* the pages' settings, followed (~60 ms) */
        float kq = fm_minf(1.0f, (float)n / (0.06f * SR)), far, drv, g, f;
        for (i = 0; i < NC_NPARAM; i++)
            Q[i] += (P[i] - Q[i]) * kq;
        wet = (st_cur->wet + s2 * 0.4f) * pmul(Q[NC_P_ROOM], 2.0f);
        far = Q[NC_P_FAR] == 0.5f ? 1.0f : fm_expf((0.5f - Q[NC_P_FAR]) * 2.2f);   /* (far: darker) */
        dk = 1.0f - fm_expf(-FM_TWO_PI * fm_minf(0.4f * SR, st_cur->dist * (1.0f - s2 * 0.6f) * far) / SR);
        wowd = (0.001f + s3 * 0.003f) * pmul(Q[NC_P_WOW], 2.5f);
        hiss = (0.002f + s3 * 0.01f) * pmul(Q[NC_P_DUST], 2.5f);
        if (hour == NC_RERUN) {                  /* the rerun's tape, worn: the wow deeper, more hiss, but dull (a
                                                  * videotape's sound: nothing high) */
            wowd = wowd * 2.2f + 0.0012f;
            rr_hiss = hiss * 1.5f + 0.006f;
        }
        crackle = (0.035f + s3 * 0.07f) * pmul(Q[NC_P_DUST], 2.5f);
        drv = Q[NC_P_DRIVE] == 0.5f ? 1.0f : fm_expf((Q[NC_P_DRIVE] - 0.5f) * 2.77f);   /* 1/4 .. 4 times */
        sat_k = 1.21f * drv;                     /* (the same level, small; the more, the sooner it bends) */
        sat_o = 1.127f * sat_norm * 0.976f / drv;
        g = Q[NC_P_GRIT];
        gr_rate = g < 0.005f ? 0.0f : 1.0f / (1.0f + 5.0f * g);   /* 44.1 .. 7.4 kHz */
        gr_q = fm_exp2f(-15.0f + 9.0f * fm_sqrtf(g));   /* 16 .. 7 bits (soon fewer) */
        gr_iq = 1.0f / gr_q;
        hzm = pmul(Q[NC_P_HAZE], 2.5f);
        wd = pmul(Q[NC_P_WIDE], 2.0f);
        g = Q[NC_P_NARROW];
        f = 18.0f * fm_expf(2.83f * (g > 0.0f ? fm_powf(g, 1.8f) : 0.0f));   /* 18 .. 300 Hz (late: the lows
                                                  * the last to go; below 18 Hz, the rumble's, always) */
        nw_ah = 1.0f - fm_expf(-FM_TWO_PI * f / SR);
        f = 22000.0f * fm_expf(-Q[NC_P_NARROW] * 2.04f);   /* 22 .. 2.9 kHz */
        if (hour == NC_RERUN)                    /* (the rerun: a videotape's sound track, to 9 kHz or so) */
            f = fm_minf(f, 9000.0f);
        nw_al = 1.0f - fm_expf(-FM_TWO_PI * fm_minf(f, 0.45f * SR) / SR);
    }
    if (seen_n != req_n) {                       /* the UI asked for a channel or a programme */
        int ch = req_ch, pr = (req_prog % nc_progs(req_ch) + nc_progs(req_ch)) % nc_progs(req_ch), hr = nc_hour(ch, pr),
            tempo = 0, ec = req_ec, zapped = ch != cur_ch && cur_ch >= 0 && !ec;
        uint32_t late = 0, at0 = zapped ? now + (uint32_t)(0.7f * SR) : now + 64u;   /* (the gate's opening: zap's) */
        uint32_t u = (now ^ now >> 13) * 2654435761u;   /* (the moment's chance: not the record's, which is the
                                                  * same each time it is tuned in) */
        seen_n = req_n;
        ec_open = 0;
        if (ec) {                                /* the eye-catch: its sting, then the programme (nothing of the
                                                  * hour's first); till then the record's sound shut, its echoes and
                                                  * its dust too (a cut to the card) */
            late = (uint32_t)((float)NC_EC_MS * 0.001f * SR) - 64u;
            ec_open = now + 64u + late;
            ec_open += !ec_open;
        }
        else if (hr == 2 && u >> 31) {                /* tuned in at the morning: half the time a commercial first */
            tempo = 120 + (int)(u >> 8 & 15u);
            late = (uint32_t)((cm_secs(u, tempo) + 0.5f) * SR);
        } else if (hr == 1 && (u >> 8 & 255u) < 77u) {   /* at night: three in ten, the station's name first */
            tempo = -1;
            late = (uint32_t)(4.9f * SR);
        } else if (hr == 3 && (u >> 8 & 255u) < 90u)   /* at the broadcast's end: a third, the test card first */
            late = (uint32_t)(5.5f * SR);
        first_until = 0;                         /* (what comes first: till the record begins) */
        if (late && !ec) {
            first_until = (zapped ? now + (uint32_t)(0.7f * SR) : now + 64u) + late;
            first_until += !first_until;
        }
        if (zapped)
            zap(ch, pr, late);
        else {
            tune_in(ch, pr, now + 64u + late);
            t_src = playable(ch, pr) ? 1.0f : 0.0f;
        }
        if (ec)
            ec_play(at0, u);
        else if (tempo > 0)
            cm_play(at0, tempo, u);
        else if (tempo < 0)
            id_play(at0, u);
        else if (late)
            card_until = at0 + late - (uint32_t)(0.5f * SR);
        cur_ch = ch;
        cur_prog = pr;
    }
    {
        static int down_seen, catch_seen, clear_seen;
        static uint32_t down_at;
        if (rr_last && (int32_t)(now - rr_end) >= 0)   /* (REC's own section played over: done) */
            rr = rr_last = 0;
        if (down_seen != rec_downs) {            /* REC down: when, noted (the catch is from there) */
            down_seen = rec_downs;
            down_at = now;
        }
        if (catch_seen != rec_catches) {         /* REC let go soon after: from its press, whatever plays (the song, a
                                                  * loop, REC's own again), a section by lot, played over */
            uint32_t ts = (int32_t)(now - down_at) < (int32_t)SR ? down_at : now;
            catch_seen = rec_catches;
            if (!lingering && !rec_ending && playing_ok && bar > 0 && !nc_static) {   /* (from then) */
                rec_now(ts);
                nc_held = 2;
            } else {                             /* (from the next bar it can) */
                rec_want = 1;
                nc_held = 1;
            }
        }
        if (clear_seen != rec_clears) {          /* REC held: the section forgotten; its loop's pass playing the last
                                                  * (REC's own, still being caught: as it was, nothing kept) */
            clear_seen = rec_clears;
            if (rr)                              /* (REC's own, caught or playing over: the song again at once,
                                                  * nothing played over more) */
                rec_stop(now);
            rec_want = 0;
            rs_n = 0;
            rs_pending = 0;
            rr = rr_last = 0;
            if (pr_rs == 1 && pr_mode == PR_REC) {
                pr_mode = PR_PLAY;
                pr_win = 0;
                pr_rs = 0;
                gen_limit = 0;
                fm_from = bar;
            } else if (pr_rs && pr_mode == PR_LOOP) {
                if (pr_win || (pr_chop & 4))
                    loop_end_now();
                else
                    pr_passes = pr_pass + 1;
            }
            nc_held = 0;
        }
        if (nc_held == 2 && pr_mode == PR_PLAY && !rs_pending)   /* (gone some other way) */
            nc_held = rs_n ? 3 : 0;
    }
    if (gate_open_at && (int32_t)(now - gate_open_at) >= 0) {
        gate_open_at = 0;
        t_src = playing_ok ? 1.0f : 0.0f;
    }
    if (snow) {                                  /* the set warming up: only the snow, the music waiting behind it */
        static_end = now + n + 1u;
        gate_open_at = now + (uint32_t)(0.15f * SR);
        t_src = 0.0f;
    }
    nc_static = static_end && (int32_t)(static_end - now) > 0;
    if (playing_ok && !(rec_ending && g_rec <= 0.0f))   /* (a record ended and silent: nothing more of it) */
        while ((int32_t)(next_bar - now) < (int32_t)(0.25f * SR))
            next_bar = pr_mode == PR_LOOP ? loop_queue() : next_bar + bar_next(next_bar);
    else
        next_bar = now + n;
    for (i = 0; i < ev_n;) {                     /* a seam due in this chunk first (before what starts with it) */
        if (ev[i].kind == K_SEAM && (int32_t)(ev[i].t - now) < (int32_t)n) {
            int32_t d = (int32_t)(ev[i].t - now);
            if (d < 0)
                d = 0;
            if (ev[i].aux != 3)                  /* (3: REC's start, nothing cut) */
                seam();
            gr_ph = 1.0f;                        /* (the grain's clock from here: each pass the same) */
            if (ev[i].aux == 2 && pr_drag > 0.0f) {   /* (from its start, whatever was dragging) */
                drag_ph = 1.0f;
                drag_start(pr_drag, 0.3f);
            }
            if (ev[i].aux == 1 || ev[i].aux == 3) {
                nc_pass_rec++;
                pr_clk0 = src_clk + (uint32_t)d;
                if (pr_chop & 8)                 /* (the room's wobble too: whole turns in it, or, too short,
                                                  * left free) */
                    plate_lfo_free();
                else
                    plate_lfo_fit(pr_chop & 4 ? pr_hl : pr_chop ? pr_len / 2u : pr_len);
            } else if (ev[i].aux == 2) {
                nc_chop = (uint8_t)(pr_chop != 0);
                nc_pass_again++;
                if (!(pr_chop & 8))
                    plate_lfo_back();
                src_clk = pr_clk0 - (uint32_t)d;   /* (the wow again from the loop's start: the heads jump; */
                xf_l = tape_wow;                 /* the old ones stay a moment, fading) */
                xf_r = tape_wow_r;
                xf_el = ens_dl;
                xf_er = ens_dr;
                xf_n = XF_N;
            }
            ev[i] = ev[--ev_n];
        } else
            i++;
    }
    for (i = 0; i < ev_n;) {                     /* the events due in this chunk */
        int32_t d = (int32_t)(ev[i].t - now);
        if (d < (int32_t)n) {
            if (musical(ev[i].kind)) {           /* (heard: REC may take it) */
                hr[hr_i++] = ev[i];
                if (hr_cnt < HRN)
                    hr_cnt++;
            }
            fire(&ev[i], d > 0 ? d : 0);
            ev[i] = ev[--ev_n];
        } else
            i++;
    }
    if (lingering && (int32_t)(now - linger_end) >= 0)
        linger_stop();
    if (pr_mode == PR_PLAY && (int32_t)(now - busy_until) >= 0)
        plate_lfo_free();
    if (tape_stale && (int32_t)(now - stale_end) >= 0)
        tape_stale = 0;
    if (playing_ok && !rec_ending && ((int32_t)(now - rec_end) >= 0 || fm_closed == 2) &&
        pr_mode == PR_PLAY && !lingering && !tape_stale && (int32_t)(now - busy_until) >= 0) {
        rec_ending = 1;                          /* the record ends: */
        for (i = 0; i < ev_n;)                   /* (no fragment already planned: the ending is its own) */
            if (ev[i].kind == K_LINGER)
                ev[i] = ev[--ev_n];
            else
                i++;
        float u = fm_closed == 2 ? (fm_frand() < 0.6f ? 0.0f : 0.4f) : frand();   /* (after the form's close: the
                                                  * tape stopped, or the record dissolved; never a fade) */
#if defined NC_DEBUG
        fprintf(stderr, "record ends at %.1f s: %s\n", (double)now / SR, u < 0.25f ? "stop" : u < 0.55f ? "dissolve" : "fade");
#endif
        if (u < 0.25f) {                         /* the tape stopped */
            ev_add(now + n, K_LINGER, 32, 0, (uint32_t)(1.3f * SR), 1, 1, (uint32_t)(0.4f * TAPE_SR));
            rec_next = now + (uint32_t)(4.5f * SR);
        } else if (u < 0.55f) {                  /* dissolved: its last seconds drawn out into a smear, a long while,
                                                  * fading */
            float D = (22.0f + 16.0f * frand()) * SR;
            ev_add(now + n, K_LINGER, 4, irand(256), (uint32_t)D, 1, 1, (uint32_t)((1.5f + 2.0f * frand()) * TAPE_SR));
            rec_dis = now + (uint32_t)(D - 12.0f * SR);
            rec_next = now + (uint32_t)D + (uint32_t)(2.5f * SR);
        } else {                                 /* a fade of six seconds */
            rec_fall = 1.0f / (6.0f * SR);
            rec_next = now + (uint32_t)(10.0f * SR);
        }
    }
    if (rec_dis && (int32_t)(now - rec_dis) >= 0) {   /* the dissolve fades, twelve seconds */
        rec_dis = 0;
        end_fall = 1.0f / (12.0f * SR);
    }
    g_wx += ((frz && frz_rate < 1.0f ? 0.45f : 0.0f) - g_wx) * fm_minf(1.0f, (float)n / (1.5f * SR));
    nc_busy = (uint8_t)(pr_mode != PR_PLAY || lingering || rec_ending || (int32_t)(busy_until - now) > 0);
    jb_g0 = jb_g;                                /* (followed through the chunk, sample by sample) */
    if (cm_end && !cm_on && (int32_t)(now + n - cm_from) >= 0) {   /* the commercial begins (this chunk) */
        cm_on = 1;
        svf_set(&jb_bp, 1400.0f, 0.55f);
        jb_g = cm_g;
        jb_down = 0.0f;
    }
    if (cm_end && (int32_t)(now - cm_end) >= 0) {   /* the commercial over: its last notes fading, the set's level
                                                  * back down over 0.8 s, then its speaker as it was */
        cm_end = 0;
        cm_on = 0;
        jb_down = (jb_g - 0.9f) / (0.8f * SR);
    }
    if (jb_down > 0.0f) {
        jb_g -= jb_down * (float)n;
        if (jb_g <= 0.9f) {
            jb_g = 0.9f;
            jb_down = 0.0f;
            svf_set(&jb_bp, 1800.0f, 1.4f);
        }
    }
    nc_cm = cm_on && !cm_id;
    nc_fc = nc_cm && cm_fc;
    nc_id = cm_on && cm_id == 1;
    nc_ec = cm_on && cm_id == 2;
    if (rec_next && (int32_t)(now - rec_next) >= 0 && (hour == 2 || hour == 1) && !cm_had) {   /* the morning: a
                                                  * commercial first, now and then; the night: the station's name */
        cm_had = 1;
        if (frand() < (hour == 2 ? 0.5f : 0.4f)) {
            uint32_t sd = rnd();                 /* (the record's chance: the next record draws its own again) */
            if (hour == 2)
                cm_play(now + (uint32_t)(0.3f * SR), 120 + irand(16), sd);
            else
                id_play(now + (uint32_t)(0.3f * SR), sd);
            rec_next = cm_end + (uint32_t)(0.8f * SR);
        }
    }
    if (rec_next && (int32_t)(now - rec_next) >= 0) {   /* the next record */
#if defined NC_DEBUG
        fprintf(stderr, "next record at %.1f s\n", (double)now / SR);
#endif
        cm_had = 0;
        uint32_t t1 = now + (uint32_t)(0.04f * SR);   /* (after the last record's sounds are let go) */
        float ge = g_end;
        trk[rec_slot]++;
        nc_records++;
        tune_in(cur_ch, cur_prog, t1);
        g_rec = 0.0f;                            /* rising to the record's first note */
        g_end = ge;                              /* the tape cleared (the last record's echoes) before it is read: */
        g_end_t = 0.0f;                          /* its reads faded first (10 ms) */
        end_fall = 1.0f / (0.01f * SR);
        wipe_n = TAPE_N;
        wipe_p = tape_w + 1;
        g_fb = 0.0f;
        if (frand() < 0.4f) {                    /* the record starts muffled, opening after four bars */
            float r = rate_now();
            uint32_t bar4 = (uint32_t)(16.0f * 60.0f / (float)song.tempo / r * SR);
            ev_add(t1, K_MUF, 0, 0, 0, 1, 1, (uint32_t)(500 + irand(400)));
            ev_add(t1 + bar4, K_MUF, 0, 0, 0, 1, 1, 0);
        }
    }
    if (wipe_n > 0) {                            /* the clearing, a little a chunk (~45 ms in all) */
        int k = wipe_n < 1024 ? wipe_n : 1024;
        wipe_n -= k;
        while (k--) {
            if (wipe_p >= TAPE_N)
                wipe_p -= TAPE_N;
            tape[wipe_p++] = 0;
        }
        g_fb = 0.0f;                             /* (nothing fed back meanwhile: it would write the old record again) */
        if (!wipe_n) {
            g_end_t = 1.0f;
            end_fall = 0.0f;
        }
    }
    weak0 = weak;                                /* (followed through the chunk, sample by sample) */
    if (weak_len) {                              /* a weak signal: in at once, out over ~0.15 s */
        int in = (int32_t)(now - weak_at) >= 0 && (int32_t)(now - weak_at - weak_len) < 0;
        weak += ((in ? 1.0f : 0.0f) - weak) * (in ? 0.5f : fm_minf(1.0f, (float)n / (0.15f * SR)));
        if (!in && (int32_t)(now - weak_at) >= 0 && weak < 0.002f) {
            weak = 0.0f;
            weak_len = 0;
        }
    }
    nc_weak = weak;
    if (st_kind == ST_END_RADIO) {               /* the radio falling asleep: the station drifts away and back (two
                                                  * slow swells out of step: deep only when both are) */
        float u;
        rf_ph[0] += (float)n * (1.0f / (11.0f * SR));
        rf_ph[1] += (float)n * (1.0f / (17.0f * SR));
        if (rf_ph[0] >= 1.0f)
            rf_ph[0] -= 1.0f;
        if (rf_ph[1] >= 1.0f)
            rf_ph[1] -= 1.0f;
        u = (0.5f - 0.5f * sine(rf_ph[0])) * (0.5f - 0.5f * sine(rf_ph[1]));
        g_lvl = LVL[st_kind] * HOUR[hour].lvl * (1.0f - 0.55f * u);
    }
    if (drop_end && (int32_t)(now - drop_end) >= 0) {
        drop_end = 0;
        t_drop = 1.0f;
    }
    for (j = 0; j < n; j++)
        src[j] = jb[j] = en[j] = 0.0f;
    voices_render(src, jb, en, n);
    vox_render(&vx, src, n);
    vox_render(&vt, src, n);
    vox_render(&vh, src, n);
    vox_render(&vht, src, n);
    vox_render(&vc, jb, n);                      /* (the commercial's singer: the set's) */
    vox_render(&vct, jb, n);
    drums_render(src, n);
    for (i = 0; i < 2; i++) {                    /* (a song that stays: the backing voices) */
        vox_render(&vb[i], src, n);
        vox_render(&vbt[i], src, n);
    }
    gtr_render(src, en, n);
    room_render(src, n);
    plate_tick(0.82f);
    wow_ph = (float)(src_clk % 88200u) * (1.0f / 88200.0f);   /* 0.5 Hz */
    {   /* the chorus: 0.6 Hz, 5.4-8.6 ms, the right's against the left's; in or out over ~50 ms. LFO's K3, うねり:
         * below the middle less (none at 0), above more, to as loud as the chords and swung 2.5 times as deep, on
         * the kinds with none too */
        float e = sine((float)(src_clk % 73500u) * (1.0f / 73500.0f)), v = Q[NC_P_SWELL],
              to = v <= 0.5f ? ens_amt * 2.0f * v : ens_amt + (1.0f - ens_amt) * 2.0f * (v - 0.5f),
              dm = v <= 0.5f ? 1.0f : 1.0f + 3.0f * (v - 0.5f);
        ens_up = (uint8_t)(v > 0.5f);
        ens_dl = (0.007f + 0.0016f * dm * e) * SR;
        ens_dr = (0.007f - 0.0016f * dm * e) * SR;
        g_ens += (to - g_ens) * fm_minf(1.0f, (float)n / (0.05f * SR));
        if (g_ens < 1e-4f && to <= 0.0f)
            g_ens = 0.0f;
        nc_chorus = (uint16_t)(g_ens * 1000.0f + 0.5f);
    }
    flut_ph = (float)(src_clk % 7230u) * (1.0f / 7230.0f);    /* 6.1 Hz */
    src_clk += n;
    tape_wow = wowd * 0.5f * sine(wow_ph) +
               0.00006f * (hour == NC_RERUN ? 2.5f : 1.0f) * pmul(Q[NC_P_FLUTTER], 4.0f) *   /* the flutter: a
                                                  * capstan's, and a faster, smaller one (the rerun's worn) */
                   (sine(flut_ph) + 0.4f * sine((float)(src_clk % 3903u) * (1.0f / 3903.0f))) +
               0.0008f * sine((float)(src_clk % 339231u) * (1.0f / 339231.0f));   /* and a drift, 0.13 Hz */
    tape_wow_r = tape_wow + 0.00012f + 0.00009f * sine(wow_ph * 3.0f + 0.4f);   /* the right a little apart */
    if (drag_ph < 1.0f) {                        /* a drag: down and back, a raised cosine (a half sine bent the
                                                  * pitch at once, at its start and its end) */
        float g = drag_dep * (0.5f - 0.5f * sine(drag_ph + 0.25f));
        tape_wow += g;
        tape_wow_r += g;
        drag_ph += drag_inc * (float)n;
    } else if (playing_ok && pr_mode == PR_PLAY && (int32_t)(now - busy_until) >= 0 &&   /* now and then (not in
                                                  * a loop: it is played again the same) */
               noise() > 1.0f - (float)n / SR * (0.02f + s3 * 0.06f) * pmul(P[NC_P_DRAG], 3.0f))
        drag_start(0.004f + 0.006f * (0.5f + 0.5f * noise()), 0.35f + 0.4f * (0.5f + 0.5f * noise()));
#if defined NC_NOCRACKLE
    hiss = crackle = rr_hiss = 0.0f;             /* (a test: clicks of our own, not the record's) */
#endif
#if defined NC_DRYTEST
    tape_wow = tape_wow_r = 0.0f;                /* (a test: the loops' exactness without the wow) */
    wet = 0.0f;
    t_rd = 0.0f;
    hiss = crackle = rr_hiss = 0.0f;
#endif
    mur_ph += 0.13f * (float)n / SR;             /* the murmur's swell */
    if (mur_ph >= 1.0f)
        mur_ph -= 1.0f;
    g_mur += (st_cur->murmur - g_mur) * 0.01f;
    g_horn += ((st_kind == ST_ROOF || st_kind == ST_HOLD ? 1.0f : 0.0f) - g_horn) * 0.05f;   /* (the roof's horn, the
                                                  * phone's line: in and out) */
    if (st_kind == ST_ROOF || st_kind == ST_HOLD) {
        horn_k = st_kind == ST_ROOF ? 0.0212f : 0.0419f;   /* (~150 Hz; ~300 Hz) */
        horn_two = st_kind == ST_HOLD;
    }
    g_mono += ((st_kind == ST_HOLD ? 1.0f : hour == NC_RERUN ? 0.7f : 0.0f) - g_mono) * 0.05f;   /* (the phone: one
                                                  * side; the rerun's tape: near one) */
    g_rev += ((st_kind == ST_REV ? 0.7f : 0.0f) - g_rev) * 0.05f;   /* (the reversed echoes) */
    mur = g_mur * (1.0f + 0.5f * sine(mur_ph));
    if (st_kind == ST_ROOF) {                    /* the roof's wind, not a crowd: gusts (two slow swells out of step,
                                                  * strong only when both are) */
        wd_ph[0] += (float)n * (1.0f / (7.0f * SR));
        wd_ph[1] += (float)n * (1.0f / (12.0f * SR));
        if (wd_ph[0] >= 1.0f)
            wd_ph[0] -= 1.0f;
        if (wd_ph[1] >= 1.0f)
            wd_ph[1] -= 1.0f;
        mur = g_mur * (0.3f + 2.4f * (0.5f + 0.5f * sine(wd_ph[0])) * (0.5f + 0.5f * sine(wd_ph[1])));
    } else if (st_kind == ST_WALL) {             /* the wall: its lowpass, ~450 Hz; through the door ~8 kHz */
        g_wl += ((nc_door ? 1.0f : 0.0f) - g_wl) * 0.02f;
        wl_k = 1.0f - fm_expf(-FM_TWO_PI * 450.0f * fm_expf(2.88f * g_wl) / SR);
        wl_g = 1.0f + 0.65f * (1.0f - g_wl);     /* (shut, 4 dB up: on a small speaker still the quieter by 2 dB, not
                                                  * by 3.5; the more muffled for it) */
    } else if (st_kind == ST_SEATS)              /* the projector, not a crowd: steady */
        mur = g_mur;
    else if (st_kind == ST_POOL) {               /* the pool's water, not a crowd: lapping, a swell every few seconds */
        float l;
        pl_ph += (float)n * (1.0f / (3.5f * SR));
        if (pl_ph >= 1.0f)
            pl_ph -= 1.0f;
        l = 0.5f + 0.5f * sine(pl_ph);
        mur = g_mur * (0.2f + 1.6f * l * l);
    }
    else if (st_kind == ST_TAXI) {               /* the rain on the roof, not a crowd: heavier, lighter */
        pl_ph += (float)n * (1.0f / (9.0f * SR));
        if (pl_ph >= 1.0f)
            pl_ph -= 1.0f;
        mur = g_mur * (1.0f + 0.35f * sine(pl_ph));
    } else if (st_kind == ST_LAUNDRY) {          /* the dryer, not a crowd: its drum, a swell each time round */
        pl_ph += (float)n * (1.0f / (1.15f * SR));
        if (pl_ph >= 1.0f)
            pl_ph -= 1.0f;
        mur = g_mur * (0.75f + 0.5f * (0.5f + 0.5f * sine(pl_ph)));
    } else if (st_kind == ST_FOUNT) {            /* the fountain's water, not a crowd: as high as its jets */
        g_ft += (0.35f + 0.13f * (float)nc_jet - g_ft) * 0.01f;   /* (as loud as its jets are high) */
        mur = g_mur * g_ft;
    }
    {   /* the muffle closes fast, opens over a second or so */
        float tg = muf_t > 0.0f ? muf_t : 20000.0f;
        muf_hz += (tg - muf_hz) * (tg < muf_hz ? 0.08f : 0.0012f + 0.00004f * muf_hz * 0.05f);
        mk = muf_hz < 14000.0f ? 1.0f - fm_expf(-FM_TWO_PI * muf_hz / SR) : 1.0f;
        mf_g = 1.0f + 0.15f * fm_maxf(0.0f, 1.0f - muf_hz * (1.0f / 14000.0f));
        if (mk < 0.999f && !mf_on) {
            mf_l[0] = mf_l[1] = dist_l;
            mf_r[0] = mf_r[1] = dist_r;
            mf_on = 1;
        } else if (mk >= 0.999f)
            mf_on = 0;
    }
    wet += g_wx;                                 /* (a smear: more room) */
    for (j = 0; j < n; j++) {
        float x, w, w2, y, y2, tp, pre, pre2, wl, wr, out_l, out_r, ol, or_;
        g_src += (t_src - g_src) * 0.006f;
        g_wr += (t_wr - g_wr) * 0.006f;
        g_fb += (t_fb - g_fb) * 0.006f;
        g_dry += (t_dry - g_dry) * 0.006f;
        g_rd += (t_rd - g_rd) * 0.006f;
        g_drop += (t_drop - g_drop) * (t_drop < g_drop ? 0.02f : 0.002f);
        g_out += ((muted ? 0.0f : 1.0f) - g_out) * 0.002f;
        g_trim += (t_trim - g_trim) * 0.002f;
        if (rec_fall > 0.0f)
            g_rec = fm_maxf(0.0f, g_rec - rec_fall);
        else if (g_rec < 1.0f)                   /* a next record rising (40 ms) */
            g_rec = fm_minf(1.0f, g_rec + 1.0f / (0.04f * SR));
        x = src[j] * g_src * g_lvl * g_rec;
        if (g_horn > 1e-4f) {                    /* the roof's horn: the lows thinned (~150 Hz, gently); the
                                                  * phone's line: more, and twice */
            horn_lp += horn_k * (x - horn_lp);
            x -= g_horn * horn_lp;
            if (horn_two) {
                horn_lp2 += horn_k * (x - horn_lp2);
                x -= g_horn * horn_lp2;
            }
        }
        tilt_lp += 0.25f * (x - tilt_lp);        /* the source's presence: above ~2 kHz twice as loud (a record's
                                                  * mastering, before it was slowed and worn) */
        x += 1.0f * (x - tilt_lp);
        air_lp += 0.393f * (x - air_lp);         /* the air */
        x += g_air * (x - air_lp);
        if (horn_two && g_horn > 1e-4f) {        /* the phone's line: its top gone too (two poles at ~3 kHz, after
                                                  * the record's presence and air, so as not to be brought back) */
            ph_lp[0] += 0.348f * (x - ph_lp[0]);
            ph_lp[1] += 0.348f * (ph_lp[0] - ph_lp[1]);
            x += g_horn * (ph_lp[1] - x);
        }
        wowb[wow_w] = x;                         /* the wow */
        ensb[wow_w] = en[j] * g_src * g_lvl * g_rec;
        w = wow_tap(0.03f * SR + tape_wow * SR);
        w2 = wow_tap(0.03f * SR + tape_wow_r * SR);   /* the right: the same line, its own swing (the width) */
        {
            float a = xf_n > 0 ? (float)xf_n * (1.0f / XF_N) : 0.0f;
            if (xf_n > 0) {                      /* a pass's seam: from where the heads were, a crossfade */
                w += (wow_tap(0.03f * SR + xf_l * SR) - w) * a;
                w2 += (wow_tap(0.03f * SR + xf_r * SR) - w2) * a;
            }
            if (g_ens > 0.0f) {                  /* the chords' chorus (ahead of the dry: no further back than
                                                  * the line holds) */
                float el = ens_tap(0.03f * SR + tape_wow * SR - ens_dl), er = ens_tap(0.03f * SR + tape_wow_r * SR - ens_dr);
                if (xf_n > 0) {
                    el += (ens_tap(0.03f * SR + xf_l * SR - xf_el) - el) * a;
                    er += (ens_tap(0.03f * SR + xf_r * SR - xf_er) - er) * a;
                }
                w += g_ens * el;
                w2 += g_ens * er;
            }
            if (xf_n > 0)
                xf_n--;
        }
        if (g_mono > 1e-4f)                      /* (the phone: one side) */
            w2 += g_mono * (w - w2);
        if (++wow_w >= WOW_N)
            wow_w = 0;
        y = sat_o * fm_tanhf(sat_k * w);         /* the tape's warmth */
        y2 = sat_o * fm_tanhf(sat_k * w2);
        if (gr_rate > 0.0f) {                    /* the grain */
            gr_ph += gr_rate;
            if (gr_ph >= 1.0f) {
                gr_ph -= 1.0f;
                gr_l = (float)(int32_t)(y * gr_iq + (y < 0.0f ? -0.5f : 0.5f)) * gr_q;
                gr_r = (float)(int32_t)(y2 * gr_iq + (y2 < 0.0f ? -0.5f : 0.5f)) * gr_q;
            }
            y = gr_l;
            y2 = gr_r;
        } else
            gr_ph = 1.0f;
        tp = tape_tick(0.5f * (y + y2));
        if (end_fall > 0.0f)
            g_end = fm_maxf(0.0f, g_end - end_fall);
        else
            g_end += (g_end_t - g_end) * 0.0005f;
        tp = (tp * g_rd + hz_lp * g_haze * hzm) * g_end;
        if (g_rev > 1e-4f)                       /* (the reversed echoes: heard as they are, not as the echo is) */
            tp += g_rev * rev_tick(now + j) * g_end;
        if (mur > 1e-5f) {                       /* a shop's murmur, beyond the music */
            if (st_kind == ST_SEATS) {           /* (the projector: its twenty-four frames a second) */
                pj_ph += 24.0f / SR;
                if (pj_ph >= 1.0f)
                    pj_ph -= 1.0f;
                tp += svf_bp(&pj_bp, noise()) * mur * (pj_ph < 0.25f ? 1.6f : 0.4f);
            } else if (st_kind == ST_FOUNT || st_kind == ST_TAXI) {   /* (the water: its splash flickering) */
                ft_e += (fm_fabsf(noise()) - ft_e) * 0.004f;
                tp += svf_bp(&ft_bp, noise()) * mur * (0.2f + 2.4f * ft_e);
            } else
                tp += svf_bp(st_kind == ST_ROOF || st_kind == ST_POOL || st_kind == ST_LAUNDRY ? &wd_bp : &mur_bp, noise()) * mur;
        }
        pre = y * g_dry + tp;
        pre2 = y2 * g_dry + tp;
        reverb((pre + pre2) * 0.25f, &wl, &wr);
        out_l = pre + wet * 1.4f * wl;
        out_r = pre2 + wet * 1.4f * wr;
        dist_l += dk * (out_l - dist_l);         /* the distance */
        dist_r += dk * (out_r - dist_r);
        ol = dist_l;
        or_ = dist_r;
        if (mf_on) {                             /* the muffle */
            mf_l[0] += mk * (dist_l - mf_l[0]);
            mf_l[1] += mk * (mf_l[0] - mf_l[1]);
            mf_r[0] += mk * (dist_r - mf_r[0]);
            mf_r[1] += mk * (mf_r[0] - mf_r[1]);
            ol = mf_l[1] * mf_g;
            or_ = mf_r[1] * mf_g;
        }
        if (st_kind == ST_WALL) {                /* the wall (two poles) */
            wl_l[0] += wl_k * (ol - wl_l[0]);
            wl_l[1] += wl_k * (wl_l[0] - wl_l[1]);
            wl_r[0] += wl_k * (or_ - wl_r[0]);
            wl_r[1] += wl_k * (wl_r[0] - wl_r[1]);
            ol = wl_l[1] * wl_g;
            or_ = wl_r[1] * wl_g;
        }
        {   /* the record: a click now and then (a little ringing), a low rumble; the hiss */
            float nz = noise();
            if (nz > 0.99993f) {
                float a = 0.5f + 0.5f * noise();   /* (not the music's chance: the music stays the same
                                                  * whatever the sound does) */
                crk = (a * a * a * 0.45f + 0.03f) * (noise() < 0.0f ? -1.0f : 1.0f);
            }
            crk_s = crk;
            crk *= -0.55f;
            rum += 0.002f * (noise() - rum);
            hiss_lp += 0.5f * (nz - hiss_lp);
            x = (crk_s + rum * 0.6f) * crackle + (nz - hiss_lp) * hiss;
            if (rr_hiss > 0.0f) {
                rr_lp += 0.35f * (nz - rr_lp);   /* (~3 kHz) */
                x += rr_lp * rr_hiss;
            }
        }
        if (wd != 1.0f) {                        /* the width (ENV) */
            float m = 0.5f * (ol + or_), sd = 0.5f * (ol - or_) * wd;
            ol = m + sd;
            or_ = m - sd;
        }
        out_l = ol * g_drop + x;                 /* the band (FX): the record and its dust, through a cassette */
        out_r = or_ * g_drop + x;
        nw_hl += nw_ah * (out_l - nw_hl);
        nw_hr += nw_ah * (out_r - nw_hr);
        out_l -= nw_hl;
        out_r -= nw_hr;
        nw_l1 += nw_al * (out_l - nw_l1);
        nw_l2 += nw_al * (nw_l1 - nw_l2);
        nw_r1 += nw_al * (out_r - nw_r1);
        nw_r2 += nw_al * (nw_r1 - nw_r2);
        {   /* the static between channels; the jingle through a narrow band (the set's, not the record's); a
             * weak signal: the record sinks a little under some static */
            float st = 0.0f, gw = g_trim;      /* (the programme's own level) */
            if (nc_static)
                st = svf_bp(&st_bp, noise()) * 0.22f;
            else if (weak > 0.001f || weak0 > 0.001f) {
                float wk = weak0 + (weak - weak0) * (float)j / (float)n;
                st = svf_bp(&st_bp, noise()) * 0.12f * wk;
                gw = g_trim * (1.0f - 0.45f * wk);
            }
            if (ec_open || g_ec < 1.0f) {        /* the eye-catch: the record shut (in a few ms), then open */
                float t = ec_open && (int32_t)(now + j - ec_open) < 0 ? 0.0f : 1.0f;
                g_ec += (t - g_ec) * 0.004f;
                if (t > 0.0f && g_ec > 0.9995f) {
                    g_ec = 1.0f;
                    ec_open = 0;
                }
                gw *= g_ec;
            }
            jb_l1 += jb_k * (svf_bp(&jb_bp, jb[j]) - jb_l1);
            jb_l2 += jb_k * (jb_l1 - jb_l2);
            st += jb_l2 * JB_MAKEUP * (jb_g0 == jb_g ? jb_g : jb_g0 + (jb_g - jb_g0) * (float)j / (float)n);
            out_l = (nw_l2 * gw + st) * g_out * 0.7f;
            out_r = (nw_r2 * gw + st) * g_out * 0.7f;
        }
        l[j] = fm_tanhf(out_l * 1.5f) * 0.95f;   /* the soft limit */
        r[j] = fm_tanhf(out_r * 1.5f) * 0.95f;
    }
    {
        float pk = 0.0f;
        for (j = 0; j < n; j++)
            pk = fm_maxf(pk, fm_fabsf(l[j]));
        nc_level += (pk - nc_level) * 0.05f;
    }
    if (card_until && (int32_t)(now - card_until) >= 0)
        card_until = 0;
    nc_between = rec_next != 0 && !lingering;    /* (a dissolve's smear, a stopped tape's last moment: still the
                                                  * record) */
    nc_card = card_until != 0;
    if (first_until && (int32_t)(now - first_until) >= 0)
        first_until = 0;
    nc_first = first_until != 0;
    nc_speed = rate_now() / song.r * (frz && frz_dec ? frz_vs : 1.0f);
    nc_fade = g_rec * g_end * (frz && frz_dec ? stop_g : 1.0f);
    nc_drag = drag_ph < 1.0f ? fm_minf(1.0f, drag_dep * 100.0f * (0.5f - 0.5f * sine(drag_ph + 0.25f))) : 0.0f;
    nc_muf = fm_clampf(1.0f - muf_hz * (1.0f / 14000.0f), 0.0f, 1.0f);
    now += n;
}

void nc_render(float *l, float *r, uint32_t n)
{
    uint32_t off = 0;
    while (off < n) {
        uint32_t m = BLK - (now & (BLK - 1u));   /* chunks on one grid whatever the caller's blocks (a loop's passes,
                                                  * whole chunks long, then fall on it the same each time) */
        if (m > n - off)
            m = n - off;
        chunk(l + off, r + off, m);
        off += m;
    }
}
