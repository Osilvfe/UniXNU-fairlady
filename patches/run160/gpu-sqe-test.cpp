#include "GpuSqeObserve.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

static std::vector<unsigned> checkpoints;
static bool storeReturned, storeBarrier;
static constexpr unsigned gmuBootReset = 0x1f800;
extern "C" void fairlady_gpu_checkpoint(unsigned, unsigned operation, uint32_t, uint64_t)
{
    if (operation == 10 || operation == 11 || operation == 13) assert(storeReturned && storeBarrier);
    checkpoints.push_back(operation);
}

struct Port {
    FairladyGpuBootMemory *memory = nullptr;
    FairladyGpuBootMemory gpuMemory = {};
    uint32_t ring[2048] = {}, memptrs[1024] = {}, target[1024] = {};
    std::map<unsigned, uint32_t> registers;
    std::vector<unsigned> writes;
    bool apReady = false, apPending = false, apStarted = false, rawInFlight = false;
    bool power = true, ready = true, frozenClock = false, attached = true, injectPending = false;
    bool losePowerOnStore = false;
    uint32_t controlReadback = 0, sampleFsr = 0x400;
    unsigned snapshots = 0;
    unsigned controlReads = 0;
    unsigned accessDenied = 0, faultAt = UINT32_MAX, captures = 0, submitted = 0, sqeWrites = 0;
    unsigned failPhase = 0, dirtyWord = UINT32_MAX;
    uint64_t now = 0, rate = 1000000;
    struct Window {
        Port *owner;
        void write(unsigned offset, uint32_t value) {
            assert(offset == 0x815 * 4 && value == 2);
            assert(owner->apPending && owner->apStarted && owner->submitted == 1);
            owner->sqeWrites++;
            if (owner->losePowerOnStore) owner->power = false;
            storeReturned = true;
        }
        uint32_t read(unsigned offset) {
            assert(offset == 0x815 * 4 && owner->power && owner->apPending && owner->apStarted);
            assert(owner->sqeWrites == 1 && storeReturned && storeBarrier);
            owner->controlReads++;
            return owner->controlReadback;
        }
    } gpu = {this};
    Port() { registers[0x815] = 0; }
    bool prepareGpu(FairladyGpuBootMemory &value) {
        memory = &value;
        value.sqe = {0x100000, 0x20000, nullptr};
        value.aqe = {0x180000, 0x20000, nullptr};
        value.pwrup = {0x301000, 4096, nullptr};
        value.fence = {0x302000, 4096, target};
        value.ring = {0x200000, 8192, ring};
        value.memptrs = {0x300000, 4096, memptrs};
        return failPhase != 20;
    }
    bool activateGpu(FairladyGpuBootMemory &value) {
        value.frozen = 1;
        value.translation.attached = attached;
        value.translation.bank = 0;
        return failPhase != 21;
    }
    bool prepareGpuAperture(FairladyGpuBootMemory &, FairladyGpuApertureReport &) { return true; }
    bool gpuCommand(const uint32_t *command, unsigned count, unsigned id) {
        assert(id == 30 && count == 4 && command[3] == 0xffff0001U);
        submitted++;
        return true;
    }
    uint32_t read(unsigned word) {
        assert(!apPending || !gpuRegisterNeedsLease(word));
        if (word == 0x815) controlReads++;
        if (word == 0x1f992) return 1U << 31;
        return word == dirtyWord ? 1 : registers[word];
    }
    void write(unsigned word, uint32_t value) {
        assert(!apPending && word != 0x815 && !(word == 0x807 && value));
        registers[word] = value;
        writes.push_back(word);
    }
    bool gpuHealth(bool inspect = true) {
        assert(!apPending || !inspect);
        return now < faultAt;
    }
    uint32_t gxPower() { return 0; }
    bool allowGpuAccess(FairladyGpuExecReport &state) { state.lease = 1; return true; }
    bool gpuAccessReady() { return power; }
    bool configureGpu(FairladyGpuExecReport &) { return true; }
    bool startGpuQueue(FairladyGpuBootMemory &, FairladyGpuExecReport &) {
        apReady = ready;
        apPending = injectPending;
        return true;
    }
    bool gpuIdle() { assert(false); return false; }
    bool authenticateZap(FairladyGpuZapReport &) { assert(false); return false; }
    bool finishGpuSecurity() { assert(false); return false; }
    bool FairladyGpuMemoryFault(FairladyGpuBootMemory &, FairladyGpuExecReport *state) {
        state->smmuFsr = sampleFsr;
        return (sampleFsr & 0xc00001feU) != 0;
    }
    bool snapshotGpu(FairladyGpuExecReport &state) {
        snapshots++;
        GPU_SNAPSHOT_METHOD
    }
    void captureGpu(FairladyGpuExecReport &state) {
        captures++;
        state.gmuReset = 1;
        state.smmuFsr = now >= faultAt ? 8 : sampleFsr;
    }
    uint64_t ticks() { return now; }
    uint64_t frequency() { return rate; }
    void delay() { if (!frozenClock) now += 1000; }
    void fence() { if (storeReturned) storeBarrier = true; }
};

