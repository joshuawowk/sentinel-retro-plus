/*
 * Retro Plus: sound out of the Tab5's speaker or headphone jack.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The ES8388 codec sits on the system I2C bus and takes I2S from the P4 (MCLK GPIO30, BCLK 27,
 * WS 29, data 26); its speaker amplifier is switched by an I/O expander (board_set_speaker_amp).
 * Espressif's esp_codec_dev (Apache-2.0) sets the codec up.
 */
#include "audio.h"

#include "board.h"
#include "driver/i2s_std.h"
#include "esp_codec_dev.h"
#include "esp_codec_dev_defaults.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static const char *TAG = "audio";

#define ES8388_ADDR ES8388_CODEC_DEFAULT_ADDR
#define DMA_FRAMES  512         /* per descriptor */
#define DMA_DESCS   4           /* 2048 frames: 64 ms at 32 kHz */

static i2s_chan_handle_t s_tx;
static esp_codec_dev_handle_t s_dev;
static int s_volume = 70;
static uint32_t s_write_us;

esp_err_t audio_init(int sample_rate)
{
    i2c_master_bus_handle_t bus = board_i2c();
    if (!bus) {
        return ESP_ERR_INVALID_STATE;
    }
    i2s_chan_config_t chan = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan.auto_clear = true;     /* an underrun plays silence, not the old buffer again */
    chan.dma_desc_num = DMA_DESCS;
    chan.dma_frame_num = DMA_FRAMES;
    esp_err_t err = i2s_new_channel(&chan, &s_tx, NULL);
    if (err != ESP_OK) {
        return err;
    }
    i2s_std_config_t std = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {.mclk = 30, .bclk = 27, .ws = 29, .dout = 26, .din = I2S_GPIO_UNUSED},
    };
    std.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;
    err = i2s_channel_init_std_mode(s_tx, &std);
    if (err == ESP_OK) {
        err = i2s_channel_enable(s_tx);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2S: %s", esp_err_to_name(err));
        i2s_del_channel(s_tx);
        s_tx = NULL;
        return err;
    }

    audio_codec_i2c_cfg_t i2c_cfg = {.port = 0, .addr = ES8388_ADDR, .bus_handle = bus};
    audio_codec_i2s_cfg_t i2s_cfg = {.port = I2S_NUM_0, .tx_handle = s_tx};
    const audio_codec_ctrl_if_t *ctrl = audio_codec_new_i2c_ctrl(&i2c_cfg);
    const audio_codec_data_if_t *data = audio_codec_new_i2s_data(&i2s_cfg);
    const audio_codec_gpio_if_t *gpio = audio_codec_new_gpio();
    es8388_codec_cfg_t es = {
        .ctrl_if = ctrl,
        .gpio_if = gpio,
        .codec_mode = ESP_CODEC_DEV_WORK_MODE_DAC,
        .master_mode = false,
        .pa_pin = -1,           /* the amplifier is on the I/O expander */
        .hw_gain = {.pa_voltage = 5.0, .codec_dac_voltage = 3.3},
    };
    const audio_codec_if_t *codec = ctrl && data && gpio ? es8388_codec_new(&es) : NULL;
    esp_codec_dev_cfg_t dev = {.dev_type = ESP_CODEC_DEV_TYPE_OUT, .codec_if = codec, .data_if = data};
    s_dev = codec ? esp_codec_dev_new(&dev) : NULL;
    esp_codec_dev_sample_info_t fs = {
        .bits_per_sample = 16, .channel = 2, .channel_mask = 0x03, .sample_rate = (uint32_t)sample_rate};
    if (!s_dev || esp_codec_dev_open(s_dev, &fs) != ESP_CODEC_DEV_OK) {
        ESP_LOGE(TAG, "ES8388 not set up");
        s_dev = NULL;
        return ESP_FAIL;
    }
    esp_codec_dev_set_out_vol(s_dev, s_volume);
    board_set_speaker_amp(true);
    ESP_LOGI(TAG, "%d Hz stereo", sample_rate);
    return ESP_OK;
}

bool audio_ready(void)
{
    return s_dev != NULL;
}

void audio_write(const int16_t *stereo, int frames)
{
    if (!s_tx || frames <= 0) {
        return;
    }
    int64_t t0 = esp_timer_get_time();
    size_t done = 0;
    i2s_channel_write(s_tx, stereo, (size_t)frames * 4, &done, pdMS_TO_TICKS(200));
    s_write_us = (uint32_t)(esp_timer_get_time() - t0);
}

void audio_silence(void)
{
    static const int16_t zero[2 * 256];
    if (!s_tx) {
        return;
    }
    for (int i = 0; i < DMA_DESCS * DMA_FRAMES / 256; i++) {
        size_t done = 0;
        i2s_channel_write(s_tx, zero, sizeof(zero), &done, pdMS_TO_TICKS(100));
    }
}

void audio_set_volume(int percent)
{
    s_volume = percent < 0 ? 0 : percent > 100 ? 100 : percent;
    if (s_dev) {
        esp_codec_dev_set_out_vol(s_dev, s_volume);
    }
}

int audio_volume(void)
{
    return s_volume;
}

uint32_t audio_write_us(void)
{
    return s_write_us;
}
