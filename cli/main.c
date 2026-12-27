// Headless runner: used to test the core and to record blocks for the recompiler.
#include "emulator.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>

static FILE *open_cue(const char *disc_path)
{
    char path[1024];
    size_t length = strlen(disc_path);

    if (length < 4 || length >= sizeof path)
        return NULL;

    memcpy(path, disc_path, length + 1);
    memcpy(path + length - 3, "cue", 3);
    return fopen(path, "r");
}

static void save_screen(const char *directory, unsigned long frame)
{
    static uint32_t pixels[640 * 480];
    char path[1024];
    int width, height;

    emu_frame_size(&width, &height);
    emu_copy_frame(pixels, width);
    snprintf(path, sizeof path, "%s/frame%05lu.ppm", directory, frame);
    FILE *file = fopen(path, "wb");

    if (!file)
        return;

    fprintf(file, "P6\n%d %d\n255\n", width, height);

    for (int i = 0; i < width * height; i++)
        fwrite(&pixels[i], 1, 3, file);

    fclose(file);
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <disc.bin> [-f frames] [-a] [-r blocks.bin] [-s dir] [-w audio.raw]\n", argv[0]);
        return 1;
    }

    unsigned long frames = 600;
    const char *screens = NULL;
    FILE *audio = NULL;
    static Recorder recorder;
    bool auto_press = false;

    for (int i = 2; i < argc; i++) {
        bool has_value = i + 1 < argc;

        if (!strcmp(argv[i], "-a"))
            auto_press = true;
        else if (!strcmp(argv[i], "-f") && has_value)
            frames = strtoul(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "-s") && has_value)
            screens = argv[++i];
        else if (!strcmp(argv[i], "-r") && has_value)
            recorder.file = fopen(argv[++i], "wb");
        else if (!strcmp(argv[i], "-w") && has_value)
            audio = fopen(argv[++i], "wb");
    }

    if (!emu_start(fopen(argv[1], "rb"), open_cue(argv[1]))) {
        fprintf(stderr, "could not boot %s\n", argv[1]);
        return 1;
    }

    cpu.auto_press = auto_press;

    static int16_t samples[SPU_OUTPUT_SIZE];
    unsigned long long loud = 0;
    struct timespec begin, end;
    clock_gettime(CLOCK_MONOTONIC, &begin);

    while (bus.hw.vblank_count < frames) {
        uint64_t frame = bus.hw.vblank_count;

        if (recorder.file) {
            while (bus.hw.vblank_count == frame) {
                record_step(&recorder, &cpu);
                cpu_step(&cpu);
            }
        } else {
            emu_run_frame();
        }

        int count = emu_take_audio(samples, SPU_OUTPUT_SIZE);

        for (int i = 0; i < count; i++)
            loud += samples[i] != 0;

        if (audio)
            fwrite(samples, sizeof *samples, (size_t)count, audio);

        if (screens && bus.hw.vblank_count % 300 == 0)
            save_screen(screens, (unsigned long)bus.hw.vblank_count);
    }

    clock_gettime(CLOCK_MONOTONIC, &end);
    double wall = (double)(end.tv_sec - begin.tv_sec) + (double)(end.tv_nsec - begin.tv_nsec) / 1e9;

    if (recorder.file)
        fclose(recorder.file);

    if (audio)
        fclose(audio);

    printf("frames: %lu  time: %.1f s  speed: %.0f%%\n", frames, wall, 100.0 * ((double)frames / 59.94) / wall);
    printf("non-silent samples: %llu  unknown instructions: %llu\n", loud, (unsigned long long)cpu.unknown_instructions);
    printf("audio play commands: %llu  compiled blocks: %u\n", (unsigned long long)bus.cd.commands[3], generated_block_count);
    return 0;
}
