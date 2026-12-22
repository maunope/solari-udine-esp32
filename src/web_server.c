#include "web_server.h"
#include "nvs_config.h"
#include "clock_engine.h"
#include "motor_driver.h"
#include "wifi_manager.h"
#include "oled_72x40.h"
#include "flash_journal.h"
#include "app_config.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_ota_ops.h"
#include "esp_app_format.h"
#include "esp_partition.h"
#include "cJSON.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "web_ui_html.h"

static const char *TAG = "web_srv";
static volatile int64_t s_last_http_us = 0;
static volatile bool s_ota_in_progress = false;

static void touch_http_activity(void) {
    s_last_http_us = esp_timer_get_time();
}

int64_t web_server_get_last_activity_us(void) {
    return s_last_http_us;
}

bool web_server_is_ota_in_progress(void) {
    return s_ota_in_progress;
}

static void reboot_task(void *arg) {
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

static void schedule_reboot(void) {
    xTaskCreate(reboot_task, "reboot", 2048, NULL, 5, NULL);
}

static esp_err_t send_json(httpd_req_t *req, cJSON *root) {
    char *str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!str) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_sendstr(req, str);
    free(str);
    return err;
}

static cJSON *read_json_body(httpd_req_t *req) {
    int total = req->content_len;
    if (total <= 0 || total > 2048) return NULL;

    char *buf = malloc((size_t)total + 1);
    if (!buf) return NULL;

    int received = 0;
    while (received < total) {
        int r = httpd_req_recv(req, buf + received, total - received);
        if (r <= 0) {
            free(buf);
            return NULL;
        }
        received += r;
    }
    buf[total] = '\0';

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    return root;
}

static esp_err_t handle_index(httpd_req_t *req) {
    touch_http_activity();
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, WEB_UI_HTML, (ssize_t)WEB_UI_HTML_LEN);
}

static esp_err_t handle_captive_redirect(httpd_req_t *req) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    return httpd_resp_send(req, NULL, 0);
}

static const char *run_state_to_str(clock_run_state_t st) {
    switch (st) {
        case CLOCK_STATE_OK:              return "IN_SYNC";
        case CLOCK_STATE_OFFLINE_OK:      return "OFFLINE";
        case CLOCK_STATE_NEEDS_TIME_SET:  return "NEEDS_TIME_SET";
        case CLOCK_STATE_WAITING_NTP:     return "WAITING_NTP";
        case CLOCK_STATE_CATCHING_UP:     return "CATCHING_UP";
        case CLOCK_STATE_AHEAD_WAITING:   return "AHEAD_WAITING";
        case CLOCK_STATE_PAUSED_NEXT_DAY: return "PAUSED_NEXT_DAY";
        case CLOCK_STATE_DISABLED:        return "DISABLED";
        case CLOCK_STATE_BROWNOUT_HALT:   return "BROWNOUT_HALT";
        case CLOCK_STATE_FLASH_ERROR:     return "FLASH_ERROR";
        default:                          return "UNKNOWN";
    }
}

static const char *wifi_state_to_str(wifi_state_t st) {
    switch (st) {
        case WIFI_STATE_AP_SETUP:       return "AP_SETUP";
        case WIFI_STATE_AP_OFFLINE:     return "AP_OFFLINE";
        case WIFI_STATE_STA_CONNECTING: return "CONNECTING";
        case WIFI_STATE_STA_CONNECTED:  return "CONNECTED";
        case WIFI_STATE_STA_FAILED:     return "FAILED";
        default:                        return "UNKNOWN";
    }
}

static esp_err_t handle_api_status(httpd_req_t *req) {
    touch_http_activity();
    clock_status_t cs;
    wifi_status_t ws;
    clock_engine_get_status(&cs);
    wifi_manager_get_status(&ws);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "version", APP_VERSION);
#ifdef MOTOR_DRIVER_DRV8870
    cJSON_AddStringToObject(root, "board_type", "v2-pcba");
