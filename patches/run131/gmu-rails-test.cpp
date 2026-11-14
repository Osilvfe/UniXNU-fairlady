#include <cassert>
#include <cstdio>
#include <map>
#include <vector>
#include <utility>
#include "GmuRailsSeq.h"

struct Port {
    std::map<unsigned, uint32_t> database, registers;
    std::vector<std::pair<unsigned, uint32_t>> writes;
    unsigned major, wait, message, stride, waited = 0, triggers = 0;
    unsigned ignored = ~0U, completionMask = 3;
    bool completionEvent = true, gicMasked = true, allowMaskedTrigger = false, stuckCompletion = false;
    unsigned busyPolls = 0;
    uint32_t resetValue = 1;
    explicit Port(unsigned version = 4) : major(version), wait(version == 2 ? 0x10 : 0x20),
        message(version == 2 ? 0x30 : 0x34), stride(version == 2 ? 20 : 24)
    {
        database[4] = 0x0c0330db;
        database[8] = 3;
        database[12] = (2U << 16) | 256;
        for (unsigned rail = 0; rail < 2; rail++) {
            const unsigned at = 144 + rail * 24;
            database[at] = rail ? 0x6c2e786d : 0x6c2e7863;
            database[at + 4] = 0x6c76;
            database[at + 16] = 0x30000 + rail * 4;
            database[at + 20] = (rail * 32 << 16) | 32;
            const unsigned levels[] = {0, 16, 48, 56, 64, 128, 192, 256, 320, 384, 416, 448, 512, 0, 0, 0};
            for (unsigned index = 0; index < 16; index += 2)
                database[144 + 256 + rail * 32 + index * 2] = levels[index] | (levels[index + 1] << 16);
        }
        registers[0] = major << 16;
        registers[0xc] = (3U << 12) | (16U << 27);
        registers[0xd00] = 0xa7;
        for (unsigned tcs = 0; tcs < 3; tcs++) registers[0xd00 + tcs * 0x2a0 + wait + 8] = 1;
    }
    uint32_t databaseRead(unsigned offset) { assert(!(offset & 3U) && offset < 0x20000); return database[offset]; }
    uint32_t read32(unsigned offset)
    {
        assert(!(offset & 3U) && offset < 0x10000);
        if (offset == 0xd04) return registers[offset] & registers[0xd00];
        if (triggers && busyPolls && offset == 0xd00 + wait + 8) { busyPolls--; return 0; }
        return registers[offset];
    }
    uint32_t reset() { return resetValue; }
    bool pollingSafe() { return gicMasked; }
    void delay(unsigned microseconds) { waited += microseconds; }
    void write32(unsigned offset, uint32_t value)
    {
        assert(offset >= 0xd00 && offset < 0xd00 + 3 * 0x2a0);
        writes.emplace_back(offset, value);
        if (offset == ignored) return;
        if (offset == 0xd08) { if (!triggers || !stuckCompletion) registers[0xd04] &= ~value; return; }
        registers[offset] = value;
        for (unsigned tcs = 0; tcs < 3; tcs++) {
            const unsigned base = 0xd00 + tcs * 0x2a0;
            if (offset != base + wait + 4 || value != 0x1010000) continue;
            if (!allowMaskedTrigger) assert(registers[0xd00] & (1U << tcs));
            assert(registers[base + wait] == 3 && registers[base + wait + 12] == 3);
            for (unsigned command = 0; command < 2; command++) {
                const unsigned at = base + message + command * stride;
                assert(registers[at] == 0x10108 && registers[at + 4] == 0x30000 + command * 4);
                assert(registers[at + 8] == 9);
                registers[at + 12] = (completionMask & (1U << command)) ? 0x10100 : 0;
            }
            triggers++;
            if (completionEvent) registers[0xd04] |= 1U << tcs;
        }
    }
};

