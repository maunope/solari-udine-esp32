#include "clock_engine.h"
#include "nvs_config.h"
#include "motor_driver.h"
#include "web_server.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/time.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_attr.h"
#include "esp_rom_sys.h"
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
static int64_t s_auto_pulse_not_before_us = 0;
static int64_t s_offline_next_pulse_us = 0;
static bool s_brownout_halted = false;
static char s_reset_reason_label[20] = "UNKNOWN";
static char s_ntp_server_buf[64] = DEFAULT_NTP_SERVER;

#define PULSE_GUARD_MAGIC 0x534F4C42U  // "SOLB"
#define OFFLINE_PERIOD_US 60000000LL   // 60.000 s anchored on 40 MHz crystal

typedef struct {
    uint32_t magic;
    uint32_t pulse_in_progress;
    uint32_t consec_failures;
    uint32_t checksum;
} pulse_guard_rtc_t;

static RTC_NOINIT_ATTR pulse_guard_rtc_t s_guard;

static void guard_write(uint32_t in_prog, uint32_t failures) {
    s_guard.magic = PULSE_GUARD_MAGIC;
    s_guard.pulse_in_progress = in_prog;
    s_guard.consec_failures = failures;
    s_guard.checksum = PULSE_GUARD_MAGIC ^ in_prog ^ failures;
}

static bool guard_valid(void) {
    return (s_guard.magic == PULSE_GUARD_MAGIC) &&
           (s_guard.checksum == (s_guard.magic ^ s_guard.pulse_in_progress ^ s_guard.consec_failures));
}

static const char *reset_reason_str(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON:   return "POWERON";
        case ESP_RST_EXT:       return "EXT";
        case ESP_RST_SW:        return "SW";
        case ESP_RST_PANIC:     return "PANIC";
        case ESP_RST_INT_WDT:   return "INT_WDT";
        case ESP_RST_TASK_WDT:  return "TASK_WDT";
        case ESP_RST_WDT:       return "WDT";
        case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
        case ESP_RST_BROWNOUT:  return "BROWNOUT";
        case ESP_RST_USB:       return "USB";
        default:                return "OTHER";
    }
}

static void sntp_sync_cb(struct timeval *tv) {
    (void)tv;
    s_ntp_synced = true;
    s_last_ntp_sync_us = esp_timer_get_time();
    ESP_LOGI(TAG, "NTP time synchronized");
}

static void apply_timezone_internal(const char *tz_posix, bool dst_enabled) {
    if (!tz_posix || tz_posix[0] == '\0') {
        tz_posix = DEFAULT_TIMEZONE_POSIX;
    }

    char effective_tz[64];
    strncpy(effective_tz, tz_posix, sizeof(effective_tz) - 1);
    effective_tz[sizeof(effective_tz) - 1] = '\0';

    if (!dst_enabled) {
        // Strip DST specification (e.g. "CET-1CEST,M3.5.0,M10.5.0/3" -> "CET-1")
        char *p = effective_tz;
        while (*p && ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))) p++;
        if (*p == '+' || *p == '-') p++;
        while (*p && ((*p >= '0' && *p <= '9') || *p == ':')) p++;
        *p = '\0';
    }

    setenv("TZ", effective_tz, 1);
    tzset();
    ESP_LOGI(TAG, "Timezone set to: %s (dst_enabled=%d)", effective_tz, dst_enabled);
}

void clock_engine_apply_timezone(const char *tz_posix) {
    solari_config_t cfg;
    nvs_config_get(&cfg);
    apply_timezone_internal(tz_posix, cfg.dst_enabled);
}

