#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <utility>
#include "GmuMemoryPlan.h"
#include "GmuMemoryTestSeq.h"

static constexpr uint64_t tablePhysical = 0x120000000;
static constexpr uint64_t arenaPhysical = 0x130000000;
static uint64_t tableData[16 * 512];

struct Model {
    std::vector<uint64_t> registers = std::vector<uint64_t>(0x40000 / 8);
    std::vector<std::pair<size_t, uint64_t>> writes;
    bool wrongAddress = false, atosTimeout = false, tlbTimeout = false;
    bool corruptTcr = false, disableFails = false;

    Model()
    {
        put32(0x20, (1u << 30) | (1u << 27) | (10u << 9) | 16);
        put32(0x24, 0x40000008);
        put32(0x28, 0x1555);
        put32(0, 0x2f0406);
        put32(0x800, 0x80000000u);
        put32(0xc00, 1);
        put32(0x21000, 1);
        registers[(0x21000 + 0x20) / 8] = UINT64_C(0x10) << 48;
    }
    void put32(size_t offset, uint32_t value)
    {
        assert(offset < 0x40000 && !(offset & 3));
        const unsigned shift = unsigned(offset & 4) * 8;
        registers[offset / 8] = (registers[offset / 8] & ~(UINT64_C(0xffffffff) << shift)) |
            (uint64_t(value) << shift);
    }
    uint32_t read32(size_t offset)
    {
        if (atosTimeout && offset >= 0x20000 && (offset & 4095) == 0x8f0) return 1;
        if (tlbTimeout && offset >= 0x20000 && (offset & 4095) == 0x7f4) return 1;
        uint32_t value = uint32_t(registers.at(offset / 8) >> (unsigned(offset & 4) * 8));
        if (corruptTcr && offset >= 0x20000 && (offset & 4095) == 0x30) value ^= 1;
        return value;
    }
    uint64_t read64(size_t offset) { assert(!(offset & 7)); return registers.at(offset / 8); }
    void write32(size_t offset, uint32_t value)
    {
        writes.emplace_back(offset, value);
        if (offset >= 0x20000 && (offset & 4095) == 0x58) { put32(offset, 0); return; }
        if (disableFails && offset >= 0x20000 && !(offset & 4095) && !value) return;
        put32(offset, value);
    }
    void write64(size_t offset, uint64_t value)
    {
        assert(!(offset & 7));
        writes.emplace_back(offset, value);
        registers.at(offset / 8) = value;
        if (offset >= 0x20000 && (offset & 4095) == 0x800) {
            const size_t context = offset & ~size_t(4095);
            uint64_t table = registers.at((context + 0x20) / 8) & UINT64_C(0x0000fffffffff000);
            uint64_t descriptor = 0;
            for (unsigned level = 1; level < 4; level++) {
                assert(table >= tablePhysical && table < tablePhysical + sizeof(tableData));
                const size_t entry = size_t((table - tablePhysical) / 8) +
                    ((value >> (39 - level * 9)) & (level == 1 ? 3u : 511u));
                descriptor = tableData[entry];
                if ((descriptor & 3u) != 3u) break;
                table = descriptor & UINT64_C(0x0000fffffffff000);
            }
            registers.at((context + 0x50) / 8) = (descriptor & 3u) == 3u ?
                (table + (wrongAddress ? 4096 : 0)) : 1;
        }
    }
    void delay() {}
};

