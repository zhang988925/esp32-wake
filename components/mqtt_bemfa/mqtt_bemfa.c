#include "mqtt_bemfa.h"

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_event.h"
#include "freertos/timers.h"
#include "mqtt_client.h"

#include "app_config.h"
#include "wifi_manager.h"

#define TAG "bemfa"

#define MQTT_READY_BIT BIT0

ESP_EVENT_DEFINE_BASE(MQTT_BEMFA_EVENT);

static char s_sub_topic[64] = {0};
static char s_client_id[64] = {0};
static esp_mqtt_client_handle_t s_client = NULL;
static EventGroupHandle_t s_mqtt_event_group = NULL;
static volatile bool s_mqtt_started = false;
static TimerHandle_t s_reconnect_timer = NULL;
static volatile int s_reconnect_delay_ms = 3000;

static void post_connected_event(uint8_t connected)
{
    mqtt_bemfa_event_id_t event_id = connected ? MQTT_BEMFA_EVENT_CONNECTED : MQTT_BEMFA_EVENT_DISCONNECTED;
    esp_err_t err = esp_event_post(MQTT_BEMFA_EVENT, event_id, &connected, sizeof(connected), portMAX_DELAY);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to post mqtt status event: %s", esp_err_to_name(err));
    }
}

static void reconnect_timer_callback(TimerHandle_t xTimer)
{
    (void)xTimer;

    if (wifi_manager_get_state() == WIFI_STATE_CONNECTED && s_client && !s_mqtt_started) {
        ESP_LOGI(TAG, "mqtt reconnecting (backoff %d ms)...", s_reconnect_delay_ms);
        esp_err_t err = esp_mqtt_client_start(s_client);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "mqtt reconnect failed: %s", esp_err_to_name(err));
            s_reconnect_delay_ms *= 2;
            if (s_reconnect_delay_ms > 30000) {
                s_reconnect_delay_ms = 30000;
            }
            xTimerChangePeriod(s_reconnect_timer, pdMS_TO_TICKS(s_reconnect_delay_ms), 0);
            xTimerStart(s_reconnect_timer, 0);
        } else {
            s_mqtt_started = true;
            s_reconnect_delay_ms = 3000;
        }
    }
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "mqtt connected");
        s_reconnect_delay_ms = 3000;
        if (strlen(s_sub_topic) > 0) {
            esp_mqtt_client_subscribe(s_client, s_sub_topic, 1);
            ESP_LOGI(TAG, "subscribing: %s", s_sub_topic);
        }
        post_connected_event(1);
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "mqtt disconnected");
        s_mqtt_started = false;
        xEventGroupClearBits(s_mqtt_event_group, MQTT_READY_BIT);
        post_connected_event(0);

        if (!s_reconnect_timer) {
            s_reconnect_timer = xTimerCreate("mqtt_reconnect", pdMS_TO_TICKS(s_reconnect_delay_ms),
                                             pdFALSE, NULL, reconnect_timer_callback);
        }
        if (s_reconnect_timer) {
            xTimerStart(s_reconnect_timer, 0);
        }
        break;

    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(TAG, "subscribed ok, topic=%s", s_sub_topic);
        xEventGroupSetBits(s_mqtt_event_group, MQTT_READY_BIT);
        break;

    case MQTT_EVENT_DATA: {
        ESP_LOGI(TAG, "topic=%.*s, data=%.*s",
                 event->topic_len, event->topic,
                 event->data_len, event->data);
        mqtt_bemfa_event_data_t evt_data = {0};

        int topic_copy_len = event->topic_len;
        if (topic_copy_len >= (int)sizeof(evt_data.topic)) {
            topic_copy_len = (int)sizeof(evt_data.topic) - 1;
        }
        if (topic_copy_len > 0) {
            memcpy(evt_data.topic, event->topic, topic_copy_len);
            evt_data.topic[topic_copy_len] = '\0';
        }

        int data_copy_len = event->data_len;
        if (data_copy_len >= (int)sizeof(evt_data.data)) {
            data_copy_len = (int)sizeof(evt_data.data) - 1;
        }
        if (data_copy_len > 0) {
            memcpy(evt_data.data, event->data, data_copy_len);
            evt_data.data[data_copy_len] = '\0';
        }
        evt_data.data_len = data_copy_len;

        esp_err_t err = esp_event_post(MQTT_BEMFA_EVENT, MQTT_BEMFA_EVENT_DATA,
                                       &evt_data, sizeof(evt_data), portMAX_DELAY);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to post mqtt data event: %s", esp_err_to_name(err));
        }
        break;
    }

    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "mqtt error, last_error=%d", event->error_handle->error_type);
        break;

    default:
        break;
    }
}

