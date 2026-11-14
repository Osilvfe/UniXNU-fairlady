#pragma once
#include "SpmiV8.h"
#include <stddef.h>

static inline int fairlady_touch_clock(const fairlady_spmi_io *io, unsigned *select)
{
    if (!io || !select) return -22;
    uint32_t vote = io->read(io->context, 0x52018);
    if (vote == 0xffffffffU) return -19;
    io->write(io->context, 0x52018, vote | (0x1fU << 22));
    const unsigned branches[] = {0x23548, 0x2354c, 0x23550, 0x23564, 0xa9004};
    for (unsigned branch : branches) {
        unsigned attempt = 0;
        while (io->read(io->context, branch) & 0x80000000U) {
            if (++attempt == 10000) return -110;
            io->delay(io->context, 1);
        }
    }
    if (io->read(io->context, 0xa9028) & 1U) {
        for (unsigned level = 0; level < 8; level++) {
            if ((io->read(io->context, 0xa9030 + level * 4) & 0x371fU) == 1U) {
                *select = level;
                return 0;
            }
        }
        return -95;
    }
    uint32_t config = io->read(io->context, 0xa9018);
    io->write(io->context, 0xa9018, (config & ~(0x371fU | (1U << 20))) | 1U);
    io->write(io->context, 0xa9014, io->read(io->context, 0xa9014) | 1U);
    for (unsigned attempt = 0; attempt < 5000; attempt++) {
        if (!(io->read(io->context, 0xa9014) & 1U)) {*select = 0; return 0;}
        io->delay(io->context, 1);
    }
    return -110;
}

static inline int fairlady_touch_write8(const fairlady_spmi_io *writer,
                                       unsigned channels, int channel, unsigned offset, uint8_t value)
{
    if (!writer || !channels || channels > 8192 || channel < 0 ||
        (unsigned)channel >= channels || offset > 255) return -22;
    unsigned base = (unsigned)channel * 0x200U;
    writer->write(writer->context, base + 0x10, value);
    writer->write(writer->context, base, offset << 4);
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        uint32_t status = writer->read(writer->context, base + 8);
        if (status & 1U) return (status & 4U) ? -1 : (status & 10U) ? -5 : 0;
        writer->delay(writer->context, 1);
    }
    return -110;
}

static inline int fairlady_touch_identity(const fairlady_spmi_io *observer, unsigned channels,
                                          int channel, uint32_t *sample)
{
    if (!observer || !sample || !channels || channels > 8192 || channel < 0 ||
        (unsigned)channel >= channels) return -22;
    const unsigned base = (unsigned)channel * 0x20U;
    uint32_t previous = 0xffffffffU;
    for (unsigned identity = 0; identity < 4; identity++) {
        observer->write(observer->context, base, (1U << 27) | (4U << 4) | 1U);
        unsigned attempt = 0;
        for (; attempt < 1000; attempt++) {
            const uint32_t status = observer->read(observer->context, base + 8);
            if (status & 1U) {
                if (status & 4U) return -1;
                if (status & 10U) return -5;
                break;
            }
            observer->delay(observer->context, 1);
        }
        if (attempt == 1000) return -110;
        const uint32_t data = observer->read(observer->context, base + 0x18);
        *sample = ((data & 255U) << 8) | ((data >> 8) & 255U);
        if (*sample == previous) return 0;
        previous = *sample;
        observer->delay(observer->context, 1);
    }
    return -11;
}

static inline int fairlady_touch_avdd(const fairlady_spmi_io *mapping, const fairlady_spmi_io *owner,
                                     const fairlady_spmi_io *observer, const fairlady_spmi_io *writer,
                                     unsigned channels, uint32_t *sample)
{
    int channel = fairlady_spmi_find(mapping, owner, channels, 0x390, 0);
    if (channel < 0) return channel;
    int result = fairlady_touch_identity(observer, channels, channel, sample);
    if (result) return result;
    const uint8_t type = *sample >> 8, subtype = *sample;
    const bool legacy = subtype == 1 || subtype == 9;
    if (result || type != 0x10 || (!legacy && (subtype < 0x10 || subtype > 0x15))) return result ? result : -19;
    const uint8_t offsets[] = {0x41, 0x42, 0x43, 0x44, 0x45, 0x40, 0x46};
    const uint8_t masks[] = {7, 7, 0x8f, 0x8f, 0x33, 3, 0x80};
    const uint8_t values[] = {1, 5, 0, 0x80, 2, 1, 0x80};
    for (unsigned index = 0; index < sizeof(offsets); index++) {
        if (legacy && offsets[index] == 0x44) continue;
        uint8_t previous = 0, actual = 0;
        result = fairlady_spmi_read8(observer, channels, channel, offsets[index], &previous);
        if (result) return result;
        const uint8_t mask = legacy && offsets[index] == 0x40 ? 0x7f :
            legacy && offsets[index] == 0x43 ? 0x0f : masks[index];
        const uint8_t value = legacy && offsets[index] == 0x40 ? 0x11 : values[index];
        uint8_t requested = (previous & ~mask) | value;
        if (previous != requested) result = fairlady_touch_write8(writer, channels, channel, offsets[index], requested);
        if (!result) result = fairlady_spmi_read8(observer, channels, channel, offsets[index], &actual);
        *sample = ((uint32_t)offsets[index] << 16) | ((uint32_t)requested << 8) | actual;
        if (result || actual != requested) return result ? result : -5;
    }
    return 0;
}

