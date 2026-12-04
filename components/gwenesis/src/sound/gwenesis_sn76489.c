/*
 * Retro Plus: the PSG interface gwenesis expects, in front of Retro Plus's own SN76489
 * (components/plus_psg).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "gwenesis_sn76489.h"

#include <stdlib.h>

#include "sn76489.h"
#include "gwenesis_savestate.h"

int16_t gwenesis_sn76489_buffer[GWENESIS_SN76489_BUFFER_LENGTH];
int sn76489_index;
int sn76489_clock;

static int divisor = 1;     /* master clocks per sample */
static int16_t discard[GWENESIS_SN76489_BUFFER_LENGTH];   /* the right side: the Genesis PSG is mono */

static int deferred;
static gwenesis_sn76489_frame_t *rec[2];
static int rec_cur, rec_cap;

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
    if (!deferred) {
        int16_t *out[2] = {gwenesis_sn76489_buffer + sn76489_index, discard};
        sn76489_update(out, n);
    }
    sn76489_index += n;
    sn76489_clock = sn76489_index * divisor;
}

void gwenesis_SN76489_Write(int data, int target)
{
    gwenesis_SN76489_run(target);
    if (deferred) {
        gwenesis_sn76489_frame_t *f = rec[rec_cur];
        if (f->n < rec_cap) {
            f->w[f->n].sample = (uint16_t)sn76489_index;
            f->w[f->n].data = (uint8_t)data;
            f->n++;
        } else {
            f->lost++;
        }
    } else {
        sn76489_write(data);
    }
}

int gwenesis_SN76489_SetDeferred(int writes_per_frame)
{
    free(rec[0]);
    free(rec[1]);
    rec[0] = rec[1] = NULL;
    deferred = 0;
    rec_cap = 0;
    if (writes_per_frame <= 0)
        return 1;
    size_t size = sizeof(gwenesis_sn76489_frame_t) + (size_t)writes_per_frame * sizeof(rec[0]->w[0]);
    rec[0] = calloc(1, size);
    rec[1] = calloc(1, size);
    if (!rec[0] || !rec[1]) {
        free(rec[0]);
        free(rec[1]);
        rec[0] = rec[1] = NULL;
        return 0;
    }
    rec_cap = writes_per_frame;
    rec_cur = 0;
    deferred = 1;
    return 1;
}

void gwenesis_SN76489_BeginFrame(void)
{
    if (deferred) {
        rec[rec_cur]->n = 0;
        rec[rec_cur]->lost = 0;
        rec[rec_cur]->samples = 0;
    }
}

const gwenesis_sn76489_frame_t *gwenesis_SN76489_EndFrame(void)
{
    if (!deferred)
        return NULL;
    gwenesis_sn76489_frame_t *f = rec[rec_cur];
    f->samples = sn76489_index;
    rec_cur ^= 1;
    return f;
}

void gwenesis_SN76489_Synth(const gwenesis_sn76489_frame_t *f, int16_t *out)
{
    int pos = 0;
    for (int i = 0; i <= f->n; i++) {
        int at = i < f->n ? f->w[i].sample : f->samples;
        if (at > pos) {
            int16_t *o[2] = {out + pos, discard};
            sn76489_update(o, at - pos);
            pos = at;
        }
        if (i < f->n)
            sn76489_write(f->w[i].data);
    }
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
