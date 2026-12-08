#include "flash_journal.h"

#include <string.h>
#include <stdlib.h>
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_log.h"

static const char *TAG = "journal";

#define JOURNAL_MAGIC           0x534F4C31UL  // "SOL1"
#define FLASH_SECTOR_SIZE       4096U
#define JOURNAL_RECORD_SIZE     32U
#define SLOTS_PER_SECTOR        (FLASH_SECTOR_SIZE / JOURNAL_RECORD_SIZE)

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint32_t seq;
    uint16_t clock_minute;
    int8_t   next_polarity;
    uint8_t  flags;
    int64_t  last_pulse_epoch;
    uint32_t total_pulses;
    uint32_t reserved;
    uint32_t crc32;
} journal_record_t;

_Static_assert(sizeof(journal_record_t) == JOURNAL_RECORD_SIZE, "journal_record_t must be 32 bytes");

static const esp_partition_t *s_part = NULL;
static uint32_t s_total_sectors = 0;
static uint32_t s_total_slots = 0;
static uint32_t s_next_slot = 0;
static uint32_t s_last_seq = 0;
static bool s_healthy = false;

static uint32_t compute_crc(const journal_record_t *rec) {
    return esp_rom_crc32_le(0, (const uint8_t *)rec, sizeof(journal_record_t) - sizeof(uint32_t));
}

static bool is_valid_record(const journal_record_t *rec) {
    if (rec->magic != JOURNAL_MAGIC) return false;
    if (rec->seq == 0 || rec->seq == 0xFFFFFFFFUL) return false;
    return (compute_crc(rec) == rec->crc32);
}

static bool is_buffer_erased(const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (buf[i] != 0xFF) return false;
    }
    return true;
}

esp_err_t flash_journal_init(clock_persisted_state_t *out_state) {
    if (!out_state) return ESP_ERR_INVALID_ARG;

    memset(out_state, 0, sizeof(*out_state));
    out_state->clock_minute = 0xFFFF;
    out_state->next_polarity = 1;
    out_state->flags = 0;

    s_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "clock_state");
    if (!s_part) {
        ESP_LOGE(TAG, "Partition 'clock_state' not found!");
        s_healthy = false;
        return ESP_ERR_NOT_FOUND;
    }

    s_total_sectors = s_part->size / FLASH_SECTOR_SIZE;
    s_total_slots = s_total_sectors * SLOTS_PER_SECTOR;

    uint8_t *sector_buf = malloc(FLASH_SECTOR_SIZE);
    if (!sector_buf) {
        s_healthy = false;
        return ESP_ERR_NO_MEM;
    }

    uint32_t best_seq = 0;
    uint32_t best_slot = 0;
    journal_record_t best_rec;
    bool found = false;

    for (uint32_t sec = 0; sec < s_total_sectors; sec++) {
        esp_err_t err = esp_partition_read(s_part, sec * FLASH_SECTOR_SIZE, sector_buf, FLASH_SECTOR_SIZE);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Flash read error at sector %lu: %s", (unsigned long)sec, esp_err_to_name(err));
            free(sector_buf);
            s_healthy = false;
            return err;
        }
        const journal_record_t *recs = (const journal_record_t *)sector_buf;
        for (uint32_t i = 0; i < SLOTS_PER_SECTOR; i++) {
            if (is_valid_record(&recs[i])) {
                if (!found || recs[i].seq > best_seq) {
                    found = true;
                    best_seq = recs[i].seq;
                    best_slot = sec * SLOTS_PER_SECTOR + i;
                    best_rec = recs[i];
                }
            }
        }
    }

    free(sector_buf);

    if (found) {
        out_state->clock_minute = best_rec.clock_minute;
        out_state->next_polarity = (best_rec.next_polarity >= 0) ? 1 : -1;
        out_state->flags = best_rec.flags;
        out_state->last_pulse_epoch = best_rec.last_pulse_epoch;
        out_state->total_pulses = best_rec.total_pulses;

        s_last_seq = best_seq;
        s_next_slot = (best_slot + 1) % s_total_slots;
        ESP_LOGI(TAG, "Recovered state: seq=%lu slot=%lu/%lu min=%u pol=%d flags=0x%02x",
                 (unsigned long)s_last_seq, (unsigned long)best_slot, (unsigned long)s_total_slots,
                 out_state->clock_minute, out_state->next_polarity, out_state->flags);
    } else {
        s_last_seq = 0;
        s_next_slot = 0;
        ESP_LOGI(TAG, "No valid journal record found (fresh flash, %lu slots across %lu sectors)",
                 (unsigned long)s_total_slots, (unsigned long)s_total_sectors);
    }

    s_healthy = true;
    return ESP_OK;
}

