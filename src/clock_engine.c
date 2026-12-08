#include "clock_engine.h"
#include "nvs_config.h"
#include "motor_driver.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "clock_eng";

static clock_persisted_state_t s_state;
static SemaphoreHandle_t s_state_mutex = NULL;
static bool s_sntp_started = false;
static bool s_ntp_synced = false;
static int64_t s_last_auto_pulse_us = 0;
static int64_t s_last_ntp_sync_us = 0;
static char s_ntp_server_buf[64] = DEFAULT_NTP_SERVER;

static void sntp_sync_cb(struct timeval *tv) {
    (void)tv;
    s_ntp_synced = true;
    s_last_ntp_sync_us = esp_timer_get_time();
    ESP_LOGI(TAG, "NTP time synchronized");
}

void clock_engine_apply_timezone(const char *tz_posix) {
    solari_config_t cfg;
    nvs_config_get(&cfg);

    if (!tz_posix || tz_posix[0] == '\0') {
        tz_posix = DEFAULT_TIMEZONE_POSIX;
    }

    char effective_tz[64];
    strncpy(effective_tz, tz_posix, sizeof(effective_tz) - 1);
    effective_tz[sizeof(effective_tz) - 1] = '\0';

    if (!cfg.dst_enabled) {
        // Strip DST specification (e.g. "CET-1CEST,M3.5.0,M10.5.0/3" -> "CET-1")
        char *p = effective_tz;
        while (*p && ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))) p++;
        if (*p == '+' || *p == '-') p++;
        while (*p && ((*p >= '0' && *p <= '9') || *p == ':')) p++;
        *p = '\0';
    }

    setenv("TZ", effective_tz, 1);
    tzset();
    ESP_LOGI(TAG, "Timezone set to: %s (dst_enabled=%d)", effective_tz, cfg.dst_enabled);
}

void clock_engine_start_sntp(void) {
    solari_config_t cfg;
    nvs_config_get(&cfg);
    clock_engine_apply_timezone(cfg.timezone);

    if (s_sntp_started) {
        esp_netif_sntp_deinit();
        s_sntp_started = false;
    }

    // IMPORTANT: lwIP SNTP keeps the pointer to the server name string without copying it!
    strncpy(s_ntp_server_buf, cfg.ntp_server, sizeof(s_ntp_server_buf) - 1);
    s_ntp_server_buf[sizeof(s_ntp_server_buf) - 1] = '\0';

    esp_sntp_config_t sntp_cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(s_ntp_server_buf);
    sntp_cfg.sync_cb = sntp_sync_cb;
    if (esp_netif_sntp_init(&sntp_cfg) == ESP_OK) {
        s_sntp_started = true;
        ESP_LOGI(TAG, "SNTP started with server: %s", s_ntp_server_buf);
    } else {
        ESP_LOGE(TAG, "Failed to initialize SNTP");
    }
}

static bool get_local_now(struct tm *out_tm, time_t *out_epoch) {
    time_t now = 0;
    time(&now);
    if (out_epoch) *out_epoch = now;
    if (now < MIN_VALID_EPOCH) {
        return false;
    }
    s_ntp_synced = true;
    localtime_r(&now, out_tm);
    return true;
}

static void execute_pulse_and_persist(const solari_config_t *cfg, bool advance_minute, time_t now_epoch) {
    int8_t pol = (s_state.next_polarity >= 0) ? 1 : -1;

    if (cfg->pulse_mode == PULSE_MODE_SINGLE) {
        motor_driver_pulse_single(pol, cfg->pulse_duration_ms);
        s_state.next_polarity = (pol > 0) ? -1 : 1;
    } else {
        motor_driver_pulse_double(cfg->pulse_duration_ms, cfg->double_pulse_gap_ms);
    }

    if (advance_minute && (s_state.flags & JOURNAL_FLAG_VALID)) {
        s_state.clock_minute = (uint16_t)((s_state.clock_minute + 1) % 1440);
    }
    s_state.flags &= (uint8_t)~JOURNAL_FLAG_PAUSED_NEXT_DAY;
    s_state.total_pulses++;
    s_state.last_pulse_epoch = (int64_t)now_epoch;

    flash_journal_append(&s_state);
}

