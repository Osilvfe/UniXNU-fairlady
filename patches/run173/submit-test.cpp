#include <cassert>
#include <cstdio>
#include <map>
#include <vector>
#include "GmuBootSeq.h"
#include "GpuSubmitSeq.h"
#include <IOKit/IOReturn.h>

static constexpr IOReturn kIOReturnBusy = 10;

static FairladyGmuBootInput bootInput;
static bool secureReady = true;
static bool FairladyGpuSecureReady() { return secureReady; }
static unsigned FairladyGpuSecureBindings() { return 1; }
static bool FairladyGpuMemoryFault(FairladyGpuBootMemory &, FairladyGpuExecReport *) { return false; }
IOReturn FairladyGpuSubmitNext(FairladyGmuBootReport *, FairladyGpuExecReport *);

struct Port {
    FairladyGpuBootMemory gpuMemory = {};
    FairladyGmuBootReport boot = {};
    FairladyGmuBootReport *activeBoot = &boot;
    FairladyGpuExecReport stable = {};
    FairladyGpuExecReport *activeExec = &stable;
    uint32_t page[1024] = {}, hfi[4096] = {};
    std::map<unsigned, uint32_t> registers;
    uint64_t now = 0, timerFrequency = 1000000, delayedAt = 0;
    uint32_t delayedIndex = 0, delayedValue = 0;
    unsigned submitBusy = 0, accessDenied = 0, doorbells = 0, deviceWrites = 0;
    unsigned resets = 0, captures = 0, commandWraps = 0, replyWraps = 0;
    unsigned badMode = 0, healthCalls = 0;
    bool gxActive = true, gxLease = true, rawInFlight = false;
    bool apPending = false, apStarted = false, reenter = false;
    Port()
    {
        boot.phase = 12;
        boot.sequence = 8;
        boot.ack = 11;
        gpuMemory.prepared = gpuMemory.frozen = 1;
        gpuMemory.translation.attached = gpuMemory.translation.tested = gpuMemory.translation.total = 1;
        gpuMemory.lpac.attached = gpuMemory.lpac.bank = gpuMemory.lpac.total = gpuMemory.lpac.tested = 1;
        gpuMemory.lpac.executeTotal = gpuMemory.lpac.executeTested = 1;
        gpuMemory.fence = {UINT64_C(0x1ff8000010000), sizeof(page), page};
        page[0] = stable.fence = 0x47505538;
        stable.phase = 30;
        stable.cpReady = stable.zap.authenticated = 1;
        registers[gmuBootFwResult] = 0x100;
    }
    void enqueue(const std::vector<uint32_t> &packet)
    {
        const unsigned base = 1236, header = 18;
        const unsigned start = hfi[header + 11], aligned = (packet.size() + 3) & ~3U;
        assert((hfi[header + 10] + 1024 - start - 1) % 1024 >= aligned);
        for (unsigned index = 0; index < aligned; index++)
            hfi[base + (start + index) % 1024] = index < packet.size() ? packet[index] : 0xfafafafa;
        hfi[header + 11] = (start + aligned) % 1024;
        if (hfi[header + 11] < start) replyWraps++;
    }
    void write(unsigned word, uint32_t value)
    {
        if (word != gmuBootDoorbell) {
            registers[word] = value;
            if (word == gmuBootReset && value) resets++;
            return;
        }
        assert(value == 1 && rawInFlight && activeExec && activeExec->submitPending);
        doorbells++;
        const unsigned start = hfi[16];
        uint32_t packet[5];
        for (unsigned index = 0; index < 5; index++) packet[index] = hfi[212 + (start + index) % 1024];
        assert((packet[0] & 255U) == 131 && ((packet[0] >> 8) & 255U) == 5);
        assert(packet[1] == gpuType7(0x3d, 3));
        const uint64_t address = uint64_t(packet[2]) | (uint64_t(packet[3]) << 32);
        assert(address == gpuMemory.fence.address + (activeExec->completed + 1) * 4);
        const unsigned slot = unsigned((address - gpuMemory.fence.address) / 4);
        assert(slot && slot <= gpuSubmitCount && !page[slot]);
        if (reenter) {
            const auto before = *activeExec;
            assert(FairladyGpuSubmitNext(activeBoot, activeExec) == kIOReturnBusy);
            assert(activeExec->submitted == before.submitted && activeExec->completed == before.completed);
        }
        if (badMode != 2 && badMode != 8 && badMode != 10) {
            page[slot] = badMode == 3 ? packet[4] ^ 1U : packet[4];
            deviceWrites++;
        }
        if (badMode == 4) page[900] = 0xdeadbeef;
        if (badMode == 8) {
            delayedAt = now + 17000;
            delayedIndex = slot;
            delayedValue = packet[4];
        }
        hfi[16] = hfi[17];
        if (hfi[16] < start) commandWraps++;
        if (badMode == 1) return;
        enqueue({0x10383, badMode == 5 ? packet[0] ^ (1U << 20) : packet[0], 0});
    }
    uint32_t read(unsigned word)
    {
        if (word == 0x23b0c) return badMode == 6 ? 1U << 23 : 0;
        return registers[word];
    }
    uint32_t hfiRead(unsigned index) { return hfi[index]; }
    void hfiWrite(unsigned index, uint32_t value) { hfi[index] = value; }
    void fence() {}
    uint64_t ticks() { return now; }
    uint64_t frequency() { return timerFrequency; }
    void delay()
    {
        if (badMode != 10) now += 1000;
        if (delayedAt && now >= delayedAt) {
            page[delayedIndex] = delayedValue;
            delayedAt = 0;
            deviceWrites++;
        }
    }
    bool gpuAccessReady() { return gxLease && !registers[gmuBootReset]; }
    bool secureWindowReady() { return !rawInFlight && gpuAccessReady(); }
    bool gpuHealth(bool inspectGx = true)
    {
        assert(!inspectGx || !rawInFlight);
        healthCalls++;
        return badMode != 7 && !(badMode == 9 && doorbells);
    }
    static int sampleRawFault(Port &port, FairladyGmuBootReport &)
    {
        if (port.badMode != 11 || !port.doorbells) return 0;
        port.activeExec->asyncFault.kind = 1;
        return 120;
    }
    uint32_t gxPower() { return 0; }
    void capture(FairladyGmuBootReport &) { captures++; }
    int allocate(FairladyGmuMemRequest &, FairladyGmuServiceReport &) { return 89; }
    bool scaleGmu(unsigned) { return false; }
#include "SubmitPort.inc"
};

