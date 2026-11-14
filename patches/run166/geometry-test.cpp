int main()
{
    const unsigned hardwareWidths[] = {32, 36, 40, 42, 44, 48};
    const unsigned effectiveWidths[] = {32, 36, 39, 39, 39, 39};
    for (unsigned code = 0; code < 16; code++) {
        assert(!gmuGpuInputBits(code << 8));
        assert(gmuGpuInputBits(0x1000 | (code << 8)) == (code < 6 ? effectiveWidths[code] : 0));
    }
    for (unsigned code = 0; code < 6; code++) {
        const unsigned bits = gmuGpuInputBits(0x1000 | (code << 8));
        assert(oldGpuInputBits(0x1000 | (code << 8)) == hardwareWidths[code]);
        FairladyGmuServiceMemory memory = {};
        memory.count = 2;
        const uint64_t highAddress = bits == 32 ? 0x80001000 : UINT64_C(0x100001000);
        memory.entries[0] = {0x301, 0, 1, 4096, 0, 0, 4096, 0, 0x100000, true};
        memory.entries[1] = {0x307, 0, 2, 4096, 0, 4096, 4096, 0, highAddress, false};
        const FairladyGmuAllocation unused = {};
        ArmSmmu4KResult oldTables, tables;
        assert(gmuBuildServiceGpuTables(memory, unused, arenaPhysical, tablePhysical,
            tableData, &oldTables, false, hardwareWidths[code]));
        assert(oldTables.start_level == (hardwareWidths[code] > 39 ? 0U : 1U));
        assert(gmuBuildServiceGpuTables(memory, unused, arenaPhysical, tablePhysical,
            tableData, &tables, false, bits));
        assert(tables.start_level == 1 && tables.leaf_pages == oldTables.leaf_pages);
        assert(tables.table_pages + unsigned(hardwareWidths[code] > 39) == oldTables.table_pages);
        const ArmSmmu4KConfig config = {bits, 36, tablePhysical, gmuServicePageBudget};
        const ArmSmmu4KRange ranges[] = {
            {0x100000, arenaPhysical, 4096, ArmSmmu4KRead | ArmSmmu4KExecute, 0, 3},
            {highAddress, arenaPhysical + 4096, 4096,
                ArmSmmu4KRead | ArmSmmu4KWrite | ArmSmmu4KPrivileged, 0, 3}
        };
        Model model;
        model.put32(0x20, 0x4c017e18);
        model.put32(0x24, 0x40000018);
        model.put32(0x28, 0x1011 | (code << 8));
        model.put32(0x800, 0);
        model.put32(0x804, 0x80000005);
        model.put32(0xc04, 20);
        model.put32(0x34000, 1);
        model.put32(0x808, 0x80000002);
        model.put32(0xc08, 2);
        model.put32(0x22000, 1);
        model.requestedStream = 0;
        FairladyGmuTranslationReport report;
        assert(!gmuTestTranslations(model, 0x40000, config, tables, ranges, 2, &report, true, 0, 0));
        assert(report.bank == 0 && report.attached && report.tested == 2 && report.executeTested == 1);
        assert((model.read32(report.context + 0x30) & 63U) == 64 - bits);
        assert((model.read32(report.context) & 0x1e1U) == 0x121U);
        assert(model.read32(0x804) == 0x80000005 && model.read32(0xc04) == 20 && model.read32(0x34000) == 1);
        assert(model.read32(0x808) == 0x80000002 && model.read32(0xc08) == 2 && model.read32(0x22000) == 1);
        memory.entries[1].gpuAddress = UINT64_C(1) << bits;
        assert(!gmuBuildServiceGpuTables(memory, unused, arenaPhysical, tablePhysical,
            tableData, &tables, false, bits));
        memory.entries[1].gpuAddress = highAddress;
        assert(gmuBuildServiceGpuTables(memory, unused, arenaPhysical, tablePhysical,
            tableData, &tables, false, bits));
        Model corrupt;
        corrupt.put32(0x20, 0x4c017e18);
        corrupt.put32(0x28, 0x1011 | (code << 8));
        corrupt.put32(0x800, 0);
        corrupt.corruptTcr = true;
        corrupt.requestedStream = 0;
        assert(gmuTestTranslations(corrupt, 0x40000, config, tables, ranges, 2, &report, true, 0, 0) == 7);
        assert(!report.attached && !corrupt.ecatsCalls);
    }
    puts("PASS: all six UBS capabilities, min(UBS,39), old four-level counterexample, actual service PTEs/CB0 TCR/instruction ECATS, >4GiB VA, bounds/readback rejection, SID2/SID5 retained");
}
