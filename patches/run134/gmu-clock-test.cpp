#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <utility>
#include <vector>
#include "GmuClockSeq.h"

struct Port {
    std::map<unsigned, uint32_t> registers, global;
    std::vector<std::pair<unsigned, uint32_t>> writes, globalWrites;
    unsigned resetValue = 1, starts = 0, delays = 0;
    unsigned stuckUpdate = 0, rootOff = 0, refuseOffset = ~0U;
    bool noLock = false, noCalibration = false, noGlobalLock = false, dropGlobal = false;
    unsigned globalLockReads = 0, globalPolls = 0;
    uint32_t lWritable = 0x00ffffff, configReadXor = 0;
    unsigned unreadableOffset = ~0U;
    Port()
    {
        global = {{0, 0x80000005}, {4, 1}, {0x10, 0x4444001f}, {0x14, 0x4000},
                  {0x18, 0x407}, {0x52000, 0x12345678}, {0x52020, 0xa5a50002}};
        registers = {{0, 0x100}, {4, 0}, {0x10, 0}, {0x14, 0}, {0x18, 0},
                     {0x9318, 0}, {0x931c, 0x100000}, {0x93f0, 0}, {0x93f4, 0x100000},
                     {0x90d4, 1}, {0x90e8, 1}};
    }
    uint32_t read(unsigned offset)
    {
        assert(offset < 0x9800 && !(offset & 3));
        if (offset == unreadableOffset) return 0xffffffffU;
        if (offset == 0x20) return registers[offset] ^ configReadXor;
        return registers[offset];
    }
    void write(unsigned offset, uint32_t value)
    {
        static const std::set<unsigned> allowed = {0, 4, 0x10, 0x14, 0x18, 0x1c, 0x20, 0x24, 0x28,
                                                  0x2c, 0x30, 0x9318, 0x931c, 0x93f0, 0x93f4};
        assert(allowed.count(offset));
        writes.emplace_back(offset, value);
        if (offset == refuseOffset) return;
        registers[offset] = value;
        if (offset == 0x10) registers[offset] &= lWritable;
        if (offset == 4) {
            if (value == 1) {
                assert((registers[0] & 4) && (global[0x52000] & (1U << 16)));
                starts++;
                if (!noLock) registers[0] |= 0x80000000U;
                if (!noCalibration) registers[0] &= ~0x100U;
            } else registers[0] &= ~0x80000000U;
        }
        if ((offset == 0x9318 || offset == 0x93f0) && (value & 2U)) {
            if (offset == 0x93f0 && dropGlobal) global[0] &= ~0x80000000U;
            if (offset == rootOff) registers[offset] |= 0x80000000U;
            else registers[offset] &= ~0x80000000U;
            if ((value & 1U) && offset != stuckUpdate) {
                assert(registers[0] & 0x80000000U);
                registers[offset] &= ~1U;
            }
        }
    }
    uint32_t globalRead(unsigned offset)
    {
        assert(offset == 0 || offset == 4 || offset == 0x10 || offset == 0x14 ||
               offset == 0x18 || offset == 0x52000 || offset == 0x52020);
        if (offset == 0 && (global[0x18] & (1U << 25)) && (global[0x52020] & 1U) &&
            !noGlobalLock && ++globalPolls > globalLockReads) global[0] |= 0x80000000U;
        return global[offset];
    }
    void globalWrite(unsigned offset, uint32_t value)
    {
        assert((offset == 0x52000 && value == (global[offset] | (1U << 16))) ||
               (offset == 0x52020 && value == (global[offset] | 1U) && (global[0x18] & (1U << 25))));
        globalWrites.emplace_back(offset, value);
        if (offset != refuseOffset) global[offset] = value;
    }
    uint32_t reset() { return resetValue; }
    void delay(unsigned value) { assert(value == 1 || value == 10 || value == 100); delays += value; }
};

static FairladyGmuRailsReport rails()
{
    FairladyGmuRailsReport report = {};
    report.phase = 5;
    report.reset = 1;
    report.acknowledgements = 3;
    report.cx.level = report.mx.level = 0x180;
    return report;
}

