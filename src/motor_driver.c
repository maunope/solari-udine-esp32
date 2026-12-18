#include "motor_driver.h"
#include "app_config.h"

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "motor";
static SemaphoreHandle_t s_motor_mutex = NULL;
static volatile bool s_leds_disabled = false;

#define MOTOR_LEDC_MODE         LEDC_LOW_SPEED_MODE
#define MOTOR_LEDC_TIMER        LEDC_TIMER_0
#define MOTOR_LEDC_DUTY_RES     LEDC_TIMER_10_BIT
#define MOTOR_LEDC_MAX_DUTY     1024U

#ifdef MOTOR_DRIVER_DRV8870
#define MOTOR_LEDC_FREQ_HZ      25000U  // 25 kHz ultrasonic PWM (DRV8870 supports up to 100 kHz)
#define MOTOR_CH_IN1            LEDC_CHANNEL_0
#define MOTOR_CH_IN2            LEDC_CHANNEL_1
#else
#define MOTOR_LEDC_FREQ_HZ      2000U   // 2 kHz PWM on L293D EN pin (gentle on BJT switching)
#define MOTOR_CH_EN             LEDC_CHANNEL_0
#endif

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

    // Configure hardware LEDC timer & channels (held idle LOW until a pulse fires)
    ledc_timer_config_t tcfg = {
        .speed_mode = MOTOR_LEDC_MODE,
        .duty_resolution = MOTOR_LEDC_DUTY_RES,
        .timer_num = MOTOR_LEDC_TIMER,
        .freq_hz = MOTOR_LEDC_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK
    };
    err = ledc_timer_config(&tcfg);
    if (err != ESP_OK) return err;

#ifdef MOTOR_DRIVER_DRV8870
    const struct { ledc_channel_t ch; gpio_num_t pin; } chs[2] = {
        { MOTOR_CH_IN1, PIN_MOTOR_IN1 },
        { MOTOR_CH_IN2, PIN_MOTOR_IN2 }
    };
    for (int i = 0; i < 2; i++) {
        ledc_channel_config_t ccfg = {
            .gpio_num = chs[i].pin,
            .speed_mode = MOTOR_LEDC_MODE,
            .channel = chs[i].ch,
            .intr_type = LEDC_INTR_DISABLE,
            .timer_sel = MOTOR_LEDC_TIMER,
            .duty = 0,
            .hpoint = 0
        };
        err = ledc_channel_config(&ccfg);
        if (err != ESP_OK) return err;
        ledc_stop(MOTOR_LEDC_MODE, chs[i].ch, 0);
    }
    ESP_LOGI(TAG, "DRV8870 MOSFET H-Bridge initialized (IN1=GPIO%d IN2=GPIO%d, LEDC %uHz)",
             PIN_MOTOR_IN1, PIN_MOTOR_IN2, (unsigned)MOTOR_LEDC_FREQ_HZ);
#else
    ledc_channel_config_t ccfg = {
        .gpio_num = PIN_MOTOR_EN,
        .speed_mode = MOTOR_LEDC_MODE,
        .channel = MOTOR_CH_EN,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = MOTOR_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0
    };
    err = ledc_channel_config(&ccfg);
    if (err != ESP_OK) return err;
    ledc_stop(MOTOR_LEDC_MODE, MOTOR_CH_EN, 0);
    ESP_LOGI(TAG, "L293D initialized (IN1=GPIO%d IN2=GPIO%d EN=GPIO%d, LEDC %uHz)",
             PIN_MOTOR_IN1, PIN_MOTOR_IN2, PIN_MOTOR_EN, (unsigned)MOTOR_LEDC_FREQ_HZ);
#endif
    return ESP_OK;
}

void motor_driver_set_led(bool on) {
    gpio_set_level(PIN_LED_STATUS, (on && !s_leds_disabled) ? 0 : 1);
}

void motor_driver_set_leds_disabled(bool disabled) {
    s_leds_disabled = disabled;
    if (disabled) {
        gpio_set_level(PIN_LED_STATUS, 1);
#ifdef PIN_LED_TX
        gpio_reset_pin(PIN_LED_TX);
        gpio_set_level(PIN_LED_TX, 1);
        gpio_set_direction(PIN_LED_TX, GPIO_MODE_OUTPUT);
        gpio_set_level(PIN_LED_TX, 1);
#endif
    } else {
#ifdef PIN_LED_TX
        gpio_set_level(PIN_LED_TX, 1);
#endif
    }
}

static uint8_t clamp_duty(uint8_t duty_pct) {
    if (duty_pct < 25) return 25;
    if (duty_pct > 100) return 100;
    return duty_pct;
}

