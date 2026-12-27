// Shared types for the emulated console.
#ifndef PSX_H
#define PSX_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#define RAM_SIZE (2u * 1024u * 1024u)
#define SCRATCH_SIZE 1024u
#define IO_LOG_CAPACITY 512u

typedef struct IoRecord {
    uint32_t address;
    uint32_t value;
    uint64_t count;
    uint8_t width;
    bool write;
} IoRecord;

#define CD_QUEUE 4

typedef struct CdEvent {
    uint8_t irq;
    uint8_t size;
    uint8_t data[8];
    int32_t delay;
} CdEvent;

typedef struct Cd {
    FILE *disc;
    CdEvent events[CD_QUEUE];
    int queued;
    uint8_t index, stat, mode, flag, enable;
    uint8_t params[16];
    uint32_t param_count;
    uint8_t response[8];
    uint32_t response_size, response_pos;
    uint8_t sector[2352];
    uint8_t data[2340];
    uint32_t data_size, data_pos;
    uint32_t seek, lba, end;
    uint32_t tracks;
    uint32_t track_start[100];
    bool reading;
    bool playing, muted;
    uint32_t audio_lba, audio_end, audio_position;
    uint8_t audio[2352];
    int32_t read_timer;
    uint64_t sectors_read;
    uint64_t commands[32];
} Cd;

typedef struct Gpu {
    uint16_t vram[1024 * 512];
    uint32_t fifo[16];
    int fifo_count;
    uint32_t page;
    int left, top, right, bottom, offset_x, offset_y;
    uint32_t load_x, load_y, load_width, load_height, load_pos, load_left;
    uint32_t display_x, display_y, display_mode;
    bool polyline;
    uint64_t commands;
} Gpu;

#define MDEC_CAPACITY 131072u

typedef struct Mdec {
    uint32_t command, remaining, length, position;
    uint16_t input[MDEC_CAPACITY];
    uint8_t quant_luma[64], quant_color[64];
    int16_t scale[64];
    uint8_t output[768];
    uint32_t output_size, output_pos;
} Mdec;

#define SPU_RAM_SIZE (512u * 1024u)
#define SPU_OUTPUT_SIZE 8192

enum { PHASE_OFF, PHASE_ATTACK, PHASE_DECAY, PHASE_SUSTAIN, PHASE_RELEASE };

typedef struct Voice {
    uint32_t address, repeat, pitch, counter;
    int level, phase, older[2];
    uint8_t flags;
    int16_t samples[28];
} Voice;

typedef struct Spu {
    uint8_t ram[SPU_RAM_SIZE];
    uint16_t regs[0x200];
    Voice voices[24];
    uint32_t transfer, ended, cycles;
    int16_t output[SPU_OUTPUT_SIZE];
    int output_count;
} Spu;

typedef struct Hw {
    uint32_t i_stat;
    uint32_t i_mask;
    uint32_t timer_value[3];
    uint32_t timer_mode[3];
    uint32_t timer_target[3];
    uint32_t timer_rem[3];
    uint32_t dma[7][4];
    uint32_t dpcr;
    uint32_t dicr;
    uint32_t vblank_acc;
    uint32_t odd_frame;
    uint64_t vblank_count;
    uint64_t dma_skipped[7];
} Hw;

typedef struct Bus {
    Hw hw;
    Cd cd;
    Gpu gpu;
    Mdec mdec;
    Spu spu;
    uint8_t ram[RAM_SIZE];
    uint8_t scratch[SCRATCH_SIZE];
    IoRecord io_log[IO_LOG_CAPACITY];
    uint32_t io_log_count;
    uint64_t unmapped_accesses;
    bool trace;
} Bus;

#define EVENT_CAPACITY 16

typedef struct Event {
    uint32_t class_id;
    uint32_t spec;
    uint32_t mode;
    bool open;
    bool enabled;
    bool ready;
} Event;

typedef struct Gte {
    uint32_t data[32];
    uint32_t control[32];
} Gte;

typedef struct Cpu {
    Gte gte;
    Event events[EVENT_CAPACITY];
    uint32_t regs[32];
    uint32_t pc;
    uint32_t next_pc;
    uint32_t hi;
    uint32_t lo;
    uint32_t cop0[32];
    uint64_t cycles;
    uint64_t unknown_instructions;
    uint64_t syscalls;
    uint64_t gte_commands;
    uint32_t bios_calls[3][256];
    uint32_t entry_hook;
    uint32_t saved_regs[32];
    uint32_t saved_hi;
    uint32_t saved_lo;
    uint32_t saved_pc;
    bool in_exception;
    uint64_t interrupts;
    uint32_t random;
    uint32_t pad_buffer[2];
    bool pad_started;
    bool auto_press;
    uint16_t pad_state;
    Bus *bus;
} Cpu;

uint32_t bus_read(Bus *bus, uint32_t address, unsigned width);
void bus_write(Bus *bus, uint32_t address, unsigned width, uint32_t value);
bool bus_load(Bus *bus, uint32_t address, const uint8_t *data, uint32_t size);

void cpu_reset(Cpu *cpu, Bus *bus, uint32_t pc, uint32_t gp, uint32_t sp);
void cpu_step(Cpu *cpu);

void hw_tick(Hw *hw, uint32_t cycles);
bool hw_read(Bus *bus, uint32_t address, uint32_t *value);
bool hw_write(Bus *bus, uint32_t address, uint32_t value);

bool cd_open(Cd *cd, FILE *disc, FILE *cue);
void cd_audio_sample(Cd *cd, int *left, int *right);
void cd_tick(Cd *cd, Hw *hw, uint32_t cycles);
uint8_t cd_read(Cd *cd, unsigned port);
void cd_write(Cd *cd, unsigned port, uint8_t value);
uint8_t cd_data_byte(Cd *cd);

void gpu_gp0(Gpu *gpu, uint32_t word);
void gpu_gp1(Gpu *gpu, uint32_t word);
bool gpu_save(const Gpu *gpu, const char *path, bool whole);

void mdec_write(Mdec *mdec, uint32_t value);
uint32_t mdec_read(Mdec *mdec);
uint32_t mdec_status(const Mdec *mdec);
void mdec_reset(Mdec *mdec);

void gte_command(Gte *gte, uint32_t word);
uint32_t gte_read(const Gte *gte, unsigned index);
void gte_write(Gte *gte, unsigned index, uint32_t value);

void kernel_call(Cpu *cpu, uint32_t vector);
void kernel_syscall(Cpu *cpu);
void kernel_interrupt(Cpu *cpu);

bool exe_load_memory(const uint8_t *data, uint32_t size, Bus *bus, Cpu *cpu);
bool iso_boot(FILE *disc, Bus *bus, Cpu *cpu);

void spu_tick(Spu *spu, Cd *cd, uint32_t cycles);
uint16_t spu_read(Spu *spu, uint32_t address);
void spu_write(Spu *spu, uint32_t address, uint16_t value);
void spu_dma_write(Spu *spu, uint16_t value);
uint16_t spu_dma_read(Spu *spu);

#endif
