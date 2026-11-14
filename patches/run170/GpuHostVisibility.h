#pragma once
#include <stddef.h>
#include <stdint.h>

struct FairladyGpuHostReport {
    uint32_t kind, region, tested, total, devicePages, normalNcPages, attribute, stage;
    uint64_t address, expectedPhysical, physical, par;
};

static inline bool gpuHostUncached(uint32_t attribute)
{
    return attribute == 0 || attribute == 1 || attribute == 4 || attribute == 8 ||
        attribute == 12 || attribute == 13 || attribute == 0x40 || attribute == 0x44;
}

template <class Port>
static bool gpuVerifyHostRange(Port &port, uintptr_t address, uint64_t physical, size_t bytes,
    bool uncached, FairladyGpuHostReport &state)
{
    if (state.kind) return false;
    if (!address || !physical || !bytes || ((address | physical | bytes) & 4095U) ||
        bytes > 32 * 1024 * 1024 || address > UINTPTR_MAX - bytes ||
        physical >= (UINT64_C(1) << 36) || bytes > (UINT64_C(1) << 36) - physical) {
        state.kind = 1;
        return false;
    }
    state.total += uint32_t(bytes / 4096);
    for (size_t offset = 0; offset < bytes; offset += 4096) {
        state.address = address + offset;
        state.expectedPhysical = physical + offset;
        state.par = port.translate(address + offset);
        state.physical = state.par & (((UINT64_C(1) << 52) - 1) & ~UINT64_C(4095));
        state.attribute = uint32_t(state.par >> 56);
        if (state.par & 1U) { state.kind = 2; return false; }
        if (state.physical != state.expectedPhysical) { state.kind = 3; return false; }
        if (uncached && !gpuHostUncached(state.attribute)) { state.kind = 4; return false; }
        if (state.attribute == 0x40 || state.attribute == 0x44) state.normalNcPages++;
        else if (gpuHostUncached(state.attribute)) state.devicePages++;
        state.tested++;
    }
    return true;
}
