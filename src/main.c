#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_sleep.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "app_config.h"
#include "nvs_config.h"
#include "flash_journal.h"
#include "motor_driver.h"
#include "clock_engine.h"
#include "oled_72x40.h"
#include "button_handler.h"
#include "wifi_manager.h"
#include "web_server.h"

static const char *TAG = "main";

static void split_ip_lines(const char *ip, char *l1, size_t n1, char *l2, size_t n2) {
    // Splits "192.168.4.1" into "192.168" and ".4.1" so it fits cleanly beside QR on 72px width
    const char *p1 = strchr(ip, '.');
    const char *p2 = p1 ? strchr(p1 + 1, '.') : NULL;
    if (p2) {
        size_t len = (size_t)(p2 - ip);
        if (len >= n1) len = n1 - 1;
        memcpy(l1, ip, len);
        l1[len] = '\0';
        snprintf(l2, n2, "%s", p2);
    } else {
        snprintf(l1, n1, "%s", ip);
        l2[0] = '\0';
    }
}

static void render_oled_ui(bool qr_overlay, const button_state_t *btn) {
    if (!oled_is_healthy()) return;

    // Priority 1: Factory reset hold progress (after 2s hold)
    if (btn->pressed && btn->held_ms >= 2000) {
        uint32_t rem_s = (btn->held_ms < BTN_FACTORY_RESET_MS)
            ? ((BTN_FACTORY_RESET_MS - btn->held_ms + 999) / 1000)
            : 0;
        char buf[16];
        oled_clear();
#ifdef OLED_TYPE_096_128X64
        // Top 16px (y=0..15) is yellow on dual-color 0.96" OLEDs; bottom 48px (y=16..63) is blue
        oled_draw_str(16, 4, "FACTORY RESET IN", 1, true);
        snprintf(buf, sizeof(buf), "%lu s", (unsigned long)rem_s);
        oled_draw_str(37, 21, buf, 3, true);
        oled_draw_rect(8, 50, 112, 10, true);
        uint32_t fill = (btn->held_ms * 108) / BTN_FACTORY_RESET_MS;
        if (fill > 108) fill = 108;
        oled_fill_rect(10, 52, (int)fill, 6, true);
#else
        oled_draw_str(6, 2, "RESET IN", 1, true);
        snprintf(buf, sizeof(buf), "%lu s", (unsigned long)rem_s);
        oled_draw_str(22, 14, buf, 2, true);
        oled_draw_rect(2, 32, 68, 7, true);
        uint32_t fill = (btn->held_ms * 64) / BTN_FACTORY_RESET_MS;
        if (fill > 64) fill = 64;
        oled_fill_rect(4, 34, (int)fill, 3, true);
#endif
        oled_flush();
        return;
    }

    wifi_status_t ws;
    clock_status_t cs;
    wifi_manager_get_status(&ws);
    clock_engine_get_status(&cs);

    // Priority 2: Unconfigured Setup AP mode -> always show QR code for http://192.168.4.1
    if (ws.state == WIFI_STATE_AP_SETUP) {
        // Uppercase HTTP://192.168.4.1 fits QR Version 1 (21x21) Alphanumeric mode!
        oled_draw_qr_screen("HTTP://192.168.4.1", "SETUP", "SOLARI", "192.168", ".4.1");
        oled_flush();
        return;
    }

    // Priority 3: Short-press QR overlay with current STA IP
    if (qr_overlay) {
        if (ws.state == WIFI_STATE_STA_CONNECTED && ws.ip_str[0] != '\0') {
            char url[32];
            char l1[12], l2[12];
            snprintf(url, sizeof(url), "HTTP://%s", ws.ip_str);
            split_ip_lines(ws.ip_str, l1, sizeof(l1), l2, sizeof(l2));
            oled_draw_qr_screen(url, "WEB UI", l1, l2, "OK");
        } else {
            oled_clear();
            oled_draw_str(4, 4,  "NO WIFI IP", 1, true);
            oled_draw_str(4, 16, ws.state == WIFI_STATE_STA_FAILED ? "ERR WIFI" : "CONNECT..", 1, true);
            oled_draw_str(4, 28, "HOLD 10s", 1, true);
        }
        oled_flush();
        return;
    }

    // Priority 4: Hardware / Connectivity Errors
    if (cs.run_state == CLOCK_STATE_FLASH_ERROR) {
        oled_clear();
        oled_draw_str(4, 4,  "ERR FLASH", 1, true);
        oled_draw_str(4, 18, "MOTOR OFF", 1, true);
        oled_flush();
        return;
    }

    if (ws.state == WIFI_STATE_STA_FAILED) {
        oled_draw_qr_screen("HTTP://192.168.4.1", "ERR", "WIFI", "AP:", ".4.1");
        oled_flush();
        return;
    }

    // Priority 5: Normal operational dashboard (72x40)
    oled_clear();

    char time_buf[8];
    if (cs.clock_valid) {
        snprintf(time_buf, sizeof(time_buf), "%02d:%02d", cs.clock_hour, cs.clock_minute);
    } else if (cs.ntp_synced) {
        snprintf(time_buf, sizeof(time_buf), "%02d:%02d", cs.now_hour, cs.now_minute);
    } else {
        snprintf(time_buf, sizeof(time_buf), "--:--");
    }

    // Middle status line
    const char *st_label = "OK";
    if (ws.state == WIFI_STATE_STA_CONNECTING)           st_label = "WIFI...";
    else if (cs.run_state == CLOCK_STATE_NEEDS_TIME_SET) st_label = "ADJ TIME";
    else if (cs.run_state == CLOCK_STATE_WAITING_NTP)    st_label = "ERR NTP";
    else if (cs.run_state == CLOCK_STATE_DISABLED)       st_label = "PAUSED";
    else if (cs.run_state == CLOCK_STATE_AHEAD_WAITING)  st_label = "AHEAD";
    else if (cs.run_state == CLOCK_STATE_PAUSED_NEXT_DAY) st_label = "HOLD>MAX";
    else if (cs.run_state == CLOCK_STATE_CATCHING_UP)    st_label = "SYNCING";

    // Pulse mode + polarity + DST
    char bottom[16];
    if (cs.pulse_mode == PULSE_MODE_SINGLE) {
        snprintf(bottom, sizeof(bottom), "1P(%c) %s",
                 cs.next_polarity >= 0 ? '+' : '-',
                 cs.is_dst ? "DST" : "STD");
    } else {
        snprintf(bottom, sizeof(bottom), "2P(+-)%s",
                 cs.is_dst ? "DST" : "STD");
    }

#ifdef OLED_TYPE_096_128X64
    // Dual-color 0.96" 128x64 layout (y=0..15 yellow header, y=16..63 blue main area):
    // Top yellow bar: status (left) + pulse mode / DST (right)
    oled_draw_str(4, 4, st_label, 1, true);
    int bx = 124 - (int)strlen(bottom) * 6;
    if (bx < 56) bx = 56;
    oled_draw_str(bx, 4, bottom, 1, true);
    // Main blue zone: big 3x centered HH:MM (y=21..42, never crosses y=15/16 color gap)
    oled_draw_str(19, 21, time_buf, 3, true);
    // Bottom blue line: LAN IP or title
    if (ws.state == WIFI_STATE_STA_CONNECTED && ws.ip_str[0] != '\0') {
        int ipx = (128 - (int)strlen(ws.ip_str) * 6) / 2;
        if (ipx < 2) ipx = 2;
        oled_draw_str(ipx, 52, ws.ip_str, 1, true);
    } else {
        oled_draw_str(16, 52, "SOLARI AUTOPILOT", 1, true);
    }
#else
    // Compact 72x40 layout: 2x centered HH:MM (5 chars * 12px = 60px -> x=6)
    oled_draw_str(6, 2, time_buf, 2, true);
    oled_draw_str(2, 20, st_label, 1, true);
    oled_draw_str(2, 31, bottom, 1, true);
#endif

    oled_flush();
}

