#include "block.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "exec.h"

#define CODE_SIZE (32u << 20)
#define MAX_COUNT 64u
#define AT(field) ((uint32_t)offsetof(Cpu, field) / 4u)

typedef struct Compiled {
    uint32_t address, count;
    void (*run)(Cpu *);
    uint32_t words[];
} Compiled;

static Compiled *table[RAM_SIZE / 4u];
static uint8_t *arena;
static size_t used;
static uint64_t fallback;
static uint32_t *out;

void run_init(void)
{
    if (!arena) {
        void *memory = mmap(NULL, CODE_SIZE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        arena = memory == MAP_FAILED ? NULL : memory;
    }
    memset(table, 0, sizeof table);
    used = 0;
    fallback = 0;
}

uint64_t run_fallback_count(void)
{
    return fallback;
}

static void helper(Cpu *c, uint32_t address, uint32_t word)
{
    exec(c, address, word);
    c->regs[0] = 0;
}

static void advance(Cpu *c)
{
    c->pc = c->next_pc;
    c->next_pc = c->pc + 4u;
}

static void emit(uint32_t code)
{
    *out++ = code;
}

static void load(uint32_t reg, uint32_t slot)
{
    emit(0xB9400000u | slot << 10 | 19u << 5 | reg);
}

static void store(uint32_t reg, uint32_t slot)
{
    emit(0xB9000000u | slot << 10 | 19u << 5 | reg);
}

static void constant(uint32_t reg, uint32_t value)
{
    emit(0x52800000u | (value & 0xFFFFu) << 5 | reg);
    emit(0x72A00000u | (value >> 16) << 5 | reg);
}

static void call(uintptr_t target)
{
    emit(0xAA1303E0u);
    for (uint32_t i = 0; i < 4; i++)
        emit((i ? 0xF2800000u : 0xD2800000u) | i << 21 | (uint32_t)((target >> (16 * i)) & 0xFFFF) << 5 | 16u);
    emit(0xD63F0200u);
}

static void set_pc(uint32_t address)
{
    constant(9, address);
    store(9, AT(pc));
    constant(9, address + 4u);
    store(9, AT(next_pc));
}

static bool native(uint32_t word)
{
    uint32_t op = word >> 26, rs = (word >> 21) & 31u, rt = (word >> 16) & 31u;
    uint32_t rd = (word >> 11) & 31u, sh = (word >> 6) & 31u, fn = word & 63u, imm = word & 0xFFFFu;
    uint32_t code, dest = rt, left = rs, value = imm;
    int right = -1, condition = -1;

    if (op == 0) {
        dest = rd;
        right = (int)rt;
        switch (fn) {
        case 0x00: code = 0x1AC02000u; left = rt; right = -1; value = sh; break;
        case 0x02: code = 0x1AC02400u; left = rt; right = -1; value = sh; break;
        case 0x03: code = 0x1AC02800u; left = rt; right = -1; value = sh; break;
        case 0x04: code = 0x1AC02000u; left = rt; right = (int)rs; break;
        case 0x06: code = 0x1AC02400u; left = rt; right = (int)rs; break;
        case 0x07: code = 0x1AC02800u; left = rt; right = (int)rs; break;
        case 0x20: case 0x21: code = 0x0B000000u; break;
        case 0x22: case 0x23: code = 0x4B000000u; break;
        case 0x24: code = 0x0A000000u; break;
        case 0x25: code = 0x2A000000u; break;
        case 0x26: code = 0x4A000000u; break;
        case 0x27: code = 0x2A000000u; break;
        case 0x2A: code = 0x6B000000u; condition = 0xA; break;
        case 0x2B: code = 0x6B000000u; condition = 0x2; break;
        default: return false;
        }
    } else {
        switch (op) {
        case 0x08: case 0x09: code = 0x0B000000u; value = sign16(imm); break;
        case 0x0A: code = 0x6B000000u; value = sign16(imm); condition = 0xA; break;
        case 0x0B: code = 0x6B000000u; value = sign16(imm); condition = 0x2; break;
        case 0x0C: code = 0x0A000000u; break;
        case 0x0D: code = 0x2A000000u; break;
        case 0x0E: code = 0x4A000000u; break;
        case 0x0F: code = 0x2A000000u; left = 0; value = imm << 16; break;
        default: return false;
        }
    }

    if (dest == 0)
        return true;

    load(9, AT(regs) + left);
    if (right < 0)
        constant(10, value);
    else
        load(10, AT(regs) + (uint32_t)right);
    emit(code | 10u << 16 | 9u << 5 | (condition < 0 ? 11u : 31u));
    if (condition >= 0)
        emit(0x1A9F07E0u | (uint32_t)condition << 12 | 11u);
    if (op == 0 && fn == 0x27)
        emit(0x2A2B03EBu);
    store(11, AT(regs) + dest);
    return true;
}

static bool is_branch(uint32_t word)
{
    uint32_t op = word >> 26, fn = word & 63u;
    return (op >= 1 && op <= 7) || (op == 0 && (fn == 8 || fn == 9));
}

static Compiled *translate(Cpu *cpu, uint32_t pc, uint32_t phys)
{
    uint32_t words[MAX_COUNT + 1], count = 0;
    bool branch = false;

    while (count < MAX_COUNT && phys + 4u * count + 4u < RAM_SIZE) {
        uint32_t word;
        memcpy(&word, cpu->bus->ram + phys + 4u * count, 4);
        words[count++] = word;
        if (branch)
            break;
        branch = is_branch(word);
        uint32_t op = word >> 26, fn = word & 63u;
        if (op == 0x10 || (op == 0 && (fn == 0x0C || fn == 0x0D)))
            break;
        if (count == MAX_COUNT - 1u && !branch)
            break;
    }

    if (used + 65536u > CODE_SIZE) {
        memset(table, 0, sizeof table);
        used = 0;
    }

    Compiled *block = (Compiled *)(arena + used);
    block->address = pc;
    block->count = count;
    memcpy(block->words, words, 4u * count);
    uintptr_t start = ((uintptr_t)(block->words + count) + 15u) & ~(uintptr_t)15u;
    out = (uint32_t *)start;

    emit(0xA9BE7BFDu);
    emit(0xF9000BF3u);
    emit(0xAA0003F3u);
    bool delay = false, current = false;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t address = pc + 4u * i;
        if (delay) {
            call((uintptr_t)advance);
            current = true;
        }
        if (!native(words[i])) {
            if (!delay)
                set_pc(address + 4u);
            constant(1, address);
            constant(2, words[i]);
            call((uintptr_t)helper);
            current = true;
        } else if (!delay) {
            current = false;
        }
        delay = is_branch(words[i]);
    }
    if (!current)
        set_pc(pc + 4u * count);
    emit(0xF9400BF3u);
    emit(0xA8C27BFDu);
    emit(0xD65F03C0u);

    __builtin___clear_cache((char *)start, (char *)out);
    block->run = (void (*)(Cpu *))start;
    used = (((size_t)((uint8_t *)out - arena)) + 15u) & ~(size_t)15u;
    table[phys >> 2] = block;
    return block;
}

uint32_t run_step(Cpu *cpu)
{
    uint32_t pc = cpu->pc;
    uint32_t phys = pc & 0x1FFFFFFFu;

    if (arena && cpu->next_pc == pc + 4u && phys >= 0x1000u && phys < RAM_SIZE - 4u && !(pc & 3u)) {
        Compiled *block = table[phys >> 2];
        if (!block || block->address != pc || memcmp(cpu->bus->ram + phys, block->words, 4u * block->count) != 0)
            block = translate(cpu, pc, phys);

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

    fallback++;
    cpu_step(cpu);
    return 1;
}
