// Ties the parts together for a frontend.
#include "emulator.h"
#include <string.h>
#include "rtc.h"

Bus bus;
Cpu cpu;

bool emu_start(FILE *disc, FILE *cue)
{
    memset(&bus, 0, sizeof bus);

    if (!cd_open(&bus.cd, disc, cue) || !iso_boot(disc, &bus, &cpu))
        return false;

    run_init();
    gte_warp = 0;
    return true;
}

// Runs until the next vertical blank.
void emu_run_frame(void)
{
    uint64_t frame = bus.hw.vblank_count;

    while (bus.hw.vblank_count == frame)
        run_step(&cpu);
}

// One bit per button, set while pressed, in the order of the PS1 pad word.
void emu_set_pad(uint16_t buttons)
{
    cpu.pad_state = buttons;
}

void emu_frame_size(int *width, int *height)
{
    static const int widths[4] = { 256, 320, 512, 640 };

    *width = (bus.gpu.display_mode & 64) ? 368 : widths[bus.gpu.display_mode & 3];
    *height = (bus.gpu.display_mode & 4) ? 480 : 240;
}

// Converts the visible part of video memory to RGBA8888.
void emu_copy_frame(uint32_t *pixels, int stride)
{
    int width, height;
    emu_frame_size(&width, &height);

    for (int y = 0; y < height; y++) {
        const uint16_t *row = &bus.gpu.vram[((bus.gpu.display_y + y) & 511) * 1024];
        uint32_t *out = pixels + y * stride;

        for (int x = 0; x < width; x++) {
            uint32_t rgb = 0;

            if (bus.gpu.display_mode & 16) {
                for (int i = 0; i < 3; i++) {
                    int at = x * 3 + i;
                    rgb |= (uint32_t)((row[(bus.gpu.display_x + at / 2) & 1023] >> (8 * (at & 1))) & 255) << (8 * i);
                }
            } else {
                uint16_t color = row[(bus.gpu.display_x + x) & 1023];
                rgb = ((color & 31u) << 3) | (((color >> 5) & 31u) << 11) | (((color >> 10) & 31u) << 19);
            }

            out[x] = 0xFF000000u | rgb;
        }
    }
}

int emu_take_audio(int16_t *out, int capacity)
{
    int count = bus.spu.output_count < capacity ? bus.spu.output_count : capacity;

    memcpy(out, bus.spu.output, (size_t)count * sizeof *out);
    bus.spu.output_count = 0;
    return count;
}
