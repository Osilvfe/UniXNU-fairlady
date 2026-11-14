import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
BUILD = runpy.run_path(str(Path(__file__).with_name('build.py')))
CURRENT, PREVIOUS, OUTPUT, ANALYSIS, BOOT, digest = [BUILD[name] for name in
    ('CURRENT', 'PREVIOUS', 'OUTPUT', 'ANALYSIS', 'BOOT', 'digest')]


def main():
    unpack = runpy.run_path(str(DEVICE / 'patches/run93/verify.py'))['unpack']
    template = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    pack = runpy.run_path(str(DEVICE / 'scripts/build-run40-source-prelink.py'))
    baseline, shim, firmware, _, dtb, signature = template['unpack_baseline'](DEVICE / 'artifacts/firmware/run36-boot.img')
    raw, size, combined, actual_dtb = unpack(BOOT)
    header = bytearray(raw[:4096])
    header[8:12] = baseline[8:12]
    assert header == baseline[:4096] and actual_dtb == dtb
    end = pack['align'](4096 + size)
    assert not any(raw[4096 + size:end]) and raw[end:] == signature
    prefix = len(shim) + len(firmware)
    assert combined[:prefix] == shim + firmware
    previous_boot = DEVICE / 'artifacts/current/run180/UniXNU-fairlady-run180-user-2d-boot.img'
    assert digest(previous_boot) == 'bb7ee3ecdc40aafd5a093b6d23767139b45870d2ecffa12ba9c19fe55bf98fee'
    _, _, previous_combined, previous_dtb = unpack(previous_boot)
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='verify-', dir=CURRENT) as temporary:
        old, new = [Path(temporary) / name for name in ('previous.fat', 'current.fat')]
        old.write_bytes(previous_combined[prefix:])
        new.write_bytes(combined[prefix:])
        assert new.stat().st_size == old.stat().st_size == 180 * 1024**2
        for name in (pack['DATA_PATH'], pack['ADT_PATH'], pack['TRUST_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](old, name) == pack['read_fat_file'](new, name), name
        assert pack['read_fat_file'](new, pack['KERNEL_PATH']) == kernel
        assert pack['read_fat_file'](new, pack['TRUST_PATH']) == (PREVIOUS / 'user/owner-trust.bundle').read_bytes()
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN181 / 21H461' in kernel and b'RUN180 / 21H461' not in kernel
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert digest(OUTPUT / 'kernel/kernel.macho') == build['source_kernel_sha256']
    assert build['changed_objects'] == ['BootProgress.o', 'GpuUser.o', 'GpuStart.o', 'GpuProbeLaunch.o', 'IOUserClient.cpo']
    for filename in ('source-freeze.json', 'reused-link-inputs.json'):
        for name, expected in json.loads((ANALYSIS / filename).read_text()).items():
            assert digest(DEVICE / name) == expected, name
    for name, expected in build['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    console = OUTPUT / 'boot-progress/BootProgress.c'
    original = DEVICE / 'out/current/run178/build/fairlady/boot-progress/BootProgress.c'
    assert console.read_bytes() == original.read_bytes().replace(b'RUN178', b'RUN181')
    archive = OUTPUT / 'boot-progress/libBootProgress.a'
    old_archive = PREVIOUS / 'build/fairlady/boot-progress/libBootProgress.a'
    members = subprocess.check_output(['llvm-ar', 't', str(archive)], text=True).splitlines()
    assert members == subprocess.check_output(['llvm-ar', 't', str(old_archive)], text=True).splitlines()
    for member in members:
        actual = subprocess.check_output(['llvm-ar', 'p', str(archive), member])
        if member == 'BootProgress.o':
            assert actual == console.with_suffix('.o').read_bytes()
        else:
            assert actual == subprocess.check_output(['llvm-ar', 'p', str(old_archive), member])
    previous_link = json.loads((PREVIOUS / 'analysis/kernel-link-command.json').read_text())
    expected_link = list(previous_link)
    expected_link[expected_link.index('-filelist') + 1] = str(OUTPUT / 'kernel/link.filelist')
    expected_link[expected_link.index('-o') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    old_force = '-Wl,-force_load,' + str(old_archive)
    expected_link[expected_link.index(old_force)] = '-Wl,-force_load,' + str(archive)
    old_gpu_archive = PREVIOUS / 'build/fairlady/gpu/libFairladyGpu.a'
    old_gpu_force = '-Wl,-force_load,' + str(old_gpu_archive)
    expected_link[expected_link.index(old_gpu_force)] = '-Wl,-force_load,' + str(OUTPUT / 'gpu/libFairladyGpu.a')
    assert expected_link == json.loads((ANALYSIS / 'kernel-link-command.json').read_text())
    old_client = str(DEVICE / 'out/current/run93/build/fairlady/kernel/IOUserClient.cpo')
    assert (OUTPUT / 'kernel/link.filelist').read_text() == (PREVIOUS / 'build/fairlady/kernel/link.filelist').read_text().replace(old_client, str(OUTPUT / 'kernel/IOUserClient.cpo'))
    gpu_archive = OUTPUT / 'gpu/libFairladyGpu.a'
    gpu_members = subprocess.check_output(['llvm-ar', 't', str(gpu_archive)], text=True).splitlines()
    assert gpu_members == subprocess.check_output(['llvm-ar', 't', str(old_gpu_archive)], text=True).splitlines()
    assert len(gpu_members) == len(set(gpu_members))
    for member in gpu_members:
        actual = subprocess.check_output(['llvm-ar', 'p', str(gpu_archive), member])
        if member in ('GpuUser.o', 'GpuStart.o', 'GpuProbeLaunch.o'):
            assert actual == (OUTPUT / 'gpu' / member).read_bytes()
        else:
            assert actual == subprocess.check_output(['llvm-ar', 'p', str(old_gpu_archive), member]), member
    tests = json.loads((ANALYSIS / 'panic-tests.json').read_text())
    assert tests['asan_ubsan_passed'] and tests['actual_console_source_tested']
    report = dict(boot_sha256=digest(BOOT), boot_bytes=BOOT.stat().st_size,
        run36_header_shim_uefi_dtb_signature_verified=True,
        adt_ram_data_trust_and_config_byte_identical_run180=True,
        only_five_declared_objects_replaced=True, all_other_link_inputs_hash_verified=True,
        signed_probe_trust_addon_and_exec_alias_unchanged=True, panic_canvas_reverted=True,
        gpu_exact_identity_grant_negative_tests_passed=tests['gpu_grant_negative_tests_passed'],
        panic_run178_source_equivalence_verified=True, panic_host_asan_ubsan_passed=True,
        hardware_tested=False)
    (ANALYSIS / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2), flush=True)
    return report


if __name__ == '__main__':
    main()
