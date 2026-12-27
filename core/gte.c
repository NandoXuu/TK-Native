// Geometry coprocessor (3D math).
#include "rtc.h"
#include "psx.h"

#define D (gte->data)
#define C (gte->control)
#define FLAG C[31]

static int32_t low(uint32_t value) { return (int16_t)value; }
static int32_t high(uint32_t value) { return (int16_t)(value >> 16); }

static int32_t clamp_flag(Gte *gte, int64_t value, int64_t minimum, int64_t maximum, unsigned bit)
{
    if (value < minimum) { FLAG |= 1u << bit; return (int32_t)minimum; }
    if (value > maximum) { FLAG |= 1u << bit; return (int32_t)maximum; }
    return (int32_t)value;
}

static void set_mac_ir(Gte *gte, unsigned i, int64_t value, unsigned shift, bool lm)
{
    D[24 + i] = (uint32_t)(int32_t)(value >> shift);
    D[8 + i] = (uint32_t)clamp_flag(gte, (int32_t)D[24 + i], lm ? 0 : -0x8000, 0x7FFF, 25 - i);
}

static int32_t matrix(const Gte *gte, unsigned base, unsigned row, unsigned column)
{
    unsigned k = row * 3 + column;
    return (k & 1) ? high(C[base + k / 2]) : low(C[base + k / 2]);
}

static void vector(const Gte *gte, unsigned index, int32_t out[3])
{
    if (index == 3) {
        for (int i = 0; i < 3; i++)
            out[i] = (int32_t)D[9 + i];
        return;
    }
    out[0] = low(D[index * 2]);
    out[1] = high(D[index * 2]);
    out[2] = low(D[index * 2 + 1]);
}

static void transform(Gte *gte, unsigned base, const int32_t v[3], int translation, unsigned shift, bool lm)
{
    for (unsigned row = 0; row < 3; row++) {
        int64_t sum = translation < 0 ? 0 : (int64_t)(int32_t)C[translation + row] * 0x1000;
        for (unsigned column = 0; column < 3; column++)
            sum += (int64_t)matrix(gte, base, row, column) * v[column];
        set_mac_ir(gte, row + 1, sum, shift, lm);
    }
}

static void push_color(Gte *gte)
{
    uint32_t color = D[6] & 0xFF000000u;
    for (unsigned i = 0; i < 3; i++)
        color |= (uint32_t)clamp_flag(gte, (int32_t)D[25 + i] >> 4, 0, 255, 21 - i) << (8 * i);
    D[20] = D[21];
    D[21] = D[22];
    D[22] = color;
}

static void interpolate(Gte *gte, const int64_t input[3], unsigned shift, bool lm)
{
    for (unsigned i = 0; i < 3; i++)
        set_mac_ir(gte, i + 1, (int64_t)(int32_t)C[21 + i] * 0x1000 - input[i], shift, false);
    for (unsigned i = 0; i < 3; i++)
        set_mac_ir(gte, i + 1, (int64_t)(int32_t)D[9 + i] * (int32_t)D[8] + input[i], shift, lm);
}

// Rotates, translates and projects one vertex.
static void perspective(Gte *gte, unsigned index, unsigned shift, bool lm, bool last)
{
    int32_t v[3];
    int64_t full[3];
    vector(gte, index, v);

    for (unsigned row = 0; row < 3; row++) {
        full[row] = (int64_t)(int32_t)C[5 + row] * 0x1000;
        for (unsigned column = 0; column < 3; column++)
            full[row] += (int64_t)matrix(gte, 0, row, column) * v[column];
        set_mac_ir(gte, row + 1, full[row], shift, lm);
    }

    for (int i = 16; i < 19; i++)
        D[i] = D[i + 1];
    D[19] = (uint32_t)clamp_flag(gte, full[2] >> 12, 0, 0xFFFF, 18);

    uint32_t h = C[26] & 0xFFFFu;
    int64_t ratio = 0x1FFFF;

    if (h < D[19] * 2u) {
        ratio = (((int64_t)h * 0x20000 / D[19]) + 1) / 2;
        if (ratio > 0x1FFFF)
            ratio = 0x1FFFF;
    } else {
        FLAG |= 1u << 17;
    }

    int32_t x = clamp_flag(gte, (ratio * (int32_t)D[9] + (int32_t)C[24]) >> 16, -0x400, 0x3FF, 14);
    int32_t y = clamp_flag(gte, (ratio * (int32_t)D[10] + (int32_t)C[25]) >> 16, -0x400, 0x3FF, 13);
    D[12] = D[13];
    D[13] = D[14];
    D[14] = ((uint32_t)x & 0xFFFFu) | ((uint32_t)y << 16);

    if (last) {
        int64_t depth = ratio * low(C[27]) + (int32_t)C[28];
        D[24] = (uint32_t)depth;
        D[8] = (uint32_t)clamp_flag(gte, depth >> 12, 0, 0x1000, 12);
    }
}

