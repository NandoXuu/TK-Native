// CPU reset and the interpreter step.
#include <string.h>
#include "exec.h"

void cpu_reset(Cpu *cpu, Bus *bus, uint32_t pc, uint32_t gp, uint32_t sp)
{
    memset(cpu, 0, sizeof *cpu);
    cpu->bus = bus;
    cpu->pc = pc;
    cpu->next_pc = pc + 4u;
    cpu->regs[28] = gp;
    cpu->regs[29] = sp;
    cpu->regs[30] = sp;
}

void cpu_step(Cpu *cpu)
{
    hw_tick(&cpu->bus->hw, 2);
    cd_tick(&cpu->bus->cd, &cpu->bus->hw, 2);
    spu_tick(&cpu->bus->spu, &cpu->bus->cd, 2);
    kernel_interrupt(cpu);

    uint32_t address = cpu->pc;
    uint32_t phys = address & 0x1FFFFFFFu;

    if (phys == 0xA0u || phys == 0xB0u || phys == 0xC0u) {
        kernel_call(cpu, phys);
        return;
    }

    uint32_t word = bus_read(cpu->bus, address, 4);

    cpu->pc = cpu->next_pc;
    cpu->next_pc = cpu->pc + 4u;
    cpu->cycles++;

    exec(cpu, address, word);
    cpu->regs[0] = 0;
}
