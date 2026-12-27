// Runs a recompiled block when its code matches RAM, otherwise interprets.
#include "block.h"
#include <stdlib.h>
#include <string.h>

#define BUCKETS (1u << 16)

static int32_t heads[BUCKETS];
static int32_t *links;
static uint64_t fallback;

void run_init(void)
{
    memset(heads, 0xFF, sizeof heads);
    free(links);
    links = malloc(sizeof *links * (generated_block_count + 1u));

    if (!links)
        exit(1);

    for (uint32_t i = 0; i < generated_block_count; i++) {
        uint32_t slot = (generated_blocks[i].address >> 2) & (BUCKETS - 1u);
        links[i] = heads[slot];
        heads[slot] = (int32_t)i;
    }
}

uint64_t run_fallback_count(void)
{
    return fallback;
}

uint32_t run_step(Cpu *cpu)
{
    uint32_t pc = cpu->pc;
    uint32_t phys = pc & 0x1FFFFFFFu;

    if (generated_block_count && cpu->next_pc == pc + 4u && phys < RAM_SIZE) {
        for (int32_t i = heads[(pc >> 2) & (BUCKETS - 1u)]; i >= 0; i = links[i]) {
            const Block *block = &generated_blocks[i];

            if (block->address != pc || memcmp(cpu->bus->ram + phys, block->words, 4u * block->count) != 0)
                continue;

            hw_tick(&cpu->bus->hw, 2u * block->count);
            cd_tick(&cpu->bus->cd, &cpu->bus->hw, 2u * block->count);
            spu_tick(&cpu->bus->spu, &cpu->bus->cd, 2u * block->count);
            kernel_interrupt(cpu);

            if (cpu->pc != pc)
                return 0;

            block->run(cpu);
            cpu->cycles += block->count;
            return block->count;
        }
    }

    fallback++;
    cpu_step(cpu);
    return 1;
}
