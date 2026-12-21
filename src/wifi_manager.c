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
static esp_netif_t *s_sta_netif = NULL;
static SemaphoreHandle_t s_wifi_mutex = NULL;
static volatile bool s_ap_mode = false;
static volatile bool s_offline_mode = false;
static volatile bool s_fallback_ap_active = false;
static volatile bool s_dns_running = false;
static volatile bool s_sta_connecting = false;
static volatile bool s_suspended = false;

static void apply_sta_dns(const solari_config_t *scfg) {
    if (!s_sta_netif || !scfg->static_ip.enabled) return;
    const char *dns_str = (scfg->static_ip.dns[0] != '\0') ? scfg->static_ip.dns : scfg->static_ip.gateway;
    esp_netif_dns_info_t dns = { 0 };
    dns.ip.type = ESP_IPADDR_TYPE_V4;
    if (inet_pton(AF_INET, dns_str, &dns.ip.u_addr.ip4.addr) == 1) {
        esp_err_t err = esp_netif_set_dns_info(s_sta_netif, ESP_NETIF_DNS_MAIN, &dns);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "esp_netif_set_dns_info failed: %s", esp_err_to_name(err));
        }
    }
}

static __attribute__((noinline)) void apply_sta_dns_from_config(void) {
    solari_config_t scfg;
    nvs_config_get(&scfg);
    apply_sta_dns(&scfg);
}

static __attribute__((noinline)) int8_t read_sta_rssi(void) {
    wifi_ap_record_t ap_info;
    return (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK) ? ap_info.rssi : 0;
}

static void apply_sta_ip_config(const solari_config_t *scfg) {
    if (!s_sta_netif || !scfg->static_ip.enabled) return;
    if (!nvs_config_validate_static_ip(&scfg->static_ip)) {
        ESP_LOGW(TAG, "Invalid static IP config; keeping DHCP");
        return;
    }
    esp_netif_ip_info_t info = { 0 };
    inet_pton(AF_INET, scfg->static_ip.ip, &info.ip.addr);
    inet_pton(AF_INET, scfg->static_ip.netmask, &info.netmask.addr);
    inet_pton(AF_INET, scfg->static_ip.gateway, &info.gw.addr);

    esp_err_t err = esp_netif_dhcpc_stop(s_sta_netif);
    if (err != ESP_OK && err != ESP_ERR_ESP_NETIF_DHCP_ALREADY_STOPPED) {
        ESP_LOGE(TAG, "esp_netif_dhcpc_stop failed: %s", esp_err_to_name(err));
        return;
    }
    err = esp_netif_set_ip_info(s_sta_netif, &info);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_netif_set_ip_info failed: %s; restoring DHCP", esp_err_to_name(err));
        esp_netif_dhcpc_start(s_sta_netif);
        return;
    }
    apply_sta_dns(scfg);
    const char *dns_used = (scfg->static_ip.dns[0] != '\0') ? scfg->static_ip.dns : scfg->static_ip.gateway;
    ESP_LOGI(TAG, "Static IPv4 configured: ip=%s mask=%s gw=%s dns=%s",
             scfg->static_ip.ip, scfg->static_ip.netmask, scfg->static_ip.gateway, dns_used);
}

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
    while (s_ap_mode || s_fallback_ap_active || s_offline_mode) {
        if (s_suspended) {
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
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
    ap_cfg.ap.channel = 6;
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
        uint32_t retries = s_status.retry_count;
        xSemaphoreGive(s_wifi_mutex);

#ifndef MOTOR_DRIVER_DRV8870
        // Auto RF watchdog for ESP32-C3 0.42" OLED: if a user raised TX power > 8.5 dBm and
        // STA drops/fails >= 3 retries, automatically revert to safe 8.5 dBm (and save Auto in NVS)
        if (!s_suspended && (st == WIFI_STATE_STA_CONNECTING || st == WIFI_STATE_STA_FAILED) && retries >= 3) {
            int8_t cur_q = 0;
            if (esp_wifi_get_max_tx_power(&cur_q) == ESP_OK && cur_q > 34) {
                ESP_LOGW(TAG, "v1.5 RF watchdog: STA failed at %.2f dBm -> reverting to safe 8.5 dBm!", cur_q / 4.0f);
                esp_wifi_set_max_tx_power(34);
                solari_config_t scfg;
                nvs_config_get(&scfg);
                if (scfg.wifi_tx_power_qdbm > 34) {
                    scfg.wifi_tx_power_qdbm = 0; // Revert to Auto (8.5 dBm) so reboot stays safe too
                    nvs_config_set(&scfg);
                }
            }
        }
#else
        (void)retries;
#endif

        if (st == WIFI_STATE_STA_FAILED) {
            if (!s_fallback_ap_active) {
                ESP_LOGW(TAG, "STA failed -> starting fallback AP '%s' (192.168.4.1)", DEFAULT_AP_SSID);
                s_fallback_ap_active = true;
                start_ap_interface();
                esp_wifi_set_ps(WIFI_PS_NONE);
#ifndef MOTOR_DRIVER_DRV8870
                esp_wifi_set_max_tx_power(34); // Guarantee reachable 8.5 dBm recovery AP on v1.5
#endif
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
            esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
        }

        int8_t rssi = read_sta_rssi();

        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
        s_status.state = WIFI_STATE_STA_CONNECTED;
        s_status.retry_count = 0;
        s_status.rssi = rssi;
        snprintf(s_status.ip_str, sizeof(s_status.ip_str), IPSTR, IP2STR(&ev->ip_info.ip));
        xSemaphoreGive(s_wifi_mutex);

        apply_sta_dns_from_config();

        ESP_LOGI(TAG, "Connected to WiFi! IP: %s (RSSI %d)", s_status.ip_str, rssi);
        clock_engine_start_sntp();
    }
}

static void apply_sta_hostname(const solari_config_t *scfg) {
    if (!s_sta_netif) return;
    char host[33] = "solari-autopilot";
    if (scfg && scfg->clock_name[0] != '\0') {
        char slug[25];
        size_t o = 0;
        bool prev_dash = true;
        for (const char *p = scfg->clock_name; *p && o + 1 < sizeof(slug); p++) {
            unsigned char ch = (unsigned char)*p;
            if (ch >= 'A' && ch <= 'Z') ch = (unsigned char)(ch + ('a' - 'A'));
            if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
                slug[o++] = (char)ch;
                prev_dash = false;
            } else if (!prev_dash) {
                slug[o++] = '-';
                prev_dash = true;
            }
        }
        while (o > 0 && slug[o - 1] == '-') o--;
        slug[o] = '\0';
        if (o > 0) {
            snprintf(host, sizeof(host), "solari-%s", slug);
        }
    }
    esp_netif_set_hostname(s_sta_netif, host);
    ESP_LOGI(TAG, "STA DHCP hostname: %s", host);
}

