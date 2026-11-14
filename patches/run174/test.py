import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import xml.etree.ElementTree as ET


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run174'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run173'
REFERENCE = CURRENT / 'reference'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def method(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    depth = 1
    ending = opening + 1
    while depth:
        depth += (source[ending] == '{') - (source[ending] == '}')
        ending += 1
    return source[start:ending]


def run(arguments):
    result = subprocess.run(arguments, capture_output=True, text=True, timeout=120)
    if result.returncode:
        print(result.stdout + result.stderr, flush=True)
        result.check_returncode()
    return dict(command=arguments, stdout=result.stdout, stderr=result.stderr)


def reference_check():
    devices = (REFERENCE / 'freedreno_devices.py').read_text()
    gen2 = devices.split('a8xx_gen2 = GPUProps(', 1)[1].split('\nadd_gpus(', 1)[0]
    model = devices.split('GPUId(chip_id=0xffff44050A31,', 1)[1].split('\n    ))', 1)[0]
    assert 'num_ccu = 6' in model and 'num_slices = 3' in model and 'a8xx_gen2' in model
    fields = {}
    for key in ('sysmem_vpc_bv_pos_buf_size', 'sysmem_vpc_attr_buf_size', 'sysmem_vpc_pos_buf_size',
                'sysmem_per_ccu_color_cache_size', 'sysmem_per_ccu_depth_cache_size'):
        match = re.search(key + r'\s*=\s*(\d+)(?:\s*\*\s*(\d+))?', gen2)
        fields[key] = int(match.group(1)) * int(match.group(2) or 1)
    offset = 18432 * 1024
    for key in fields:
        offset -= 6 * fields[key]
        if key == 'sysmem_per_ccu_color_cache_size': color = offset
    depth = offset
    expected = (depth >> 12) << 16 | (color >> 12) | 3 << 30
    assert depth == 0xed0000 and color == 0xff0000 and expected == 0xced00ff0
    assert 'CCUColorCacheFraction.THREE_QUARTER.value' in gen2
    root = ET.fromstring((REFERENCE / 'a6xx.xml').read_bytes())
    nodes = list(root.iter())
    registers = {'GRAS_A2D_BLT_CNTL': 0x8500, 'GRAS_A2D_DEST_TL': 0x8505,
        'RB_CCU_CACHE_CNTL': 0x88e5, 'RB_A2D_BLT_CNTL': 0x8c00, 'RB_A2D_PIXEL_CNTL': 0x8c01,
        'RB_A2D_DEST_BUFFER_INFO': 0x8c17, 'RB_A2D_CLEAR_COLOR_DW0': 0x8c2c,
        'SP_A2D_OUTPUT_INFO': 0xa9bf, 'TPL1_A2D_BLT_CNTL': 0xb2d2}
    for name, address in registers.items():
        assert any(node.attrib.get('name') == name and int(node.attrib.get('offset', '-1'), 0) == address
                   for node in nodes), name
    assert any(node.attrib.get('name') == 'CCU_CACHE_SIZE_THREE_QUARTER' and
               node.attrib.get('value') == '0x3' for node in nodes)
    header = (PATCHES / 'GpuBlitSeq.h').read_text()
    assert f'gpuBlitCcu = 0x{expected:08x}U' in header
    return dict(mesa_revision='dcc51bad2014f2ed48be75333cd9480f18e8e592',
                a840_gen2_ccu_count=6, gmem_bytes=18432 * 1024,
                color_offset=color, depth_offset=depth, ccu_register=expected,
                register_offsets_checked=len(registers))


def main():
    if (CURRENT / 'build/fairlady/kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite published Run174 test reports')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    os.environ['TMPDIR'] = str(CURRENT)
    reference = reference_check()
    fixture = ANALYSIS / 'fixture'
    shutil.copytree(PREVIOUS / 'build/fairlady/gpu', fixture, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for path in PATCHES.iterdir():
        if path.suffix in ('.cpp', '.h') and not path.name.endswith('-test.cpp'):
            shutil.copy2(path, fixture / path.name)
    implementation = (PATCHES / 'GmuBoot.cpp').read_text()
    port = '\n'.join(method(implementation, marker) for marker in
                     ('bool gpuCommand(', 'bool gpuIdle()', 'void captureGpu('))
    api = '\n'.join(method(implementation, marker) for marker in
                    ('IOReturn FairladyGpuSubmitNext(', 'IOReturn FairladyGpuBlitNext('))
    (ANALYSIS / 'SubmitPort.inc').write_text(port + '\n')
    (ANALYSIS / 'SubmitApi.inc').write_text(api + '\n')
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    cpp = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + [
        '-I' + str(fixture), '-I' + str(ANALYSIS), '-I' + str(DEVICE / 'patches/run162/tests/include')]
    pm4 = ANALYSIS / 'AdrenoPM4.o'
    run(['clang', '-std=c11'] + flags + ['-c', str(fixture / 'AdrenoPM4.c'), '-o', str(pm4)])
    target = ANALYSIS / 'submit-test'
    run(cpp + [str(PATCHES / 'submit-test.cpp'), str(pm4), '-o', str(target)])
    result = run([str(target)])
    print(result['stdout'], end='', flush=True)
    execute = ANALYSIS / 'gpu-exec-test'
    run(cpp + [str(DEVICE / 'patches/run156/gpu-exec-test.cpp'), str(pm4), '-o', str(execute)])
    execute_result = run([str(execute)])
    preserved = ('GmuMemory.cpp', 'GpuSecureMemory.cpp', 'GpuFaultProbe.h', 'GpuAsyncFault.h',
                 'GmuBootSeq.h', 'GpuRegisterProfile.h', 'GpuMmio.h', 'GpuSecurePlatform.h')
    for name in preserved:
        assert digest(fixture / name) == digest(PREVIOUS / 'build/fairlady/gpu' / name), name
    previous_tests = PREVIOUS / 'analysis/cp-tests.json'
    prior = json.loads(previous_tests.read_text())
    assert prior['asan_ubsan_passed'] and len(prior['actual_secure_scenarios']) == 33
    covered = [PATCHES / name for name in ('GpuBlitSeq.h', 'GpuSubmitSeq.h', 'GpuExecSeq.h',
        'GmuBoot.cpp', 'GpuStart.cpp', 'GmuBoot.h', 'submit-test.cpp')]
    covered += [path for path in REFERENCE.iterdir() if path.is_file()]
    report = dict(asan_ubsan_passed=True, actual_submission_adapter=result,
        simulated_firmware_not_hardware=True, submitted_distinct_slots=8, offscreen_rounds=4,
        validated_pixels=4096, exact_owned_command_policy=True, reentrant_submission_refused=True,
        cpu_never_writes_target_pixels_or_nonzero_completion=True, pending_failure_no_reset=True,
        immutable_first_failure=True, bounded_raw_idle_and_completion_waits=True,
        actual_boot_sequence_current_headers=execute_result, reference_check=reference,
        preserved_run173_modules=list(preserved), previous_secure_regressions_not_rerun=True,
        previous_test_report_sha256=digest(previous_tests),
        tested_source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in covered},
        hardware_tested=False, gpu_rendering_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(serial=8, offscreen_rounds=4, ccu=hex(reference['ccu_register']),
                         hardware_tested=False)), flush=True)
    return report


if __name__ == '__main__':
    main()
