#include "board_hw.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "esp_event.h"
#include "driver/gpio.h"

#include "app_config.h"
#include "storage.h"
#include "wifi_manager.h"
#include "mqtt_bemfa.h"
#include "web_server.h"
#include "esp_system.h"

#define TAG "board_hw"

typedef enum {
    LED_MODE_OFF,
    LED_MODE_ON,
    LED_MODE_FAST_BLINK,
    LED_MODE_SLOW_BLINK,
} led_mode_t;

static SemaphoreHandle_t s_led_mutex = NULL;
static led_mode_t s_led_mode = LED_MODE_OFF;
static wifi_state_t s_wifi_state = WIFI_STATE_IDLE;
static bool s_mqtt_connected = false;

static void set_led_mode(led_mode_t mode)
{
    xSemaphoreTake(s_led_mutex, portMAX_DELAY);
    s_led_mode = mode;
    xSemaphoreGive(s_led_mutex);
}

static void update_led_mode(void)
{
    led_mode_t mode;
    if (s_wifi_state == WIFI_STATE_CONNECTING) {
        mode = LED_MODE_FAST_BLINK;
    } else if (s_wifi_state == WIFI_STATE_CONNECTED && s_mqtt_connected) {
        mode = LED_MODE_ON;
    } else if (s_wifi_state == WIFI_STATE_AP_STARTED) {
        mode = LED_MODE_SLOW_BLINK;
    } else {
        mode = LED_MODE_OFF;
    }
    set_led_mode(mode);
}

static void led_task(void *pvParameters)
{
    (void)pvParameters;

    gpio_reset_pin(APP_LED_GPIO);
    gpio_set_direction(APP_LED_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_level(APP_LED_GPIO, 1); /* 默认熄灭，低电平点亮 */

    while (1) {
        led_mode_t mode;
        xSemaphoreTake(s_led_mutex, portMAX_DELAY);
        mode = s_led_mode;
        xSemaphoreGive(s_led_mutex);

        switch (mode) {
        case LED_MODE_ON:
            gpio_set_level(APP_LED_GPIO, 0);
            vTaskDelay(pdMS_TO_TICKS(500));
            break;

        case LED_MODE_OFF:
            gpio_set_level(APP_LED_GPIO, 1);
            vTaskDelay(pdMS_TO_TICKS(500));
            break;

        case LED_MODE_FAST_BLINK:
            gpio_set_level(APP_LED_GPIO, 0);
            vTaskDelay(pdMS_TO_TICKS(100));
            gpio_set_level(APP_LED_GPIO, 1);
            vTaskDelay(pdMS_TO_TICKS(100));
            break;

        case LED_MODE_SLOW_BLINK:
            gpio_set_level(APP_LED_GPIO, 0);
            vTaskDelay(pdMS_TO_TICKS(500));
            gpio_set_level(APP_LED_GPIO, 1);
            vTaskDelay(pdMS_TO_TICKS(500));
            break;

        default:
            vTaskDelay(pdMS_TO_TICKS(100));
            break;
        }
    }
}

static void boot_button_task(void *pvParameters)
{
    (void)pvParameters;

    gpio_config_t io_conf = {
        .intr_type = GPIO_INTR_DISABLE,
        .mode = GPIO_MODE_INPUT,
        .pin_bit_mask = 1ULL << APP_BOOT_GPIO,
        .pull_down_en = 0,
        .pull_up_en = 1,
    };
    gpio_config(&io_conf);
    ESP_LOGI(TAG, "BOOT GPIO %d configured, level=%d", APP_BOOT_GPIO, gpio_get_level(APP_BOOT_GPIO));

    uint32_t press_start = 0;
    bool pressing = false;

    while (1) {
        int level = gpio_get_level(APP_BOOT_GPIO);
        if (level == 0 && !pressing) {
            ESP_LOGI(TAG, "BOOT pressed");
            press_start = xTaskGetTickCount();
            pressing = true;
        } else if (level == 1 && pressing) {
            ESP_LOGI(TAG, "BOOT released");
            pressing = false;
        }

        if (pressing) {
            uint32_t duration = xTaskGetTickCount() - press_start;
            if (duration >= pdMS_TO_TICKS(APP_BOOT_LONG_PRESS_MS)) {
                ESP_LOGI(TAG, "BOOT long press %lu ms, enter AP config mode", duration);
                pressing = false;
                storage_set_string("force_ap", "1");
                esp_restart();
            }
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }
}

static void wifi_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t id, void *event_data)
{
    (void)handler_args;
    (void)base;

    if (id == WIFI_MANAGER_EVENT_STATE_CHANGED) {
        wifi_state_t *state = (wifi_state_t *)event_data;
        s_wifi_state = *state;
        update_led_mode();
    }
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t id, void *event_data)
{
    (void)handler_args;
    (void)base;

    if (id == MQTT_BEMFA_EVENT_CONNECTED) {
        uint8_t *connected = (uint8_t *)event_data;
        s_mqtt_connected = (*connected != 0);
        update_led_mode();
    } else if (id == MQTT_BEMFA_EVENT_DISCONNECTED) {
        uint8_t *connected = (uint8_t *)event_data;
        s_mqtt_connected = (*connected != 0);
        update_led_mode();
    }
}

void board_hw_init(void)
{
    s_led_mutex = xSemaphoreCreateMutex();
    if (s_led_mutex == NULL) {
        ESP_LOGE(TAG, "Failed to create LED mutex");
        return;
    }

    xTaskCreate(led_task, "led_task",
                APP_LED_TASK_STACK_SIZE, NULL,
                APP_LED_TASK_PRIORITY, NULL);

    xTaskCreate(boot_button_task, "boot_btn",
                2048, NULL, 5, NULL);
    ESP_LOGI(TAG, "boot_btn task created");

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_MANAGER_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &wifi_event_handler,
                                                        NULL,
                                                        NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(MQTT_BEMFA_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &mqtt_event_handler,
                                                        NULL,
                                                        NULL));

    ESP_LOGI(TAG, "board_hw initialized");
}