static void apply_board_tx_power(void) {
    solari_config_t scfg;
    nvs_config_get(&scfg);
    uint8_t qdbm = scfg.wifi_tx_power_qdbm;
    if (qdbm == 0) {
#ifdef MOTOR_DRIVER_DRV8870
        qdbm = 80; // 20.0 dBm default for shielded WROOM-02 (v2.5 / v2.6)
#else
        // ESP32-C3 0.42" OLED / SuperMini ceramic antenna self-interferes with the 40 MHz crystal at 20 dBm;
        // capping TX power to 8.5 dBm (34 * 0.25 dBm) stabilizes AP beacons & STA association.
        qdbm = 34;
#endif
    }
#ifndef MOTOR_DRIVER_DRV8870
    // Anti-lockout safety on v1.5 0.42" OLED:
    // - AP / recovery AP always capped at 8.5 dBm (34) so setup/fallback AP is never self-jammed.
    // - STA hard-capped at 15.0 dBm (60); RF watchdog also reverts to 8.5 dBm after 3 failed retries.
    if (s_ap_mode || s_fallback_ap_active) {
        if (qdbm > 34) qdbm = 34;
    } else if (qdbm > 60) {
        qdbm = 60;
    }
#endif
    if (qdbm < 8) qdbm = 8;
    if (qdbm > 80) qdbm = 80;
    esp_err_t err = esp_wifi_set_max_tx_power((int8_t)qdbm);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "WiFi max TX power set to %.2f dBm (qdbm=%u%s)",
                 qdbm / 4.0f, qdbm, scfg.wifi_tx_power_qdbm == 0 ? ", auto" : "");
    }
}

void wifi_manager_apply_tx_power(void) {
    if (s_suspended) return;
    apply_board_tx_power();
}

void wifi_manager_set_high_perf(bool enable) {
    if (s_suspended) return;
    if (s_ap_mode || s_fallback_ap_active) {
        esp_wifi_set_ps(WIFI_PS_NONE);
        return;
    }
    esp_wifi_set_ps(enable ? WIFI_PS_NONE : WIFI_PS_MIN_MODEM);
}

