/*
 * BLE HID Keyboard Component (NimBLE)
 * Device name: "esp_wake"
 */

#include <string.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_gap.h"
#include "host/ble_hs_adv.h"
#include "nimble/ble.h"
#include "host/ble_sm.h"

#include "esp_hidd.h"
#include "esp_hid_common.h"
#include "esp_bt.h"

#include "esp_coexist.h"
#include "ble_hid.h"

static esp_err_t esp_hid_ble_gap_adv_init(uint16_t appearance, const char *device_name);
static esp_err_t esp_hid_ble_gap_adv_start(void);

static const char *TAG = "BLE_HID";

static esp_hidd_dev_t *s_hid_dev;
static volatile bool s_ble_connected;
static QueueHandle_t s_hid_cmd_queue;
static TaskHandle_t s_conn_update_task = NULL;

/* ------------------------------------------------------------------ */
/* HID Keyboard Report Map (8-byte input)                             */
/* ------------------------------------------------------------------ */
static const uint8_t keyboard_report_map[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x06,        // Usage (Keyboard)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x01,        //   Report ID (1)
    0x05, 0x07,        //   Usage Page (Keyboard/Keypad)
    0x19, 0xE0,        //   Usage Minimum (Left Ctrl)
    0x29, 0xE7,        //   Usage Maximum (Right GUI)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x08,        //   Report Count (8)
    0x81, 0x02,        //   Input (Data, Variable, Absolute)
    0x95, 0x01,        //   Report Count (1)
    0x75, 0x08,        //   Report Size (8)
    0x81, 0x03,        //   Input (Constant)
    0x95, 0x06,        //   Report Count (6)
    0x75, 0x08,        //   Report Size (8)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x65,        //   Logical Maximum (101)
    0x05, 0x07,        //   Usage Page (Keyboard/Keypad)
    0x19, 0x00,        //   Usage Minimum (0x00)
    0x29, 0x65,        //   Usage Maximum (0x65)
    0x81, 0x00,        //   Input (Data, Array, Absolute)
    0xC0,              // End Collection
};

static esp_hid_raw_report_map_t ble_report_maps[] = {
    {
        .data = keyboard_report_map,
        .len  = sizeof(keyboard_report_map),
    },
};

static esp_hid_device_config_t ble_hid_config = {
    .vendor_id          = 0x16C0,
    .product_id         = 0x05DF,
    .version            = 0x0100,
    .device_name        = "esp_wake",
    .manufacturer_name  = "Espressif",
    .serial_number      = "1234567890",
    .report_maps        = ble_report_maps,
    .report_maps_len    = 1,
};

#define HID_KEY_SPACE 0x2C

static void ble_hid_task(void *pvParameters)
{
    (void)pvParameters;
    uint8_t cmd;
    while (xQueueReceive(s_hid_cmd_queue, &cmd, portMAX_DELAY) == pdTRUE) {
        if (!s_hid_dev || !s_ble_connected) {
            continue;
        }
        uint8_t report[8] = {0};
        report[2] = HID_KEY_SPACE;
        esp_hidd_dev_input_set(s_hid_dev, 0, 1, report, 8);
        vTaskDelay(pdMS_TO_TICKS(50));
        memset(report, 0, sizeof(report));
        esp_hidd_dev_input_set(s_hid_dev, 0, 1, report, 8);
    }
}

static void ble_delay_update_task(void *pvParameters)
{
    uint16_t conn_handle = (uint16_t)(uintptr_t)pvParameters;

    vTaskDelay(pdMS_TO_TICKS(5000));

    struct ble_gap_upd_params params = {
        .itvl_min = 80,
        .itvl_max = 120,
        .latency = 0,
        .supervision_timeout = 600,
        .min_ce_len = 0,
        .max_ce_len = 0,
    };

    int rc = ble_gap_update_params(conn_handle, &params);
    if (rc == 0) {
        ESP_LOGI(TAG, "delayed conn update requested");
    } else {
        ESP_LOGE(TAG, "delayed conn update failed, rc=%d", rc);
    }

    s_conn_update_task = NULL;
    vTaskDelete(NULL);
}

