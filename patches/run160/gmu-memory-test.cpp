#include <cassert>
#include <cstdio>
#include <cstring>
#include <vector>
#include <utility>
#include "GmuMemoryPlan.h"
#include "GmuMemoryTestSeq.h"
#include "GmuHfiPrepare.h"
#include "GmuMemoryAccess.h"
#include "GmuServices.h"

static constexpr uint64_t tablePhysical = 0x120000000;
static constexpr uint64_t arenaPhysical = 0x130000000;
static uint64_t tableData[gmuServiceTablePages * 512];

struct Model {
    std::vector<uint64_t> registers = std::vector<uint64_t>(0x40000 / 8);
    std::vector<std::pair<size_t, uint64_t>> writes;
    std::vector<uint64_t> tbu = std::vector<uint64_t>(0x1000 / 8);
    std::vector<std::pair<size_t, uint64_t>> tbuWrites;
    bool wrongAddress = false, atosTimeout = false, tlbTimeout = false;
    bool corruptTcr = false, disableFails = false, dropHupcf = false;
    bool haltTimeout = false, ecatsTimeout = false, ecatsFault = false, resumeFails = false;
    bool allowLegacyReads = false, excessivePa = false, changeRouteOnResume = false;
    unsigned ecatsCalls = 0, instructionCalls = 0, requestedStream = 5;
    bool instructionFault = false;
    uint64_t lastLeaf = 0;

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
        tbu[0] = 0x10001;
        tbu[0x18 / 8] = 1;
        tbu[0x410 / 8] = 0x40000000;
        tbu[0x430 / 8] = 0x123;
        tbu[0x438 / 8] = 0x456;
        tbu[0x440 / 8] = 0xabc000;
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
        if (dropHupcf && offset >= 0x20000 && !(offset & 4095)) value &= ~(1U << 8);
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
            registers.at((context + 0x50) / 8) = translate(context, value);
        }
    }
    uint64_t translate(size_t context, uint64_t value)
    {
        uint64_t table = registers.at((context + 0x20) / 8) & UINT64_C(0x0000fffffffff000);
        uint64_t descriptor = 0;
        const unsigned inputBits = 64 - (read32(context + 0x30) & 63U);
        const unsigned firstLevel = 4 - (inputBits - 12 + 8) / 9;
        for (unsigned level = firstLevel; level < 4; level++) {
            assert(table >= tablePhysical && table < tablePhysical + sizeof(tableData));
            const size_t entry = size_t((table - tablePhysical) / 8) +
                ((value >> (39 - level * 9)) & 511U);
            descriptor = tableData[entry];
            if ((descriptor & 3u) != 3u) break;
            table = descriptor & UINT64_C(0x0000fffffffff000);
        }
        lastLeaf = descriptor;
        return (descriptor & 3u) == 3u ? (table + (wrongAddress ? 4096 : 0)) : 1;
    }
    uint32_t tbuRead32(size_t offset)
    {
        return uint32_t(tbuRead64(offset & ~size_t(7)) >> (unsigned(offset & 4) * 8));
    }
    uint64_t tbuRead64(size_t offset)
    {
        assert(!(offset & 7) && offset < 0x1000);
        if (offset < 0x400) { assert(allowLegacyReads); return tbu.at(offset / 8); }
        if (offset == 0x418)
            return tbu.at(offset / 8) |
                ((tbu[0x410 / 8] & 1u) && !haltTimeout ? 1u : 0u) |
                (resumeFails && ecatsCalls && !(tbu[0x410 / 8] & 1u) ? 1u : 0u);
        return tbu.at(offset / 8);
    }
    void tbuWrite32(size_t offset, uint32_t value)
    {
        (void)offset;
        (void)value;
        assert(false);
    }
    void tbuWrite64(size_t offset, uint64_t value)
    {
        assert(offset == 0x410 || offset == 0x430 || offset == 0x438 || offset == 0x440 || offset == 0x448);
        tbuWrites.emplace_back(offset, value);
        tbu.at(offset / 8) = value;
        if (offset == 0x448 && value) {
            assert(value == 1u && (tbuRead64(0x418) & 1u));
            assert(tbu[0x430 / 8] == requestedStream &&
                ((tbu[0x438 / 8] & ~0x3000U) == 0x408u));
            unsigned bank = 0xffffffffu;
            for (unsigned slot = 0; slot < (read32(0x20) & 255u); slot++)
                if (read32(0x800 + slot * 4) == (0x80000000U | requestedStream)) bank = read32(0xc00 + slot * 4);
            assert(bank < 32);
            const size_t context = (32 + bank) * 4096;
            assert((read32(context) & 0x41u) == 1u);
            ecatsCalls++;
            const bool instruction = tbu[0x438 / 8] & 0x1000u;
            if (instruction) instructionCalls++;
            tbu[0x450 / 8] = ecatsTimeout ? 0u : 1u;
            tbu[0x458 / 8] = ecatsTimeout ? 0u :
                (ecatsFault || (instructionFault && instruction)) ? 0x21u : translate(context, tbu[0x440 / 8]) << 12;
            if (!(tbu[0x438 / 8] & 0x2000U) && !(lastLeaf & 0x40U)) tbu[0x458 / 8] = 0x21;
            if (excessivePa) tbu[0x458 / 8] |= UINT64_C(1) << 52;
        }
        if (offset == 0x448 && !value) tbu[0x450 / 8] = 0;
        if (offset == 0x410 && !(value & 1u) && ecatsCalls && changeRouteOnResume) {
            put32(0xc04, 0xff);
            changeRouteOnResume = false;
        }
    }
    void delay() {}
};

