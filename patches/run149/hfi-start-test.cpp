#define main prefix_test_main
#include "hfi-boot-test.cpp"
#undef main
#include <cstring>

struct StartPort : Port {
    FairladyGmuServiceMemory memory = {};
    unsigned ringOffset = 0;
    unsigned step = 0, replies = 0, failStep = 0;
    unsigned failure = 0;
    uint32_t startHeader = 0, requestHeader = 0, lastSequence = 6;
    std::vector<uint32_t> message;
    bool failBacking = false, aqeMode = false, aqeEnable = true;
    uint32_t aqeStatus = 0;
    bool commit(const FairladyGmuServiceMemory &, const FairladyGmuAllocation &) { return !failBacking; }
    StartPort()
    {
        memory.prepared = 1;
        for (unsigned index = 0; index < 8; index++)
            memory.pools[index] = {(index < 4 ? 0x60200000U : 0x200000U) + (index & 3U) * gmuServicePoolBytes,
                0xa7000 + index * gmuServicePoolBytes, 0};
    }
    int allocate(FairladyGmuMemRequest &request, FairladyGmuServiceReport &report)
    {
        const int result = gmuServiceAllocate(*this, memory, &request);
        report.allocations = memory.count; report.bytes = memory.bytes;
        return result;
    }
    bool scaleGmu(unsigned level) { return level == 1; }
    void enqueue(unsigned queue, const std::vector<uint32_t> &packet)
    {
        const unsigned header = 6 + queue * 12, base = 212 + queue * 1024, start = hfi[header + 11];
        const unsigned aligned = (packet.size() + 3) & ~3U;
        assert((hfi[header + 10] + 1024 - start - 1) % 1024 >= aligned);
        for (unsigned index = 0; index < aligned; index++)
            hfi[base + (start + index) % 1024] = index < packet.size() ? packet[index] : 0xfafafafaU;
        hfi[header + 11] = (start + aligned) % 1024;
    }
    void next()
    {
        if (step <= 1) {
            const bool modern = step == 0;
            const unsigned count = modern ? 11 : 10;
            requestHeader = (0x901U << 20) | (count << 8) | 20;
            message = {requestHeader, modern ? 1U : 0U, 0, 0, modern ? 0x33fU : 8U, modern ? 1U : 9U, 0, step + 1, 0, 4097};
            if (modern) message.push_back(16 | (12U << 8));
            if (failure && step == failStep) {
                if (failure == 1) message[4] |= 0x1000;
                if (failure == 2) message[5] = 11;
                if (failure == 3) message[10] = 255;
                if (failure == 4) { message.pop_back(); message[0] -= 1U << 8; }
            }
        } else if (step == 2) {
            requestHeader = (0x902U << 20) | (3U << 8) | 110;
            message = {requestHeader, 0xffffffffU, 17};
        } else {
            message = {(3U << 8) | 200, 0, failure == 5 ? 2U : 1U};
            enqueue(1, message);
            if (failure == 11) return;
            message = {(1U << 16) | (3U << 8) | 10, startHeader, failure == 6 ? 0xffffffffU : 0};
            if (failure == 7) message[1] ^= 1U << 20;
            enqueue(1, message);
            if (failure == 10) registers[gmuBootReset] = 1;
            if (failure == 8) enqueue(2, {(2U << 8) | 100, 0x555});
            if (failure == 9) enqueue(1, message);
            return;
        }
        enqueue(1, message);
    }
    void write(unsigned word, uint32_t value)
    {
        if (word == gmuBootHfiInit && value)
            hfi[16] = hfi[17] = hfi[28] = hfi[29] = ringOffset;
        if (word != gmuBootDoorbell || doorbells < 5) { Port::write(word, value); return; }
        assert(value == 1);
        const unsigned read = hfi[16], words = (hfi[212 + read] >> 8) & 255U;
        std::vector<uint32_t> command(words);
        const unsigned aligned = (words + 3) & ~3U;
        assert(hfi[17] == (read + aligned) % 1024);
        for (unsigned index = 0; index < aligned; index++) {
            const uint32_t entry = hfi[212 + (read + index) % 1024];
            if (index < words) command[index] = entry; else assert(entry == 0xfafafafaU);
        }
        hfi[16] = hfi[17];
        doorbells++;
        if (aqeMode && words == 4 && command[0] == 0x60040b) {
            assert(command[1] == 29 && command[2] == unsigned(aqeEnable) && !command[3]);
            lastSequence = 7;
            enqueue(1, {(1U << 16) | (3U << 8) | 11, command[0], aqeStatus});
            return;
        }
        if (words == 1) {
            assert(command[0] == ((6U + unsigned(aqeMode)) << 20 | 0x10aU));
            startHeader = command[0]; next(); return;
        }
        assert(command[0] >> 20 == ++lastSequence && ((command[0] >> 16) & 15) == 1);
        assert(command[1] == requestHeader);
        if (step < 2) {
            assert(words == 11 && (command[0] & 255) == 20);
            assert(command[6] == step + 1 && command[7] == step + 1 && command[9] == 4097);
            assert(command[8] && (step || command[2]));
            assert(command[3] == 0);
            if (step == 1) assert(!command[2]);
        } else {
            assert(words == 6 && (command[0] & 255) == 110);
            assert(command[2] == 0xffffffffU && command[3] == 17 && !command[4] && !command[5]);
        }
        replies++; step++; next();
    }
};