esp_err_t wifi_manager_init(void) {
    if (!s_wifi_mutex) {
        s_wifi_mutex = xSemaphoreCreateMutex();
    }
    memset(&s_status, 0, sizeof(s_status));

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    s_sta_netif = esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL, NULL));

    solari_config_t scfg;
    nvs_config_get(&scfg);
    s_offline_mode = scfg.offline_mode;

    if (scfg.offline_mode) {
        s_ap_mode = true;
        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
        s_status.state = WIFI_STATE_AP_OFFLINE;
        strncpy(s_status.ssid, DEFAULT_AP_SSID, sizeof(s_status.ssid) - 1);
        strncpy(s_status.ip_str, "192.168.4.1", sizeof(s_status.ip_str) - 1);
        xSemaphoreGive(s_wifi_mutex);

        start_ap_interface();
        ESP_ERROR_CHECK(esp_wifi_start());
        apply_board_tx_power();
        ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));

        ESP_LOGI(TAG, "Offline AP started: SSID='%s' IP=192.168.4.1 (no STA/NTP)", DEFAULT_AP_SSID);
    } else if (!scfg.wifi_configured) {
        s_ap_mode = true;
        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
        s_status.state = WIFI_STATE_AP_SETUP;
        strncpy(s_status.ssid, DEFAULT_AP_SSID, sizeof(s_status.ssid) - 1);
        strncpy(s_status.ip_str, "192.168.4.1", sizeof(s_status.ip_str) - 1);
        xSemaphoreGive(s_wifi_mutex);

        start_ap_interface();
        ESP_ERROR_CHECK(esp_wifi_start());
        apply_board_tx_power();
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
        apply_sta_hostname(&scfg);
        apply_sta_ip_config(&scfg);
        ESP_ERROR_CHECK(esp_wifi_start());
        apply_board_tx_power();
        ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));

        xTaskCreate(wifi_reconnect_task, "wifi_reconn", 3072, NULL, 3, NULL);
        ESP_LOGI(TAG, "Connecting to WiFi STA: '%s' (Modem Sleep enabled)", scfg.wifi_ssid);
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
    int8_t tx_q = 0;
    if (!s_suspended && esp_wifi_get_max_tx_power(&tx_q) == ESP_OK) {
        s_status.tx_power_qdbm = tx_q;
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
    if (s_suspended) return;
    if (s_ap_mode && !s_offline_mode) return;
    s_suspended = true;
    ESP_LOGI(TAG, "Suspending WiFi (%s)", s_offline_mode ? "offline AP idle" : "light sleep");
    esp_wifi_stop();
}

void wifi_manager_resume(void) {
    if (!s_suspended) return;
    if (s_ap_mode && !s_offline_mode) return;
    s_suspended = false;
    if (s_offline_mode) {
        xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
        s_status.state = WIFI_STATE_AP_OFFLINE;
        strncpy(s_status.ssid, DEFAULT_AP_SSID, sizeof(s_status.ssid) - 1);
        strncpy(s_status.ip_str, "192.168.4.1", sizeof(s_status.ip_str) - 1);
        s_status.rssi = 0;
        xSemaphoreGive(s_wifi_mutex);
        ESP_LOGI(TAG, "Resuming Offline AP '%s' (192.168.4.1)", DEFAULT_AP_SSID);
        start_ap_interface();
        esp_wifi_start();
        apply_board_tx_power();
        esp_wifi_set_ps(WIFI_PS_NONE);
        return;
    }
    xSemaphoreTake(s_wifi_mutex, portMAX_DELAY);
    s_status.state = WIFI_STATE_STA_CONNECTING;
    s_status.retry_count = 0;
    xSemaphoreGive(s_wifi_mutex);
    ESP_LOGI(TAG, "Resuming WiFi STA");
    solari_config_t scfg;
    nvs_config_get(&scfg);
    apply_sta_hostname(&scfg);
    apply_sta_ip_config(&scfg);
    esp_wifi_start();
    apply_board_tx_power();
    esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
}

bool wifi_manager_is_suspended(void) {
    return s_suspended;
}

bool wifi_manager_ap_has_clients(void) {
    if (!s_offline_mode || s_suspended) return false;
    wifi_sta_list_t list;
    memset(&list, 0, sizeof(list));
    if (esp_wifi_ap_get_sta_list(&list) == ESP_OK) {
        return list.num > 0;
    }
    return false;
}
