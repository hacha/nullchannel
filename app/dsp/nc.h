/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 hacha */
/* NULL CHANNEL's engine: comfortable music made by FM voices, slowed like a tape played slow, caught on a fragment
 * (one tape, which is the echo too), then a room. Threads: nc_render() runs in the audio interrupt; the nc_* setters
 * are called from the UI and only write words the render reads. */
#pragma once
#include <stdint.h>

#define NC_NCH 4                         /* channels (worlds) */
#define NC_NVOICE 8                      /* FM voices */

void nc_init(void);
void nc_render(float *l, float *r, uint32_t n);   /* the mix, about -1..1 before the soft clip (done here) */

void nc_channel(int ch, int prog);       /* change channel (static between) or programme (no static) */
void nc_state(const float s[4]);         /* the hidden state, 0..1 each: sink, linger, distance, wear */
void nc_key(int k);                      /* a key: something may catch, or not */
void nc_mute(int on);
void nc_snow(int on);                    /* only the snow while on (the set warming up) */

/* (UI) read only */
extern volatile uint8_t nc_stuck;        /* a fragment is looping */
extern volatile uint8_t nc_static;       /* the static between channels is on */
extern volatile uint32_t nc_lingers;     /* fragments caught since boot */
extern volatile uint32_t nc_loops;       /* bars kept and played again, since boot */
extern volatile uint8_t nc_busy;         /* in the middle of something (a loop, a fragment, a record ending): a change
                                          * by itself waits for it */
extern volatile uint32_t nc_notes;       /* notes started since boot */
extern volatile uint32_t nc_steals;      /* notes cut while still held, for a new one (8 voices) */
extern volatile float nc_level;          /* the output's level lately, for the lights */
