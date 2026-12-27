#include "emulator.h"
#include "rtc.h"

uint32_t gte_warp;
static uint32_t state;

static uint32_t next(void)
{
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

void rtc_strike(int targets, int intensity, uint32_t seed)
{
    state = seed * 2654435761u | 1u;
    gte_warp = (targets & RTC_GTE) && intensity ? (next() & ((1u << (2 + intensity / 12)) - 1u)) * 0x00010001u : 0;

    if (targets & RTC_VRAM) {
        for (int i = 0; i < intensity * 3; i++) {
            uint32_t at = next() % (1024u * 512u - 64u);
            uint16_t mask = (uint16_t)next();
            for (int j = 0; j < 64; j++)
                bus.gpu.vram[at + j] ^= mask;
        }
    }

    if (targets & RTC_SOUND) {
        for (int i = 0; i < intensity * 40; i++)
            bus.spu.ram[0x1000u + next() % (SPU_RAM_SIZE - 0x1000u)] ^= (uint8_t)next();
    }

    if (targets & RTC_RAM) {
        for (int i = 0; i < 1 + intensity / 4; i++) {
            uint32_t at = 0x10000u + next() % (RAM_SIZE - 0x10000u);
            bus.ram[at] ^= (uint8_t)(1u << (next() & 7u));
        }
    }
}
