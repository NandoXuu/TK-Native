#ifndef BLOCK_H
#define BLOCK_H

#include "psx.h"

void run_init(void);
uint32_t run_step(Cpu *cpu);
uint64_t run_fallback_count(void);

#endif
