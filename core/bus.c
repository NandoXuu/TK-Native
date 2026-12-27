// Memory map: RAM, scratchpad and hardware registers.
#include "psx.h"
#include <stdio.h>
#include <string.h>

#define SCRATCH_BASE 0x1F800000u
#define IO_BASE 0x1F801000u
#define IO_END 0x1F804000u
#define UNMAPPED_LOG_LIMIT 64u

static uint32_t read_buffer(const uint8_t *buffer, uint32_t offset, unsigned width, uint32_t mask)
{
    uint32_t value = 0;

    for (unsigned i = 0; i < width; i++)
        value |= (uint32_t)buffer[(offset + i) & mask] << (8 * i);

    return value;
}

static void write_buffer(uint8_t *buffer, uint32_t offset, unsigned width, uint32_t value, uint32_t mask)
{
    for (unsigned i = 0; i < width; i++)
        buffer[(offset + i) & mask] = (uint8_t)(value >> (8 * i));
}

static void record_io(Bus *bus, uint32_t address, unsigned width, uint32_t value, bool write)
{
    for (uint32_t i = 0; i < bus->io_log_count; i++) {
        IoRecord *record = &bus->io_log[i];

        if (record->address == address && record->width == width && record->write == write) {
            record->count++;
            record->value = value;
            return;
        }
    }

    if (bus->io_log_count < IO_LOG_CAPACITY) {
        IoRecord *record = &bus->io_log[bus->io_log_count++];
        record->address = address;
        record->value = value;
        record->count = 1;
        record->width = (uint8_t)width;
        record->write = write;
    }

    if (bus->trace)
        fprintf(stderr, "io %s %08X w%u = %08X\n", write ? "write" : "read", address, width, value);
}

static void log_unmapped(Bus *bus, uint32_t address, unsigned width, uint32_t value, bool write)
{
    bus->unmapped_accesses++;

    if (bus->unmapped_accesses <= UNMAPPED_LOG_LIMIT)
        fprintf(stderr, "unmapped access %s %08X w%u = %08X\n",
                write ? "write" : "read", address, width, value);
}

uint32_t bus_read(Bus *bus, uint32_t address, unsigned width)
{
    uint32_t phys = address & 0x1FFFFFFFu;

    if (phys < 0x00800000u)
        return read_buffer(bus->ram, phys, width, RAM_SIZE - 1);

    if (phys >= SCRATCH_BASE && phys < SCRATCH_BASE + SCRATCH_SIZE)
        return read_buffer(bus->scratch, phys - SCRATCH_BASE, width, SCRATCH_SIZE - 1);

    if (phys >= IO_BASE && phys < IO_END) {
        uint32_t value = 0;
        if (phys >= 0x1F801800u && phys < 0x1F801804u)
            value = cd_read(&bus->cd, phys & 3u);
        else if (phys >= 0x1F801C00u && phys < 0x1F802000u)
            value = spu_read(&bus->spu, phys & ~1u) | (width == 4 ? (uint32_t)spu_read(&bus->spu, phys + 2u) << 16 : 0);
        else
            hw_read(bus, phys, &value);
        if (width < 4)
            value &= (1u << (8u * width)) - 1u;
        record_io(bus, phys, width, value, false);
        return value;
    }

    log_unmapped(bus, phys, width, 0, false);
    return 0;
}

void bus_write(Bus *bus, uint32_t address, unsigned width, uint32_t value)
{
    uint32_t phys = address & 0x1FFFFFFFu;

    if (phys < 0x00800000u) {
        write_buffer(bus->ram, phys, width, value, RAM_SIZE - 1);
        return;
    }

    if (phys >= SCRATCH_BASE && phys < SCRATCH_BASE + SCRATCH_SIZE) {
        write_buffer(bus->scratch, phys - SCRATCH_BASE, width, value, SCRATCH_SIZE - 1);
        return;
    }

    if (phys >= IO_BASE && phys < IO_END) {
        record_io(bus, phys, width, value, true);
        if (phys >= 0x1F801800u && phys < 0x1F801804u)
            cd_write(&bus->cd, phys & 3u, (uint8_t)value);
        else if (phys >= 0x1F801C00u && phys < 0x1F802000u) {
            spu_write(&bus->spu, phys & ~1u, (uint16_t)value);
            if (width == 4)
                spu_write(&bus->spu, phys + 2u, (uint16_t)(value >> 16));
        }
        else if (phys == 0x1F801810u)
            gpu_gp0(&bus->gpu, value);
        else if (phys == 0x1F801814u)
            gpu_gp1(&bus->gpu, value);
        else
            hw_write(bus, phys, value);
        return;
    }

    log_unmapped(bus, phys, width, value, true);
}

bool bus_load(Bus *bus, uint32_t address, const uint8_t *data, uint32_t size)
{
    uint32_t phys = address & 0x1FFFFFFFu;

    if (phys >= RAM_SIZE || size > RAM_SIZE - phys)
        return false;

    memcpy(bus->ram + phys, data, size);
    return true;
}