void clock_engine_start_sntp(void) {
    solari_config_t cfg;
    nvs_config_get(&cfg);
    apply_timezone_internal(cfg.timezone, cfg.dst_enabled);

    if (cfg.offline_mode) {
        ESP_LOGI(TAG, "Offline mode active; skipping SNTP");
        return;
    }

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
        uint32_t interval_ms = cfg.unison_mode ? 900000U : 1800000U;
        esp_sntp_set_sync_interval(interval_ms);
        ESP_LOGI(TAG, "SNTP started with server: %s (interval %lu min%s)",
                 s_ntp_server_buf, (unsigned long)(interval_ms / 60000U),
                 cfg.unison_mode ? ", unison" : "");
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

    // Persist state BEFORE energizing the coil:
    // 1) Flash is written while 3.3 V is completely stable (never during post-pulse sag).
    // 2) If a brownout resets the chip mid-pulse, the minute and polarity are already recorded,
    //    preventing infinite retries on the same minute (while the brownout guard still catches it).
    if (cfg->pulse_mode == PULSE_MODE_SINGLE) {
        s_state.next_polarity = (pol > 0) ? -1 : 1;
    }
    if (advance_minute && (s_state.flags & JOURNAL_FLAG_VALID)) {
        s_state.clock_minute = (uint16_t)((s_state.clock_minute + 1) % 1440);
    }
    s_state.flags &= (uint8_t)~JOURNAL_FLAG_PAUSED_NEXT_DAY;
    s_state.total_pulses++;
    s_state.last_pulse_epoch = (int64_t)now_epoch;
    flash_journal_append(&s_state);

    uint32_t prev_fail = guard_valid() ? s_guard.consec_failures : 0;
    guard_write(1, prev_fail);

    if (cfg->pulse_mode == PULSE_MODE_SINGLE) {
        motor_driver_pulse_single(pol, cfg->pulse_duration_ms, cfg->pulse_pwm_pct);
    } else {
        motor_driver_pulse_double(cfg->pulse_duration_ms, cfg->double_pulse_gap_ms, cfg->pulse_pwm_pct);
    }

    // Survived pulse without brownout/reset -> clear consecutive failure streak
    // (persisted brownout_count warning stays visible until acknowledged by the user)
    guard_write(0, 0);
    s_brownout_halted = false;
}

void clock_engine_step_if_due(void) {
    if (web_server_is_ota_in_progress()) return;

    solari_config_t cfg;
    nvs_config_get(&cfg);
    if (!cfg.motor_enabled) return;

    flash_journal_stats_t jstats;
    flash_journal_get_stats(&jstats);
    if (!jstats.healthy) return;

    int64_t now_us = esp_timer_get_time();

    if (cfg.offline_mode) {
        xSemaphoreTake(s_state_mutex, portMAX_DELAY);
        if (s_brownout_halted || now_us < s_auto_pulse_not_before_us) {
            xSemaphoreGive(s_state_mutex);
            return;
        }
        if (s_offline_next_pulse_us == 0) {
            s_offline_next_pulse_us = now_us + OFFLINE_PERIOD_US;
        }
        if (now_us >= s_offline_next_pulse_us) {
            // If resumed after a long pause, avoid firing a surprise immediate pulse
            if (now_us - s_offline_next_pulse_us > 5000000LL) {
                s_offline_next_pulse_us = now_us + OFFLINE_PERIOD_US;
            } else {
                // Anchor to exact 60.000 s increments so poll/pulse duration never adds drift
                s_offline_next_pulse_us += OFFLINE_PERIOD_US;
                if (s_offline_next_pulse_us <= now_us) {
                    s_offline_next_pulse_us = now_us + OFFLINE_PERIOD_US;
                }
                time_t now_epoch = 0;
                time(&now_epoch);
                execute_pulse_and_persist(&cfg, true, now_epoch);
                s_last_auto_pulse_us = esp_timer_get_time();
            }
        }
        xSemaphoreGive(s_state_mutex);
        return;
    }

    struct tm tm_now;
    time_t now_epoch = 0;
    if (!get_local_now(&tm_now, &now_epoch)) return;

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    if (s_brownout_halted || now_us < s_auto_pulse_not_before_us) {
        xSemaphoreGive(s_state_mutex);
        return;
    }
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

    int64_t min_interval_us = (int64_t)cfg.min_pulse_interval_ms * 1000LL;
    if (fwd == 1 && cfg.pulse_offset_ms > 0) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        int64_t ms_into_min = (int64_t)(tv.tv_sec % 60) * 1000LL + (int64_t)(tv.tv_usec / 1000LL);
        if (ms_into_min < (int64_t)cfg.pulse_offset_ms) {
            xSemaphoreGive(s_state_mutex);
            return;
        }
    }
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
    solari_config_t cfg;
    nvs_config_get(&cfg);
    if (cfg.offline_mode) return false;
    if (!s_ntp_synced || s_last_ntp_sync_us == 0) return true;
    int64_t elapsed_s = (esp_timer_get_time() - s_last_ntp_sync_us) / 1000000LL;
    return (elapsed_s >= 6 * 3600); // Resync NTP every 6 hours
}