void clock_engine_step_if_due(void) {
    solari_config_t cfg;
    nvs_config_get(&cfg);

    struct tm tm_now;
    time_t now_epoch = 0;
    if (!get_local_now(&tm_now, &now_epoch)) return;
    if (!cfg.motor_enabled) return;

    flash_journal_stats_t jstats;
    flash_journal_get_stats(&jstats);
    if (!jstats.healthy) return;

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    if (!(s_state.flags & JOURNAL_FLAG_VALID) || s_state.clock_minute >= 1440) {
        xSemaphoreGive(s_state_mutex);
        return;
    }

    int now_min = tm_now.tm_hour * 60 + tm_now.tm_min;
    int fwd = (now_min - (int)s_state.clock_minute + 1440) % 1440;

    if (fwd == 0) {
        if (s_state.flags & JOURNAL_FLAG_PAUSED_NEXT_DAY) {
            s_state.flags &= (uint8_t)~JOURNAL_FLAG_PAUSED_NEXT_DAY;
            flash_journal_append(&s_state);
        }
        xSemaphoreGive(s_state_mutex);
        return;
    }

    if (cfg.max_catchup_minutes > 0 && fwd > (int)cfg.max_catchup_minutes) {
        if (!(s_state.flags & JOURNAL_FLAG_PAUSED_NEXT_DAY)) {
            int signed_diff = (fwd <= 720) ? -fwd : (1440 - fwd);
            ESP_LOGW(TAG, "Clock offset %+d min (fwd=%d > max %u) -> waiting for alignment",
                     signed_diff, fwd, cfg.max_catchup_minutes);
            s_state.flags |= JOURNAL_FLAG_PAUSED_NEXT_DAY;
            flash_journal_append(&s_state);
        }
        xSemaphoreGive(s_state_mutex);
        return;
    }

    int64_t now_us = esp_timer_get_time();
    int64_t min_interval_us = (int64_t)cfg.min_pulse_interval_ms * 1000LL;
    if (s_last_auto_pulse_us == 0 || (now_us - s_last_auto_pulse_us) >= min_interval_us) {
        execute_pulse_and_persist(&cfg, true, now_epoch);
        s_last_auto_pulse_us = esp_timer_get_time();
    }

    xSemaphoreGive(s_state_mutex);
}

int clock_engine_seconds_to_next_minute(void) {
    struct tm tm_now;
    if (!get_local_now(&tm_now, NULL)) return 30;
    int rem = 60 - tm_now.tm_sec;
    if (rem < 2) rem = 2;
    if (rem > 60) rem = 60;
    return rem;
}

bool clock_engine_needs_ntp_resync(void) {
    if (!s_ntp_synced || s_last_ntp_sync_us == 0) return true;
    int64_t elapsed_s = (esp_timer_get_time() - s_last_ntp_sync_us) / 1000000LL;
    return (elapsed_s >= 6 * 3600); // Resync NTP every 6 hours
}

static void clock_engine_task(void *arg) {
    (void)arg;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(500));
        clock_engine_step_if_due();
    }
}

esp_err_t clock_engine_init(void) {
    if (!s_state_mutex) {
        s_state_mutex = xSemaphoreCreateMutex();
    }

    solari_config_t cfg;
    nvs_config_get(&cfg);
    clock_engine_apply_timezone(cfg.timezone);

    esp_err_t err = flash_journal_init(&s_state);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Flash journal init failed: %s", esp_err_to_name(err));
    }

    xTaskCreate(clock_engine_task, "clock_eng", 4096, NULL, 5, NULL);
    return err;
}

esp_err_t clock_engine_manual_pulse(void) {
    solari_config_t cfg;
    nvs_config_get(&cfg);
    time_t now_epoch = 0;
    time(&now_epoch);

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    execute_pulse_and_persist(&cfg, true, now_epoch);
    s_last_auto_pulse_us = esp_timer_get_time();
    xSemaphoreGive(s_state_mutex);
    return ESP_OK;
}

