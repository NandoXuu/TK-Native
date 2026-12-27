// Timers, interrupt controller and DMA.
#include "psx.h"

#define VBLANK_PERIOD 564480u
#define HBLANK_PERIOD 2154u
#define IRQ_VBLANK 0x001u
#define IRQ_DMA 0x008u
#define IRQ_TIMER0 0x010u

static uint32_t timer_divisor(const Hw *hw, unsigned index)
{
    uint32_t mode = hw->timer_mode[index];

    if (index == 1 && (mode & 0x100u))
        return HBLANK_PERIOD;

    if (index == 2 && (mode & 0x200u))
        return 8u;

    return 1u;
}

// Advances one timer, raising its interrupt on target or overflow.
static void tick_timer(Hw *hw, unsigned index, uint32_t cycles)
{
    uint32_t divisor = timer_divisor(hw, index);

    hw->timer_rem[index] += cycles;
    uint32_t pending = hw->timer_rem[index] / divisor;
    hw->timer_rem[index] %= divisor;

    while (pending) {
        uint32_t value = hw->timer_value[index];
        uint32_t limit = 0x10000u - value;
        uint32_t target = hw->timer_target[index];

        if (target > value && target - value < limit)
            limit = target - value;

        uint32_t advance = pending < limit ? pending : limit;
        pending -= advance;
        value += advance;

        if (value == target) {
            hw->timer_mode[index] |= 0x800u;
            if (hw->timer_mode[index] & 0x10u)
                hw->i_stat |= IRQ_TIMER0 << index;
            if (hw->timer_mode[index] & 0x08u)
                value = 0;
        }

        if (value > 0xFFFFu) {
            value = 0;
            hw->timer_mode[index] |= 0x1000u;
            if (hw->timer_mode[index] & 0x20u)
                hw->i_stat |= IRQ_TIMER0 << index;
        }

        hw->timer_value[index] = value;
    }
}

void hw_tick(Hw *hw, uint32_t cycles)
{
    for (unsigned i = 0; i < 3; i++)
        tick_timer(hw, i, cycles);

    hw->vblank_acc += cycles;

    if (hw->vblank_acc >= VBLANK_PERIOD) {
        hw->vblank_acc -= VBLANK_PERIOD;
        hw->vblank_count++;
        hw->odd_frame ^= 1u;
        hw->i_stat |= IRQ_VBLANK;
    }
}

static uint32_t dicr_value(const Hw *hw)
{
    uint32_t dicr = hw->dicr;
    bool master = (dicr & 0x8000u) || ((dicr & 0x800000u) && ((dicr >> 24) & (dicr >> 16) & 0x7Fu));

    return (dicr & 0x7FFFFFFFu) | (master ? 0x80000000u : 0u);
}

// DMA transfers finish immediately.
static void run_dma(Bus *bus, unsigned channel)
{
    Hw *hw = &bus->hw;

    if (channel == 6) {
        uint32_t address = hw->dma[channel][0] & 0x1FFFFCu;
        uint32_t count = hw->dma[channel][1] & 0xFFFFu;

        if (!count)
            count = 0x10000u;

        for (uint32_t i = 0; i < count; i++) {
            uint32_t next = i == count - 1u ? 0xFFFFFFu : ((address - 4u) & 0x1FFFFFu);
            bus_write(bus, address, 4, next);
            address = (address - 4u) & 0x1FFFFCu;
        }
    } else if (channel == 3) {
        uint32_t address = hw->dma[channel][0] & 0x1FFFFCu;
        uint32_t size = hw->dma[channel][1] & 0xFFFFu;
        uint32_t blocks = hw->dma[channel][1] >> 16;
        uint32_t bytes = 4u * (size ? size : 0x10000u) * (blocks ? blocks : 1u);

        for (uint32_t i = 0; i < bytes; i++)
            bus_write(bus, address + i, 1, cd_data_byte(&bus->cd));
    } else if (channel == 2) {
        uint32_t address = hw->dma[channel][0] & 0x1FFFFCu;
        uint32_t control = hw->dma[channel][2];

        if ((control & 0x600u) == 0x400u) {
            for (unsigned nodes = 0; nodes < 0x40000u; nodes++) {
                uint32_t header = bus_read(bus, address, 4);

                for (uint32_t i = 1; i <= header >> 24; i++)
                    gpu_gp0(&bus->gpu, bus_read(bus, address + 4u * i, 4));

                if (header & 0x800000u)
                    break;

                address = header & 0x1FFFFCu;
            }
        } else if (control & 1u) {
            uint32_t size = hw->dma[channel][1] & 0xFFFFu;
            uint32_t blocks = hw->dma[channel][1] >> 16;
            uint32_t words = (size ? size : 0x10000u) * (blocks ? blocks : 1u);

            for (uint32_t i = 0; i < words; i++)
                gpu_gp0(&bus->gpu, bus_read(bus, address + 4u * i, 4));
        }
    } else if (channel < 2) {
        uint32_t address = hw->dma[channel][0] & 0x1FFFFCu;
        uint32_t size = hw->dma[channel][1] & 0xFFFFu;
        uint32_t blocks = hw->dma[channel][1] >> 16;
        uint32_t words = (size ? size : 0x10000u) * (blocks ? blocks : 1u);

        for (uint32_t i = 0; i < words; i++) {
            if (channel == 0)
                mdec_write(&bus->mdec, bus_read(bus, address + 4u * i, 4));
            else
                bus_write(bus, address + 4u * i, 4, mdec_read(&bus->mdec));
        }
    } else if (channel == 4) {
        uint32_t address = hw->dma[channel][0] & 0x1FFFFCu;
        uint32_t size = hw->dma[channel][1] & 0xFFFFu;
        uint32_t blocks = hw->dma[channel][1] >> 16;
        uint32_t halves = 2u * (size ? size : 0x10000u) * (blocks ? blocks : 1u);

        for (uint32_t i = 0; i < halves; i++) {
            if (hw->dma[channel][2] & 1u)
                spu_dma_write(&bus->spu, (uint16_t)bus_read(bus, address + 2u * i, 2));
            else
                bus_write(bus, address + 2u * i, 2, spu_dma_read(&bus->spu));
        }
    } else {
        hw->dma_skipped[channel]++;
    }

    hw->dma[channel][2] &= ~0x11000000u;

    if (hw->dicr & (1u << (16 + channel))) {
        hw->dicr |= 1u << (24 + channel);
        if (hw->dicr & 0x800000u)
            hw->i_stat |= IRQ_DMA;
    }
}

