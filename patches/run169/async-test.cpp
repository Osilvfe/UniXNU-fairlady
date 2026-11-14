#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include "GpuAsyncFault.h"

struct Registers {
    std::map<unsigned, uint32_t> values;
    std::vector<unsigned> reads;
    uint32_t read(unsigned word) { reads.push_back(word); return values.at(word); }
    Registers() : values{{0x1f992, 0}, {0x23b05, 0}, {0x1f81c, 0x100}} {}
};

int main()
{
    for (unsigned bit = 0; bit < 32; bit++) {
        Registers peer;
        peer.values[0x1f992] = 1U << bit;
        const auto before = peer.values;
        FairladyGpuAsyncFault record = {};
        assert(gpuAsyncFaultSample(peer, &record) == (bit == 15));
        assert(peer.values == before && peer.reads.size() == 3);
        if (bit == 15) assert(record.kind == 1 && record.readable == 7);
        else assert(!record.kind && !record.readable);
    }
    for (unsigned word : {0x1f992U, 0x23b05U, 0x1f81cU}) {
        Registers peer;
        peer.values[word] = UINT32_MAX;
        FairladyGpuAsyncFault record = {};
        assert(gpuAsyncFaultSample(peer, &record) && record.kind == 2);
        assert(!strcmp(gpuAsyncFaultLabel(record), "READ"));
        if (word == 0x1f992) assert(peer.reads.size() == 1 && !record.readable);
        else assert(record.readable == (word == 0x23b05 ? 5U : 3U));
        peer.values[word] = 0;
        const auto reads = peer.reads;
        assert(gpuAsyncFaultSample(peer, &record) && peer.reads == reads && record.kind == 2);
    }
    for (unsigned kind : {1U, 3U, 4U}) {
        Registers peer;
        peer.values[kind == 1 ? 0x1f992 : kind == 3 ? 0x23b05 : 0x1f81c] =
            kind == 1 ? 1U << 15 : kind == 3 ? 0x20U : 0x200U;
        FairladyGpuAsyncFault record = {};
        assert(gpuAsyncFaultSample(peer, &record) && record.kind == kind);
        peer.values = {{0x1f992, 0}, {0x23b05, 0}, {0x1f81c, 0x100}};
        const auto reads = peer.reads;
        assert(gpuAsyncFaultSample(peer, &record) && peer.reads == reads && record.kind == kind);
    }
    Registers both;
    both.values[0x1f992] = 1U << 15;
    both.values[0x23b05] = UINT32_MAX;
    FairladyGpuAsyncFault record = {};
    assert(gpuAsyncFaultSample(both, &record) && record.kind == 1 && record.readable == 5);
    puts("PASS: actual async sampler detects CM3 bit15 without AO/FW error, ignores all other host bits, separates unreadable masks and preserves first fault without more MMIO");
}