#else
    cJSON_AddStringToObject(root, "board_type", "v1-oled");
#endif
    const esp_partition_t *running = esp_ota_get_running_partition();
    cJSON_AddStringToObject(root, "ota_slot", running ? running->label : "unknown");
    cJSON_AddBoolToObject(root, "ota_ready", esp_ota_get_next_update_partition(NULL) != NULL);
    cJSON_AddStringToObject(root, "clock_name", cs.clock_name);
    cJSON_AddNumberToObject(root, "uptime_s", (double)(esp_timer_get_time() / 1000000LL));
    cJSON_AddBoolToObject(root, "oled_healthy", oled_is_healthy());
    cJSON_AddBoolToObject(root, "oled_on", oled_is_powered_on());

    cJSON *wifi = cJSON_AddObjectToObject(root, "wifi");
    cJSON_AddStringToObject(wifi, "state", wifi_state_to_str(ws.state));
    cJSON_AddStringToObject(wifi, "ssid", ws.ssid);
    cJSON_AddStringToObject(wifi, "ip", ws.ip_str);
    cJSON_AddNumberToObject(wifi, "rssi", ws.rssi);
    cJSON_AddNumberToObject(wifi, "tx_power_dbm", (double)ws.tx_power_qdbm / 4.0);

    cJSON *clk = cJSON_AddObjectToObject(root, "clock");
    cJSON_AddStringToObject(clk, "state", run_state_to_str(cs.run_state));
    cJSON_AddBoolToObject(clk, "ntp_synced", cs.ntp_synced);
    cJSON_AddBoolToObject(clk, "offline_mode", cs.offline_mode);
    cJSON_AddBoolToObject(clk, "brownout_halted", cs.brownout_halted);
    cJSON_AddNumberToObject(clk, "consec_pulse_resets", cs.consec_pulse_resets);
    cJSON_AddNumberToObject(clk, "brownout_count", cs.brownout_count);
    cJSON_AddStringToObject(clk, "reset_reason", cs.reset_reason);
    cJSON_AddNumberToObject(clk, "next_pulse_sec", cs.next_pulse_sec);
    cJSON_AddBoolToObject(clk, "clock_valid", cs.clock_valid);
    cJSON_AddBoolToObject(clk, "motor_enabled", cs.motor_enabled);
    cJSON_AddBoolToObject(clk, "is_dst", cs.is_dst);
    cJSON_AddBoolToObject(clk, "paused_next_day", cs.paused_till_next_day);
    cJSON_AddStringToObject(clk, "pulse_mode", cs.pulse_mode == PULSE_MODE_SINGLE ? "single" : "double");
    cJSON_AddNumberToObject(clk, "pulse_pwm_pct", cs.pulse_pwm_pct);
    cJSON_AddBoolToObject(clk, "unison_mode", cs.unison_mode);
    cJSON_AddStringToObject(clk, "next_polarity", cs.next_polarity >= 0 ? "+" : "-");
    cJSON_AddNumberToObject(clk, "now_hour", cs.now_hour);
    cJSON_AddNumberToObject(clk, "now_minute", cs.now_minute);
    cJSON_AddNumberToObject(clk, "now_second", cs.now_second);
    cJSON_AddNumberToObject(clk, "clock_hour", cs.clock_hour);
    cJSON_AddNumberToObject(clk, "clock_minute", cs.clock_minute);
    cJSON_AddNumberToObject(clk, "diff_minutes", cs.diff_minutes);
    cJSON_AddNumberToObject(clk, "total_pulses", cs.total_pulses);

    cJSON *jrn = cJSON_AddObjectToObject(root, "journal");
    cJSON_AddBoolToObject(jrn, "healthy", cs.journal.healthy);
    cJSON_AddNumberToObject(jrn, "writes", cs.journal.seq);
    cJSON_AddNumberToObject(jrn, "sector", cs.journal.current_sector);
    cJSON_AddNumberToObject(jrn, "total_sectors", cs.journal.total_sectors);
    cJSON_AddNumberToObject(jrn, "slot", cs.journal.current_slot);
    cJSON_AddNumberToObject(jrn, "total_slots", cs.journal.total_slots);
    cJSON_AddNumberToObject(jrn, "erases_per_sector", cs.journal.estimated_erases_per_sector);

    return send_json(req, root);
}

