#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/* ========================
 *  WiFi / AP 配置
 * ======================== */
#define APP_STA_CONNECT_TIMEOUT_MS  30000
#define APP_WIFI_MAX_RETRY          3

#define APP_AP_SSID             "esp_wake"
#define APP_AP_PASSWORD         "12345678"
#define APP_AP_CHANNEL          1
#define APP_AP_MAX_CONNECTION   4

#define APP_LED_GPIO            8
#define APP_LED_TASK_STACK_SIZE 2048
#define APP_LED_TASK_PRIORITY   5

#define APP_BOOT_GPIO           9
#define APP_BOOT_LONG_PRESS_MS  5000

/* ========================
 *  MQTT 配置 (Bemfa)
 * ======================== */
#define APP_MQTT_HOST           "bemfa.com"
#define APP_MQTT_PORT           9501

#endif /* APP_CONFIG_H */
