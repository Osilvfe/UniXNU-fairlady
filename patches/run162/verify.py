import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run162'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
BOOT = DEVICE / 'artifacts/current/run162/UniXNU-fairlady-run162-secure-memory-boot.img'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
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
    previous_boot = DEVICE / 'artifacts/current/run160/UniXNU-fairlady-run160-sqe-readback-boot.img'
    assert digest(previous_boot) == 'c382b942359cfbccd8680eab3a4e373c2971f718b78bf3860cb457ecb56e6ca0'
    _, _, previous_combined, previous_dtb = unpack(previous_boot)
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run162-verify-', dir=CURRENT) as temporary:
        previous_fat = Path(temporary) / 'previous.fat'
        current_fat = Path(temporary) / 'current.fat'
        previous_fat.write_bytes(previous_combined[prefix:])
        current_fat.write_bytes(combined[prefix:])
        assert current_fat.stat().st_size == previous_fat.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](previous_fat, name) == pack['read_fat_file'](current_fat, name), name
        assert pack['read_fat_file'](current_fat, pack['KERNEL_PATH']) == kernel
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN162 / 21H461' in kernel and b'RUN160 / 21H461' not in kernel
    assert b'GPUS READY s=%u/%u b=%u pt=%u/%u data=%u cb=%x sid=2 on=%u' in kernel
    previous = json.loads((DEVICE / 'out/current/run160/prelink/kernel.prelinked.json').read_text())
    current = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for key in ('components', 'codeless_components', 'original_executable_sha256', 'early_security_initializers',
                'runtime_qualified', 'instruction_relocation_complete', 'abi_qualified', 'loadable', 'register_dataflow_qualified'):
        assert previous[key] == current[key], key
    undefined = subprocess.check_output(['llvm-nm', '--undefined-only', str(OUTPUT / 'gpu/GpuStart.o')], text=True)
    assert 'FairladyGpuSecurePrepare' in undefined and 'FairladyGmuMemoryTest' in undefined
    for absent in ('FairladyGmuBoot', 'FairladyGpuExecute', 'FairladyGmuPoll', 'FairladyGpuCheck'):
        assert absent not in undefined, absent
    sdk = subprocess.check_output(['llvm-nm', '--undefined-only', str(OUTPUT / 'gpu/GpuSecureMemory.o')], text=True)
    assert 'IOBufferMemoryDescriptor' in sdk and 'IODeviceMemory' in sdk and 'IOSleep' in sdk
    assert 'mprotect' not in sdk and 'mock' not in sdk
    (ANALYSIS / 'gpu-worker-undefined-symbols.txt').write_text(undefined)
    (ANALYSIS / 'secure-backend-undefined-symbols.txt').write_text(sdk)
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert digest(OUTPUT / 'kernel/kernel.macho') == build['source_kernel_sha256']
    for name, expected in build['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        assert digest(Path(name)) == expected, name
    assert build['gpu_secure_preflight_only'] and build['gpu_secure_domain_activation_enabled']
    assert not any(build[key] for key in ('gpu_sqe_write_enabled', 'gpu_cp_start_enabled',
                   'gpu_gmu_start_enabled', 'gpu_hfi_start_enabled', 'gpu_acceleration_enabled', 'physical_disk_write_enabled'))
    tests = json.loads((ANALYSIS / 'secure-backend-tests.json').read_text())
    assert tests['asan_ubsan_passed'] and tests['actual_backend_cpp_exercised'] and len(tests['scenarios']) == 21
    report = dict(boot_sha256=digest(BOOT), boot_bytes=BOOT.stat().st_size,
        run36_header_shim_uefi_dtb_signature_verified=True,
        unchanged_config_adt_trust_ram_data_and_userland_components=True,
        production_worker_has_no_gmu_boot_cp_execute_or_poll_references=True,
        actual_iokit_backend_linked=True, no_mock_backend_linked=True,
        source_and_reused_inputs_hashes_valid=True, secure_preflight_only=True,
        hardware_tested=False, gpu_execution_qualified=False)
    (ANALYSIS / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))
    return report


if __name__ == '__main__':
    main()
