#define main legacy_hfi_test_main
#include "hfi-boot-test.cpp"
#undef main

struct HostPort : Port {
    bool secureRequest = false;
    unsigned ringOffset = 0;
    std::vector<unsigned> ids;
    void write(unsigned word, uint32_t value)
    {
        if (word != gmuBootDoorbell) {
            Port::write(word, value);
            if (word == gmuBootHfiInit && value)
                hfi[16] = hfi[17] = hfi[28] = hfi[29] = ringOffset;
            return;
        }
        assert(value == 1 && doorbells < 4);
        const unsigned start = hfi[16], count = (hfi[212 + start] >> 8) & 255U;
        const uint32_t header = hfi[212 + start];
        const unsigned expected[] = {15, 3, 14, 10};
        assert((header & 255U) == expected[doorbells]);
        assert(header >> 20 == doorbells + 1 && !(header & 0xf0000U));
        ids.push_back(header & 255U);
        assert(hfi[17] == (start + ((count + 3) & ~3U)) % 1024);
        if (doorbells == 2) assert(count == 2 && !hfi[212 + (start + 1) % 1024]);
        if (doorbells == 3) assert(count == 1);
        doorbells++;
        if (!ackTimeout) respond();
        if (doorbells == 4 && secureRequest) {
            const uint32_t request[] = {(11U << 8) | 20, 1, 0, 0, 0x1007, 5, 0, 9, 0, 0x13f000, 0};
            const unsigned offset = hfi[29];
            for (unsigned index = 0; index < 12; index++)
                hfi[1236 + (offset + index) % 1024] = index < 11 ? request[index] : 0xfafafafaU;
            hfi[29] = (offset + 12) % 1024;
        }
    }
};

int main()
{
    auto profile = input(); profile.startEnabled = profile.hostRing = true;
    for (unsigned offset = 0; offset < 1024; offset += 4) {
        HostPort port;
        port.ringOffset = offset;
        FairladyGmuBootReport report;
        const int result = gmuBootSequence(port, profile, &report);
        if (result) std::fprintf(stderr, "AP offset=%u phase=%u result=%d ack=%u seq=%u\n",
            offset, report.phase, result, report.ack, report.sequence);
        assert(!result);
        assert(report.hostRing && report.ack == 4 && report.sequence == 4 && report.phase == 12);
        assert(!report.aqeEnabled && !report.aqeConfigured && gmuBootReadyForGpu(profile, report));
        assert(port.ids == std::vector<unsigned>({15, 3, 14, 10}));
        auto mismatch = profile; mismatch.hostRing = false;
        assert(!gmuBootReadyForGpu(mismatch, report));
    }
    for (unsigned failure = 0; failure < 4; failure++) {
        HostPort port;
        port.rejectAt = failure + 1; port.payload = UINT32_MAX;
        FairladyGmuBootReport report;
        assert(gmuBootSequence(port, profile, &report));
        assert(!gmuBootReadyForGpu(profile, report) && port.resets == 1);
    }
    HostPort timeout; timeout.ackTimeout = true;
    FairladyGmuBootReport report;
    assert(gmuBootSequence(timeout, profile, &report) == 80 && timeout.resets == 1);
    HostPort secure; secure.secureRequest = true;
    assert(gmuBootSequence(secure, profile, &report) == 90 && secure.resets == 1);
    assert(!gmuBootReadyForGpu(profile, report));
    for (unsigned mode = 0; mode < 2; mode++) {
        HostPort port;
        auto invalid = profile;
        invalid.aqeEnabled = mode == 0; invalid.aqeConfigure = mode == 1;
        assert(gmuBootSequence(port, invalid, &report) == 71 && port.writes.empty());
    }
    puts("PASS: AP profile four ACKs/all256 offsets, no HWSCHED/KPROF/AQE control, mixed-profile/secure/negative ACK/timeout fail closed");
}
