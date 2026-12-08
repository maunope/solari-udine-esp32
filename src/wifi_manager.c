#include "wifi_manager.h"
#include "nvs_config.h"
#include "clock_engine.h"
#include "app_config.h"

#include <string.h>
#include <stdio.h>
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "wifi_mgr";

static wifi_status_t s_status;
static SemaphoreHandle_t s_wifi_mutex = NULL;
static volatile bool s_ap_mode = false;
static volatile bool s_fallback_ap_active = false;
static volatile bool s_dns_running = false;
static volatile bool s_sta_connecting = false;
static volatile bool s_suspended = false;

static void dns_captive_portal_task(void *arg) {
    (void)arg;
    s_dns_running = true;

    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) {
        ESP_LOGE(TAG, "DNS socket creation failed");
        s_dns_running = false;
        vTaskDelete(NULL);
        return;
    }

    struct timeval tv = { .tv_sec = 1, .tv_usec = 0 };
    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    struct sockaddr_in addr = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = htonl(INADDR_ANY)
    };
    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ESP_LOGE(TAG, "DNS bind failed");
        close(sock);
        s_dns_running = false;
        vTaskDelete(NULL);
        return;
    }

    uint8_t buf[256];
    struct sockaddr_in client;
    socklen_t client_len = sizeof(client);

    ESP_LOGI(TAG, "Captive portal DNS responder started on UDP/53");
    while (s_ap_mode || s_fallback_ap_active) {
        client_len = sizeof(client);
        int len = recvfrom(sock, buf, sizeof(buf) - 16, 0, (struct sockaddr *)&client, &client_len);
        if (len < 12) continue;

        buf[2] = 0x81; // QR=1, RD=1
        buf[3] = 0x80; // RA=1, RCODE=0
        buf[6] = 0x00;
        buf[7] = 0x01; // ANCOUNT=1
        buf[8] = 0x00;
        buf[9] = 0x00;
        buf[10] = 0x00;
        buf[11] = 0x00;

        uint8_t answer[16] = {
            0xC0, 0x0C,             // Name pointer to question
            0x00, 0x01,             // Type A
            0x00, 0x01,             // Class IN
            0x00, 0x00, 0x00, 0x3C, // TTL 60s
            0x00, 0x04,             // RDLENGTH 4
            192, 168, 4, 1          // 192.168.4.1
        };

        if (len + (int)sizeof(answer) <= (int)sizeof(buf)) {
            memcpy(&buf[len], answer, sizeof(answer));
            sendto(sock, buf, len + sizeof(answer), 0, (struct sockaddr *)&client, client_len);
        }
    }

    close(sock);
    s_dns_running = false;
    ESP_LOGI(TAG, "Captive portal DNS responder stopped");
    vTaskDelete(NULL);
}

static void start_ap_interface(void) {
    wifi_config_t ap_cfg = { 0 };
    strncpy((char *)ap_cfg.ap.ssid, DEFAULT_AP_SSID, sizeof(ap_cfg.ap.ssid) - 1);
    ap_cfg.ap.ssid_len = (uint8_t)strlen(DEFAULT_AP_SSID);
    ap_cfg.ap.channel = 1;
    ap_cfg.ap.max_connection = 4;
    ap_cfg.ap.authmode = WIFI_AUTH_OPEN;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));

    if (!s_dns_running) {
        xTaskCreate(dns_captive_portal_task, "dns_cp", 3072, NULL, 3, NULL);
    }
}

static void wifi_reconnect_task(void *arg) {
    (void)arg;
    int ticks_since_retry = 0;

    while (!s_ap_mode) {
        vTaskDelay(pdMS_TO_TICKS(1000));

        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
        wifi_state_t st = s_status.state;
        xSemaphoreGive(s_wifi_mutex);

        if (st == WIFI_STATE_STA_FAILED) {
            if (!s_fallback_ap_active) {
                ESP_LOGW(TAG, "STA failed -> starting fallback AP '%s' (192.168.4.1)", DEFAULT_AP_SSID);
                s_fallback_ap_active = true;
                start_ap_interface();
                xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
                strncpy(s_status.ip_str, "192.168.4.1", sizeof(s_status.ip_str) - 1);
                xSemaphoreGive(s_wifi_mutex);
                ticks_since_retry = 0;
            }

            // Periodically retry STA in background (every 30s) in case router just rebooted
            ticks_since_retry++;
            if (ticks_since_retry >= 30 && !s_sta_connecting) {
                ticks_since_retry = 0;
                ESP_LOGI(TAG, "Background retry of saved WiFi STA...");
                s_sta_connecting = true;
                esp_wifi_connect();
            }
        } else {
            ticks_since_retry = 0;
        }
    }
    vTaskDelete(NULL);
}

