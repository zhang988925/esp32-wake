#ifndef MQTT_BEMFA_H
#define MQTT_BEMFA_H

#include <stdbool.h>
#include "esp_event.h"

#ifdef __cplusplus
extern "C" {
#endif

ESP_EVENT_DECLARE_BASE(MQTT_BEMFA_EVENT);

typedef enum {
    MQTT_BEMFA_EVENT_CONNECTED,
    MQTT_BEMFA_EVENT_DISCONNECTED,
    MQTT_BEMFA_EVENT_DATA,
} mqtt_bemfa_event_id_t;

typedef struct {
    char topic[64];
    char data[64];
    int data_len;
} mqtt_bemfa_event_data_t;

void mqtt_bemfa_init(const char *client_id, const char *topic);
bool mqtt_bemfa_publish(const char *topic, const char *data, int len, int qos);
bool mqtt_bemfa_publish_up(const char *data, int len, int qos);

#ifdef __cplusplus
}
#endif

#endif /* MQTT_BEMFA_H */
