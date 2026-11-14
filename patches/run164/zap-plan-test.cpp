#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include "GpuZapPlan.h"

struct Port {
    unsigned calls = 0, failAt = ~0U;
    bool interrupt = false, resumed = false;
    uint64_t previous[8] = {};
    void fence() {}
    void delayMilliseconds(unsigned value) { assert(value == 30); }
    bool prepareMetadata(uint8_t *, uint64_t, size_t, FairladyGpuZapReport &) { return true; }
    bool publishMetadata(uint8_t *, uint64_t, size_t) { return true; }
    bool pasAvailable(FairladyGpuZapReport &state) { return gpuZapAvailable(*this, state); }
    void smc(uint64_t values[8])
    {
        if (values[0] == 1) {
            assert(interrupt && values[6] == 0x1234);
            for (unsigned index = 1; index <= 5; index++) assert(values[index] == previous[index]);
            resumed = true;
        } else {
            if (calls < 4) assert(values[0] == 0x42000601 && values[1] == 1);
            else if (calls == 4) assert(values[0] == 0x42000207 && values[2] == 13);
            else if (calls == 5) {
                assert(values[0] == 0x42000201 && values[1] == 0x82 && values[2] == 13 && values[3] == 0x130000000);
                if (interrupt && !resumed) {
                    memcpy(previous, values, sizeof(previous)); values[0] = 1; values[6] = 0x1234; return;
                }
            } else if (calls == 6)
                assert(values[0] == 0x42000202 && values[1] == 3 && values[2] == 13 &&
                    values[3] == 0x9959a000 && values[4] == 4096);
            else assert(values[0] == 0x42000205 && values[1] == 1 && values[2] == 13);
        }
        values[0] = calls == failAt ? uint64_t(-1) : 0;
        values[1] = calls < 5 ? 1 : 0;
        calls++;
    }
};

alignas(4096) static uint8_t metadata[3 * 4096], reserved[3 * 4096];

int main(int argc, char **argv)
{
    assert(argc == 2);
    FILE *stream = fopen(argv[1], "rb"); assert(stream);
    fseek(stream, 0, SEEK_END); const size_t bytes = ftell(stream); rewind(stream);
    std::vector<uint8_t> image(bytes); assert(fread(image.data(), 1, bytes, stream) == bytes); fclose(stream);
    FairladyGpuZapPlan plan;
    assert(gpuZapPlan(image.data(), bytes, &plan));
    assert(plan.headerBytes == 148 && plan.hashOffset == 8192 && plan.hashBytes == 0xf38);
    assert(plan.payloadOffset == 4096 && plan.payloadBytes == 1020 && plan.imageBytes == 4096);
    for (size_t prefix = 0; prefix < bytes; prefix++) assert(!gpuZapPlan(image.data(), prefix, &plan));
    for (unsigned fail = 0; fail <= 8; fail++) {
        memset(metadata, 0xa5, sizeof(metadata)); memset(reserved, 0xa5, sizeof(reserved));
        Port port; port.failAt = fail;
        FairladyGpuZapReport report;
        const int result = gpuZapAuthenticate(port, image.data(), bytes, metadata + 4096,
            0x130000000, reserved + 4096, &report);
        const int expected = fail < 5 ? 121 : fail == 5 ? 122 : fail == 6 ? 123 : fail == 7 ? 125 : 0;
        assert(result == expected && report.authenticated == (fail == 8));
        for (unsigned index = 0; index < 4096; index++)
            assert(metadata[index] == 0xa5 && metadata[8192 + index] == 0xa5 &&
                reserved[index] == 0xa5 && reserved[8192 + index] == 0xa5);
        if (fail < 7) {
            for (unsigned index = 0; index < 4096; index++) assert(reserved[4096 + index] == 0xa5);
        } else {
            assert(!memcmp(reserved + 4096, image.data() + 4096, 1020));
            for (unsigned index = 1020; index < 4096; index++) assert(!reserved[4096 + index]);
        }
        assert(!memcmp(metadata + 4096, image.data(), 148));
        assert(!memcmp(metadata + 4096 + 148, image.data() + 8192, 0xf38));
    }
    Port interrupted; interrupted.interrupt = true;
    FairladyGpuZapReport report;
    assert(!gpuZapAuthenticate(interrupted, image.data(), bytes, metadata + 4096, 0x130000000, reserved + 4096, &report));
    assert(interrupted.resumed && report.interrupted == 1 && report.authenticated && report.calls == 9);
    auto invalid = image;
    invalid[52 + 16] = 0; invalid[52 + 17] = 0x20;
    assert(!gpuZapPlan(invalid.data(), invalid.size(), &plan));
    Port untouched;
    assert(gpuZapAuthenticate(untouched, invalid.data(), invalid.size(), metadata + 4096,
        0x130000000, reserved + 4096, &report) == 120 && !untouched.calls);
    puts("PASS: real relocatable Gen80200 ZAP ELF32/metadata/payload, all truncated prefixes, PAS13 eight-call ABI, interrupted x6 resume and no unauthenticated success");
}