bool hw_read(Bus *bus, uint32_t address, uint32_t *value)
{
    Hw *hw = &bus->hw;
    uint32_t reg = address & ~3u;
    uint32_t shift = 8u * (address & 3u);
    uint32_t word;

    if (reg == 0x1F801070u) {
        word = hw->i_stat;
    } else if (reg == 0x1F801074u) {
        word = hw->i_mask;
    } else if (reg >= 0x1F801080u && reg < 0x1F8010F0u) {
        word = hw->dma[(reg - 0x1F801080u) >> 4][(reg >> 2) & 3u];
    } else if (reg == 0x1F8010F0u) {
        word = hw->dpcr;
    } else if (reg == 0x1F8010F4u) {
        word = dicr_value(hw);
    } else if (reg >= 0x1F801100u && reg < 0x1F801130u) {
        unsigned index = (reg - 0x1F801100u) >> 4;
        unsigned field = (reg >> 2) & 3u;

        if (field == 0) {
            word = hw->timer_value[index];
        } else if (field == 1) {
            word = hw->timer_mode[index];
            hw->timer_mode[index] &= ~0x1800u;
        } else {
            word = hw->timer_target[index];
        }
    } else if (reg == 0x1F801820u) {
        word = mdec_read(&bus->mdec);
    } else if (reg == 0x1F801824u) {
        word = mdec_status(&bus->mdec);
    } else if (reg == 0x1F801814u) {
        word = 0x1C000000u | (hw->odd_frame << 31);
    } else {
        return false;
    }

    *value = word >> shift;
    return true;
}

bool hw_write(Bus *bus, uint32_t address, uint32_t value)
{
    Hw *hw = &bus->hw;

    if (address == 0x1F801820u) {
        mdec_write(&bus->mdec, value);
    } else if (address == 0x1F801824u) {
        if (value & 0x80000000u)
            mdec_reset(&bus->mdec);
    } else if (address == 0x1F801070u) {
        hw->i_stat &= value;
    } else if (address == 0x1F801074u) {
        hw->i_mask = value & 0x7FFu;
    } else if (address >= 0x1F801080u && address < 0x1F8010F0u) {
        unsigned channel = (address - 0x1F801080u) >> 4;
        unsigned field = (address >> 2) & 3u;
        hw->dma[channel][field] = value;
        if (field == 2 && (value & 0x01000000u))
            run_dma(bus, channel);
    } else if (address == 0x1F8010F0u) {
        hw->dpcr = value;
    } else if (address == 0x1F8010F4u) {
        uint32_t flags = hw->dicr & 0x7F000000u & ~value;
        hw->dicr = (value & 0x00FFFFFFu) | flags;
    } else if (address >= 0x1F801100u && address < 0x1F801130u) {
        unsigned index = (address - 0x1F801100u) >> 4;
        unsigned field = (address >> 2) & 3u;

        if (field == 0) {
            hw->timer_value[index] = value & 0xFFFFu;
        } else if (field == 1) {
            hw->timer_mode[index] = value & 0x3FFu;
            hw->timer_value[index] = 0;
            hw->timer_rem[index] = 0;
        } else if (field == 2) {
            hw->timer_target[index] = value & 0xFFFFu;
        }
    } else {
        return false;
    }

    return true;
}
