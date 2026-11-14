#define FAIRLADY_AQE_TEST_ONLY
#include "../run163/tests/hfi-start-test.cpp"
#include "GpuSecureRequest.h"

struct SecureStartPort : StartPort {
    fairlady_gpu_secure::CswLease lease = {};
    unsigned request = 0, secureReplies = 0, ordinaryAllocations = 0, ordinaryBytes = 0;
    unsigned variation = 0;
    bool modern = true, secureReady = true, repeat = true;
    FairladyGmuMemRequest pending = {};

    SecureStartPort()
    {
        aqeMode = true;
        for (unsigned index = 0; index < 6; index++) {
            FairladyGmuMemRequest seed = {0, 0x33f, 9, 0, 100 + index, 0, 16384, 0};
            assert(!gmuServiceAllocate(*this, memory, &seed));
        }
        ordinaryAllocations = memory.count;
        ordinaryBytes = memory.bytes;
    }
    int allocate(FairladyGmuMemRequest &allocation, FairladyGmuServiceReport &report)
    {
        int result;
        if (allocation.kind == 5 || (allocation.flags & 0x1000U)) {
            result = fairlady_gpu_secure::bindCsw(lease, allocation, secureReady, fairlady_gpu_secure::cswAddress, 0x13f000);
        } else {
            result = gmuServiceAllocate(*this, memory, &allocation);
            ordinaryAllocations = memory.count;
            ordinaryBytes = memory.bytes;
        }
        report.allocations = ordinaryAllocations + lease.bound;
        report.bytes = ordinaryBytes + lease.bound * 0x13f000;
        return result;
    }
    void sendRequest()
    {
        const unsigned final = repeat ? 4 : 3;
        if (request == final) {
            enqueue(1, {(1U << 16) | (3U << 8) | 10, startHeader, 0});
            return;
        }
        const bool secure = request == 1 || (repeat && request == 2);
        pending = {0, secure ? 0x1007U : 0x33fU, secure ? 5U : request ? 25U : 4U,
            0, secure ? 18U : 17U + request, 0, request && !secure ? 16384U : 0x13f000U, 0};
        if (modern) pending.align = (12U << 8) | 16U;
        if (secure && variation) {
            if (variation == 1) pending.flags ^= 4;
            if (variation == 2) pending.size += 4096;
            if (variation == 3) pending.gmuHandle = 0;
            if (variation == 4) pending.gpuAddress = 0x200000000;
            if (variation == 5) pending.align = 14U << 8;
            if (variation == 6 && request == 2) pending.gmuHandle++;
            if (variation == 7) pending.kind = 6;
            if (variation == 11) pending.align = 1U << 16;
            if (variation == 12) pending.gmuAddress = 4096;
            if (variation == 13) pending.hostHandle = 18;
            if (variation == 14) pending.align = 22;
        }
        const unsigned words = modern ? 11 : 10;
        requestHeader = ((12U + request) << 20) | (words << 8) | 20;
        std::vector<uint32_t> packet = {requestHeader, unsigned(modern), uint32_t(pending.gpuAddress),
            uint32_t(pending.gpuAddress >> 32), pending.flags, pending.kind, pending.hostHandle,
            pending.gmuHandle, pending.gmuAddress, pending.size};
        if (modern) packet.push_back(pending.align);
        if (secure && variation == 9) packet[1] = 2;
        if (secure && variation == 10) { packet.pop_back(); packet[0] -= 1U << 8; }
        if (secure && variation == 15) packet[0] |= 1U << 16;
        enqueue(1, packet);
    }
    void write(unsigned word, uint32_t value)
    {
        if (word != gmuBootDoorbell || doorbells < 6) { StartPort::write(word, value); return; }
        assert(value == 1);
        const unsigned read = hfi[16], header = hfi[212 + read];
        const unsigned words = (header >> 8) & 255U, aligned = (words + 3) & ~3U;
        std::vector<uint32_t> command(words);
        for (unsigned index = 0; index < words; index++) command[index] = hfi[212 + (read + index) % 1024];
        assert(hfi[17] == (read + aligned) % 1024);
        hfi[16] = hfi[17];
        doorbells++;
        if ((header & 255U) == 10) {
            assert(words == 1 && header == 0x70010a);
            startHeader = header;
            sendRequest();
            return;
        }
        assert(words == 11 && (header & 0xf00ffU) == 0x10014 && command[1] == requestHeader);
        if (pending.kind == 5) {
            assert(command[2] == 0xf0000000 && command[3] == 0 && command[4] == 0x1007 && command[5] == 5);
            assert(command[6] == 18 && command[7] == 18 && !command[8] && command[9] == 0x13f000);
            assert(command[10] == pending.align && lease.bound == 1);
            secureReplies++;
        } else {
            const auto &allocation = memory.entries[memory.count - 1];
            assert(command[2] == uint32_t(allocation.gpuAddress) && command[3] == uint32_t(allocation.gpuAddress >> 32) && command[4] == 0x33f);
            assert(command[5] == pending.kind && command[6] == pending.gmuHandle && command[8] == allocation.gmuAddress);
        }
        replies++;
        request++;
        sendRequest();
    }
};