int main()
{
    FairladyGmuRailsReport report;
    for (unsigned version : {2, 3, 4}) {
        Port model(version);
        assert(!gmuRailsSequence(model, &report));
        assert(report.phase == 5 && report.reset == 1 && report.acknowledgements == 3 && report.tcs == 0);
        assert(report.cx.level == 384 && report.mx.level == 384 && report.cx.index == 9 && report.mx.index == 9);
        assert(report.cx.count == 13 && report.mx.count == 13 && model.triggers == 1);
        assert(model.registers[0xd00] == 0xa7 && !model.registers[0xd04]);
        assert(!model.registers[0xd00 + model.wait] && !model.registers[0xd00 + model.wait + 4]);
        assert(!model.registers[0xd00 + model.wait + 12]);
    }
    Port absent; absent.database[144] = 0;
    assert(gmuRailsSequence(absent, &report) == 32 && absent.writes.empty());
    Port wrongKind; wrongKind.database[8] = 4;
    assert(gmuRailsSequence(wrongKind, &report) == 32 && wrongKind.writes.empty());
    Port duplicate;
    duplicate.database[12] = (3U << 16) | 256;
    for (unsigned offset = 0; offset < 24; offset += 4) duplicate.database[192 + offset] = duplicate.database[144 + offset];
    assert(gmuRailsSequence(duplicate, &report) == 32 && duplicate.writes.empty());
    Port badAux; badAux.database[164] = 63;
    assert(gmuRailsSequence(badAux, &report) == 32 && badAux.writes.empty());
    Port badOrder; badOrder.database[416] = 32 | (384U << 16);
    assert(gmuRailsSequence(badOrder, &report) == 32 && badOrder.writes.empty());
    Port noFloor;
    for (unsigned rail = 0; rail < 2; rail++) for (unsigned offset = 0; offset < 32; offset += 4)
        noFloor.database[400 + rail * 32 + offset] = 0;
    assert(gmuRailsSequence(noFloor, &report) == 32 && noFloor.writes.empty());
    Port sameAddress; sameAddress.database[184] = 0x30000;
    assert(gmuRailsSequence(sameAddress, &report) == 32 && sameAddress.writes.empty());
    Port unsupported(5);
    assert(gmuRailsSequence(unsupported, &report) == 33 && unsupported.writes.empty());
    Port busy;
    for (unsigned tcs = 0; tcs < 3; tcs++) busy.registers[0xd00 + tcs * 0x2a0 + busy.wait] = 7;
    assert(gmuRailsSequence(busy, &report) == 34 && busy.writes.empty());
    Port irqLive; irqLive.gicMasked = false;
    assert(gmuRailsSequence(irqLive, &report) == 41 && irqLive.writes.empty());
    Port masked;
    masked.registers[0xd00] = 0xa6;
    masked.busyPolls = 4;
    assert(!gmuRailsSequence(masked, &report) && masked.waited == 4);
    assert(report.tcsStatus == 1 && (report.irqStatus & 1U));
    assert(masked.registers[0xd00] == 0xa6 && !masked.registers[0xd04]);
    Port second;
    second.registers[0xd00 + second.wait] = 7;
    assert(!gmuRailsSequence(second, &report) && report.tcs == 1);
    assert(second.registers[0xd00 + second.wait] == 7);
    Port ignored; ignored.ignored = 0xd00;
    assert(gmuRailsSequence(ignored, &report) == 35 && !ignored.triggers);
    Port noEvent; noEvent.completionEvent = false;
    assert(gmuRailsSequence(noEvent, &report) == 37 && report.acknowledgements == 3 && noEvent.waited == 100000);
    assert(noEvent.registers[0xd00 + noEvent.wait + 4] == 0x1010000);
    assert(!(noEvent.registers[0xd00] & 1U));
    Port partial; partial.completionMask = 1;
    assert(gmuRailsSequence(partial, &report) == 37 && report.acknowledgements == 1);
    Port stuck; stuck.stuckCompletion = true;
    assert(gmuRailsSequence(stuck, &report) == 38 && report.acknowledgements == 3);
    assert((stuck.registers[0xd04] & 1U) && !(stuck.registers[0xd00] & 1U));
    Port running; running.resetValue = 0;
    assert(gmuRailsSequence(running, &report) == 31 && running.writes.empty());
    puts("PASS: gated TCS completion, GIC SPI37 refusal, fresh ACK and ready, delayed/partial/missing event, timeout IRQ mask, no CM3 release");
}
