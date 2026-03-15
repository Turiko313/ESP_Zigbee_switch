/*
 * ESP Zigbee On/Off Light – ESP32-H2 Super Mini
 *
 * Bouton BOOT (GPIO9) = toggle local + factory reset (>5s)
 * LED/MOSFET (GPIO8)  = sortie on/off
 * HA voit un bouton on/off qui commande les LEDs
 */

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "driver/gpio.h"
#include "esp_zigbee_core.h"
#include "ha/esp_zigbee_ha_standard.h"
#include "esp_zb_switch.h"

static const char *TAG = "ESP_ZB_LIGHT";
static SemaphoreHandle_t s_button_sem = NULL;

/* ================================================================== */
/*                          LED / MOSFET                              */
/* ================================================================== */

static void led_set(bool on)
{
    gpio_set_level(LED_GPIO, on ? 1 : 0);
    ESP_LOGI(TAG, "LED %s", on ? "ON" : "OFF");
}

static void led_init(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << LED_GPIO),
        .mode         = GPIO_MODE_OUTPUT,
        .pull_up_en   = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));
    led_set(false);
}

/* ================================================================== */
/*                          ZIGBEE CALLBACKS                          */
/* ================================================================== */

static void bdb_start_top_level_commissioning_cb(uint8_t mode_mask)
{
    ESP_ERROR_CHECK(esp_zb_bdb_start_top_level_commissioning(mode_mask));
}

void esp_zb_app_signal_handler(esp_zb_app_signal_t *signal_struct)
{
    uint32_t *p_sg_p       = signal_struct->p_app_signal;
    esp_err_t err_status   = signal_struct->esp_err_status;
    esp_zb_app_signal_type_t sig_type = *p_sg_p;

    switch (sig_type) {
    case ESP_ZB_ZDO_SIGNAL_SKIP_STARTUP:
        ESP_LOGI(TAG, "Stack Zigbee initialise");
        esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_INITIALIZATION);
        break;

    case ESP_ZB_BDB_SIGNAL_DEVICE_FIRST_START:
    case ESP_ZB_BDB_SIGNAL_DEVICE_REBOOT:
        if (err_status == ESP_OK) {
            ESP_LOGI(TAG, "Demarrage reseau - network steering");
            esp_zb_bdb_start_top_level_commissioning(ESP_ZB_BDB_MODE_NETWORK_STEERING);
        } else {
            ESP_LOGW(TAG, "Echec init stack Zigbee (%s)", esp_err_to_name(err_status));
        }
        break;

    case ESP_ZB_BDB_SIGNAL_STEERING:
        if (err_status == ESP_OK) {
            esp_zb_ieee_addr_t ext_pan;
            esp_zb_get_extended_pan_id(ext_pan);
            ESP_LOGI(TAG,
                "Rejoint le reseau (Ext PAN: %02x:%02x:%02x:%02x:%02x:%02x:%02x:%02x, "
                "PAN: 0x%04hx, Canal: %d, Addr: 0x%04hx)",
                ext_pan[7], ext_pan[6], ext_pan[5], ext_pan[4],
                ext_pan[3], ext_pan[2], ext_pan[1], ext_pan[0],
                esp_zb_get_pan_id(), esp_zb_get_current_channel(),
                esp_zb_get_short_address());
        } else {
            ESP_LOGI(TAG, "Steering echoue (%s), retry...", esp_err_to_name(err_status));
            esp_zb_scheduler_alarm(
                (esp_zb_callback_t)bdb_start_top_level_commissioning_cb,
                ESP_ZB_BDB_MODE_NETWORK_STEERING, 1000);
        }
        break;

    default:
        ESP_LOGI(TAG, "Signal ZDO: 0x%x, status: %s", sig_type, esp_err_to_name(err_status));
        break;
    }
}

/* -------- action handler (commandes recues de HA) -------- */
static esp_err_t zb_action_handler(esp_zb_core_action_callback_id_t callback_id,
                                   const void *message)
{
    switch (callback_id) {
    case ESP_ZB_CORE_SET_ATTR_VALUE_CB_ID: {
        const esp_zb_zcl_set_attr_value_message_t *msg = message;
        if (msg->info.cluster == ESP_ZB_ZCL_CLUSTER_ID_ON_OFF) {
            bool on_off = *(bool *)msg->attribute.data.value;
            ESP_LOGI(TAG, "HA -> On/Off = %s", on_off ? "ON" : "OFF");
            led_set(on_off);
        }
        break;
    }
    case ESP_ZB_CORE_BASIC_RESET_TO_FACTORY_RESET_CB_ID:
        ESP_LOGW(TAG, "HA -> Factory Reset");
        esp_zb_factory_reset();
        break;
    case ESP_ZB_CORE_CMD_DEFAULT_RESP_CB_ID:
        ESP_LOGD(TAG, "Default response recu");
        break;
    default:
        ESP_LOGD(TAG, "Action callback non geree: 0x%x", callback_id);
        break;
    }
    return ESP_OK;
}