int main()
{
    const auto qualified = rails();
    FairladyGmuClockReport result;
    Port cold;
    const auto sharedBefore = cold.global;
    assert(!gmuClockSequence(cold, qualified, &result));
    assert(result.phase == 8 && result.lock == 1 && result.calibrated == 1 && !result.reused);
    assert(result.gmuConfig == 0x100201 && result.hubConfig == 0x100603 && result.reset == 1);
    assert(cold.starts == 2 && cold.registers[0x10] == 0x00440031 && cold.registers[0x18] == 0x40f);
    assert(cold.registers[0x20] == 0x25c400e7 && cold.registers[0x24] == 0x0a8062e0 &&
           cold.registers[0x28] == 0xf51dea20 && cold.registers[0x1c] == 2);
    assert(!cold.registers[0x2c] && !cold.registers[0x30]);
    assert(!(cold.registers[0x9318] & 3U) && !(cold.registers[0x93f0] & 3U));
    for (const auto &entry : sharedBefore)
        assert(cold.global[entry.first] == (entry.first == 0x52000 ? entry.second | (1U << 16) : entry.second));
    assert(gmuClockPllHz(0x31, 0x7aaa) >= 949999000 && gmuClockPllHz(0x31, 0x7aab) <= 950001000);
    Port live = cold;
    live.writes.clear(); live.globalWrites.clear();
    assert(!gmuClockSequence(live, qualified, &result) && result.reused && !result.calibrated);
    for (auto write : live.writes) assert(write.first >= 0x9318);
    Port initialized;
    initialized.registers[0x10] = 0x4444003c;
    initialized.registers[0x18] = 0x80;
    initialized.registers[0] = 4;
    initialized.registers[0x9318] = initialized.registers[0x93f0] = 0x22;
    initialized.registers[0x931c] |= 0x400000;
    initialized.registers[0x93f4] |= 0x400000;
    assert(!gmuClockSequence(initialized, qualified, &result) && !result.calibrated && initialized.starts == 1);
    assert(initialized.registers[0x931c] == 0x500201 && initialized.registers[0x93f4] == 0x500603);
    assert(initialized.registers[0x9318] == 0x22 && initialized.registers[0x93f0] == 0x22);
    assert(initialized.registers[0x18] == 0x487);
    for (uint32_t value : {0x00440031U, 0x44440031U, 0xff440031U}) {
        Port legacy;
        legacy.lWritable = 0xffffffffU;
        legacy.registers[0x10] = value;
        assert(!gmuClockSequence(legacy, qualified, &result) && result.calibrated && legacy.starts == 2);
        assert(legacy.registers[0x10] == value);
    }
    Port alreadyCalibrated;
    alreadyCalibrated.registers[0] = 0;
    alreadyCalibrated.registers[0x10] = 0x31;
    assert(!gmuClockSequence(alreadyCalibrated, qualified, &result));
    assert(!result.calibrated && alreadyCalibrated.starts == 1);
    for (uint32_t value : {0x31U, 0x00690031U}) {
        Port invalidCal;
        invalidCal.registers[0x10] = value;
        assert(gmuClockSequence(invalidCal, qualified, &result) == 57 && !invalidCal.starts);
    }
    Port badInteger;
    badInteger.lWritable = 0x00fffffe;
    assert(gmuClockSequence(badInteger, qualified, &result) == 57);
    assert(result.offset == 0x3d90010 && result.sample == 0x00440030 && !badInteger.starts);
    Port unreadable;
    unreadable.unreadableOffset = 0x20;
    assert(gmuClockSequence(unreadable, qualified, &result) == 57);
    assert(result.offset == 0x3d90020 && result.sample == 0xffffffffU && !unreadable.starts);
    Port opaque;
    opaque.configReadXor = 0x80000000U;
    assert(!gmuClockSequence(opaque, qualified, &result) && result.lock && result.calibrated);
    Port voted;
    voted.global[4] = 0;
    voted.global[0x18] |= 1U << 25;
    const auto voteBefore = voted.global;
    assert(!gmuClockSequence(voted, qualified, &result) && result.voteMode == 1);
    assert(voted.global[4] == 0 && result.globalVote == (voteBefore.at(0x52020) | 1U));
    assert(voted.globalWrites.front().first == 0x52020 && voted.globalWrites.front().second == (voteBefore.at(0x52020) | 1U));
    for (const auto &entry : voteBefore) {
        uint32_t expected = entry.second;
        if (entry.first == 0x52020) expected |= 1U;
        if (entry.first == 0x52000) expected |= 1U << 16;
        assert(voted.global[entry.first] == expected);
    }
    Port delayed;
    delayed.global[0] = 0;
    delayed.global[4] = 0;
    delayed.global[0x18] |= 1U << 25;
    delayed.globalLockReads = 10;
    assert(!gmuClockSequence(delayed, qualified, &result) && delayed.globalPolls > 10);
    Port failedVote;
    failedVote.global[4] = 0;
    failedVote.global[0x18] |= 1U << 25;
    failedVote.refuseOffset = 0x52020;
    assert(gmuClockSequence(failedVote, qualified, &result) == 63);
    assert(failedVote.writes.empty() && failedVote.globalWrites.size() == 1);
    Port failedLock;
    failedLock.global[0] = failedLock.global[4] = 0;
    failedLock.global[0x18] |= 1U << 25;
    failedLock.noGlobalLock = true;
    assert(gmuClockSequence(failedLock, qualified, &result) == 63);
    assert(failedLock.writes.empty() && failedLock.globalWrites.size() == 1 && (failedLock.global[0x52020] & 1U));
    Port downstream;
    downstream.global[4] = 0;
    downstream.global[0x18] |= 1U << 25;
    downstream.stuckUpdate = 0x93f0;
    assert(gmuClockSequence(downstream, qualified, &result) == 61);
    assert(downstream.global[0x52020] & 1U);
    Port disappeared;
    disappeared.dropGlobal = true;
    assert(gmuClockSequence(disappeared, qualified, &result) == 64);
    for (unsigned variant = 0; variant < 5; variant++) {
        Port model;
        auto invalid = qualified;
        if (variant == 0) model.resetValue = 0;
        if (variant == 1) invalid.phase = 4;
        if (variant == 2) invalid.result = 37;
        if (variant == 3) invalid.mx.level = 0x38;
        if (variant == 4) invalid.acknowledgements = 1;
        assert(gmuClockSequence(model, invalid, &result) == 51);
        assert(model.writes.empty() && model.globalWrites.empty());
    }
    for (auto mismatch : std::vector<std::pair<unsigned, uint32_t>>{
            {0, 5}, {4, 0}, {0x10, 0x20}, {0x14, 0x8000}, {0x18, 7}, {0x18, 0x405}}) {
        Port model;
        model.global[mismatch.first] = mismatch.second;
        assert(gmuClockSequence(model, qualified, &result) == 53);
        assert(model.writes.empty() && model.globalWrites.empty());
    }
    for (auto mismatch : std::vector<std::pair<unsigned, uint32_t>>{
            {0, 1U << 20}, {0x18, 1U << 25}, {4, 1}, {0x9318, 1}, {0x93f0, 1}}) {
        Port model;
        model.registers[mismatch.first] = mismatch.second;
        assert(gmuClockSequence(model, qualified, &result) == 54);
        assert(model.writes.empty() && model.globalWrites.empty());
    }
    Port wrongLive = cold;
    wrongLive.writes.clear(); wrongLive.globalWrites.clear();
    wrongLive.registers[0x14] = 0;
    assert(gmuClockSequence(wrongLive, qualified, &result) == 54);
    assert(wrongLive.writes.empty() && wrongLive.globalWrites.empty());
    Port consumer;
    consumer.registers[0x931c] = 0x100201;
    assert(gmuClockSequence(consumer, qualified, &result) == 55 && consumer.writes.empty());
    Port unknown;
    unknown.registers[0x93f4] = 0xffffffffU;
    assert(gmuClockSequence(unknown, qualified, &result) == 52 && unknown.writes.empty());
    for (auto failure : std::vector<std::pair<unsigned, int>>{{0x52000, 56}, {0x14, 57}}) {
        Port model;
        model.refuseOffset = failure.first;
        assert(gmuClockSequence(model, qualified, &result) == failure.second);
        assert(model.resetValue == 1 && model.registers[0x931c] == 0x100000);
    }
    Port calibration;
    calibration.noCalibration = true;
    assert(gmuClockSequence(calibration, qualified, &result) == 58 && calibration.starts == 1);
    Port unlocked;
    unlocked.registers[0] = 0; unlocked.noLock = true;
    assert(gmuClockSequence(unlocked, qualified, &result) == 59 && unlocked.delays >= 1000);
    for (unsigned command : {0x9318U, 0x93f0U}) {
        Port model;
        model.stuckUpdate = command;
        assert(gmuClockSequence(model, qualified, &result) == (command == 0x9318 ? 60 : 61));
        assert(model.registers[command] & 2U);
        assert(model.resetValue == 1 && (model.registers[0] & 0x80000000U));
        Port stopped;
        stopped.rootOff = command;
        assert(gmuClockSequence(stopped, qualified, &result) == (command == 0x9318 ? 60 : 61));
    }
    Port branch;
    branch.registers[0x90d4] = 0x80000001;
    assert(gmuClockSequence(branch, qualified, &result) == 62);
    puts("PASS: Gen8 clocks475/150, manual/vote GPLL0, delayed/missing lock, shared votes/config preservation, RCG, reset/refusals");
}
