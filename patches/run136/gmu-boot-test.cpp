#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <utility>
#include <vector>
#include "GmuBootSeq.h"

static FairladyGmuBootInput input()
{
    return {0x60014000, 0x60004000, 0x60018000, 0x20070001, true, true, true};
}

struct Port {
    std::map<unsigned, uint32_t> registers;
    std::vector<uint32_t> hfi = std::vector<uint32_t>(4096);
    std::vector<std::pair<unsigned, uint32_t>> writes;
    uint64_t now = 0, releaseTime = 0, hfiTime = 0;
    unsigned fwDelay = 3, hfiDelay = 2, badRead = ~0U, refuse = ~0U;
    bool safe = true, fwTimeout = false, hfiTimeout = false, ackTimeout = false;
    bool nmi = false, wrongAck = false, malformed = false, errorMessage = false, debug = false;
    bool ignoreReset = false;
    uint32_t status = 0, payload = 0;
    uint32_t aoMaskBits = 0x7f, aoStuckClear = 0;
    unsigned starts = 0, doorbells = 0, resets = 0;
    unsigned captures = 0, resetAtCapture = ~0U;
    uint32_t faultFsr = 0, faultGlobal = 0, faultSyndrome = 0;
    uint64_t faultAddress = 0;
    Port()
    {
        registers[gmuBootReset] = 1;
        hfi[1] = 210; hfi[2] = 6; hfi[3] = 12; hfi[4] = hfi[5] = 3;
        for (unsigned queue = 0; queue < 3; queue++) {
            const unsigned header = 6 + queue * 12;
            hfi[header] = 1; hfi[header + 1] = input().hfiAddress + 848 + queue * 4096;
            hfi[header + 2] = queue | ((queue == 2 ? 40U : 10U) << 8); hfi[header + 3] = 1024;
        }
    }
    uint32_t read(unsigned word)
    {
        if (word == badRead) return 0xffffffffU;
        if (!registers[gmuBootReset]) {
            if (nmi) registers[gmuBootFwResult] = 0x200;
            else if (starts && !fwTimeout && now - releaseTime >= fwDelay * 1000) registers[gmuBootFwResult] = 0x100;
            if (registers[gmuBootHfiInit] && !hfiTimeout && now - hfiTime >= hfiDelay * 1000)
                registers[gmuBootHfiStatus] = 1;
        }
        return registers[word];
    }
    void write(unsigned word, uint32_t value)
    {
        static const std::set<unsigned> allowed = {gmuBootReset, gmuBootHfiInit, gmuBootDoorbell,
            gmuBootToHostMask, gmuBootAoMask, gmuBootToHostClear, gmuBootAoClear,
            0x1f7e9, 0x1f7ed, 0x1f7ec, gmuBootFwResult, 0x1f801, 0x1f985, 0x1f984,
            0x23b11, 0x1f82d, 0x3c03, 0x3c04, 0x3c05, 0x3c06, 0x3c00, 0x1f50b,
            0x3c45, 0x1f9cb, 0x1f9c9, 0x1f9ca, 0x1f9c8, 0x1f40f, 0x1f400, 0x1f401};
        assert(allowed.count(word));
        writes.emplace_back(word, value);
        if (word == refuse || (word == gmuBootReset && ignoreReset)) return;
        registers[word] = word == gmuBootAoMask ? value & aoMaskBits & ~aoStuckClear : value;
        if (word == gmuBootReset && !value) {
            assert(registers[0x1f9ca] == 0x08020100 && registers[0x1f9cb] == input().vrbAddress);
            assert(registers[0x1f985] == input().hfiAddress && registers[0x1f984] == 1);
            assert(registers[0x1f9c8] == (input().logAddress | 15U) && !registers[0x1f9c9]);
            assert(registers[0x3c45] == 8 && registers[0x3c00] == 0x20023000);
            assert(registers[0x1f400] == 1 && registers[0x1f401] == 1 && registers[0x1f40f] == 1);
            assert(registers[0x23b11] == 0x80c808c0 && registers[0x1f82d] == 0x4052);
            assert(registers[gmuBootToHostMask] == 0xffffffffU && (registers[gmuBootAoMask] & 0x7fU) == 0x7fU);
            starts++; releaseTime = now;
        }
        if (word == gmuBootReset && value) {
            resets++;
            registers[0x1d3f7] = 0;
            faultFsr = 0;
            faultAddress = 0;
        }
        if (word == gmuBootHfiInit && value) {
            assert(registers[gmuBootFwResult] == 0x100); hfiTime = now;
        }
        if (word == gmuBootDoorbell) {
            assert(value == 1 && registers[gmuBootHfiStatus] == 1 && hfi[17] == 4);
            assert(hfi[212] == 0x10030c && hfi[213] == 109 && !hfi[214] && hfi[215] == 0xfafafafa);
            doorbells++;
            if (!ackTimeout) respond();
        }
        if (word == gmuBootAoClear) registers[gmuBootAoStatus] &= ~value;
        if (word == gmuBootToHostClear) registers[gmuBootToHostInfo] &= ~value;
    }
    void respond()
    {
        hfi[16] = 4;
        const unsigned base = 212 + 1024;
        hfi[base] = (1U << 16) | ((malformed ? 65U : 4U) << 8) | (errorMessage ? 100U : 12U);
        if (errorMessage) hfi[base] &= ~(15U << 16);
        hfi[base + 1] = wrongAck ? 0x20030c : 0x10030c;
        hfi[base + 2] = payload; hfi[base + 3] = status; hfi[29] = 4;
        if (debug) {
            hfi[base] = (4U << 8) | 101U;
            hfi[base + 4] = (1U << 16) | (4U << 8) | 12U;
            hfi[base + 5] = 0x10030c; hfi[base + 6] = payload; hfi[base + 7] = status;
            hfi[29] = 8;
        }
        registers[gmuBootToHostInfo] = 1;
    }
    uint32_t hfiRead(unsigned index) { assert(index < hfi.size()); return hfi.at(index); }
    void hfiWrite(unsigned index, uint32_t value)
    {
        assert(index < hfi.size() && (index == 17 || index == 28 || index == 40 || (index >= 212 && index < 216)));
        hfi.at(index) = value;
    }
    void fence() {}
    template <class State>
    void capture(State &state)
    {
        captures++;
        resetAtCapture = registers[gmuBootReset];
        state.bootMark = registers[0x1d3f7];
        state.aoStatus = registers[gmuBootAoStatus];
        state.smmuFsr = faultFsr;
        state.globalFsr = faultGlobal;
        state.smmuFar = faultAddress;
        state.smmuSyndrome = faultSyndrome;
        state.captured = 1;
    }
    uint64_t ticks() { return now; }
    uint64_t frequency() { return 1000000; }
    void delay() { now += 1000; }
    bool pollingSafe() { return safe; }
};

