#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdbool.h>
#include "esp_event.h"

#ifdef __cplusplus
extern "C" {
#endif

ESP_EVENT_DECLARE_BASE(WIFI_MANAGER_EVENT);

typedef enum {
    WIFI_MANAGER_EVENT_STATE_CHANGED,
} wifi_manager_event_id_t;

typedef enum {
    WIFI_STATE_IDLE,
    WIFI_STATE_CONNECTING,
    WIFI_STATE_CONNECTED,
    WIFI_STATE_AP_STARTED,
} wifi_state_t;

void wifi_manager_init(void);
bool wifi_manager_start_sta(void);
void wifi_manager_start_ap(void);
wifi_state_t wifi_manager_get_state(void);

#ifdef __cplusplus
}
#endif

#endif /* WIFI_MANAGER_H */