static void fire_raw_pulse(int8_t polarity, uint16_t duration_ms, uint8_t duty_pct) {
    if (duration_ms < 50) duration_ms = 50;
    if (duration_ms > 1500) duration_ms = 1500;
    duty_pct = clamp_duty(duty_pct);

    motor_driver_set_led(true);

#ifdef MOTOR_DRIVER_DRV8870
    ledc_channel_t drive_ch = (polarity >= 0) ? MOTOR_CH_IN1 : MOTOR_CH_IN2;
    ledc_channel_t mod_ch   = (polarity >= 0) ? MOTOR_CH_IN2 : MOTOR_CH_IN1;

    if (duty_pct >= 100) {
        // Pure steady DC drive (100% = full boost rail)
        ledc_stop(MOTOR_LEDC_MODE, mod_ch, 0);
        ledc_stop(MOTOR_LEDC_MODE, drive_ch, 1);
        vTaskDelay(pdMS_TO_TICKS(duration_ms));
    } else {
        // 25 kHz Drive / Low-Side Slow Decay (Brake) PWM:
        // Enter Brake (1, 1) first so there is zero reverse-polarity glitch,
        // then modulate mod_ch HIGH for (100 - duty_pct)% of each 40 us cycle.
        // Average coil voltage = (duty_pct / 100) * VM (e.g. 50% @ 12.3V = 6.15V).
        uint32_t brake_ticks = ((uint32_t)(100U - duty_pct) * MOTOR_LEDC_MAX_DUTY + 50U) / 100U;
        if (brake_ticks >= MOTOR_LEDC_MAX_DUTY) brake_ticks = MOTOR_LEDC_MAX_DUTY - 1U;
        ledc_stop(MOTOR_LEDC_MODE, drive_ch, 1);
        ledc_stop(MOTOR_LEDC_MODE, mod_ch, 1);
        ledc_set_duty(MOTOR_LEDC_MODE, mod_ch, brake_ticks);
        ledc_update_duty(MOTOR_LEDC_MODE, mod_ch);
        vTaskDelay(pdMS_TO_TICKS(duration_ms));
    }

    // Brief 2 ms low-side brake to bleed residual coil current cleanly, then Coast/Sleep (0, 0)
    ledc_stop(MOTOR_LEDC_MODE, MOTOR_CH_IN1, 1);
    ledc_stop(MOTOR_LEDC_MODE, MOTOR_CH_IN2, 1);
    vTaskDelay(pdMS_TO_TICKS(2));
    ledc_stop(MOTOR_LEDC_MODE, MOTOR_CH_IN1, 0);
    ledc_stop(MOTOR_LEDC_MODE, MOTOR_CH_IN2, 0);
#else
    ledc_stop(MOTOR_LEDC_MODE, MOTOR_CH_EN, 0);
    if (polarity >= 0) {
        gpio_set_level(PIN_MOTOR_IN1, 1);
        gpio_set_level(PIN_MOTOR_IN2, 0);
    } else {
        gpio_set_level(PIN_MOTOR_IN1, 0);
        gpio_set_level(PIN_MOTOR_IN2, 1);
    }

    if (duty_pct >= 100) {
        ledc_stop(MOTOR_LEDC_MODE, MOTOR_CH_EN, 1);
    } else {
        uint32_t on_ticks = ((uint32_t)duty_pct * MOTOR_LEDC_MAX_DUTY + 50U) / 100U;
        ledc_set_duty(MOTOR_LEDC_MODE, MOTOR_CH_EN, on_ticks);
        ledc_update_duty(MOTOR_LEDC_MODE, MOTOR_CH_EN);
    }
    vTaskDelay(pdMS_TO_TICKS(duration_ms));
    ledc_stop(MOTOR_LEDC_MODE, MOTOR_CH_EN, 0);
    gpio_set_level(PIN_MOTOR_IN1, 0);
    gpio_set_level(PIN_MOTOR_IN2, 0);
#endif

    motor_driver_set_led(false);
}

void motor_driver_pulse_single(int8_t polarity, uint16_t duration_ms, uint8_t duty_pct) {
    duty_pct = clamp_duty(duty_pct);
    xSemaphoreTake(s_motor_mutex, portMAX_DELAY);
    ESP_LOGI(TAG, "Single pulse: pol=%s dur=%ums pwm=%u%%",
             polarity >= 0 ? "+" : "-", duration_ms, duty_pct);
    fire_raw_pulse(polarity, duration_ms, duty_pct);
    xSemaphoreGive(s_motor_mutex);
}

void motor_driver_pulse_double(uint16_t duration_ms, uint16_t gap_ms, uint8_t duty_pct) {
    duty_pct = clamp_duty(duty_pct);
    xSemaphoreTake(s_motor_mutex, portMAX_DELAY);
    ESP_LOGI(TAG, "Double pulse: (+ %ums, gap %ums, - %ums) pwm=%u%%",
             duration_ms, gap_ms, duration_ms, duty_pct);
    fire_raw_pulse(+1, duration_ms, duty_pct);
    vTaskDelay(pdMS_TO_TICKS(gap_ms));
    fire_raw_pulse(-1, duration_ms, duty_pct);
    xSemaphoreGive(s_motor_mutex);
}
