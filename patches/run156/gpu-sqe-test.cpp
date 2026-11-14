#include "GpuSqeObserve.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

static std::vector<unsigned> checkpoints;
static bool storeReturned, storeBarrier;
extern "C" void fairlady_gpu_checkpoint(unsigned, unsigned operation, uint32_t, uint64_t)
{
    if (operation == 10 || operation == 11) assert(storeReturned && storeBarrier);
    checkpoints.push_back(operation);
}

struct Port {
    FairladyGpuBootMemory *memory = nullptr;
    uint32_t ring[2048] = {}, memptrs[1024] = {}, target[1024] = {};
    std::map<unsigned, uint32_t> registers;
    std::vector<unsigned> writes;
    bool apReady = false, apPending = false, apStarted = false, rawInFlight = false;
    bool power = true, ready = true, frozenClock = false, attached = true, injectPending = false;
    unsigned accessDenied = 0, faultAt = UINT32_MAX, captures = 0, submitted = 0, sqeWrites = 0;
    unsigned failPhase = 0, dirtyWord = UINT32_MAX;
    uint64_t now = 0, rate = 1000000;
    struct Window {
        Port *owner;
        void write(unsigned offset, uint32_t value) {
            assert(offset == 0x815 * 4 && value == 1);
            assert(owner->apPending && owner->apStarted && owner->submitted == 1);
            owner->sqeWrites++;
            storeReturned = true;
        }
    } gpu = {this};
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
        if (word == 0x1f992) return 1U << 31;
        return word == dirtyWord ? 1 : registers[word];
    }
    void write(unsigned word, uint32_t value) {
        assert(!apPending && !(word == 0x807 && value));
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
    void captureGpu(FairladyGpuExecReport &state) {
        captures++;
        state.gmuReset = 1;
        if (now >= faultAt) state.smmuFsr = 8;
    }
    uint64_t ticks() { return now; }
    uint64_t frequency() { return rate; }
    void delay() { if (!frozenClock) now += 1000; }
    void fence() { if (storeReturned) storeBarrier = true; }
};

static struct { unsigned groups = 2; } gmu_bus;
static void line(char *buffer, size_t capacity, const FairladyGpuExecReport &state)
{
    SQE_HUD_METHOD
}

static int observe(Port &port, FairladyGpuExecReport &report)
{
    storeReturned = storeBarrier = false;
    checkpoints.clear();
    FairladyGpuBootMemory memory = {};
    const int result = gpuExecSequence(port, memory, &report, gpuSqeObserve<Port>);
    assert(!report.cpReady && !report.zap.authenticated && !report.fence && !port.target[0]);
    assert(port.submitted <= 1);
    for (unsigned word : port.writes) assert(word != 0x807);
    return result;
}

int main()
{
    FairladyGpuExecReport report;
    Port normal;
    assert(observe(normal, report) == gpuSqeObserveHold);
    assert(report.phase == 32 && report.sqeOnly && report.sqeReturned && report.sqePolls == 201);
    assert(report.result == 112 && report.rawPending && report.quarantined);
    assert(normal.now == 200000 && normal.sqeWrites == 1 && !normal.captures);
    assert(normal.apPending && normal.apStarted && checkpoints.back() == 11);
    char text[192]; line(text, sizeof(text), report);
    assert(!strcmp(text, "GPUQ HOLD s=32/112 ret=1 wp=0 B=2 mon=201 fs=0 cp=0 rst=0"));
    assert(strlen(text) < 80);
    char small[5] = {}; line(small, sizeof(small), report); assert(!small[4]);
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
    assert(report.sqeReturned && report.smmuFsr == 8 && fault.apPending && report.gmuReset);
    line(text, sizeof(text), report); assert(strstr(text, "GPUQ FAIL s=32/114 ret=1 wp=0"));
    Port clock; clock.frozenClock = true;
    assert(observe(clock, report) == gpuSqeObserveClock && report.sqePolls == 10000 && clock.captures == 1);
    Port denied; denied.accessDenied = 1;
    assert(observe(denied, report) == gpuSqeObserveRefused && !denied.sqeWrites);
    puts("PASS: production post-prepare SQE-only callback, no CP/WPTR/ZAP, post-barrier RET, bounded AO-only hold, guarded refusal/fault/clock and compact HUD");
}
