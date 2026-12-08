#include "qrcodegen.h"

#include <string.h>

// Version 1..4 ECC-Low parameters (all single-block!)
// V1: 21x21, 19 data cw,  7 ec cw (152 data bits)
// V2: 25x25, 34 data cw, 10 ec cw (272 data bits)
// V3: 29x29, 55 data cw, 15 ec cw (440 data bits)
// V4: 33x33, 80 data cw, 20 ec cw (640 data bits)
static const uint8_t k_data_cw[4]  = { 19, 34, 55, 80 };
static const uint8_t k_ec_cw[4]    = {  7, 10, 15, 20 };
static const uint8_t k_align_pos[4] = { 0, 18, 22, 26 };

static const char *k_alnum = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

static int alnum_index(char c) {
    const char *p = strchr(k_alnum, c);
    return p ? (int)(p - k_alnum) : -1;
}

static bool is_all_alnum(const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        if (alnum_index(s[i]) < 0) return false;
    }
    return true;
}

static uint8_t gf_mul(uint8_t x, uint8_t y) {
    uint8_t z = 0;
    for (int i = 7; i >= 0; i--) {
        z = (uint8_t)((z << 1) ^ ((z >> 7) * 0x1D));
        z ^= ((y >> i) & 1) * x;
    }
    return z;
}

static void rs_compute_ec(const uint8_t *data, size_t data_len, uint8_t *ec, size_t ec_len) {
    uint8_t gen[21];
    memset(gen, 0, sizeof(gen));
    gen[ec_len - 1] = 1;
    uint8_t root = 1;
    for (size_t i = 0; i < ec_len; i++) {
        for (size_t j = 0; j < ec_len; j++) {
            gen[j] = gf_mul(gen[j], root);
            if (j + 1 < ec_len) gen[j] ^= gen[j + 1];
        }
        root = gf_mul(root, 0x02);
    }

    memset(ec, 0, ec_len);
    for (size_t i = 0; i < data_len; i++) {
        uint8_t factor = data[i] ^ ec[0];
        memmove(&ec[0], &ec[1], ec_len - 1);
        ec[ec_len - 1] = 0;
        for (size_t j = 0; j < ec_len; j++) {
            ec[j] ^= gf_mul(gen[j], factor);
        }
    }
}

static void set_bit(uint8_t *buf, int idx, bool val) {
    if (val) buf[idx >> 3] |= (uint8_t)(1U << (idx & 7));
    else     buf[idx >> 3] &= (uint8_t)~(1U << (idx & 7));
}

static bool get_bit(const uint8_t *buf, int idx) {
    return ((buf[idx >> 3] >> (idx & 7)) & 1U) != 0;
}

static void append_bits(uint8_t *buf, int *bit_len, uint32_t val, int nbits) {
    for (int i = nbits - 1; i >= 0; i--) {
        int pos = *bit_len;
        if ((val >> i) & 1U) {
            buf[pos >> 3] |= (uint8_t)(1U << (7 - (pos & 7)));
        }
        (*bit_len)++;
    }
}

static void set_func_mod(uint8_t *mods, uint8_t *isfunc, int size, int x, int y, bool dark) {
    if (x < 0 || y < 0 || x >= size || y >= size) return;
    int idx = y * size + x;
    set_bit(mods, idx, dark);
    set_bit(isfunc, idx, true);
}

static void draw_finder(uint8_t *mods, uint8_t *isfunc, int size, int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++) {
        for (int dx = -4; dx <= 4; dx++) {
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            int dist = adx > ady ? adx : ady;
            bool dark = (dist != 2 && dist != 4);
            set_func_mod(mods, isfunc, size, cx + dx, cy + dy, dark);
        }
    }
}

static void draw_alignment(uint8_t *mods, uint8_t *isfunc, int size, int cx, int cy) {
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            int dist = adx > ady ? adx : ady;
            set_func_mod(mods, isfunc, size, cx + dx, cy + dy, dist != 1);
        }
    }
}

