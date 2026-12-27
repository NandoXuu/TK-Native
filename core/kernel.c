// High level replacement for the BIOS calls the game uses. No BIOS file is needed.
#include "psx.h"
#include <stdio.h>
#include <string.h>

#define SR 12
#define SR_ENABLED 0x401u

static const unsigned jump_registers[12] = { 31, 29, 30, 16, 17, 18, 19, 20, 21, 22, 23, 28 };

static void load_jump_buffer(Cpu *cpu, uint32_t buffer)
{
    for (unsigned i = 0; i < 12; i++)
        cpu->regs[jump_registers[i]] = bus_read(cpu->bus, buffer + 4u * i, 4);
}

#define EVENT_HANDLE 0xF1000000u

static Event *event_from(Cpu *cpu, uint32_t handle)
{
    uint32_t index = handle - EVENT_HANDLE;

    return index < EVENT_CAPACITY && cpu->events[index].open ? &cpu->events[index] : NULL;
}

static uint32_t open_event(Cpu *cpu, uint32_t class_id, uint32_t spec, uint32_t mode)
{
    for (uint32_t i = 0; i < EVENT_CAPACITY; i++) {
        Event *event = &cpu->events[i];

        if (!event->open) {
            *event = (Event){ class_id, spec, mode, true, false, false };
            fprintf(stderr, "event %u class %08X spec %04X mode %04X\n", i, class_id, spec, mode);
            return EVENT_HANDLE + i;
        }
    }

    return 0xFFFFFFFFu;
}

static void event_call(Cpu *cpu, uint32_t function, uint32_t a0, uint32_t a1)
{
    Event *event = event_from(cpu, a0);

    if (function == 0x07u) {
        for (unsigned i = 0; i < EVENT_CAPACITY; i++) {
            Event *item = &cpu->events[i];

            if (item->open && item->enabled && item->class_id == a0 && item->spec == a1)
                item->ready = true;
        }
    } else if (function == 0x08u) {
        cpu->regs[2] = open_event(cpu, a0, a1, cpu->regs[6]);
    } else if (event) {
        cpu->regs[2] = 1;

        if (function == 0x09u) {
            event->open = false;
        } else if (function == 0x0Au || function == 0x0Bu) {
            cpu->regs[2] = event->ready;
            event->ready = false;
        } else if (function == 0x0Cu) {
            event->enabled = true;
        } else if (function == 0x0Du) {
            event->enabled = false;
        }
    }
}

static uint32_t compare_strings(Cpu *cpu, uint32_t left, uint32_t right, uint32_t limit)
{
    for (uint32_t i = 0; i < limit; i++) {
        int a = (int)bus_read(cpu->bus, left + i, 1);
        int b = (int)bus_read(cpu->bus, right + i, 1);

        if (a != b || !a)
            return (uint32_t)(a - b);
    }

    return 0;
}

static void jump_to(Cpu *cpu, uint32_t pc)
{
    cpu->pc = pc;
    cpu->next_pc = pc + 4u;
}

static void print_string(Cpu *cpu, uint32_t address)
{
    for (unsigned i = 0; i < 256; i++) {
        int character = (int)bus_read(cpu->bus, address + i, 1);
        if (!character)
            break;
        fputc(character, stderr);
    }
}

