// Records every block the game executes, as input for tools/generate.py.
#include "psx.h"
#include "block.h"
#include <stdio.h>
#include <string.h>

#define SEEN_CAPACITY (1u << 18)

static uint64_t seen[SEEN_CAPACITY];

static bool remember(uint64_t key)
{
    uint32_t slot = (uint32_t)(key >> 20) & (SEEN_CAPACITY - 1u);

    for (uint32_t i = 0; i < SEEN_CAPACITY; i++) {
        uint64_t *entry = &seen[(slot + i) & (SEEN_CAPACITY - 1u)];

        if (*entry == key)
            return false;

        if (!*entry) {
            *entry = key;
            return true;
        }
    }

    return false;
}

static bool is_transfer(uint32_t word)
{
    uint32_t op = word >> 26;

    if (op == 0)
        return (word & 62u) == 8u;

    return op >= 1u && op <= 7u;
}

static bool is_trap(uint32_t word)
{
    return (word >> 26) == 0 && (word & 62u) == 12u;
}

void record_step(Recorder *recorder, const Cpu *cpu)
{
    uint32_t pc = cpu->pc;
    uint32_t phys = pc & 0x1FFFFFFFu;

    if (cpu->next_pc != pc + 4u || phys >= RAM_SIZE - 4u * BLOCK_LIMIT || phys < 0x10000u)
        return;

    if (pc > recorder->start && pc < recorder->end)
        return;

    uint32_t words[BLOCK_LIMIT];
    uint32_t count = 0;
    uint64_t hash = 1469598103934665603ULL ^ pc;

    while (count < BLOCK_LIMIT - 1u) {
        memcpy(&words[count], cpu->bus->ram + phys + 4u * count, 4);
        uint32_t word = words[count++];

        if (is_trap(word))
            break;

        if (is_transfer(word)) {
            memcpy(&words[count], cpu->bus->ram + phys + 4u * count, 4);
            count++;
            break;
        }
    }

    recorder->start = pc;
    recorder->end = pc + 4u * count;

    for (uint32_t i = 0; i < count; i++)
        hash = (hash ^ words[i]) * 1099511628211ULL;

    if (remember(hash | 1u)) {
        fwrite(&pc, 4, 1, recorder->file);
        fwrite(&count, 4, 1, recorder->file);
        fwrite(words, 4, count, recorder->file);
    }
}
