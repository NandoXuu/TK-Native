// Recompiled block tables and the block recorder.
#ifndef BLOCK_H
#define BLOCK_H

#include "psx.h"

#define BLOCK_LIMIT 64u

typedef struct Block {
    uint32_t address;
    uint32_t count;
    const uint32_t *words;
    void (*run)(Cpu *);
} Block;

typedef struct Recorder {
    FILE *file;
    uint32_t start;
    uint32_t end;
} Recorder;

extern const Block generated_blocks[];
extern const uint32_t generated_block_count;

void record_step(Recorder *recorder, const Cpu *cpu);
void run_init(void);
uint32_t run_step(Cpu *cpu);
uint64_t run_fallback_count(void);

#endif