static inline int fairlady_touch_vddi_address(const fairlady_spmi_io *database, uint32_t *address)
{
    if (!database || !address || database->read(database->context, 4) != 0x0c0330dbU) return -19;
    unsigned matches = 0;
    uint32_t found = 0;
    for (unsigned slave = 0; slave < 8; slave++) {
        unsigned header = 8 + slave * 16;
        uint32_t first = database->read(database->context, header);
        unsigned kind = first & 0xffffU;
        if (!kind) break;
        unsigned offset = 144 + (first >> 16);
        unsigned count = database->read(database->context, header + 4) >> 16;
        if ((offset & 3) || offset > 0x20000 || count > (0x20000 - offset) / 24) return -71;
        for (unsigned entry = 0; entry < count; entry++) {
            unsigned at = offset + entry * 24;
            if (database->read(database->context, at) != 0x5f42344cU ||
                database->read(database->context, at + 4) != 0x003045U) continue;
            found = database->read(database->context, at + 16);
            if (kind != 4 || found < 0x40000 || found > 0x4fff0 || (found & 15U)) return -71;
            matches++;
        }
    }
    if (matches != 1) return -19;
    *address = found;
    return 0;
}

static inline bool fairlady_touch_rsc_set(const fairlady_spmi_io *rsc, unsigned offset, uint32_t value)
{
    rsc->write(rsc->context, offset, value);
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        if (rsc->read(rsc->context, offset) == value) return true;
        rsc->delay(rsc->context, 1);
    }
    return false;
}

static inline int fairlady_touch_vddi(const fairlady_spmi_io *rsc, uint32_t address, uint32_t *sample)
{
    if (address < 0x40000 || address > 0x4fff0 || (address & 15U)) return -22;
    uint32_t id = rsc->read(rsc->context, 0), config = rsc->read(rsc->context, 0xc);
    unsigned major = (id >> 16) & 255U, count = (config >> 12) & 63U, commands = config >> 27;
    *sample = id;
    if (major < 2 || major > 4 || count < 3 || count > 16 || commands < 3 || commands > 16) return -95;
    unsigned wait = major == 2 ? 0x10 : 0x20;
    unsigned message = major == 2 ? 0x30 : 0x34;
    unsigned stride = major == 2 ? 20 : 24;
    for (unsigned tcs = 0; tcs < 3; tcs++) {
        unsigned base = 0xd00 + tcs * 0x2a0, bit = 1U << tcs;
        uint32_t status = rsc->read(rsc->context, base + wait + 8);
        if (!status || status == 0xffffffffU || rsc->read(rsc->context, base + wait) ||
            rsc->read(rsc->context, base + wait + 4) || rsc->read(rsc->context, base + wait + 12) ||
            (rsc->read(rsc->context, 0xd04) & bit)) continue;
        uint32_t saved_irq = rsc->read(rsc->context, 0xd00);
        if (!fairlady_touch_rsc_set(rsc, 0xd00, saved_irq & ~bit)) return -5;
        const unsigned offsets[] = {0, 8, 4}, values[] = {1800, 7, 1};
        for (unsigned command = 0; command < 3; command++) {
            unsigned at = base + command * stride + message;
            rsc->write(rsc->context, at, 0x10108);
            rsc->write(rsc->context, at + 4, address + offsets[command]);
            rsc->write(rsc->context, at + 8, values[command]);
            if (rsc->read(rsc->context, at) != 0x10108 ||
                rsc->read(rsc->context, at + 4) != address + offsets[command] ||
                rsc->read(rsc->context, at + 8) != values[command]) return -5;
        }
        if (!fairlady_touch_rsc_set(rsc, base + wait, 7) ||
            !fairlady_touch_rsc_set(rsc, base + wait + 12, 7) ||
            !fairlady_touch_rsc_set(rsc, base + wait + 4, 0) ||
            !fairlady_touch_rsc_set(rsc, base + wait + 4, 1U << 16)) return -5;
        rsc->write(rsc->context, base + wait + 4, (1U << 16) | (1U << 24));
        for (unsigned attempt = 0; attempt < 100000; attempt++) {
            bool complete = true;
            for (unsigned command = 0; command < 3; command++) {
                uint32_t result = rsc->read(rsc->context, base + message + 12 + command * stride);
                *sample = result;
                complete &= result != 0xffffffffU && (result & 0x10100U) == 0x10100U;
            }
            if (complete && rsc->read(rsc->context, base + wait + 8)) {
                rsc->write(rsc->context, base + wait + 4, 1U << 16);
                rsc->write(rsc->context, base + wait + 4, 0);
                rsc->write(rsc->context, base + wait + 12, 0);
                rsc->write(rsc->context, base + wait, 0);
                rsc->write(rsc->context, 0xd08, bit);
                rsc->write(rsc->context, 0xd00, saved_irq);
                return 0;
            }
            rsc->delay(rsc->context, 1);
        }
        return -110;
    }
    return -16;
}

static inline uint32_t fairlady_touch_pin(unsigned index, uint32_t previous)
{
    uint32_t value = previous & ~0x3ffU;
    if (index < 4) value |= (1U << 6) | (1U << 2);
    else value |= (3U << 6) | (index == 4 ? (1U << 9) : 3U);
    if (previous & (1U << 11)) value |= 1U << 12;
    return value;
}