int main(int argc, char **argv)
{
    assert(qcomQtb500Physical(UINT64_C(0x8cc967000000)) == UINT64_C(0x8cc967000));
    assert(qcomQtb500Physical((arenaPhysical << 12) | 0xfeu) == arenaPhysical);
    assert(qcomQtb500Physical(UINT64_C(0xfffffffffffff000)) == UINT64_C(0xfffffffffffff));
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
                        plan.regions[index].bytes, gmuMemoryPermissions(plan.regions[index].address), 1, 3};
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
    unsupported.put32(0x20, unsupported.read32(0x20) & ~(1u << 30));
    assert(gmuTestTranslations(unsupported, 0x40000, config, tables, ranges, plan.count, &report) == 1);
    assert(unsupported.writes.empty());
    Model occupied;
    for (unsigned bank = 0; bank < 8; bank++) occupied.put32((32 + bank) * 4096, 1);
    assert(gmuTestTranslations(occupied, 0x40000, config, tables, ranges, plan.count, &report) == 3);
    assert(occupied.writes.empty());
    assert(report.bankChecked == 8 && report.bankRouted == 1 && report.bankEnabled == 7);
    assert(report.bankSctlr == 1 && report.bank == 0xffffffffu);
    Model routed;
    for (unsigned bank = 0; bank < 8; bank++) {
        routed.put32(0x800 + bank * 4, 0x80000000u | bank);
        routed.put32(0xc00 + bank * 4, bank);
    }
    assert(gmuTestTranslations(routed, 0x40000, config, tables, ranges, plan.count, &report) == 3);
    assert(routed.writes.empty() && report.bankChecked == 8 && report.bankRouted == 8);
    assert(report.bankEnabled == 0);
    Model configured;
    for (unsigned bank = 0; bank < 8; bank++) configured.put32((32 + bank) * 4096, 0x1066);
    assert(!gmuTestTranslations(configured, 0x40000, config, tables, ranges, plan.count, &report));
    assert(report.bank == 7 && report.bankSctlr == 0x1066 && report.tested == 142 && report.restored == 1);
    assert(configured.writes.front() == std::make_pair(size_t(report.context), UINT64_C(0)));
    assert(configured.read32(0x21000) == 0x1066);
    Model configuredRouted;
    configuredRouted.put32(0x804, 0x80000003u);
    configuredRouted.put32(0xc04, 7);
    configuredRouted.put32(0x27000, 0x1066);
    configuredRouted.put32(0x26000, 0x1067);
    assert(!gmuTestTranslations(configuredRouted, 0x40000, config, tables, ranges, plan.count, &report));
    assert(report.bank == 5 && report.bankChecked == 3 && report.bankRouted == 1 && report.bankEnabled == 1);
    assert(configuredRouted.read32(0x27000) == 0x1066 && configuredRouted.read32(0x26000) == 0x1067);
    for (const auto &write : configuredRouted.writes)
        assert(write.first < 0x26000 || write.first >= 0x28000);
    Model uncleared;
    uncleared.put32(0x27000, 0x1066);
    uncleared.disableFails = true;
    assert(gmuTestTranslations(uncleared, 0x40000, config, tables, ranges, plan.count, &report) == 17);
    assert(uncleared.writes.size() == 1 && uncleared.tbuWrites.empty());
    assert(uncleared.writes.front() == std::make_pair(size_t(0x27000), UINT64_C(0)));
    assert(report.tested == 0 && !report.restored && report.phase == 2);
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
    Model fairlady;
    fairlady.put32(0x20, 0x4c017e18);
    fairlady.put32(0x24, 0x40000015);
    fairlady.put32(0x28, 0x5511);
    for (unsigned bank = 2; bank < 21; bank++) fairlady.put32((32 + bank) * 4096, 0x1066);
    const auto originalRoutes = fairlady.registers;
    const auto originalTbu = fairlady.tbu;
    assert(!gmuTestTranslations(fairlady, 0x40000, config, tables, ranges, plan.count, &report));
    assert(report.bank == 20 && report.method == 3 && report.tested == 142 && report.restored == 1);
    assert(report.lastExpectedPhysical == arenaPhysical + 141 * 4096);
    assert(report.lastPhysical == report.lastExpectedPhysical && report.lastPar == report.lastPhysical << 12);
    assert(report.bankSctlr == 0x1066 && report.bankChecked == 1);
    assert(fairlady.writes.front() == std::make_pair(size_t(report.context), UINT64_C(0)));
    for (unsigned bank = 2; bank < 20; bank++) assert(fairlady.read32((32 + bank) * 4096) == 0x1066);
    assert(fairlady.ecatsCalls == 280 && fairlady.instructionCalls == 138);
    assert(report.executeTested == 138 && report.executeTotal == 138);
    Model noExecute;
    noExecute.put32(0x20, 0x4c017e18);
    noExecute.instructionFault = true;
    assert(gmuTestTranslations(noExecute, 0x40000, config, tables, ranges, plan.count, &report, true) == 9);
    assert(!report.attached && report.restored && report.tested == 0 && report.executeTested == 0);
    assert(report.lastAddress == 0x4000 && noExecute.ecatsCalls == 2 && noExecute.instructionCalls == 1);
    assert(report.ecats.routeRestored && report.ecats.tbuRestored);
    for (size_t offset = 0x800; offset < 0x1000; offset += 8)
        assert(fairlady.registers[offset / 8] == originalRoutes[offset / 8]);
    for (size_t offset : {size_t(0), size_t(0x18), size_t(0x410), size_t(0x430), size_t(0x438), size_t(0x440)})
        assert(fairlady.tbu[offset / 8] == originalTbu[offset / 8]);
    assert(fairlady.tbu[0x448 / 8] == 0 && !(fairlady.tbuRead64(0x418) & 1u));
    for (const auto &write : fairlady.writes)
        assert(!(write.first >= report.context && (write.first & 4095) == 0x800));

    Model heldFence;
    heldFence.put32(0x20, 0x4c017e18);
    heldFence.tbu[0x410 / 8] |= 1u;
    assert(gmuTestTranslations(heldFence, 0x40000, config, tables, ranges, plan.count, &report) == 14);
    assert(heldFence.tbuWrites.empty() && report.restored == 1 && !heldFence.ecatsCalls);
    assert(report.ecats.fenceRequest & 1u);
    Model heldAck;
    heldAck.put32(0x20, 0x4c017e18);
    heldAck.tbu[0x418 / 8] = 1u;
    assert(gmuTestTranslations(heldAck, 0x40000, config, tables, ranges, plan.count, &report) == 14);
    assert(heldAck.tbuWrites.empty() && report.restored == 1 && !heldAck.ecatsCalls);
    Model heldTrigger;
    heldTrigger.put32(0x20, 0x4c017e18);
    heldTrigger.tbu[0x448 / 8] = 1u;
    assert(gmuTestTranslations(heldTrigger, 0x40000, config, tables, ranges, plan.count, &report) == 14);
    assert(heldTrigger.tbuWrites.empty() && report.ecats.trigger == 1 && report.restored == 1);
    Model idleDone;
    idleDone.put32(0x20, 0x4c017e18);
    idleDone.tbu[0x450 / 8] = 1u;
    assert(!gmuTestTranslations(idleDone, 0x40000, config, tables, ranges, plan.count, &report));
    assert(report.tested == 142 && report.restored == 1);
    Model highOutput;
    highOutput.put32(0x20, 0x4c017e18);
    highOutput.excessivePa = true;
    assert(gmuTestTranslations(highOutput, 0x40000, config, tables, ranges, plan.count, &report) == 9);
    assert(report.tested == 0 && report.restored == 1);
    Model wrongQtb;
    wrongQtb.put32(0x20, 0x4c017e18);
    wrongQtb.wrongAddress = true;
    assert(gmuTestTranslations(wrongQtb, 0x40000, config, tables, ranges, plan.count, &report) == 9);
    assert(report.tested == 0 && report.restored == 1);
    assert(report.lastAddress == 0x4000 && report.lastExpectedPhysical == arenaPhysical);
    assert(report.lastPhysical == arenaPhysical + 4096 && report.lastPar == report.lastPhysical << 12);
    Model overlap;
    overlap.put32(0x20, 0x4c017e18);
    overlap.put32(0x804, 0x80070000u);
    assert(gmuTestTranslations(overlap, 0x40000, config, tables, ranges, plan.count, &report) == 13);
    assert(overlap.tbuWrites.empty() && report.restored == 1);
    Model halt;
    halt.put32(0x20, 0x4c017e18);
    halt.haltTimeout = true;
    assert(gmuTestTranslations(halt, 0x40000, config, tables, ranges, plan.count, &report) == 15);
    assert(report.restored == 1 && !halt.ecatsCalls);
    Model ecatsBusy;
    ecatsBusy.put32(0x20, 0x4c017e18);
    ecatsBusy.ecatsTimeout = true;
    assert(gmuTestTranslations(ecatsBusy, 0x40000, config, tables, ranges, plan.count, &report) == 8);
    assert(report.restored == 1 && ecatsBusy.ecatsCalls == 1);
    Model failedPar;
    failedPar.put32(0x20, 0x4c017e18);
    failedPar.ecatsFault = true;
    assert(gmuTestTranslations(failedPar, 0x40000, config, tables, ranges, plan.count, &report) == 9);
    assert(report.restored == 1);
    Model failedResume;
    failedResume.put32(0x20, 0x4c017e18);
    failedResume.resumeFails = true;
    assert(gmuTestTranslations(failedResume, 0x40000, config, tables, ranges, plan.count, &report) == 11);
    assert(!report.restored);
    auto expanded = plan;
    FairladyGmuHfiLayout layout;
    assert(gmuAddHfiMemory(&expanded, &layout));
    assert(expanded.count == 11 && expanded.bytes == 167 * 4096);
    assert(layout.logAddress == 0x60004000 && layout.hfiAddress == 0x60014000);
    assert(layout.logOffset == 142 * 4096 && layout.hfiOffset == 158 * 4096);
    std::vector<uint8_t> extendedArena(expanded.bytes);
    assert(gmuCopyDdr(image.data(), image.size(), expanded, extendedArena.data(), extendedArena.size()));
    auto *shared = reinterpret_cast<uint32_t *>(extendedArena.data() + layout.hfiOffset);
    assert(gmuInitializeHfi(shared, 16384, layout.hfiAddress));
    assert(gmuInitializeBootMemory(extendedArena.data(), extendedArena.size(), layout));
    assert(layout.vrbAddress == 0x60018000 && layout.traceAddress == 0x60019000);
    assert(layout.vrbOffset == 162 * 4096 && layout.traceOffset == 163 * 4096);
    const auto *vrb = reinterpret_cast<const uint32_t *>(extendedArena.data() + layout.vrbOffset);
    const auto *trace = reinterpret_cast<const uint32_t *>(extendedArena.data() + layout.traceOffset);
    assert(vrb[0] == 1024 && vrb[2] == layout.traceAddress);
    assert(trace[0] == 0 && trace[1] == 0x40000001 && trace[2] == 0 && trace[3] == 16384);
    assert(trace[8] == layout.traceAddress && trace[9] == 0 && trace[10] == 0 && trace[11] == 1);
    assert(!gmuInitializeBootMemory(nullptr, extendedArena.size(), layout));
    assert(!gmuInitializeBootMemory(extendedArena.data(), layout.traceOffset + 16380, layout));
    assert(shared[0] == 0 && shared[1] == 210 && shared[2] == 6 && shared[3] == 12 && shared[4] == 3 && shared[5] == 3);
    for (unsigned queue = 0; queue < 3; queue++) {
        const auto *header = shared + 6 + 12 * queue;
        assert(header[0] == 1 && header[1] == layout.hfiAddress + 848 + queue * 4096);
        assert(header[2] == queue && header[3] == 1024);
        for (unsigned word = 4; word < 12; word++) assert(header[word] == 0);
    }
    for (unsigned word = 42; word < 4096; word++) assert(shared[word] == 0);
    assert(!gmuInitializeHfi(nullptr, 16384, layout.hfiAddress));
    assert(!gmuInitializeHfi(shared, 16380, layout.hfiAddress));
    assert(!gmuInitializeHfi(shared, 16384, layout.hfiAddress + 1));
    auto crowded = plan;
    crowded.count = 15;
    assert(!gmuAddHfiMemory(&crowded, &layout));
    ArmSmmu4KRange enhancedRanges[16] = {};
    for (unsigned index = 0; index < expanded.count; index++)
        enhancedRanges[index] = {expanded.regions[index].address, arenaPhysical + expanded.regions[index].offset,
            expanded.regions[index].bytes, gmuMemoryPermissions(expanded.regions[index].address), 1, 3};
    assert(ArmSmmu4KBuild(&config, enhancedRanges, expanded.count, tableData, 16, &tables) == ArmSmmu4KSuccess);
    Model retained;
    retained.put32(0x20, 0x4c017e18);
    retained.put32(0x24, 0x40000015);
    retained.put32(0x28, 0x5511);
    assert(!gmuTestTranslations(retained, 0x40000, config, tables, enhancedRanges, expanded.count, &report, true));
    assert(report.attached == 1 && report.restored == 0 && report.tested == 167 && report.total == 167);
    assert(report.executeTested == 138 && report.executeTotal == 138);
    assert(retained.ecatsCalls == 305 && retained.instructionCalls == 138);
    assert(retained.read32(0x804) == 0x80000005u && retained.read32(0xc04) == report.bank);
    assert((retained.read32(report.context) & 0x41u) == 1u && report.ecats.tbuRestored);
    assert(!(retained.tbuRead64(0x418) & 1u) && retained.tbuRead64(0x448) == 0);
    Model lostRoute;
    lostRoute.put32(0x20, 0x4c017e18);
    lostRoute.changeRouteOnResume = true;
    assert(gmuTestTranslations(lostRoute, 0x40000, config, tables, enhancedRanges, expanded.count, &report, true) == 11);
    assert(!report.attached && report.restored && !lostRoute.read32(report.context));
    assert(lostRoute.read32(0x804) == 0 && lostRoute.read32(0xc04) == 0);
    Model noQtb;
    assert(gmuTestTranslations(noQtb, 0x40000, config, tables, enhancedRanges, expanded.count, &report, true) == 18);
    assert(noQtb.writes.empty() && !report.attached);
    struct Registers {
        std::vector<uint32_t> values = std::vector<uint32_t>(0x68000 / 4);
        std::vector<std::pair<size_t, uint32_t>> writes;
        bool corrupt = false;
        uint32_t read32(size_t offset) { return values.at(offset / 4) ^ (corrupt && offset == 0x47610 ? 1u : 0u); }
        void write32(size_t offset, uint32_t value) {
            assert(offset == 0x47614 || offset == 0x47610 || offset == 0x47720);
            writes.emplace_back(offset, value); values.at(offset / 4) = value;
        }
    } registers;
    registers.values[0x47000 / 4] = 1;
    assert(gmuPublishHfiRegisters(registers, layout) == 0 && registers.writes.size() == 3);
    assert(registers.values[0x47000 / 4] == 1 && registers.values[0x47614 / 4] == 0x60014000);
    assert(registers.values[0x47720 / 4] == 0x6000400f);
    Registers running;
    assert(gmuPublishHfiRegisters(running, layout) == 19 && running.writes.empty());
    Registers corruptRegisters;
    corruptRegisters.values[0x47000 / 4] = 1; corruptRegisters.corrupt = true;
    assert(gmuPublishHfiRegisters(corruptRegisters, layout) == 20);
    puts("PASS: vendor Gen8 HFI 17-header ABI, 64KiB log, 167-page retained SID5, route rollback, reset-only register publication");
    auto servicePlan = expanded;
    FairladyGmuServiceMemory service;
    assert(gmuAddServiceMemory(&servicePlan, &service));
    assert(servicePlan.count == 19 && servicePlan.bytes == 4263 * 4096);
    ArmSmmu4KRange serviceRanges[24] = {};
    for (unsigned index = 0; index < servicePlan.count; index++) {
        const auto &region = servicePlan.regions[index];
        unsigned permissions = gmuMemoryPermissions(region.address), writeback = 1;
        for (unsigned pool = 0; pool < 8; pool++) if (service.pools[pool].address == region.address) {
            permissions = gmuServicePermissions(pool); writeback = 0;
        }
        serviceRanges[index] = {region.address, arenaPhysical + region.offset, region.bytes, permissions, writeback, 3};
    }
    config.leaf_budget = gmuServicePageBudget;
    assert(!ArmSmmu4KBuild(&config, serviceRanges, servicePlan.count, tableData, gmuServiceTablePages, &tables));
    assert(tables.leaf_pages == 4263 && tables.table_pages <= gmuServiceTablePages);
    Model serviceModel;
    serviceModel.put32(0x20, 0x4c017e18);
    assert(!gmuTestTranslations(serviceModel, 0x40000, config, tables, serviceRanges, servicePlan.count, &report, true));
    assert(report.attached && report.tested == 4263 && report.executeTested == 138);
    assert(serviceModel.ecatsCalls == 4401 && serviceModel.instructionCalls == 138);
    const ArmSmmu4KRange gpuRanges[] = {
        {0x80000000, arenaPhysical, 8192, ArmSmmu4KRead | ArmSmmu4KPrivileged | ArmSmmu4KExecute, 0, 3},
        {0x80002000, arenaPhysical + 8192, 4096, ArmSmmu4KRead | ArmSmmu4KWrite | ArmSmmu4KPrivileged, 0, 3}
    };
    assert(!ArmSmmu4KBuild(&config, gpuRanges, 2, tableData, gmuServiceTablePages, &tables));
    Model gpuModel;
    gpuModel.requestedStream = 0;
    gpuModel.put32(0x20, 0x4c017e18);
    gpuModel.put32(0x24, 0x40000015);
    gpuModel.put32(0x804, 0x80000005); gpuModel.put32(0xc04, 20);
    gpuModel.put32(0x34000, 0x167);
    gpuModel.write64(0x34020, (UINT64_C(0x114) << 48) | 0x140000000);
    const auto originalGpu = gpuModel.registers;
    assert(!gmuTestTranslations(gpuModel, 0x40000, config, tables, gpuRanges, 2, &report, true, 0));
    assert(report.bank == 19 && report.tested == 3 && report.executeTested == 2 && report.attached);
    assert(gpuModel.read32(0x800) == 0x80000000 && gpuModel.read32(0xc00) == 19);
    assert(gpuModel.read32(0x804) == 0x80000005 && gpuModel.read32(0xc04) == 20);
    for (size_t offset = 0x34000; offset < 0x35000; offset += 8)
        assert(gpuModel.registers[offset / 8] == originalGpu[offset / 8]);
    puts("PASS: SID0 owned GPU bank/ASID and executable SQE translations preserve live SID5 bank20");
    Model gpuZero;
    gpuZero.requestedStream = 0;
    gpuZero.put32(0x20, 0x4c017e18);
    gpuZero.put32(0x24, 0x40000015);
    gpuZero.put32(0x800, 0); gpuZero.put32(0xc00, 2U << 16);
    gpuZero.put32(0x804, 0x80000005); gpuZero.put32(0xc04, 20);
    gpuZero.put32(0x34000, 0x167);
    gpuZero.write64(0x34020, (UINT64_C(0x114) << 48) | 0x140000000);
    const auto originalZero = gpuZero.registers;
    assert(!gmuTestTranslations(gpuZero, 0x40000, config, tables, gpuRanges, 2, &report, true, 0, 0));
    assert(report.bank == 0 && report.attached && report.tested == 3 && report.executeTested == 2);
    assert(gpuZero.read32(0x800) == 0x80000000 && !gpuZero.read32(0xc00));
    assert(gpuZero.read32(0x804) == 0x80000005 && gpuZero.read32(0xc04) == 20);
    for (size_t offset = 0x34000; offset < 0x35000; offset += 8)
        assert(gpuZero.registers[offset / 8] == originalZero[offset / 8]);
    for (unsigned failure = 0; failure < 5; failure++) {
        Model rejected;
        rejected.requestedStream = 0;
        rejected.put32(0x20, 0x4c017e18);
        rejected.put32(0x24, 0x40000015);
        rejected.put32(0x800, 0); rejected.put32(0xc00, 2U << 16);
        if (failure == 0) rejected.put32(0x20000, 1);
        if (failure == 1) { rejected.put32(0x800, 0x80000007); rejected.put32(0xc00, 0); }
        if (failure == 2) { rejected.put32(0x800, 0x80000000); rejected.put32(0xc00, 1); }
        if (failure == 3) { rejected.put32(0x800, 0x80070007); rejected.put32(0xc00, 1); }
        if (failure == 4) rejected.put32(0x24, 0x40010015);
        const auto untouched = rejected.registers;
        assert(gmuTestTranslations(rejected, 0x40000, config, tables, gpuRanges, 2, &report, true, 0, 0)
            == (failure == 2 || failure == 3 ? 19 : 3));
        assert(rejected.writes.empty() && rejected.tbuWrites.empty() && rejected.registers == untouched);
    }
    puts("PASS: production CB0 reservation, live/aliased SID0 and routed/enabled/stage2 CB0 refuse before any write; generic old choice19 reproduced");
    puts("PASS: 19-region/4263-page immutable service heaps, permissions/NC/NX and all4401 translation checks");
    puts("PASS: real GMU DDR/native4K/ATOS/QTB500 ECATS, disabled nonzero SCTLR, routed/enabled bank protection, clear-first/readback/cleanup");
}
