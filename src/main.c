#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_sleep.h"
#include "esp_ota_ops.h"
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
#ifdef OLED_TYPE_096_128X64
        oled_draw_qr_screen("HTTP://192.168.4.1", "SETUP AP", "SOLARI", "192.168.4.1", "OPEN WIFI");
#else
        oled_draw_qr_screen("HTTP://192.168.4.1", "SETUP", "SOLARI", "192.168", ".4.1");
#endif
        oled_flush();
        return;
    }

    // Priority 3: Short-press QR overlay with current STA IP (or Offline AP IP)
    if (qr_overlay) {
        if (ws.state == WIFI_STATE_AP_OFFLINE) {
#ifdef OLED_TYPE_096_128X64
            oled_draw_qr_screen("HTTP://192.168.4.1", "OFFLINE AP", "SOLARI", "192.168.4.1", "AP MODE");
#else
            oled_draw_qr_screen("HTTP://192.168.4.1", "AP UI", "SOLARI", "192.168", ".4.1");
#endif
        } else if (ws.state == WIFI_STATE_STA_CONNECTED && ws.ip_str[0] != '\0') {
            char url[32];
            snprintf(url, sizeof(url), "HTTP://%s", ws.ip_str);
#ifdef OLED_TYPE_096_128X64
            char rssi_buf[16];
            snprintf(rssi_buf, sizeof(rssi_buf), "%d dBm", (int)ws.rssi);
            if (strlen(ws.ip_str) <= 12) {
                oled_draw_qr_screen(url, "WEB UI", "HTTP://", ws.ip_str, rssi_buf);
            } else {
                char l1[12], l2[12];
                split_ip_lines(ws.ip_str, l1, sizeof(l1), l2, sizeof(l2));
                oled_draw_qr_screen(url, "WEB UI", l1, l2, rssi_buf);
            }
#else
            char l1[12], l2[12];
            split_ip_lines(ws.ip_str, l1, sizeof(l1), l2, sizeof(l2));
            oled_draw_qr_screen(url, "WEB UI", l1, l2, "OK");
#endif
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
#ifdef OLED_TYPE_096_128X64
        oled_draw_qr_screen("HTTP://192.168.4.1", "ERR WIFI", "SOLARI AP", "192.168.4.1", "RETRY 30s");
#else
        oled_draw_qr_screen("HTTP://192.168.4.1", "ERR", "WIFI", "AP:", ".4.1");
#endif
        oled_flush();
        return;
    }

    // Priority 5: Normal operational dashboard (72x40)
    oled_clear();

    char time_buf[16];
    unsigned next_sec = (cs.next_pulse_sec >= 0 && cs.next_pulse_sec <= 99) ? (unsigned)cs.next_pulse_sec : 0U;
    if (cs.clock_valid) {
        snprintf(time_buf, sizeof(time_buf), "%02d:%02d", cs.clock_hour, cs.clock_minute);
    } else if (cs.offline_mode && cs.next_pulse_sec >= 0) {
        snprintf(time_buf, sizeof(time_buf), "00:%02u", next_sec);
    } else if (cs.ntp_synced) {
        snprintf(time_buf, sizeof(time_buf), "%02d:%02d", cs.now_hour, cs.now_minute);
    } else {
        snprintf(time_buf, sizeof(time_buf), "--:--");
    }

    // Middle status line
    const char *st_label = "OK";
    if (cs.run_state == CLOCK_STATE_BROWNOUT_HALT)         st_label = "BROWNOUT";
    else if (cs.run_state == CLOCK_STATE_DISABLED)         st_label = "PAUSED";
    else if (cs.brownout_count > 0 &&
             (cs.run_state == CLOCK_STATE_OK ||
              cs.run_state == CLOCK_STATE_OFFLINE_OK))     st_label = "BOD WARN";
    else if (cs.run_state == CLOCK_STATE_OFFLINE_OK)       st_label = "OFFLINE";
    else if (ws.state == WIFI_STATE_STA_CONNECTING)        st_label = "WIFI...";
    else if (cs.run_state == CLOCK_STATE_NEEDS_TIME_SET)   st_label = "ADJ TIME";
    else if (cs.run_state == CLOCK_STATE_WAITING_NTP)      st_label = "ERR NTP";
    else if (cs.run_state == CLOCK_STATE_AHEAD_WAITING)    st_label = "AHEAD";
    else if (cs.run_state == CLOCK_STATE_PAUSED_NEXT_DAY)  st_label = "HOLD>MAX";
    else if (cs.run_state == CLOCK_STATE_CATCHING_UP)      st_label = "SYNCING";

    // Pulse mode + polarity + PWM / DST (or countdown in offline mode)
    char bottom[24];
    unsigned pwm_pct = (cs.pulse_pwm_pct >= 25 && cs.pulse_pwm_pct <= 100) ? cs.pulse_pwm_pct : 100U;
    if (cs.offline_mode) {
        if (cs.pulse_mode == PULSE_MODE_SINGLE) {
            if (pwm_pct < 100U) {
                snprintf(bottom, sizeof(bottom), "1P%c %2u%% %02us",
                         cs.next_polarity >= 0 ? '+' : '-', pwm_pct, next_sec);
            } else {
                snprintf(bottom, sizeof(bottom), "1P(%c) %02us",
                         cs.next_polarity >= 0 ? '+' : '-', next_sec);
            }
        } else if (pwm_pct < 100U) {
            snprintf(bottom, sizeof(bottom), "2P %2u%% %02us", pwm_pct, next_sec);
        } else {
            snprintf(bottom, sizeof(bottom), "2P(+-) %02us", next_sec);
        }
    } else if (cs.pulse_mode == PULSE_MODE_SINGLE) {
        if (pwm_pct < 100U) {
            snprintf(bottom, sizeof(bottom), "1P%c %2u%% %s",
                     cs.next_polarity >= 0 ? '+' : '-', pwm_pct,
                     cs.is_dst ? "DST" : "STD");
        } else {
            snprintf(bottom, sizeof(bottom), "1P(%c) %s",
                     cs.next_polarity >= 0 ? '+' : '-',
                     cs.is_dst ? "DST" : "STD");
        }
    } else if (pwm_pct < 100U) {
        snprintf(bottom, sizeof(bottom), "2P %2u%% %s",
                 pwm_pct, cs.is_dst ? "DST" : "STD");
    } else {
        snprintf(bottom, sizeof(bottom), "2P(+-)%s",
                 cs.is_dst ? "DST" : "STD");
    }

#ifdef OLED_TYPE_096_128X64
    // Dual-color 0.96" 128x64 layout (y=0..15 yellow header, y=16..63 blue main area):
    // Top yellow bar: status (left) + pulse mode / PWM / DST (right)
    oled_draw_str(4, 4, st_label, 1, true);
    int bx = 124 - (int)strlen(bottom) * 6;
    if (bx < 56) bx = 56;
    oled_draw_str(bx, 4, bottom, 1, true);

    // Main blue zone: big 3x centered physical clock HH:MM (y=20..41)
    if (!cs.clock_valid && !cs.offline_mode) {
        snprintf(time_buf, sizeof(time_buf), "--:--");
    }
    oled_draw_str(19, 20, time_buf, 3, true);

    // Bottom blue line (y=51..58): live NTP time (+ offset) instead of IP (IP is on QR screen)
    char sub[24];
    if (cs.offline_mode) {
        if (cs.clock_valid && cs.next_pulse_sec >= 0) {
            snprintf(sub, sizeof(sub), "NEXT PULSE 00:%02u", next_sec);
        } else {
            snprintf(sub, sizeof(sub), "OFFLINE PULSE");
        }
    } else if (cs.ntp_synced) {
        unsigned nh = (cs.now_hour >= 0 && cs.now_hour < 24) ? (unsigned)cs.now_hour : 0U;
        unsigned nm = (cs.now_minute >= 0 && cs.now_minute < 60) ? (unsigned)cs.now_minute : 0U;
        unsigned ns = (cs.now_second >= 0 && cs.now_second < 60) ? (unsigned)cs.now_second : 0U;
        if (cs.clock_valid && cs.diff_minutes != 0) {
            int dm = cs.diff_minutes;
            if (dm > 999) dm = 999;
            if (dm < -999) dm = -999;
            snprintf(sub, sizeof(sub), "NTP %02u:%02u:%02u %+dm", nh, nm, ns, dm);
        } else {
            snprintf(sub, sizeof(sub), "NTP %02u:%02u:%02u", nh, nm, ns);
        }
    } else {
        snprintf(sub, sizeof(sub), "NTP --:--:--");
    }
    int subx = (128 - (int)strlen(sub) * 6) / 2;
    if (subx < 2) subx = 2;
    oled_draw_str(subx, 51, sub, 1, true);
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

        solari_config_t wake_cfg;
        nvs_config_get(&wake_cfg);
        motor_driver_set_leds_disabled(wake_cfg.leds_disabled);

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

    // 2. Load configuration from NVS and immediately apply LED disable preference
    ESP_ERROR_CHECK(nvs_config_init());
    solari_config_t cfg;
    nvs_config_get(&cfg);
    motor_driver_set_leds_disabled(cfg.leds_disabled);

    // 3. Init onboard 0.42" 72x40 OLED
    if (oled_init() == ESP_OK) {
        oled_set_contrast(cfg.oled_brightness);
        oled_clear();
        oled_draw_str(6, 6,  "SOLARI", 1, true);
        if (cfg.clock_name[0] != '\0') {
            char splash[21];
            strncpy(splash, cfg.clock_name, sizeof(splash) - 1);
            splash[sizeof(splash) - 1] = '\0';
            oled_draw_str(6, 18, splash, 1, true);
        } else {
            oled_draw_str(6, 18, "AUTOPILOT", 1, true);
        }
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

    // 7. Confirm OTA image valid once core subsystems (motor, NVS, OLED, clock, WiFi, HTTP) are up
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t ota_state = ESP_OTA_IMG_UNDEFINED;
    if (running && esp_ota_get_state_partition(running, &ota_state) == ESP_OK &&
        ota_state == ESP_OTA_IMG_PENDING_VERIFY) {
        if (esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
            ESP_LOGI(TAG, "OTA image on '%s' verified and confirmed (rollback cancelled)", running->label);
        }
    }

    bool qr_overlay = false;
    int64_t qr_start_us = 0;
    int64_t last_activity_us = esp_timer_get_time();
    int64_t last_oled_activity_us = last_activity_us;
    int64_t last_oled_draw_us = 0;
    bool prev_btn_pressed = false;
    bool woke_offline_ap_this_press = false;

    while (1) {
        button_state_t bstate;
        button_event_t bev = button_handler_poll(&bstate);
        bool force_redraw = (bstate.pressed != prev_btn_pressed);
        prev_btn_pressed = bstate.pressed;

        if (bstate.pressed) {
            int64_t press_us = esp_timer_get_time();
            last_activity_us = press_us;
            last_oled_activity_us = press_us;
            oled_set_power(true);
            if (wifi_manager_is_suspended()) {
                wifi_manager_resume();
                qr_overlay = true;
                qr_start_us = press_us;
                woke_offline_ap_this_press = true;
                force_redraw = true;
            }
            if (bstate.held_ms >= 2000) {
                force_redraw = true;
            }
        }

        if (bev == BTN_EVENT_SHORT_PRESS) {
            if (woke_offline_ap_this_press) {
                woke_offline_ap_this_press = false;
            } else {
                qr_overlay = !qr_overlay;
                qr_start_us = esp_timer_get_time();
                last_activity_us = qr_start_us;
                last_oled_activity_us = qr_start_us;
                oled_set_power(true);
                force_redraw = true;
                ESP_LOGI(TAG, "Short press -> QR overlay %s", qr_overlay ? "ON" : "OFF");
            }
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

            if (!bstate.pressed) {
                woke_offline_ap_this_press = false;
            }

            // Optional OLED auto-off timeout (never during AP setup, QR overlay, or brownout halt)
            nvs_config_get(&cfg);
            wifi_status_t ws;
            wifi_manager_get_status(&ws);
            clock_status_t cs;
            clock_engine_get_status(&cs);

            int64_t http_us = web_server_get_last_activity_us();
            if (http_us > last_activity_us) last_activity_us = http_us;
            if (wifi_manager_ap_has_clients()) last_activity_us = now_us;
            int64_t idle_s = (now_us - last_activity_us) / 1000000LL;

            if (cfg.offline_mode && wifi_manager_is_suspended()) {
                // Keep OLED and WiFi AP off while running on the 40 MHz crystal for accurate 60s pulses
                if (cs.run_state == CLOCK_STATE_BROWNOUT_HALT) {
                    oled_set_power(true);
                    render_oled_ui(false, &bstate);
                }
            } else {
                // Decouple OLED auto-off from HTTP /api/status polling so open Web UI tabs
                // never keep the physical OLED awake; only local triggers (boot, button,
                // AP setup, brownout halt, active OTA) reset last_oled_activity_us.
                bool ota_active = web_server_is_ota_in_progress();
                if (ws.state == WIFI_STATE_AP_SETUP ||
                    cs.run_state == CLOCK_STATE_BROWNOUT_HALT ||
                    ota_active) {
                    last_oled_activity_us = now_us;
                }

                int64_t oled_idle_s = (now_us - last_oled_activity_us) / 1000000LL;
                bool oled_should_be_on = true;
                if (cfg.oled_timeout_sec > 0 &&
                    ws.state != WIFI_STATE_AP_SETUP &&
                    cs.run_state != CLOCK_STATE_BROWNOUT_HALT &&
                    !ota_active && !qr_overlay && !bstate.pressed &&
                    oled_idle_s >= cfg.oled_timeout_sec) {
                    oled_should_be_on = false;
                }

                oled_set_power(oled_should_be_on);
                if (oled_should_be_on && !ota_active) {
                    render_oled_ui(qr_overlay, &bstate);
                }

                if (cfg.offline_mode) {
                    // Turn off AP & OLED after idle timeout WITHOUT entering Light Sleep
                    // (ESP32-C3 without external 32 kHz crystal drifts on INT_RC in Light Sleep)
                    if (cfg.sleep_timeout_sec > 0 &&
                        !wifi_manager_ap_has_clients() &&
                        cs.run_state != CLOCK_STATE_BROWNOUT_HALT &&
                        !bstate.pressed &&
                        idle_s >= cfg.sleep_timeout_sec) {
                        ESP_LOGI(TAG, "Offline idle -> stopping AP & OLED (40MHz crystal kept active)");
                        qr_overlay = false;
                        oled_set_power(false);
                        wifi_manager_suspend();
                    }
                } else if (cfg.sleep_timeout_sec > 0 &&
                           !cfg.unison_mode &&
                           ws.state == WIFI_STATE_STA_CONNECTED &&
                           cs.clock_valid && cs.ntp_synced &&
                           cs.run_state != CLOCK_STATE_CATCHING_UP &&
                           cs.run_state != CLOCK_STATE_BROWNOUT_HALT &&
                           !ota_active &&
                           !bstate.pressed &&
                           idle_s >= cfg.sleep_timeout_sec) {
                    run_light_sleep_loop();
                    last_activity_us = esp_timer_get_time();
                    last_oled_activity_us = last_activity_us;
                    qr_overlay = true;
                    qr_start_us = last_activity_us;
                    last_oled_draw_us = 0;
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