static void draw_format_bits(uint8_t *mods, uint8_t *isfunc, int size, int mask) {
    // ECC Level L = 01 (binary) -> format data = (1 << 3) | mask
    int data = (1 << 3) | (mask & 7);
    int rem = data;
    for (int i = 0; i < 10; i++) {
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    }
    int bits = ((data << 10) | rem) ^ 0x5412;

    for (int i = 0; i <= 5; i++) set_func_mod(mods, isfunc, size, 8, i, ((bits >> i) & 1) != 0);
    set_func_mod(mods, isfunc, size, 8, 7, ((bits >> 6) & 1) != 0);
    set_func_mod(mods, isfunc, size, 8, 8, ((bits >> 7) & 1) != 0);
    set_func_mod(mods, isfunc, size, 7, 8, ((bits >> 8) & 1) != 0);
    for (int i = 9; i < 15; i++) set_func_mod(mods, isfunc, size, 14 - i, 8, ((bits >> i) & 1) != 0);

    for (int i = 0; i < 8; i++) set_func_mod(mods, isfunc, size, size - 1 - i, 8, ((bits >> i) & 1) != 0);
    for (int i = 8; i < 15; i++) set_func_mod(mods, isfunc, size, 8, size - 15 + i, ((bits >> i) & 1) != 0);
    set_func_mod(mods, isfunc, size, 8, size - 8, true);
}

static bool mask_cond(int mask, int x, int y) {
    switch (mask) {
        case 0: return ((x + y) % 2) == 0;
        case 1: return (y % 2) == 0;
        case 2: return (x % 3) == 0;
        case 3: return ((x + y) % 3) == 0;
        case 4: return (((x / 3) + (y / 2)) % 2) == 0;
        case 5: return ((x * y) % 2 + (x * y) % 3) == 0;
        case 6: return ((((x * y) % 2) + ((x * y) % 3)) % 2) == 0;
        case 7: return ((((x + y) % 2) + ((x * y) % 3)) % 2) == 0;
        default: return false;
    }
}

static void apply_mask(uint8_t *mods, const uint8_t *isfunc, int size, int mask) {
    for (int y = 0; y < size; y++) {
        for (int x = 0; x < size; x++) {
            int idx = y * size + x;
            if (!get_bit(isfunc, idx) && mask_cond(mask, x, y)) {
                set_bit(mods, idx, !get_bit(mods, idx));
            }
        }
    }
}

static int compute_penalty(const uint8_t *mods, int size) {
    int penalty = 0;
    // Rule 1: runs of 5+ same color in rows and columns
    for (int y = 0; y < size; y++) {
        bool prev = get_bit(mods, y * size);
        int run = 1;
        for (int x = 1; x < size; x++) {
            bool cur = get_bit(mods, y * size + x);
            if (cur == prev) {
                run++;
                if (run == 5) penalty += 3;
                else if (run > 5) penalty += 1;
            } else {
                prev = cur;
                run = 1;
            }
        }
    }
    for (int x = 0; x < size; x++) {
        bool prev = get_bit(mods, x);
        int run = 1;
        for (int y = 1; y < size; y++) {
            bool cur = get_bit(mods, y * size + x);
            if (cur == prev) {
                run++;
                if (run == 5) penalty += 3;
                else if (run > 5) penalty += 1;
            } else {
                prev = cur;
                run = 1;
            }
        }
    }
    // Rule 2: 2x2 blocks of same color
    for (int y = 0; y < size - 1; y++) {
        for (int x = 0; x < size - 1; x++) {
            bool c = get_bit(mods, y * size + x);
            if (c == get_bit(mods, y * size + x + 1) &&
                c == get_bit(mods, (y + 1) * size + x) &&
                c == get_bit(mods, (y + 1) * size + x + 1)) {
                penalty += 3;
            }
        }
    }
    // Rule 4: balance of dark/light modules
    int dark = 0;
    int total = size * size;
    for (int i = 0; i < total; i++) {
        if (get_bit(mods, i)) dark++;
    }
    int k = (abs(dark * 20 - total * 10) + total - 1) / total - 1;
    if (k > 0) penalty += k * 10;
    return penalty;
}

