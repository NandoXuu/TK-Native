// R3000 instruction semantics, shared by the interpreter and the recompiled code.
#ifndef EXEC_H
#define EXEC_H

#include "psx.h"
#include <stdio.h>

#define UNKNOWN_LOG_LIMIT 64u
#define SYSCALL_LOG_LIMIT 64u

static inline uint32_t sign8(uint32_t value)
{
    return (uint32_t)(int32_t)(int8_t)(uint8_t)value;
}

static inline uint32_t sign16(uint32_t value)
{
    return (uint32_t)(int32_t)(int16_t)(uint16_t)value;
}

static inline void unknown(Cpu *cpu, uint32_t address, uint32_t word)
{
    cpu->unknown_instructions++;

    if (cpu->unknown_instructions <= UNKNOWN_LOG_LIMIT)
        fprintf(stderr, "unknown instruction at %08X: %08X\n", address, word);
}

static inline __attribute__((always_inline)) void exec(Cpu *cpu, uint32_t address, uint32_t word)
{
    Bus *bus = cpu->bus;
    uint32_t *r = cpu->regs;
    uint32_t op = word >> 26;
    uint32_t rs = (word >> 21) & 31u;
    uint32_t rt = (word >> 16) & 31u;
    uint32_t rd = (word >> 11) & 31u;
    uint32_t sh = (word >> 6) & 31u;
    uint32_t fn = word & 63u;
    uint32_t imm = word & 0xFFFFu;
    uint32_t simm = sign16(imm);
    uint32_t addr;

    switch (op) {
    case 0x00:
        switch (fn) {
        case 0x00: r[rd] = r[rt] << sh; break;
        case 0x02: r[rd] = r[rt] >> sh; break;
        case 0x03: r[rd] = (uint32_t)((int32_t)r[rt] >> sh); break;
        case 0x04: r[rd] = r[rt] << (r[rs] & 31u); break;
        case 0x06: r[rd] = r[rt] >> (r[rs] & 31u); break;
        case 0x07: r[rd] = (uint32_t)((int32_t)r[rt] >> (r[rs] & 31u)); break;
        case 0x08: cpu->next_pc = r[rs]; break;
        case 0x09: {
            uint32_t destination = r[rs];
            r[rd] = address + 8u;
            cpu->next_pc = destination;
        } break;
        case 0x0C:
            cpu->syscalls++;
            kernel_syscall(cpu);
            break;
        case 0x0D:
            cpu->syscalls++;
            if (cpu->syscalls <= SYSCALL_LOG_LIMIT)
                fprintf(stderr, "break at %08X\n", address);
            break;
        case 0x10: r[rd] = cpu->hi; break;
        case 0x11: cpu->hi = r[rs]; break;
        case 0x12: r[rd] = cpu->lo; break;
        case 0x13: cpu->lo = r[rs]; break;
        case 0x18: {
            int64_t product = (int64_t)(int32_t)r[rs] * (int64_t)(int32_t)r[rt];
            cpu->lo = (uint32_t)product;
            cpu->hi = (uint32_t)((uint64_t)product >> 32);
        } break;
        case 0x19: {
            uint64_t product = (uint64_t)r[rs] * (uint64_t)r[rt];
            cpu->lo = (uint32_t)product;
            cpu->hi = (uint32_t)(product >> 32);
        } break;
        case 0x1A: {
            int32_t numerator = (int32_t)r[rs];
            int32_t denominator = (int32_t)r[rt];

            if (denominator == 0) {
                cpu->lo = numerator < 0 ? 1u : 0xFFFFFFFFu;
                cpu->hi = (uint32_t)numerator;
            } else if (numerator == INT32_MIN && denominator == -1) {
                cpu->lo = 0x80000000u;
                cpu->hi = 0;
            } else {
                cpu->lo = (uint32_t)(numerator / denominator);
                cpu->hi = (uint32_t)(numerator % denominator);
            }
        } break;
        case 0x1B: {
            uint32_t numerator = r[rs];
            uint32_t denominator = r[rt];

            if (denominator == 0) {
                cpu->lo = 0xFFFFFFFFu;
                cpu->hi = numerator;
            } else {
                cpu->lo = numerator / denominator;
                cpu->hi = numerator % denominator;
            }
        } break;
        case 0x20: case 0x21: r[rd] = r[rs] + r[rt]; break;
        case 0x22: case 0x23: r[rd] = r[rs] - r[rt]; break;
        case 0x24: r[rd] = r[rs] & r[rt]; break;
        case 0x25: r[rd] = r[rs] | r[rt]; break;
        case 0x26: r[rd] = r[rs] ^ r[rt]; break;
        case 0x27: r[rd] = ~(r[rs] | r[rt]); break;
        case 0x2A: r[rd] = (int32_t)r[rs] < (int32_t)r[rt]; break;
        case 0x2B: r[rd] = r[rs] < r[rt]; break;
        default: unknown(cpu, address, word); break;
        }
        break;

    case 0x01: {
        bool link = (rt & 0x10u) != 0;
        bool greater_equal = (rt & 0x01u) != 0;
        bool valid = (rt & 0x0Eu) == 0;
        int32_t value = (int32_t)r[rs];

        if (!valid) {
            unknown(cpu, address, word);
            break;
        }

        if (link)
            r[31] = address + 8u;

        bool taken = greater_equal ? value >= 0 : value < 0;
        if (taken)
            cpu->next_pc = address + 4u + (simm << 2);
    } break;

    case 0x02:
        cpu->next_pc = ((address + 4u) & 0xF0000000u) | ((word & 0x03FFFFFFu) << 2);
        break;

    case 0x03:
        r[31] = address + 8u;
        cpu->next_pc = ((address + 4u) & 0xF0000000u) | ((word & 0x03FFFFFFu) << 2);
        break;

    case 0x04:
        if (r[rs] == r[rt]) cpu->next_pc = address + 4u + (simm << 2);
        break;

    case 0x05:
        if (r[rs] != r[rt]) cpu->next_pc = address + 4u + (simm << 2);
        break;

    case 0x06:
        if ((int32_t)r[rs] <= 0) cpu->next_pc = address + 4u + (simm << 2);
        break;

    case 0x07:
        if ((int32_t)r[rs] > 0) cpu->next_pc = address + 4u + (simm << 2);
        break;

    case 0x08: r[rt] = r[rs] + simm; break;
    case 0x09: r[rt] = r[rs] + simm; break;
    case 0x0A: r[rt] = (int32_t)r[rs] < (int32_t)simm; break;
    case 0x0B: r[rt] = r[rs] < simm; break;
    case 0x0C: r[rt] = r[rs] & imm; break;
    case 0x0D: r[rt] = r[rs] | imm; break;
    case 0x0E: r[rt] = r[rs] ^ imm; break;
    case 0x0F: r[rt] = imm << 16; break;

    case 0x10:
        if (rs == 0x00u) {
            r[rt] = cpu->cop0[rd];
        } else if (rs == 0x04u) {
            cpu->cop0[rd] = r[rt];
        } else if (rs == 0x10u && fn == 0x10u) {
            cpu->cop0[12] = (cpu->cop0[12] & ~0x0Fu) | ((cpu->cop0[12] >> 2) & 0x0Fu);
        } else {
            unknown(cpu, address, word);
        }
        break;

    case 0x12:
        if (word & 0x02000000u) {
            cpu->gte_commands++;
            gte_command(&cpu->gte, word);
            break;
        }

        if (rs == 0x00u)
            r[rt] = gte_read(&cpu->gte, rd);
        else if (rs == 0x02u)
            r[rt] = gte_read(&cpu->gte, rd + 32u);
        else if (rs == 0x04u)
            gte_write(&cpu->gte, rd, r[rt]);
        else if (rs == 0x06u)
            gte_write(&cpu->gte, rd + 32u, r[rt]);
        else
            unknown(cpu, address, word);
        break;

    case 0x20:
        addr = r[rs] + simm;
        r[rt] = sign8(bus_read(bus, addr, 1));
        break;

    case 0x21:
        addr = r[rs] + simm;
        r[rt] = sign16(bus_read(bus, addr, 2));
        break;

    case 0x22: {
        addr = r[rs] + simm;
        uint32_t n = addr & 3u;
        uint32_t memory = bus_read(bus, addr & ~3u, 4);
        uint32_t shift = 8u * (3u - n);
        uint32_t kept = r[rt] & ((1u << shift) - 1u);
        r[rt] = (memory << shift) | kept;
    } break;

    case 0x23:
        addr = r[rs] + simm;
        r[rt] = bus_read(bus, addr, 4);
        break;

    case 0x24:
        addr = r[rs] + simm;
        r[rt] = bus_read(bus, addr, 1);
        break;

    case 0x25:
        addr = r[rs] + simm;
        r[rt] = bus_read(bus, addr, 2);
        break;

    case 0x26: {
        addr = r[rs] + simm;
        uint32_t n = addr & 3u;
        uint32_t memory = bus_read(bus, addr & ~3u, 4);
        uint32_t kept = n == 0 ? 0u : (r[rt] & (0xFFFFFFFFu << (32u - 8u * n)));
        r[rt] = (memory >> (8u * n)) | kept;
    } break;

    case 0x28:
        addr = r[rs] + simm;
        bus_write(bus, addr, 1, r[rt]);
        break;

    case 0x29:
        addr = r[rs] + simm;
        bus_write(bus, addr, 2, r[rt]);
        break;

    case 0x2A: {
        addr = r[rs] + simm;
        uint32_t n = addr & 3u;
        uint32_t memory = bus_read(bus, addr & ~3u, 4);
        uint32_t low_mask = n == 3u ? 0xFFFFFFFFu : ((1u << (8u * (n + 1u))) - 1u);
        uint32_t value = (memory & ~low_mask) | (r[rt] >> (8u * (3u - n)));
        bus_write(bus, addr & ~3u, 4, value);
    } break;

    case 0x2B:
        addr = r[rs] + simm;
        bus_write(bus, addr, 4, r[rt]);
        break;

    case 0x2E: {
        addr = r[rs] + simm;
        uint32_t n = addr & 3u;
        uint32_t memory = bus_read(bus, addr & ~3u, 4);
        uint32_t value = (memory & ((1u << (8u * n)) - 1u)) | (r[rt] << (8u * n));
        bus_write(bus, addr & ~3u, 4, value);
    } break;

    case 0x32:
        gte_write(&cpu->gte, rt, bus_read(bus, r[rs] + simm, 4));
        break;

    case 0x3A:
        bus_write(bus, r[rs] + simm, 4, gte_read(&cpu->gte, rt));
        break;

    default:
        unknown(cpu, address, word);
        break;
    }
}

#define STEP(address, word) do { \
    c->pc = c->next_pc; \
    c->next_pc = c->pc + 4u; \
    exec(c, address, word); \
    c->regs[0] = 0; \
} while (0)

#endif
