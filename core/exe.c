// Loads a PS-X EXE image into RAM and sets the initial CPU registers.
#include "psx.h"
#include <string.h>

static uint32_t header_word(const uint8_t *data, uint32_t offset)
{
    return data[offset] | (data[offset + 1] << 8) | ((uint32_t)data[offset + 2] << 16) | ((uint32_t)data[offset + 3] << 24);
}

bool exe_load_memory(const uint8_t *data, uint32_t size, Bus *bus, Cpu *cpu)
{
    if (size < 0x800 || memcmp(data, "PS-X EXE", 8) != 0)
        return false;

    uint32_t text_size = header_word(data, 0x1C);
    uint32_t stack = header_word(data, 0x30) + header_word(data, 0x34);

    if (text_size > size - 0x800 || !bus_load(bus, header_word(data, 0x18), data + 0x800, text_size))
        return false;

    cpu_reset(cpu, bus, header_word(data, 0x10), header_word(data, 0x14), stack ? stack : 0x801FFF00u);
    return true;
}
