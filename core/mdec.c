// Video decoder used by movie sequences.
#include "psx.h"
#include <math.h>
#include <string.h>

static const uint8_t zigzag[64] = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

static int signed10(uint32_t value)
{
    return (int)((value & 0x3FFu) ^ 0x200u) - 0x200;
}

static int clamp(int value, int low, int high)
{
    return value < low ? low : (value > high ? high : value);
}

static void idct(const Mdec *mdec, int *block)
{
    int temp[64];
    int *source = block, *target = temp;

    for (int pass = 0; pass < 2; pass++) {
        for (int x = 0; x < 8; x++) {
            for (int y = 0; y < 8; y++) {
                int64_t sum = 0;

                for (int z = 0; z < 8; z++)
                    sum += (int64_t)source[y + z * 8] * (mdec->scale[x + z * 8] / 8);

                target[x + y * 8] = (int)((sum + 0xFFF) / 0x2000);
            }
        }

        int *swap = source;
        source = target;
        target = swap;
    }
}

// Run length decoding, dequantization and inverse DCT of one 8x8 block.
static bool decode_block(Mdec *mdec, int *block, const uint8_t *table)
{
    memset(block, 0, 64 * sizeof *block);

    while (mdec->position < mdec->length && mdec->input[mdec->position] == 0xFE00u)
        mdec->position++;

    if (mdec->position >= mdec->length)
        return false;

    uint32_t word = mdec->input[mdec->position++];
    int quant = (int)(word >> 10) & 63;
    int value = signed10(word) * table[0];
    int k = 0;

    for (;;) {
        if (!quant)
            value = signed10(word) * 2;

        block[quant ? zigzag[k] : k] = clamp(value, -1024, 1023);

        if (mdec->position >= mdec->length)
            break;

        word = mdec->input[mdec->position++];
        k += (int)((word >> 10) & 63) + 1;

        if (k > 63)
            break;

        value = (signed10(word) * table[k] * quant + 4) / 8;
    }

    idct(mdec, block);
    return true;
}

static bool decode_macroblock(Mdec *mdec)
{
    unsigned depth = (mdec->command >> 27) & 3u;
    bool color = depth >= 2;
    int cr[64], cb[64], y[64];

    if (color && (!decode_block(mdec, cr, mdec->quant_color) || !decode_block(mdec, cb, mdec->quant_color)))
        return false;

    if (!color) {
        if (!decode_block(mdec, y, mdec->quant_luma))
            return false;

        for (unsigned i = 0; i < 64; i++) {
            uint8_t level = (uint8_t)(clamp(y[i], -128, 127) + 128);

            if (depth == 1)
                mdec->output[i] = level;
            else if (i & 1u)
                mdec->output[i / 2] |= (uint8_t)(level & 0xF0u);
            else
                mdec->output[i / 2] = (uint8_t)(level >> 4);
        }

        mdec->output_size = depth == 1 ? 64 : 32;
        mdec->output_pos = 0;
        return true;
    }

    for (int quarter = 0; quarter < 4; quarter++) {
        if (!decode_block(mdec, y, mdec->quant_luma))
            return false;

        for (int i = 0; i < 64; i++) {
            int px = (i & 7) + (quarter & 1) * 8;
            int py = (i >> 3) + (quarter >> 1) * 8;
            int chroma = px / 2 + (py / 2) * 8;
            int r = clamp((int)lround(y[i] + 1.402 * cr[chroma]), -128, 127) + 128;
            int g = clamp((int)lround(y[i] - 0.3437 * cb[chroma] - 0.7143 * cr[chroma]), -128, 127) + 128;
            int b = clamp((int)lround(y[i] + 1.772 * cb[chroma]), -128, 127) + 128;
            int at = px + py * 16;

            if (depth == 2) {
                mdec->output[at * 3] = (uint8_t)r;
                mdec->output[at * 3 + 1] = (uint8_t)g;
                mdec->output[at * 3 + 2] = (uint8_t)b;
            } else {
                uint16_t packed = (uint16_t)((r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10)
                    | ((mdec->command & 0x02000000u) ? 0x8000 : 0));
                mdec->output[at * 2] = (uint8_t)packed;
                mdec->output[at * 2 + 1] = (uint8_t)(packed >> 8);
            }
        }
    }

    mdec->output_size = depth == 2 ? 768 : 512;
    mdec->output_pos = 0;
    return true;
}

static void finish_table(Mdec *mdec)
{
    unsigned type = mdec->command >> 29;

    if (type == 2) {
        for (unsigned i = 0; i < mdec->length && i < 64; i++) {
            uint8_t *table = i < 32 ? mdec->quant_luma : mdec->quant_color;
            table[(i & 31u) * 2] = (uint8_t)mdec->input[i];
            table[(i & 31u) * 2 + 1] = (uint8_t)(mdec->input[i] >> 8);
        }
    } else if (type == 3) {
        for (unsigned i = 0; i < 64 && i < mdec->length; i++)
            mdec->scale[i] = (int16_t)mdec->input[i];
    }
}

void mdec_write(Mdec *mdec, uint32_t value)
{
    if (!mdec->remaining) {
        mdec->command = value;
        mdec->length = mdec->position = 0;
        mdec->output_pos = mdec->output_size = 0;

        switch (value >> 29) {
        case 1: mdec->remaining = value & 0xFFFFu; break;
        case 2: mdec->remaining = (value & 1u) ? 32u : 16u; break;
        case 3: mdec->remaining = 32u; break;
        default: mdec->remaining = 0; break;
        }
        return;
    }

    if (mdec->length + 2 <= MDEC_CAPACITY) {
        mdec->input[mdec->length++] = (uint16_t)value;
        mdec->input[mdec->length++] = (uint16_t)(value >> 16);
    }

    if (!--mdec->remaining)
        finish_table(mdec);
}

uint32_t mdec_read(Mdec *mdec)
{
    uint32_t value = 0;

    for (int i = 0; i < 4; i++) {
        if (mdec->output_pos >= mdec->output_size) {
            if ((mdec->command >> 29) != 1 || !decode_macroblock(mdec))
                break;
        }
        value |= (uint32_t)mdec->output[mdec->output_pos++] << (8 * i);
    }

    return value;
}

uint32_t mdec_status(const Mdec *mdec)
{
    bool pending = (mdec->command >> 29) == 1
        && (mdec->position < mdec->length || mdec->output_pos < mdec->output_size);

    return 0x00040000u | (pending ? 0x20000000u : 0x80000000u) | (mdec->remaining ? 0x20000000u : 0u);
}

void mdec_reset(Mdec *mdec)
{
    mdec->command = mdec->remaining = mdec->length = mdec->position = 0;
    mdec->output_pos = mdec->output_size = 0;
}