int main(int argc, char **argv)
{
    assert(argc == 2);
    FILE *stream = fopen(argv[1], "rb");
    assert(stream);
    std::vector<uint8_t> image(114231);
    assert(fread(image.data(), 1, image.size(), stream) == image.size());
    fclose(stream);
    FairladyGmuMemoryPlan plan;
    assert(gmuMemoryPlan(image.data(), image.size(), &plan) == 0);
    assert(plan.count == 7 && plan.bytes == 142 * 4096);
    assert(plan.copiedBlocks == 1 && plan.copiedBytes == 113288);
    assert(plan.regions[0].address == 0x4000 && plan.regions[0].bytes == 28 * 4096);
    assert(plan.regions[6].address == 0x60003000 && plan.regions[6].offset == 141 * 4096);
    std::vector<uint8_t> arena(plan.bytes);
    assert(gmuCopyDdr(image.data(), image.size(), plan, arena.data(), arena.size()));
    assert(!memcmp(arena.data(), image.data() + 0x34f, 113288));
    for (size_t index = 113288; index < arena.size(); index++) assert(arena[index] == 0);
    assert(!gmuCopyDdr(image.data(), image.size(), plan, arena.data(), arena.size() - 1));
    auto corrupt = image;
    corrupt.pop_back();
    FairladyGmuMemoryPlan rejected;
    assert(gmuMemoryPlan(corrupt.data(), corrupt.size(), &rejected) != 0);
    corrupt = image;
    corrupt[0x83 + 12] = 1;
    corrupt[0x83 + 13] = corrupt[0x83 + 14] = corrupt[0x83 + 15] = 0;
    assert(gmuMemoryPlan(corrupt.data(), corrupt.size(), &rejected) == 7);
    assert(gmuMemoryPlan(nullptr, 0, &rejected) != 0);
    assert(!gmuDdrAddress(0xffffffffu, 0x4000));

    ArmSmmu4KConfig config = {32, 36, tablePhysical, 1024};
    ArmSmmu4KRange ranges[16] = {};
    for (unsigned index = 0; index < plan.count; index++)
        ranges[index] = {plan.regions[index].address, arenaPhysical + plan.regions[index].offset,
                        plan.regions[index].bytes, 7, 1, 3};
    ArmSmmu4KResult tables;
    assert(ArmSmmu4KBuild(&config, ranges, plan.count, tableData, 16, &tables) == ArmSmmu4KSuccess);
    assert(tables.table_pages == 6 && tables.leaf_pages == 142);
    FairladyGmuTranslationReport report;
    Model normal;
    const auto before = normal.registers;
    assert(!gmuTestTranslations(normal, 0x40000, config, tables, ranges, plan.count, &report));
    assert(report.tested == 142 && report.total == 142 && report.restored == 1 && report.bank == 7);
    assert(!normal.read32(report.context));
    for (const auto &write : normal.writes) {
        assert((write.first >= report.context && write.first < report.context + 4096) ||
               write.first == 0x1000 + 7 * 4 || write.first == 0x1800 + 7 * 4);
        if (write.first == report.context) assert(!(write.second & (1u << 6)));
    }
    for (size_t offset = 0x800; offset < 0x1000; offset += 8)
        assert(normal.registers[offset / 8] == before[offset / 8]);
    assert(normal.read32(0x21000) == 1);

    Model unsupported;
    unsupported.put32(0x20, unsupported.read32(0x20) | (1u << 26));
    assert(gmuTestTranslations(unsupported, 0x40000, config, tables, ranges, plan.count, &report) == 1);
    assert(unsupported.writes.empty());
    Model occupied;
    for (unsigned bank = 0; bank < 8; bank++) occupied.put32((32 + bank) * 4096, 1);
    assert(gmuTestTranslations(occupied, 0x40000, config, tables, ranges, plan.count, &report) == 3);
    assert(occupied.writes.empty());
    Model invalidGeometry;
    invalidGeometry.put32(0x24, 0xf0000008);
    assert(gmuTestTranslations(invalidGeometry, 0x40000, config, tables, ranges, plan.count, &report) == 2);
    assert(invalidGeometry.writes.empty());
    Model wrong;
    wrong.wrongAddress = true;
    assert(gmuTestTranslations(wrong, 0x40000, config, tables, ranges, plan.count, &report) == 9);
    assert(report.tested == 0 && report.restored == 1);
    Model atos;
    atos.atosTimeout = true;
    assert(gmuTestTranslations(atos, 0x40000, config, tables, ranges, plan.count, &report) == 8);
    assert(report.restored == 1);
    Model tlb;
    tlb.tlbTimeout = true;
    assert(gmuTestTranslations(tlb, 0x40000, config, tables, ranges, plan.count, &report) == 6);
    assert(!report.restored);
    Model tcr;
    tcr.corruptTcr = true;
    assert(gmuTestTranslations(tcr, 0x40000, config, tables, ranges, plan.count, &report) == 7);
    assert(report.restored == 1);
    Model disable;
    disable.disableFails = true;
    assert(gmuTestTranslations(disable, 0x40000, config, tables, ranges, plan.count, &report) == 11);
    assert(!report.restored);
    puts("PASS: real GMU DDR plan/copy, high-PA 4K tables, scoped ATOS, timeouts/readback/cleanup");
}