int main()
{
    const auto qualified = input();
    FairladyGmuBootReport report;
    Port normal; normal.payload = 19200000;
    assert(!gmuBootSequence(normal, qualified, &report));
    assert(report.phase == 7 && report.released && report.fwResult == 0x100 && report.hfiStatus == 1);
    assert(report.ack == 1 && report.replyData == 19200000 && !report.replyStatus && !report.reset);
    assert(normal.starts == 1 && normal.doorbells == 1 && !normal.resets && normal.hfi[28] == 4);
    assert(!normal.captures && !report.captured);
    assert(normal.registers[gmuBootAoMask] == 0x7f);
    assert(normal.writes[1] == std::make_pair(unsigned(gmuBootAoMask), 0xffffffffU));
    for (unsigned bit = 0; bit < 7; bit++) {
        Port unmasked;
        unmasked.aoStuckClear = 1U << bit;
        assert(gmuBootSequence(unmasked, qualified, &report) == 74);
        assert(report.phase == 2 && report.reset == 1 && !report.released && !unmasked.starts);
        assert(report.address == 0x3d8ec18 && report.value == (0x7fU & ~(1U << bit)));
        assert(unmasked.writes.size() == 2 && !unmasked.doorbells);
        assert(!unmasked.captures);
    }
    Port unreadableMask;
    unreadableMask.badRead = gmuBootAoMask;
    assert(gmuBootSequence(unreadableMask, qualified, &report) == 74);
    assert(report.phase == 2 && report.value == 0xffffffffU && !unreadableMask.starts);
    Port ignoredMask;
    ignoredMask.refuse = gmuBootAoMask;
    assert(gmuBootSequence(ignoredMask, qualified, &report) == 74 && !ignoredMask.starts);
    Port reserved;
    reserved.aoMaskBits = 0x8000007f;
    assert(!gmuBootSequence(reserved, qualified, &report) && report.ack);
    assert(reserved.registers[gmuBootAoMask] == 0x8000007f);
    for (unsigned mode = 0; mode < 6; mode++) {
        Port rejected;
        auto bad = qualified;
        if (mode == 0) bad.clockReady = false;
        if (mode == 1) bad.memoryReady = false;
        if (mode == 2) bad.uncached = false;
        if (mode == 3) bad.vrbAddress = bad.hfiAddress;
        if (mode == 4) bad.hfiVersion = 0;
        if (mode == 5) rejected.registers[gmuBootReset] = 0;
        assert(gmuBootSequence(rejected, bad, &report) == 71 && rejected.writes.empty());
    }
    Port gic; gic.safe = false;
    assert(gmuBootSequence(gic, qualified, &report) == 72 && gic.writes.empty());
    Port geometry; geometry.hfi[9] = 1025;
    assert(gmuBootSequence(geometry, qualified, &report) == 78 && geometry.writes.empty());
    Port stale; stale.registers[gmuBootHfiStatus] = 1;
    assert(gmuBootSequence(stale, qualified, &report) == 71 && stale.writes.empty());
    Port unavailable; unavailable.badRead = gmuBootReset;
    assert(gmuBootSequence(unavailable, qualified, &report) == 73 && unavailable.writes.empty());
    Port setup; setup.badRead = 0x3c03;
    assert(gmuBootSequence(setup, qualified, &report) == 74 && !setup.starts);
    Port oldResult; oldResult.registers[gmuBootFwResult] = 0x100; oldResult.fwTimeout = true;
    assert(gmuBootSequence(oldResult, qualified, &report) == 75 && oldResult.resets == 1 && report.reset == 1);
    assert(oldResult.now >= 100000 && !oldResult.doorbells);
    Port captured;
    captured.fwTimeout = true;
    captured.registers[0x1d3f7] = 0x0114;
    captured.faultFsr = 8;
    captured.faultGlobal = 2;
    captured.faultSyndrome = 0x10;
    captured.faultAddress = 0x123456789ULL;
    assert(gmuBootSequence(captured, qualified, &report) == 75);
    assert(report.captured && report.bootMark == 0x0114 && report.smmuFsr == 8 && report.globalFsr == 2);
    assert(report.smmuFar == 0x123456789ULL && report.smmuSyndrome == 0x10);
    assert(captured.captures == 1 && captured.resetAtCapture == 0 && report.reset == 1);
    assert(!captured.registers[0x1d3f7] && !captured.faultFsr && !captured.faultAddress);
    Port deadHfi; deadHfi.hfiTimeout = true;
    assert(gmuBootSequence(deadHfi, qualified, &report) == 76 && deadHfi.resets == 1 && !deadHfi.doorbells);
    Port fault; fault.nmi = true;
    assert(gmuBootSequence(fault, qualified, &report) == 77 && report.fwResult == 0x200 && report.reset == 1);
    Port absent; absent.ackTimeout = true;
    assert(gmuBootSequence(absent, qualified, &report) == 80 && absent.resets == 1 && absent.now >= 1000000);
    Port malformed; malformed.malformed = true;
    assert(gmuBootSequence(malformed, qualified, &report) == 81 && malformed.resets == 1);
    Port wrong; wrong.wrongAck = true;
    assert(gmuBootSequence(wrong, qualified, &report) == 82 && !report.ack && wrong.resets == 1);
    Port negative; negative.status = 5;
    assert(gmuBootSequence(negative, qualified, &report) == 83 && report.ack && report.replyStatus == 5 && negative.resets == 1);
    Port message; message.errorMessage = true;
    assert(gmuBootSequence(message, qualified, &report) == 84 && !report.ack && message.resets == 1);
    Port debug; debug.debug = true;
    assert(!gmuBootSequence(debug, qualified, &report) && report.debugMessages == 1 && report.ack);
    Port reset; reset.ignoreReset = true;
    assert(gmuBootSequence(reset, qualified, &report) == 85 && !reset.doorbells);
    Port wrapped;
    wrapped.hfi[28] = 1020; wrapped.hfi[29] = 4;
    wrapped.hfi[1236 + 1020] = (1U << 16) | (4U << 8) | 12U;
    wrapped.hfi[1236 + 1021] = 0x10030c;
    uint32_t packet[64]; unsigned count = 0;
    assert(gmuBootReadMessage(wrapped, 1, packet, &count) == 1 && count == 4 && wrapped.hfi[28] == 0);
    wrapped.hfi[28] = 3;
    assert(gmuBootReadMessage(wrapped, 1, packet, &count) == -81);
    puts("PASS: AO7f implemented-bit readback/all-seven-missing-bit refusals, Gen8 coldboot, real GET_VALUE ACK and reset isolation");
}
