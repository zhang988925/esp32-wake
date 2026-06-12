#include "app_logic.h"

#include <string.h>
#include "esp_log.h"
#include "esp_event.h"

#include "mqtt_bemfa.h"
#include "ble_hid.h"

#define TAG "app_logic"

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                                int32_t id, void *event_data)
{
    (void)handler_args;
    (void)base;

    if (id == MQTT_BEMFA_EVENT_DATA) {
        mqtt_bemfa_event_data_t *data = (mqtt_bemfa_event_data_t *)event_data;
        if (data->data_len == 2 && strncmp(data->data, "on", 2) == 0) {
            ESP_LOGI(TAG, "received 'on', sending space key");
            ble_hid_send_space();
            mqtt_bemfa_publish_up("off", 3, 1);
            ESP_LOGI(TAG, "published 'off' to up topic");
        }
    }
}

void app_logic_init(void)
{
    ESP_ERROR_CHECK(esp_event_handler_instance_register(MQTT_BEMFA_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &mqtt_event_handler,
                                                        NULL,
                                                        NULL));
    ESP_LOGI(TAG, "app_logic initialized");
}
