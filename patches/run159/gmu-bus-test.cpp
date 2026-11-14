#include "GmuBusSeq.h"
#include "hfi-database-fixture.h"
#include <cstdio>
#include <utility>
#include <vector>

struct Port : TableDatabase {
    std::map<unsigned, uint32_t> registers;
    std::vector<std::pair<unsigned, uint32_t>> writes;
    std::vector<std::vector<std::pair<unsigned, uint32_t>>> requests;
    unsigned wait, message, stride, ticks = 0, ignored = UINT32_MAX;
    unsigned failGroup = UINT32_MAX, partial = 7, busyPolls = 0;
    bool event = true, gicMasked = true, stuck = false, resetAfterTrigger = false;
    uint32_t resetValue = 1;
    explicit Port(unsigned major = 4) : wait(major == 2 ? 0x10 : 0x20),
        message(major == 2 ? 0x30 : 0x34), stride(major == 2 ? 20 : 24)
    {
        registers[0] = major << 16;
        registers[0xc] = (3U << 12) | (16U << 27);
        registers[0xd00] = 0xa6;
        for (unsigned tcs = 0; tcs < 3; tcs++) registers[0xd00 + tcs * 0x2a0 + wait + 8] = 1;
    }
    uint32_t read32(unsigned offset)
    {
        assert(!(offset & 3U) && offset < 0x10000);
        if (offset == 0xd04) return registers[offset] & registers[0xd00];
        if (requests.size() && busyPolls && offset == 0xd00 + wait + 8) { busyPolls--; return 0; }
        return registers[offset];
    }
    void write32(unsigned offset, uint32_t value)
    {
        assert(offset >= 0xd00 && offset < 0xd00 + 3 * 0x2a0);
        writes.emplace_back(offset, value);
        if (offset == ignored) return;
        if (offset == 0xd08) {
            if (requests.empty() || !stuck) registers[0xd04] &= ~value;
            return;
        }
        registers[offset] = value;
        for (unsigned tcs = 0; tcs < 3; tcs++) {
            const unsigned base = 0xd00 + tcs * 0x2a0;
            if (offset != base + wait + 4 || value != 0x1010000) continue;
            assert(registers[0xd00] & (1U << tcs));
            const unsigned count = requests.empty() ? 1 : 3;
            assert(registers[base + wait + 12] == (1U << count) - 1);
            assert(registers[base + wait] == (count == 1 ? 1U : 5U));
            std::vector<std::pair<unsigned, uint32_t>> request;
            for (unsigned command = 0; command < count; command++) {
                const unsigned at = base + message + command * stride;
                assert(registers[at] == 0x10108);
                assert(registers[at + 4] == (count == 1 ? 0x5000c : 0x50000 + command * 4));
                request.emplace_back(registers[at + 4], registers[at + 8]);
                const bool complete = requests.size() != failGroup || (partial & (1U << command));
                registers[at + 12] = complete ? 0x10100 : 0x100;
            }
            requests.push_back(request);
            if (event && requests.size() - 1 != failGroup) registers[0xd04] |= 1U << tcs;
            if (resetAfterTrigger) resetValue = 0;
        }
    }
    bool pollingSafe() { return gicMasked; }
    uint32_t reset() { return resetValue; }
    void delay(unsigned microseconds) { ticks += microseconds; }
};

