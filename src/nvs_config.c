#include "nvs_config.h"

#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "nvs_cfg";
static const char *NVS_NS = "solari_cfg";

static solari_config_t s_cfg;
static SemaphoreHandle_t s_cfg_mutex = NULL;

static void copy_str(char *dst, size_t dst_size, const char *src) {
    memset(dst, 0, dst_size);
    if (src && dst_size > 1) {
        strncpy(dst, src, dst_size - 1);
    }
}

static bool parse_ipv4(const char *s, uint32_t *out_nbo) {
    if (!s || s[0] == '\0') return false;
    struct in_addr addr;
    if (inet_pton(AF_INET, s, &addr) != 1) return false;
    if (addr.s_addr == 0 || addr.s_addr == INADDR_NONE) return false;
    if (out_nbo) *out_nbo = addr.s_addr;
    return true;
}

bool nvs_config_validate_static_ip(const static_ip_config_t *cfg) {
    if (!cfg) return false;
    uint32_t mask_nbo = 0;
    if (!parse_ipv4(cfg->ip, NULL)) return false;
    if (!parse_ipv4(cfg->netmask, &mask_nbo)) return false;
    uint32_t m = ntohl(mask_nbo);
    if (m == 0xFFFFFFFFU || ((~m + 1U) & ~m) != 0U) return false;
    if (!parse_ipv4(cfg->gateway, NULL)) return false;
    if (cfg->dns[0] != '\0' && !parse_ipv4(cfg->dns, NULL)) return false;
    return true;
}

static void set_defaults(solari_config_t *c) {
    memset(c, 0, sizeof(*c));
    copy_str(c->clock_name, sizeof(c->clock_name), DEFAULT_CLOCK_NAME);
    copy_str(c->wifi_ssid, sizeof(c->wifi_ssid), DEFAULT_WIFI_SSID);
    copy_str(c->wifi_pass, sizeof(c->wifi_pass), DEFAULT_WIFI_PASS);
    c->wifi_configured = (c->wifi_ssid[0] != '\0');
    c->static_ip.enabled = (DEFAULT_STATIC_IP_ENABLED != 0);
    copy_str(c->static_ip.ip, sizeof(c->static_ip.ip), DEFAULT_STATIC_IP);
    copy_str(c->static_ip.netmask, sizeof(c->static_ip.netmask), DEFAULT_STATIC_NETMASK);
    copy_str(c->static_ip.gateway, sizeof(c->static_ip.gateway), DEFAULT_STATIC_GATEWAY);
    copy_str(c->static_ip.dns, sizeof(c->static_ip.dns), DEFAULT_STATIC_DNS);
    c->pulse_mode = PULSE_MODE_SINGLE;
    c->pulse_duration_ms = DEFAULT_PULSE_DURATION_MS;
    c->double_pulse_gap_ms = DEFAULT_DOUBLE_GAP_MS;
    c->min_pulse_interval_ms = DEFAULT_MIN_INTERVAL_MS;
    c->max_catchup_minutes = DEFAULT_MAX_CATCHUP_MIN;
    c->pulse_pwm_pct = DEFAULT_PULSE_PWM_PCT;
    c->pulse_offset_ms = DEFAULT_PULSE_OFFSET_MS;
    c->unison_mode = DEFAULT_UNISON_MODE;
    c->wifi_tx_power_qdbm = DEFAULT_WIFI_TX_POWER_QDBM;
    c->motor_enabled = true;
    strncpy(c->timezone, DEFAULT_TIMEZONE_POSIX, sizeof(c->timezone) - 1);
    strncpy(c->ntp_server, DEFAULT_NTP_SERVER, sizeof(c->ntp_server) - 1);
    c->dst_enabled = true;
    c->oled_brightness = DEFAULT_OLED_BRIGHTNESS;
    c->oled_timeout_sec = DEFAULT_OLED_TIMEOUT_SEC;
    c->sleep_timeout_sec = DEFAULT_SLEEP_TIMEOUT_SEC;
    c->offline_mode = DEFAULT_OFFLINE_MODE;
    c->leds_disabled = DEFAULT_LEDS_DISABLED;
}

