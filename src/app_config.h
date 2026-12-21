#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "driver/gpio.h"

#ifndef APP_VERSION
#define APP_VERSION "1.0.0"
#endif

// =============================================================================
// Hardware Pinout - ESP32-C3 0.42" OLED + L293D (Paralleled Channels)
// =============================================================================
// Onboard 0.42" 72x40 SSD1306 OLED (hardwired on board)
#define PIN_OLED_SDA        GPIO_NUM_5
#define PIN_OLED_SCL        GPIO_NUM_6
#define OLED_I2C_ADDR       0x3C

// Onboard BOOT button (active LOW, internal pull-up) & Status LED (active LOW)
#define PIN_BTN_USER        GPIO_NUM_9
#define PIN_LED_STATUS      GPIO_NUM_8
#ifdef MOTOR_DRIVER_DRV8870
#define PIN_LED_TX          GPIO_NUM_21  // v2.5 red TX LED (active LOW, U0TXD)
#endif

// L293D H-Bridge control pins (channels 1+2 paralleled for 1.2A drive)
#define PIN_MOTOR_IN1       GPIO_NUM_3
#define PIN_MOTOR_IN2       GPIO_NUM_4
#define PIN_MOTOR_EN        GPIO_NUM_7   // External 10k pull-down to GND

// =============================================================================
// Timing & Default Configuration
// =============================================================================
#define DEFAULT_AP_SSID             "Solari-Autopilot"
#define DEFAULT_CLOCK_NAME          ""
#define DEFAULT_NTP_SERVER          "pool.ntp.org"
#define DEFAULT_TIMEZONE_POSIX      "CET-1CEST,M3.5.0,M10.5.0/3"

// Optional compile-time WiFi and static IPv4 defaults (override via build_flags
// in platformio.ini; leave empty for Setup AP / DHCP configured via Web UI).
#ifndef DEFAULT_WIFI_SSID
#define DEFAULT_WIFI_SSID           ""
#endif
#ifndef DEFAULT_WIFI_PASS
#define DEFAULT_WIFI_PASS           ""
#endif
#ifndef DEFAULT_STATIC_IP_ENABLED
#define DEFAULT_STATIC_IP_ENABLED   0
#endif
#ifndef DEFAULT_STATIC_IP
#define DEFAULT_STATIC_IP           ""
#endif
#ifndef DEFAULT_STATIC_NETMASK
#define DEFAULT_STATIC_NETMASK      ""
#endif
#ifndef DEFAULT_STATIC_GATEWAY
#define DEFAULT_STATIC_GATEWAY      ""
#endif
#ifndef DEFAULT_STATIC_DNS
#define DEFAULT_STATIC_DNS          ""
#endif

#define DEFAULT_PULSE_DURATION_MS   600
#define DEFAULT_DOUBLE_GAP_MS       300
#define DEFAULT_MIN_INTERVAL_MS     3000
#define DEFAULT_MAX_CATCHUP_MIN     120
#define DEFAULT_PULSE_PWM_PCT       100  // 100 = full DC; 25..99 = 25 kHz slow-decay PWM (50% @ 12V = ~6V)
#define DEFAULT_PULSE_OFFSET_MS     0    // 0..500 ms fine delay after :00.000 for multi-clock unison
#define DEFAULT_UNISON_MODE         false
#define DEFAULT_WIFI_TX_POWER_QDBM  0    // 0 = Auto (34 = 8.5 dBm on v1.5, 80 = 20 dBm on v2.5/v2.6)
#define DEFAULT_OLED_BRIGHTNESS     220
#define DEFAULT_OLED_TIMEOUT_SEC    0    // 0 = always on
#define DEFAULT_SLEEP_TIMEOUT_SEC   120  // Light sleep / offline AP off after 2 min idle (0 = disabled)
#define DEFAULT_OFFLINE_MODE        false
#define DEFAULT_LEDS_DISABLED       false

#define BOOT_PULSE_DELAY_MS         5000   // Defer first auto pulse past WiFi RF cal/assoc/DHCP
#define BROWNOUT_RETRY_DELAY_MS     15000  // Backoff after a single mid-pulse reset
#define BROWNOUT_HALT_THRESHOLD     2      // Halt auto pulses after N consecutive mid-pulse resets

#define BTN_FACTORY_RESET_MS        10000
#define QR_OVERLAY_TIMEOUT_MS       30000

// Minimum valid Unix timestamp (2024-01-01 00:00:00 UTC) to confirm NTP sync
#define MIN_VALID_EPOCH             1704067200LL

typedef enum {
    PULSE_MODE_SINGLE = 0,  // Alternating polarity (+24V then -24V) per minute
    PULSE_MODE_DOUBLE = 1   // Positive + pause + negative pulse per minute
} pulse_mode_t;
