/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 hacha */
/* NULL CHANNEL: the app's half of the contract with fm1-base (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"
#include "nc.h"

#define APP_NAME "NULL CHANNEL"
#define APP_SPLASH                       /* the platform's splash: none; the app draws its own */
void app_splash(void);
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define MR_SEGW 240u                     /* the screen mirror: each row seen changed or not as a whole */
#define APP_CANVAS_PX (240u * 120u)      /* the screen is drawn in two bands of 120 rows (gfx.c: 240 x 144 else) */

/* the store: the settings, the panel calibration (the platform's), the set as SAVE kept it (at the data area's top, below
 * the calibration: clear of where other apps on the same unit keep theirs, which start at its bottom) */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_SAVED, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDA000u}

/* the contract: the platform calls these */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* the host simulator's checks and commands */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_HOST_CMD
int app_host_cmd(const char *cmd, const char *a, const char *b, const char *c, const char *d);
#define APP_HOST_REBOOT
void app_host_reboot(void);              /* what a restart forgets (the device's RAM): the panel's and the picture's
                                          * state */
