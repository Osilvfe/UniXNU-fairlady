#pragma once
#include "arm-smmu/ArmSmmu4KContext.h"
#include "GpuSecureAssign.h"
#include "GpuStreamRoute.h"

namespace fairlady_gpu_secure {

struct DomainReport {
    uint32_t phase, result, id0, id1, id2, bank, slot, asid, originalMatch, originalRoute;
    uint32_t fsr, gfSR, writes, active;
    size_t stride, context;
    ArmSmmu4KContextImage image;
};

template <class Port>
static bool planDomain(Port &port, const ArmSmmu4KConfig &config, const ArmSmmu4KResult &tables,
    DomainReport &state)
{
    state = {};
    state.bank = state.slot = UINT32_MAX;
    state.phase = 1;
    state.result = 1;
    if (!port.coldOwnedMemory() || config.input_bits <= 32 || config.input_bits > 48 ||
        config.output_bits != 36 || config.table_physical != tables.root_physical) return false;
    state.id0 = port.read32(0x20);
    state.id1 = port.read32(0x24);
    state.id2 = port.read32(0x28);
    if (state.id0 == UINT32_MAX || state.id1 == UINT32_MAX || state.id2 == UINT32_MAX ||
        !(state.id0 & (1U << 30)) || !(state.id0 & (1U << 27)) || (state.id0 & (1U << 8)) ||
        (port.read32(0) & 1U)) return false;
    const unsigned slots = state.id0 & 255U, banks = state.id1 & 255U;
    const unsigned stage2 = (state.id1 >> 16) & 255U;
    const size_t pages = size_t(1) << (((state.id1 >> 28) & 7U) + 1);
    state.stride = size_t(1) << ((state.id1 >> 31) ? 16 : 12);
    if (!slots || banks <= 2 || stage2 >= banks || banks > pages ||
        pages * state.stride > 0x20000 || (pages + banks) * state.stride > 0x40000) return false;
    bool routed[256] = {};
    for (unsigned slot = 0; slot < slots; slot++) {
        const uint32_t match = port.read32(0x800 + slot * 4), route = port.read32(0xc00 + slot * 4);
        if (match == UINT32_MAX || route == UINT32_MAX) return false;
        if (!(match & (1U << 31))) {
            if (state.slot == UINT32_MAX) {
                state.slot = slot;
                state.originalMatch = match;
                state.originalRoute = route;
            }
            continue;
        }
        const uint32_t mask = (match >> 16) & 0x7fffU;
        if (!((match ^ 2U) & 0x7fffU & ~mask)) { state.result = 2; return false; }
        if (!(route & (3U << 16))) routed[route & 255U] = true;
    }
    const unsigned first = stage2 > 2 ? stage2 : 2;
    for (unsigned bank = first; bank < banks; bank++) {
        if (routed[bank]) continue;
        const size_t context = (pages + bank) * state.stride;
        const uint32_t control = port.read32(context);
        if (control == UINT32_MAX || (control & 1U)) continue;
        state.bank = bank;
        state.context = context;
        break;
    }
    if (state.bank == UINT32_MAX || state.slot == UINT32_MAX) { state.result = 3; return false; }
    state.asid = 0x100U + state.bank;
    for (unsigned bank = stage2; bank < banks; bank++) {
        const size_t context = (pages + bank) * state.stride;
        if (!(port.read32(context) & 1U)) continue;
        if ((port.read64(context + 0x20) >> 48) == state.asid ||
            (port.read64(context + 0x28) >> 48) == state.asid) { state.result = 4; return false; }
    }
    const ArmSmmu4KContextConfig input = {&config, nullptr, &tables, nullptr,
        state.id0, state.id2, state.asid, 1, 0, 1};
    if (ArmSmmu4KEncodeContext(&input, &state.image) != ArmSmmu4KSuccess) return false;
    state.image.sctlr &= ~(1U << 6);
    state.gfSR = port.read32(0x48);
    if (state.gfSR) { state.result = 5; return false; }
    state.result = 0;
    state.phase = 2;
    return true;
}

template <class Port>
static bool attachDomain(Port &port, const ArmSmmu4KConfig &config, const ArmSmmu4KResult &tables,
    DomainReport &state)
{
    if (state.result || state.phase != 2 || state.active || !port.secureBackingReady()) return false;
    DomainReport current;
    if (!planDomain(port, config, tables, current) || current.bank != state.bank || current.slot != state.slot ||
        current.originalMatch != state.originalMatch || current.originalRoute != state.originalRoute ||
        current.image.ttbr0 != state.image.ttbr0 || current.image.tcr != state.image.tcr ||
        current.id0 != state.id0 || current.id1 != state.id1 || current.id2 != state.id2) {
        state.result = 6;
        return false;
    }
    state.phase = 3;
    const size_t context = state.context, stride = state.stride;
    const auto &image = state.image;
    auto write32 = [&](size_t offset, uint32_t value) { port.write32(offset, value); state.writes++; };
    auto write64 = [&](size_t offset, uint64_t value) { port.write64(offset, value); state.writes++; };
    auto fail = [&]() {
        state.result = 7;
        return false;
    };
    write32(context, 0);
    if (port.read32(context)) return fail();
    write32(stride + 0x800 + state.bank * 4, image.cba2r);
    write32(stride + state.bank * 4, image.cbar);
    write32(context + 4, 0x32b);
    write32(context + 0x10, image.tcr2);
    write32(context + 0x30, image.tcr);
    write64(context + 0x20, image.ttbr0);
    write64(context + 0x28, image.ttbr1);
    write32(context + 0x38, image.mair0);
    write32(context + 0x3c, image.mair1);
    write32(context + 0x58, UINT32_MAX);
    write32(context + 0x618, 0);
    write32(context + 0x7f0, UINT32_MAX);
    bool synced = false;
    for (unsigned poll = 0; poll < 1000; poll++) {
        if (!(port.read32(context + 0x7f4) & 1U)) { synced = true; break; }
        port.delay();
    }
    if (!synced || port.read32(stride + 0x800 + state.bank * 4) != image.cba2r ||
        port.read32(stride + state.bank * 4) != image.cbar || port.read32(context + 4) != 0x32b ||
        ((port.read32(context + 0x10) ^ image.tcr2) & ~0x60U) || port.read32(context + 0x30) != image.tcr ||
        port.read64(context + 0x20) != image.ttbr0 || port.read64(context + 0x28) != image.ttbr1 ||
        port.read32(context + 0x38) != image.mair0 || port.read32(context + 0x3c) != image.mair1) return fail();
    write32(context, image.sctlr);
    if ((port.read32(context) ^ image.sctlr) & ~0x1000U) return fail();
    state.phase = 4;
    const size_t route = 0xc00 + state.slot * 4, match = 0x800 + state.slot * 4;
    if (port.read32(match) != state.originalMatch || port.read32(route) != state.originalRoute) return fail();
    write32(route, gpuSmmuBlockedRoute);
    if (port.read32(route) != gpuSmmuBlockedRoute) return fail();
    write32(match, UINT32_C(0x80000002));
    if (port.read32(match) != UINT32_C(0x80000002)) return fail();
    write32(route, gpuSmmuRoute(state.bank));
    if (port.read32(route) != gpuSmmuRoute(state.bank) || !port.coldOwnedMemory()) return fail();
    state.fsr = port.read32(context + 0x58);
    state.gfSR = port.read32(0x48);
    if ((state.fsr & UINT32_C(0xc00001fe)) || state.gfSR) return fail();
    state.active = 1;
    state.phase = 5;
    return true;
}

}
