import hashlib
import json
import os
from pathlib import Path
import re
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run171'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'
PREVIOUS = DEVICE / 'out/current/run170'
BOOT = DEVICE / 'artifacts/current/run171/UniXNU-fairlady-run171-smmu-store-boot.img'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def ordered_stores(path):
    encoded = subprocess.check_output(['llvm-objdump', '--macho', '-d', str(path)], text=True)
    (ANALYSIS / (path.name + '.disassembly.txt')).write_text(encoded)
    operations = []
    for line in encoded.splitlines():
        match = re.match(r'\s*[0-9a-f]+:\s+(?:[0-9a-f]{2}\s+){4}(\w+)\s*(.*)', line)
        if match:
            operations.append((match[1], match[2]))
    stores = []
    for index in range(len(operations) - 1):
        opcode, operands = operations[index]
        if opcode == 'str' and operations[index + 1] == ('dsb', 'sy'):
            assert not operands.startswith(('wzr,', 'xzr,')), (path, operands)
            assert re.match(r'[wx]\d+,', operands), operands
            stores.append(operands)
    assert len(stores) >= 10, (path, len(stores))
    return dict(object_sha256=digest(path), ordered_store_count=len(stores),
                zero_register_sources=0, ordered_store_operands=stores)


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
    previous_boot = DEVICE / 'artifacts/current/run170/UniXNU-fairlady-run170-memory-preflight-boot.img'
    assert digest(previous_boot) == 'b2d1a05d5fc0a17f76eacff22cbf16da3ad724e4143fdaeffc517b0562fb0864'
    _, _, previous_combined, previous_dtb = unpack(previous_boot)
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run171-verify-', dir=CURRENT) as temporary:
        previous_fat = Path(temporary) / 'previous.fat'
        current_fat = Path(temporary) / 'current.fat'
        previous_fat.write_bytes(previous_combined[prefix:])
        current_fat.write_bytes(combined[prefix:])
        assert current_fat.stat().st_size == previous_fat.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](previous_fat, name) == pack['read_fat_file'](current_fat, name), name
        assert pack['read_fat_file'](current_fat, pack['KERNEL_PATH']) == kernel
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN171 / 21H461' in kernel and b'RUN170 / 21H461' not in kernel
    for pattern in (b'GPUC HOST k=', b'GPUS AT p=', b'B=%u C=%u S=%u', b'GMUC %s s=',
                    b'GPUF %s cb=', b'GPUX s=%u/0 cb=%u hw=%u/%u cp=%u zap=%u fence=%x'):
        assert pattern in kernel, pattern
    previous = json.loads((PREVIOUS / 'prelink/kernel.prelinked.json').read_text())
    current = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for key in ('components', 'codeless_components', 'original_executable_sha256', 'early_security_initializers',
                'runtime_qualified', 'instruction_relocation_complete', 'abi_qualified', 'loadable', 'register_dataflow_qualified'):
        assert previous[key] == current[key], key
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    assert digest(OUTPUT / 'kernel/kernel.macho') == build['source_kernel_sha256']
    for name, expected in build['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    for filename in ('source-freeze.json', 'reused-link-inputs.json'):
        for name, expected in json.loads((ANALYSIS / filename).read_text()).items():
            assert digest(DEVICE / name) == expected, name
    for path in ANALYSIS.glob('*-dependencies.d'):
        for name in path.read_text().replace('\\\n', ' ').split()[1:]:
            assert '/build/fairlady/gpu/' not in name or str(OUTPUT / 'gpu') + '/' in name, name
    for source in ('GmuMemory.cpp', 'GpuMmio.h', 'GpuSecurePlatform.h'):
        assert (OUTPUT / 'gpu' / source).read_bytes() == (DEVICE / 'patches/run171' / source).read_bytes()
    for source in ('GmuBoot.cpp', 'GpuExecSeq.h', 'GmuBootSeq.h', 'GpuStart.cpp', 'GpuSecureMemory.cpp',
                   'GpuRegisterProfile.h', 'GmuMemoryAccess.h', 'GpuSecureDomain.h', 'GpuSecureProbe.h',
                   'GmuMemoryTestSeq.h', 'QcomQtb500.h', 'GpuSecureAssign.h', 'GpuZap.o'):
        assert (OUTPUT / 'gpu' / source).read_bytes() == (PREVIOUS / 'build/fairlady/gpu' / source).read_bytes(), source
    stores = {name: ordered_stores(OUTPUT / 'gpu' / name) for name in ('GmuMemory.o', 'GpuSecureMemory.o')}
    archive = OUTPUT / 'gpu/libFairladyGpu.a'
    members = subprocess.check_output(['llvm-ar', 't', str(archive)], text=True).splitlines()
    assert len(members) == len(set(members))
    for name in ('GmuMemory.o', 'GmuBoot.o', 'GpuStart.o', 'GpuSecureMemory.o'):
        assert members.count(name) == 1
        assert subprocess.check_output(['llvm-ar', 'p', str(archive), name]) == (OUTPUT / 'gpu' / name).read_bytes()
    for name in ('GmuMemory.o', 'GpuSecureMemory.o'):
        symbols = subprocess.check_output(['llvm-nm', '--undefined-only', str(OUTPUT / 'gpu' / name)], text=True)
        assert 'IOBufferMemoryDescriptor' in symbols and 'IODeviceMemory' in symbols
        assert 'mprotect' not in symbols and 'mock' not in symbols
    tests = json.loads((ANALYSIS / 'cp-tests.json').read_text())
    assert tests['mmio_instructions']['actual_instruction_cases'] == 102
    assert tests['mmio_instructions']['zero_source_register_counterexamples'] == 8
    assert len(tests['secure_scenarios']) == 33 and len(tests['zap_scenarios']) == 21
    assert build['smmu_store_source_register_never_r31'] and build['smmu_store_values_and_barriers_unchanged']
    assert build['gpu_hwsched_enabled'] and build['gpu_secure_domain_activation_enabled']
    assert not build['physical_disk_write_enabled'] and not build['gpu_signatures_bypassed']
    report = dict(boot_sha256=digest(BOOT), boot_bytes=BOOT.stat().st_size,
                  run36_header_shim_uefi_dtb_signature_verified=True,
                  unchanged_config_adt_trust_ram_data_and_userland_components=True,
                  actual_production_objects=stores, source_and_reused_inputs_hashes_valid=True,
                  cpu_and_sid2_preflights_preserved=True, cp_security_layout_frequency_unchanged=True,
                  hardware_tested=False, crash_root_cause_proven=False, gpu_execution_qualified=False)
    (ANALYSIS / 'verification.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: value for key, value in report.items() if key != 'actual_production_objects'}, indent=2))
    return report


if __name__ == '__main__':
    main()
