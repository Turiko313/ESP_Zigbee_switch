#pragma once

#include "driver/gpio.h"
#include "esp_zigbee_core.h"

/* -------- GPIO bouton BOOT sur ESP32-H2 Super Mini -------- */
#define BUTTON_GPIO             GPIO_NUM_9
#define BUTTON_DEBOUNCE_MS      50
#define BUTTON_LONG_PRESS_MS    3000    /* appui long = factory reset */
#define BUTTON_DOUBLE_PRESS_MS  400     /* delai max entre 2 appuis */

/* -------- Zigbee endpoint -------- */
#define SWITCH_ENDPOINT         1

/* -------- Zigbee End Device config -------- */
#define INSTALLCODE_POLICY_ENABLE   false
#define ED_AGING_TIMEOUT            ESP_ZB_ED_AGING_TIMEOUT_64MIN
#define ED_KEEP_ALIVE               3000    /* ms */
