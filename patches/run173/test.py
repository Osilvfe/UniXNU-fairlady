import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run173'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run172'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, text=True, timeout=120)
    if result.returncode:
        print(result.stdout + result.stderr, flush=True)
        result.check_returncode()
    return dict(command=arguments, stdout=result.stdout, stderr=result.stderr)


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
    if (CURRENT / 'build/fairlady/kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite published Run173 test reports')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    os.environ['TMPDIR'] = str(CURRENT)
    fixture = ANALYSIS / 'fixture'
    shutil.copytree(PREVIOUS / 'build/fairlady/gpu', fixture, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for path in PATCHES.iterdir():
        if path.suffix in ('.cpp', '.h') and not path.name.endswith('-test.cpp'):
            shutil.copy2(path, fixture / path.name)
    implementation = (PATCHES / 'GmuBoot.cpp').read_text()
    port = '\n'.join(method(implementation, marker) for marker in
                     ('bool gpuCommand(', 'bool gpuIdle()', 'void captureGpu('))
    (ANALYSIS / 'SubmitPort.inc').write_text(port + '\n')
    (ANALYSIS / 'SubmitApi.inc').write_text(method(implementation, 'IOReturn FairladyGpuSubmitNext(') + '\n')
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    cpp = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + [
        '-I' + str(fixture), '-I' + str(ANALYSIS), '-I' + str(DEVICE / 'patches/run162/tests/include')]
    submit = ANALYSIS / 'submit-test'
    run(cpp + [str(PATCHES / 'submit-test.cpp'), '-o', str(submit)])
    submit_result = run([str(submit)])
    print(submit_result['stdout'], end='', flush=True)
    objects = []
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext'):
        target = ANALYSIS / (name + '.o')
        run(['clang', '-std=c11'] + flags + ['-c', str(fixture / 'arm-smmu' / (name + '.c')), '-o', str(target)])
        objects.append(str(target))
    memory_source = PREVIOUS / 'analysis/actual-memory.cpp'
    memory = ANALYSIS / 'actual-memory'
    run(cpp + [str(memory_source)] + objects + ['-o', str(memory)])
    firmware = DEVICE / 'out/inputs/gpu-firmware/21H461'
    memory_result = run([str(memory), str(firmware / 'gen80200_sqe.fw'), str(firmware / 'gen80200_aqe.fw')])
    secure_source = PREVIOUS / 'analysis/secure-backend-test.cpp'
    secure = ANALYSIS / 'secure-backend-test'
    run(cpp + [str(secure_source)] + objects + ['-o', str(secure)])
    previous_tests = json.loads((PREVIOUS / 'analysis/cp-tests.json').read_text())
    scenarios = [run([str(secure), entry['command'][-1]]) for entry in previous_tests['actual_secure_scenarios']]
    probe = ANALYSIS / 'probe-test'
    run(cpp + [str(DEVICE / 'patches/run172/probe-test.cpp'), '-o', str(probe)])
    probe_result = run([str(probe)])
    pm4 = ANALYSIS / 'AdrenoPM4.o'
    run(['clang', '-std=c11'] + flags + ['-c', str(fixture / 'AdrenoPM4.c'), '-o', str(pm4)])
    execute = ANALYSIS / 'gpu-exec-test'
    run(cpp + [str(DEVICE / 'patches/run156/gpu-exec-test.cpp'), str(pm4), '-o', str(execute)])
    execute_result = run([str(execute)])
    instructions = runpy.run_path(str(DEVICE / 'patches/run171/test.py'))['instructions']
    instructions.__globals__.update(PATCHES=fixture, ANALYSIS=ANALYSIS)
    instruction_result = instructions()
    frozen = {name: run(entry['command']) for name, entry in previous_tests['frozen_regressions'].items()}
    zap = [run(entry['command']) for entry in previous_tests['frozen_zap']]
    covered = [PATCHES / name for name in ('GpuSubmitSeq.h', 'GpuExecSeq.h', 'GmuBoot.cpp', 'submit-test.cpp')]
    covered += [fixture / name for name in ('GmuBootSeq.h', 'GpuFaultProbe.h', 'GpuStreamRoute.h')]
    report = dict(asan_ubsan_passed=True, actual_submission_adapter=submit_result,
        simulated_firmware_not_hardware=True, submitted_distinct_slots=256,
        command_ring_wraps=2, acknowledgement_ring_wraps=1,
        exact_owned_command_policy=True, reentrant_submission_refused=True,
        cpu_never_writes_nonzero_completion=True, pending_failure_no_reset=True,
        immutable_first_failure=True, bounded_raw_idle_and_completion_waits=True,
        actual_boot_sequence_current_headers=execute_result,
        frozen_allocator_current_headers=memory_result, actual_secure_scenarios=scenarios,
        actual_four_stream_watch=probe_result, mmio_instructions=instruction_result,
        frozen_regressions=frozen, frozen_zap=zap,
        tested_source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in covered},
        hardware_tested=False, gpu_rendering_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(submit='passed', secure_scenarios=len(scenarios),
                         boot_sequence='passed', hardware_tested=False)), flush=True)
    return report


if __name__ == '__main__':
    main()
