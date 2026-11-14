import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import struct
import unicorn
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_SP, UC_ARM_REG_LR, UC_ARM_REG_PC
import shutil
import subprocess
import xml.etree.ElementTree as ET


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run180'
ANALYSIS = CURRENT / 'analysis'
PREVIOUS = DEVICE / 'out/current/run179'
REFERENCE = DEVICE / 'out/current/run174/reference'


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
    header = (PREVIOUS / 'build/fairlady/gpu/GpuBlitSeq.h').read_text()
    assert f'gpuBlitCcu = 0x{expected:08x}U' in header
    return dict(mesa_revision='dcc51bad2014f2ed48be75333cd9480f18e8e592',
                a840_gen2_ccu_count=6, gmem_bytes=18432 * 1024,
                color_offset=color, depth_offset=depth, ccu_register=expected,
                register_offsets_checked=len(registers))


def firmware_raw_limit():
    module = runpy.run_path(str(DEVICE / 'scripts/audit-fairlady-cp-first-fetch.py'))
    image = (DEVICE / 'out/inputs/gpu-firmware/21H461/gen80200_gmu.bin').read_bytes()
    assert hashlib.sha256(image).hexdigest() == module['FIRMWARE_SHA256']
    code = module['code_segment'](image)
    module['validate_windows'](code)
    results = []
    for words in (3, 5, 17, 30, 31, 32, 33, 46, 255):
        emulator = unicorn.Uc(unicorn.UC_ARCH_ARM, unicorn.UC_MODE_THUMB)
        emulator.mem_map(0x4000, 0x20000)
        emulator.mem_write(0x4000, code)
        emulator.mem_map(0x30000, 4096)
        emulator.mem_map(0x320000, 0x20000)
        emulator.mem_map(0x20000000, 0x20000)
        packet = struct.pack('<I', (words << 8) | 131) + b'X' * (words * 4 - 4)
        emulator.mem_write(0x20010000, packet)
        emulator.reg_write(UC_ARM_REG_R0, 0x20010000)
        emulator.reg_write(UC_ARM_REG_SP, 0x2001f000)
        emulator.reg_write(UC_ARM_REG_LR, 0x30001)
        copies = []
        def hook(machine, address, size, data):
            if address == 0x30000:
                machine.emu_stop()
            if address == 0x41f8:
                target = machine.reg_read(UC_ARM_REG_R0)
                source = machine.reg_read(UC_ARM_REG_R1)
                count = machine.reg_read(UC_ARM_REG_R2)
                machine.mem_write(target, bytes(machine.mem_read(source, count)))
                copies.append(count)
                machine.reg_write(UC_ARM_REG_PC, machine.reg_read(UC_ARM_REG_LR))
        emulator.hook_add(unicorn.UC_HOOK_CODE, hook)
        emulator.emu_start(0x8de5, 0, timeout=1000000, count=2000)
        status = emulator.reg_read(UC_ARM_REG_R0)
        assert status == (0 if words <= 32 else 3), (words, status)
        assert copies == ([words * 4] if words <= 32 else []), (words, copies)
        assert emulator.reg_read(UC_ARM_REG_PC) == 0x30000
        results.append(dict(words=words, firmware_return=status, copied_bytes=sum(copies)))
    return dict(firmware_sha256=module['FIRMWARE_SHA256'], handler=0x8de4,
                max_hfi_words=32, cases=results, actual_thumb_executed=True,
                memcpy_only_stubbed=True, phone_operated=False)


