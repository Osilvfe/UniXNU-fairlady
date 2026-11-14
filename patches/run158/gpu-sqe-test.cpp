#include "GpuSqeObserve.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>

static std::vector<unsigned> checkpoints;
extern "C" void fairlady_gpu_checkpoint(unsigned, unsigned operation, uint32_t, uint64_t)
{
    assert(operation != 2 && operation != 10 && operation != 13);
    checkpoints.push_back(operation);
}

struct Port {
    FairladyGpuBootMemory *memory = nullptr;
    uint32_t ring[2048] = {}, memptrs[1024] = {}, target[1024] = {};
    std::map<unsigned, uint32_t> registers;
    std::vector<unsigned> writes;
    bool apReady = false, apPending = false, apStarted = false, rawInFlight = false;
    bool power = true, ready = true, frozenClock = false, attached = true, injectPending = false;
    unsigned controlReads = 0;
    unsigned accessDenied = 0, faultAt = UINT32_MAX, captures = 0, submitted = 0, sqeWrites = 0;
    unsigned failPhase = 0, dirtyWord = UINT32_MAX;
    uint64_t now = 0, rate = 1000000;
    struct Window {
        Port *owner;
        void write(unsigned, uint32_t) { owner->sqeWrites++; assert(false); }
        uint32_t read(unsigned) { assert(false); return UINT32_MAX; }
    } gpu = {this};
    Port() { registers[0x815] = 3; }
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
    void captureGpu(FairladyGpuExecReport &state) {
        captures++;
        state.gmuReset = 1;
        if (now >= faultAt) state.smmuFsr = 8;
    }
    uint64_t ticks() { return now; }
    uint64_t frequency() { return rate; }
    void delay() { if (!frozenClock) now += 1000; }
    void fence() {}
};

static struct { unsigned groups = 2; } gmu_bus;
static void line(char *buffer, size_t capacity, const FairladyGpuExecReport &state)
{
    SQE_HUD_METHOD
}

static int observe(Port &port, FairladyGpuExecReport &report)
{
    checkpoints.clear();
    FairladyGpuBootMemory memory = {};
    const int result = gpuExecSequence(port, memory, &report, gpuSqeObserve<Port>);
    assert(!report.cpReady && !report.zap.authenticated && !report.fence && !port.target[0]);
    assert(port.submitted <= 1);
    for (unsigned word : port.writes) assert(word != 0x807 && word != 0x815);
    assert(!port.sqeWrites && !report.sqeReturned && report.sqeAfter == (report.sqeOnly ? UINT32_MAX : 0));
    return result;
}

int main()
{
    FairladyGpuExecReport report;
    Port normal;
    assert(observe(normal, report) == gpuSqeObserveHold);
    assert(report.phase == 34 && report.sqeOnly && !report.sqeReturned && report.sqePolls == 1001);
    assert(report.sqeBefore == 3 && report.sqeAfter == UINT32_MAX && normal.controlReads == 1);
    assert(report.result == 112 && report.rawPending && report.quarantined);
    assert(normal.now == 1000000 && !normal.sqeWrites && !normal.captures);
    assert(normal.apPending && !normal.apStarted && checkpoints.back() == 11);
    char text[192]; line(text, sizeof(text), report);
    assert(!strcmp(text, "GPUQ PRE 34/112 wr=0 pre=3 wp=0 B=2 n=1001 fs=0"));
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
    assert(!report.sqeReturned && report.smmuFsr == 8 && fault.apPending && !fault.apStarted && report.gmuReset);
    line(text, sizeof(text), report); assert(strstr(text, "GPUQ FAIL 34/114 wr=0 pre=3 wp=0"));
    Port clock; clock.frozenClock = true;
    assert(observe(clock, report) == gpuSqeObserveClock && report.sqePolls == 10000 && clock.captures == 1);
    Port denied; denied.accessDenied = 1;
    assert(observe(denied, report) == gpuSqeObserveRefused && !denied.sqeWrites);
    Port unreadable; unreadable.registers[0x815] = UINT32_MAX;
    assert(observe(unreadable, report) == gpuSqeObserveControl && !unreadable.sqeWrites);
    for (uint32_t value : {0U, 1U, 2U, 3U}) {
        Port original; original.registers[0x815] = value;
        assert(observe(original, report) == gpuSqeObserveHold && original.controlReads == 1);
        assert(report.sqeBefore == value && report.sqeAfter == UINT32_MAX && !report.sqeReturned);
        assert(!original.apStarted && report.sqePolls == 1001);
    }
    Port longFault; longFault.faultAt = 900000;
    assert(observe(longFault, report) == gpuSqeObserveFault && !report.sqeReturned);
    Port invalidClock; invalidClock.rate = 0;
    assert(observe(invalidClock, report) == 100 && !invalidClock.sqeWrites);
    line(text, sizeof(text), report); assert(strlen(text) < 80);
    puts("PASS: pre-SQE control without any SQE store, original control read once, no CP/WPTR/ZAP, 1s AO-only observation and compact HUD");
}