static void run_light_sleep_loop(void) {
    ESP_LOGI(TAG, "Entering low-power Light Sleep (internal RTC active, GPIO9 wakeup enabled)");
    oled_set_power(false);
    wifi_manager_suspend();
    vTaskDelay(pdMS_TO_TICKS(100));

    while (1) {
        // Fire due minute pulse (if any) and persist to flash journal
        clock_engine_step_if_due();

        // Check if periodic 6-hour NTP resync is due
        if (clock_engine_needs_ntp_resync()) {
            ESP_LOGI(TAG, "Periodic NTP resync wakeup");
            wifi_manager_resume();
            // Stay awake up to 15s for NTP sync
            for (int i = 0; i < 150; i++) {
                vTaskDelay(pdMS_TO_TICKS(100));
                if (gpio_get_level(PIN_BTN_USER) == 0) {
                    ESP_LOGI(TAG, "BOOT pressed during NTP resync -> staying awake");
                    oled_set_power(true);
                    return;
                }
                if (!clock_engine_needs_ntp_resync()) break;
            }
            wifi_manager_suspend();
            vTaskDelay(pdMS_TO_TICKS(100));
        }

        // Wait if button is still held low before arming LOW-level wakeup
        if (gpio_get_level(PIN_BTN_USER) == 0) {
            break;
        }

        int sleep_s = clock_engine_seconds_to_next_minute();
        esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
        esp_sleep_enable_timer_wakeup((uint64_t)sleep_s * 1000000ULL);
        gpio_wakeup_enable(PIN_BTN_USER, GPIO_INTR_LOW_LEVEL);
        esp_sleep_enable_gpio_wakeup();

        esp_light_sleep_start();

        esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
        gpio_wakeup_disable(PIN_BTN_USER);

        if (cause == ESP_SLEEP_WAKEUP_GPIO) {
            ESP_LOGI(TAG, "Woken from Light Sleep by BOOT button!");
            break;
        }
    }

    wifi_manager_resume();
    oled_set_power(true);
}