static esp_err_t handle_api_config_get(httpd_req_t *req) {
    solari_config_t cfg;
    nvs_config_get(&cfg);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "clock_name", cfg.clock_name);
    cJSON_AddStringToObject(root, "wifi_ssid", cfg.wifi_ssid);
    cJSON_AddBoolToObject(root, "wifi_configured", cfg.wifi_configured);
    cJSON_AddBoolToObject(root, "static_ip_enabled", cfg.static_ip.enabled);
    cJSON_AddStringToObject(root, "static_ip", cfg.static_ip.ip);
    cJSON_AddStringToObject(root, "static_netmask", cfg.static_ip.netmask);
    cJSON_AddStringToObject(root, "static_gateway", cfg.static_ip.gateway);
    cJSON_AddStringToObject(root, "static_dns", cfg.static_ip.dns);
    cJSON_AddStringToObject(root, "pulse_mode", cfg.pulse_mode == PULSE_MODE_SINGLE ? "single" : "double");
    cJSON_AddNumberToObject(root, "pulse_duration_ms", cfg.pulse_duration_ms);
    cJSON_AddNumberToObject(root, "double_pulse_gap_ms", cfg.double_pulse_gap_ms);
    cJSON_AddNumberToObject(root, "min_pulse_interval_ms", cfg.min_pulse_interval_ms);
    cJSON_AddNumberToObject(root, "max_catchup_minutes", cfg.max_catchup_minutes);
    cJSON_AddNumberToObject(root, "pulse_pwm_pct", cfg.pulse_pwm_pct);
    cJSON_AddNumberToObject(root, "pulse_offset_ms", cfg.pulse_offset_ms);
    cJSON_AddBoolToObject(root, "unison_mode", cfg.unison_mode);
    cJSON_AddNumberToObject(root, "wifi_tx_power_qdbm", cfg.wifi_tx_power_qdbm);
    cJSON_AddBoolToObject(root, "motor_enabled", cfg.motor_enabled);
    cJSON_AddBoolToObject(root, "dst_enabled", cfg.dst_enabled);
    cJSON_AddStringToObject(root, "timezone", cfg.timezone);
    cJSON_AddStringToObject(root, "ntp_server", cfg.ntp_server);
    cJSON_AddNumberToObject(root, "oled_brightness", cfg.oled_brightness);
    cJSON_AddNumberToObject(root, "oled_timeout_sec", cfg.oled_timeout_sec);
    cJSON_AddNumberToObject(root, "sleep_timeout_sec", cfg.sleep_timeout_sec);
    cJSON_AddBoolToObject(root, "offline_mode", cfg.offline_mode);
    cJSON_AddBoolToObject(root, "leds_disabled", cfg.leds_disabled);
    return send_json(req, root);
}