bool qrcode_encode_text(const char *text, qrcode_t *out_qr) {
    if (!text || !out_qr) return false;
    size_t len = strlen(text);
    bool alnum = is_all_alnum(text, len);

    int bit_needed = alnum
        ? (4 + 9 + (int)(len / 2) * 11 + (int)(len % 2) * 6)
        : (4 + 8 + (int)len * 8);

    int ver_idx = -1;
    for (int v = 0; v < 4; v++) {
        if (bit_needed <= (int)k_data_cw[v] * 8) {
            ver_idx = v;
            break;
        }
    }
    if (ver_idx < 0) return false;

    int version = ver_idx + 1;
    int size = 17 + 4 * version;
    int data_cw = k_data_cw[ver_idx];
    int ec_cw = k_ec_cw[ver_idx];

    uint8_t codewords[100];
    memset(codewords, 0, sizeof(codewords));
    int bit_len = 0;

    if (alnum) {
        append_bits(codewords, &bit_len, 0x2, 4); // Alphanumeric mode
        append_bits(codewords, &bit_len, (uint32_t)len, 9);
        size_t i = 0;
        while (i + 1 < len) {
            uint32_t v = (uint32_t)alnum_index(text[i]) * 45U + (uint32_t)alnum_index(text[i + 1]);
            append_bits(codewords, &bit_len, v, 11);
            i += 2;
        }
        if (i < len) {
            append_bits(codewords, &bit_len, (uint32_t)alnum_index(text[i]), 6);
        }
    } else {
        append_bits(codewords, &bit_len, 0x4, 4); // Byte mode
        append_bits(codewords, &bit_len, (uint32_t)len, 8);
        for (size_t i = 0; i < len; i++) {
            append_bits(codewords, &bit_len, (uint8_t)text[i], 8);
        }
    }

    int cap_bits = data_cw * 8;
    int term = cap_bits - bit_len;
    if (term > 4) term = 4;
    append_bits(codewords, &bit_len, 0, term);
    while (bit_len % 8 != 0) append_bits(codewords, &bit_len, 0, 1);

    uint8_t pad = 0xEC;
    while (bit_len < cap_bits) {
        append_bits(codewords, &bit_len, pad, 8);
        pad = (pad == 0xEC) ? 0x11 : 0xEC;
    }

    rs_compute_ec(codewords, data_cw, &codewords[data_cw], ec_cw);

    uint8_t mods[QRCODE_BUF_LEN];
    uint8_t isfunc[QRCODE_BUF_LEN];
    memset(mods, 0, sizeof(mods));
    memset(isfunc, 0, sizeof(isfunc));

    // Timing patterns
    for (int i = 0; i < size; i++) {
        set_func_mod(mods, isfunc, size, 6, i, (i % 2) == 0);
        set_func_mod(mods, isfunc, size, i, 6, (i % 2) == 0);
    }

    // Finder patterns
    draw_finder(mods, isfunc, size, 3, 3);
    draw_finder(mods, isfunc, size, size - 4, 3);
    draw_finder(mods, isfunc, size, 3, size - 4);

    // Alignment pattern (versions 2..4)
    if (k_align_pos[ver_idx] > 0) {
        draw_alignment(mods, isfunc, size, k_align_pos[ver_idx], k_align_pos[ver_idx]);
    }

    // Reserve format areas
    draw_format_bits(mods, isfunc, size, 0);

    // Place data + EC bits in zigzag
    int total_cw_bits = (data_cw + ec_cw) * 8;
    int bit_idx = 0;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < size; vert++) {
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                bool upward = (((right + 1) & 2) == 0);
                int y = upward ? (size - 1 - vert) : vert;
                int idx = y * size + x;
                if (!get_bit(isfunc, idx) && bit_idx < total_cw_bits) {
                    bool dark = ((codewords[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1U) != 0;
                    set_bit(mods, idx, dark);
                    bit_idx++;
                }
            }
        }
    }

    // Choose best mask (0..7)
    int best_mask = 0;
    int best_pen = 0x7FFFFFFF;
    for (int m = 0; m < 8; m++) {
        apply_mask(mods, isfunc, size, m);
        draw_format_bits(mods, isfunc, size, m);
        int pen = compute_penalty(mods, size);
        if (pen < best_pen) {
            best_pen = pen;
            best_mask = m;
        }
        apply_mask(mods, isfunc, size, m); // undo
    }

    apply_mask(mods, isfunc, size, best_mask);
    draw_format_bits(mods, isfunc, size, best_mask);

    out_qr->size = (uint8_t)size;
    memcpy(out_qr->modules, mods, sizeof(mods));
    return true;
}

bool qrcode_get_module(const qrcode_t *qr, int x, int y) {
    if (!qr || x < 0 || y < 0 || x >= qr->size || y >= qr->size) return false;
    return get_bit(qr->modules, y * qr->size + x);
}