static void sanitize_clock_name(char *s, size_t max_len) {
    if (!s || max_len == 0) return;
    s[max_len - 1] = '\0';
    // Strip control chars and trim leading/trailing spaces
    char *start = s;
    while (*start && ((unsigned char)*start <= 0x20)) start++;
    size_t out = 0;
    for (char *p = start; *p && out + 1 < max_len; p++) {
        unsigned char ch = (unsigned char)*p;
        if (ch >= 0x20 && ch != 0x7F) {
            s[out++] = (char)ch;
        }
    }
    while (out > 0 && s[out - 1] == ' ') out--;
    s[out] = '\0';
}

static void clamp_config(solari_config_t *c) {
    sanitize_clock_name(c->clock_name, sizeof(c->clock_name));
    if (c->pulse_mode != PULSE_MODE_SINGLE && c->pulse_mode != PULSE_MODE_DOUBLE) {
        c->pulse_mode = PULSE_MODE_SINGLE;
    }
    if (c->pulse_duration_ms < 100) c->pulse_duration_ms = 100;
    if (c->pulse_duration_ms > 1500) c->pulse_duration_ms = 1500;

    if (c->double_pulse_gap_ms < 50) c->double_pulse_gap_ms = 50;
    if (c->double_pulse_gap_ms > 2000) c->double_pulse_gap_ms = 2000;

    if (c->min_pulse_interval_ms < 1000) c->min_pulse_interval_ms = 1000;
    if (c->min_pulse_interval_ms > 10000) c->min_pulse_interval_ms = 10000;

    if (c->max_catchup_minutes > 720) c->max_catchup_minutes = 720;

    if (c->pulse_pwm_pct < 25) c->pulse_pwm_pct = 25;
    if (c->pulse_pwm_pct > 100) c->pulse_pwm_pct = 100;

    if (c->pulse_offset_ms > 500) c->pulse_offset_ms = 500;

    if (c->wifi_tx_power_qdbm != 0) {
        static const uint8_t valid_qdbm[] = { 8, 20, 28, 34, 44, 52, 56, 60, 66, 72, 80 };
        uint8_t best = valid_qdbm[0];
        int best_diff = 255;
        for (size_t i = 0; i < sizeof(valid_qdbm); i++) {
            int d = (int)c->wifi_tx_power_qdbm - (int)valid_qdbm[i];
            if (d < 0) d = -d;
            if (d < best_diff) {
                best_diff = d;
                best = valid_qdbm[i];
            }
        }
        c->wifi_tx_power_qdbm = best;
    }

    if (c->timezone[0] == '\0') {
        strncpy(c->timezone, DEFAULT_TIMEZONE_POSIX, sizeof(c->timezone) - 1);
    }
    if (c->ntp_server[0] == '\0') {
        strncpy(c->ntp_server, DEFAULT_NTP_SERVER, sizeof(c->ntp_server) - 1);
    }
    c->wifi_configured = (c->wifi_ssid[0] != '\0');
    if (c->static_ip.enabled && !nvs_config_validate_static_ip(&c->static_ip)) {
        ESP_LOGW(TAG, "Ignoring invalid static IP config; reverting to DHCP");
        c->static_ip.enabled = false;
    }
}

