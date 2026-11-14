import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run154/analysis'


def main():
    fixture = (PATCHES / 'gmu-memory-test.cpp').read_text().split('int main(', 1)[0]
    fixture += r'''
struct Backing {
    unsigned commits = 0;
    bool commit(const FairladyGmuServiceMemory &memory, const FairladyGmuAllocation &entry) {
        commits++;
        ArmSmmu4KResult result;
        return gmuBuildServiceGpuTables(memory, entry, arenaPhysical, tablePhysical, tableData, &result, true, 48);
    }
};
static FairladyGmuServiceMemory pools() {
    FairladyGmuMemoryPlan plan = {};
    plan.count = 1; plan.bytes = 4096; plan.regions[0] = {0x4000, 4096, 0};
    FairladyGmuServiceMemory memory;
    assert(gmuAddServiceMemory(&plan, &memory));
    return memory;
}
int main() {
    Backing backing;
    auto memory = pools();
    FairladyGmuMemRequest shared = {0, 0x305, 0, 0, 7, 0, 4096, 0};
    assert(!gmuServiceAllocate(backing, memory, &shared));
    assert(shared.gpuAddress >= 0x80000000 && shared.gpuAddress < 0xf0000000);
    const uint64_t expected[] = {0x100000, 0x180000, 0x301000, 0x302000, 0x200000, 0x300000};
    const uint32_t flags[] = {0x301, 0x301, 0x307, 0x307, 0x305, 0x305};
    for (unsigned index = 0; index < 6; index++) {
        const uint32_t handle = 0xf0000000U + index;
        const uint32_t bytes = index == 4 ? 16384 : 4096;
        FairladyGmuMemRequest request = {0, flags[index], 0, 0, handle, 0, bytes, 0};
        assert(!gmuServiceAllocate(backing, memory, &request, true));
        assert(request.gpuAddress == expected[index] && !request.gmuAddress);
        assert(memory.entries[index + 1].gpuAddress == expected[index]);
        memory.entries[index + 1].executable = index < 2;
        const unsigned commits = backing.commits;
        assert(!gmuServiceAllocate(backing, memory, &request, true) && backing.commits == commits);
    }
    assert(shared.gpuAddress == memory.entries[0].gpuAddress && memory.count == 7);
    const FairladyGmuAllocation unused = {};
    ArmSmmu4KResult tables;
    assert(gmuBuildServiceGpuTables(memory, unused, arenaPhysical, tablePhysical, tableData, &tables, false, 48));
    ArmSmmu4KRange ranges[7];
    for (unsigned index = 0; index < 7; index++) {
        const auto &entry = memory.entries[index];
        ranges[index] = {entry.gpuAddress, arenaPhysical + entry.offset, entry.bytes,
            unsigned(ArmSmmu4KRead) | ((entry.flags & 2U) ? unsigned(ArmSmmu4KPrivileged) : 0U) |
            ((entry.flags & 4U) ? unsigned(ArmSmmu4KWrite) : 0U) |
            (entry.executable ? unsigned(ArmSmmu4KExecute) : 0U), 0, 3};
    }
    for (unsigned index = 1; index < 7; index++) {
        const auto entry = ranges[index]; unsigned position = index;
        while (position && ranges[position - 1].iova > entry.iova) { ranges[position] = ranges[position - 1]; position--; }
        ranges[position] = entry;
    }
    Model model;
    model.put32(0x20, 0x4c017e18); model.put32(0x800, 0); model.requestedStream = 0;
    model.put32(0x804, 0x80000005); model.put32(0xc04, 6); model.put32(0x26000, 1);
    FairladyGmuTranslationReport report;
    const ArmSmmu4KConfig config = {48, 36, tablePhysical, gmuServicePageBudget};
    assert(!gmuTestTranslations(model, 0x40000, config, tables, ranges, 7, &report, true, 0, 0));
    assert(report.tested == 10 && report.executeTested == 2 && report.bank == 0 && report.attached);
    assert(model.read32(0x804) == 0x80000005 && model.read32(0xc04) == 6);
    for (unsigned failure = 0; failure < 6; failure++) {
        auto rejected = pools(); Backing guard;
        FairladyGmuMemRequest request = {0, 0x301, 0, 0, 0xf0000000, 0, 4096, 0};
        if (failure == 0) request.gmuHandle = 99;
        if (failure == 1) request.kind = 1;
        if (failure == 2) request.flags |= 8;
        if (failure == 3) request.size = 0x80001;
        if (failure == 4) request.align = 21;
        if (failure == 5) {
            rejected.count = 1;
            rejected.entries[0] = {0x301, 0, 77, 4096, 0, 0, 4096, 0, 0x100000, false};
        }
        const unsigned count = rejected.count;
        assert(gmuServiceAllocate(guard, rejected, &request, true));
        assert(!guard.commits && rejected.count == count && !rejected.bytes);
    }
    assert(!gmuGpuBootRegion(1).address);
    puts("PASS: six independent native bootstrap VAs, real backing/PTEs/CB0 instruction ECATS, high HFI VA retained, idempotency/slot/permission/alignment/collision refusal before commit, SID5 retained");
}
'''
    target = ANALYSIS / 'bootstrap-va-tests'
    target.mkdir(parents=True, exist_ok=True)
    source = target / 'actual-bootstrap-va.cpp'
    source.write_text(fixture)
    flags = ['-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        output = target / (name + '.o')
        subprocess.run(['clang', '-std=c11', *flags, '-c', str(PATCHES / 'arm-smmu' / (name + '.c')),
                        '-o', str(output)], check=True)
        objects.append(str(output))
    binary = target / 'actual-bootstrap-va'
    subprocess.run(['clang++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                    '-I' + str(PATCHES), str(source), *objects, '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
    report = dict(actual_allocator_tables_and_cb0_ecats_exercised=True,
                  six_native_bootstrap_iovas_independent_of_shared_service_offsets=True,
                  actual_backing_permissions_and_hfi_gpu_va_preserved=True,
                  invalid_slot_kind_import_size_alignment_and_collision_refused_before_commit=True,
                  sid5_preserved=True, asan_ubsan_passed=True,
                  fixture_sha256=hashlib.sha256(fixture.encode()).hexdigest(), hardware_tested=False,
                  crash_root_cause_proven=False)
    (ANALYSIS / 'bootstrap-va-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