static void clock_engine_task(void *arg) {
    (void)arg;
    while (1) {
        clock_engine_step_if_due();

        solari_config_t cfg;
        nvs_config_get(&cfg);
        if (!cfg.offline_mode && s_ntp_synced && !web_server_is_ota_in_progress()) {
            struct timeval tv;
            gettimeofday(&tv, NULL);
            if (tv.tv_sec >= MIN_VALID_EPOCH) {
                int64_t target_us = (int64_t)cfg.pulse_offset_ms * 1000LL;
                int64_t us_into_min = (int64_t)(tv.tv_sec % 60) * 1000000LL + (int64_t)tv.tv_usec;
                int64_t rem_us = (us_into_min < target_us)
                    ? (target_us - us_into_min)
                    : (60000000LL - us_into_min + target_us);
                if (rem_us > 600000LL) {
                    vTaskDelay(pdMS_TO_TICKS(500));
                } else if (rem_us > 25000LL) {
                    uint32_t wait_ms = (uint32_t)((rem_us - 12000LL) / 1000LL);
                    if (wait_ms < 10) wait_ms = 10;
                    vTaskDelay(pdMS_TO_TICKS(wait_ms));
                } else {
                    if (rem_us > 10000LL) {
                        vTaskDelay(1);
                        gettimeofday(&tv, NULL);
                        us_into_min = (int64_t)(tv.tv_sec % 60) * 1000000LL + (int64_t)tv.tv_usec;
                        rem_us = (us_into_min < target_us)
                            ? (target_us - us_into_min)
                            : (60000000LL - us_into_min + target_us);
                    }
                    if (rem_us > 0 && rem_us <= 15000LL) {
                        esp_rom_delay_us((uint32_t)(rem_us + 500LL));
                    } else if (rem_us > 15000LL) {
                        vTaskDelay(1);
                    }
                }
                continue;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(500));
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

    // Evaluate brownout / mid-pulse reset guard (on ESP32-C3 BOD often reports RTC_SW_SYS_RST)
    esp_reset_reason_t reason = esp_reset_reason();
    strncpy(s_reset_reason_label, reset_reason_str(reason), sizeof(s_reset_reason_label) - 1);
    s_reset_reason_label[sizeof(s_reset_reason_label) - 1] = '\0';
    ESP_LOGI(TAG, "Reset reason: %s (%d)", s_reset_reason_label, (int)reason);
    int64_t boot_us = esp_timer_get_time();
    s_auto_pulse_not_before_us = boot_us + (int64_t)BOOT_PULSE_DELAY_MS * 1000LL;

    if (reason == ESP_RST_POWERON || !guard_valid()) {
        guard_write(0, 0);
        s_brownout_halted = false;
    } else {
        bool died_mid_pulse = (s_guard.pulse_in_progress != 0) && (reason != ESP_RST_USB);
        bool is_bod = (reason == ESP_RST_BROWNOUT);
        uint32_t fails = s_guard.consec_failures;
        if (died_mid_pulse || is_bod) {
            fails++;
            uint32_t new_cnt = cfg.brownout_count + 1;
            nvs_config_set_brownout_count(new_cnt);
            if (died_mid_pulse) {
                strncpy(s_reset_reason_label, "MID_PULSE_BOD", sizeof(s_reset_reason_label) - 1);
            }
            ESP_LOGE(TAG, "Detected %s reset (consec=%lu total=%lu)",
                     died_mid_pulse ? "mid-pulse" : "brownout",
                     (unsigned long)fails, (unsigned long)new_cnt);
        }
        guard_write(0, fails);
        if (fails >= BROWNOUT_HALT_THRESHOLD) {
            s_brownout_halted = true;
            ESP_LOGE(TAG, "Brownout halt engaged after %lu consecutive failures; auto pulses paused",
                     (unsigned long)fails);
        } else if (fails > 0) {
            s_auto_pulse_not_before_us = boot_us + (int64_t)BROWNOUT_RETRY_DELAY_MS * 1000LL;
            ESP_LOGW(TAG, "Delaying next auto pulse by %d ms for power recovery", BROWNOUT_RETRY_DELAY_MS);
        }
    }

    if (cfg.offline_mode) {
        s_offline_next_pulse_us = boot_us + OFFLINE_PERIOD_US;
        ESP_LOGI(TAG, "Offline pulse-only mode enabled (1 pulse every 60s via 40MHz crystal)");
    }

    xTaskCreate(clock_engine_task, "clock_eng", 4096, NULL, 5, NULL);
    return err;
}

void clock_engine_clear_brownout(void) {
    if (!s_state_mutex) return;
    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    if (s_brownout_halted || (guard_valid() && s_guard.consec_failures > 0)) {
        ESP_LOGI(TAG, "Brownout halt cleared by user");
    }
    guard_write(0, 0);
    s_brownout_halted = false;
    xSemaphoreGive(s_state_mutex);
    nvs_config_set_brownout_count(0);
}

esp_err_t clock_engine_manual_pulse(void) {
    solari_config_t cfg;
    nvs_config_get(&cfg);
    time_t now_epoch = 0;
    time(&now_epoch);

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    execute_pulse_and_persist(&cfg, true, now_epoch);
    s_last_auto_pulse_us = esp_timer_get_time();
    if (cfg.offline_mode) {
        s_offline_next_pulse_us = s_last_auto_pulse_us + OFFLINE_PERIOD_US;
    }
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
    solari_config_t cfg;
    nvs_config_get(&cfg);
    if (cfg.offline_mode) {
        return ESP_ERR_INVALID_STATE;
    }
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
    bool has_time = (!cfg.offline_mode) && get_local_now(&tm_now, &now_epoch);

    xSemaphoreTake(s_state_mutex, portMAX_DELAY);
    out->ntp_synced = has_time;
    out->offline_mode = cfg.offline_mode;
    out->brownout_halted = s_brownout_halted;
    out->consec_pulse_resets = guard_valid() ? s_guard.consec_failures : 0;
    out->brownout_count = cfg.brownout_count;
    strncpy(out->reset_reason, s_reset_reason_label, sizeof(out->reset_reason) - 1);
    out->reset_reason[sizeof(out->reset_reason) - 1] = '\0';
    strncpy(out->clock_name, cfg.clock_name, sizeof(out->clock_name) - 1);
    out->clock_name[sizeof(out->clock_name) - 1] = '\0';
    out->next_pulse_sec = -1;
    if (cfg.offline_mode && cfg.motor_enabled && !s_brownout_halted && s_offline_next_pulse_us > 0) {
        int64_t rem_us = s_offline_next_pulse_us - esp_timer_get_time();
        if (rem_us < 0) rem_us = 0;
        if (rem_us > OFFLINE_PERIOD_US) rem_us = OFFLINE_PERIOD_US;
        out->next_pulse_sec = (int)((rem_us + 999999LL) / 1000000LL);
    }
    out->clock_valid = ((s_state.flags & JOURNAL_FLAG_VALID) != 0) && (s_state.clock_minute < 1440);
    out->paused_till_next_day = (s_state.flags & JOURNAL_FLAG_PAUSED_NEXT_DAY) != 0;
    out->motor_enabled = cfg.motor_enabled;
    out->pulse_mode = cfg.pulse_mode;
    out->pulse_pwm_pct = cfg.pulse_pwm_pct;
    out->unison_mode = cfg.unison_mode;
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
    } else if (s_brownout_halted) {
        out->run_state = CLOCK_STATE_BROWNOUT_HALT;
    } else if (cfg.offline_mode) {
        out->run_state = cfg.motor_enabled ? CLOCK_STATE_OFFLINE_OK : CLOCK_STATE_DISABLED;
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
