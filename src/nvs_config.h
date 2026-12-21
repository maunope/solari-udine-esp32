#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "app_config.h"

typedef struct {
    bool enabled;
    char ip[16];
    char netmask[16];
    char gateway[16];
    char dns[16];
} static_ip_config_t;

typedef struct {
    char clock_name[33];
    char wifi_ssid[33];
    char wifi_pass[65];
    bool wifi_configured;
    static_ip_config_t static_ip;

    pulse_mode_t pulse_mode;
    uint16_t pulse_duration_ms;
    uint16_t double_pulse_gap_ms;
    uint16_t min_pulse_interval_ms;
    uint16_t max_catchup_minutes;
    uint8_t pulse_pwm_pct;       // 25..100% (100 = steady DC, <100 = 25 kHz slow-decay PWM)
    uint16_t pulse_offset_ms;    // 0..500 ms fine delay after :00.000 for multi-clock mechanical unison
    bool unison_mode;            // Same-millisecond multi-clock sync: skips Light Sleep, 15m SNTP
    uint8_t wifi_tx_power_qdbm;  // 0 = Auto board default, or 8..80 (in 0.25 dBm units)
    bool motor_enabled;

    char timezone[64];
    char ntp_server[64];
    bool dst_enabled;

    uint8_t oled_brightness;
    uint16_t oled_timeout_sec;
    uint16_t sleep_timeout_sec;
    bool offline_mode;
    bool leds_disabled;
    uint32_t brownout_count;
} solari_config_t;

esp_err_t nvs_config_init(void);
void nvs_config_get(solari_config_t *out);
esp_err_t nvs_config_set(const solari_config_t *cfg);
esp_err_t nvs_config_set_wifi(const char *ssid, const char *pass, const static_ip_config_t *static_ip);
esp_err_t nvs_config_set_brownout_count(uint32_t count);
bool nvs_config_validate_static_ip(const static_ip_config_t *cfg);
esp_err_t nvs_config_factory_reset(void);
