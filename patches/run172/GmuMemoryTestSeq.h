#ifndef FAIRLADY_GMU_MEMORY_TEST_SEQ_H
#define FAIRLADY_GMU_MEMORY_TEST_SEQ_H

#include "arm-smmu/ArmSmmu4KContext.h"
#include "QcomQtb500.h"

struct FairladyGmuTranslationReport {
    uint32_t phase, id0, id1, id2, scr0, bank, tested, total, fault, restored;
    uint32_t method, attached;
    uint32_t bankChecked, bankRouted, bankEnabled, bankSctlr;
    uint32_t executeTested, executeTotal;
    FairladyQtb500State ecats;
    uint64_t context, lastAddress, lastPar, lastPhysical, lastExpectedPhysical;
    int result;
};

template <class Port>
static bool gmuTestTlbSync(Port &port, size_t context)
{
    port.write32(context + 0x618, 0);
    port.write32(context + 0x7f0, 0xffffffffu);
    for (unsigned poll = 0; poll < 1000; poll++) {
        if (!(port.read32(context + 0x7f4) & 1u)) return true;
        port.delay();
    }
    return false;
}

template <class Port>
static int gmuTestTranslations(Port &port, size_t registerBytes,
    const ArmSmmu4KConfig &config, const ArmSmmu4KResult &tables,
    const ArmSmmu4KRange *ranges, size_t count, FairladyGmuTranslationReport *report, bool retain = false,
    unsigned stream = 5, unsigned requiredBank = UINT32_MAX,
    const ArmSmmu4KConfig *lower = nullptr, const ArmSmmu4KResult *lowerTables = nullptr)
{
    *report = {};
    auto &state = *report;
    state.bank = 0xffffffffu;
    state.phase = 1;
    state.id0 = port.read32(0x20);
    state.id1 = port.read32(0x24);
    state.id2 = port.read32(0x28);
    state.scr0 = port.read32(0);
    if (!(state.id0 & (1u << 30)) || !(state.id0 & (1u << 27)) ||
        (state.scr0 & 1u)) return state.result = 1;
    state.method = (state.id0 & (1u << 26)) ? 3u : 1u;
    if (retain && state.method != 3) return state.result = 18;
    const size_t stride = size_t(1) << ((state.id1 >> 31) ? 16 : 12);
    const size_t pages = size_t(1) << (((state.id1 >> 28) & 7u) + 1);
    const unsigned banks = state.id1 & 255u;
    const unsigned stage2Banks = (state.id1 >> 16) & 255u;
    const unsigned slots = state.id0 & 255u;
    if (!banks || banks > pages || stage2Banks >= banks || !slots ||
        pages * stride > registerBytes / 2) return state.result = 2;
    bool routed[256] = {};
    const bool extended = (state.id0 & (1u << 8)) != 0;
    for (unsigned slot = 0; slot < slots; slot++) {
        const uint32_t match = port.read32(0x800 + slot * 4);
        const uint32_t route = port.read32(0xc00 + slot * 4);
        const bool valid = extended ? (route & (1u << 10)) != 0 : (match & (1u << 31)) != 0;
        const uint32_t mask = (match >> 16) & (extended ? 0xffffU : 0x7fffU);
        if (requiredBank != UINT32_MAX && valid && !((match ^ stream) & 0x7fffU & ~mask))
            return state.result = 19;
        if (valid && !(route & (3u << 16))) routed[route & 255u] = true;
    }
    for (unsigned candidate = banks; candidate-- > stage2Banks;) {
        if (requiredBank != UINT32_MAX && candidate != requiredBank) continue;
        const size_t context = (pages + candidate) * stride;
        if (context + 0x8f4 > registerBytes) continue;
        state.bankChecked++;
        if (routed[candidate]) { state.bankRouted++; continue; }
        state.bankSctlr = port.read32(context);
        if (state.bankSctlr & 1u) { state.bankEnabled++; continue; }
        state.bank = candidate;
        state.context = context;
        break;
    }
    if (state.bank == 0xffffffffu) return state.result = 3;
    const unsigned asid = 0x100u + state.bank;
    for (unsigned bank = stage2Banks; bank < banks; bank++) {
        const size_t context = (pages + bank) * stride;
        if (!(port.read32(context) & 1u)) continue;
        if ((port.read64(context + 0x20) >> 48) == asid ||
            (port.read64(context + 0x28) >> 48) == asid) return state.result = 4;
    }
    ArmSmmu4KContextConfig contextConfig = {
        tables.upper_region ? lower : &config, tables.upper_region ? &config : nullptr,
        tables.upper_region ? lowerTables : &tables, tables.upper_region ? &tables : nullptr,
        state.id0, state.id2, asid, 1, 0, unsigned(stream <= 1)
    };
    ArmSmmu4KContextImage image = {};
    if (ArmSmmu4KEncodeContext(&contextConfig, &image) != ArmSmmu4KSuccess) return state.result = 5;
    image.sctlr &= ~(1u << 6);
    state.phase = 2;
    const size_t context = size_t(state.context);
    port.write32(context, 0);
    if (port.read32(context) != 0) return state.result = 17;
    port.write32(stride + 0x800 + state.bank * 4, image.cba2r);
    port.write32(stride + state.bank * 4, image.cbar);
    port.write32(context + 4, 0x32b);
    port.write32(context + 0x10, image.tcr2);
    port.write32(context + 0x30, image.tcr);
    port.write64(context + 0x20, image.ttbr0);
    port.write64(context + 0x28, image.ttbr1);
    port.write32(context + 0x38, image.mair0);
    port.write32(context + 0x3c, image.mair1);
    port.write32(context + 0x58, 0xffffffffu);
    if (!gmuTestTlbSync(port, context)) state.result = 6;
    if (!state.result && (port.read64(context + 0x20) != image.ttbr0 ||
        port.read64(context + 0x28) != image.ttbr1 ||
        port.read32(context + 0x30) != image.tcr ||
        ((port.read32(context + 0x10) ^ image.tcr2) & ~0x60u) ||
        port.read32(context + 0x38) != image.mair0 ||
        port.read32(context + 0x3c) != image.mair1 ||
        port.read32(stride + state.bank * 4) != image.cbar ||
        port.read32(stride + 0x800 + state.bank * 4) != image.cba2r ||
        port.read32(context + 4) != 0x32b)) state.result = 7;
    if (!state.result) {
        state.phase = 3;
        port.write32(context, image.sctlr);
        if ((port.read32(context) ^ image.sctlr) & ~0x1000u) state.result = 7;
        if (!state.result && state.method == 3)
            state.result = qcomQtb500Begin(port, state.id0, state.bank, &state.ecats, stream);
        for (size_t index = 0; index < count; index++) {
            state.total += uint32_t(ranges[index].bytes / 4096);
            if (state.method == 3 && (ranges[index].permissions & ArmSmmu4KExecute))
                state.executeTotal += uint32_t(ranges[index].bytes / 4096);
        }
        for (size_t index = 0; index < count && !state.result; index++) {
            const bool privileged = stream != 0 || (ranges[index].permissions & ArmSmmu4KPrivileged);
            for (uint64_t offset = 0; offset < ranges[index].bytes; offset += 4096) {
                state.lastAddress = ranges[index].iova + offset;
                state.lastExpectedPhysical = ranges[index].physical + offset;
                state.lastPhysical = 0;
                if (state.method == 3) {
                    state.result = qcomQtb500Translate(port, state.lastAddress, &state.ecats, false, privileged);
                    state.lastPar = state.ecats.lastPar;
                    if (state.result) break;
                } else {
                    port.write64(context + 0x800, state.lastAddress);
                    bool complete = false;
                    for (unsigned poll = 0; poll < 1000; poll++) {
                        if (!(port.read32(context + 0x8f0) & 1u)) { complete = true; break; }
                        port.delay();
                    }
                    if (!complete) { state.result = 8; break; }
                    state.lastPar = port.read64(context + 0x50);
                }
                state.lastPhysical = state.method == 3 ? qcomQtb500Physical(state.lastPar) :
                    state.lastPar & UINT64_C(0x0000fffffffff000);
                if ((state.lastPar & 1u) || state.lastPhysical != state.lastExpectedPhysical) {
                    state.result = 9;
                    break;
                }
                if (state.method == 3 && (ranges[index].permissions & ArmSmmu4KExecute)) {
                    state.lastPhysical = 0;
                    state.result = qcomQtb500Translate(port, state.lastAddress, &state.ecats, true, privileged);
                    state.lastPar = state.ecats.lastPar;
                    if (state.result) break;
                    state.lastPhysical = qcomQtb500Physical(state.lastPar);
                    if (state.lastPhysical != state.lastExpectedPhysical) { state.result = 9; break; }
                    state.executeTested++;
                }
                state.tested++;
            }
        }
    }
    state.fault = port.read32(context + 0x58);
    if (!state.result && (state.fault & 0xc00001feu)) state.result = 10;
    if (!state.result && retain) {
        if (((port.read32(context) ^ image.sctlr) & ~0x1000u) ||
            port.read64(context + 0x20) != image.ttbr0 ||
            port.read64(context + 0x28) != image.ttbr1 ||
            port.read32(context + 0x30) != image.tcr ||
            port.read32(0xc00 + state.ecats.slot * 4) != gpuSmmuRoute(state.bank)) state.result = 7;
        else if (qcomQtb500Finish(port, &state.ecats, true) &&
            port.read32(0xc00 + state.ecats.slot * 4) == gpuSmmuRoute(state.bank)) {
            state.attached = 1;
            state.phase = 5;
            return 0;
        } else state.result = 11;
    }
    bool ecatsRestored = true;
    if (state.method == 3 && (state.ecats.routeChanged || state.ecats.tbuChanged))
        ecatsRestored = qcomQtb500Finish(port, &state.ecats);
    port.write32(context, 0);
    const bool disabled = port.read32(context) == 0;
    const bool synchronized = gmuTestTlbSync(port, context);
    state.restored = disabled && synchronized && ecatsRestored;
    if (!state.result && !state.restored) state.result = 11;
    if (!state.result) state.phase = 4;
    return state.result;
}

#endif
