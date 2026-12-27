// Small public interface used by the command line tool and the Android app.
#ifndef EMULATOR_H
#define EMULATOR_H

#include "block.h"

extern Bus bus;
extern Cpu cpu;

bool emu_start(FILE *disc, FILE *cue);
void emu_run_frame(void);
void emu_set_pad(uint16_t buttons);
void emu_frame_size(int *width, int *height);
void emu_copy_frame(uint32_t *pixels, int stride);
int emu_take_audio(int16_t *out, int capacity);

#endif