esp_err_t nvs_config_init(void) {
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "Erasing NVS partition due to %s", esp_err_to_name(err));
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) return err;

    if (!s_cfg_mutex) {
        s_cfg_mutex = xSemaphoreCreateMutex();
    }

    set_defaults(&s_cfg);

    nvs_handle_t h;
    err = nvs_open(NVS_NS, NVS_READONLY, &h);
    if (err == ESP_OK) {
        size_t len = sizeof(s_cfg.clock_name);
        nvs_get_str(h, "clk_name", s_cfg.clock_name, &len);

        len = sizeof(s_cfg.wifi_ssid);
        nvs_get_str(h, "wifi_ssid", s_cfg.wifi_ssid, &len);

        len = sizeof(s_cfg.wifi_pass);
        nvs_get_str(h, "wifi_pass", s_cfg.wifi_pass, &len);

        len = sizeof(s_cfg.timezone);
        nvs_get_str(h, "tz", s_cfg.timezone, &len);

        len = sizeof(s_cfg.ntp_server);
        nvs_get_str(h, "ntp", s_cfg.ntp_server, &len);

        len = sizeof(s_cfg.static_ip.ip);
        nvs_get_str(h, "st_ip", s_cfg.static_ip.ip, &len);

        len = sizeof(s_cfg.static_ip.netmask);
        nvs_get_str(h, "st_mask", s_cfg.static_ip.netmask, &len);

        len = sizeof(s_cfg.static_ip.gateway);
        nvs_get_str(h, "st_gw", s_cfg.static_ip.gateway, &len);

        len = sizeof(s_cfg.static_ip.dns);
        nvs_get_str(h, "st_dns", s_cfg.static_ip.dns, &len);

        uint8_t u8 = 0;
        uint16_t u16 = 0;
        uint32_t u32 = 0;
        if (nvs_get_u8(h, "st_ip_en", &u8) == ESP_OK) s_cfg.static_ip.enabled = (u8 != 0);
        if (nvs_get_u8(h, "pulse_mode", &u8) == ESP_OK) s_cfg.pulse_mode = (pulse_mode_t)u8;
        if (nvs_get_u16(h, "pulse_ms", &u16) == ESP_OK) s_cfg.pulse_duration_ms = u16;
        if (nvs_get_u16(h, "dbl_gap", &u16) == ESP_OK) s_cfg.double_pulse_gap_ms = u16;
        if (nvs_get_u16(h, "min_int", &u16) == ESP_OK) s_cfg.min_pulse_interval_ms = u16;
        if (nvs_get_u16(h, "max_cat", &u16) == ESP_OK) s_cfg.max_catchup_minutes = u16;
        if (nvs_get_u8(h, "pwm_pct", &u8) == ESP_OK) s_cfg.pulse_pwm_pct = u8;
        if (nvs_get_u16(h, "pls_off", &u16) == ESP_OK) s_cfg.pulse_offset_ms = u16;
        if (nvs_get_u8(h, "unison", &u8) == ESP_OK) s_cfg.unison_mode = (u8 != 0);
        if (nvs_get_u8(h, "wifi_tx", &u8) == ESP_OK) s_cfg.wifi_tx_power_qdbm = u8;
        if (nvs_get_u8(h, "mot_en", &u8) == ESP_OK) s_cfg.motor_enabled = (u8 != 0);
        if (nvs_get_u8(h, "dst_en", &u8) == ESP_OK) s_cfg.dst_enabled = (u8 != 0);
        if (nvs_get_u8(h, "oled_br", &u8) == ESP_OK) s_cfg.oled_brightness = u8;
        if (nvs_get_u16(h, "oled_to", &u16) == ESP_OK) s_cfg.oled_timeout_sec = u16;
        if (nvs_get_u16(h, "slp_to", &u16) == ESP_OK) s_cfg.sleep_timeout_sec = u16;
        if (nvs_get_u8(h, "off_mode", &u8) == ESP_OK) s_cfg.offline_mode = (u8 != 0);
        if (nvs_get_u8(h, "led_off", &u8) == ESP_OK) s_cfg.leds_disabled = (u8 != 0);
        if (nvs_get_u32(h, "bod_cnt", &u32) == ESP_OK) s_cfg.brownout_count = u32;

        nvs_close(h);
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "nvs_open failed: %s", esp_err_to_name(err));
    }

    clamp_config(&s_cfg);
    ESP_LOGI(TAG, "Loaded config: wifi_cfg=%d offline=%d ssid='%s' mode=%d pulse=%ums pwm=%u%% leds_off=%d",
             s_cfg.wifi_configured, s_cfg.offline_mode, s_cfg.wifi_ssid,
             s_cfg.pulse_mode, s_cfg.pulse_duration_ms, s_cfg.pulse_pwm_pct, s_cfg.leds_disabled);
    return ESP_OK;
}

void nvs_config_get(solari_config_t *out) {
    if (!out) return;
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    *out = s_cfg;
    xSemaphoreGive(s_cfg_mutex);
}

