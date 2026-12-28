/*
 * Retro Plus: a failed card write is reported as failed.
 *
 * Copyright (C) 2026 Joshua Wowk
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
/* ESP-IDF 6.1.x can report a failed card write as done: when a multi-block write fails,
 * sdmmc_write_sectors_dma() overwrites the error with the result of asking the card how many
 * blocks it wrote (ACMD22). Espressif's fix (release/v6.1, commit 32fcc608fa) is in no 6.1.x
 * release, and the function cannot be replaced from outside. So the write commands are watched
 * here: the first error of one, returned by the host driver or left in the command (SD mode), is
 * the result of the write (--wrap=sdmmc_write_sectors). */
#include "sd_protocol_defs.h"
#include "sdmmc_cmd.h"

static esp_err_t (*s_host)(int slot, sdmmc_command_t *cmd);
static __thread esp_err_t s_failed;     /* of the write this task is making */

static esp_err_t watched(int slot, sdmmc_command_t *cmd)
{
    const esp_err_t err = s_host(slot, cmd);
    if (cmd->opcode == MMC_WRITE_BLOCK_SINGLE || cmd->opcode == MMC_WRITE_BLOCK_MULTIPLE) {
        const esp_err_t why = err != ESP_OK ? err : cmd->error;
        if (why != ESP_OK && s_failed == ESP_OK) {
            s_failed = why;
        }
    }
    return err;
}

esp_err_t __real_sdmmc_write_sectors(sdmmc_card_t *card, const void *src, size_t start, size_t count);
esp_err_t __wrap_sdmmc_write_sectors(sdmmc_card_t *card, const void *src, size_t start, size_t count);

esp_err_t __wrap_sdmmc_write_sectors(sdmmc_card_t *card, const void *src, size_t start, size_t count)
{
    if (card->host.do_transaction != watched) {     /* the first write to this card: stays in place */
        s_host = card->host.do_transaction;
        card->host.do_transaction = watched;
    }
    s_failed = ESP_OK;
    const esp_err_t err = __real_sdmmc_write_sectors(card, src, start, count);
    return err != ESP_OK ? err : s_failed;
}
