#include "GpuApRing.h"
#include <cassert>
#include <cstdio>
#include <map>
#include <vector>

static FairladyGmuBootInput bootInput;
static bool sqeDoorbellGap;
extern "C" void fairlady_gpu_checkpoint(unsigned, unsigned, uint32_t, uint64_t)
{
    assert(!sqeDoorbellGap);
}
struct Port {
    FairladyGpuBootMemory gpuMemory = {};
    FairladyGpuExecReport state = {};
    FairladyGpuExecReport *activeExec = &state;
    NativeAdrenoRing apRing;
    bool apReady = false, apPending = false, apStarted = false, rawInFlight = false, power = true;
    bool stall = false, corrupt = false, lostStart = false;
    unsigned accessDenied = 0, apFence = 0, submitted = 0, readsWhilePending = 0, starts = 0;
    std::vector<unsigned> criticalWrites;
    unsigned badRead = UINT32_MAX;
    uint64_t now = 0;
    uint32_t commands[2048] = {}, memptrs[1024] = {}, target[1024] = {};
    std::map<unsigned, uint32_t> registers;
    struct Window {
        Port *owner;
        void write(unsigned offset, uint32_t value) {
            assert(owner->apPending);
            owner->criticalWrites.push_back(offset / 4);
            if (offset == 0x815 * 4) {
                assert(owner->apStarted && !owner->submitted && !owner->starts && value == 1);
                assert(owner->commands[0] && owner->commands[16]);
                owner->starts++;
                sqeDoorbellGap = true;
                if (owner->lostStart) owner->stall = true;
                else owner->registers[0x815] = value;
                return;
            }
            assert(offset == 0x807 * 4 && owner->starts == 1);
            sqeDoorbellGap = false;
            owner->submitted++;
            owner->registers[0x807] = value;
        }
    } gpu = {this};
    Port() {
        gpuMemory.frozen = gpuMemory.translation.attached = 1;
        gpuMemory.ring = {0x81000000, sizeof(commands), commands};
        gpuMemory.memptrs = {0x81002000, sizeof(memptrs), memptrs};
        gpuMemory.fence = {0x81003000, sizeof(target), target};
        gpuMemory.pwrup = {0x81004000, 4096, nullptr};
        state.phase = 25;
        for (auto &word : memptrs) word = 0xa5a5a5a5;
    }
    bool gpuAccessReady() { return power; }
    bool gpuHealth(bool inspect = true) { assert(!inspect || !apPending); return power; }
    uint32_t read(unsigned word) {
        readsWhilePending += apPending;
        assert(!apPending);
        return registers[word] ^ unsigned(word == badRead);
    }
    void write(unsigned word, uint32_t value) { assert(!apPending); registers[word] = value; }
    AP_DOORBELL_METHOD
    void fence() {}
    uint64_t ticks() { return now * 19; }
    uint64_t frequency() { return 19000000; }
    void delay() {
        now += 1000;
        if (stall || !power) return;
        const unsigned end = registers[0x807], beginning = registers[0x806];
        assert(end >= beginning + 7 && end <= 2048);
        if (commands[beginning] == gpuType7(0x3d, 3)) {
            assert(commands[beginning + 1] == gpuMemory.fence.address && !commands[beginning + 2]);
            target[0] = commands[beginning + 3];
        }
        assert(commands[end - 7 + 1] == apFence);
        assert(commands[end - 3] == gpuMemory.memptrs.address + 4);
        assert(commands[end - 1] == apFence);
        memptrs[1] = apFence + unsigned(corrupt);
        registers[0x806] = end;
    }
};

static bool prepare(Port &port)
{
    return gpuApPrepare(port, port.gpuMemory, port.state);
}

