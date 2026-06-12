#include <string.h>

#include "esp_log.h"

#include "app_config.h"
#include "storage.h"
#include "wifi_manager.h"
#include "web_server.h"
#include "mqtt_bemfa.h"
#include "app_logic.h"
#include "ble_hid.h"
#include "board_hw.h"

static const char *TAG = "MAIN";

void app_main(void)
{
    ESP_LOGI(TAG, "Starting esp_wake...");

    storage_init();
    wifi_manager_init();

    char force_ap[2] = {0};
    char mqtt_client_id[65] = {0};
    char mqtt_sub_topic[64] = {0};
    bool force_ap_mode = storage_get_string("force_ap", force_ap, sizeof(force_ap));
    bool has_mqtt_config = storage_get_string("mqtt_client_id", mqtt_client_id, sizeof(mqtt_client_id)) &&
                           storage_get_string("mqtt_sub_topic", mqtt_sub_topic, sizeof(mqtt_sub_topic)) &&
                           strlen(mqtt_client_id) > 0 &&
                           strlen(mqtt_sub_topic) > 0;

    if (has_mqtt_config) {
        mqtt_bemfa_init(mqtt_client_id, mqtt_sub_topic);
    } else {
        ESP_LOGW(TAG, "No MQTT config, entering AP mode");
    }

    app_logic_init();
    board_hw_init();

    if (force_ap_mode || !has_mqtt_config || !wifi_manager_start_sta()) {
        ESP_LOGW(TAG, "Entering AP config mode");
        wifi_manager_start_ap();
        if (!web_server_start()) {
            ESP_LOGE(TAG, "Failed to start web server");
        }
    }

    ble_hid_init();
}