static void wifi_event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data) {
    (void)arg;
    if (event_base == WIFI_EVENT) {
        if (event_id == WIFI_EVENT_STA_START && !s_ap_mode) {
            s_sta_connecting = true;
            esp_wifi_connect();
        } else if (event_id == WIFI_EVENT_STA_DISCONNECTED && !s_ap_mode) {
            s_sta_connecting = false;
            if (s_suspended) return;
            xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
            s_status.retry_count++;
            s_status.rssi = 0;
            if (!s_fallback_ap_active) {
                s_status.ip_str[0] = '\0';
            }
            if (s_status.retry_count >= 10) {
                s_status.state = WIFI_STATE_STA_FAILED;
            } else {
                s_status.state = WIFI_STATE_STA_CONNECTING;
            }
            uint32_t retries = s_status.retry_count;
            xSemaphoreGive(s_wifi_mutex);

            if (retries < 10) {
                ESP_LOGW(TAG, "WiFi disconnected, retry %lu/10", (unsigned long)retries);
                s_sta_connecting = true;
                esp_wifi_connect();
            } else if (!s_fallback_ap_active) {
                ESP_LOGE(TAG, "WiFi failed after %lu attempts; fallback AP will activate", (unsigned long)retries);
            }
        }
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)event_data;
        s_sta_connecting = false;

        if (s_fallback_ap_active) {
            ESP_LOGI(TAG, "STA recovered! Disabling fallback AP");
            s_fallback_ap_active = false;
            esp_wifi_set_mode(WIFI_MODE_STA);
        }

        wifi_ap_record_t ap_info;
        int8_t rssi = 0;
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
            rssi = ap_info.rssi;
        }

        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
        s_status.state = WIFI_STATE_STA_CONNECTED;
        s_status.retry_count = 0;
        s_status.rssi = rssi;
        snprintf(s_status.ip_str, sizeof(s_status.ip_str), IPSTR, IP2STR(&ev->ip_info.ip));
        xSemaphoreGive(s_wifi_mutex);

        ESP_LOGI(TAG, "Connected to WiFi! IP: %s (RSSI %d)", s_status.ip_str, rssi);
        clock_engine_start_sntp();
    }
}

esp_err_t wifi_manager_init(void) {
    if (!s_wifi_mutex) {
        s_wifi_mutex = xSemaphoreCreateMutex();
    }
    memset(&s_status, 0, sizeof(s_status));

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    solari_config_t scfg;
    nvs_config_get(&scfg);

    if (!scfg.wifi_configured) {
        s_ap_mode = true;
        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
        s_status.state = WIFI_STATE_AP_SETUP;
        strncpy(s_status.ssid, DEFAULT_AP_SSID, sizeof(s_status.ssid) - 1);
        strncpy(s_status.ip_str, "192.168.4.1", sizeof(s_status.ip_str) - 1);
        xSemaphoreGive(s_wifi_mutex);

        start_ap_interface();
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

        ESP_LOGI(TAG, "Setup AP started: SSID='%s' IP=192.168.4.1", DEFAULT_AP_SSID);
    } else {
        s_ap_mode = false;
        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
        s_status.state = WIFI_STATE_STA_CONNECTING;
        strncpy(s_status.ssid, scfg.wifi_ssid, sizeof(s_status.ssid) - 1);
        xSemaphoreGive(s_wifi_mutex);

        wifi_config_t sta_cfg = { 0 };
        strncpy((char *)sta_cfg.sta.ssid, scfg.wifi_ssid, sizeof(sta_cfg.sta.ssid) - 1);
        strncpy((char *)sta_cfg.sta.password, scfg.wifi_pass, sizeof(sta_cfg.sta.password) - 1);
        sta_cfg.sta.threshold.authmode = (scfg.wifi_pass[0] != '\0') ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;

        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
        ESP_ERROR_CHECK(esp_wifi_start());
        ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

        xTaskCreate(wifi_reconnect_task, "wifi_reconn", 3072, NULL, 3, NULL);
        ESP_LOGI(TAG, "Connecting to WiFi STA: '%s'", scfg.wifi_ssid);
    }

    return ESP_OK;
}

void wifi_manager_get_status(wifi_status_t *out) {
    if (!out) return;
    xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
    if (s_status.state == WIFI_STATE_STA_CONNECTED) {
        wifi_ap_record_t ap_info;
        if (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) {
            s_status.rssi = ap_info.rssi;
        }
    }
    *out = s_status;
    xSemaphoreGive(s_wifi_mutex);
}

int wifi_manager_scan(wifi_scan_item_t *out_items, int max_items) {
    if (!out_items || max_items <= 0) return 0;

    wifi_scan_config_t scan_cfg = {
        .ssid = NULL,
        .bssid = NULL,
        .channel = 0,
        .show_hidden = false
    };
    if (esp_wifi_scan_start(&scan_cfg, true) != ESP_OK) {
        return 0;
    }

    uint16_t ap_num = 0;
    esp_wifi_scan_get_ap_num(&ap_num);
    if (ap_num == 0) return 0;
    if (ap_num > (uint16_t)max_items) ap_num = (uint16_t)max_items;

    wifi_ap_record_t *recs = calloc(ap_num, sizeof(wifi_ap_record_t));
    if (!recs) return 0;

    uint16_t count = ap_num;
    int valid = 0;
    if (esp_wifi_scan_get_ap_records(&count, recs) == ESP_OK) {
        for (uint16_t i = 0; i < count; i++) {
            if (recs[i].ssid[0] == '\0') continue;
            strncpy(out_items[valid].ssid, (const char *)recs[i].ssid, sizeof(out_items[valid].ssid) - 1);
            out_items[valid].ssid[sizeof(out_items[valid].ssid) - 1] = '\0';
            out_items[valid].rssi = recs[i].rssi;
            out_items[valid].authmode = recs[i].authmode;
            valid++;
        }
    }
    free(recs);
    return valid;
}

void wifi_manager_suspend(void) {
    if (s_ap_mode || s_suspended) return;
    s_suspended = true;
    ESP_LOGI(TAG, "Suspending WiFi for light sleep");
    esp_wifi_stop();
}

void wifi_manager_resume(void) {
    if (s_ap_mode || !s_suspended) return;
    s_suspended = false;
    xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
    s_status.state = WIFI_STATE_STA_CONNECTING;
    s_status.retry_count = 0;
    xSemaphoreGive(s_wifi_mutex);
    ESP_LOGI(TAG, "Resuming WiFi STA");
    esp_wifi_start();
}