static void color_stage(Gte *gte, unsigned shift, bool lm)
{
    int32_t ir[3] = { (int32_t)D[9], (int32_t)D[10], (int32_t)D[11] };
    transform(gte, 16, ir, 13, shift, lm);
}

static void tint(Gte *gte, unsigned shift, bool lm, bool depth_cue)
{
    int64_t mac[3];
    for (unsigned i = 0; i < 3; i++)
        mac[i] = (int64_t)((D[6] >> (8 * i)) & 255u) * (int32_t)D[9 + i] * 16;

    if (depth_cue)
        interpolate(gte, mac, shift, lm);
    else
        for (unsigned i = 0; i < 3; i++)
            set_mac_ir(gte, i + 1, mac[i], shift, lm);
    push_color(gte);
}

static void light(Gte *gte, unsigned index, unsigned shift, bool lm, int kind)
{
    int32_t v[3];
    vector(gte, index, v);
    transform(gte, 8, v, -1, shift, lm);
    color_stage(gte, shift, lm);

    if (kind == 0)
        push_color(gte);
    else
        tint(gte, shift, lm, kind == 2);
}

static void depth_color(Gte *gte, uint32_t color, unsigned shift, bool lm)
{
    int64_t mac[3];
    for (unsigned i = 0; i < 3; i++)
        mac[i] = (int64_t)((color >> (8 * i)) & 255u) * 0x10000;
    interpolate(gte, mac, shift, lm);
    push_color(gte);
}

