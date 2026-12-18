#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

esp_err_t motor_driver_init(void);
void motor_driver_pulse_single(int8_t polarity, uint16_t duration_ms, uint8_t duty_pct);
void motor_driver_pulse_double(uint16_t duration_ms, uint16_t gap_ms, uint8_t duty_pct);
void motor_driver_set_led(bool on);
void motor_driver_set_leds_disabled(bool disabled);