void ble_hid_send_space(void)
{
    if (!s_hid_dev || !s_ble_connected) {
        ESP_LOGW(TAG, "BLE not ready, skip space key");
        return;
    }
    uint8_t cmd = 1;
    if (xQueueSend(s_hid_cmd_queue, &cmd, 0) != pdPASS) {
        ESP_LOGW(TAG, "HID queue full, skip");
    }
}

static void ble_hidd_event_callback(void *handler_args, esp_event_base_t base,
                                     int32_t id, void *event_data)
{
    esp_hidd_event_t event = (esp_hidd_event_t)id;
    esp_hidd_event_data_t *param = (esp_hidd_event_data_t *)event_data;

    switch (event) {
    case ESP_HIDD_START_EVENT:
        ESP_LOGI(TAG, "HID START");
        esp_hid_ble_gap_adv_start();
        break;

    case ESP_HIDD_CONNECT_EVENT:
        ESP_LOGI(TAG, "HID CONNECT");
        break;

    case ESP_HIDD_DISCONNECT_EVENT:
        ESP_LOGI(TAG, "HID DISCONNECT: %s",
                 esp_hid_disconnect_reason_str(
                     esp_hidd_dev_transport_get(param->disconnect.dev),
                     param->disconnect.reason));
        s_ble_connected = false;
        esp_hid_ble_gap_adv_start();
        break;

    default:
        break;
    }
}

static void ble_hid_device_host_task(void *param)
{
    ESP_LOGI(TAG, "BLE Host Task Started");
    nimble_port_run();
    nimble_port_freertos_deinit();
}

