import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
PREVIOUS = DEVICE / 'out/current/run168'
ANALYSIS = DEVICE / 'out/current/run169/analysis'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, text=True)
    if result.returncode:
        print(result.stdout + result.stderr)
        result.check_returncode()
    print(result.stdout, end='', flush=True)
    return dict(command=arguments, stdout=result.stdout, stderr=result.stderr)


def main():
    os.environ.setdefault('TMPDIR', str(DEVICE / 'out'))
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    fixture = ANALYSIS / 'fixture'
    baseline = json.loads((PREVIOUS / 'analysis/source-build.json').read_text())
    for name, expected in baseline['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    gpu = PREVIOUS / 'build/fairlady/gpu'
    shutil.copytree(gpu, fixture, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for path in PATCHES.iterdir():
        if path.suffix in ('.h', '.cpp') and not path.name.endswith('-test.cpp'):
            shutil.copy2(path, fixture / path.name)
    method = runpy.run_path(str(DEVICE / 'patches/run168/gpu-adapter-test.py'))['method']
    legacy = method((gpu / 'GmuBootSeq.h').read_text(), 'static int gmuBootTransfer(')
    (fixture / 'LegacyTransfer.h').write_text('template <class Port>\n' + legacy.replace(
        'gmuBootTransfer(', 'gmuBootTransferPrior(', 1) + '\n')
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    includes = ['-I' + str(fixture), '-I' + str(DEVICE / 'patches/run163/tests'),
                '-I' + str(DEVICE / 'patches/run162/tests/include'),
                '-I' + str(DEVICE / 'patches/run163'), '-I' + str(DEVICE / 'patches/run162'),
                '-I' + str(DEVICE / 'patches/run161'), '-I' + str(DEVICE / 'patches/run107')]
    cpp = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + includes
    tests = {}
    for name in ('probe', 'async', 'raw-transfer', 'queue'):
        executable = ANALYSIS / (name + '-test')
        run(cpp + [str(PATCHES / (name + '-test.cpp')), '-o', str(executable)])
        tests[name] = run([str(executable)])
    method = runpy.run_path(str(DEVICE / 'patches/run165/gpu-adapter-test.py'))['method']
    old = method((gpu / 'GpuExecSeq.h').read_text(), 'struct FairladyGpuExecReport')
    layout = '#include <cstddef>\n#include "GpuExecSeq.h"\n'
    layout += old.replace('struct FairladyGpuExecReport', 'struct PriorGpuExecReport') + ';\n'
    fields = []
    for statement in old[old.index('{') + 1:old.rindex('}')].split(';'):
        for declaration in statement.split(','):
            found = re.search(r'([A-Za-z_][A-Za-z_0-9]*)\s*$', declaration)
            if found:
                fields.append(found.group(1))
    for field in fields:
        layout += f'static_assert(offsetof(FairladyGpuExecReport, {field}) == offsetof(PriorGpuExecReport, {field}));\n'
    layout += 'static_assert(offsetof(FairladyGpuExecReport, asyncFault) >= sizeof(PriorGpuExecReport));\nint main() {}\n'
    source = ANALYSIS / 'layout.cpp'
    source.write_text(layout)
    executable = ANALYSIS / 'layout-test'
    run(cpp + [str(source), '-o', str(executable)])
    tests['layout'] = run([str(executable)])
    implementation = (PATCHES / 'GmuBoot.cpp').read_text()
    notification = method(implementation, 'void notify(')
    fence = method(implementation, 'void fence()')
    barrier_source = ANALYSIS / 'notification.cpp'
    barrier_source.write_text('using uint32_t = __UINT32_TYPE__;\nusing uintptr_t = __UINTPTR_TYPE__;\n'
        + 'struct Window { uintptr_t base;\n' + notification + '\n' + fence + '\n};\n'
        + 'extern "C" void notify(Window *window, unsigned offset, uint32_t value) {window->notify(offset,value);window->fence();}\n')
    assembly = ANALYSIS / 'notification.s'
    run(['clang++', '--target=aarch64-none-elf', '-std=c++17', '-O2', '-S', str(barrier_source), '-o', str(assembly)])
    instructions = assembly.read_text()
    assert re.search(r'dmb\s+oshst', instructions) and re.search(r'dmb\s+osh', instructions)
    assert re.search(r'str\s+w', instructions) and not re.search(r'\bdsb\b', instructions)
    assert 'const bool repaint = !rawDeferred &&' in (PATCHES / 'GpuStart.cpp').read_text()
    publication = runpy.run_path(str(PATCHES / 'publication-test.py'))['main']()
    adapter = runpy.run_path(str(PATCHES / 'gpu-adapter-test.py'))['main']()
    previous = json.loads((PREVIOUS / 'analysis/cp-tests.json').read_text())
    memory = run(previous['frozen_memory_regression']['command'])
    hfi = ANALYSIS / 'hfi-secure-test.cpp'
    hfi.write_bytes((DEVICE / 'patches/run167/hfi-secure-test.cpp').read_bytes())
    executable = ANALYSIS / 'hfi-secure-test'
    run(cpp + [str(hfi), '-o', str(executable)])
    start = run([str(executable)])
    secure = [run(entry['command']) for entry in previous['secure_regressions']]
    zap = [run(entry['command']) for entry in previous['zap_scenarios']]
    plan = run(previous['zap_plan']['command'])
    execution = ANALYSIS / 'gpu-exec-test'
    run(cpp + ['-I' + str(DEVICE.parent / 'NativeAdreno-fairlady/kits/AdrenoPM4'),
        str(DEVICE / 'patches/run167/gpu-exec-test.cpp'), str(DEVICE / 'out/current/run167/analysis/pm4.o'), '-o', str(execution)])
    cp = run([str(execution)])
    reference = DEVICE / 'patches/run168/reference/kgsl_regmap.c'
    assert 'wmb();\n\t\twritel_relaxed(value, region_addr(region, offset));' in reference.read_text()
    assert 'dsb' not in method(reference.read_text(), 'void kgsl_regmap_write(')
    vendor = DEVICE / 'patches/run160/reference/adreno_hfi.h'
    handler = DEVICE / 'patches/run160/reference/adreno_gen8_hwsched_hfi.c'
    assert '#define HFI_IRQ_CM3_FAULT_MASK\t\tBIT(15)' in vendor.read_text()
    assert 'status & HFI_IRQ_CM3_FAULT_MASK' in handler.read_text()
    assert 'Process one debug queue message and return to not delay msgq processing' in handler.read_text()
    report = dict(asan_ubsan_passed=True, actual_fault_probe=tests['probe'],
        actual_transfer_observer=tests['raw-transfer'], actual_async_fault_probe=tests['async'], append_only_report_layout=tests['layout'],
        actual_adapter=adapter, immediate_fault_publication=publication, cm3_fault_precedes_smmu_probe=True,
        continuous_queue_work_is_bounded=True, actual_queue_work_regression=tests['queue'], raw_notification_and_shared_fences_no_dsb=True,
        old_transfer_deadline_cm3_and_debug_starvation_reproduced=True,
        notification_checkpoint_defers_framebuffer_repaint=True,
        actual_arm64_notification_assembly_sha256=digest(assembly),
        raw_pending_capture_no_mmio_or_reset=True, fault_watch_read_only=True,
        frozen_memory_regression=memory, secure_start_512_passed=True, secure_start=start,
        secure_regressions=secure, zap_scenarios=zap, zap_plan=plan, cp_execution_sequence=cp,
        no_stall_resume_permission_or_geometry_changes=True,
        reference=dict(path=str(reference.relative_to(DEVICE)), sha256=digest(reference),
            revision='d447f713d6403f707a2910383495f4ada98cfa4d',
            repository='https://github.com/OnePlusOSS/android_kernel_modules_and_devicetree_oneplus_sm8850'),
        async_fault_references_sha256={str(path.relative_to(DEVICE)): digest(path) for path in (vendor, handler)},
        source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in PATCHES.rglob('*')
            if path.is_file() and '__pycache__' not in path.parts and path.suffix in ('.py', '.cpp', '.c', '.h', '.patch')},
        hardware_tested=False, crash_root_cause_proven=False, gpu_execution_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    return report


if __name__ == '__main__':
    main()
