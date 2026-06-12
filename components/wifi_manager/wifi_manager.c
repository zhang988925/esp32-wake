#include "wifi_manager.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_timer.h"

#include "app_config.h"
#include "storage.h"

#define TAG "WIFI_MGR"

static wifi_state_t s_state = WIFI_STATE_IDLE;
static int s_retry_count = 0;
static esp_timer_handle_t s_retry_timer = NULL;

ESP_EVENT_DEFINE_BASE(WIFI_MANAGER_EVENT);

static uint32_t calc_retry_delay_ms(int retry_count)
{
    uint32_t delay_ms = (1U << retry_count) * 500U; /* 1s, 2s, 4s, 8s... */
    if (delay_ms > 30000U) {
        delay_ms = 30000U;
    }
    return delay_ms;
}

static void set_state(wifi_state_t state)
{
    s_state = state;
    esp_err_t err = esp_event_post(WIFI_MANAGER_EVENT, WIFI_MANAGER_EVENT_STATE_CHANGED,
                                   &state, sizeof(state), portMAX_DELAY);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to post wifi state event: %s", esp_err_to_name(err));
    }
}

static void do_connect(void)
{
    wifi_mode_t mode;
    if (esp_wifi_get_mode(&mode) != ESP_OK || mode != WIFI_MODE_STA) {
        ESP_LOGW(TAG, "Not in STA mode, skip reconnect");
        return;
    }

    ESP_LOGI(TAG, "Reconnecting (retry_count=%d)...", s_retry_count);
    esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_wifi_connect failed: %s", esp_err_to_name(err));
    }
}

static void retry_timer_callback(void *arg)
{
    (void)arg;
    do_connect();
}

static void schedule_retry(void)
{
    uint32_t delay_ms = calc_retry_delay_ms(s_retry_count);
    ESP_LOGI(TAG, "Schedule retry %d after %lu ms", s_retry_count, delay_ms);

    if (s_retry_timer == NULL) {
        esp_timer_create_args_t timer_args = {
            .callback = &retry_timer_callback,
            .name = "wifi_retry",
        };
        ESP_ERROR_CHECK(esp_timer_create(&timer_args, &s_retry_timer));
    }

    esp_timer_stop(s_retry_timer);
    ESP_ERROR_CHECK(esp_timer_start_once(s_retry_timer, delay_ms * 1000ULL));
}

static void event_handler(void *arg, esp_event_base_t event_base,
                          int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        s_retry_count++;
        ESP_LOGW(TAG, "STA disconnected, retry count=%d", s_retry_count);
        set_state(WIFI_STATE_CONNECTING);
        schedule_retry();
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "got ip:" IPSTR, IP2STR(&event->ip_info.ip));
        esp_wifi_set_ps(WIFI_PS_NONE);
        s_retry_count = 0;
        set_state(WIFI_STATE_CONNECTED);
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_AP_START) {
        set_state(WIFI_STATE_AP_STARTED);
    }
}

void wifi_manager_init(void)
{
    ESP_LOGI(TAG, "Initializing WiFi manager...");

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT,
                                                        ESP_EVENT_ANY_ID,
                                                        &event_handler,
                                                        NULL,
                                                        NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT,
                                                        IP_EVENT_STA_GOT_IP,
                                                        &event_handler,
                                                        NULL,
                                                        NULL));

    wifi_country_t country = {
        .cc = "CN",
        .schan = 1,
        .nchan = 13,
        .policy = WIFI_COUNTRY_POLICY_AUTO,
    };
    ESP_ERROR_CHECK(esp_wifi_set_country(&country));
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_NULL));
    ESP_ERROR_CHECK(esp_wifi_start());
}

bool wifi_manager_start_sta(void)
{
    char ssid[33] = {0};
    char password[65] = {0};

    if (!storage_get_string("wifi_ssid", ssid, sizeof(ssid)) ||
        !storage_get_string("wifi_pass", password, sizeof(password))) {
        ESP_LOGW(TAG, "No saved WiFi config");
        return false;
    }

    ESP_LOGI(TAG, "Starting STA, ssid=%s", ssid);

    s_retry_count = 0;
    if (s_retry_timer != NULL) {
        esp_timer_stop(s_retry_timer);
    }
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));

    wifi_config_t wifi_config = {0};
    strncpy((char *)wifi_config.sta.ssid, ssid, sizeof(wifi_config.sta.ssid) - 1);
    strncpy((char *)wifi_config.sta.password, password, sizeof(wifi_config.sta.password) - 1);
    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    wifi_config.sta.pmf_cfg.capable = true;
    wifi_config.sta.pmf_cfg.required = false;

    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_connect());
    set_state(WIFI_STATE_CONNECTING);
    return true;
}

void wifi_manager_start_ap(void)
{
    ESP_LOGI(TAG, "Starting AP: %s", APP_AP_SSID);

    if (s_retry_timer != NULL) {
        esp_timer_stop(s_retry_timer);
    }
    s_retry_count = 0;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));

    wifi_config_t wifi_config = {
        .ap = {
            .ssid = APP_AP_SSID,
            .ssid_len = strlen(APP_AP_SSID),
            .channel = APP_AP_CHANNEL,
            .password = APP_AP_PASSWORD,
            .max_connection = APP_AP_MAX_CONNECTION,
            .authmode = WIFI_AUTH_WPA2_PSK,
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    set_state(WIFI_STATE_AP_STARTED);
}

wifi_state_t wifi_manager_get_state(void)
{
    return s_state;
}