static int nimble_hid_gap_event(struct ble_gap_event *event, void *arg)
{
    struct ble_gap_conn_desc desc;
    int rc;

    switch (event->type) {
    case BLE_GAP_EVENT_CONNECT:
        ESP_LOGI(TAG, "connection %s; status=%d",
                 event->connect.status == 0 ? "established" : "failed",
                 event->connect.status);
        if (event->connect.status == 0) {
            rc = ble_gap_conn_find(event->connect.conn_handle, &desc);
            if (rc == 0) {
                ESP_LOGI(TAG, "conn params: interval=%.2f ms, latency=%d, timeout=%d",
                         desc.conn_itvl * 1.25f, desc.conn_latency, desc.supervision_timeout);
            }
        }
        return 0;

    case BLE_GAP_EVENT_DISCONNECT:
        ESP_LOGI(TAG, "disconnect; reason=%d", event->disconnect.reason);
        if (s_conn_update_task) {
            vTaskDelete(s_conn_update_task);
            s_conn_update_task = NULL;
        }
        return 0;

    case BLE_GAP_EVENT_CONN_UPDATE:
        ESP_LOGI(TAG, "connection updated; status=%d",
                 event->conn_update.status);
        if (event->conn_update.status == 0) {
            rc = ble_gap_conn_find(event->conn_update.conn_handle, &desc);
            if (rc == 0) {
                ESP_LOGI(TAG, "conn params: interval=%.2f ms, latency=%d, timeout=%d",
                         desc.conn_itvl * 1.25f, desc.conn_latency, desc.supervision_timeout);
            }
        }
        return 0;

    case BLE_GAP_EVENT_ADV_COMPLETE:
        ESP_LOGI(TAG, "advertise complete; reason=%d",
                 event->adv_complete.reason);
        return 0;

    case BLE_GAP_EVENT_SUBSCRIBE:
        ESP_LOGI(TAG, "subscribe event; conn_handle=%d attr_handle=%d "
                 "reason=%d prevn=%d curn=%d previ=%d curi=%d",
                 event->subscribe.conn_handle,
                 event->subscribe.attr_handle,
                 event->subscribe.reason,
                 event->subscribe.prev_notify,
                 event->subscribe.cur_notify,
                 event->subscribe.prev_indicate,
                 event->subscribe.cur_indicate);
        return 0;

    case BLE_GAP_EVENT_MTU:
        ESP_LOGI(TAG, "mtu update event; conn_handle=%d cid=%d mtu=%d",
                 event->mtu.conn_handle,
                 event->mtu.channel_id,
                 event->mtu.value);
        return 0;

    case BLE_GAP_EVENT_NOTIFY_TX:
        ESP_LOGI(TAG, "notify_tx event; conn_handle=%d attr_handle=%d "
                 "status=%d is_indication=%d",
                 event->notify_tx.conn_handle,
                 event->notify_tx.attr_handle,
                 event->notify_tx.status,
                 event->notify_tx.indication);
        return 0;

    case BLE_GAP_EVENT_ENC_CHANGE:
        rc = ble_gap_conn_find(event->enc_change.conn_handle, &desc);
        assert(rc == 0);
        s_ble_connected = true;
        esp_hidd_dev_battery_set(s_hid_dev, 100);
        ESP_LOGI(TAG, "encryption established, HID ready");
        ESP_LOGI(TAG, "final conn params: interval=%.2f ms, latency=%d, timeout=%d",
                 desc.conn_itvl * 1.25f, desc.conn_latency, desc.supervision_timeout);

        if (event->enc_change.status == 0 && s_conn_update_task == NULL) {
            ESP_LOGI(TAG, "Encryption established. Delay BLE conn update 5 seconds...");
            BaseType_t task_ok = xTaskCreate(ble_delay_update_task,
                                             "ble_delay_upd",
                                             2048,
                                             (void *)(uintptr_t)event->enc_change.conn_handle,
                                             5,
                                             &s_conn_update_task);
            if (task_ok != pdPASS) {
                s_conn_update_task = NULL;
                ESP_LOGE(TAG, "failed to create delayed conn update task");
            }
        }
        return 0;

    case BLE_GAP_EVENT_REPEAT_PAIRING:
        rc = ble_gap_conn_find(event->repeat_pairing.conn_handle, &desc);
        assert(rc == 0);
        ble_store_util_delete_peer(&desc.peer_id_addr);
        return BLE_GAP_REPEAT_PAIRING_RETRY;

    case BLE_GAP_EVENT_PASSKEY_ACTION: {
        struct ble_sm_io pkey = {0};
        ESP_LOGI(TAG, "PASSKEY_ACTION action=%d",
                 event->passkey.params.action);

        if (event->passkey.params.action == BLE_SM_IOACT_DISP) {
            pkey.action = event->passkey.params.action;
            pkey.passkey = 123456;
            ESP_LOGI(TAG, "Passkey: %06" PRIu32, pkey.passkey);
        } else if (event->passkey.params.action == BLE_SM_IOACT_NUMCMP) {
            pkey.action = event->passkey.params.action;
            pkey.numcmp_accept = 1;
        } else if (event->passkey.params.action == BLE_SM_IOACT_INPUT) {
            pkey.action = event->passkey.params.action;
            pkey.passkey = 123456;
        } else if (event->passkey.params.action == BLE_SM_IOACT_OOB) {
            pkey.action = event->passkey.params.action;
            memset(pkey.oob, 0, sizeof(pkey.oob));
        } else {
            return 0;
        }

        rc = ble_sm_inject_io(event->passkey.conn_handle, &pkey);
        ESP_LOGI(TAG, "ble_sm_inject_io rc=%d", rc);
        return 0;
    }

    default:
        return 0;
    }
}

static struct ble_hs_adv_fields fields;

