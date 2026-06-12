#include "web_server.h"

#include <string.h>

#include "esp_log.h"
#include "esp_http_server.h"
#include "esp_system.h"

#include "app_config.h"
#include "storage.h"

#define TAG "WEB_SRV"

static httpd_handle_t s_server = NULL;

static esp_err_t send_escaped_attr(httpd_req_t *req, const char *src)
{
    while (*src) {
        const char *entity = NULL;
        switch (*src) {
        case '&':
            entity = "&amp;";
            break;
        case '<':
            entity = "&lt;";
            break;
        case '>':
            entity = "&gt;";
            break;
        case '"':
            entity = "&quot;";
            break;
        case '\'':
            entity = "&#39;";
            break;
        default:
            break;
        }

        if (entity) {
            esp_err_t err = httpd_resp_sendstr_chunk(req, entity);
            if (err != ESP_OK) {
                return err;
            }
        } else {
            char ch[2] = {*src, '\0'};
            esp_err_t err = httpd_resp_sendstr_chunk(req, ch);
            if (err != ESP_OK) {
                return err;
            }
        }
        src++;
    }
    return ESP_OK;
}

static esp_err_t send_input(httpd_req_t *req, const char *prefix, const char *value, const char *suffix)
{
    esp_err_t err = httpd_resp_sendstr_chunk(req, prefix);
    if (err != ESP_OK) {
        return err;
    }
    err = send_escaped_attr(req, value);
    if (err != ESP_OK) {
        return err;
    }
    return httpd_resp_sendstr_chunk(req, suffix);
}

static esp_err_t root_get_handler(httpd_req_t *req)
{
    char ssid[33] = {0};
    char password[65] = {0};
    char mqtt_client_id[65] = {0};
    char mqtt_sub_topic[64] = {0};

    storage_get_string("wifi_ssid", ssid, sizeof(ssid));
    storage_get_string("wifi_pass", password, sizeof(password));
    storage_get_string("mqtt_client_id", mqtt_client_id, sizeof(mqtt_client_id));
    storage_get_string("mqtt_sub_topic", mqtt_sub_topic, sizeof(mqtt_sub_topic));

    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_sendstr_chunk(req,
        "<!DOCTYPE html><html><head>"
        "<meta charset=\"UTF-8\">"
        "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">"
        "<title>Device Config</title>"
        "<style>"
        "*{box-sizing:border-box}"
        "body{font-family:Arial,sans-serif;background:#f5f5f5;display:flex;justify-content:center;align-items:flex-start;padding:20px;margin:0;min-height:100vh}"
        ".box{background:#fff;padding:24px;border-radius:12px;box-shadow:0 2px 12px rgba(0,0,0,0.08);width:100%;max-width:400px}"
        "h2{margin-top:0;text-align:center;color:#333;font-size:22px}"
        ".group{margin-bottom:16px}"
        "label{display:block;margin-bottom:6px;color:#555;font-size:14px;font-weight:600}"
        "input{width:100%;padding:12px;border:1px solid #ddd;border-radius:8px;font-size:15px}"
        "input:focus{outline:none;border-color:#007bff}"
        "button{width:100%;padding:12px;background:#007bff;color:#fff;border:none;border-radius:8px;cursor:pointer;font-size:16px;margin-top:8px}"
        "button:hover{background:#0056b3}"
        ".msg{margin-top:16px;text-align:center;font-size:14px}"
        ".msg.ok{color:#28a745}"
        ".msg.err{color:#dc3545}"
        "</style></head><body><div class=\"box\">"
        "<h2>Device Config</h2>"
        "<form id=\"cfgForm\" method=\"POST\" action=\"/configure\">"
        "<div class=\"group\"><label for=\"ssid\">WiFi SSID</label>");
    send_input(req,
        "<input type=\"text\" id=\"ssid\" name=\"ssid\" placeholder=\"WiFi name\" required maxlength=\"32\" value=\"",
        ssid,
        "\"></div>");
    httpd_resp_sendstr_chunk(req, "<div class=\"group\"><label for=\"password\">WiFi Password</label>");
    send_input(req,
        "<input type=\"text\" id=\"password\" name=\"password\" placeholder=\"password (empty for open)\" maxlength=\"64\" value=\"",
        password,
        "\"></div>");
    httpd_resp_sendstr_chunk(req, "<div class=\"group\"><label for=\"mqtt_client_id\">MQTT Client ID</label>");
    send_input(req,
        "<input type=\"text\" id=\"mqtt_client_id\" name=\"mqtt_client_id\" placeholder=\"Bemfa private key\" required maxlength=\"64\" value=\"",
        mqtt_client_id,
        "\"></div>");
    httpd_resp_sendstr_chunk(req, "<div class=\"group\"><label for=\"mqtt_sub_topic\">MQTT Sub Topic</label>");
    send_input(req,
        "<input type=\"text\" id=\"mqtt_sub_topic\" name=\"mqtt_sub_topic\" placeholder=\"Topic, e.g. espwake006\" required maxlength=\"63\" value=\"",
        mqtt_sub_topic,
        "\"></div>");
    httpd_resp_sendstr_chunk(req,
        "<button type=\"submit\">Save & Reboot</button>"
        "</form><div id=\"msg\" class=\"msg\"></div></div>"
        "<script>"
        "document.getElementById('cfgForm').onsubmit=function(e){"
        "e.preventDefault();"
        "var f=new URLSearchParams(new FormData(this));"
        "fetch('/configure',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:f})"
        ".then(r=>r.text())"
        ".then(t=>{var m=document.getElementById('msg');m.innerText=t;m.className='msg '+(t.indexOf('error')>=0||t.indexOf('fail')>=0||t.indexOf('Error')>=0?'err':'ok');})"
        ".catch(err=>{var m=document.getElementById('msg');m.innerText='submit failed';m.className='msg err';});"
        "};"
        "</script></body></html>");
    httpd_resp_sendstr_chunk(req, NULL);
    return ESP_OK;
}