/* ================================================================== */
/*                        BOUTON (GPIO9 BOOT)                         */
/*  appui court  = toggle on/off local + mise a jour HA               */
/*  appui long >5s = factory reset                                    */
/* ================================================================== */

static void toggle_light(void)
{
    esp_zb_lock_acquire(portMAX_DELAY);
    /* Lire l'etat actuel et l'inverser */
    esp_zb_zcl_attr_t *attr = esp_zb_zcl_get_attribute(
        LIGHT_ENDPOINT, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
        ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
        ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID);
    if (attr) {
        bool val = !(*(bool *)attr->data_p);
        esp_zb_zcl_set_attribute_val(
            LIGHT_ENDPOINT, ESP_ZB_ZCL_CLUSTER_ID_ON_OFF,
            ESP_ZB_ZCL_CLUSTER_SERVER_ROLE,
            ESP_ZB_ZCL_ATTR_ON_OFF_ON_OFF_ID, &val, false);
        led_set(val);
    }
    esp_zb_lock_release();
    ESP_LOGI(TAG, "Toggle local");
}

static void request_factory_reset(void)
{
    ESP_LOGW(TAG, "Appui long -> FACTORY RESET");
    esp_zb_lock_acquire(portMAX_DELAY);
    esp_zb_factory_reset();
    esp_zb_lock_release();
}

static void IRAM_ATTR button_isr_handler(void *arg)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;
    xSemaphoreGiveFromISR(s_button_sem, &xHigherPriorityTaskWoken);
    portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
}

static uint32_t wait_for_release(void)
{
    TickType_t start = xTaskGetTickCount();
    while (gpio_get_level(BUTTON_GPIO) == 0) {
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    return (xTaskGetTickCount() - start) * portTICK_PERIOD_MS;
}

static void button_task(void *pvParameters)
{
    for (;;) {
        if (xSemaphoreTake(s_button_sem, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        vTaskDelay(pdMS_TO_TICKS(BUTTON_DEBOUNCE_MS));
        if (gpio_get_level(BUTTON_GPIO) != 0) {
            continue;
        }

        uint32_t press_duration = wait_for_release();

        if (press_duration >= BUTTON_LONG_PRESS_MS) {
            request_factory_reset();
        } else {
            toggle_light();
        }
    }
}

static void button_init(void)
{
    s_button_sem = xSemaphoreCreateBinary();
    assert(s_button_sem);

    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_NEGEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&io_conf));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(BUTTON_GPIO, button_isr_handler, NULL));

    xTaskCreate(button_task, "button_task", 3072, NULL, 5, NULL);
    ESP_LOGI(TAG, "Bouton GPIO%d initialise", BUTTON_GPIO);
}

/* ================================================================== */
/*                         TACHE ZIGBEE                               */
/* ================================================================== */

static void esp_zb_task(void *pvParameters)
{
    esp_zb_cfg_t zb_nwk_cfg = {
        .esp_zb_role = ESP_ZB_DEVICE_TYPE_ED,
        .install_code_policy = INSTALLCODE_POLICY_ENABLE,
        .nwk_cfg.zed_cfg = {
            .ed_timeout = ED_AGING_TIMEOUT,
            .keep_alive = ED_KEEP_ALIVE,
        },
    };
    esp_zb_init(&zb_nwk_cfg);

    /* Creer un endpoint On/Off Light HA (On/Off server) */
    esp_zb_on_off_light_cfg_t light_cfg = ESP_ZB_DEFAULT_ON_OFF_LIGHT_CONFIG();
    esp_zb_ep_list_t *ep_list = esp_zb_on_off_light_ep_create(
        LIGHT_ENDPOINT, &light_cfg);
    esp_zb_device_register(ep_list);

    esp_zb_core_action_handler_register(zb_action_handler);
    esp_zb_set_primary_network_channel_set(ESP_ZB_TRANSCEIVER_ALL_CHANNELS_MASK);

    ESP_ERROR_CHECK(esp_zb_start(false));
    esp_zb_stack_main_loop();
}

/* ================================================================== */
/*                            APP MAIN                                */
/* ================================================================== */

void app_main(void)
{
    esp_zb_platform_config_t config = {
        .radio_config = {
            .radio_mode = ZB_RADIO_MODE_NATIVE,
        },
        .host_config = {
            .host_connection_mode = ZB_HOST_CONNECTION_MODE_NONE,
        },
    };

    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_zb_platform_config(&config));

    led_init();
    button_init();

    xTaskCreate(esp_zb_task, "esp_zb_task", 4096, NULL, 5, NULL);
}
