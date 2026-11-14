#pragma once
#include <stddef.h>
#include <stdint.h>

struct FairladyGpuFaultRecord {
    uint32_t kind, bank, fsr, syndrome, stream, globalFsr, held, farValid;
    uint64_t far;
};

struct FairladyGpuFaultWatch {
    size_t contexts[4], stride;
    unsigned banks[4], ready;
};

template <class Registers>
static bool gpuFaultWatchPrepare(Registers &registers, size_t gpuContext, size_t gmuContext,
    FairladyGpuFaultWatch *watch, size_t lpacContext)
{
    if (!watch) return false;
    *watch = {};
    const uint32_t id0 = registers.read(0x20), id1 = registers.read(0x24);
    if (id0 == UINT32_MAX || id1 == UINT32_MAX || !(id0 & (1U << 27)) || (id0 & (1U << 8))) return false;
    const unsigned slots = id0 & 255U, banks = id1 & 255U;
    const size_t stride = size_t(1) << ((id1 >> 31) ? 16 : 12);
    const size_t pages = size_t(1) << (((id1 >> 28) & 7U) + 1);
    if (!slots || banks <= 2 || banks > pages || pages * stride > 0x20000 ||
        (pages + banks) * stride > 0x40000) return false;
    const unsigned streams[] = {0, 2, 5, 1};
    for (unsigned index = 0; index < 4; index++) {
        unsigned matches = 0;
        for (unsigned slot = 0; slot < slots; slot++) {
            const uint32_t match = registers.read(0x800 + slot * 4);
            if (match == UINT32_MAX) return false;
            if (!(match & (1U << 31))) continue;
            const unsigned mask = (match >> 16) & 0x7fffU;
            if ((match ^ streams[index]) & 0x7fffU & ~mask) continue;
            const uint32_t route = registers.read(0xc00 + slot * 4);
            const unsigned bank = route & 255U;
            if (mask || route != (0x300U | bank) || bank >= banks || ++matches != 1) return false;
            const size_t context = (pages + bank) * stride;
            const uint32_t control = registers.read(context);
            const uint32_t ttbrHigh = registers.read(context + 0x24);
            if (control == UINT32_MAX || !(control & 1U) || (ttbrHigh >> 16) != 0x100U + bank) return false;
            watch->contexts[index] = context;
            watch->banks[index] = bank;
        }
        if (matches != 1) return false;
    }
    if (watch->contexts[0] != gpuContext || watch->contexts[2] != gmuContext ||
        watch->contexts[3] != lpacContext || watch->banks[0] != 0 || watch->banks[3] != 1 ||
        watch->banks[0] == watch->banks[1] || watch->banks[0] == watch->banks[2] ||
        watch->banks[1] == watch->banks[2] || watch->banks[1] < 2 || watch->banks[2] < 2) return false;
    watch->stride = stride;
    watch->ready = 1;
    return true;
}

template <class Registers>
static bool gpuFaultSample(Registers &registers, const FairladyGpuFaultWatch &watch,
    FairladyGpuFaultRecord *record)
{
    if (!record) return true;
    if (record->kind) return true;
    if (!watch.ready) {
        record->kind = 2;
        record->bank = UINT32_MAX;
        return true;
    }
    for (unsigned index = 0; index < 4; index++) {
        const size_t context = watch.contexts[index];
        const uint32_t fsr = registers.read(context + 0x58);
        if (fsr != UINT32_MAX && !(fsr & 0xc00001feU)) continue;
        record->kind = fsr == UINT32_MAX ? 2U : 1U;
        record->bank = watch.banks[index];
        record->fsr = fsr;
        if (record->kind == 2) return true;
        record->held = (fsr >> 30) & 1U;
        record->syndrome = registers.read(context + 0x68);
        record->stream = registers.read(watch.stride + 0x400 + record->bank * 4) & 0xffffU;
        for (unsigned attempt = 0; attempt < 4; attempt++) {
            const uint32_t high = registers.read(context + 0x64);
            const uint32_t low = registers.read(context + 0x60);
            if (high == registers.read(context + 0x64)) {
                record->far = uint64_t(high) << 32 | low;
                record->farValid = 1;
                break;
            }
        }
        record->globalFsr = registers.read(0x48);
        return true;
    }
    const uint32_t global = registers.read(0x48);
    if (!global) return false;
    record->kind = global == UINT32_MAX ? 2U : 3U;
    record->bank = UINT32_MAX;
    record->globalFsr = global;
    return true;
}

static inline const char *gpuFaultLabel(const FairladyGpuFaultRecord &record)
{
    return record.kind == 2 ? "READ" : record.kind == 3 ? "GLOBAL" : record.held ? "HOLD" : "FAULT";
}
