#include "oled_72x40.h"
#include "qrcodegen.h"
#include "app_config.h"

#include <string.h>
#include "driver/i2c_master.h"
#include "esp_log.h"

static const char *TAG = "oled";

#ifdef OLED_TYPE_096_128X64
#define OLED_COL_OFFSET  0
#else
#define OLED_COL_OFFSET  28
#endif

static i2c_master_bus_handle_t s_i2c_bus = NULL;
static i2c_master_dev_handle_t s_oled_dev = NULL;
static uint8_t s_fb[OLED_PAGES][OLED_WIDTH];
static bool s_healthy = false;
static bool s_powered_on = true;

// Compact 5x7 ASCII font (0x20..0x7E)
static const uint8_t k_font5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    {0x00,0x07,0x00,0x07,0x00}, // '"'
    {0x14,0x7F,0x14,0x7F,0x14}, // '#'
    {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
    {0x23,0x13,0x08,0x64,0x62}, // '%'
    {0x36,0x49,0x55,0x22,0x50}, // '&'
    {0x00,0x05,0x03,0x00,0x00}, // '''
    {0x00,0x1C,0x22,0x41,0x00}, // '('
    {0x00,0x41,0x22,0x1C,0x00}, // ')'
    {0x14,0x08,0x3E,0x08,0x14}, // '*'
    {0x08,0x08,0x3E,0x08,0x08}, // '+'
    {0x00,0x50,0x30,0x00,0x00}, // ','
    {0x08,0x08,0x08,0x08,0x08}, // '-'
    {0x00,0x60,0x60,0x00,0x00}, // '.'
    {0x20,0x10,0x08,0x04,0x02}, // '/'
    {0x3E,0x51,0x49,0x45,0x3E}, // '0'
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x00,0x36,0x36,0x00,0x00}, // ':'
    {0x00,0x56,0x36,0x00,0x00}, // ';'
    {0x08,0x14,0x22,0x41,0x00}, // '<'
    {0x14,0x14,0x14,0x14,0x14}, // '='
    {0x00,0x41,0x22,0x14,0x08}, // '>'
    {0x02,0x01,0x51,0x09,0x06}, // '?'
    {0x32,0x49,0x79,0x41,0x3E}, // '@'
    {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
    {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
    {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
    {0x00,0x41,0x7F,0x41,0x00}, // 'I'
    {0x20,0x40,0x41,0x3F,0x01}, // 'J'
    {0x7F,0x08,0x14,0x22,0x41}, // 'K'
    {0x7F,0x40,0x40,0x40,0x40}, // 'L'
    {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
    {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
    {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
    {0x7F,0x09,0x09,0x09,0x06}, // 'P'
    {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
    {0x7F,0x09,0x19,0x29,0x46}, // 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 'S'
    {0x01,0x01,0x7F,0x01,0x01}, // 'T'
    {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
    {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
    {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
    {0x63,0x14,0x08,0x14,0x63}, // 'X'
    {0x07,0x08,0x70,0x08,0x07}, // 'Y'
    {0x61,0x51,0x49,0x45,0x43}, // 'Z'
    {0x00,0x7F,0x41,0x41,0x00}, // '['
    {0x02,0x04,0x08,0x10,0x20}, // '\'
    {0x00,0x41,0x41,0x7F,0x00}, // ']'
    {0x04,0x02,0x01,0x02,0x04}, // '^'
    {0x40,0x40,0x40,0x40,0x40}, // '_'
    {0x00,0x01,0x02,0x04,0x00}, // '`'
    {0x20,0x54,0x54,0x54,0x78}, // 'a'
    {0x7F,0x48,0x44,0x44,0x38}, // 'b'
    {0x38,0x44,0x44,0x44,0x20}, // 'c'
    {0x38,0x44,0x44,0x48,0x7F}, // 'd'
    {0x38,0x54,0x54,0x54,0x18}, // 'e'
    {0x08,0x7E,0x09,0x01,0x02}, // 'f'
    {0x0C,0x52,0x52,0x52,0x3E}, // 'g'
    {0x7F,0x08,0x04,0x04,0x78}, // 'h'
    {0x00,0x44,0x7D,0x40,0x00}, // 'i'
    {0x20,0x40,0x44,0x3D,0x00}, // 'j'
    {0x7F,0x10,0x28,0x44,0x00}, // 'k'
    {0x00,0x41,0x7F,0x40,0x00}, // 'l'
    {0x7C,0x04,0x18,0x04,0x78}, // 'm'
    {0x7C,0x08,0x04,0x04,0x78}, // 'n'
    {0x38,0x44,0x44,0x44,0x38}, // 'o'
    {0x7C,0x14,0x14,0x14,0x08}, // 'p'
    {0x08,0x14,0x14,0x18,0x7C}, // 'q'
    {0x7C,0x08,0x04,0x04,0x08}, // 'r'
    {0x48,0x54,0x54,0x54,0x20}, // 's'
    {0x04,0x3F,0x44,0x40,0x20}, // 't'
    {0x3C,0x40,0x40,0x20,0x7C}, // 'u'
    {0x1C,0x20,0x40,0x20,0x1C}, // 'v'
    {0x3C,0x40,0x30,0x40,0x3C}, // 'w'
    {0x44,0x28,0x10,0x28,0x44}, // 'x'
    {0x0C,0x50,0x50,0x50,0x3C}, // 'y'
    {0x44,0x64,0x54,0x4C,0x44}, // 'z'
    {0x00,0x08,0x36,0x41,0x00}, // '{'
    {0x00,0x00,0x7F,0x00,0x00}, // '|'
    {0x00,0x41,0x36,0x08,0x00}, // '}'
    {0x10,0x08,0x08,0x10,0x08}, // '~'
};

static esp_err_t oled_send_cmds(const uint8_t *cmds, size_t len) {
    if (!s_oled_dev) return ESP_ERR_INVALID_STATE;
    uint8_t buf[32];
    if (len + 1 > sizeof(buf)) return ESP_ERR_INVALID_SIZE;
    buf[0] = 0x00;
    memcpy(&buf[1], cmds, len);
    return i2c_master_transmit(s_oled_dev, buf, len + 1, 100);
}

esp_err_t oled_init(void) {
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_OLED_SDA,
        .scl_io_num = PIN_OLED_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };

    esp_err_t err = i2c_new_master_bus(&bus_cfg, &s_i2c_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus init failed: %s", esp_err_to_name(err));
        s_healthy = false;
        return err;
    }

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = OLED_I2C_ADDR,
        .scl_speed_hz = 400000,
    };
    err = i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, &s_oled_dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "I2C device add failed: %s", esp_err_to_name(err));
        s_healthy = false;
        return err;
    }

#ifdef OLED_TYPE_096_128X64
    // Standard 0.96" 128x64 SSD1306 initialization sequence
    static const uint8_t init_seq[] = {
        0xAE,       // Display OFF
        0xD5, 0x80, // Display clock divide ratio / oscillator freq
        0xA8, 0x3F, // Multiplex ratio = 64 (0x3F)
        0xD3, 0x00, // Display offset = 0
        0x40,       // Start line = 0
        0x8D, 0x14, // Enable charge pump
        0x20, 0x02, // Page addressing mode
        0xA1,       // Segment remap (standard 0.96" upright)
        0xC8,       // COM scan direction (standard 0.96" upright)
        0xDA, 0x12, // COM pins hardware config
        0x81, 0xCF, // Contrast
        0xD9, 0xF1, // Pre-charge period
        0xDB, 0x40, // VCOMH deselect level
        0xA4,       // Entire display ON from RAM
        0xA6,       // Normal display (not inverted)
        0xAF        // Display ON
    };
#else
    // EastRising 0.42" 72x40 SSD1306 initialization sequence
    static const uint8_t init_seq[] = {
        0xAE,       // Display OFF
        0xD5, 0x80, // Display clock divide ratio / oscillator freq
        0xA8, 0x27, // Multiplex ratio = 40 (0x27)
        0xD3, 0x00, // Display offset = 0
        0x40,       // Start line = 0
        0xAD, 0x30, // Internal IREF setting (required for 0.42" 72x40 panel)
        0x8D, 0x14, // Enable charge pump
        0x20, 0x02, // Page addressing mode
        0xA0,       // Segment remap (upright when USB-C is at top)
        0xC0,       // COM scan direction (upright when USB-C is at top)
        0xDA, 0x12, // COM pins hardware config
        0x81, 0xDC, // Contrast
        0xD9, 0x22, // Pre-charge period
        0xDB, 0x20, // VCOMH deselect level
        0xA4,       // Entire display ON from RAM
        0xA6,       // Normal display (not inverted)
        0xAF        // Display ON
    };
#endif

    err = oled_send_cmds(init_seq, sizeof(init_seq));
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "OLED init commands failed (check I2C 0x3C on GPIO5/6): %s", esp_err_to_name(err));
        s_healthy = false;
        return err;
    }

    s_healthy = true;
    s_powered_on = true;
    oled_clear();
    oled_flush();
    ESP_LOGI(TAG, "OLED %dx%d initialized on SDA=GPIO%d SCL=GPIO%d", OLED_WIDTH, OLED_HEIGHT, PIN_OLED_SDA, PIN_OLED_SCL);
    return ESP_OK;
}

bool oled_is_healthy(void) {
    return s_healthy;
}

bool oled_is_powered_on(void) {
    return s_healthy && s_powered_on;
}

void oled_set_contrast(uint8_t contrast) {
    if (!s_healthy) return;
    uint8_t cmds[2] = { 0x81, contrast };
    oled_send_cmds(cmds, sizeof(cmds));
}

void oled_set_power(bool on) {
    if (!s_healthy || s_powered_on == on) return;
    s_powered_on = on;
    if (on) {
        static const uint8_t cmds_on[] = { 0x8D, 0x14, 0xAF };
        oled_send_cmds(cmds_on, sizeof(cmds_on));
    } else {
        static const uint8_t cmds_off[] = { 0xAE, 0x8D, 0x10 };
        oled_send_cmds(cmds_off, sizeof(cmds_off));
    }
}

void oled_clear(void) {
    memset(s_fb, 0, sizeof(s_fb));
}

void oled_set_pixel(int x, int y, bool on) {
    if (x < 0 || x >= OLED_WIDTH || y < 0 || y >= OLED_HEIGHT) return;
    int page = y >> 3;
    uint8_t bit = (uint8_t)(1U << (y & 7));
    if (on) s_fb[page][x] |= bit;
    else    s_fb[page][x] &= (uint8_t)~bit;
}

void oled_fill_rect(int x, int y, int w, int h, bool on) {
    for (int yy = y; yy < y + h; yy++) {
        for (int xx = x; xx < x + w; xx++) {
            oled_set_pixel(xx, yy, on);
        }
    }
}

void oled_draw_rect(int x, int y, int w, int h, bool on) {
    for (int xx = x; xx < x + w; xx++) {
        oled_set_pixel(xx, y, on);
        oled_set_pixel(xx, y + h - 1, on);
    }
    for (int yy = y; yy < y + h; yy++) {
        oled_set_pixel(x, yy, on);
        oled_set_pixel(x + w - 1, yy, on);
    }
}

void oled_draw_char(int x, int y, char c, uint8_t scale, bool on) {
    if (c < 0x20 || c > 0x7E) c = '?';
    if (scale == 0) scale = 1;
    const uint8_t *glyph = k_font5x7[c - 0x20];
    for (int col = 0; col < 5; col++) {
        uint8_t bits = glyph[col];
        for (int row = 0; row < 7; row++) {
            if (bits & (1U << row)) {
                if (scale == 1) {
                    oled_set_pixel(x + col, y + row, on);
                } else {
                    oled_fill_rect(x + col * scale, y + row * scale, scale, scale, on);
                }
            }
        }
    }
}

void oled_draw_str(int x, int y, const char *str, uint8_t scale, bool on) {
    if (!str) return;
    if (scale == 0) scale = 1;
    int cx = x;
    while (*str) {
        oled_draw_char(cx, y, *str, scale, on);
        cx += 6 * scale;
        str++;
    }
}

bool oled_draw_qr_screen(const char *payload, const char *line1, const char *line2, const char *line3, const char *line4) {
    qrcode_t qr;
    if (!qrcode_encode_text(payload, &qr)) {
        return false;
    }

    oled_clear();

#ifdef OLED_TYPE_096_128X64
    // Dual-color 0.96" 128x64 layout: keep QR 100% inside blue zone (y=16..63) so the
    // yellow/blue physical gap at y=15/16 never splits the QR code!
    int scale = ((qr.size * 2 + 4) <= 48) ? 2 : 1;
    int qr_px = qr.size * scale;
    int qz = (48 - qr_px) / 2;
    if (qz > 3) qz = 3;
    if (qz < 2) qz = 2;
    int box = qr_px + 2 * qz;
    int ox = 2;
    int oy = 16 + (48 - box) / 2;
    if (oy < 16) oy = 16;

    // Top yellow header bar (y=0..15): title only (never split IP across yellow/blue gap!)
    if (line1) oled_draw_str(4, 4, line1, 1, true);
    oled_draw_str(82, 4, "SCAN QR", 1, true);

    // Draw bright quiet-zone background + dark QR modules inside blue zone
    oled_fill_rect(ox, oy, box, box, true);
    for (int y = 0; y < qr.size; y++) {
        for (int x = 0; x < qr.size; x++) {
            if (qrcode_get_module(&qr, x, y)) {
                if (scale == 1) {
                    oled_set_pixel(ox + qz + x, oy + qz + y, false);
                } else {
                    oled_fill_rect(ox + qz + x * scale, oy + qz + y * scale, scale, scale, false);
                }
            }
        }
    }

    // All info lines (URL/IP/status) cleanly inside the blue zone to the right of the QR box
    int tx = ox + box + 5;
    if (tx < OLED_WIDTH - 5) {
        if (line2) oled_draw_str(tx, 21, line2, 1, true);
        if (line3) oled_draw_str(tx, 35, line3, 1, true);
        if (line4) oled_draw_str(tx, 49, line4, 1, true);
    }
#else
    int qr_px = qr.size;
    int qz = (OLED_HEIGHT - qr_px) / 2;
    if (qz > 4) qz = 4;
    if (qz < 2) qz = 2;

    int box = qr_px + 2 * qz;
    int ox = 0;
    int oy = (OLED_HEIGHT - box) / 2;
    if (oy < 0) oy = 0;

    // Draw bright white quiet-zone background, then clear dark QR modules inside
    oled_fill_rect(ox, oy, box, box, true);
    for (int y = 0; y < qr.size; y++) {
        for (int x = 0; x < qr.size; x++) {
            if (qrcode_get_module(&qr, x, y)) {
                oled_set_pixel(ox + qz + x, oy + qz + y, false);
            }
        }
    }

    // Draw info lines to the right of the QR box
    int tx = box + 2;
    if (tx < OLED_WIDTH - 5) {
        if (line1) oled_draw_str(tx, 1,  line1, 1, true);
        if (line2) oled_draw_str(tx, 11, line2, 1, true);
        if (line3) oled_draw_str(tx, 21, line3, 1, true);
        if (line4) oled_draw_str(tx, 31, line4, 1, true);
    }
#endif

    return true;
}

esp_err_t oled_flush(void) {
    if (!s_healthy) return ESP_ERR_INVALID_STATE;
    if (!s_powered_on) return ESP_OK;

    uint8_t page_buf[1 + OLED_WIDTH];
    page_buf[0] = 0x40; // Data stream

    for (uint8_t page = 0; page < OLED_PAGES; page++) {
        uint8_t col_lo = (uint8_t)(OLED_COL_OFFSET & 0x0F);
        uint8_t col_hi = (uint8_t)(0x10 | ((OLED_COL_OFFSET >> 4) & 0x0F));
        uint8_t cmds[3] = { (uint8_t)(0xB0 + page), col_lo, col_hi };
        esp_err_t err = oled_send_cmds(cmds, sizeof(cmds));
        if (err != ESP_OK) return err;

        memcpy(&page_buf[1], s_fb[page], OLED_WIDTH);
        err = i2c_master_transmit(s_oled_dev, page_buf, sizeof(page_buf), 100);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}
