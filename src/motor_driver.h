#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

esp_err_t motor_driver_init(void);
void motor_driver_pulse_single(int8_t polarity, uint16_t duration_ms);
void motor_driver_pulse_double(uint16_t duration_ms, uint16_t gap_ms);
void motor_driver_set_led(bool on);
