#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

// Compact QR Code encoder supporting Versions 1..4 (21x21 up to 33x33), ECC Low.
// Designed for tiny displays (e.g., 72x40 OLED) with zero heap allocations.
#define QRCODE_MAX_VERSION  4
#define QRCODE_MAX_SIZE     (17 + 4 * QRCODE_MAX_VERSION)  // 33
#define QRCODE_BUF_LEN      ((QRCODE_MAX_SIZE * QRCODE_MAX_SIZE + 7) / 8 + 4)

typedef struct {
    uint8_t size;
    uint8_t modules[QRCODE_BUF_LEN];
} qrcode_t;

bool qrcode_encode_text(const char *text, qrcode_t *out_qr);
bool qrcode_get_module(const qrcode_t *qr, int x, int y);