void kernel_call(Cpu *cpu, uint32_t vector)
{
    uint32_t index = vector == 0xA0u ? 0u : (vector == 0xB0u ? 1u : 2u);
    uint32_t function = cpu->regs[9] & 0xFFu;
    uint32_t a0 = cpu->regs[4];
    uint32_t a1 = cpu->regs[5];
    uint32_t return_address = cpu->regs[31];

    cpu->bios_calls[index][function]++;
    cpu->regs[2] = 0;

    if (vector == 0xB0u && function >= 0x07u && function <= 0x0Du) {
        event_call(cpu, function, a0, a1);
    } else if (vector == 0xA0u && function == 0x17u) {
        cpu->regs[2] = compare_strings(cpu, a0, a1, 0x10000u);
    } else if (vector == 0xA0u && function == 0x18u) {
        cpu->regs[2] = compare_strings(cpu, a0, a1, cpu->regs[6]);
    } else if (vector == 0xB0u && function == 0x12u) {
        cpu->pad_buffer[0] = a0;
        cpu->pad_buffer[1] = cpu->regs[6];
        cpu->regs[2] = 1;
    } else if (vector == 0xB0u && function == 0x13u) {
        cpu->pad_started = true;
    } else if (vector == 0xB0u && function == 0x14u) {
        cpu->pad_started = false;
    } else if (vector == 0xA0u && function == 0x2Fu) {
        cpu->random = cpu->random * 0x41C64E6Du + 0x3039u;
        cpu->regs[2] = (cpu->random >> 16) & 0x7FFFu;
    } else if (vector == 0xA0u && function == 0x30u) {
        cpu->random = a0;
    } else if (vector == 0xA0u && function == 0x49u) {
        gpu_gp0(&cpu->bus->gpu, a0);
    } else if (vector == 0xA0u && function == 0x13u) {
        for (unsigned i = 0; i < 12; i++)
            bus_write(cpu->bus, a0 + 4u * i, 4, cpu->regs[jump_registers[i]]);
    } else if (vector == 0xA0u && function == 0x14u) {
        load_jump_buffer(cpu, a0);
        cpu->regs[2] = a1;
        return_address = cpu->regs[31];
    } else if ((vector == 0xA0u && function == 0x3Cu) || (vector == 0xB0u && function == 0x3Du)) {
        fputc((int)(a0 & 0xFFu), stderr);
    } else if ((vector == 0xA0u && (function == 0x3Eu || function == 0x3Fu)) || (vector == 0xB0u && function == 0x3Fu)) {
        print_string(cpu, a0);
    } else if (vector == 0xB0u && function == 0x19u) {
        cpu->entry_hook = a0;
    } else if (vector == 0xB0u && function == 0x17u && cpu->in_exception) {
        memcpy(cpu->regs, cpu->saved_regs, sizeof cpu->regs);
        cpu->hi = cpu->saved_hi;
        cpu->lo = cpu->saved_lo;
        cpu->cop0[SR] |= 1u;
        cpu->in_exception = false;
        jump_to(cpu, cpu->saved_pc);
        return;
    }

    jump_to(cpu, return_address);
}

void kernel_syscall(Cpu *cpu)
{
    if (cpu->regs[4] == 1u) {
        cpu->regs[2] = (cpu->cop0[SR] & SR_ENABLED) == SR_ENABLED;
        cpu->cop0[SR] &= ~SR_ENABLED;
    } else if (cpu->regs[4] == 2u) {
        cpu->cop0[SR] |= SR_ENABLED;
    }
}

static void update_pads(Cpu *cpu)
{
    uint64_t frame = cpu->bus->hw.vblank_count;
    uint16_t buttons = 0xFFFFu;

    buttons &= (uint16_t)~cpu->pad_state;

    if (cpu->auto_press && frame % 180u < 8u)
        buttons &= (uint16_t)~((frame / 180u) & 1u ? 0x4000u : 0x0008u);

    if (cpu->pad_buffer[0]) {
        bus_write(cpu->bus, cpu->pad_buffer[0], 2, 0x4100u);
        bus_write(cpu->bus, cpu->pad_buffer[0] + 2u, 2, buttons);
    }

    if (cpu->pad_buffer[1])
        bus_write(cpu->bus, cpu->pad_buffer[1], 1, 0xFFu);
}

// Enters the handler the game registered, using its setjmp buffer.
void kernel_interrupt(Cpu *cpu)
{
    if (!(cpu->bus->hw.i_stat & cpu->bus->hw.i_mask))
        return;

    if (cpu->in_exception || !cpu->entry_hook || (cpu->cop0[SR] & SR_ENABLED) != SR_ENABLED)
        return;

    if (cpu->next_pc != cpu->pc + 4u)
        return;

    memcpy(cpu->saved_regs, cpu->regs, sizeof cpu->regs);
    cpu->saved_hi = cpu->hi;
    cpu->saved_lo = cpu->lo;
    cpu->saved_pc = cpu->pc;
    cpu->cop0[SR] &= ~1u;
    cpu->in_exception = true;
    cpu->interrupts++;

    if (cpu->pad_started)
        update_pads(cpu);

    load_jump_buffer(cpu, cpu->entry_hook);
    cpu->regs[2] = 1;
    jump_to(cpu, cpu->regs[31]);
}