static esp_err_t handle_api_config_post(httpd_req_t *req) {
    cJSON *body = read_json_body(req);
    if (!body) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    solari_config_t cfg;
    nvs_config_get(&cfg);
    bool ntp_changed = false;
    bool tz_changed = false;
    bool clear_brownout = false;
    bool leds_changed = false;
    bool tx_changed = false;

    cJSON *it = NULL;
    if ((it = cJSON_GetObjectItem(body, "clock_name")) && cJSON_IsString(it)) {
        strncpy(cfg.clock_name, it->valuestring, sizeof(cfg.clock_name) - 1);
        cfg.clock_name[sizeof(cfg.clock_name) - 1] = '\0';
    }
    if ((it = cJSON_GetObjectItem(body, "pulse_mode")) && cJSON_IsString(it)) {
        cfg.pulse_mode = (strcmp(it->valuestring, "double") == 0) ? PULSE_MODE_DOUBLE : PULSE_MODE_SINGLE;
    }
    if ((it = cJSON_GetObjectItem(body, "pulse_duration_ms")) && cJSON_IsNumber(it)) {
        cfg.pulse_duration_ms = (uint16_t)it->valueint;
    }
    if ((it = cJSON_GetObjectItem(body, "double_pulse_gap_ms")) && cJSON_IsNumber(it)) {
        cfg.double_pulse_gap_ms = (uint16_t)it->valueint;
    }
    if ((it = cJSON_GetObjectItem(body, "min_pulse_interval_ms")) && cJSON_IsNumber(it)) {
        cfg.min_pulse_interval_ms = (uint16_t)it->valueint;
    }
    if ((it = cJSON_GetObjectItem(body, "max_catchup_minutes")) && cJSON_IsNumber(it)) {
        cfg.max_catchup_minutes = (uint16_t)it->valueint;
    }
    if ((it = cJSON_GetObjectItem(body, "pulse_pwm_pct")) && cJSON_IsNumber(it)) {
        int v = it->valueint;
        if (v < 25) v = 25;
        if (v > 100) v = 100;
        cfg.pulse_pwm_pct = (uint8_t)v;
    }
    if ((it = cJSON_GetObjectItem(body, "pulse_offset_ms")) && cJSON_IsNumber(it)) {
        int v = it->valueint;
        if (v < 0) v = 0;
        if (v > 500) v = 500;
        cfg.pulse_offset_ms = (uint16_t)v;
    }
    if ((it = cJSON_GetObjectItem(body, "unison_mode")) && cJSON_IsBool(it)) {
        bool u = cJSON_IsTrue(it);
        if (u != cfg.unison_mode) {
            cfg.unison_mode = u;
            ntp_changed = true;
        }
    }
    if ((it = cJSON_GetObjectItem(body, "wifi_tx_power_qdbm")) && cJSON_IsNumber(it)) {
        int v = it->valueint;
        if (v < 0) v = 0;
        if (v > 80) v = 80;
        cfg.wifi_tx_power_qdbm = (uint8_t)v;
        tx_changed = true;
    }
    if ((it = cJSON_GetObjectItem(body, "motor_enabled")) && cJSON_IsBool(it)) {
        cfg.motor_enabled = cJSON_IsTrue(it);
        if (cfg.motor_enabled) {
            clear_brownout = true;
        }
    }
    if ((it = cJSON_GetObjectItem(body, "dst_enabled")) && cJSON_IsBool(it)) {
        cfg.dst_enabled = cJSON_IsTrue(it);
        tz_changed = true;
    }
    if ((it = cJSON_GetObjectItem(body, "timezone")) && cJSON_IsString(it)) {
        strncpy(cfg.timezone, it->valuestring, sizeof(cfg.timezone) - 1);
        cfg.timezone[sizeof(cfg.timezone) - 1] = '\0';
        tz_changed = true;
    }
    if ((it = cJSON_GetObjectItem(body, "ntp_server")) && cJSON_IsString(it)) {
        if (strcmp(cfg.ntp_server, it->valuestring) != 0) {
            strncpy(cfg.ntp_server, it->valuestring, sizeof(cfg.ntp_server) - 1);
            cfg.ntp_server[sizeof(cfg.ntp_server) - 1] = '\0';
            ntp_changed = true;
        }
    }
    if ((it = cJSON_GetObjectItem(body, "oled_brightness")) && cJSON_IsNumber(it)) {
        cfg.oled_brightness = (uint8_t)it->valueint;
        oled_set_contrast(cfg.oled_brightness);
    }
    if ((it = cJSON_GetObjectItem(body, "oled_timeout_sec")) && cJSON_IsNumber(it)) {
        cfg.oled_timeout_sec = (uint16_t)it->valueint;
    }
    if ((it = cJSON_GetObjectItem(body, "sleep_timeout_sec")) && cJSON_IsNumber(it)) {
        cfg.sleep_timeout_sec = (uint16_t)it->valueint;
    }
    if ((it = cJSON_GetObjectItem(body, "leds_disabled")) && cJSON_IsBool(it)) {
        cfg.leds_disabled = cJSON_IsTrue(it);
        leds_changed = true;
    }
    if ((it = cJSON_GetObjectItem(body, "clear_brownout")) && cJSON_IsTrue(it)) {
        clear_brownout = true;
    }

    cJSON_Delete(body);

    esp_err_t err = nvs_config_set(&cfg);
    if (err == ESP_OK) {
        if (clear_brownout) clock_engine_clear_brownout();
        if (leds_changed) motor_driver_set_leds_disabled(cfg.leds_disabled);
        if (tx_changed) wifi_manager_apply_tx_power();
        if (tz_changed) clock_engine_apply_timezone(cfg.timezone);
        if (ntp_changed && !cfg.offline_mode) clock_engine_start_sntp();
    }

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", err == ESP_OK);
    return send_json(req, resp);
}

