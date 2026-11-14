#include <cassert>
#include <cstdio>
#include <map>
#include <set>
#include <utility>
#include <vector>
#include "GmuBootSeq.h"
#include "hfi-database-fixture.h"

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
    bool ignoreReset = false, invalidTable = false, wrongId = false;
    bool duplicateAck = false, errorAfterAck = false, faultAfterAck = false;
    bool invalidContext = false;
    unsigned vrbRefuse = ~0U;
    std::vector<uint32_t> vrb = std::vector<uint32_t>(1024);
    std::vector<uint32_t> sqe = {0, 0, 0, 0, 0, 0, 0xadded, 8, 0, 2, 0x10003, 0, 0, 0x80020000, 1276, 16};
    int allocate(FairladyGmuMemRequest &, FairladyGmuServiceReport &) { return 94; }
    bool scaleGmu(unsigned) { return false; }
    uint32_t vrbRead(unsigned index) { return vrb.at(index); }
    void vrbWrite(unsigned index, uint32_t value) { if (index != vrbRefuse) vrb.at(index) = value; }
    bool prepareContext(FairladyGmuBootReport &state)
    {
        if (invalidContext) return false;
        return !gmuPrepareContext(reinterpret_cast<const uint8_t *>(sqe.data()), sqe.size() * 4,
            7, &state.context) && gmuPublishContext(*this, state.context);
    }
    const uint32_t *expectedCommand(unsigned request, unsigned *words)
    {
        static const uint32_t additional[][4] = {{0x30040b, 1, 1, 0}, {0x40040b, 16, 1, 0}, {0x50020e, 0, 0, 0}};
        assert(request < 5);
        *words = request == 0 ? 17 : request == 1 ? 160 : request == 4 ? 2 : 4;
        return request == 0 ? tables.perf : request == 1 ? tables.bandwidth : additional[request - 2];
    }
    unsigned ackWords = 0, asyncId = 0;
    unsigned rejectAt = 1;
    TableDatabase database;
    FairladyGmuHfiTables tables = {};
    uint32_t databaseRead(unsigned offset) { return database.databaseRead(offset); }
    bool prepareTables(FairladyGmuBootReport &) { return !invalidTable && gmuBuildHfiTables(*this, &tables); }
    uint32_t status = 0, payload = 0;
    uint32_t aoMaskBits = 0x7f, aoStuckClear = 0;
    unsigned starts = 0, doorbells = 0, resets = 0;
    unsigned captures = 0, resetAtCapture = ~0U;
    uint32_t faultFsr = 0, faultGlobal = 0, faultSyndrome = 0;
    uint64_t faultAddress = 0;
    Port()
    {
        registers[gmuBootReset] = 1;
        vrb[0] = 1024; vrb[2] = 0x60019000;
        hfi[1] = 210; hfi[2] = 6; hfi[3] = 12; hfi[4] = hfi[5] = 3;
        for (unsigned queue = 0; queue < 3; queue++) {
            const unsigned header = 6 + queue * 12;
            hfi[header] = 1; hfi[header + 1] = input().hfiAddress + 848 + queue * 4096;
            hfi[header + 2] = queue; hfi[header + 3] = 1024;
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
            assert(value == 1 && registers[gmuBootHfiStatus] == 1 && doorbells < 5);
            unsigned words = 0;
            const uint32_t *expected = expectedCommand(doorbells, &words);
            const unsigned aligned = (words + 3) & ~3U;
            const unsigned start = hfi[16];
            assert(hfi[17] == (start + aligned) % 1024);
            for (unsigned index = 0; index < aligned; index++)
                assert(hfi[212 + (start + index) % 1024] == (index < words ? expected[index] : 0xfafafafaU));
            doorbells++;
            if (!ackTimeout) respond();
        }
        if (word == gmuBootAoClear) registers[gmuBootAoStatus] &= ~value;
        if (word == gmuBootToHostClear) registers[gmuBootToHostInfo] &= ~value;
    }
    void respond()
    {
        const uint32_t sent = hfi[212 + hfi[16]];
        hfi[16] = hfi[17];
        const unsigned base = 212 + 1024, write = hfi[29];
        const uint32_t responseId = wrongId ? 10 : sent & 255U;
        const unsigned words = ackWords ? ackWords : status ? 4 : 3;
        const uint32_t message[] = {
            (errorMessage ? 0U : 1U << 16) | ((malformed ? 65U : words) << 8) | (errorMessage ? 100U : responseId),
            wrongAck ? sent ^ (1U << 20) : sent,
            doorbells == rejectAt ? payload : 0U, doorbells == rejectAt ? status : 0U};
        unsigned offset = write;
        if (debug) {
            for (unsigned index = 0; index < 4; index++)
                hfi[base + (offset + index) % 1024] = index ? 0U : (4U << 8) | 101U;
            offset = (offset + 4) % 1024;
        }
        for (unsigned index = 0; index < 4; index++)
            hfi[base + (offset + index) % 1024] = index < words ? message[index] : 0xfafafafaU;
        hfi[29] = (offset + 4) % 1024;
        if (duplicateAck || asyncId) {
            const unsigned next = hfi[29];
            for (unsigned index = 0; index < 4; index++)
                hfi[base + (next + index) % 1024] = duplicateAck ? message[index] :
                    index ? 0U : (4U << 8) | asyncId;
            hfi[29] = (next + 4) % 1024;
        }
        if (errorAfterAck) {
            hfi[212 + 2048] = (2U << 8) | 100U;
            hfi[213 + 2048] = 0x12345678;
            hfi[41] = 4;
        }
        registers[gmuBootToHostInfo] = 1;
    }
    uint32_t hfiRead(unsigned index) { assert(index < hfi.size()); return hfi.at(index); }
    void hfiWrite(unsigned index, uint32_t value)
    {
        assert(index < hfi.size() && (index == 17 || index == 28 || index == 40 || (index >= 212 && index < 1236)));
        hfi.at(index) = value;
        if (index == 28 && faultAfterAck) registers[gmuBootAoStatus] = 1;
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
    Port normal;
    assert(!gmuBootSequence(normal, qualified, &report));
    assert(report.phase == 11 && report.released && report.fwResult == 0x100 && report.hfiStatus == 1);
    assert(report.ack == 5 && report.replyData == 0 && !report.replyStatus && !report.reset);
    assert(normal.starts == 1 && normal.doorbells == 5 && !normal.resets && normal.hfi[28] == 20);
    assert(normal.hfi[16] == 192 && report.value == 0x1030e);
    assert(report.context.totalKiB == 19708 && report.context.gmemKiB == 18432 && report.context.aqeKiB == 16);
    assert(normal.vrb[4] == 6500 && normal.vrb[10] == 19708 && normal.vrb[11] == 16 && normal.vrb[12] == 18432);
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
    assert(!gmuBootSequence(debug, qualified, &report) && report.debugMessages == 5 && report.ack == 5);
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
    Port missingTable; missingTable.invalidTable = true;
    assert(gmuBootSequence(missingTable, qualified, &report) == 86 && missingTable.writes.empty() && !missingTable.starts);
    Port noEntry; noEntry.payload = 0xffffffffU; noEntry.status = 8;
    assert(gmuBootSequence(noEntry, qualified, &report) == 83 && report.phase == 6 && report.ack == 1);
    assert(report.replyData == 0xffffffffU && report.replyStatus == 8 && noEntry.resets == 1 && noEntry.doorbells == 1);
    Port bandwidthFailure; bandwidthFailure.payload = 0xffffffffU; bandwidthFailure.status = 8; bandwidthFailure.rejectAt = 2;
    assert(gmuBootSequence(bandwidthFailure, qualified, &report) == 83 && report.phase == 7 && report.ack == 2);
    assert(report.replyData == 0xffffffffU && report.replyStatus == 8 && bandwidthFailure.resets == 1);
    Port genericFailure; genericFailure.payload = 1;
    assert(gmuBootSequence(genericFailure, qualified, &report) == 83 && !report.replyStatus && report.replyData == 1);
    Port badId; badId.wrongId = true;
    assert(gmuBootSequence(badId, qualified, &report) == 82 && !report.ack && badId.resets == 1);
    Port crossing;
    assert(crossing.prepareTables(report));
    crossing.hfi[16] = crossing.hfi[17] = crossing.hfi[28] = crossing.hfi[29] = 1020;
    crossing.registers[gmuBootReset] = 0; crossing.registers[gmuBootHfiStatus] = 1;
    report = {};
    assert(!gmuBootSend(crossing, qualified, crossing.tables.perf, 17, report) && report.ack == 1);
    assert(crossing.hfi[16] == 16 && crossing.hfi[17] == 16 && !crossing.hfi[28] && !crossing.hfi[29]);
    Port noSpace;
    assert(noSpace.prepareTables(report));
    noSpace.hfi[16] = 4;
    assert(gmuBootSend(noSpace, qualified, noSpace.tables.bandwidth, 160, report) == 79 && !noSpace.doorbells);
    assert(gmuBootSend(noSpace, qualified, noSpace.tables.perf, 16, report) == 79 && !noSpace.doorbells);
    Port shortAck; shortAck.ackWords = 2;
    assert(gmuBootSequence(shortAck, qualified, &report) == 81 && !report.ack && shortAck.resets == 1);
    Port oldSuccess; oldSuccess.ackWords = 4;
    assert(!gmuBootSequence(oldSuccess, qualified, &report) && report.ack == 5 && report.value == 0x1040e);
    Port negativeShort; negativeShort.payload = 0xffffffffU;
    assert(gmuBootSequence(negativeShort, qualified, &report) == 83 && report.ack == 1 && !report.replyStatus);
    for (unsigned id : {20U, 110U, 200U, 99U}) {
        Port unserviced; unserviced.asyncId = id;
        assert(gmuBootSequence(unserviced, qualified, &report) == 87 && report.ack == 1 && unserviced.resets == 1);
        assert((report.value & 255U) == id && unserviced.doorbells == 1 && unserviced.now < 1000000);
    }
    Port duplicate; duplicate.duplicateAck = true;
    assert(gmuBootSequence(duplicate, qualified, &report) == 82 && report.ack == 1 && duplicate.resets == 1);
    Port lateError; lateError.errorAfterAck = true;
    assert(gmuBootSequence(lateError, qualified, &report) == 84 && report.ack == 1);
    assert(report.replyStatus == 0x12345678 && lateError.resets == 1);
    Port lateFault; lateFault.faultAfterAck = true;
    assert(gmuBootSequence(lateFault, qualified, &report) == 77 && report.ack == 1 && report.aoStatus == 1);
    for (unsigned offset = 0; offset < 1024; offset += 4) {
        Port ring;
        assert(ring.prepareTables(report));
        ring.hfi[16] = ring.hfi[17] = ring.hfi[28] = ring.hfi[29] = offset;
        ring.registers[gmuBootReset] = 0; ring.registers[gmuBootHfiStatus] = 1;
        report = {};
        assert(ring.prepareContext(report));
        for (unsigned request = 0; request < 5; request++) {
            unsigned words = 0;
            const uint32_t *command = ring.expectedCommand(request, &words);
            assert(!gmuBootSend(ring, qualified, command, words, report));
        }
        assert(report.ack == 5 && ring.hfi[16] == (offset + 192) % 1024);
        assert(ring.hfi[28] == (offset + 20) % 1024);
    }
    for (unsigned command = 3; command <= 5; command++) {
        Port negativeControl;
        negativeControl.rejectAt = command; negativeControl.payload = 0xffffffffU;
        assert(gmuBootSequence(negativeControl, qualified, &report) == 83);
        assert(report.phase == command + 5 && report.ack == command && negativeControl.doorbells == command);
        assert(negativeControl.resets == 1 && report.reset == 1);
    }
    Port missingContext; missingContext.invalidContext = true;
    assert(gmuBootSequence(missingContext, qualified, &report) == 88 && missingContext.writes.empty());
    for (unsigned word : {4U, 10U, 11U, 12U}) {
        Port ignoredContext; ignoredContext.vrbRefuse = word;
        assert(gmuBootSequence(ignoredContext, qualified, &report) == 88 && ignoredContext.writes.empty());
    }
    Port positiveFeature; positiveFeature.rejectAt = 3; positiveFeature.payload = 1; positiveFeature.ackWords = 4;
    assert(gmuBootSequence(positiveFeature, qualified, &report) == 83 && report.phase == 8);
    puts("PASS: VRB pre-release gate and ordered PERF/BW/HWSCHED/KPROF/CORE ACKs; all256 ring positions; per-phase negative ACK, unserviced F2H and post-ACK fatal/fault isolation");
    return 0;
}