def main():
    if (CURRENT / 'build/fairlady/kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite published Run180 test reports')
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    os.environ['TMPDIR'] = str(CURRENT)
    reference = reference_check()
    policy_audit = runpy.run_path(str(PATCHES / 'audit-exec.py'))['main']()
    firmware_limit = firmware_raw_limit()
    fixture = ANALYSIS / 'fixture'
    shutil.copytree(PREVIOUS / 'build/fairlady/gpu', fixture, dirs_exist_ok=True,
                    ignore=shutil.ignore_patterns('*.o', '*.a', '__pycache__'))
    for path in PATCHES.rglob('*'):
        if path.suffix in ('.cpp', '.c', '.h') and not path.name.endswith('-test.cpp'):
            destination = fixture / path.relative_to(PATCHES)
            destination.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(path, destination)
    implementation = (PATCHES / 'GmuBoot.cpp').read_text()
    port = '\n'.join(method(implementation, marker) for marker in
                     ('bool gpuCommand(', 'bool gpuIdle()', 'void captureGpu('))
    api = '\n'.join(method(implementation, marker) for marker in
                    ('IOReturn FairladyGpuSubmitNext(', 'IOReturn FairladyGpuBlitNext(', 'IOReturn FairladyGpuVmTest('))
    (ANALYSIS / 'SubmitPort.inc').write_text(port + '\n')
    (ANALYSIS / 'SubmitApi.inc').write_text(api + '\n')
    flags = ['-g', '-O1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-fno-omit-frame-pointer']
    launch_source = (PATCHES / 'GpuProbeLaunch.c').read_text()
    (ANALYSIS / 'ProbeLaunch.inc').write_text(re.sub(r'^#include[^\n]*\n', '', launch_source, flags=re.M))
    launch_target = ANALYSIS / 'probe-launch-test'
    run(['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags +
        ['-I' + str(PATCHES), '-I' + str(ANALYSIS), str(PATCHES / 'probe-launch-test.cpp'), '-lcrypto', '-o', str(launch_target)])
    launch_result = run([str(launch_target)])
    print(launch_result['stdout'], end='', flush=True)
    console_fixture = ANALYSIS / 'panic-fixture'
    console_fixture.mkdir(exist_ok=True)
    console_source = console_fixture / 'BootProgress.c'
    shutil.copy2(PREVIOUS / 'build/fairlady/boot-progress/BootProgress.c', console_source)
    for header in (PREVIOUS / 'build/fairlady/boot-progress').glob('*.h'):
        shutil.copy2(header, console_fixture / header.name)
    run(['git', 'apply', '--directory=' + str(console_fixture.relative_to(DEVICE)), str(PATCHES / 'console-banner.patch')])
    renderer = (DEVICE / 'drivers/BootProgress/Test/console.c').read_text()
    renderer = renderer.replace('#include "../BootProgress.c"', '#include "BootProgress.c"')
    (console_fixture / 'console.c').write_text(renderer)
    decoder = (DEVICE / 'drivers/BootProgress/Test/panic-layout.c').read_text()
    decoder = decoder[decoder.index('static void read_screen('):decoder.index('static void write_frame(')]
    canvas = (PATCHES / 'panic-canvas-test.c').read_text().replace('@DECODE@', decoder)
    (console_fixture / 'panic-canvas-test.c').write_text(canvas)
    canvas_target = ANALYSIS / 'panic-canvas-test'
    run(['clang', '-std=gnu17', '-Wall', '-Wextra', '-Werror'] + flags +
        ['-I' + str(console_fixture), '-I' + str(DEVICE / 'drivers/BootProgress'),
         '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
         str(console_fixture / 'panic-canvas-test.c'), '-o', str(canvas_target)])
    canvas_result = run([str(canvas_target)])
    print(canvas_result['stdout'], end='', flush=True)
    exec_fixture = ANALYSIS / 'exec-fixture/bsd/kern/kern_exec.c'
    exec_fixture.parent.mkdir(parents=True, exist_ok=True)
    original_exec = DEVICE / 'out/current/run105/build/fairlady/xnu-source/bsd/kern/kern_exec.c'
    shutil.copy2(original_exec, exec_fixture)
    run(['git', 'apply', '--directory=' + str(exec_fixture.parents[2].relative_to(DEVICE)), str(PATCHES / 'kern-exec.patch')])
    changed_exec = exec_fixture.read_text()
    assert changed_exec.count('mac_proc_check_launch_constraints(p, imgp, &launch_constraint_reason)') == 1
    assert changed_exec.count('fairlady_gpu_probe_launch_policy(imgp)') == 1
    assert 'sheng-no-lc' not in changed_exec and 'sheng-no-lc' not in launch_source
    signing = runpy.run_path(str(PATCHES / 'build-user.py'))
    user_report = signing['main']()
    entitlements = dict(__import__('plistlib').loads((CURRENT / 'user/entitlements.plist').read_bytes()))
    try:
        signing['signature_check'](DEVICE / 'out/current/run178/user/fgpu-probe', entitlements)
    except AssertionError:
        pass
    else:
        raise AssertionError('Run178 missing ad-hoc flag was not rejected')
    assert user_report['code_directory_flags'] == 2 and user_report['explicit_adhoc_no_cms']
    cpp = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror'] + flags + [
        '-I' + str(fixture), '-I' + str(fixture / 'arm-smmu'), '-I' + str(ANALYSIS), '-I' + str(PATCHES / 'tests/include'), '-I' + str(DEVICE / 'patches/run162/tests/include')]
    pm4 = ANALYSIS / 'AdrenoPM4.o'
    run(['clang', '-std=c11'] + flags + ['-c', str(fixture / 'AdrenoPM4.c'), '-o', str(pm4)])
    objects = [str(pm4)]
    for name in ('ArmSmmu4K', 'ArmSmmu4KContext', 'ArmSmmu4KProgram', 'ArmSmmu4KLive', 'ArmSmmu4KAudit'):
        target = ANALYSIS / (name + '.o')
        run(['clang', '-std=c11'] + flags + ['-I' + str(fixture / 'arm-smmu'), '-c',
            str(fixture / 'arm-smmu' / (name + '.c')), '-o', str(target)])
        objects.append(str(target))
    shutil.copy2(PATCHES / 'VmSubmitBacking.inc', ANALYSIS / 'VmSubmitBacking.inc')
    shutil.copy2(PATCHES / 'UserProbeMock.inc', ANALYSIS / 'UserProbeMock.inc')
    start = implementation.index('namespace {\nstatic FairladyGpuExecReport userExecution;')
    (ANALYSIS / 'UserApi.inc').write_text(implementation[start:])
    memory = (PREVIOUS / 'build/fairlady/gpu/GmuMemory.cpp').read_text()
    (ANALYSIS / 'MemoryVmPort.inc').write_text(method(memory, 'static bool vmOwnedRoute(') + '\n' +
        method(memory, 'struct VmPort {') + ';\n')
    vm_target = ANALYSIS / 'vm-test'
    run(cpp + [str(PATCHES / 'vm-test.cpp')] + objects + ['-o', str(vm_target)])
    vm_result = run([str(vm_target)])
    print(vm_result['stdout'], end='', flush=True)
    probe_object = ANALYSIS / 'gpu-probe-host.o'
    run(['clang', '-std=c11'] + flags + ['-Dmain=fgpu_probe_main', '-Dopen=probe_open',
        '-Dwrite=probe_write', '-Dclose=probe_close', '-Dusleep=probe_usleep',
        '-I' + str(PATCHES), '-c', str(PATCHES / 'gpu-probe.c'), '-o', str(probe_object)])
    target = ANALYSIS / 'submit-test'
    run(cpp + [str(PATCHES / 'submit-test.cpp')] + objects + [str(probe_object), '-o', str(target)])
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
    assert prior['asan_ubsan_passed'] and prior['offscreen_rounds'] == 4
    covered = [(PATCHES / name if (PATCHES / name).exists() else fixture / name) for name in ('GpuBlitSeq.h', 'GpuSubmitSeq.h', 'GpuExecSeq.h',
        'GmuBoot.cpp', 'GpuStart.cpp', 'GmuBoot.h', 'submit-test.cpp', 'GmuMemory.cpp', 'GmuMemory.h', 'GpuVmSeq.h', 'vm-test.cpp', 'VmSubmitBacking.inc', 'GpuUserCore.h', 'GpuUser.h', 'GpuUser.cpp', 'GpuUserWire.h', 'GpuFillSeq.h', 'gpu-probe.c', 'UserProbeMock.inc')]
    covered += [PATCHES / name for name in ('GpuProbeLaunch.c', 'GpuProbeLaunch.h', 'probe-launch-test.cpp', 'kern-exec.patch', 'console-banner.patch', 'panic-canvas-test.c', 'build-user.py', 'audit-exec.py')]
    covered += [path for path in REFERENCE.iterdir() if path.is_file()]
    report = dict(asan_ubsan_passed=True, actual_amfi_arm64_passed=policy_audit['actual_amfi_arm64_executed'],
        readonly_cached_path_alias_tested=True, static_slot_entry_preservation_verified=True,
        panic_canvas_host_passed=True, panic_canvas=canvas_result,
        explicit_adhoc_signature_verified=True, previous_missing_adhoc_flag_rejected=True,
        probe_launch_and_report_host_passed=True, probe_launch_and_report=launch_result,
        vm_lifecycle=vm_result, vm_asan_ubsan_passed=True, actual_user_probe_host_passed=True, actual_submission_adapter=result,
        simulated_firmware_not_hardware=True, submitted_distinct_slots=8, offscreen_rounds=4,
        validated_pixels=4096, exact_owned_command_policy=True, reentrant_submission_refused=True,
        cpu_never_writes_target_pixels_or_nonzero_completion=True, pending_failure_no_reset=True,
        immutable_first_failure=True, bounded_raw_idle_and_completion_waits=True,
        actual_boot_sequence_current_headers=execute_result, reference_check=reference,
        firmware_raw_limit=firmware_limit, raw_chunks_words=[30, 17],
        complete_pm4_packets_each_chunk=True, oversized_raw_refused_before_publish=True,
        preserved_run174_modules=list(preserved), previous_secure_regressions_not_rerun=True,
        previous_test_report_sha256=digest(previous_tests),
        tested_source_sha256={str(path.relative_to(DEVICE)): digest(path) for path in covered},
        hardware_tested=False, gpu_rendering_qualified=False)
    (ANALYSIS / 'cp-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(dict(serial=8, offscreen_rounds=4, ccu=hex(reference['ccu_register']),
                         hardware_tested=False)), flush=True)
    return report


if __name__ == '__main__':
    main()