LEGACY_OBSERVER

static struct { unsigned groups = 2; } gmu_bus;
static void line(char *buffer, size_t capacity, const FairladyGpuExecReport &state)
{
    SQE_HUD_METHOD
}

static int observe(Port &port, FairladyGpuExecReport &report,
    int (*observer)(Port &, FairladyGpuBootMemory &, FairladyGpuExecReport &) = gpuSqeObserve<Port>)
{
    storeReturned = storeBarrier = false;
    checkpoints.clear();
    port.gpuMemory = {};
    const int result = gpuExecSequence(port, port.gpuMemory, &report, observer);
    assert(!report.cpReady && !report.zap.authenticated && !report.fence && !port.target[0]);
    assert(port.submitted <= 1);
    for (unsigned word : port.writes) assert(word != 0x807 && word != 0x815);
    assert(port.sqeWrites <= 1 && bool(report.sqeReturned) == bool(port.sqeWrites));
    return result;
}

int main()
{
    FairladyGpuExecReport report;
    Port normal;
    assert(observe(normal, report) == gpuSqeObserveUnlatched);
    assert(report.phase == 36 && report.sqeOnly && report.sqeReturned && report.sqePolls == 1001);
    assert(report.sqeBefore == 0 && report.sqeAfter == 0 && normal.controlReads == 2);
    assert(report.result == 117 && report.rawPending && report.quarantined);
    assert(normal.snapshots == 1 && report.smmuFsr == 0x400 && !report.gmuReset);
    assert(normal.now == 1000000 && normal.sqeWrites == 1 && !normal.captures);
    assert(normal.apPending && normal.apStarted && checkpoints.back() == 11);
    char text[192]; line(text, sizeof(text), report);
    assert(!strcmp(text, "GPUQ OBS2 36/117 ret=1 ctl=0/0 wp=0 B=2 n=1001 fs=400"));
    assert(strlen(text) < 80);
    char small[5] = {}; line(small, sizeof(small), report); assert(!small[4]);
    Port legacy;
    assert(observe(legacy, report, gpuSqeObserve159<Port>) == gpuSqeObserveControl);
    assert(report.phase == 35 && report.sqeReturned && !report.sqePolls && !legacy.snapshots);
    assert(report.sqeBefore == 0 && report.sqeAfter == 0 && legacy.captures == 1 && report.gmuReset);
    line(text, sizeof(text), report);
    assert(!strcmp(text, "GPUQ FAIL 35/116 ret=1 ctl=0/0 wp=0 B=2 n=0 fs=400"));
    Port latched; latched.controlReadback = 2;
    assert(observe(latched, report) == gpuSqeObserveHold && !latched.captures);
    line(text, sizeof(text), report); assert(strstr(text, "GPUQ HALT2 36/112 ret=1 ctl=0/2"));
    for (unsigned phase : {20U, 21U}) {
        Port early; early.failPhase = phase;
        assert(observe(early, report) == (phase == 20 ? 100 : 101));
        assert(!early.sqeWrites && early.captures == 1 && !report.sqeOnly);
    }
    Port ready; ready.ready = false;
    assert(observe(ready, report) == gpuSqeObserveRefused && !ready.sqeWrites);
    Port power; power.power = false;
    assert(observe(power, report) == gpuSqeObserveRefused && !power.sqeWrites);
    Port pending; pending.injectPending = true;
    assert(observe(pending, report) == gpuSqeObserveRefused && !pending.sqeWrites);
    assert(report.sqeWptr == UINT32_MAX);
    Port started; started.apStarted = true;
    assert(observe(started, report) == gpuSqeObserveRefused && !started.sqeWrites);
    Port raw; raw.rawInFlight = true;
    assert(observe(raw, report) == gpuSqeObserveRefused && !raw.sqeWrites);
    Port detached; detached.attached = false;
    assert(observe(detached, report) == gpuSqeObserveRefused && !detached.sqeWrites);
    for (unsigned word : {0x806U, 0x807U}) {
        Port cursor; cursor.dirtyWord = word;
        assert(observe(cursor, report) == gpuSqeObserveRefused && !cursor.sqeWrites);
        assert(report.sqeWptr == unsigned(word == 0x807));
    }
    for (unsigned index : {0U, 1U, 2U}) {
        Port dirty; dirty.memptrs[index] = 1;
        assert(observe(dirty, report) == gpuSqeObserveRefused && !dirty.sqeWrites);
    }
    Port fault; fault.faultAt = 17000;
    assert(observe(fault, report) == gpuSqeObserveFault && fault.captures == 1);
    assert(report.sqeReturned && report.smmuFsr == 8 && fault.apPending && fault.apStarted && report.gmuReset);
    line(text, sizeof(text), report); assert(strstr(text, "GPUQ FAIL 36/114 ret=1 ctl=0/0 wp=0"));
    Port clock; clock.frozenClock = true;
    assert(observe(clock, report) == gpuSqeObserveClock && report.sqePolls == 10000 && clock.captures == 1);
    Port denied; denied.accessDenied = 1;
    assert(observe(denied, report) == gpuSqeObserveRefused && !denied.sqeWrites);
    Port unreadable; unreadable.registers[0x815] = UINT32_MAX;
    assert(observe(unreadable, report) == gpuSqeObserveControl && !unreadable.sqeWrites);
    for (uint32_t value : {0U, 1U, 2U, 3U}) {
        Port original; original.registers[0x815] = value;
        assert(observe(original, report) == gpuSqeObserveUnlatched && original.controlReads == 2);
        assert(report.sqeBefore == value && report.sqeAfter == 0 && report.sqeReturned);
        assert(original.apStarted && report.sqePolls == 1001);
    }
    Port longFault; longFault.faultAt = 900000;
    assert(observe(longFault, report) == gpuSqeObserveFault && report.sqeReturned);
    for (uint32_t value : {1U, 3U, 0x100U, UINT32_MAX}) {
        Port rejected; rejected.controlReadback = value;
        assert(observe(rejected, report) == gpuSqeObserveControl && rejected.controlReads == 2);
        assert(report.sqeReturned && !report.sqePolls);
    }
    Port reserved; reserved.controlReadback = 0x102;
    assert(observe(reserved, report) == gpuSqeObserveHold && report.sqeAfter == 0x102);
    Port realFault; realFault.sampleFsr = 0x408;
    assert(observe(realFault, report) == gpuSqeObserveFault && realFault.snapshots == 1);
    assert(realFault.captures == 1 && report.smmuFsr == 0x408 && report.gmuReset);
    Port reset; reset.registers[gmuBootReset] = 1;
    assert(observe(reset, report) == gpuSqeObserveFault && reset.snapshots == 1 && reset.captures == 1);
    Port powerLost; powerLost.losePowerOnStore = true;
    assert(observe(powerLost, report) == gpuSqeObserveControl && powerLost.controlReads == 1);
    assert(report.sqeReturned && report.sqeAfter == UINT32_MAX);
    line(text, sizeof(text), report); assert(strlen(text) < 80 && strstr(text, "ctl=0/ffffffff"));
    Port invalidClock; invalidClock.rate = 0;
    assert(observe(invalidClock, report) == 100 && !invalidClock.sqeWrites);
    line(text, sizeof(text), report); assert(strlen(text) < 80);
    puts("PASS: Run159 false116 reproduced; zero readback remains unconfirmed117, real FORMAT-only snapshot without reset, true faults retained, no enable/CP/WPTR/ZAP");
}