esp_err_t flash_journal_append(const clock_persisted_state_t *state) {
    if (!s_part || !s_healthy || !state) return ESP_ERR_INVALID_STATE;

    uint32_t offset = s_next_slot * JOURNAL_RECORD_SIZE;
    uint32_t sector_idx = s_next_slot / SLOTS_PER_SECTOR;
    uint32_t slot_in_sector = s_next_slot % SLOTS_PER_SECTOR;

    // Check if the target slot is erased; if starting a new sector (or dirty slot), erase that sector first.
    // Because the previous record lives in the previous sector (when slot_in_sector == 0),
    // power loss during erase still preserves the last valid state!
    uint8_t check_buf[JOURNAL_RECORD_SIZE];
    esp_err_t err = esp_partition_read(s_part, offset, check_buf, sizeof(check_buf));
    if (err != ESP_OK) {
        s_healthy = false;
        return err;
    }

    if (!is_buffer_erased(check_buf, sizeof(check_buf))) {
        if (slot_in_sector != 0) {
            // Unexpected dirty slot mid-sector -> advance to next clean sector boundary
            sector_idx = (sector_idx + 1) % s_total_sectors;
            s_next_slot = sector_idx * SLOTS_PER_SECTOR;
            offset = s_next_slot * JOURNAL_RECORD_SIZE;
        }
        ESP_LOGD(TAG, "Erasing journal sector %lu", (unsigned long)sector_idx);
        err = esp_partition_erase_range(s_part, sector_idx * FLASH_SECTOR_SIZE, FLASH_SECTOR_SIZE);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Sector erase failed: %s", esp_err_to_name(err));
            s_healthy = false;
            return err;
        }
    }

    journal_record_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.magic = JOURNAL_MAGIC;
    rec.seq = s_last_seq + 1;
    rec.clock_minute = state->clock_minute;
    rec.next_polarity = (state->next_polarity >= 0) ? 1 : -1;
    rec.flags = state->flags;
    rec.last_pulse_epoch = state->last_pulse_epoch;
    rec.total_pulses = state->total_pulses;
    rec.reserved = 0;
    rec.crc32 = compute_crc(&rec);

    err = esp_partition_write(s_part, offset, &rec, sizeof(rec));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Flash write failed at offset 0x%lx: %s", (unsigned long)offset, esp_err_to_name(err));
        s_healthy = false;
        return err;
    }

    s_last_seq = rec.seq;
    s_next_slot = (s_next_slot + 1) % s_total_slots;
    return ESP_OK;
}

esp_err_t flash_journal_erase_all(void) {
    if (!s_part) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_partition_erase_range(s_part, 0, s_part->size);
    if (err == ESP_OK) {
        s_last_seq = 0;
        s_next_slot = 0;
        s_healthy = true;
    }
    return err;
}

void flash_journal_get_stats(flash_journal_stats_t *out_stats) {
    if (!out_stats) return;
    out_stats->healthy = s_healthy;
    out_stats->seq = s_last_seq;
    out_stats->total_sectors = s_total_sectors;
    out_stats->total_slots = s_total_slots;
    uint32_t last_slot = (s_next_slot == 0 && s_total_slots > 0) ? (s_total_slots - 1) : (s_next_slot > 0 ? s_next_slot - 1 : 0);
    out_stats->current_slot = last_slot;
    out_stats->current_sector = (s_total_slots > 0) ? (last_slot / SLOTS_PER_SECTOR) : 0;
    out_stats->estimated_erases_per_sector = (s_total_slots > 0) ? (s_last_seq / s_total_slots) : 0;
}