static esp_err_t handle_api_clock_pulse(httpd_req_t *req) {
    esp_err_t err = clock_engine_manual_pulse();
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", err == ESP_OK);
    return send_json(req, resp);
}

static esp_err_t handle_api_clock_flip(httpd_req_t *req) {
    esp_err_t err = clock_engine_flip_polarity();
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", err == ESP_OK);
    return send_json(req, resp);
}

static esp_err_t handle_api_clock_set(httpd_req_t *req) {
    cJSON *body = read_json_body(req);
    if (!body) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }
    cJSON *jh = cJSON_GetObjectItem(body, "hour");
    cJSON *jm = cJSON_GetObjectItem(body, "minute");
    esp_err_t err = ESP_ERR_INVALID_ARG;
    if (cJSON_IsNumber(jh) && cJSON_IsNumber(jm)) {
        err = clock_engine_set_physical_time(jh->valueint, jm->valueint);
    }
    cJSON_Delete(body);

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", err == ESP_OK);
    return send_json(req, resp);
}

static esp_err_t handle_api_clock_align(httpd_req_t *req) {
    esp_err_t err = clock_engine_align_to_ntp();
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", err == ESP_OK);
    if (err != ESP_OK) {
        cJSON_AddStringToObject(resp, "error", "NTP not synced yet");
    }
    return send_json(req, resp);
}

static esp_err_t handle_api_wifi_scan(httpd_req_t *req) {
    wifi_scan_item_t items[16];
    int count = wifi_manager_scan(items, 16);

    cJSON *root = cJSON_CreateObject();
    cJSON *arr = cJSON_AddArrayToObject(root, "networks");
    for (int i = 0; i < count; i++) {
        cJSON *obj = cJSON_CreateObject();
        cJSON_AddStringToObject(obj, "ssid", items[i].ssid);
        cJSON_AddNumberToObject(obj, "rssi", items[i].rssi);
        cJSON_AddBoolToObject(obj, "open", items[i].authmode == 0);
        cJSON_AddItemToArray(arr, obj);
    }
    return send_json(req, root);
}

