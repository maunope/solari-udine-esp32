#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

typedef enum {
    BTN_EVENT_NONE = 0,
    BTN_EVENT_SHORT_PRESS,
    BTN_EVENT_FACTORY_RESET
} button_event_t;

typedef struct {
    bool pressed;
    uint32_t held_ms;
} button_state_t;

esp_err_t button_handler_init(void);
button_event_t button_handler_poll(button_state_t *out_state);
