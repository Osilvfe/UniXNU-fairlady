#pragma once
#include <stdint.h>
#include "GpuLayout.h"

struct FairladyGpuOwnedBuffer {
    void *descriptor, *mapping;
    volatile uint32_t *host;
    uint64_t physical, bytes, userAddress;
    bool prepared, quarantined;
};

template <class Port>
static bool gpuOwnedRelease(Port &port, FairladyGpuOwnedBuffer &state)
{
    if (state.quarantined) return false;
    if (state.mapping) { port.unmap(state.mapping); state.mapping = nullptr; state.userAddress = 0; }
    if (state.descriptor) {
        if (state.prepared && !port.complete(state.descriptor)) { state.quarantined = true; return false; }
        port.release(state.descriptor);
    }
    state = {};
    return true;
}

template <class Port>
static bool gpuOwnedCreate(Port &port, FairladyGpuOwnedBuffer &state, uint64_t bytes, uint32_t color)
{
    if (state.descriptor || state.mapping || state.prepared || state.quarantined ||
        !bytes || (bytes & 4095) || bytes > FGPU_MAX_PRIVATE_BYTES) return false;
    state.descriptor = port.create(bytes);
    if (!state.descriptor) return false;
    if (!port.prepare(state.descriptor)) { port.release(state.descriptor); state = {}; return false; }
    state.prepared = true; state.bytes = bytes;
    if (!port.describe(state) || !state.host || (uintptr_t(state.host) & 4095) ||
        !state.physical || (state.physical & 4095) || state.physical >= (UINT64_C(1) << 36) ||
        bytes > (UINT64_C(1) << 36) - state.physical || !port.verify(state)) {
        gpuOwnedRelease(port, state); return false;
    }
    for (uint64_t word = 0; word < bytes / 4; word++) state.host[word] = color;
    port.barrier();
    return true;
}

template <class Port>
static bool gpuOwnedMap(Port &port, FairladyGpuOwnedBuffer &state, bool map)
{
    if (!state.descriptor || !state.prepared || state.quarantined || (map ? state.mapping != nullptr : !state.mapping)) return false;
    if (!map) { port.unmap(state.mapping); state.mapping = nullptr; state.userAddress = 0; return true; }
    state.mapping = port.map(state.descriptor, &state.userAddress);
    if (!state.mapping || !state.userAddress || (state.userAddress & 4095)) {
        if (state.mapping) port.unmap(state.mapping);
        state.mapping = nullptr; state.userAddress = 0; return false;
    }
    return true;
}