static int hex_to_int(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static void url_decode(char *dst, const char *src, size_t dst_size)
{
    size_t i = 0;
    while (*src && i < dst_size - 1) {
        if (*src == '+') {
            dst[i++] = ' ';
            src++;
        } else if (*src == '%' && src[1] && src[2]) {
            int hi = hex_to_int(src[1]);
            int lo = hex_to_int(src[2]);
            if (hi >= 0 && lo >= 0) {
                dst[i++] = (char)((hi << 4) | lo);
                src += 3;
            } else {
                dst[i++] = *src++;
            }
        } else {
            dst[i++] = *src++;
        }
    }
    dst[i] = '\0';
}

static void form_value_copy(char *dst, size_t dst_size, const char *value, int value_len)
{
    if (value_len > (int)dst_size - 1) {
        value_len = (int)dst_size - 1;
    }
    if (value_len < 0) {
        value_len = 0;
    }
    strncpy(dst, value, value_len);
    dst[value_len] = '\0';
}

static esp_err_t configure_post_handler(httpd_req_t *req)
{
    char buf[768];
    int ret, remaining = req->content_len;

    if (remaining >= (int)sizeof(buf)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Content too long");
        return ESP_FAIL;
    }

    int total_len = 0;
    while (remaining > 0) {
        ret = httpd_req_recv(req, buf + total_len, remaining);
        if (ret <= 0) {
            if (ret == HTTPD_SOCK_ERR_TIMEOUT) continue;
            return ESP_FAIL;
        }
        total_len += ret;
        remaining -= ret;
    }
    buf[total_len] = '\0';

    ESP_LOGI(TAG, "Received config length=%d", total_len);

    char ssid_raw[128] = {0};
    char pass_raw[256] = {0};
    char mqtt_client_id_raw[256] = {0};
    char mqtt_sub_topic_raw[256] = {0};
    char ssid[33] = {0};
    char password[65] = {0};
    char mqtt_client_id[65] = {0};
    char mqtt_sub_topic[64] = {0};

    char *p = buf;
    while (p && *p) {
        char *eq = strchr(p, '=');
        if (!eq) break;
        char *amp = strchr(eq, '&');
        int vlen = amp ? (amp - eq - 1) : (int)strlen(eq + 1);
        if (vlen < 0) vlen = 0;

        if (strncmp(p, "ssid=", 5) == 0) {
            form_value_copy(ssid_raw, sizeof(ssid_raw), eq + 1, vlen);
        } else if (strncmp(p, "password=", 9) == 0) {
            form_value_copy(pass_raw, sizeof(pass_raw), eq + 1, vlen);
        } else if (strncmp(p, "mqtt_client_id=", 15) == 0) {
            form_value_copy(mqtt_client_id_raw, sizeof(mqtt_client_id_raw), eq + 1, vlen);
        } else if (strncmp(p, "mqtt_sub_topic=", 15) == 0) {
            form_value_copy(mqtt_sub_topic_raw, sizeof(mqtt_sub_topic_raw), eq + 1, vlen);
        }

        if (amp) p = amp + 1;
        else break;
    }

    url_decode(ssid, ssid_raw, sizeof(ssid));
    url_decode(password, pass_raw, sizeof(password));
    url_decode(mqtt_client_id, mqtt_client_id_raw, sizeof(mqtt_client_id));
    url_decode(mqtt_sub_topic, mqtt_sub_topic_raw, sizeof(mqtt_sub_topic));

    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    if (strlen(ssid) == 0) {
        httpd_resp_sendstr(req, "Error: SSID cannot be empty");
        return ESP_OK;
    }
    if (strlen(mqtt_client_id) == 0) {
        httpd_resp_sendstr(req, "Error: MQTT Client ID cannot be empty");
        return ESP_OK;
    }
    if (strlen(mqtt_sub_topic) == 0) {
        httpd_resp_sendstr(req, "Error: MQTT Sub Topic cannot be empty");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Saving ssid=%s, mqtt_sub_topic=%s", ssid, mqtt_sub_topic);
    bool ok = storage_set_string("wifi_ssid", ssid);
    ok &= storage_set_string("wifi_pass", password);
    ok &= storage_set_string("mqtt_client_id", mqtt_client_id);
    ok &= storage_set_string("mqtt_sub_topic", mqtt_sub_topic);
    ok &= storage_erase_key("force_ap");

    if (!ok) {
        httpd_resp_sendstr(req, "Error: save failed");
        return ESP_OK;
    }

    httpd_resp_sendstr(req, "Saved, rebooting...");
    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();
    return ESP_OK;
}

bool web_server_start(void)
{
    if (s_server != NULL) {
        return true;
    }

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 8;
    config.server_port = 80;

    if (httpd_start(&s_server, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start http server");
        return false;
    }

    httpd_uri_t root_uri = {
        .uri       = "/",
        .method    = HTTP_GET,
        .handler   = root_get_handler,
        .user_ctx  = NULL
    };
    httpd_register_uri_handler(s_server, &root_uri);

    httpd_uri_t config_uri = {
        .uri       = "/configure",
        .method    = HTTP_POST,
        .handler   = configure_post_handler,
        .user_ctx  = NULL
    };
    httpd_register_uri_handler(s_server, &config_uri);

    ESP_LOGI(TAG, "HTTP server started on port %d", config.server_port);
    return true;
}
