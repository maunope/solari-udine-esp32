#include "motor_driver.h"
#include "app_config.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "motor";
static SemaphoreHandle_t s_motor_mutex = NULL;

esp_err_t motor_driver_init(void) {
    if (!s_motor_mutex) {
        s_motor_mutex = xSemaphoreCreateMutex();
    }

    // Drive outputs LOW before enabling output driver to prevent boot glitches
#ifndef MOTOR_DRIVER_DRV8870
    gpio_set_level(PIN_MOTOR_EN, 0);
#endif
    gpio_set_level(PIN_MOTOR_IN1, 0);
    gpio_set_level(PIN_MOTOR_IN2, 0);
    gpio_set_level(PIN_LED_STATUS, 1); // Active LOW LED -> OFF

    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << PIN_MOTOR_IN1) |
                        (1ULL << PIN_MOTOR_IN2) |
#ifndef MOTOR_DRIVER_DRV8870
                        (1ULL << PIN_MOTOR_EN)  |
#endif
                        (1ULL << PIN_LED_STATUS),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    esp_err_t err = gpio_config(&io_conf);
    if (err != ESP_OK) return err;

#ifndef MOTOR_DRIVER_DRV8870
    gpio_set_level(PIN_MOTOR_EN, 0);
#endif
    gpio_set_level(PIN_MOTOR_IN1, 0);
    gpio_set_level(PIN_MOTOR_IN2, 0);
    gpio_set_level(PIN_LED_STATUS, 1);

#ifdef MOTOR_DRIVER_DRV8870
    ESP_LOGI(TAG, "DRV8870 MOSFET H-Bridge initialized (IN1=GPIO%d IN2=GPIO%d)",
             PIN_MOTOR_IN1, PIN_MOTOR_IN2);
#else
    ESP_LOGI(TAG, "L293D initialized (IN1=GPIO%d IN2=GPIO%d EN=GPIO%d)",
             PIN_MOTOR_IN1, PIN_MOTOR_IN2, PIN_MOTOR_EN);
#endif
    return ESP_OK;
}

void motor_driver_set_led(bool on) {
    gpio_set_level(PIN_LED_STATUS, on ? 0 : 1);
}

static void fire_raw_pulse(int8_t polarity, uint16_t duration_ms) {
    if (duration_ms < 50) duration_ms = 50;
    if (duration_ms > 1500) duration_ms = 1500;

#ifndef MOTOR_DRIVER_DRV8870
    gpio_set_level(PIN_MOTOR_EN, 0);
#endif
    if (polarity >= 0) {
        gpio_set_level(PIN_MOTOR_IN1, 1);
        gpio_set_level(PIN_MOTOR_IN2, 0);
    } else {
        gpio_set_level(PIN_MOTOR_IN1, 0);
        gpio_set_level(PIN_MOTOR_IN2, 1);
    }

    motor_driver_set_led(true);
#ifndef MOTOR_DRIVER_DRV8870
    gpio_set_level(PIN_MOTOR_EN, 1);
#endif
    vTaskDelay(pdMS_TO_TICKS(duration_ms));
#ifndef MOTOR_DRIVER_DRV8870
    gpio_set_level(PIN_MOTOR_EN, 0);
#endif
    gpio_set_level(PIN_MOTOR_IN1, 0);
    gpio_set_level(PIN_MOTOR_IN2, 0);
    motor_driver_set_led(false);
}

void motor_driver_pulse_single(int8_t polarity, uint16_t duration_ms) {
    xSemaphoreTake(s_motor_mutex, portMAX_DELAY);
    ESP_LOGI(TAG, "Single pulse: pol=%s dur=%ums", polarity >= 0 ? "+" : "-", duration_ms);
    fire_raw_pulse(polarity, duration_ms);
    xSemaphoreGive(s_motor_mutex);
}

void motor_driver_pulse_double(uint16_t duration_ms, uint16_t gap_ms) {
    xSemaphoreTake(s_motor_mutex, portMAX_DELAY);
    ESP_LOGI(TAG, "Double pulse: (+ %ums, gap %ums, - %ums)", duration_ms, gap_ms, duration_ms);
    fire_raw_pulse(+1, duration_ms);
    vTaskDelay(pdMS_TO_TICKS(gap_ms));
    fire_raw_pulse(-1, duration_ms);
    xSemaphoreGive(s_motor_mutex);
}