static Port bootPort;
#include "SubmitApi.inc"

static void resetPort()
{
    bootPort = Port();
    bootPort.activeBoot = &bootPort.boot;
    bootPort.activeExec = &bootPort.stable;
    bootPort.gpuMemory.fence.host = bootPort.page;
    bootInput = {};
    secureReady = true;
}

int main()
{
    resetPort();
    bootPort.reenter = true;
    auto &state = bootPort.stable;
    for (unsigned serial = 1; serial <= gpuSubmitCount; serial++) {
        assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnSuccess);
        assert(state.submitted == serial && state.completed == serial && !state.submitPending);
        assert(state.submitObserved == gpuSubmitValue(serial));
        assert(bootPort.activeExec == &bootPort.stable && !bootPort.submitBusy);
    }
    assert(state.phase == 32 && state.submitVerified && state.fence == 0x47505538);
    assert(bootPort.deviceWrites == 256 && bootPort.doorbells == 256);
    assert(bootPort.commandWraps == 2 && bootPort.replyWraps == 1 && bootPort.boot.sequence == 264);
    assert(bootPort.boot.ack == 267 && !bootPort.resets);
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnSuccess && bootPort.doorbells == 256);
    bootPort.page[250] ^= 1;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnError && state.result == 144);
    assert(bootPort.doorbells == 256 && state.completed == 256 && state.quarantined);
    for (unsigned mode = 1; mode <= 11; mode++) {
        resetPort();
        bootPort.badMode = mode;
        const IOReturn result = FairladyGpuSubmitNext(&bootPort.boot, &state);
        if (mode == 8) {
            assert(result == kIOReturnSuccess && state.completed == 1 && bootPort.now == 17000);
            continue;
        }
        const int expected = mode == 1 || mode == 5 || mode == 11 ? 141 :
            mode == 6 || mode == 9 ? 142 : mode == 2 || mode == 10 ? 143 : mode == 7 ? 145 : 144;
        assert(result == kIOReturnError && state.result == expected && state.quarantined && !state.completed);
        assert(!bootPort.submitBusy && bootPort.activeExec == &state);
        if (mode == 1 || mode == 5 || mode == 6 || mode == 9 || mode == 11)
            assert(bootPort.rawInFlight && !bootPort.resets);
        const unsigned doorbells = bootPort.doorbells, captures = bootPort.captures;
        assert(gpuSubmitStep(bootPort, bootPort.gpuMemory, state) == expected);
        assert(state.result == expected && bootPort.doorbells == doorbells && bootPort.captures == captures);
    }
    for (unsigned invalid = 0; invalid < 18; invalid++) {
        resetPort();
        if (invalid == 0) state.cpReady = 0;
        if (invalid == 1) state.zap.authenticated = 0;
        if (invalid == 2) state.fence = 0;
        if (invalid == 3) bootPort.gpuMemory.frozen = 0;
        if (invalid == 4) bootPort.gpuMemory.lpac.attached = 0;
        if (invalid == 5) bootPort.gpuMemory.fence.bytes = 4;
        if (invalid == 6) bootPort.gpuMemory.fence.host = nullptr;
        if (invalid == 7) bootPort.gpuMemory.fence.address += 4;
        if (invalid == 8) state.submitted = 1;
        if (invalid == 9) state.completed = 257;
        if (invalid == 10) state.submitVerified = 1;
        if (invalid == 11) bootPort.page[1] = gpuSubmitValue(1);
        if (invalid == 12) bootPort.page[0] = 0;
        if (invalid == 13) bootPort.page[1023] = 1;
        if (invalid == 14) bootPort.timerFrequency = 0;
        if (invalid == 15) bootPort.timerFrequency = UINT64_MAX;
        if (invalid == 16) state.phase = 29;
        if (invalid == 17) state.submitPending = 1;
        assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnError);
        assert(state.result == (invalid >= 11 && invalid <= 13 ? 146 : 140));
        assert(!bootPort.doorbells && state.completed == (invalid == 9 ? 257U : 0U));
    }
    resetPort();
    bootPort.submitBusy = 1;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnBusy && !state.result);
    bootPort.submitBusy = 0;
    bootInput.hostRing = true;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnNotReady && !bootPort.doorbells);
    bootInput.hostRing = false;
    FairladyGmuBootReport foreign = bootPort.boot;
    assert(FairladyGpuSubmitNext(&foreign, &state) == kIOReturnNotReady);
    secureReady = false;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnNotReady);
    assert(FairladyGpuSubmitNext(nullptr, &state) == kIOReturnBadArgument);
    assert(FairladyGpuSubmitNext(&bootPort.boot, nullptr) == kIOReturnBadArgument);
    resetPort();
    state.phase = 31;
    state.submitPending = 1;
    state.submitExpected = gpuSubmitValue(1);
    const uint64_t address = bootPort.gpuMemory.fence.address + 4;
    const uint32_t allowed[] = {0, gpuType7(0x3d, 3), uint32_t(address), uint32_t(address >> 32), gpuSubmitValue(1)};
    assert(gpuOwnedSubmitCommand(allowed, 5, 131, bootPort.gpuMemory, state));
    for (unsigned index = 0; index < 5; index++) {
        std::vector<uint32_t> mutated(allowed, allowed + 5);
        mutated[index] ^= 1;
        assert(!gpuOwnedSubmitCommand(mutated.data(), 5, 131, bootPort.gpuMemory, state));
    }
    assert(!gpuOwnedSubmitCommand(allowed, 4, 131, bootPort.gpuMemory, state));
    assert(!gpuOwnedSubmitCommand(allowed, 5, 132, bootPort.gpuMemory, state));
    const uint32_t bootFence[] = {0, gpuType7(0x3d, 3), uint32_t(bootPort.gpuMemory.fence.address),
        uint32_t(bootPort.gpuMemory.fence.address >> 32), 0x47505538};
    assert(!bootPort.gpuCommand(bootFence, 5, 131) && !bootPort.doorbells);
    resetPort();
    bootPort.boot.sequence = 4095;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnError && state.result == 141);
    assert(!bootPort.doorbells && !bootPort.rawInFlight);
    resetPort();
    bootPort.now = UINT64_MAX - 10000;
    bootPort.badMode = 2;
    assert(FairladyGpuSubmitNext(&bootPort.boot, &state) == kIOReturnError && state.result == 143);
    puts("PASS: production submission step/API/RAW adapter/idle/capture with simulated firmware: 256 distinct writes, two command-ring wraps, one ACK-ring wrap, nonzero 49-bit address, reentry refusal, exact policy, delayed/stale/missing/corrupt writes, ACK/idle/health/fault failures, pending quarantine without reset, immutable first failure, finite sequence and timer wrap");
}
