#include <cassert>
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
#include "GpuExecSeq.h"
#include "GmuMemoryAccess.h"
#include "AdrenoPM4.h"

struct Port {
    std::map<unsigned, uint32_t> registers;
    std::vector<std::vector<uint32_t>> commands;
    FairladyGpuBootMemory *memory = nullptr;
    uint32_t target[1024] = {};
    uint64_t now = 0;
    unsigned failPhase = 0, captures = 0, failCode = 0, powerDelay = 0;
    unsigned badReadWord = UINT32_MAX;
    uint32_t powerStatus = 0;
    bool noFence = false, badHealth = false, failAperture = false, apertureReady = false;
    bool prepareGpuAperture(FairladyGpuBootMemory &value, FairladyGpuApertureReport &report)
    {
        assert(value.frozen && value.translation.attached && !commands.size());
        report.bank = value.translation.bank;
        report.configured = apertureReady = !failAperture;
        return apertureReady;
    }
    bool prepareGpu(FairladyGpuBootMemory &value)
    {
        if (failPhase == 20) return false;
        memory = &value;
        value.prepared = 1;
        value.sqe = {gmuGpuBootRegion(0xf0000000).address, 131072, nullptr};
        value.aqe = {gmuGpuBootRegion(0xf0000001).address, 4096, nullptr};
        value.pwrup = {gmuGpuBootRegion(0xf0000002).address, 4096, nullptr};
        value.fence = {gmuGpuBootRegion(0xf0000003).address, 4096, target};
        return true;
    }
    bool activateGpu(FairladyGpuBootMemory &value)
    {
        if (failPhase == 21) return false;
        value.frozen = value.translation.attached = 1;
        value.translation.bank = 19; value.translation.tested = value.translation.total = 34;
        return true;
    }
    bool gpuCommand(const uint32_t *command, unsigned count, unsigned id)
    {
        assert(apertureReady && gpuOwnedCommand(command, count, id, *memory));
        const unsigned phase = id == 30 ? 22 : count == 11 ? 26 : count == 3 ? 28 : 29;
        if (failPhase == phase) return false;
        commands.emplace_back(command, command + count);
        if (count == 5 && !noFence) target[0] = 0x47505538U;
        return true;
    }
    uint32_t read(unsigned word)
    {
        if (word == badReadWord) return registers[word] ^ 1U;
        if (word == 0x1f992) return failPhase == 23 ? 0 : 1U << 31;
        if (word == 0x816 && failPhase == 25) return 0;
        return registers[word];
    }
    void write(unsigned word, uint32_t value) { registers[word] = value; }
    bool gpuHealth() { return !badHealth; }
    bool gpuIdle() { return true; }
    bool allowGpuAccess(FairladyGpuExecReport &state) { state.lease = 1; return true; }
    bool configureGpu(FairladyGpuExecReport &) { return failPhase != 24; }
    bool startGpuQueue(FairladyGpuBootMemory &, FairladyGpuExecReport &) { return true; }
    bool authenticateZap(FairladyGpuZapReport &state)
    {
        if (failPhase == 27) return false;
        state.authenticated = 1;
        return true;
    }
    bool finishGpuSecurity() { assert(commands.size() == 3); return true; }
    void captureGpu(FairladyGpuExecReport &state) { captures++; failCode = state.result; state.gmuReset = 1; }
    uint32_t gxPower() { return now < powerDelay ? 3 : powerStatus; }
    uint64_t ticks() { return now; }
    uint64_t frequency() { return 1000000; }
    void delay() { now += 1000; }
    void fence() {}
};

