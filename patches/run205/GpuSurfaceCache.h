#pragma once
#include <stdint.h>
#include <stddef.h>
#include "GpuLayout.h"

template <class Port>
static bool gpuSurfaceCache(Port &port, const uint64_t *pages, volatile uint32_t **aliases, unsigned count = 4)
{
    if (!pages || !aliases || !count || count > FGPU_MAX_RESOURCE_PAGES) return false;
    for (unsigned index = 0; index < count; index++) {
        const uint64_t physical = pages[index];
        if (!physical || (physical & 4095) || physical < port.base() ||
            physical - port.base() > port.bytes() || 4096 > port.bytes() - (physical - port.base()) ||
            !port.cacheable(physical)) return false;
        aliases[index] = port.alias(physical);
        if (!aliases[index] || (uintptr_t(aliases[index]) & 4095)) return false;
    }
    port.pin();
    const size_t line = port.lineBytes();
    if (!line || line > 4096 || (line & (line - 1))) { port.unpin(); return false; }
    port.barrier();
    for (unsigned index = 0; index < count; index++) {
        const uintptr_t start = reinterpret_cast<uintptr_t>(aliases[index]);
        for (size_t offset = 0; offset < 4096; offset += line) port.maintain(start + offset);
    }
    port.barrier();
    port.unpin();
    return true;
}

