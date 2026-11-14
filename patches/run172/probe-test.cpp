#include <cassert>
#include <cstdio>
#include <map>
#include <vector>
#include "GpuFaultProbe.h"

struct Registers {
    std::map<size_t, uint32_t> values;
    std::vector<size_t> reads;
    bool torn = false;
    uint32_t read(size_t offset) {
        reads.push_back(offset);
        if (torn && offset == 0x20064) return uint32_t(reads.size());
        return values[offset];
    }
    Registers() {
        values[0x20] = 0x4c017e18;
        values[0x24] = 0x40000018;
        const unsigned streams[] = {0, 2, 5, 1};
        const unsigned banks[] = {0, 2, 20, 1};
        for (unsigned index = 0; index < 4; index++) {
            values[0x800 + index * 4] = 0x80000000U | streams[index];
            values[0xc00 + index * 4] = 0x300U | banks[index];
            const size_t context = (32 + banks[index]) * 4096;
            values[context] = 0x127;
            values[context + 0x24] = (0x100U + banks[index]) << 16 | 9;
            values[context + 0x58] = 0x400;
            values[context + 0x60] = 0x12345000;
            values[context + 0x64] = 0x1ff80;
            values[context + 0x68] = 0x10;
            values[0x1400 + banks[index] * 4] = streams[index];
        }
    }
};

int main()
{
    Registers normal;
    const auto before = normal.values;
    FairladyGpuFaultWatch watch;
    assert(gpuFaultWatchPrepare(normal, 0x20000, 0x34000, &watch, 0x21000));
    assert(watch.ready && watch.banks[0] == 0 && watch.banks[1] == 2 && watch.banks[2] == 20);
    FairladyGpuFaultRecord record = {};
    assert(!gpuFaultSample(normal, watch, &record) && !record.kind);
    assert(normal.values.size() >= before.size());
    for (const auto &entry : before) assert(normal.values.at(entry.first) == entry.second);
    for (unsigned index = 0; index < 4; index++) {
        Registers fault;
        const size_t context = watch.contexts[index];
        fault.values[context + 0x58] = index ? 0x408 : 0x40000402;
        record = {};
        assert(gpuFaultSample(fault, watch, &record));
        assert(record.kind == 1 && record.bank == watch.banks[index]);
        assert(record.held == unsigned(index == 0) && record.farValid && record.syndrome == 0x10);
        assert(record.far == UINT64_C(0x1ff8012345000));
        assert(record.stream == (index == 0 ? 0U : index == 1 ? 2U : index == 2 ? 5U : 1U));
        const auto saved = record;
        fault.values[context + 0x58] = 0;
        const auto reads = fault.reads;
        assert(gpuFaultSample(fault, watch, &record) && record.fsr == saved.fsr && fault.reads == reads);
    }
    Registers unreadable;
    unreadable.values[0x22058] = UINT32_MAX;
    record = {};
    assert(gpuFaultSample(unreadable, watch, &record) && record.kind == 2 && record.bank == 2 && !record.farValid);
    Registers global;
    global.values[0x48] = 1;
    record = {};
    assert(gpuFaultSample(global, watch, &record) && record.kind == 3 && record.bank == UINT32_MAX && record.globalFsr == 1);
    Registers torn;
    torn.values[0x20058] = 0x408;
    torn.torn = true;
    record = {};
    assert(gpuFaultSample(torn, watch, &record) && record.kind == 1 && !record.farValid);
    for (unsigned failure = 0; failure < 14; failure++) {
        Registers invalid;
        if (failure == 0) invalid.values[0x20] = UINT32_MAX;
        if (failure == 1) invalid.values[0x24] = 0xf0000018;
        if (failure == 2) invalid.values[0x808] = 0;
        if (failure == 3) invalid.values[0x804] = 0x80020002;
        if (failure == 4) invalid.values[0xc04] = 0;
        if (failure == 5) invalid.values[0x22000] = 0;
        if (failure == 6) invalid.values[0x22024] = 0;
        if (failure == 7) { invalid.values[0x80c] = 0x80000002; invalid.values[0xc0c] = 2; }
        if (failure == 8) invalid.values[0xc04] = 2U << 16;
        if (failure == 9) invalid.values[0x800] = UINT32_MAX;
        if (failure == 10) invalid.values[0x80c] = 0;
        if (failure == 11) invalid.values[0xc0c] = 1;
        if (failure == 12) invalid.values[0x21000] = 0;
        if (failure == 13) invalid.values[0xc0c] = 0x300;
        assert(!gpuFaultWatchPrepare(invalid, 0x20000, 0x34000, &watch, 0x21000) && !watch.ready);
    }
    assert(!gpuFaultWatchPrepare(normal, 0x21000, 0x34000, &watch, 0x21000));
    assert(!gpuFaultWatchPrepare(normal, 0x20000, 0x33000, &watch, 0x21000));
    assert(!gpuFaultWatchPrepare(normal, 0x20000, 0x34000, &watch, 0x22000));
    record = {};
    const FairladyGpuFaultWatch empty = {};
    normal.reads.clear();
    assert(gpuFaultSample(normal, empty, &record) && record.kind == 2 && normal.reads.empty());
    puts("PASS: read-only actual SID0/1/2/5 NSH route/context/ASID watch; SID1 fault latched, wrong shareability/foreign context refused, immutable first FAR/FSYNR/SID and unreadable/global/torn-address distinction");
}