static esp_err_t handle_api_wifi_save(httpd_req_t *req) {
    cJSON *body = read_json_body(req);
    if (!body) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }
    cJSON *joffline = cJSON_GetObjectItem(body, "offline_mode");
    bool want_offline = (joffline && cJSON_IsBool(joffline) && cJSON_IsTrue(joffline));
    if (want_offline) {
        solari_config_t cur;
        nvs_config_get(&cur);
        cur.offline_mode = true;
        esp_err_t err = nvs_config_set(&cur);
        cJSON_Delete(body);

        cJSON *resp = cJSON_CreateObject();
        cJSON_AddBoolToObject(resp, "ok", err == ESP_OK);
        cJSON_AddBoolToObject(resp, "rebooting", err == ESP_OK);
        esp_err_t send_err = send_json(req, resp);
        if (err == ESP_OK) {
            schedule_reboot();
        }
        return send_err;
    }

    cJSON *jssid = cJSON_GetObjectItem(body, "ssid");
    cJSON *jpass = cJSON_GetObjectItem(body, "pass");
    if (!cJSON_IsString(jssid) || jssid->valuestring[0] == '\0') {
        cJSON_Delete(body);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "SSID required");
        return ESP_FAIL;
    }

    solari_config_t cur;
    nvs_config_get(&cur);
    static_ip_config_t net = cur.static_ip;
    bool ip_overflow = false;
    const struct { const char *key; char *dst; size_t sz; } ip_fields[] = {
        { "static_ip",      net.ip,      sizeof(net.ip) },
        { "static_netmask", net.netmask, sizeof(net.netmask) },
        { "static_gateway", net.gateway, sizeof(net.gateway) },
        { "static_dns",     net.dns,     sizeof(net.dns) },
    };
    cJSON *it = cJSON_GetObjectItem(body, "static_ip_enabled");
    if (it && cJSON_IsBool(it)) {
        net.enabled = cJSON_IsTrue(it);
    }
    for (size_t i = 0; i < sizeof(ip_fields) / sizeof(ip_fields[0]); i++) {
        it = cJSON_GetObjectItem(body, ip_fields[i].key);
        if (it && cJSON_IsString(it)) {
            if (strlen(it->valuestring) >= ip_fields[i].sz) {
                ip_overflow = true;
            } else {
                memcpy(ip_fields[i].dst, it->valuestring, strlen(it->valuestring) + 1);
            }
        }
    }

    const char *pass = cJSON_IsString(jpass) ? jpass->valuestring : "";
    esp_err_t err = (net.enabled && ip_overflow)
        ? ESP_ERR_INVALID_ARG
        : nvs_config_set_wifi(jssid->valuestring, pass, &net);
    cJSON_Delete(body);

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", err == ESP_OK);
    cJSON_AddBoolToObject(resp, "rebooting", err == ESP_OK);
    if (err == ESP_ERR_INVALID_ARG) {
        cJSON_AddStringToObject(resp, "error", "Invalid static IPv4, subnet mask, gateway, or DNS");
    }
    esp_err_t send_err = send_json(req, resp);
    if (err == ESP_OK) {
        schedule_reboot();
    }
    return send_err;
}

static esp_err_t send_ota_error(httpd_req_t *req, const char *status, const char *msg) {
    httpd_resp_set_status(req, status);
    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", false);
    cJSON_AddStringToObject(resp, "error", msg);
    return send_json(req, resp);
}

