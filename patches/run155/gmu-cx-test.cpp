#include <cassert>
#include <cstdio>
#include <vector>
#include <utility>
#include <map>
#include "GmuCxSeq.h"

struct Step {
    uint64_t function, argument, status, reply, resumeIn = 0, resumeOut = 0;
};

struct Port {
    std::vector<Step> steps = {{0x42000601, 0x02002801, 0, 1}, {0x42002801, 9, 0, 0}};
    std::vector<std::pair<size_t, uint32_t>> writes;
    unsigned calls = 0, counterCalls = 0, interruptCalls = 0, seedReads = 0, liveReads = 0;
    uint32_t reset = 1;
    uint64_t hz = 19200000, ticks = 1000000, gpuTicks = 0, seed = 0;
    bool enabled = true, frozen = false, backwards = false;
    unsigned rejectedAhb = 0;
    std::map<unsigned, uint32_t> ahb;
    uint32_t read32(size_t offset)
    {
        if (offset >= 0x67040 && offset <= 0x67050) return ahb[unsigned(offset)];
        if (offset == 0x47000) return reset;
        if (offset == 0x67200 || offset == 0x67204) {
            seedReads++;
            return offset == 0x67200 ? uint32_t(seed) : uint32_t(seed >> 32);
        }
        assert(offset == 0x47100 || offset == 0x47104);
        liveReads++;
        return offset == 0x47100 ? uint32_t(gpuTicks) : uint32_t(gpuTicks >> 32);
    }
    void write32(size_t offset, uint32_t value)
    {
        if (offset >= 0x67040 && offset <= 0x67050) {
            assert(enabled && calls >= 2);
            writes.emplace_back(offset, value);
            if (offset != rejectedAhb) ahb[unsigned(offset)] = value;
            return;
        }
        assert(!enabled && (offset == 0x67200 || offset == 0x67204));
        writes.emplace_back(offset, value);
        seed = offset == 0x67200 ? (seed & UINT64_C(0xffffffff00000000)) | value :
            (uint64_t(value) << 32) | uint32_t(seed);
        gpuTicks = seed;
    }
    void smc(uint64_t registers[8])
    {
        assert(enabled && calls < steps.size());
        const auto &step = steps[calls++];
        assert(registers[0] == step.function && registers[1] == 1 && registers[2] == step.argument);
        assert(!registers[3] && !registers[4] && !registers[5] && registers[6] == step.resumeIn && !registers[7]);
        registers[0] = step.status; registers[1] = step.reply; registers[6] = step.resumeOut;
    }
    uint64_t frequency() { return hz; }
    uint64_t counter()
    {
        counterCalls++;
        ticks += 10;
        return backwards && counterCalls == 2 ? ticks - 100 : ticks;
    }
    bool interrupts(bool requested)
    {
        interruptCalls++;
        bool previous = enabled;
        enabled = requested;
        return previous;
    }
    void delay(unsigned microseconds) { assert(enabled); if (!frozen) gpuTicks += microseconds * hz / 1000000; }
};

int main()
{
    FairladyGmuCxReport report;
    Port normal;
    assert(!gmuCxPrerequisites(normal, &report));
    assert(report.phase == 4 && report.available && report.timerMoving && report.reset == 1);
    assert(report.calls == 2 && normal.writes.size() == 39 && normal.enabled && normal.interruptCalls == 4);
    assert(report.lastTick > report.firstTick && !report.queryStatus && !report.status && report.queryReply == 1);
    assert(!normal.seedReads && normal.liveReads == 6 && report.firstTick == normal.seed);
    assert(normal.gpuTicks > normal.seed);
    assert(report.ahbControl == 0x1b11 && report.ahbVerified == 5);
    assert((UINT64_C(1) << ((report.ahbControl & 31) + 1)) * 1000000 / 150000000 < 3410);
    assert(gmuCxAhbControl(150000000, 3410) == 0x1b11);
    assert(!gmuCxAhbControl(0, 3410) && !gmuCxAhbControl(150000000, 0));
    assert(!gmuCxAhbControl(150000000, 999) && !gmuCxAhbControl(UINT64_MAX, 3410));
    for (unsigned slot = 0; slot < 5; slot++) {
        Port rejected; rejected.rejectedAhb = 0x67040 + 4 * slot;
        assert(gmuCxPrerequisites(rejected, &report) == 28);
        assert(report.ahbVerified == slot && !rejected.counterCalls && !report.timerMoving);
        Port unreadable; unreadable.ahb[0x67040 + 4 * slot] = UINT32_MAX;
        assert(gmuCxPrerequisites(unreadable, &report) == 28);
        assert(report.ahbVerified == slot && !unreadable.counterCalls);
    }
    Port unsupported;
    unsupported.steps[0].reply = 0;
    assert(gmuCxPrerequisites(unsupported, &report) == 23 && unsupported.calls == 1 && unsupported.writes.empty());
    Port unavailable;
    unavailable.steps[0].status = UINT64_MAX;
    assert(gmuCxPrerequisites(unavailable, &report) == 22 && report.queryStatus == UINT64_MAX && unavailable.writes.empty());
    Port denied;
    denied.steps[1].status = UINT64_MAX - 3;
    assert(gmuCxPrerequisites(denied, &report) == 24 && denied.writes.empty());
    Port resumed;
    resumed.steps = {{0x42000601, 0x02002801, 1, 0, 0, 0x55},
        {1, 0x02002801, 0, 1, 0x55, 0}, {0x42002801, 9, 0, 0}};
    assert(!gmuCxPrerequisites(resumed, &report) && report.interrupted == 1 && report.calls == 3);
    Port looping;
    looping.steps.clear();
    for (unsigned index = 0; index < 32; index++)
        looping.steps.push_back({index ? 1u : 0x42000601u, 0x02002801, 1, 0, index ? 0x55u : 0u, 0x55});
    assert(gmuCxPrerequisites(looping, &report) == 22 && report.calls == 32 && looping.writes.empty());
    Port waitQueue;
    waitQueue.steps[1].status = 2;
    assert(gmuCxPrerequisites(waitQueue, &report) == 24 && waitQueue.writes.empty());
    Port running;
    running.reset = 0;
    assert(gmuCxPrerequisites(running, &report) == 21 && !running.calls && running.writes.empty());
    Port noClock;
    noClock.hz = 0;
    assert(gmuCxPrerequisites(noClock, &report) == 25 && noClock.writes.empty());
    Port frozen;
    frozen.frozen = true;
    assert(gmuCxPrerequisites(frozen, &report) == 27 && frozen.enabled && !report.timerMoving);
    Port backwards;
    backwards.backwards = true;
    assert(gmuCxPrerequisites(backwards, &report) == 26 && backwards.enabled && backwards.interruptCalls == 2);
    puts("PASS: exact SCM/init9, bounded resumes, distinct static seed/live AO counter, frozen counter refusal, IRQ restoration, no CM3 release");
}
