#ifndef FAIRLADY_SPMI_V8_H
#define FAIRLADY_SPMI_V8_H
#include <stdint.h>

struct fairlady_spmi_io {
    void *context;
    uint32_t (*read)(void *, uint32_t);
    void (*write)(void *, uint32_t, uint32_t);
    void (*delay)(void *, unsigned);
};

static inline int fairlady_spmi_find(const struct fairlady_spmi_io *mapping,
                                    const struct fairlady_spmi_io *owner,
                                    unsigned count, unsigned ppid, unsigned execution_environment)
{
    if (!count || count > 8192 || ppid > 0x1fff || execution_environment > 7) return -22;
    int found = -1;
    for (unsigned channel = 0; channel < count; channel++) {
        uint32_t value = mapping->read(mapping->context, channel * 4);
        if (!value || (value & 0x1fffU) != ppid) continue;
        if ((owner->read(owner->context, channel * 4) & 7U) != execution_environment) continue;
        if (found >= 0) return -16;
        found = (int)channel;
    }
    return found < 0 ? -19 : found;
}

static inline int fairlady_spmi_read8(const struct fairlady_spmi_io *observer, unsigned count,
                                     int channel, unsigned offset, uint8_t *output)
{
    if (!output || !count || count > 8192 || channel < 0 || (unsigned)channel >= count || offset > 255) return -22;
    unsigned base = (unsigned)channel * 0x20U;
    observer->write(observer->context, base, (1U << 27) | (offset << 4));
    for (unsigned attempt = 0; attempt < 1000; attempt++) {
        uint32_t status = observer->read(observer->context, base + 8);
        if (status & 1U) {
            if (status & 4U) return -1;
            if (status & 10U) return -5;
            *output = (uint8_t)observer->read(observer->context, base + 0x18);
            return 0;
        }
        observer->delay(observer->context, 1);
    }
    return -110;
}

#endif