static void start_mqtt(void)
{
    if (s_client) {
        esp_err_t err = esp_mqtt_client_start(s_client);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "mqtt client start failed: %s", esp_err_to_name(err));
        } else {
            s_mqtt_started = true;
            ESP_LOGI(TAG, "mqtt client starting...");
        }
    }
}

static void stop_mqtt(void)
{
    if (s_client) {
        s_mqtt_started = false;
        xEventGroupClearBits(s_mqtt_event_group, MQTT_READY_BIT);
        post_connected_event(0);
        esp_err_t err = esp_mqtt_client_stop(s_client);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "mqtt client stop failed: %s", esp_err_to_name(err));
        } else {
            ESP_LOGI(TAG, "mqtt client stopped");
        }
    }
}

static void wifi_manager_event_handler(void *arg, esp_event_base_t event_base,
                                        int32_t event_id, void *event_data)
{
    (void)arg;
    (void)event_base;

    if (event_id == WIFI_MANAGER_EVENT_STATE_CHANGED) {
        wifi_state_t *state = (wifi_state_t *)event_data;
        if (*state == WIFI_STATE_CONNECTED) {
            ESP_LOGI(TAG, "wifi connected, starting mqtt");
            start_mqtt();
        } else {
            if (s_mqtt_started) {
                ESP_LOGW(TAG, "wifi state changed to %d, stopping mqtt", (int)*state);
                stop_mqtt();
            }
        }
    }
}

void mqtt_bemfa_init(const char *client_id, const char *topic)
{
    if (topic) {
        strncpy(s_sub_topic, topic, sizeof(s_sub_topic) - 1);
    }
    if (client_id) {
        strncpy(s_client_id, client_id, sizeof(s_client_id) - 1);
    }

    s_mqtt_event_group = xEventGroupCreate();

    esp_mqtt_client_config_t mqtt_cfg = {
        .broker.address.hostname = APP_MQTT_HOST,
        .broker.address.transport = MQTT_TRANSPORT_OVER_TCP,
        .broker.address.port = APP_MQTT_PORT,
        .credentials.client_id = s_client_id,
    };

    s_client = esp_mqtt_client_init(&mqtt_cfg);
    esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_MANAGER_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &wifi_manager_event_handler,
                                                        NULL,
                                                        NULL));

    if (wifi_manager_get_state() == WIFI_STATE_CONNECTED) {
        ESP_LOGI(TAG, "wifi already connected, start mqtt now");
        start_mqtt();
    }

    ESP_LOGI(TAG, "mqtt init, client_id=%s", s_client_id);
}

static bool is_mqtt_connected(void)
{
    if (!s_mqtt_event_group || !s_client) {
        return false;
    }
    EventBits_t bits = xEventGroupGetBits(s_mqtt_event_group);
    return (bits & MQTT_READY_BIT) != 0;
}

bool mqtt_bemfa_publish(const char *topic, const char *data, int len, int qos)
{
    if (!s_client || !is_mqtt_connected()) {
        return false;
    }
    int msg_id = esp_mqtt_client_publish(s_client, topic, data, len, qos, 0);
    return msg_id >= 0;
}

bool mqtt_bemfa_publish_up(const char *data, int len, int qos)
{
    char pub_topic[68];

    if (strlen(s_sub_topic) == 0 || strlen(s_sub_topic) + 3 >= sizeof(pub_topic)) {
        ESP_LOGE(TAG, "invalid sub topic for up publish");
        return false;
    }

    snprintf(pub_topic, sizeof(pub_topic), "%s/up", s_sub_topic);
    return mqtt_bemfa_publish(pub_topic, data, len, qos);
}
