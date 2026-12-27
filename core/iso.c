// Finds the boot executable inside a raw (2352 bytes per sector) disc image.
#include "psx.h"
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

static uint32_t le32(const uint8_t *data)
{
    return data[0] | (data[1] << 8) | ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static bool read_data_sector(FILE *disc, uint32_t lba, uint8_t *out)
{
    return fseek(disc, (long)lba * 2352 + 24, SEEK_SET) == 0 && fread(out, 1, 2048, disc) == 2048;
}

// Looks up a file in the root directory of the ISO9660 volume.
static bool find_file(FILE *disc, const char *name, uint32_t *lba, uint32_t *size)
{
    uint8_t sector[2048];

    if (!read_data_sector(disc, 16, sector))
        return false;

    uint32_t directory = le32(sector + 156 + 2);
    uint32_t length = le32(sector + 156 + 10);

    for (uint32_t offset = 0; offset < length; offset += 2048) {
        if (!read_data_sector(disc, directory + offset / 2048, sector))
            return false;

        for (uint32_t at = 0; at < 2048 && sector[at] && at + sector[at] <= 2048; at += sector[at]) {
            const uint8_t *record = sector + at;
            size_t count = strlen(name);

            if (record[32] >= count && !memcmp(record + 33, name, count)
                && (record[32] == count || record[33 + count] == ';')) {
                *lba = le32(record + 2);
                *size = le32(record + 10);
                return true;
            }
        }
    }

    return false;
}

// Reads SYSTEM.CNF, then loads the executable it names.
bool iso_boot(FILE *disc, Bus *bus, Cpu *cpu)
{
    uint8_t sector[2048];
    uint32_t lba, size;
    char name[32] = "PSX.EXE";

    if (find_file(disc, "SYSTEM.CNF", &lba, &size) && read_data_sector(disc, lba, sector)) {
        sector[2047] = 0;
        char *value = strstr((char *)sector, "cdrom:");

        if (value) {
            value += 6;

            while (*value == '\\' || *value == '/')
                value++;

            size_t i = 0;

            while (i < sizeof name - 1 && value[i] && value[i] != ';' && !isspace((unsigned char)value[i])) {
                name[i] = value[i];
                i++;
            }

            name[i] = 0;
        }
    }

    if (!find_file(disc, name, &lba, &size) || size < 0x800 || size > RAM_SIZE + 0x800u)
        return false;

    uint8_t *data = malloc((size + 2047u) & ~2047u);

    if (!data)
        return false;

    bool ok = true;

    for (uint32_t offset = 0; ok && offset < size; offset += 2048)
        ok = read_data_sector(disc, lba + offset / 2048, data + offset);

    ok = ok && exe_load_memory(data, size, bus, cpu);
    free(data);
    return ok;
}