int main()
{
    FairladyGmuBusReport report;
    for (unsigned major : {2, 3, 4}) {
        Port port(major);
        assert(!gmuBusSequence(port, &report));
        assert(report.phase == 5 && report.groups == 2 && report.ddrLevel == 11 && report.reset == 1);
        assert(report.acknowledgements == 7 && report.waitMask == 5 && report.tcs == 0);
        assert(port.requests.size() == 2 && port.registers[0xd00] == 0xa6 && !port.registers[0xd04]);
        assert(!port.registers[0xd00 + port.wait] && !port.registers[0xd00 + port.wait + 12]);
        assert(!port.registers[0xd00 + port.wait + 4]);
        FairladyGmuHfiTables tables;
        assert(gmuBuildHfiTables(port, &tables));
        assert(report.data[0] == tables.bandwidth[18]);
        for (unsigned command = 0; command < 3; command++) {
            assert(report.data[command + 1] == tables.bandwidth[120 + command]);
            assert(port.requests[1][command].second == report.data[command + 1]);
            assert(!(report.data[command + 1] & (0x3fffU << 14)));
        }
        assert(report.data[3] == 0x60000004U);
    }
    Port running; running.resetValue = 0;
    assert(gmuBusSequence(running, &report) == 151 && running.writes.empty());
    Port absent; absent.data[400] = 0;
    assert(gmuBusSequence(absent, &report) == 152 && absent.writes.empty());
    Port duplicate; duplicate.data[472 + 16] = 0x50000;
    assert(gmuBusSequence(duplicate, &report) == 152 && duplicate.writes.empty());
    Port unsupported(5);
    assert(gmuBusSequence(unsupported, &report) == 153 && unsupported.writes.empty());
    Port tooSmall; tooSmall.registers[0xc] = (3U << 12) | (2U << 27);
    assert(gmuBusSequence(tooSmall, &report) == 153 && report.groups == 1);
    Port busy;
    for (unsigned tcs = 0; tcs < 3; tcs++) busy.registers[0xd00 + tcs * 0x2a0 + busy.wait] = 1;
    assert(gmuBusSequence(busy, &report) == 154 && busy.writes.empty());
    Port conflict;
    const unsigned other = 0xd00 + 0x2a0;
    conflict.registers[other + conflict.wait + 12] = 1;
    conflict.registers[other + conflict.message + 4] = 0x5000c;
    assert(gmuBusSequence(conflict, &report) == 154 && conflict.writes.empty());
    Port unrelated;
    unrelated.registers[other + unrelated.wait + 12] = 1;
    unrelated.registers[other + unrelated.message + 4] = 0x30000;
    assert(!gmuBusSequence(unrelated, &report) && unrelated.registers[other + unrelated.wait + 12] == 1);
    Port second;
    second.registers[0xd00 + second.wait] = 1;
    assert(!gmuBusSequence(second, &report) && report.tcs == 1);
    Port irq; irq.gicMasked = false;
    assert(gmuBusSequence(irq, &report) == 154 && irq.writes.empty());
    Port unreadable; unreadable.registers[0xd00] = UINT32_MAX;
    assert(gmuBusSequence(unreadable, &report) == 155 && unreadable.writes.empty());
    Port ignored; ignored.ignored = 0xd34;
    assert(gmuBusSequence(ignored, &report) == 155 && ignored.requests.empty());
    Port missing; missing.event = false;
    assert(gmuBusSequence(missing, &report) == 157 && !report.groups && report.acknowledgements == 1);
    assert(missing.ticks == 100000 && !(missing.registers[0xd00] & 1U));
    assert(missing.registers[0xd00 + missing.wait + 4] == 0x1010000);
    Port partial; partial.failGroup = 1; partial.partial = 3;
    assert(gmuBusSequence(partial, &report) == 157 && report.groups == 1 && report.acknowledgements == 3);
    assert(partial.requests.size() == 2 && !(partial.registers[0xd00] & 1U));
    Port stuck; stuck.stuck = true;
    assert(gmuBusSequence(stuck, &report) == 158 && !report.groups && !(stuck.registers[0xd00] & 1U));
    Port reset; reset.resetAfterTrigger = true;
    assert(gmuBusSequence(reset, &report) == 151 && !report.groups && reset.requests.size() == 1);
    Port delayed; delayed.busyPolls = 4;
    assert(!gmuBusSequence(delayed, &report) && delayed.ticks == 4);
    Port capacity;
    assert(gmuBusTransfer(capacity, nullptr, nullptr, 0, 0, report) == 153 && capacity.writes.empty());
    puts("PASS: board-derived CNOC+DDR IB floor, VCD waits, fresh completion, retained votes, conflict/GIC/reset/readback/timeout refusal");
}