static esp_err_t save_locked(const solari_config_t *c) {
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    nvs_set_str(h, "clk_name", c->clock_name);
    nvs_set_str(h, "wifi_ssid", c->wifi_ssid);
    nvs_set_str(h, "wifi_pass", c->wifi_pass);
    nvs_set_u8(h, "st_ip_en", c->static_ip.enabled ? 1 : 0);
    nvs_set_str(h, "st_ip", c->static_ip.ip);
    nvs_set_str(h, "st_mask", c->static_ip.netmask);
    nvs_set_str(h, "st_gw", c->static_ip.gateway);
    nvs_set_str(h, "st_dns", c->static_ip.dns);
    nvs_set_str(h, "tz", c->timezone);
    nvs_set_str(h, "ntp", c->ntp_server);
    nvs_set_u8(h, "pulse_mode", (uint8_t)c->pulse_mode);
    nvs_set_u16(h, "pulse_ms", c->pulse_duration_ms);
    nvs_set_u16(h, "dbl_gap", c->double_pulse_gap_ms);
    nvs_set_u16(h, "min_int", c->min_pulse_interval_ms);
    nvs_set_u16(h, "max_cat", c->max_catchup_minutes);
    nvs_set_u8(h, "pwm_pct", c->pulse_pwm_pct);
    nvs_set_u16(h, "pls_off", c->pulse_offset_ms);
    nvs_set_u8(h, "unison", c->unison_mode ? 1 : 0);
    nvs_set_u8(h, "wifi_tx", c->wifi_tx_power_qdbm);
    nvs_set_u8(h, "mot_en", c->motor_enabled ? 1 : 0);
    nvs_set_u8(h, "dst_en", c->dst_enabled ? 1 : 0);
    nvs_set_u8(h, "oled_br", c->oled_brightness);
    nvs_set_u16(h, "oled_to", c->oled_timeout_sec);
    nvs_set_u16(h, "slp_to", c->sleep_timeout_sec);
    nvs_set_u8(h, "off_mode", c->offline_mode ? 1 : 0);
    nvs_set_u8(h, "led_off", c->leds_disabled ? 1 : 0);
    nvs_set_u32(h, "bod_cnt", c->brownout_count);

    err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t nvs_config_set(const solari_config_t *cfg) {
    if (!cfg) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    solari_config_t next = *cfg;
    next.brownout_count = s_cfg.brownout_count; // Managed exclusively via nvs_config_set_brownout_count
    clamp_config(&next);
    esp_err_t err = save_locked(&next);
    if (err == ESP_OK) {
        s_cfg = next;
    }
    xSemaphoreGive(s_cfg_mutex);
    return err;
}

esp_err_t nvs_config_set_wifi(const char *ssid, const char *pass, const static_ip_config_t *static_ip) {
    if (!ssid || ssid[0] == '\0') return ESP_ERR_INVALID_ARG;
    if (static_ip && static_ip->enabled && !nvs_config_validate_static_ip(static_ip)) {
        return ESP_ERR_INVALID_ARG;
    }
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    solari_config_t next = s_cfg;
    bool same_ssid = (strcmp(ssid, s_cfg.wifi_ssid) == 0);
    copy_str(next.wifi_ssid, sizeof(next.wifi_ssid), ssid);
    if (!same_ssid || (pass && pass[0] != '\0')) {
        copy_str(next.wifi_pass, sizeof(next.wifi_pass), pass);
    }
    if (static_ip) {
        next.static_ip.enabled = static_ip->enabled;
        copy_str(next.static_ip.ip, sizeof(next.static_ip.ip), static_ip->ip);
        copy_str(next.static_ip.netmask, sizeof(next.static_ip.netmask), static_ip->netmask);
        copy_str(next.static_ip.gateway, sizeof(next.static_ip.gateway), static_ip->gateway);
        copy_str(next.static_ip.dns, sizeof(next.static_ip.dns), static_ip->dns);
    }
    next.offline_mode = false;
    clamp_config(&next);
    esp_err_t err = save_locked(&next);
    if (err == ESP_OK) {
        s_cfg = next;
    }
    xSemaphoreGive(s_cfg_mutex);
    return err;
}

esp_err_t nvs_config_set_brownout_count(uint32_t count) {
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_set_u32(h, "bod_cnt", count);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err == ESP_OK) {
        s_cfg.brownout_count = count;
    }
    xSemaphoreGive(s_cfg_mutex);
    return err;
}

esp_err_t nvs_config_factory_reset(void) {
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        nvs_erase_all(h);
        err = nvs_commit(h);
        nvs_close(h);
    }
    set_defaults(&s_cfg);
    clamp_config(&s_cfg);
    xSemaphoreGive(s_cfg_mutex);
    return err;
}