#ifndef FAIRLADY_AQE_TEST_ONLY
int main()
{
    auto qualified = input(); qualified.startEnabled = true;
    FairladyGmuBootReport report;
    for (unsigned offset = 0; offset < 1024; offset += 4) {
        StartPort port;
        port.ringOffset = offset;
        assert(!gmuBootSequence(port, qualified, &report));
        assert(report.phase == 12 && report.ack == 6 && !report.reset && report.sequence == 9);
        assert(report.services.allocations == 2 && report.services.bytes == 16384);
        assert(report.services.counters == 1 && report.services.scales == 1 && report.services.requests == 4);
        assert(port.replies == 3 && port.memory.count == 2 && !port.resets);
        assert(!gmuBootPoll(port, qualified, report));
    }
    for (unsigned failure = 1; failure <= 11; failure++) {
        StartPort port; port.failure = failure;
        const int expected = failure <= 2 ? 90 : failure == 3 ? 91 : failure == 4 ? 89 :
            failure == 5 ? 93 : failure == 6 ? 83 : failure == 8 ? 84 : failure == 10 ? 85 : failure == 11 ? 80 : 82;
        assert(gmuBootSequence(port, qualified, &report) == expected);
        assert(report.phase == 11 && report.reset == 1 && report.captured && port.resets == 1);
        assert(report.ack == (failure >= 6 && failure != 7 && failure != 11 ? 6U : 5U));
    }
    StartPort backing; backing.failBacking = true;
    assert(gmuBootSequence(backing, qualified, &report) == 92 && !backing.replies && !backing.memory.count);
    StartPort monitor;
    assert(!gmuBootSequence(monitor, qualified, &report));
    for (unsigned index = 0; index < 130; index++) {
        monitor.enqueue(1, {(3U << 8) | 200, 0, 1});
        assert(!gmuBootPoll(monitor, qualified, report));
    }
    monitor.enqueue(1, {(1U << 16) | (3U << 8) | 10, 0x60010a, 0});
    assert(gmuBootPoll(monitor, qualified, report) == 82 && report.phase == 13 && report.reset == 1);
    StartPort reset;
    assert(!gmuBootSequence(reset, qualified, &report));
    reset.registers[gmuBootReset] = 1;
    assert(gmuBootPoll(reset, qualified, report) == 85 && report.phase == 13 && report.reset == 1);
    StartPort fault;
    assert(!gmuBootSequence(fault, qualified, &report));
    fault.registers[gmuBootAoStatus] = 1;
    assert(gmuBootPoll(fault, qualified, report) == 77 && report.captured && report.reset == 1);
    puts("PASS: complete six-command START with legacy/modern allocation, counter refusal, platform scale, all256 queue positions and runtime fault/late ACK isolation");
}
#endif
