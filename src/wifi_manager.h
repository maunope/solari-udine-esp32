#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

typedef enum {
    WIFI_STATE_AP_SETUP = 0,
    WIFI_STATE_AP_OFFLINE,
    WIFI_STATE_STA_CONNECTING,
    WIFI_STATE_STA_CONNECTED,
    WIFI_STATE_STA_FAILED
} wifi_state_t;

typedef struct {
    wifi_state_t state;
    char ip_str[20];
    char ssid[33];
    int8_t rssi;
    int8_t tx_power_qdbm;
    uint32_t retry_count;
} wifi_status_t;

typedef struct {
    char ssid[33];
    int8_t rssi;
    uint8_t authmode;
} wifi_scan_item_t;

esp_err_t wifi_manager_init(void);
void wifi_manager_get_status(wifi_status_t *out);
int wifi_manager_scan(wifi_scan_item_t *out_items, int max_items);
void wifi_manager_apply_tx_power(void);
void wifi_manager_set_high_perf(bool enable);
void wifi_manager_suspend(void);
void wifi_manager_resume(void);
bool wifi_manager_is_suspended(void);
bool wifi_manager_ap_has_clients(void);
