#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#define JOURNAL_FLAG_VALID              (1U << 0)
#define JOURNAL_FLAG_PAUSED_NEXT_DAY    (1U << 1)

typedef struct {
    uint16_t clock_minute;      // 0..1439 (HH*60 + MM), 0xFFFF = unset
    int8_t next_polarity;       // +1 or -1
    uint8_t flags;              // JOURNAL_FLAG_*
    int64_t last_pulse_epoch;   // Unix timestamp of last pulse/sync
    uint32_t total_pulses;      // Lifetime pulse count
} clock_persisted_state_t;

typedef struct {
    bool healthy;
    uint32_t seq;
    uint32_t current_sector;
    uint32_t current_slot;
    uint32_t total_sectors;
    uint32_t total_slots;
    uint32_t estimated_erases_per_sector;
} flash_journal_stats_t;

esp_err_t flash_journal_init(clock_persisted_state_t *out_state);
esp_err_t flash_journal_append(const clock_persisted_state_t *state);
esp_err_t flash_journal_erase_all(void);
void flash_journal_get_stats(flash_journal_stats_t *out_stats);