static esp_err_t handle_api_ota(httpd_req_t *req) {
    touch_http_activity();
    if (s_ota_in_progress) {
        return send_ota_error(req, "409 Conflict", "OTA update already in progress");
    }

    const esp_partition_t *update_part = esp_ota_get_next_update_partition(NULL);
    if (!update_part) {
        return send_ota_error(req, "500 Internal Server Error", "No OTA partition available (reflash via USB once)");
    }

    const size_t min_hdr = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t);
    int total = req->content_len;
    if (total <= (int)min_hdr || (uint32_t)total > update_part->size) {
        return send_ota_error(req, "400 Bad Request", "Invalid firmware size");
    }

    uint8_t *buf = malloc(4096);
    if (!buf) {
        return send_ota_error(req, "500 Internal Server Error", "Out of memory");
    }

    s_ota_in_progress = true;
    wifi_manager_set_high_perf(true);
    esp_ota_handle_t ota_handle = 0;
    bool ota_begun = false;
    int received = 0;
    int header_fill = 0;
    char new_ver[32] = "";
    const char *err_msg = NULL;

    ESP_LOGI(TAG, "Starting OTA upload (%d bytes) -> partition '%s' @ 0x%lx",
             total, update_part->label, (unsigned long)update_part->address);

    if (oled_is_healthy()) {
        oled_set_power(true);
        oled_clear();
        oled_draw_str(4, 8,  "OTA UPDATE", 1, true);
        oled_draw_str(4, 22, "UPLOADING...", 1, true);
        oled_flush();
    }

    int timeouts = 0;
    while (received < total) {
        int to_read = total - received;
        if (!ota_begun) {
            if (to_read > 4096 - header_fill) to_read = 4096 - header_fill;
            int r = httpd_req_recv(req, (char *)(buf + header_fill), to_read);
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                if (++timeouts > 3) { err_msg = "Upload timed out"; break; }
                continue;
            }
            if (r <= 0) { err_msg = "Connection closed during upload"; break; }
            timeouts = 0;
            header_fill += r;
            received += r;
            touch_http_activity();

            if (header_fill < (int)min_hdr) {
                continue;
            }

            // Validate ESP32 image magic + esp_app_desc_t + major board version (v1.x vs v2.x)
            if (buf[0] != ESP_IMAGE_HEADER_MAGIC) {
                err_msg = "Not a valid ESP32 firmware .bin (bad magic byte)";
                break;
            }
            const esp_app_desc_t *inc = (const esp_app_desc_t *)(buf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t));
            const esp_app_desc_t *cur = esp_app_get_description();
            if (inc->magic_word != ESP_APP_DESC_MAGIC_WORD) {
                err_msg = "Invalid ESP-IDF app header (select firmware.bin, not flash_image.bin)";
                break;
            }
            if (cur && strcmp(inc->project_name, cur->project_name) != 0) {
                err_msg = "Firmware project mismatch";
                break;
            }
            if (cur && inc->version[0] != cur->version[0]) {
                err_msg = (cur->version[0] == '2')
                    ? "Wrong board binary: this is v2.x PCBA (upload esp32-c3-v2-pcba firmware.bin)"
                    : "Wrong board binary: this is v1.x OLED (upload esp32-c3-oled firmware.bin)";
                break;
            }
            strncpy(new_ver, inc->version, sizeof(new_ver) - 1);
            new_ver[sizeof(new_ver) - 1] = '\0';

            esp_err_t berr = esp_ota_begin(update_part, OTA_WITH_SEQUENTIAL_WRITES, &ota_handle);
            if (berr != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(berr));
                err_msg = "esp_ota_begin failed";
                break;
            }
            ota_begun = true;

            esp_err_t werr = esp_ota_write(ota_handle, buf, (size_t)header_fill);
            if (werr != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_write (hdr) failed: %s", esp_err_to_name(werr));
                err_msg = "Flash write error";
                break;
            }
        } else {
            if (to_read > 4096) to_read = 4096;
            int r = httpd_req_recv(req, (char *)buf, to_read);
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                if (++timeouts > 3) { err_msg = "Upload timed out"; break; }
                continue;
            }
            if (r <= 0) { err_msg = "Connection closed during upload"; break; }
            timeouts = 0;
            received += r;
            touch_http_activity();

            esp_err_t werr = esp_ota_write(ota_handle, buf, (size_t)r);
            if (werr != ESP_OK) {
                ESP_LOGE(TAG, "esp_ota_write failed at %d: %s", received, esp_err_to_name(werr));
                err_msg = "Flash write error";
                break;
            }
            vTaskDelay(1);
        }
    }

    free(buf);

    if (err_msg) {
        if (ota_begun) esp_ota_abort(ota_handle);
        wifi_manager_set_high_perf(false);
        s_ota_in_progress = false;
        ESP_LOGE(TAG, "OTA failed: %s", err_msg);
        return send_ota_error(req, "400 Bad Request", err_msg);
    }

    esp_err_t eerr = esp_ota_end(ota_handle);
    if (eerr != ESP_OK) {
        wifi_manager_set_high_perf(false);
        s_ota_in_progress = false;
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(eerr));
        return send_ota_error(req, "400 Bad Request", "Firmware image verification failed (corrupted .bin)");
    }

    esp_err_t serr = esp_ota_set_boot_partition(update_part);
    if (serr != ESP_OK) {
        wifi_manager_set_high_perf(false);
        s_ota_in_progress = false;
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(serr));
        return send_ota_error(req, "500 Internal Server Error", "Failed to activate OTA partition");
    }

    ESP_LOGI(TAG, "OTA complete! Booting v%s from '%s'...", new_ver, update_part->label);
    if (oled_is_healthy()) {
        oled_clear();
        oled_draw_str(4, 8,  "OTA DONE!", 1, true);
        oled_draw_str(4, 22, "REBOOTING...", 1, true);
        oled_flush();
    }

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", true);
    cJSON_AddBoolToObject(resp, "rebooting", true);
    cJSON_AddStringToObject(resp, "partition", update_part->label);
    cJSON_AddStringToObject(resp, "version", new_ver);
    esp_err_t send_err = send_json(req, resp);
    schedule_reboot();
    return send_err;
}

