#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef OLED_TYPE_096_128X64
#define OLED_WIDTH   128
#define OLED_HEIGHT  64
#else
#define OLED_WIDTH   72
#define OLED_HEIGHT  40
#endif
#define OLED_PAGES   (OLED_HEIGHT / 8)

esp_err_t oled_init(void);
bool oled_is_healthy(void);
bool oled_is_powered_on(void);
void oled_set_contrast(uint8_t contrast);
void oled_set_power(bool on);

void oled_clear(void);
void oled_set_pixel(int x, int y, bool on);
void oled_fill_rect(int x, int y, int w, int h, bool on);
void oled_draw_rect(int x, int y, int w, int h, bool on);
void oled_draw_char(int x, int y, char c, uint8_t scale, bool on);
void oled_draw_str(int x, int y, const char *str, uint8_t scale, bool on);

// Renders a QR code on the left side of the 72x40 display (positive polarity: white quiet zone + dark modules)
// Returns true if QR encoded & drawn successfully.
bool oled_draw_qr_screen(const char *payload, const char *line1, const char *line2, const char *line3, const char *line4);

esp_err_t oled_flush(void);