int main()
{
    auto qualified = input();
    qualified.startEnabled = qualified.aqeConfigure = qualified.aqeEnabled = true;
    FairladyGmuBootReport report;
    for (bool modern : {false, true}) {
        for (unsigned offset = 0; offset < 1024; offset += 4) {
            SecureStartPort port;
            port.modern = modern;
            port.ringOffset = offset;
            assert(!gmuBootSequence(port, qualified, &report));
            assert(report.phase == 12 && report.ack == 7 && report.aqeEnabled && !report.hostRing);
            assert(port.replies == 4 && port.secureReplies == 2 && port.memory.count == 8);
            assert(report.services.allocations == 9 && report.services.requests == 4 && port.lease.bound == 1);
            assert(!port.resets && !report.reset && !gmuBootPoll(port, qualified, report));
        }
    }
    for (unsigned variation = 1; variation <= 15; variation++) {
        SecureStartPort port;
        port.variation = variation;
        if (variation == 8) port.secureReady = false;
        const unsigned code = variation == 1 || variation == 2 || variation == 7 || variation == 11 || variation == 14 ? 90 :
            variation == 5 ? 119 : variation == 8 ? 118 : variation == 15 ? 81 : 89;
        const int result = gmuBootSequence(port, qualified, &report);
        if (unsigned(result) != code) fprintf(stderr, "variation=%u result=%d expected=%u\n", variation, result, code);
        assert(unsigned(result) == code);
        assert(report.phase == 11 && report.ack == 6 && report.reset == 1 && port.resets == 1);
        assert(port.secureReplies == (variation == 6 ? 1U : 0U));
    }
    SecureStartPort generic;
    FairladyGmuMemRequest secure = {0, 0x1007, 5, 0, 18, 0, 0x13f000, 0};
    assert(gmuServiceValidate(secure) == 90 && gmuServiceAllocate(generic, generic.memory, &secure) == 90);
    uint32_t encoded[11] = {};
    secure.gpuAddress = UINT64_C(0x123456789);
    gmuServiceReply(secure, encoded);
    assert(encoded[2] == 0x23456789 && encoded[3] == 1);
    assert(!fairlady_gpu_secure::trustedRange(UINT64_C(0x100000000), 0x13f000));
    assert(fairlady_gpu_secure::bindCsw(generic.lease, secure, true, UINT64_C(0x100000000), 0x13f000) == 118);
    puts("PASS: HWSCHED/AQE seven ACKs, trusted-window CSW and 64-bit wire encoding and duplicate lease, two wire versions/all256 offsets, negative contracts, ordinary secure refusal retained");
}