static esp_err_t esp_hid_ble_gap_adv_init(uint16_t appearance,
                                           const char *device_name)
{
    static ble_uuid16_t hid_uuid = BLE_UUID16_INIT(0x1812);

    memset(&fields, 0, sizeof(fields));

    fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
    fields.appearance = appearance;
    fields.appearance_is_present = 1;
    fields.tx_pwr_lvl_is_present = 1;
    fields.tx_pwr_lvl = BLE_HS_ADV_TX_PWR_LVL_AUTO;
    fields.name = (uint8_t *)device_name;
    fields.name_len = strlen(device_name);
    fields.name_is_complete = 1;
    fields.uuids16 = &hid_uuid;
    fields.num_uuids16 = 1;
    fields.uuids16_is_complete = 1;

    ble_hs_cfg.sm_io_cap = BLE_SM_IO_CAP_DISP_ONLY;
    ble_hs_cfg.sm_bonding = 1;
    ble_hs_cfg.sm_mitm = 1;
    ble_hs_cfg.sm_sc = 1;
    ble_hs_cfg.sm_our_key_dist = BLE_SM_PAIR_KEY_DIST_ID | BLE_SM_PAIR_KEY_DIST_ENC;
    ble_hs_cfg.sm_their_key_dist |= BLE_SM_PAIR_KEY_DIST_ID | BLE_SM_PAIR_KEY_DIST_ENC;

    return ESP_OK;
}

static esp_err_t esp_hid_ble_gap_adv_start(void)
{
    struct ble_gap_adv_params adv_params = {0};
    int rc;

    rc = ble_gap_adv_set_fields(&fields);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv_set_fields failed; rc=%d", rc);
        return rc;
    }

    adv_params.conn_mode = BLE_GAP_CONN_MODE_UND;
    adv_params.disc_mode = BLE_GAP_DISC_MODE_GEN;
    adv_params.itvl_min = BLE_GAP_ADV_ITVL_MS(200);
    adv_params.itvl_max = BLE_GAP_ADV_ITVL_MS(500);

    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, NULL, 180000,
                           &adv_params, nimble_hid_gap_event, NULL);
    if (rc != 0) {
        ESP_LOGE(TAG, "adv_start failed; rc=%d", rc);
        return rc;
    }
    return rc;
}

#define HIDD_BLE_MODE 0x01
#define HID_DEV_MODE  HIDD_BLE_MODE

static esp_err_t init_low_level(uint8_t mode)
{
    esp_err_t ret;
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();

    ret = esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);
    if (ret != ESP_OK && ret != ESP_ERR_NOT_SUPPORTED) {
        return ret;
    }

    ret = esp_bt_controller_init(&bt_cfg);
    if (ret) {
        return ret;
    }

    ret = esp_bt_controller_enable(mode);
    if (ret) {
        return ret;
    }

    esp_coex_preference_set(ESP_COEX_PREFER_WIFI);

    ret = esp_nimble_init();
    if (ret) {
        return ret;
    }

    return ESP_OK;
}

void ble_hid_init(void)
{
    esp_err_t ret;

    ret = init_low_level(HID_DEV_MODE);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "BLE controller init failed: %s", esp_err_to_name(ret));
        return;
    }

    ret = esp_hid_ble_gap_adv_init(ESP_HID_APPEARANCE_KEYBOARD,
                                    ble_hid_config.device_name);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "GAP adv init failed: %s", esp_err_to_name(ret));
        return;
    }

    ret = esp_hidd_dev_init(&ble_hid_config, ESP_HID_TRANSPORT_BLE,
                             ble_hidd_event_callback, &s_hid_dev);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "HID dev init failed: %s", esp_err_to_name(ret));
        return;
    }

    s_hid_cmd_queue = xQueueCreate(4, sizeof(uint8_t));
    if (!s_hid_cmd_queue) {
        ESP_LOGE(TAG, "HID queue create failed");
        return;
    }

    xTaskCreate(ble_hid_task, "ble_hid", 4 * 1024, NULL,
                configMAX_PRIORITIES - 3, NULL);

    /* NimBLE store init */
    extern void ble_store_config_init(void);
    ble_store_config_init();
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;

    ret = esp_nimble_enable(ble_hid_device_host_task);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "esp_nimble_enable failed: %d", ret);
        return;
    }

    ESP_LOGI(TAG, "BLE HID initialized");
}
