#include "button_handler.h"
#include "app_config.h"

#include "driver/gpio.h"
#include "esp_timer.h"

static bool s_was_pressed = false;
static int64_t s_press_start_us = 0;
static bool s_reset_fired = false;

esp_err_t button_handler_init(void) {
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << PIN_BTN_USER),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    return gpio_config(&io_conf);
}

button_event_t button_handler_poll(button_state_t *out_state) {
    bool pressed = (gpio_get_level(PIN_BTN_USER) == 0); // Active LOW
    int64_t now_us = esp_timer_get_time();
    button_event_t ev = BTN_EVENT_NONE;
    uint32_t held_ms = 0;

    if (pressed) {
        if (!s_was_pressed) {
            s_was_pressed = true;
            s_press_start_us = now_us;
            s_reset_fired = false;
        } else {
            held_ms = (uint32_t)((now_us - s_press_start_us) / 1000LL);
            if (!s_reset_fired && held_ms >= BTN_FACTORY_RESET_MS) {
                s_reset_fired = true;
                ev = BTN_EVENT_FACTORY_RESET;
            }
        }
    } else {
        if (s_was_pressed) {
            held_ms = (uint32_t)((now_us - s_press_start_us) / 1000LL);
            if (!s_reset_fired && held_ms >= 40 && held_ms < 2000) {
                ev = BTN_EVENT_SHORT_PRESS;
            }
            s_was_pressed = false;
            s_reset_fired = false;
            held_ms = 0;
        }
    }

    if (out_state) {
        out_state->pressed = pressed;
        out_state->held_ms = held_ms;
    }
    return ev;
}
