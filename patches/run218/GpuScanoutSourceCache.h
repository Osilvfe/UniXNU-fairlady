#pragma once
#include "GpuScanoutPlan.h"
#include <stddef.h>

static inline bool gpuScanoutSourceAttribute(unsigned attribute)
{
    return attribute == 2 || attribute == 6 || attribute == 7 || attribute == 0xb ||
        attribute == 0x12 || attribute == 0x16 || attribute == 0x17;
}

static inline bool gpuScanoutSourceCached(unsigned attribute)
{
    return attribute == 2 || attribute == 0xb || attribute == 0x12;
}

template <class Port>
static bool gpuScanoutSourceCache(Port &port, const uint64_t *pages, volatile uint32_t **aliases,
    unsigned *attributes, unsigned count, uintptr_t mapped, uint64_t bytes, unsigned *badPage)
{
    if (!pages || !aliases || !attributes || !badPage || !count || count > GPU_SCANOUT_MAX_BYTES / 4096 ||
        !mapped || (mapped & 4095) || uint64_t(count) * 4096 > bytes || bytes > UINTPTR_MAX - mapped) return false;
    for (unsigned index = 0; index < count; index++) {
        *badPage = index;
        const uint64_t physical = pages[index];
        if (!physical || (physical & 4095) || physical < port.base() || physical - port.base() > port.bytes() ||
            4096 > port.bytes() - (physical - port.base())) return false;
        attributes[index] = port.attribute(physical);
        if (!gpuScanoutSourceAttribute(attributes[index])) return false;
        aliases[index] = reinterpret_cast<volatile uint32_t *>(mapped + uint64_t(index) * 4096);
    }
    port.pin();
    const size_t line = port.lineBytes();
    if (!line || line > 4096 || (line & (line - 1))) { port.unpin(); return false; }
    port.barrier();
    for (unsigned index = 0; index < count; index++) {
        if (!gpuScanoutSourceCached(attributes[index])) continue;
        const uintptr_t address = reinterpret_cast<uintptr_t>(aliases[index]);
        for (size_t offset = 0; offset < 4096; offset += line) port.maintain(address + offset);
    }
    port.barrier(); port.unpin();
    return true;
}

