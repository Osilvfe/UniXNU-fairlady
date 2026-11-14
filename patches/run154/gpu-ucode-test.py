import hashlib
import json
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run154/analysis'


def method(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    ending = opening + 1
    while depth:
        depth += (source[ending] == '{') - (source[ending] == '}')
        ending += 1
    return source[start:ending]


def main():
    current = (PATCHES / 'GmuMemory.cpp').read_text()
    previous = (DEVICE / 'patches/run144/GmuMemory.cpp').read_text()
    fixture = (PATCHES / 'gmu-memory-test.cpp').read_text().split('int main(', 1)[0]
    fixture += '''
#include "GpuExecSeq.h"
#include "GmuHostMemory.h"
struct FairladyGpuFirmware { const char *name; const uint8_t *data; size_t bytes; };
static FairladyGmuServiceMemory serviceMemory;
static uint8_t arena[32 * 1024 * 1024];
static size_t serviceArenaBytes = sizeof(arena);
struct Arena {
    void *getBytesNoCopy() { return arena; }
};
static Arena backing;
static Arena *arenaMemory = &backing;
struct Allocator {
    bool commit(const FairladyGmuServiceMemory &, const FairladyGmuAllocation &) { return true; }
};
static int FairladyGmuAllocate(FairladyGmuMemRequest *request, FairladyGmuServiceReport *, bool bootGpu = false) {
    Allocator allocator;
    return gmuServiceAllocate(allocator, serviceMemory, request, bootGpu);
}
'''
    fixture += method(current, 'static bool gpuOwnBuffer(') + '\n'
    fixture += method(previous, 'static bool gpuOwnBuffer(').replace('gpuOwnBuffer(', 'oldGpuOwnBuffer(', 1) + '\n'
    fixture += '''
static void preparePools() {
    FairladyGmuMemoryPlan plan = {};
    plan.count = 1; plan.bytes = 4096; plan.regions[0] = {0x4000, 4096, 0};
    assert(gmuAddServiceMemory(&plan, &serviceMemory));
}
static FairladyGmuTranslationReport validate(Model &model) {
    ArmSmmu4KResult result;
    const FairladyGmuAllocation unused = {};
    assert(gmuBuildServiceGpuTables(serviceMemory, unused, arenaPhysical,
        tablePhysical, tableData, &result, false));
    ArmSmmu4KRange ranges[gmuServiceCapacity] = {};
    for (unsigned index = 0; index < serviceMemory.count; index++) {
        const auto &entry = serviceMemory.entries[index];
        ranges[index] = {entry.gpuAddress, arenaPhysical + entry.offset, entry.bytes,
            unsigned(ArmSmmu4KRead) | ((entry.flags & 2U) ? unsigned(ArmSmmu4KPrivileged) : 0U) |
            ((entry.flags & 4U) ? unsigned(ArmSmmu4KWrite) : 0U) |
            (entry.executable ? unsigned(ArmSmmu4KExecute) : 0U), 0, 3};
    }
    const ArmSmmu4KConfig config = {32, 36, tablePhysical, gmuServicePageBudget};
    model.put32(0x20, 0x4c017e18); model.requestedStream = 0;
    model.put32(0x804, 0x80000005); model.put32(0xc04, 6); model.put32(0x26000, 1);
    FairladyGmuTranslationReport report;
    assert(!gmuTestTranslations(model, 0x40000, config, result, ranges,
        serviceMemory.count, &report, true, 0));
    assert(report.attached && report.executeTested == 2);
    assert(model.read32(0x804) == 0x80000005 && model.read32(0xc04) == 6);
    return report;
}
int main() {
    uint32_t image[2049] = {};
    for (unsigned index = 1; index < 2049; index++) image[index] = 0x12340000U + index;
    const FairladyGpuFirmware firmware = {"gen80200_sqe.fw",
        reinterpret_cast<const uint8_t *>(image), sizeof(image)};
    preparePools();
    FairladyGpuBuffer sqe, powerup;
    assert(gpuOwnBuffer(0xf0000000U, 8192, true, &sqe, &firmware));
    assert(gpuOwnBuffer(0xf0000002U, 4096, false, &powerup));
    assert(sqe.address == 0x100000 && powerup.address == 0x301000);
    assert(serviceMemory.entries[0].flags == 0x301 && serviceMemory.entries[0].executable);
    assert(serviceMemory.entries[1].flags == 0x307 && !serviceMemory.entries[1].executable);
    for (unsigned index = 0; index < 2048; index++) assert(sqe.host[index] == image[index + 1]);
    Model current;
    const auto qualified = validate(current);
    assert(qualified.tested == 3 && current.instructionCalls == 2);
    bool unprivilegedData = false, unprivilegedCode = false, privilegedData = false;
    for (const auto &write : current.tbuWrites) {
        if (write.first != 0x438) continue;
        unprivilegedData |= write.second == 0x408;
        unprivilegedCode |= write.second == 0x1408;
        privilegedData |= write.second == 0x2408;
    }
    assert(unprivilegedData && unprivilegedCode && privilegedData);
    preparePools();
    FairladyGpuBuffer old;
    assert(oldGpuOwnBuffer(0xf0000000U, 8192, true, &old, &firmware));
    assert(old.address >= 0x80000000 && old.address < 0xf0000000);
    assert(serviceMemory.entries[0].flags == 0x303);
    Model legacy;
    const auto oldQualified = validate(legacy);
    FairladyQtb500State probe;
    assert(!qcomQtb500Begin(legacy, legacy.read32(0x20), oldQualified.bank, &probe, 0));
    assert(qcomQtb500Translate(legacy, old.address, &probe, true, false) == 9);
    assert(qcomQtb500Finish(legacy, &probe, true));
    puts("PASS: actual GPU ucode allocator RO/unprivileged executable, privileged RW/NX powerup, real SID0 instruction ECATS; Run144 AP00/10 fetch refusal reproduced; SID5 unchanged");
}
'''
    target = ANALYSIS / 'gpu-ucode'
    target.mkdir(parents=True, exist_ok=True)
    path = target / 'actual-gpu-ucode.cpp'
    path.write_text(fixture)
    flags = ['-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all']
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        output = target / (name + '.o')
        subprocess.run(['clang', '-std=c11', *flags, '-c', str(PATCHES / 'arm-smmu' / (name + '.c')),
                        '-o', str(output)], check=True)
        objects.append(str(output))
    binary = target / 'actual-gpu-ucode'
    subprocess.run(['clang++', '-std=c++17', *flags, '-Wall', '-Wextra', '-Werror',
                    '-I' + str(PATCHES), str(path), *objects, '-o', str(binary)], check=True)
    result = subprocess.check_output([str(binary)], text=True)
    report = dict(actual_gpu_own_buffer_compiled=True,
                  old_privileged_only_mapping_rejected_for_unprivileged_fetch=True,
                  gpu_ucode_readonly_executable_both_privilege_levels=True,
                  gpu_powerup_privileged_writable_noexecute_preserved=True,
                  actual_sid0_unprivileged_data_and_instruction_ecats=True,
                  sid5_unchanged=True, asan_ubsan_passed=True,
                  fixture_sha256=hashlib.sha256(fixture.encode()).hexdigest(),
                  output=result.strip(), hardware_tested=False)
    (ANALYSIS / 'gpu-ucode-test.json').write_text(json.dumps(report, indent=2) + '\n')
    print(result, end='')
    return report


if __name__ == '__main__':
    main()
