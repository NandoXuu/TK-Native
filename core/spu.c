// Sound processor: 24 ADPCM voices, envelopes and CD audio mixing.
// Reverb, noise and pitch modulation are not implemented.
#include "psx.h"

#define REG(address) spu->regs[((address) - 0x1F801C00u) >> 1]
#define CYCLES_PER_SAMPLE 768u

static int clamp16(int value)
{
    return value < -32768 ? -32768 : (value > 32767 ? 32767 : value);
}

// Decodes one 16-byte ADPCM block into 28 samples.
static void decode_block(Spu *spu, Voice *voice)
{
    static const int positive[5] = { 0, 60, 115, 98, 122 };
    static const int negative[5] = { 0, 0, -52, -55, -60 };
    const uint8_t *block = &spu->ram[voice->address & (SPU_RAM_SIZE - 16u)];
    int shift = block[0] & 15, filter = (block[0] >> 4) & 7;

    shift = shift > 12 ? 9 : shift;
    filter = filter > 4 ? 4 : filter;
    voice->flags = block[1];

    if (voice->flags & 4)
        voice->repeat = voice->address;

    for (int i = 0; i < 28; i++) {
        int nibble = (block[2 + i / 2] >> (4 * (i & 1))) & 15;
        int sample = (int16_t)(nibble << 12) >> shift;
        sample += (voice->older[0] * positive[filter] + voice->older[1] * negative[filter] + 32) / 64;
        sample = clamp16(sample);
        voice->older[1] = voice->older[0];
        voice->older[0] = sample;
        voice->samples[i] = (int16_t)sample;
    }
}

static void key_on(Spu *spu, unsigned index)
{
    Voice *voice = &spu->voices[index];

    *voice = (Voice){ 0 };
    voice->address = (uint32_t)spu->regs[index * 8 + 3] * 8u;
    voice->repeat = voice->address;
    voice->phase = PHASE_ATTACK;
    decode_block(spu, voice);
}

// Advances the volume envelope of a voice by one sample.
static void envelope(Voice *voice, uint32_t adsr)
{
    bool exponential, decreasing;
    int shift, step;

    if (voice->phase == PHASE_ATTACK) {
        exponential = (adsr >> 15) & 1;
        decreasing = false;
        shift = (adsr >> 10) & 31;
        step = 7 - (int)((adsr >> 8) & 3);
    } else if (voice->phase == PHASE_DECAY) {
        exponential = decreasing = true;
        shift = (adsr >> 4) & 15;
        step = -8;
    } else if (voice->phase == PHASE_SUSTAIN) {
        exponential = (adsr >> 31) & 1;
        decreasing = (adsr >> 30) & 1;
        shift = (adsr >> 24) & 31;
        step = decreasing ? -8 + (int)((adsr >> 22) & 3) : 7 - (int)((adsr >> 22) & 3);
    } else {
        exponential = (adsr >> 21) & 1;
        decreasing = true;
        shift = (adsr >> 16) & 31;
        step = -8;
    }

    uint32_t wait = 1u << (shift > 11 ? shift - 11 : 0);
    step *= 1 << (shift < 11 ? 11 - shift : 0);

    if (exponential && !decreasing && voice->level > 0x6000)
        wait *= 4;

    if (++voice->counter < wait)
        return;

    voice->counter = 0;

    if (exponential && decreasing)
        step = (int)(((int64_t)step * voice->level) >> 15);

    voice->level += step;
    voice->level = voice->level < 0 ? 0 : (voice->level > 0x7FFF ? 0x7FFF : voice->level);

    if (voice->phase == PHASE_ATTACK && voice->level == 0x7FFF)
        voice->phase = PHASE_DECAY;
    else if (voice->phase == PHASE_DECAY && voice->level <= (int)((adsr & 15) + 1) * 0x800)
        voice->phase = PHASE_SUSTAIN;
    else if (voice->phase == PHASE_RELEASE && voice->level == 0)
        voice->phase = PHASE_OFF;
}

static int volume(uint16_t value)
{
    return (value & 0x8000) ? 0x3FFF : (int16_t)(value << 1);
}