int main()
{
    for (unsigned opcode = 0; opcode < 128; opcode++)
        for (unsigned count = 0; count <= 64; count++) {
            uint32_t header = 0;
            assert(AdrenoPM4Type7(opcode, count, &header) == AdrenoPM4Success);
            assert(gpuType7(opcode, count) == header);
        }
    assert(gpuGfxPowerClockStatus == 0x1f7e8);
    for (uint32_t high : {0U, 0x80000000U, 0xfffffffcU}) {
        for (uint32_t low = 0; low < 4; low++) {
            const uint32_t value = high | low;
            assert(gpuGxPowered(value) == (value != UINT32_MAX && low == 0));
            assert(gpuGxCollapsed(value) == (value != UINT32_MAX && (low & 1U) != 0));
        }
    }
    FairladyGpuExecReport report;
    FairladyGpuBootMemory memory = {};
    Port normal;
    assert(!gpuExecSequence(normal, memory, &report));
    assert(report.phase == 30 && report.commands == 4 && report.cpReady && report.zap.authenticated);
    assert(report.fence == 0x47505538 && !report.result && !report.quarantined && !normal.captures);
    assert(normal.commands.size() == 4 && normal.registers[0x1f994] == (1U << 30));
    assert(normal.registers[0x817] == 0x1ff80 && normal.registers[0x819] == 0x1ff80);
    assert(normal.commands[1][9] == 0x1ff80 && normal.commands[3][3] == 0x1ff80);
    assert(normal.commands[1].size() == 11 && normal.commands[2][1] == gpuType7(0x66, 1));
    assert(normal.registers[0x818] == uint32_t(memory.aqe.address) && normal.registers[0x819] == memory.aqe.address >> 32);
    for (unsigned word : {0x816U, 0x817U, 0x818U, 0x819U}) {
        Port refusedBase; refusedBase.badReadWord = word;
        FairladyGpuBootMemory refusedMemory = {};
        assert(gpuExecSequence(refusedBase, refusedMemory, &report) == 106);
        assert(report.phase == 25 && !report.cpReady && refusedBase.commands.size() == 1);
    }
    for (unsigned phase = 20; phase <= 29; phase++) {
        Port failure; failure.failPhase = phase;
        FairladyGpuBootMemory attempt = {};
        const int expected = phase == 20 ? 100 : phase == 21 ? 101 : phase == 22 ? 103 :
            phase == 23 ? 104 : phase == 24 ? 105 : phase == 25 ? 106 :
            phase == 26 ? 107 : phase == 27 ? 108 : phase == 28 ? 109 : 110;
        assert(gpuExecSequence(failure, attempt, &report) == expected);
        assert(report.phase == phase && report.quarantined && report.gmuReset == 1);
        assert(failure.captures == 1 && failure.failCode == unsigned(expected));
        if (phase < 29) assert(!failure.target[0]);
        if (phase == 23) assert(failure.now >= 100000);
    }
    Port refused; refused.failAperture = true;
    FairladyGpuBootMemory notConfigured = {};
    assert(gpuExecSequence(refused, notConfigured, &report) == 102);
    assert(report.phase == 21 && !report.aperture.configured && refused.commands.empty() && refused.captures == 1);
    Port noFence; noFence.noFence = true;
    FairladyGpuBootMemory incomplete = {};
    assert(gpuExecSequence(noFence, incomplete, &report) == 110);
    assert(report.phase == 29 && !report.fence && noFence.now >= 200000);
    Port late; late.powerDelay = 17000;
    FairladyGpuBootMemory delayed = {};
    assert(!gpuExecSequence(late, delayed, &report) && late.now == 17000);
    for (uint32_t status : {1U, 2U, 3U, UINT32_MAX}) {
        Port off; off.powerStatus = status;
        FairladyGpuBootMemory rejected = {};
        assert(gpuExecSequence(off, rejected, &report) == 104 && report.phase == 23);
        assert(report.oob == (1U << 31) && report.gx == status && off.commands.size() == 1);
        assert(report.powerReason == (status == UINT32_MAX ? 4U : 3U));
        assert(off.now == (status == UINT32_MAX ? 0U : 100000U));
    }
    Port unhealthy; unhealthy.badHealth = true;
    FairladyGpuBootMemory unhealthyMemory = {};
    assert(gpuExecSequence(unhealthy, unhealthyMemory, &report) == 104 && report.powerReason == 1);
    const auto valid = normal.commands.back();
    for (unsigned index = 1; index < valid.size(); index++) {
        auto damaged = valid; damaged[index] ^= 1;
        assert(!gpuOwnedCommand(damaged.data(), damaged.size(), 131, memory));
    }
    const uint32_t unsafe[] = {0, gpuType7(0x3d, 3), 0x9959a000, 0, 0x47505538};
    assert(!gpuOwnedCommand(unsafe, 5, 131, memory));
    assert(!gpuOwnedCommand(valid.data(), valid.size(), 132, memory));
    memory.frozen = 0;
    assert(!gpuOwnedCommand(valid.data(), valid.size(), 131, memory));
    puts("PASS: GPU MMU/vote/OOB/register/SQE/CP/ZAP/unsecure/owned-write ordered contract; all10 phase failures, real PM4 parity and GPU-only sentinel");
}
