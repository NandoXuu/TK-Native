// CD-ROM controller: commands, data sectors and CD audio tracks.
#include "psx.h"
#include <stdio.h>
#include <string.h>

#define SECTOR_SIZE 2352u
#define ACK_DELAY 30000
#define DONE_DELAY 100000
#define READ_DELAY 450000
#define STAT_MOTOR 0x02u
#define STAT_READ 0x20u
#define STAT_PLAY 0x80u
#define IRQ_CDROM 0x004u

static uint8_t to_bcd(unsigned value)
{
    return (uint8_t)(((value / 10u) << 4) | (value % 10u));
}

static unsigned from_bcd(uint8_t value)
{
    return (value >> 4) * 10u + (value & 0x0Fu);
}

static void queue(Cd *cd, uint8_t irq, const uint8_t *data, uint8_t size, int32_t delay)
{
    if (cd->queued >= CD_QUEUE)
        return;

    CdEvent *event = &cd->events[cd->queued++];
    event->irq = irq;
    event->size = size;
    event->delay = delay;
    memcpy(event->data, data, size);
}

static void queue_stat(Cd *cd, uint8_t irq, int32_t delay)
{
    queue(cd, irq, &cd->stat, 1, delay);
}

static bool read_sector(Cd *cd)
{
    if (!cd->disc || fseek(cd->disc, (long)cd->lba * (long)SECTOR_SIZE, SEEK_SET) != 0)
        return false;

    if (fread(cd->sector, 1, SECTOR_SIZE, cd->disc) != SECTOR_SIZE)
        return false;

    cd->lba++;
    cd->sectors_read++;
    return true;
}

static void command(Cd *cd, uint8_t code)
{
    cd->commands[code & 31u]++;
    cd->queued = 0;

    // Seek, read, stop, pause and init all end audio playback.
    if (code == 0x06 || code == 0x1B || code == 0x08 || code == 0x09 || code == 0x0A || code == 0x15 || code == 0x16) {
        cd->playing = false;
        cd->stat &= (uint8_t)~STAT_PLAY;
    }

    switch (code) {
    case 0x03: {
        unsigned track = cd->param_count ? from_bcd(cd->params[0]) : 0;
        cd->audio_lba = track && track <= cd->tracks ? cd->track_start[track] : cd->seek;
        cd->audio_end = cd->end;

        for (unsigned i = 1; i <= cd->tracks; i++)
            if (cd->track_start[i] > cd->audio_lba) {
                cd->audio_end = cd->track_start[i];
                break;
            }

        cd->audio_position = SECTOR_SIZE;
        cd->playing = true;
        cd->stat |= STAT_PLAY;
        queue_stat(cd, 3, ACK_DELAY);
    } break;
    case 0x0B:
    case 0x0C:
        cd->muted = code == 0x0B;
        queue_stat(cd, 3, ACK_DELAY);
        break;
    case 0x02:
        cd->seek = (from_bcd(cd->params[0]) * 60u + from_bcd(cd->params[1])) * 75u + from_bcd(cd->params[2]) - 150u;
        queue_stat(cd, 3, ACK_DELAY);
        break;
    case 0x06:
    case 0x1B:
        cd->lba = cd->seek;
        queue_stat(cd, 3, ACK_DELAY);
        cd->stat |= STAT_READ;
        cd->reading = true;
        cd->read_timer = READ_DELAY;
        break;
    case 0x08:
    case 0x09:
        queue_stat(cd, 3, ACK_DELAY);
        cd->reading = false;
        cd->stat &= (uint8_t)~STAT_READ;
        queue_stat(cd, 2, DONE_DELAY);
        break;
    case 0x0A:
        cd->reading = false;
        cd->mode = 0;
        cd->stat = STAT_MOTOR;
        queue_stat(cd, 3, ACK_DELAY);
        queue_stat(cd, 2, DONE_DELAY);
        break;
    case 0x0E:
        cd->mode = cd->params[0];
        queue_stat(cd, 3, ACK_DELAY);
        break;
    case 0x13: {
        uint8_t reply[3] = { cd->stat, 1, to_bcd(cd->tracks) };
        queue(cd, 3, reply, 3, ACK_DELAY);
    } break;
    case 0x14: {
        unsigned track = from_bcd(cd->params[0]);
        uint32_t position = (track && track <= cd->tracks ? cd->track_start[track] : cd->end) + 150u;
        uint8_t reply[3] = { cd->stat, to_bcd(position / 4500u), to_bcd(position / 75u % 60u) };
        queue(cd, 3, reply, 3, ACK_DELAY);
    } break;
    case 0x15:
    case 0x16:
        cd->lba = cd->seek;
        cd->reading = false;
        cd->stat &= (uint8_t)~STAT_READ;
        queue_stat(cd, 3, ACK_DELAY);
        queue_stat(cd, 2, DONE_DELAY);
        break;
    case 0x19: {
        static const uint8_t version[4] = { 0x94, 0x09, 0x19, 0xC0 };
        queue(cd, 3, version, 4, ACK_DELAY);
    } break;
    case 0x1A: {
        static const uint8_t id[8] = { 0x02, 0x00, 0x20, 0x00, 'S', 'C', 'E', 'A' };
        queue_stat(cd, 3, ACK_DELAY);
        queue(cd, 2, id, 8, DONE_DELAY);
    } break;
    case 0x1E:
        queue_stat(cd, 3, ACK_DELAY);
        queue_stat(cd, 2, DONE_DELAY);
        break;
    default:
        queue_stat(cd, 3, ACK_DELAY);
        break;
    }

    cd->param_count = 0;
}

