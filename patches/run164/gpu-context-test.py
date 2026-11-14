import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run164/analysis'


def main():
    fixture = (DEVICE / 'patches/run160/gmu-memory-test.cpp').read_text().split('int main(', 1)[0]
    fixture += r'''
int main() {
    const unsigned widths[] = {32, 36, 40, 42, 44, 48};
    for (unsigned code = 0; code < 16; code++) {
        assert(!gmuGpuInputBits(code << 8));
        assert(gmuGpuInputBits(0x1000 | (code << 8)) == (code < 6 ? widths[code] : 0));
    }
    for (unsigned code = 0; code < 6; code++) {
        const unsigned bits = widths[code];
        FairladyGmuServiceMemory memory = {};
        memory.count = 2;
        memory.entries[0] = {0x301, 0, 1, 4096, 0, 0, 4096, 0, 0x80000000, true};
        const uint64_t second = bits == 32 ? 0x80001000 : UINT64_C(0x100001000);
        memory.entries[1] = {0x307, 0, 2, 4096, 0, 4096, 4096, 0, second, false};
        ArmSmmu4KResult tables;
        const FairladyGmuAllocation unused = {};
        assert(gmuBuildServiceGpuTables(memory, unused, arenaPhysical, tablePhysical,
            tableData, &tables, false, bits));
        assert(tables.start_level == 4 - (bits - 12 + 8) / 9 && tables.leaf_pages == 2);
        const ArmSmmu4KConfig config = {bits, 36, tablePhysical, gmuServicePageBudget};
        const ArmSmmu4KRange ranges[] = {
            {0x80000000, arenaPhysical, 4096, ArmSmmu4KRead | ArmSmmu4KExecute, 0, 3},
            {second, arenaPhysical + 4096, 4096, ArmSmmu4KRead | ArmSmmu4KWrite | ArmSmmu4KPrivileged, 0, 3}
        };
        Model model;
        model.put32(0x20, 0x4c017e18); model.put32(0x28, 0x1011 | (code << 8));
        model.put32(0x800, 0); model.put32(0x804, 0x80000005); model.put32(0xc04, 6);
        model.put32(0x26000, 1); model.requestedStream = 0;
        model.put32(0x808, 0x80000002); model.put32(0xc08, 2);
        model.put32(0x22000, 0x121); model.put32(0x22004, 0x32b);
        FairladyGmuTranslationReport report;
        assert(!gmuTestTranslations(model, 0x40000, config, tables, ranges, 2, &report, true, 0, 0));
        assert(report.bank == 0 && report.attached && report.tested == 2 && report.executeTested == 1);
        assert(model.read32(0x808) == 0x80000002 && model.read32(0xc08) == 2);
        assert(model.read32(0x22000) == 0x121 && model.read32(0x22004) == 0x32b);
        const uint32_t control = model.read32(report.context);
        assert((control & 0x1e1U) == 0x121U);
        assert((model.read32(report.context + 0x30) & 63U) == 64 - bits);
        assert(model.read32(0x804) == 0x80000005 && model.read32(0xc04) == 6 && model.read32(0x26000) == 1);
        Model lost;
        lost.put32(0x20, 0x4c017e18); lost.put32(0x28, 0x1011 | (code << 8));
        lost.put32(0x800, 0); lost.requestedStream = 0; lost.dropHupcf = true;
        assert(gmuTestTranslations(lost, 0x40000, config, tables, ranges, 2, &report, true, 0, 0) == 7);
        assert(!report.attached && !lost.ecatsCalls && !lost.read32(report.context));
    }
    puts("PASS: actual GPU service tables/CB0 and instruction ECATS, all six UBS widths, >4GiB VA, HUPCF/CFRE with stall/IRQ off, lost HUPCF refused, SID5 retained");
}
'''
    target = ANALYSIS / 'gpu-context-tests'
    target.mkdir(parents=True, exist_ok=True)
    source = target / 'actual-gpu-context.cpp'
    source.write_text(fixture)
    flags = ['-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        output = target / (name + '.o')
        subprocess.run(['clang', '-std=c11', *flags, '-c', str(DEVICE / 'patches/run160/arm-smmu' / (name + '.c')),
                        '-o', str(output)], check=True)
        objects.append(str(output))
    binary = target / 'actual-gpu-context'
    subprocess.run(['clang++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                    '-I' + str(PATCHES), '-I' + str(DEVICE / 'patches/run160'), str(source), *objects, '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
    memory = (DEVICE / 'out/current/run163/build/fairlady/gpu/GmuMemory.cpp').read_text()
    assert 'gpuInputBits = gmuGpuInputBits(report->translation.id2)' in memory
    assert 'gpuTables, &gpuTableResult, true, gpuInputBits)' in memory
    assert 'gpuTables, &gpuTableResult, false, gpuInputBits)' in memory
    assert 'config = {gpuInputBits, 36, gpuTablePhysical' in memory
    assert 'gpuInputBits != gmuGpuInputBits(smmu.read32(0x28))' in memory
    report = dict(actual_gpu_service_tables_and_cb0_ecats_exercised=True,
                  all_six_idr2_ubs_widths_and_out_of_low32_mapping_exercised=True,
                  hupcf_and_fault_reporting_with_stall_and_irq_off_exercised=True,
                  lost_hupcf_refused_before_route_and_sid5_preserved=True,
                  secure_sid2_bank2_route_and_context_preserved=True,
                  production_derivation_commit_rebuild_activation_consistent=True,
                  asan_ubsan_passed=True, fixture_sha256=hashlib.sha256(fixture.encode()).hexdigest(),
                  hardware_tested=False, crash_root_cause_proven=False)
    (ANALYSIS / 'gpu-context-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
