#include "nvs_config.h"

#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "nvs_cfg";
static const char *NVS_NS = "solari_cfg";

static solari_config_t s_cfg;
static SemaphoreHandle_t s_cfg_mutex = NULL;

static void set_defaults(solari_config_t *c) {
    memset(c, 0, sizeof(*c));
    c->wifi_configured = false;
    c->pulse_mode = PULSE_MODE_SINGLE;
    c->pulse_duration_ms = DEFAULT_PULSE_DURATION_MS;
    c->double_pulse_gap_ms = DEFAULT_DOUBLE_GAP_MS;
    c->min_pulse_interval_ms = DEFAULT_MIN_INTERVAL_MS;
    c->max_catchup_minutes = DEFAULT_MAX_CATCHUP_MIN;
    c->motor_enabled = true;
    strncpy(c->timezone, DEFAULT_TIMEZONE_POSIX, sizeof(c->timezone) - 1);
    strncpy(c->ntp_server, DEFAULT_NTP_SERVER, sizeof(c->ntp_server) - 1);
    c->dst_enabled = true;
    c->oled_brightness = DEFAULT_OLED_BRIGHTNESS;
    c->oled_timeout_sec = DEFAULT_OLED_TIMEOUT_SEC;
    c->sleep_timeout_sec = DEFAULT_SLEEP_TIMEOUT_SEC;
}

static void clamp_config(solari_config_t *c) {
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

    if (c->timezone[0] == '\0') {
        strncpy(c->timezone, DEFAULT_TIMEZONE_POSIX, sizeof(c->timezone) - 1);
    }
    if (c->ntp_server[0] == '\0') {
        strncpy(c->ntp_server, DEFAULT_NTP_SERVER, sizeof(c->ntp_server) - 1);
    }
    c->wifi_configured = (c->wifi_ssid[0] != '\0');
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
        size_t len = sizeof(s_cfg.wifi_ssid);
        nvs_get_str(h, "wifi_ssid", s_cfg.wifi_ssid, &len);

        len = sizeof(s_cfg.wifi_pass);
        nvs_get_str(h, "wifi_pass", s_cfg.wifi_pass, &len);

        len = sizeof(s_cfg.timezone);
        nvs_get_str(h, "tz", s_cfg.timezone, &len);

        len = sizeof(s_cfg.ntp_server);
        nvs_get_str(h, "ntp", s_cfg.ntp_server, &len);

        uint8_t u8 = 0;
        uint16_t u16 = 0;
        if (nvs_get_u8(h, "pulse_mode", &u8) == ESP_OK) s_cfg.pulse_mode = (pulse_mode_t)u8;
        if (nvs_get_u16(h, "pulse_ms", &u16) == ESP_OK) s_cfg.pulse_duration_ms = u16;
        if (nvs_get_u16(h, "dbl_gap", &u16) == ESP_OK) s_cfg.double_pulse_gap_ms = u16;
        if (nvs_get_u16(h, "min_int", &u16) == ESP_OK) s_cfg.min_pulse_interval_ms = u16;
        if (nvs_get_u16(h, "max_cat", &u16) == ESP_OK) s_cfg.max_catchup_minutes = u16;
        if (nvs_get_u8(h, "mot_en", &u8) == ESP_OK) s_cfg.motor_enabled = (u8 != 0);
        if (nvs_get_u8(h, "dst_en", &u8) == ESP_OK) s_cfg.dst_enabled = (u8 != 0);
        if (nvs_get_u8(h, "oled_br", &u8) == ESP_OK) s_cfg.oled_brightness = u8;
        if (nvs_get_u16(h, "oled_to", &u16) == ESP_OK) s_cfg.oled_timeout_sec = u16;
        if (nvs_get_u16(h, "slp_to", &u16) == ESP_OK) s_cfg.sleep_timeout_sec = u16;

        nvs_close(h);
    } else if (err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "nvs_open failed: %s", esp_err_to_name(err));
    }

    clamp_config(&s_cfg);
    ESP_LOGI(TAG, "Loaded config: wifi_cfg=%d ssid='%s' mode=%d pulse=%ums",
             s_cfg.wifi_configured, s_cfg.wifi_ssid, s_cfg.pulse_mode, s_cfg.pulse_duration_ms);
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

    nvs_set_str(h, "wifi_ssid", c->wifi_ssid);
    nvs_set_str(h, "wifi_pass", c->wifi_pass);
    nvs_set_str(h, "tz", c->timezone);
    nvs_set_str(h, "ntp", c->ntp_server);
    nvs_set_u8(h, "pulse_mode", (uint8_t)c->pulse_mode);
    nvs_set_u16(h, "pulse_ms", c->pulse_duration_ms);
    nvs_set_u16(h, "dbl_gap", c->double_pulse_gap_ms);
    nvs_set_u16(h, "min_int", c->min_pulse_interval_ms);
    nvs_set_u16(h, "max_cat", c->max_catchup_minutes);
    nvs_set_u8(h, "mot_en", c->motor_enabled ? 1 : 0);
    nvs_set_u8(h, "dst_en", c->dst_enabled ? 1 : 0);
    nvs_set_u8(h, "oled_br", c->oled_brightness);
    nvs_set_u16(h, "oled_to", c->oled_timeout_sec);
    nvs_set_u16(h, "slp_to", c->sleep_timeout_sec);

    err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t nvs_config_set(const solari_config_t *cfg) {
    if (!cfg) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    solari_config_t next = *cfg;
    clamp_config(&next);
    esp_err_t err = save_locked(&next);
    if (err == ESP_OK) {
        s_cfg = next;
    }
    xSemaphoreGive(s_cfg_mutex);
    return err;
}

esp_err_t nvs_config_set_wifi(const char *ssid, const char *pass) {
    if (!ssid) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_cfg_mutex, portMAX_DELAY);
    solari_config_t next = s_cfg;
    memset(next.wifi_ssid, 0, sizeof(next.wifi_ssid));
    memset(next.wifi_pass, 0, sizeof(next.wifi_pass));
    strncpy(next.wifi_ssid, ssid, sizeof(next.wifi_ssid) - 1);
    if (pass) {
        strncpy(next.wifi_pass, pass, sizeof(next.wifi_pass) - 1);
    }
    clamp_config(&next);
    esp_err_t err = save_locked(&next);
    if (err == ESP_OK) {
        s_cfg = next;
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
    xSemaphoreGive(s_cfg_mutex);
    return err;
}
