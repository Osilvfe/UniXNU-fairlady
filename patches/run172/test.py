import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess

DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run172/analysis'
PREVIOUS = DEVICE / 'out/current/run171'


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, text=True, timeout=120)
    if result.returncode:
        print(result.stdout + result.stderr)
        result.check_returncode()
    return dict(command=arguments, stdout=result.stdout, stderr=result.stderr)


def main():
    os.environ.setdefault('TMPDIR', str(DEVICE / 'out'))
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    fixture = ANALYSIS / 'fixture'
    shutil.copytree(PREVIOUS / 'build/fairlady/gpu', fixture, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for path in PATCHES.iterdir():
        if path.suffix in ('.cpp', '.h') and not path.name.endswith('-test.cpp'):
            shutil.copy2(path, fixture / path.name)
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    cpp = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + [
        '-I' + str(fixture), '-I' + str(DEVICE / 'patches/run162/tests/include')]
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        target = ANALYSIS / (name + '.o')
        run(['clang', '-std=c11'] + flags + ['-c', str(fixture / 'arm-smmu' / (name + '.c')), '-o', str(target)])
        objects.append(str(target))
    method = runpy.run_path(str(DEVICE / 'patches/run169/gpu-adapter-test.py'))['method']
    source = (DEVICE / 'out/current/run170/analysis/actual-memory.cpp').read_text()
    memory = (PATCHES / 'GmuMemory.cpp').read_text()
    for marker in ('bool FairladyGpuActivateMemory(',):
        source = source.replace(method(source, marker), method(memory, marker), 1)
    source = source.replace('static bool gpuTablesActive, failLower;',
        'static bool gpuTablesActive, failLower; static FairladyGmuTranslationReport gpuLpacTranslation; static unsigned gpuLpacReportReady;')
    source = source.replace('bool instructionFault = false;', 'bool instructionFault = false, lpacFault = false, dropShareability = false;')
    source = source.replace('assert(tbu[0x430 / 8] == requestedStream &&',
        'requestedStream = unsigned(tbu[0x430 / 8]); assert((requestedStream == 0 || requestedStream == 1) &&')
    source = source.replace('bank = read32(0xc00 + slot * 4);', 'bank = read32(0xc00 + slot * 4) & 255U;')
    source = source.replace('ecatsFault || (instructionFault && instruction)',
        'ecatsFault || (instructionFault && instruction) || (lpacFault && requestedStream == 1)')
    source = source.replace('writes.emplace_back(offset, value);\n        if (dropHupcf',
        'writes.emplace_back(offset, value);\n        if (dropShareability && offset >= 0xc00 && offset < 0xc80) value &= ~0x300U;\n        if (dropHupcf')
    source = source.replace('smmu.put32(0x80c, 0x80000001);\n    smmu.put32(0xc0c, 1);',
        'smmu.put32(0x80c, 0); smmu.put32(0xc0c, 0); smmu.put32(0x21000, 0); gpuLpacReportReady = 0;')
    source = source.replace('assert(smmu.read32(0x80c) == 0x80000001 && smmu.read32(0xc0c) == 1);',
        '''assert(smmu.read32(0x80c) == 0x80000001 && smmu.read32(0xc0c) == 0x301);
        assert(memory.lpac.attached && memory.lpac.bank == 1 && memory.lpac.context == 0x21000);
        assert(memory.lpac.tested == memory.translation.tested && memory.lpac.executeTested == memory.translation.executeTested);
        assert(smmu.read64(0x21020) == (lowerPhysical | (UINT64_C(0x101) << 48)));
        assert(smmu.read64(0x21028) == (tablePhysical | (UINT64_C(0x101) << 48)));
        assert(smmu.read32(0x20000) == smmu.read32(0x21000));
        assert(smmu.read32(0xc00) == 0x300 && gpuLpacReportReady && gpuLpacTranslation.attached);''')
    marker = '    puts("PASS: actual allocator/'
    at = source.index(marker)
    source = source[:at] + '''
    for (unsigned failure = 0; failure < 7; failure++) {
        reset(5);
        FairladyGpuBootMemory rejected = {};
        assert(FairladyGpuPrepareMemory(&rejected));
        if (failure == 0) { smmu.put32(0x80c, 0x80000001); smmu.put32(0xc0c, 0x304); }
        if (failure == 1) smmu.put32(0x21000, 1);
        if (failure == 2) { smmu.put32(0x21000, 0); smmu.put32(0x24000, 1); smmu.registers[0x24020 / 8] = UINT64_C(0x101) << 48; }
        if (failure == 3) smmu.lpacFault = true;
        if (failure == 4) smmu.dropShareability = true;
        if (failure == 5) { smmu.put32(0x80c, 0x80000007); smmu.put32(0xc0c, 0x301); }
        if (failure == 6) { smmu.put32(0x80c, 0x80010000); smmu.put32(0xc0c, 0x304); }
        assert(!FairladyGpuActivateMemory(&rejected) && !rejected.lpac.attached);
        if (failure != 4 && failure != 6) assert(rejected.translation.attached && rejected.lpac.result);
        if (failure == 0) assert(smmu.read32(0x80c) == 0x80000001 && smmu.read32(0xc0c) == 0x304);
        if (failure == 1) assert(smmu.read32(0x21000) == 1);
        for (const auto &write : smmu.writes) {
            if (write.first >= 0xc00 && write.first < 0xc80) assert((write.second & 0x300U) == 0x300U || !write.second || failure == 4);
        }
    }
    puts("PASS: actual frozen GPU graph and dedicated SID1/CB1 full data/instruction translations, separate ASID, shared immutable TTBRs, NSH routes, busy/foreign/alias/fault/shareability refusal");
}
'''
    target = ANALYSIS / 'actual-memory.cpp'
    target.write_text(source)
    executable = ANALYSIS / 'actual-memory'
    run(cpp + [str(target)] + objects + ['-o', str(executable)])
    firmware = DEVICE / 'out/inputs/gpu-firmware/21H461'
    memory_result = run([str(executable), str(firmware / 'gen80200_sqe.fw'), str(firmware / 'gen80200_aqe.fw')])
    secure_source = (DEVICE / 'patches/run170/secure-backend-test.cpp').read_text().replace(
        'offset == 0xc0c && value == 2)', 'offset == 0xc0c && value == 0x302)')
    secure_path = ANALYSIS / 'secure-backend-test.cpp'
    secure_path.write_text(secure_source)
    secure = ANALYSIS / 'secure-backend-test'
    run(cpp + [str(secure_path)] + objects + ['-o', str(secure)])
    prior = json.loads((DEVICE / 'out/current/run170/analysis/cp-tests.json').read_text())
    scenarios = [run([str(secure), entry['command'][-1]]) for entry in prior['secure_regressions']]
    probe = ANALYSIS / 'probe-test'
    run(cpp + [str(PATCHES / 'probe-test.cpp'), '-o', str(probe)])
    probe_result = run([str(probe)])
    queue_source = '#include "GmuBootSeq.h"\n#include "GpuExecSeq.h"\n'
    queue_source += (PATCHES / 'probe-test.cpp').read_text().split('struct Registers')[0]
    queue_source += method((PATCHES / 'probe-test.cpp').read_text(), 'struct Registers') + ';\n'
    queue_source += '''
static struct { bool hostRing; } bootInput;
static bool FairladyGpuSecureReady() { return true; }
static unsigned FairladyGpuSecureBindings() { return 1; }
struct Port {
    Registers smmu;
    FairladyGpuFaultWatch faultWatch = {};
    unsigned context = 0x34000;
    bool rawInFlight = false, apPending = false, apStarted = false;
    bool gpuAccessReady() { return true; }
    bool secureWindowReady() { return true; }
'''
    queue_source += method((PATCHES / 'GmuBoot.cpp').read_text(), 'bool startGpuQueue(') + '\n};\n'
    queue_source += '''
int main() {
    FairladyGpuBootMemory memory = {}; FairladyGpuExecReport state = {};
    Port port;
    memory.frozen = memory.translation.attached = 1; memory.translation.context = 0x20000;
    memory.lpac.attached = 1; memory.lpac.bank = 1; memory.lpac.context = 0x21000;
    memory.lpac.total = memory.lpac.tested = memory.lpac.executeTotal = memory.lpac.executeTested = 1;
    assert(port.startGpuQueue(memory, state) && port.faultWatch.ready);
    for (unsigned invalid = 0; invalid < 7; invalid++) {
        auto copy = memory; Port rejected;
        if (invalid == 0) copy.lpac.attached = 0;
        if (invalid == 1) copy.lpac.bank = 0;
        if (invalid == 2) copy.lpac.tested = 0;
        if (invalid == 3) copy.lpac.executeTested = 0;
        if (invalid == 4) copy.lpac.executeTotal = 0;
        if (invalid == 5) copy.lpac.context = 0x22000;
        if (invalid == 6) rejected.smmu.values[0xc0c] = 1;
        assert(!rejected.startGpuQueue(copy, state));
    }
    puts("PASS: production RAW gate requires SID1/CB1 data/instruction translations and real NSH routes before CP");
}
'''
    queue_path = ANALYSIS / 'queue-gate.cpp'
    queue_path.write_text(queue_source)
    queue = ANALYSIS / 'queue-gate'
    run(cpp + [str(queue_path), '-o', str(queue)])
    queue_result = run([str(queue)])
    instruction_test = runpy.run_path(str(DEVICE / 'patches/run171/test.py'))['instructions']
    instruction_test.__globals__.update(PATCHES=PATCHES, ANALYSIS=ANALYSIS)
    instruction_result = instruction_test()
    frozen = {name: run(prior[name]['command']) for name in ('actual_transfer_observer',
        'actual_async_fault_probe', 'actual_queue_work_regression', 'secure_start', 'zap_plan', 'cp_execution_sequence')}
    zap = [run(entry['command']) for entry in prior['zap_scenarios']]
    reference = DEVICE / 'out/reference/unixnu-oneplus13t-shad0w'
    reference_files = [reference / 'Adreno830' / name for name in ('A830Cp.cpp', 'A830Smmu.cpp',
        'A830Regs.h', 'README.md', 'docs/ARCHITECTURE.md', 'docs/PROGRESS.md')]
    reference_files += [DEVICE / 'patches/run161/reference' / name for name in ('arm-smmu.c', 'arm-smmu.h')]
    report = dict(asan_ubsan_passed=True, actual_memory=memory_result, actual_secure_scenarios=scenarios,
                  actual_four_stream_watch=probe_result, actual_raw_gate=queue_result,
                  mmio_instructions=instruction_result, frozen_regressions=frozen, frozen_zap=zap,
                  reference_revision=subprocess.check_output(['git', '-C', str(reference), 'rev-parse', 'HEAD'], text=True).strip(),
                  reference_sha256={str(path.relative_to(DEVICE)): hashlib.sha256(path.read_bytes()).hexdigest() for path in reference_files},
                  lpac_context_is_native_sm8850_bank1_not_a830_cb0=True,
                  lpac_execution_queue_disabled=True, hardware_tested=False,
                  crash_root_cause_proven=False, gpu_execution_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(memory='passed', secure_scenarios=len(scenarios), four_stream_fault_watch='passed',
                          reference=report['reference_revision'], hardware_tested=False)))
    return report


if __name__ == '__main__':
    main()
