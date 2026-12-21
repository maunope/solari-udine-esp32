#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "flash_journal.h"
#include "app_config.h"

typedef enum {
    CLOCK_STATE_OK = 0,
    CLOCK_STATE_OFFLINE_OK,
    CLOCK_STATE_NEEDS_TIME_SET,
    CLOCK_STATE_WAITING_NTP,
    CLOCK_STATE_CATCHING_UP,
    CLOCK_STATE_AHEAD_WAITING,
    CLOCK_STATE_PAUSED_NEXT_DAY,
    CLOCK_STATE_DISABLED,
    CLOCK_STATE_BROWNOUT_HALT,
    CLOCK_STATE_FLASH_ERROR
} clock_run_state_t;

typedef struct {
    clock_run_state_t run_state;
    bool ntp_synced;
    bool offline_mode;
    bool brownout_halted;
    uint32_t consec_pulse_resets;
    uint32_t brownout_count;
    char reset_reason[20];
    char clock_name[33];
    int next_pulse_sec;
    bool clock_valid;
    bool motor_enabled;
    bool is_dst;
    bool paused_till_next_day;
    pulse_mode_t pulse_mode;
    uint8_t pulse_pwm_pct;
    bool unison_mode;

    int now_hour;
    int now_minute;
    int now_second;
    int clock_hour;
    int clock_minute;
    int diff_minutes;

    int8_t next_polarity;
    uint32_t total_pulses;
    int64_t last_pulse_epoch;
    flash_journal_stats_t journal;
} clock_status_t;

esp_err_t clock_engine_init(void);
void clock_engine_start_sntp(void);
void clock_engine_apply_timezone(const char *tz_posix);
void clock_engine_get_status(clock_status_t *out);

esp_err_t clock_engine_manual_pulse(void);
esp_err_t clock_engine_flip_polarity(void);
esp_err_t clock_engine_set_physical_time(int hour, int minute);
esp_err_t clock_engine_align_to_ntp(void);
void clock_engine_clear_brownout(void);
void clock_engine_step_if_due(void);
int clock_engine_seconds_to_next_minute(void);
bool clock_engine_needs_ntp_resync(void);