int main()
{
    bootInput.hostRing = true;
    Port port;
    assert(prepare(port) && port.apReady && port.apRing.chip()->generation == 8);
    assert(!port.memptrs[0] && !port.memptrs[1] && !port.registers.count(0x815) && !port.apStarted);
    assert(port.registers[0x808] == port.gpuMemory.memptrs.address + 8);
    const uint32_t cp[] = {0, gpuType7(0x17, 1), 1U << 27, gpuType7(0x48, 7),
        0x14b, 3, 0x20000000, 2, uint32_t(port.gpuMemory.pwrup.address), 0, 1U << 31};
    const uint32_t unsecure[] = {0, gpuType7(0x66, 1), 0};
    const uint32_t sentinel[] = {0, gpuType7(0x3d, 3), uint32_t(port.gpuMemory.fence.address), 0, 0x47505538};
    for (const auto &command : {std::vector<uint32_t>(cp, cp + 11),
                               std::vector<uint32_t>(unsecure, unsecure + 3),
                               std::vector<uint32_t>(sentinel, sentinel + 5)}) {
        assert(gpuApCommand(port, command.data(), command.size()) && port.apPending);
        assert(!gpuApCommand(port, command.data(), command.size()));
        assert(gpuApIdle(port) && !port.apPending);
    }
    assert(port.submitted == 3 && port.apFence == 3 && port.target[0] == 0x47505538 && !port.readsWhilePending);
    assert(port.starts == 1 && port.criticalWrites == std::vector<unsigned>({0x815, 0x807, 0x807, 0x807}));
    for (unsigned failure = 0; failure < 3; failure++) {
        Port failed;
        assert(prepare(failed) && !failed.starts && !failed.apStarted);
        failed.stall = failure == 0; failed.corrupt = failure == 1;
        assert(gpuApCommand(failed, cp, 11));
        if (failure == 2) failed.power = false;
        assert(!gpuApIdle(failed) && failed.apPending && !failed.readsWhilePending);
        assert(!gpuApCommand(failed, cp, 11));
        if (!failure) assert(failed.now >= 200000);
    }
    Port rejected;
    assert(prepare(rejected));
    const uint32_t invalid[] = {0, gpuType7(0x66, 1), 1};
    assert(!gpuApCommand(rejected, invalid, 3) && !rejected.apStarted && !rejected.starts);
    Port lost;
    assert(prepare(lost));
    lost.lostStart = true;
    assert(gpuApCommand(lost, cp, 11) && lost.apStarted && lost.apPending);
    assert(!gpuApIdle(lost) && lost.apPending && !lost.readsWhilePending && lost.now >= 200000);
    Port readback;
    assert(prepare(readback) && gpuApCommand(readback, cp, 11));
    readback.badRead = 0x815;
    assert(!gpuApIdle(readback) && readback.memptrs[1] == 1 && !readback.apPending);
    for (unsigned failure = 0; failure < 5; failure++) {
        Port invalid;
        if (failure == 0) invalid.gpuMemory.ring.address += 4096;
        if (failure == 1) invalid.power = false;
        if (failure == 2) invalid.gpuMemory.frozen = 0;
        if (failure == 3) invalid.gpuMemory.memptrs.host = nullptr;
        if (failure == 4) invalid.gpuMemory.translation.bank = 19;
        assert(!prepare(invalid) && invalid.registers.empty());
    }
    for (unsigned word : {0x806U, 0x807U}) {
        Port inherited;
        inherited.registers[word] = 9;
        assert(!prepare(inherited) && !inherited.apReady && !inherited.registers.count(0x815));
        assert(inherited.registers[word] == 9 && !inherited.registers.count(0x800));
    }
    for (unsigned word : {0x800U, 0x801U, 0x802U, 0x804U, 0x805U, 0x808U, 0x809U}) {
        Port readback;
        readback.badRead = word;
        assert(!prepare(readback) && !readback.apReady && !readback.registers.count(0x815));
    }
    puts("PASS: actual A8xx NativeAdrenoRing/AP adapter, three device fences, separate sentinel, timeout/power/corruption isolation, no pending GX reads");
}