void app_main(void) {
    ESP_LOGI(TAG, "=== Solari Udine AutoPilot v%s (ESP32-C3 ESP-IDF) ===", APP_VERSION);

    // 1. Safe motor pin init FIRST (forces L293D EN/IN1/IN2 LOW immediately)
    ESP_ERROR_CHECK(motor_driver_init());

    // 2. Load configuration from NVS
    ESP_ERROR_CHECK(nvs_config_init());
    solari_config_t cfg;
    nvs_config_get(&cfg);

    // 3. Init onboard 0.42" 72x40 OLED
    if (oled_init() == ESP_OK) {
        oled_set_contrast(cfg.oled_brightness);
        oled_clear();
        oled_draw_str(6, 6,  "SOLARI", 1, true);
        oled_draw_str(6, 18, "AUTOPILOT", 1, true);
        oled_draw_str(6, 30, "v" APP_VERSION, 1, true);
        oled_flush();
    }

    // 4. Init BOOT button handler
    ESP_ERROR_CHECK(button_handler_init());

    // 5. Init Flash wear-leveling journal & clock state machine
    clock_engine_init();

    // 6. Start WiFi (AP Setup or STA Client) & HTTP Web UI
    ESP_ERROR_CHECK(wifi_manager_init());
    ESP_ERROR_CHECK(web_server_start());

    bool qr_overlay = false;
    int64_t qr_start_us = 0;
    int64_t last_activity_us = esp_timer_get_time();
    int64_t last_oled_draw_us = 0;
    bool prev_btn_pressed = false;

    while (1) {
        button_state_t bstate;
        button_event_t bev = button_handler_poll(&bstate);
        bool force_redraw = (bstate.pressed != prev_btn_pressed);
        prev_btn_pressed = bstate.pressed;

        if (bstate.pressed) {
            last_activity_us = esp_timer_get_time();
            oled_set_power(true);
            if (bstate.held_ms >= 2000) {
                force_redraw = true;
            }
        }

        if (bev == BTN_EVENT_SHORT_PRESS) {
            qr_overlay = !qr_overlay;
            qr_start_us = esp_timer_get_time();
            last_activity_us = qr_start_us;
            oled_set_power(true);
            force_redraw = true;
            ESP_LOGI(TAG, "Short press -> QR overlay %s", qr_overlay ? "ON" : "OFF");
        } else if (bev == BTN_EVENT_FACTORY_RESET) {
            ESP_LOGW(TAG, "10s hold -> FACTORY RESET!");
            if (oled_is_healthy()) {
                oled_clear();
                oled_draw_str(4, 14, "RESETTING", 1, true);
                oled_flush();
            }
            nvs_config_factory_reset();
            flash_journal_erase_all();
            vTaskDelay(pdMS_TO_TICKS(800));
            esp_restart();
        }

        if (qr_overlay && (esp_timer_get_time() - qr_start_us) > (int64_t)QR_OVERLAY_TIMEOUT_MS * 1000LL) {
            qr_overlay = false;
            force_redraw = true;
        }

        int64_t now_us = esp_timer_get_time();
        if (force_redraw || (now_us - last_oled_draw_us) >= 250000LL) {
            last_oled_draw_us = now_us;

            // Optional OLED auto-off timeout (only in normal STA mode, never during AP setup or QR)
            nvs_config_get(&cfg);
            wifi_status_t ws;
            wifi_manager_get_status(&ws);
            if (cfg.oled_timeout_sec > 0 && ws.state != WIFI_STATE_AP_SETUP && !qr_overlay && !bstate.pressed) {
                int64_t idle_s = (now_us - last_activity_us) / 1000000LL;
                oled_set_power(idle_s < cfg.oled_timeout_sec);
            } else {
                oled_set_power(true);
            }

            render_oled_ui(qr_overlay, &bstate);

            // Enter Light Sleep if idle >= sleep_timeout_sec (and in normal STA operational mode)
            int64_t http_us = web_server_get_last_activity_us();
            if (http_us > last_activity_us) last_activity_us = http_us;

            clock_status_t cs;
            clock_engine_get_status(&cs);
            int64_t idle_s = (now_us - last_activity_us) / 1000000LL;
            if (cfg.sleep_timeout_sec > 0 &&
                ws.state == WIFI_STATE_STA_CONNECTED &&
                cs.clock_valid && cs.ntp_synced &&
                cs.run_state != CLOCK_STATE_CATCHING_UP &&
                !bstate.pressed &&
                idle_s >= cfg.sleep_timeout_sec) {
                run_light_sleep_loop();
                last_activity_us = esp_timer_get_time();
                qr_overlay = true;
                qr_start_us = last_activity_us;
                last_oled_draw_us = 0;
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
