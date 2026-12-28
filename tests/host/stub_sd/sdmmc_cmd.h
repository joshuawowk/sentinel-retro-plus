/* Stand-ins for ESP-IDF's types, as far as the wrapper uses them. */
#pragma once
#include <stddef.h>
#include <stdint.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_TIMEOUT 0x107
#define ESP_ERR_INVALID_CRC 0x109
typedef struct {
    uint32_t opcode;
    esp_err_t error;
} sdmmc_command_t;
typedef struct {
    struct {
        esp_err_t (*do_transaction)(int slot, sdmmc_command_t *cmd);
    } host;
} sdmmc_card_t;
