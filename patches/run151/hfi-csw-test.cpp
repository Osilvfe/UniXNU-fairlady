#define FAIRLADY_AQE_TEST_ONLY
#include "hfi-start-test.cpp"

struct CswPort : StartPort {
    unsigned request = 0;
    uint32_t flags = 0x33f, kind = 4, size = 0x13f000;
    CswPort()
    {
        aqeMode = true;
        for (unsigned index = 0; index < 6; index++) {
            FairladyGmuMemRequest seed = {0, 0x33f, 9, 0, 100 + index, 0, 16384, 0};
            assert(!gmuServiceAllocate(*this, memory, &seed));
        }
    }
    void sendRequest()
    {
        if (request == 2) {
            enqueue(1, {(1U << 16) | (3U << 8) | 10, startHeader, 0});
            return;
        }
        requestHeader = ((12U + request) << 20) | (11U << 8) | 20;
        enqueue(1, {requestHeader, 1, 0, 0, flags, request ? 25U : kind,
            0, 12 + request, 0, request ? 16384U : size, 0});
    }
    void write(unsigned word, uint32_t value)
    {
        if (word != gmuBootDoorbell || doorbells < 6) {
            StartPort::write(word, value);
            return;
        }
        assert(value == 1);
        const unsigned read = hfi[16], header = hfi[212 + read];
        const unsigned words = (header >> 8) & 255U, aligned = (words + 3) & ~3U;
        std::vector<uint32_t> command(words);
        for (unsigned index = 0; index < words; index++)
            command[index] = hfi[212 + (read + index) % 1024];
        assert(hfi[17] == (read + aligned) % 1024);
        hfi[16] = hfi[17]; doorbells++;
        if ((header & 255U) == 10) {
            assert(header == 0x70010a && words == 1);
            startHeader = header; sendRequest(); return;
        }
        assert((header & 0xf00ffU) == 0x10014 && words == 11 && command[1] == requestHeader);
        const auto &entry = memory.entries[memory.count - 1];
        assert(command[2] == entry.gpuAddress && !command[3] && command[4] == 0x33f);
        assert(command[5] == (request ? 25U : 4U) && command[6] == 12 + request);
        assert(command[7] == command[6] && command[8] == entry.gmuAddress);
        assert(command[9] == (request ? 16384U : 0x13f000U) && !command[10]);
        replies++; request++; sendRequest();
    }
};

int main()
{
    auto qualified = input(); qualified.startEnabled = qualified.aqeEnabled = true;
    FairladyGmuBootReport report;
    for (unsigned offset = 0; offset < 1024; offset += 4) {
        CswPort port; port.ringOffset = offset;
        assert(!gmuBootSequence(port, qualified, &report));
        assert(report.phase == 12 && report.ack == 7 && report.aqeEnabled && !report.reset);
        assert(report.context.baseKiB * 1024 == 0x13f000);
        assert(report.services.allocations == 8 && report.services.requests == 2 && port.replies == 2);
        assert(port.memory.pools[3].used < gmuServicePoolBytes && !port.resets);
        assert(!gmuBootPoll(port, qualified, report));
    }
    for (unsigned failure = 0; failure < 3; failure++) {
        CswPort refused;
        if (!failure) refused.flags |= 0x1000;
        else if (failure == 1) refused.kind = 5;
        else refused.size = gmuServicePoolBytes + 1;
        assert(gmuBootSequence(refused, qualified, &report) == (failure == 2 ? 91 : 90));
        assert(report.phase == 11 && report.ack == 6 && report.reset == 1 && !refused.replies);
        assert(refused.memory.count == 6 && refused.resets == 1);
    }
    puts("PASS: photographed kind4/33f/13f000 with six prior allocations, AQE sandbox, all256 queue offsets, seven ACKs and secure/oversize refusal");
}
