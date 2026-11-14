#define main prior_hfi_test_main
#include "../run163/tests/hfi-boot-test.cpp"
#undef main
#include "GpuAsyncFault.h"
#include "LegacyTransfer.h"

struct RawPort : Port {
    unsigned consumed = 0, faultAfter = 0;
    bool flood = true, debugError = false, acknowledged = false;
    uint32_t sent = 0;
    FairladyGpuAsyncFault asyncFault = {};
    void enqueue(unsigned queue, const std::vector<uint32_t> &packet)
    {
        const unsigned header = 6 + queue * 12, base = 212 + queue * 1024;
        const unsigned start = hfi[header + 11], aligned = (packet.size() + 3) & ~3U;
        assert((hfi[header + 10] + 1024 - start - 1) % 1024 >= aligned);
        for (unsigned index = 0; index < aligned; index++)
            hfi[base + (start + index) % 1024] = index < packet.size() ? packet[index] : 0xfafafafaU;
        hfi[header + 11] = (start + aligned) % 1024;
    }
    void service() { enqueue(1, {0x9000036e, 1, 2}); }
    void hfiWrite(unsigned index, uint32_t value)
    {
        hfi.at(index) = value;
        if (index == 28 && flood) {
            consumed++;
            now += 1000;
            if (consumed >= 2000) {
                flood = false;
                enqueue(1, {0x1ff});
                return;
            }
            service();
            if (faultAfter && consumed == faultAfter) registers[gmuBootToHostInfo] |= 1U << 15;
        }
    }
    void write(unsigned word, uint32_t value)
    {
        writes.emplace_back(word, value);
        if (word != gmuBootDoorbell) {
            registers[word] = value;
            return;
        }
        doorbells++;
        const uint32_t header = hfi[212 + hfi[16]];
        hfi[16] = hfi[17];
        if ((header >> 16) & 15U) return;
        assert((header & 255U) == 131 && !sent);
        sent = header;
        if (flood) service();
        if (acknowledged) enqueue(1, {0x10383, sent, 0});
        if (debugError) enqueue(2, {0x264, 0x5151});
    }
};

static int observe(RawPort &port, FairladyGmuBootReport &)
{
    return gpuAsyncFaultSample(port, &port.asyncFault) ? 120 : 0;
}

int main()
{
    const uint32_t command[] = {0x1300383, 0, 0};
    for (unsigned mode = 0; mode < 4; mode++) {
        RawPort port;
        port.registers[gmuBootFwResult] = 0x100;
        port.registers[gmuBootHfiStatus] = 1;
        port.faultAfter = mode == 1 ? 3 : 0;
        port.debugError = mode == 2;
        port.flood = mode != 3;
        port.acknowledged = mode == 3;
        FairladyGmuBootReport report = {};
        report.phase = 12;
        const int result = gmuBootTransfer(port, input(), command, 3, report, observe);
        assert(result == (mode == 0 ? 80 : mode == 1 ? 120 : mode == 2 ? 84 : 0));
        assert(!port.resets);
        if (mode == 0) assert(port.consumed == 1000 && report.services.requests == 1000 && port.now == 1000000);
        if (mode == 1) assert(port.consumed == 3 && report.services.requests == 3 && port.asyncFault.kind == 1);
        if (mode == 2) assert(port.consumed == 32 && report.replyStatus == 0x5151);
        if (mode == 3) assert(report.ack == 1 && !report.services.requests);
    }
    for (unsigned mode = 0; mode < 3; mode++) {
        RawPort legacy;
        legacy.registers[gmuBootFwResult] = 0x100;
        legacy.registers[gmuBootHfiStatus] = 1;
        legacy.faultAfter = mode == 1 ? 3 : 0;
        legacy.debugError = mode == 2;
        FairladyGmuBootReport report = {};
        report.phase = 12;
        assert(gmuBootTransferPrior(legacy, input(), command, 3, report, observe) == 87);
        assert(legacy.consumed == 2000 && report.services.requests == 2000);
        assert(!legacy.asyncFault.kind && !legacy.resets && report.replyStatus != 0x5151);
    }
    puts("PASS: continuous live service queue cannot bypass deadline/observer or starve debug queue; CM3 abort after three packets, timeout after 1000, debug fault after32, healthy RAW ACK retained; no reset");
    puts("PASS: immutable Run168 transfer reproduces all three omissions until peer safety guard stops at2000; real deadline, CM3 and queued debug fault are bypassed");
}
