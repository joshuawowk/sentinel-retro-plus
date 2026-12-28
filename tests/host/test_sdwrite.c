/* SPDX-License-Identifier: GPL-2.0-or-later */
/* The wrapper against a driver with ESP-IDF 6.1's fault: it returns ESP_OK after a failed write. */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "sd_protocol_defs.h"
#include "sdmmc_cmd.h"

esp_err_t __wrap_sdmmc_write_sectors(sdmmc_card_t *card, const void *src, size_t start, size_t count);

static esp_err_t s_ret, s_in_cmd;

static esp_err_t host(int slot, sdmmc_command_t *cmd)
{
    (void)slot;
    cmd->error = cmd->opcode == 13 ? ESP_OK : s_in_cmd;
    return cmd->opcode == 13 ? ESP_OK : s_ret;
}

esp_err_t __real_sdmmc_write_sectors(sdmmc_card_t *card, const void *src, size_t start, size_t count)
{
    (void)src;
    (void)start;
    sdmmc_command_t write = {.opcode = count == 1 ? MMC_WRITE_BLOCK_SINGLE : MMC_WRITE_BLOCK_MULTIPLE};
    sdmmc_command_t status = {.opcode = 13};
    card->host.do_transaction(0, &write);
    card->host.do_transaction(0, &status);  /* succeeds, as CMD13 and ACMD22 can */
    return ESP_OK;                          /* the fault */
}

int main(void)
{
    sdmmc_card_t card = {.host = {.do_transaction = host}};
    char data[1024] = {0};
    for (size_t count = 1; count <= 2; count++) {
        s_ret = s_in_cmd = ESP_OK;
        assert(__wrap_sdmmc_write_sectors(&card, data, 0, count) == ESP_OK);
        s_ret = ESP_ERR_TIMEOUT;            /* as the SPI host reports it */
        assert(__wrap_sdmmc_write_sectors(&card, data, 0, count) == ESP_ERR_TIMEOUT);
        s_ret = ESP_OK;
        s_in_cmd = ESP_ERR_INVALID_CRC;     /* as SD mode does */
        assert(__wrap_sdmmc_write_sectors(&card, data, 0, count) == ESP_ERR_INVALID_CRC);
        s_in_cmd = ESP_OK;                  /* a later write is not marked by the failed one */
        assert(__wrap_sdmmc_write_sectors(&card, data, 0, count) == ESP_OK);
    }
    card.host.do_transaction = host;        /* the card mounted again */
    s_ret = ESP_FAIL;
    assert(__wrap_sdmmc_write_sectors(&card, data, 0, 2) == ESP_FAIL);
    puts("sdwrite: ok");
    return 0;
}
