/*
 * Retro Plus: sound out of the Tab5's speaker or headphone jack (ES8388 codec on I2S).
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t audio_init(int sample_rate);
bool audio_ready(void);
/* Queue interleaved stereo frames; blocks while the buffer is full, which paces the game. */
void audio_write(const int16_t *stereo, int frames);
/* Fill the buffer with silence (pause, menu) so that the speaker does not repeat the last sound. */
void audio_silence(void);
void audio_set_volume(int percent);
int audio_volume(void);
uint32_t audio_write_us(void);      /* time the last write waited */