static esp_err_t handle_api_factory_reset(httpd_req_t *req) {
    nvs_config_factory_reset();
    flash_journal_erase_all();

    cJSON *resp = cJSON_CreateObject();
    cJSON_AddBoolToObject(resp, "ok", true);
    cJSON_AddBoolToObject(resp, "rebooting", true);
    esp_err_t err = send_json(req, resp);
    schedule_reboot();
    return err;
}

esp_err_t web_server_start(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_uri_handlers = 20;
    config.stack_size = 8192;
    config.recv_wait_timeout = 15;
    config.lru_purge_enable = true;

    httpd_handle_t server = NULL;
    esp_err_t err = httpd_start(&server, &config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server: %s", esp_err_to_name(err));
        return err;
    }

    const httpd_uri_t routes[] = {
        { .uri = "/",                    .method = HTTP_GET,  .handler = handle_index },
        { .uri = "/api/status",          .method = HTTP_GET,  .handler = handle_api_status },
        { .uri = "/api/config",          .method = HTTP_GET,  .handler = handle_api_config_get },
        { .uri = "/api/config",          .method = HTTP_POST, .handler = handle_api_config_post },
        { .uri = "/api/clock/pulse",     .method = HTTP_POST, .handler = handle_api_clock_pulse },
        { .uri = "/api/clock/flip",      .method = HTTP_POST, .handler = handle_api_clock_flip },
        { .uri = "/api/clock/set",       .method = HTTP_POST, .handler = handle_api_clock_set },
        { .uri = "/api/clock/align",     .method = HTTP_POST, .handler = handle_api_clock_align },
        { .uri = "/api/wifi/scan",       .method = HTTP_GET,  .handler = handle_api_wifi_scan },
        { .uri = "/api/wifi/save",       .method = HTTP_POST, .handler = handle_api_wifi_save },
        { .uri = "/api/ota",             .method = HTTP_POST, .handler = handle_api_ota },
        { .uri = "/api/factory-reset",   .method = HTTP_POST, .handler = handle_api_factory_reset },
        // Captive portal probe endpoints (Android / iOS / Windows)
        { .uri = "/generate_204",        .method = HTTP_GET,  .handler = handle_captive_redirect },
        { .uri = "/hotspot-detect.html", .method = HTTP_GET,  .handler = handle_captive_redirect },
        { .uri = "/ncsi.txt",            .method = HTTP_GET,  .handler = handle_captive_redirect },
        { .uri = "/connecttest.txt",     .method = HTTP_GET,  .handler = handle_captive_redirect },
        { .uri = "/redirect",            .method = HTTP_GET,  .handler = handle_captive_redirect },
    };

    for (size_t i = 0; i < sizeof(routes) / sizeof(routes[0]); i++) {
        httpd_register_uri_handler(server, &routes[i]);
    }

    ESP_LOGI(TAG, "HTTP Web UI & REST API started on port %d", config.server_port);
    return ESP_OK;
}