void gte_command(Gte *gte, uint32_t word)
{
    unsigned shift = (word & 0x80000u) ? 12 : 0;
    bool lm = (word & 0x400u) != 0;
    int32_t ir[3] = { (int32_t)D[9], (int32_t)D[10], (int32_t)D[11] };
    int32_t ir0 = (int32_t)D[8];

    FLAG = 0;

    switch (word & 63u) {
    case 0x01: perspective(gte, 0, shift, lm, true); break;
    case 0x30:
        for (unsigned i = 0; i < 3; i++)
            perspective(gte, i, shift, lm, i == 2);
        break;
    case 0x06:
        D[24] = (uint32_t)((int64_t)low(D[12]) * (high(D[13]) - high(D[14]))
            + (int64_t)low(D[13]) * (high(D[14]) - high(D[12]))
            + (int64_t)low(D[14]) * (high(D[12]) - high(D[13])));
        break;
    case 0x0C: {
        int32_t a = matrix(gte, 0, 0, 0), b = matrix(gte, 0, 1, 1), c = matrix(gte, 0, 2, 2);
        set_mac_ir(gte, 1, (int64_t)ir[2] * b - (int64_t)ir[1] * c, shift, lm);
        set_mac_ir(gte, 2, (int64_t)ir[0] * c - (int64_t)ir[2] * a, shift, lm);
        set_mac_ir(gte, 3, (int64_t)ir[1] * a - (int64_t)ir[0] * b, shift, lm);
    } break;
    case 0x10: depth_color(gte, D[6], shift, lm); break;
    case 0x2A:
        for (unsigned i = 0; i < 3; i++)
            depth_color(gte, D[20], shift, lm);
        break;
    case 0x11: {
        int64_t mac[3] = { (int64_t)ir[0] * 0x1000, (int64_t)ir[1] * 0x1000, (int64_t)ir[2] * 0x1000 };
        interpolate(gte, mac, shift, lm);
        push_color(gte);
    } break;
    case 0x12: {
        static const unsigned bases[4] = { 0, 8, 16, 0 };
        static const int translations[4] = { 5, 13, 21, -1 };
        int32_t v[3];
        vector(gte, (word >> 15) & 3, v);
        transform(gte, bases[(word >> 17) & 3], v, translations[(word >> 13) & 3], shift, lm);
    } break;
    case 0x1E: light(gte, 0, shift, lm, 0); break;
    case 0x20: for (unsigned i = 0; i < 3; i++) light(gte, i, shift, lm, 0); break;
    case 0x1B: light(gte, 0, shift, lm, 1); break;
    case 0x3F: for (unsigned i = 0; i < 3; i++) light(gte, i, shift, lm, 1); break;
    case 0x13: light(gte, 0, shift, lm, 2); break;
    case 0x16: for (unsigned i = 0; i < 3; i++) light(gte, i, shift, lm, 2); break;
    case 0x1C: color_stage(gte, shift, lm); tint(gte, shift, lm, false); break;
    case 0x14: color_stage(gte, shift, lm); tint(gte, shift, lm, true); break;
    case 0x29: tint(gte, shift, lm, true); break;
    case 0x28:
        for (unsigned i = 0; i < 3; i++)
            set_mac_ir(gte, i + 1, (int64_t)ir[i] * ir[i], shift, lm);
        break;
    case 0x2D:
    case 0x2E: {
        bool four = (word & 63u) == 0x2E;
        int64_t sum = (int64_t)D[17] + D[18] + D[19] + (four ? D[16] : 0);
        int64_t mac = sum * low(C[four ? 30 : 29]);
        D[24] = (uint32_t)mac;
        D[7] = (uint32_t)clamp_flag(gte, mac >> 12, 0, 0xFFFF, 18);
    } break;
    case 0x3D:
    case 0x3E:
        for (unsigned i = 0; i < 3; i++) {
            int64_t base = (word & 63u) == 0x3E ? (int64_t)(int32_t)D[25 + i] * (1 << shift) : 0;
            set_mac_ir(gte, i + 1, base + (int64_t)ir[i] * ir0, shift, lm);
        }
        push_color(gte);
        break;
    default: break;
    }

    if (FLAG & 0x7F87E000u)
        FLAG |= 0x80000000u;
}

uint32_t gte_read(const Gte *gte, unsigned index)
{
    if (index >= 32) {
        unsigned i = index - 32;
        if (i == 4 || i == 12 || i == 20 || i == 26 || i == 27 || i == 29 || i == 30)
            return (uint32_t)low(C[i]);
        return C[i];
    }

    if (index == 1 || index == 3 || index == 5 || (index >= 8 && index <= 11))
        return (uint32_t)low(D[index]);
    if (index == 7 || (index >= 16 && index <= 19))
        return D[index] & 0xFFFFu;
    if (index == 15)
        return D[14];
    if (index == 28 || index == 29) {
        uint32_t packed = 0;
        for (unsigned i = 0; i < 3; i++) {
            int32_t value = (int32_t)D[9 + i] >> 7;
            packed |= (uint32_t)(value < 0 ? 0 : (value > 31 ? 31 : value)) << (5 * i);
        }
        return packed;
    }
    return D[index];
}

void gte_write(Gte *gte, unsigned index, uint32_t value)
{
    if (index >= 32) {
        C[index - 32] = index < 37 ? value ^ gte_warp : value;
        return;
    }

    if (index == 15) {
        D[12] = D[13];
        D[13] = D[14];
        D[14] = value;
    } else if (index == 28) {
        for (unsigned i = 0; i < 3; i++)
            D[9 + i] = ((value >> (5 * i)) & 31u) * 0x80u;
    } else if (index != 29 && index != 31) {
        D[index] = value;
        if (index == 30) {
            uint32_t bits = (value & 0x80000000u) ? ~value : value;
            D[31] = bits ? (uint32_t)__builtin_clz(bits) : 32u;
        }
    }
}