esp_err_t clock_engine_flip_polarity(void) {
    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    s_state.next_polarity = (s_state.next_polarity >= 0) ? -1 : 1;
    esp_err_t err = flash_journal_append(&s_state);
    xSemaphoreGive(s_state_mutex);
    return err;
}

esp_err_t clock_engine_set_physical_time(int hour, int minute) {
    if (hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return ESP_ERR_INVALID_ARG;
    }
    time_t now_epoch = 0;
    time(&now_epoch);

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    s_state.clock_minute = (uint16_t)(hour * 60 + minute);
    s_state.flags |= JOURNAL_FLAG_VALID;
    s_state.flags &= (uint8_t)~JOURNAL_FLAG_PAUSED_NEXT_DAY;
    s_state.last_pulse_epoch = (int64_t)now_epoch;
    esp_err_t err = flash_journal_append(&s_state);
    xSemaphoreGive(s_state_mutex);
    return err;
}

esp_err_t clock_engine_align_to_ntp(void) {
    struct tm tm_now;
    time_t now_epoch = 0;
    if (!get_local_now(&tm_now, &now_epoch)) {
        return ESP_ERR_INVALID_STATE;
    }
    return clock_engine_set_physical_time(tm_now.tm_hour, tm_now.tm_min);
}

void clock_engine_get_status(clock_status_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));

    solari_config_t cfg;
    nvs_config_get(&cfg);
    flash_journal_get_stats(&out->journal);

    struct tm tm_now;
    time_t now_epoch = 0;
    bool has_time = get_local_now(&tm_now, &now_epoch);

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    out->ntp_synced = has_time;
    out->clock_valid = ((s_state.flags & JOURNAL_FLAG_VALID) != 0) && (s_state.clock_minute < 1440);
    out->paused_till_next_day = (s_state.flags & JOURNAL_FLAG_PAUSED_NEXT_DAY) != 0;
    out->motor_enabled = cfg.motor_enabled;
    out->pulse_mode = cfg.pulse_mode;
    out->next_polarity = (s_state.next_polarity >= 0) ? 1 : -1;
    out->total_pulses = s_state.total_pulses;
    out->last_pulse_epoch = s_state.last_pulse_epoch;

    if (out->clock_valid) {
        out->clock_hour = s_state.clock_minute / 60;
        out->clock_minute = s_state.clock_minute % 60;
    } else {
        out->clock_hour = -1;
        out->clock_minute = -1;
    }

    int fwd = 0;
    if (has_time) {
        out->now_hour = tm_now.tm_hour;
        out->now_minute = tm_now.tm_min;
        out->now_second = tm_now.tm_sec;
        out->is_dst = (tm_now.tm_isdst > 0);
        if (out->clock_valid) {
            int now_min = tm_now.tm_hour * 60 + tm_now.tm_min;
            fwd = (now_min - (int)s_state.clock_minute + 1440) % 1440;
            // Signed offset: negative = clock behind real time (needs pulses),
            // positive = clock ahead of real time (e.g. +1 min or Autumn DST +60 min -> waits)
            out->diff_minutes = (fwd <= 720) ? -fwd : (1440 - fwd);
        }
    } else {
        out->now_hour = -1;
        out->now_minute = -1;
        out->now_second = -1;
    }

    if (!out->journal.healthy) {
        out->run_state = CLOCK_STATE_FLASH_ERROR;
    } else if (!out->clock_valid) {
        out->run_state = CLOCK_STATE_NEEDS_TIME_SET;
    } else if (!has_time) {
        out->run_state = CLOCK_STATE_WAITING_NTP;
    } else if (!cfg.motor_enabled) {
        out->run_state = CLOCK_STATE_DISABLED;
    } else if (out->diff_minutes > 0) {
        out->run_state = CLOCK_STATE_AHEAD_WAITING;
    } else if (out->paused_till_next_day) {
        out->run_state = CLOCK_STATE_PAUSED_NEXT_DAY;
    } else if (out->diff_minutes < 0) {
        out->run_state = CLOCK_STATE_CATCHING_UP;
    } else {
        out->run_state = CLOCK_STATE_OK;
    }

    xSemaphoreGive(s_state_mutex);
}
