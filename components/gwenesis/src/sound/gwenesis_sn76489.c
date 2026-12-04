/*
 * Retro Plus: the PSG interface gwenesis expects, in front of Retro Plus's own SN76489
 * (components/plus_psg).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "gwenesis_sn76489.h"

#include "sn76489.h"
#include "gwenesis_savestate.h"

int16_t gwenesis_sn76489_buffer[GWENESIS_SN76489_BUFFER_LENGTH];
int sn76489_index;
int sn76489_clock;

static int divisor = 1;     /* master clocks per sample */
static int16_t discard[GWENESIS_SN76489_BUFFER_LENGTH];   /* the right side: the Genesis PSG is mono */

void gwenesis_SN76489_Init(int PSGClockValue, int SamplingRate, int freq_divisor)
{
    divisor = freq_divisor > 0 ? freq_divisor : 1;
    sn76489_init((uint32_t)PSGClockValue, SamplingRate, SN76489_SEGA);
    sn76489_index = 0;
    sn76489_clock = 0;
}

void gwenesis_SN76489_Reset(void)
{
    sn76489_reset();
    sn76489_index = 0;
    sn76489_clock = 0;
}

void gwenesis_SN76489_run(int target)
{
    if (sn76489_clock >= target)
        return;
    int n = (target - sn76489_clock) / divisor;
    if (n > GWENESIS_SN76489_BUFFER_LENGTH - sn76489_index)
        n = GWENESIS_SN76489_BUFFER_LENGTH - sn76489_index;
    if (n <= 0)
        return;
    int16_t *out[2] = {gwenesis_sn76489_buffer + sn76489_index, discard};
    sn76489_update(out, n);
    sn76489_index += n;
    sn76489_clock = sn76489_index * divisor;
}

void gwenesis_SN76489_Write(int data, int target)
{
    gwenesis_SN76489_run(target);
    sn76489_write(data);
}

void gwenesis_sn76489_save_state(void)
{
    SaveState *state = saveGwenesisStateOpenForWrite("sn76489");
    saveGwenesisStateSetBuffer(state, "psg", sn76489_context(), sizeof(sn76489_context_t));
}

void gwenesis_sn76489_load_state(void)
{
    SaveState *state = saveGwenesisStateOpenForRead("sn76489");
    saveGwenesisStateGetBuffer(state, "psg", sn76489_context(), sizeof(sn76489_context_t));
}
