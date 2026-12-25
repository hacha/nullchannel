/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 hacha */
/* NULL CHANNEL's engine: comfortable music made by FM voices, slowed like a tape played slow, caught on a fragment
 * (one tape, which is the echo too), then a room. Threads: nc_render() runs in the audio interrupt; the nc_* setters
 * are called from the UI and only write words the render reads. */
#pragma once
#include <stdint.h>

#define NC_NCH 7                         /* channels (worlds) */
#define NC_KMAX 6                        /* kinds a channel, at most; each is heard at the five hours (as written,
                                          * night, morning, the broadcast's end, the rerun after it) */
#define NC_NHOUR 5
#define NC_RERUN 4                       /* the rerun: the records as written again, off a worn tape */
#define NC_PROGS_MAX (NC_NHOUR * NC_KMAX)
#define NC_NKIND 42                      /* kinds in all (a picture each) */
extern const uint8_t nc_kn[NC_NCH];      /* a channel's kinds */
extern const uint8_t nc_kind_of[NC_NCH][NC_KMAX];   /* and which, in PRESET's order within an hour */
static inline int nc_progs(int ch) { return NC_NHOUR * nc_kn[ch]; }
static inline int nc_hour(int ch, int prog)      /* (0 as written .. 4 the rerun): the programmes hour by hour, a
                                                  * channel's kinds in each (1-6 as written, 7-12 night ..) */
{
    return prog / nc_kn[ch];
}
static inline int nc_as(int hour) { return hour == NC_RERUN ? 0 : hour; }   /* the hour it was made at (the rerun's:
                                          * as written) */
static inline int nc_place(int ch, int prog)     /* (its kind's place in the channel) */
{
    return prog % nc_kn[ch];
}
static inline int nc_kind(int ch, int prog) { return nc_kind_of[ch][nc_place(ch, prog)]; }
static inline int nc_prog(int ch, int hour, int place)   /* the programme of a kind's place at an hour */
{
    return hour * nc_kn[ch] + place;
}
#define NC_NVOICE 8                      /* FM voices */

void nc_init(void);
void nc_render(float *l, float *r, uint32_t n);   /* the mix, about -1..1 before the soft clip (done here) */

void nc_channel(int ch, int prog);       /* change channel (static between) or programme (no static) */
#define NC_EC_MS 2600u                   /* the eye-catch: its card and its sting, then the programme (ms) */
void nc_catch(int ch, int prog);         /* the eye-catch, then ch's programme (no static; nothing of the hour's
                                          * before it) */
void nc_state(const float s[4]);         /* the hidden state, 0..1 each: sink, linger, distance, wear */
void nc_rec_down(void);                  /* REC down: when, noted */
void nc_rec_catch(void);                 /* REC let go soon after: a bar or two from when it went down kept, REC's
                                          * section, played over a few times; the set's loops play it after (a
                                          * loop of the set's on: that one kept) */
void nc_rec_clear(void);                 /* REC held: the section forgotten (its loop's pass playing the last) */
void nc_mute(int on);
void nc_snow(int on);                    /* only the snow while on (the set warming up) */

/* the panel's pages, four settings each, 0..1; nc_param_def: where each starts (0.5: as the programme has it, but the
 * grain and the band, which start a little worn). The sound's follow at once (smoothly); the loops' and fragments'
 * from the next one; the slowness from the next bar; 筋書き from the next record */
enum { NC_P_GRIT, NC_P_DRIVE, NC_P_NARROW, NC_P_DUST,   /* FX: the grain, the tape's drive, the band, the dust */
       NC_P_WOW, NC_P_FLUTTER, NC_P_SWELL, NC_P_DRAG,   /* LFO: the wow, the flutter, うねり (the chords' chorus: 0
                                                         * none, the middle each kind's own, 1 as loud as the chords
                                                         * and swung deeper, on every kind), the drags */
       NC_P_ROOM, NC_P_FAR, NC_P_WIDE, NC_P_HAZE,       /* ENV: the room, the distance, the width, the haze */
       NC_P_LOOP, NC_P_FORM, NC_P_FRAG, NC_P_SLOW,      /* SEQ: the loops (and the chops in them), 筋書き (how often a
                                                         * record's loops follow a form: 0 never, the middle as each
                                                         * kind has it, 1 every record), the fragments, the slowness */
       NC_P_SPILL, NC_P_SPEED, NC_P_HIGH, NC_P_TAIL,    /* ARP: the chord spilled (how often), its speed, how high, how
                                                         * long each note rings (none spilled: where it starts) */
       NC_NPARAM };