static void mix_sample(Spu *spu, Cd *cd)
{
    int left = 0, right = 0;
    uint16_t control = REG(0x1F801DAA);

    for (unsigned i = 0; i < 24; i++) {
        Voice *voice = &spu->voices[i];

        if (voice->phase == PHASE_OFF)
            continue;

        const uint16_t *regs = &spu->regs[i * 8];
        unsigned position = voice->pitch >> 12;
        int sample = (voice->samples[position] * voice->level) >> 15;

        left += (sample * volume(regs[0])) >> 15;
        right += (sample * volume(regs[1])) >> 15;

        envelope(voice, regs[4] | ((uint32_t)regs[5] << 16));
        voice->pitch += regs[2] > 0x4000 ? 0x4000u : regs[2];

        if ((voice->pitch >> 12) >= 28) {
            voice->pitch -= 28u << 12;

            if (voice->flags & 1) {
                spu->ended |= 1u << i;
                voice->address = voice->repeat;

                if (!(voice->flags & 2)) {
                    voice->phase = PHASE_OFF;
                    voice->level = 0;
                }
            } else {
                voice->address += 16;
            }

            decode_block(spu, voice);
        }
    }

    left = (clamp16(left) * volume(REG(0x1F801D80))) >> 15;
    right = (clamp16(right) * volume(REG(0x1F801D82))) >> 15;

    if (!(control & 0x4000))
        left = right = 0;

    int cd_left = 0, cd_right = 0;
    cd_audio_sample(cd, &cd_left, &cd_right);

    if (control & 1) {
        left += (cd_left * (int16_t)REG(0x1F801DB0)) >> 15;
        right += (cd_right * (int16_t)REG(0x1F801DB2)) >> 15;
    }

    if (spu->output_count + 2 <= SPU_OUTPUT_SIZE) {
        spu->output[spu->output_count++] = (int16_t)clamp16(left);
        spu->output[spu->output_count++] = (int16_t)clamp16(right);
    }
}

void spu_tick(Spu *spu, Cd *cd, uint32_t cycles)
{
    spu->cycles += cycles;

    while (spu->cycles >= CYCLES_PER_SAMPLE) {
        spu->cycles -= CYCLES_PER_SAMPLE;
        mix_sample(spu, cd);
    }
}

// Moves data between main RAM and sound RAM, two bytes at a time.
void spu_dma_write(Spu *spu, uint16_t value)
{
    spu->ram[spu->transfer & (SPU_RAM_SIZE - 1u)] = (uint8_t)value;
    spu->ram[(spu->transfer + 1u) & (SPU_RAM_SIZE - 1u)] = (uint8_t)(value >> 8);
    spu->transfer += 2;
}

uint16_t spu_dma_read(Spu *spu)
{
    uint16_t value = (uint16_t)(spu->ram[spu->transfer & (SPU_RAM_SIZE - 1u)]
        | (spu->ram[(spu->transfer + 1u) & (SPU_RAM_SIZE - 1u)] << 8));
    spu->transfer += 2;
    return value;
}

uint16_t spu_read(Spu *spu, uint32_t address)
{
    if (address >= 0x1F801C00u && address < 0x1F801D80u && (address & 15u) == 12u)
        return (uint16_t)spu->voices[(address - 0x1F801C00u) >> 4].level;

    if (address == 0x1F801D9Cu)
        return (uint16_t)spu->ended;

    if (address == 0x1F801D9Eu)
        return (uint16_t)(spu->ended >> 16);

    if (address == 0x1F801DAEu)
        return REG(0x1F801DAA) & 0x3F;

    return REG(address);
}

void spu_write(Spu *spu, uint32_t address, uint16_t value)
{
    REG(address) = value;

    if (address == 0x1F801DA6u) {
        spu->transfer = (uint32_t)value * 8u;
    } else if (address == 0x1F801DA8u) {
        spu_dma_write(spu, value);
    } else if (address >= 0x1F801D88u && address < 0x1F801D90u) {
        bool off = address >= 0x1F801D8Cu;
        unsigned base = (address & 2u) ? 16 : 0;

        for (unsigned bit = 0; bit < 16 && base + bit < 24; bit++) {
            if (!(value & (1u << bit)))
                continue;

            if (off) {
                if (spu->voices[base + bit].phase != PHASE_OFF)
                    spu->voices[base + bit].phase = PHASE_RELEASE;
            } else {
                key_on(spu, base + bit);
                spu->ended &= ~(1u << (base + bit));
            }
        }
    }
}