static void deliver(Cd *cd, const uint8_t *data, uint8_t size, uint8_t irq, Hw *hw)
{
    memcpy(cd->response, data, size);
    cd->response_size = size;
    cd->response_pos = 0;
    cd->flag = irq;

    if (cd->flag & cd->enable)
        hw->i_stat |= IRQ_CDROM;
}

void cd_tick(Cd *cd, Hw *hw, uint32_t cycles)
{
    if (cd->queued && cd->events[0].delay > 0)
        cd->events[0].delay -= (int32_t)cycles;

    if (cd->reading && cd->read_timer > 0)
        cd->read_timer -= (int32_t)cycles;

    if (cd->flag)
        return;

    if (cd->queued) {
        if (cd->events[0].delay <= 0) {
            CdEvent event = cd->events[0];
            memmove(cd->events, cd->events + 1, (size_t)(--cd->queued) * sizeof *cd->events);
            deliver(cd, event.data, event.size, event.irq, hw);
        }
    } else if (cd->reading && cd->read_timer <= 0) {
        cd->read_timer = (cd->mode & 0x80u) ? READ_DELAY / 2 : READ_DELAY;
        if (read_sector(cd))
            deliver(cd, &cd->stat, 1, 1, hw);
    }
}

uint8_t cd_data_byte(Cd *cd)
{
    return cd->data_pos < cd->data_size ? cd->data[cd->data_pos++] : 0;
}

uint8_t cd_read(Cd *cd, unsigned port)
{
    if (port == 0)
        return (uint8_t)(cd->index | 0x18u
            | (cd->response_pos < cd->response_size ? 0x20u : 0u)
            | (cd->data_pos < cd->data_size ? 0x40u : 0u));

    if (port == 1)
        return cd->response_pos < cd->response_size ? cd->response[cd->response_pos++] : 0;

    if (port == 2)
        return cd_data_byte(cd);

    return (uint8_t)(0xE0u | ((cd->index & 1u) ? cd->flag : cd->enable));
}

void cd_write(Cd *cd, unsigned port, uint8_t value)
{
    if (port == 0) {
        cd->index = value & 3u;
    } else if (port == 1 && cd->index == 0) {
        command(cd, value);
    } else if (port == 2 && cd->index == 0) {
        if (cd->param_count < sizeof cd->params)
            cd->params[cd->param_count++] = value;
    } else if (port == 2 && cd->index == 1) {
        cd->enable = value & 0x1Fu;
    } else if (port == 3 && cd->index == 0) {
        if (value & 0x80u) {
            bool raw = (cd->mode & 0x20u) != 0;
            cd->data_size = raw ? 2340u : 2048u;
            cd->data_pos = 0;
            memcpy(cd->data, cd->sector + (raw ? 12u : 24u), cd->data_size);
        } else {
            cd->data_size = 0;
            cd->data_pos = 0;
        }
    } else if (port == 3 && cd->index == 1) {
        cd->flag &= (uint8_t)~(value & 0x1Fu);
        if (value & 0x40u)
            cd->param_count = 0;
    }
}

// Reads the track table from the cue sheet and keeps the disc image open.
bool cd_open(Cd *cd, FILE *disc, FILE *cue)
{
    if (!disc)
        return false;

    cd->disc = disc;
    fseek(disc, 0, SEEK_END);
    cd->end = (uint32_t)(ftell(disc) / (long)SECTOR_SIZE);
    cd->stat = STAT_MOTOR;
    cd->tracks = 1;
    cd->enable = 0x1Fu;

    char line[256];
    unsigned track = 0;

    while (cue && fgets(line, sizeof line, cue)) {
        unsigned number, minute, second, frame;

        if (sscanf(line, " TRACK %u", &number) == 1) {
            track = number;
        } else if (sscanf(line, " INDEX %u %u:%u:%u", &number, &minute, &second, &frame) == 4) {
            if (number == 1 && track && track < 100) {
                cd->track_start[track] = (minute * 60u + second) * 75u + frame;
                cd->tracks = track;
            }
        }
    }

    return true;
}

// Returns the next stereo sample of the audio track being played.
void cd_audio_sample(Cd *cd, int *left, int *right)
{
    if (!cd->playing)
        return;

    if (cd->audio_position >= SECTOR_SIZE) {
        if (cd->audio_lba >= cd->audio_end || fseek(cd->disc, (long)cd->audio_lba * (long)SECTOR_SIZE, SEEK_SET) != 0
            || fread(cd->audio, 1, SECTOR_SIZE, cd->disc) != SECTOR_SIZE) {
            cd->playing = false;
            cd->stat &= (uint8_t)~STAT_PLAY;
            if (cd->mode & 2u)
                queue_stat(cd, 4, 0);
            return;
        }

        cd->audio_lba++;
        cd->audio_position = 0;
    }

    const uint8_t *data = cd->audio + cd->audio_position;
    cd->audio_position += 4;

    if (!cd->muted) {
        *left = (int16_t)(data[0] | (data[1] << 8));
        *right = (int16_t)(data[2] | (data[3] << 8));
    }
}