extern const float nc_param_def[NC_NPARAM];
void nc_param(int id, float v);

/* (UI) read only */
extern volatile uint8_t nc_stuck;        /* a fragment is looping */
extern volatile uint8_t nc_held;         /* REC: 0 no section, 1 waiting for a bar to start on, 2 being caught, 3 a
                                          * section kept */
extern volatile uint32_t nc_rs_plays;    /* loops of the set's own played with REC's section, since boot */
extern volatile uint32_t nc_rs_ms;       /* REC's section kept: its length (ms; 0: none kept yet) */
#if defined PLAT_HOST
extern int nc_rec_lot;                   /* (a test: REC's lot, fixed, percent; -1: drawn) */
#endif
extern volatile uint8_t nc_static;       /* the static between channels is on */
extern volatile uint32_t nc_lingers;     /* fragments caught since boot */
extern volatile uint32_t nc_offbeats;    /* fragments planned off the beat, since boot */
extern volatile uint8_t nc_fm_on;        /* this record's loops follow a form (筋書き) */
extern volatile uint16_t nc_chorus;      /* the chords' chorus now, per mille of the chords (うねり) */
extern volatile uint32_t nc_loops;       /* bars kept and played again, since boot */
extern volatile uint8_t nc_busy;         /* in the middle of something (a loop, a fragment, a record ending): a change
                                          * by itself waits for it */
extern volatile uint32_t nc_notes;       /* notes started since boot */
extern volatile uint32_t nc_steals;      /* notes cut while still held, for a new one (8 voices) */
extern volatile float nc_level;          /* the output's level lately, for the lights */
/* (UI) for the picture, which follows the sound */
extern volatile uint32_t nc_pass_rec;    /* loops begun (their first pass kept), since boot */
extern volatile uint32_t nc_pass_again;  /* passes played again (a loop's, a chop's), since boot */
extern volatile uint8_t nc_chop;         /* the loop now is a chop (two bars, over and over) */
extern volatile float nc_speed;          /* the record's speed, of its own (slower: below 1; a tape stopping: to 0) */
extern volatile float nc_fade;           /* the record's level (ending: to 0) */
extern volatile float nc_drag;           /* the tape held back now, 0..1 */
extern volatile float nc_muf;            /* the muffle, 0 open .. 1 shut */
extern volatile float nc_weak;           /* the broadcast's end: the signal weak a moment, 0..1 */
extern volatile uint32_t nc_weaks;       /* such moments, since boot */
extern volatile uint32_t nc_records;     /* records begun after another ended (a programme's next), since boot */
extern volatile uint8_t nc_between;      /* a record has ended, the next not begun */
extern volatile uint8_t nc_card;         /* the broadcast's end, just tuned in: the test card before the record */
extern volatile uint8_t nc_first;        /* tuned in: something before the record (a commercial, the station's name, the
                                          * test card), the record not begun */
int nc_asked(void);                      /* a change asked for, not yet taken */
extern volatile uint8_t nc_cm;           /* the morning: a commercial on now */
extern volatile uint8_t nc_fc;           /* (it is the day's weather) */
extern volatile uint32_t nc_cms;         /* such commercials, since boot */
extern volatile uint8_t nc_id;           /* the night: the station's name on now */
extern volatile uint32_t nc_ids;         /* such, since boot */
extern volatile uint8_t nc_ec;           /* the eye-catch's sting on now */
extern volatile uint32_t nc_ecs;         /* such, since boot */
extern volatile uint32_t nc_bells;       /* the records' bells struck (chimes, floors, transitions), since boot */
extern volatile uint32_t nc_keys;        /* their electric piano's notes */
extern volatile uint32_t nc_sung, nc_leads;   /* their singer's syllables (the first voice); their saxophone's notes
                                         * (the vibraphone's, in the morning, for it) */
extern volatile uint32_t nc_crashes;     /* their cymbals */
extern volatile uint32_t nc_bars;        /* bars begun (a little before each is heard) */
extern volatile uint8_t nc_load;         /* CH 06's loading: how far it has got, 0..6 (6: hung, a step short) */
extern volatile uint8_t nc_door;         /* CH 02's wall: its door open (1) or shut (0) this bar */
extern volatile uint8_t nc_roll;         /* CH 62's seats: the credits rolling (1) or over (0) */
extern volatile uint8_t nc_jet;          /* CH 09's fountain: how high its jets this bar, 0..5 (0: only dripping) */
extern volatile uint32_t nc_sbar, nc_sbar_ms;   /* CH 03's karaoke: the song's bar now (from its record's start), its
                                          * length (ms): the words coloured in time */
