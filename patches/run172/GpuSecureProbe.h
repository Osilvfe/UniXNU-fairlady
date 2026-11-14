#pragma once
#include "GpuSecureDomain.h"
#include "GpuAddressLayout.h"
#include "QcomQtb500.h"

namespace fairlady_gpu_secure {

struct ProbeReport {
    FairladyQtb500State ecats;
    uint32_t phase, result, tested, total, restored, fsr, globalFsr, complete;
    uint64_t address, expectedPhysical, physical, par;
};

template <class Port>
static bool probeDomain(Port &port, const DomainReport &domain, uint64_t physical,
    uint64_t address, uint32_t bytes, ProbeReport &state)
{
    state = {};
    state.phase = 1;
    if (!port.coldOwnedMemory() || !port.secureBackingReady() || !domain.active ||
        domain.phase != 5 || domain.result || !(domain.id0 & (1U << 26)) ||
        domain.bank >= (domain.id1 & 255U) || domain.slot >= (domain.id0 & 255U) ||
        (domain.context & 4095U) || domain.context < 0x20000 || domain.context > 0x3f000 ||
        !physicalRange(physical, bytes, 4096) || address != cswAddress || bytes != cswBytes) {
        state.result = 1;
        return false;
    }
    state.total = bytes / 4096;
    const size_t match = 0x800 + domain.slot * 4, route = 0xc00 + domain.slot * 4;
    if (port.read32(match) != UINT32_C(0x80000002) || port.read32(route) != gpuSmmuRoute(domain.bank)) {
        state.result = 2;
        return false;
    }
    state.fsr = port.read32(domain.context + 0x58);
    state.globalFsr = port.read32(0x48);
    if ((state.fsr & UINT32_C(0xc00001fe)) || state.globalFsr) {
        state.result = 3;
        return false;
    }
    auto &ecats = state.ecats;
    ecats.stream = 2; ecats.bank = domain.bank; ecats.slot = domain.slot;
    ecats.routeRestored = ecats.tbuRestored = 1;
    ecats.originalFence = ecats.fenceRequest = port.tbuRead64(0x410);
    ecats.fenceAck = port.tbuRead64(0x418);
    ecats.trigger = port.tbuRead64(0x448);
    if (ecats.originalFence == UINT64_MAX || ecats.fenceAck == UINT64_MAX || ecats.trigger == UINT64_MAX ||
        (ecats.originalFence & 1U) || (ecats.fenceAck & 1U) || ecats.trigger) {
        state.result = 4;
        return false;
    }
    for (unsigned index = 0; index < 3; index++) {
        ecats.originalInput[index] = port.tbuRead64(0x430 + index * 8);
        if (ecats.originalInput[index] == UINT64_MAX) { state.result = 4; return false; }
    }
    state.phase = 2;
    ecats.tbuChanged = 1; ecats.tbuRestored = 0;
    port.tbuWrite64(0x410, ecats.originalFence | 1U);
    bool halted = false;
    for (unsigned poll = 0; poll < 1000; poll++) {
        ecats.fenceAck = port.tbuRead64(0x418);
        if (ecats.fenceAck != UINT64_MAX && (ecats.fenceAck & 1U)) { halted = true; break; }
        port.delay();
    }
    if (!halted) state.result = 5;
    state.phase = 3;
    for (uint32_t offset = 0; !state.result && offset < bytes; offset += 4096) {
        if (!port.coldOwnedMemory()) { state.result = 6; break; }
        state.address = address + offset;
        state.expectedPhysical = physical + offset;
        const int translated = qcomQtb500Translate(port, state.address, &ecats, false, true);
        state.par = ecats.lastPar;
        if (translated) { state.result = 7; break; }
        state.physical = qcomQtb500Physical(state.par);
        if (state.physical != state.expectedPhysical) { state.result = 8; break; }
        state.tested++;
        state.fsr = port.read32(domain.context + 0x58);
        state.globalFsr = port.read32(0x48);
        if ((state.fsr & UINT32_C(0xc00001fe)) || state.globalFsr) state.result = 10;
    }
    state.phase = 4;
    const bool restored = qcomQtb500Finish(port, &ecats);
    state.restored = restored && port.read32(match) == UINT32_C(0x80000002) &&
        port.read32(route) == gpuSmmuRoute(domain.bank);
    if (!state.restored && !state.result) state.result = 9;
    state.fsr = port.read32(domain.context + 0x58);
    state.globalFsr = port.read32(0x48);
    if (((state.fsr & UINT32_C(0xc00001fe)) || state.globalFsr) && !state.result) state.result = 10;
    if (!port.coldOwnedMemory() && !state.result) state.result = 6;
    if (state.result || state.tested != state.total) return false;
    state.complete = 1;
    state.phase = 5;
    return true;
}

}
