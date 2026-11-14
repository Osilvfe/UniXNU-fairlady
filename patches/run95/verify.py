import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run95'
ANALYSIS = CURRENT / 'analysis'
BOOT = DEVICE / 'artifacts/current/run95/UniXNU-fairlady-run95-expanded-memory-boot.img'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def file_digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    helper = runpy.run_path(str(DEVICE / 'patches/run93/verify.py'))
    unpack = helper['unpack']
    template = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    pack = runpy.run_path(str(DEVICE / 'scripts/build-run40-source-prelink.py'))
    image_packer = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))
    baseline, shim, firmware, _, dtb, signature = template['unpack_baseline'](DEVICE / 'artifacts/firmware/run36-boot.img')
    raw, size, combined, actual_dtb = unpack(BOOT)
    header = bytearray(raw[:4096])
    header[8:12] = baseline[8:12]
    assert header == baseline[:4096] and actual_dtb == dtb
    end = pack['align'](4096 + size)
    assert not any(raw[4096 + size:end]) and raw[end:] == signature
    prefix = len(shim) + len(firmware)
    assert combined[:prefix] == shim + firmware
    previous_raw, _, previous_combined, previous_dtb = unpack(
        DEVICE / 'artifacts/current/run94/UniXNU-fairlady-run94-longrun-seeding-boot.img')
    assert digest(previous_raw) == '2d5a2216835cb97e4b84b80f2bd9da0b9bb97df0ddac60303597983895e62394'
    assert previous_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run95-verify-') as temporary:
        previous = Path(temporary) / 'previous.fat'
        previous.write_bytes(previous_combined[prefix:])
        current = Path(temporary) / 'current.fat'
        current.write_bytes(combined[prefix:])
        assert current.stat().st_size == previous.stat().st_size == 180 * 1024**2
        for name in (pack['TRUST_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](previous, name) == pack['read_fat_file'](current, name), name
        assert pack['read_fat_file'](current, pack['KERNEL_PATH']) == kernel
        tree = pack['read_fat_file'](current, pack['ADT_PATH'])
        old_tree = pack['read_fat_file'](previous, pack['ADT_PATH'])
        generator = runpy.run_path(str(DEVICE / 'scripts/make-fairlady-adt.py'))
        seed = generator['chosen_properties'](old_tree)['random-seed']
        assert old_tree == image_packer['ipad_tree'](seed)
        assert tree == image_packer['ipad_tree'](seed, 4 * 1024**3, True)
        expected = image_packer['decode_tree'](old_tree)
        for child in expected[1]:
            properties = dict(child[0])
            if properties['name'] != b'chosen\0':
                continue
            properties['darwinboot-memory-size'] = (4 * 1024**3).to_bytes(8, 'little')
            child[0] = list(properties.items())
            for nested in child[1]:
                if dict(nested[0])['name'] == b'memory-map\0':
                    nested[0] = [('PackedRAMDisk' if key == 'RAMDisk' else key, value) for key, value in nested[0]]
        assert image_packer['decode_tree'](tree) == expected
        encoded = pack['read_fat_file'](current, pack['DATA_PATH'])
        assert encoded == (CURRENT / 'build/fairlady/data/ram-data.img').read_bytes()
        extracted = Path(temporary) / 'data.packed'
        extracted.write_bytes(encoded)
        packed = runpy.run_path(str(ANALYSIS / 'packed_ramdisk.py'))
        data_report, apfs_header = packed['inspect'](extracted)
        assert data_report['bytes'] == 1024**3 and data_report['packed']
        assert apfs_header[32:36] == b'NXSB'
        logical = CURRENT / 'build/fairlady/data/ram-data.raw.img'
        assert data_report['sha256'] == file_digest(logical)
        metadata = json.loads((CURRENT / 'image/boot.json').read_text())
        for key, value in data_report.items():
            assert metadata['data'][key] == value
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN95 / 21H461' in kernel and b'RUN94 / 21H461' not in kernel
    assert b'alive=%llx RAM=%llu/%lluM p=%x' in kernel
    before = json.loads((DEVICE / 'out/current/run94/prelink/kernel.prelinked.json').read_text())
    after = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for name in ('components', 'early_security_initializers', 'original_executable_sha256'):
        assert before[name] == after[name]
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    for name, expected_digest in source['source_sha256'].items():
        assert file_digest(DEVICE / name) == expected_digest
    for name, expected_digest in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        assert file_digest(Path(name)) == expected_digest, name
    output = CURRENT / 'build/fairlady'
    old_output = DEVICE / 'out/current/run94/build/fairlady'
    assert (output / 'kernel/link.filelist').read_bytes() == (old_output / 'kernel/link.filelist').read_bytes()
    subprocess.run(['git', 'apply', '--recount', '--unidiff-zero', '--reverse', '--check',
                    '--directory=' + str((output / 'boot-progress').relative_to(DEVICE)),
                    str(DEVICE / 'patches/run95/console.patch')], cwd=DEVICE, check=True)
    for header in (output / 'boot-progress').glob('*.h'):
        assert header.read_bytes() == (old_output / 'boot-progress' / header.name).read_bytes()
    archiver = DEVICE / 'out/linux-toolchain/CommandLineTools/usr/bin/ar'
    archive = output / 'boot-progress/libBootProgress.a'
    previous_archive = old_output / 'boot-progress/libBootProgress.a'
    members = [name for name in subprocess.check_output([str(archiver), 't', archive], text=True).splitlines()
               if not name.startswith('__.SYMDEF')]
    assert members == ['BootProgress.o', 'Entry.o', 'LsdStorageProbe.o']
    for name in ('Entry.o', 'LsdStorageProbe.o'):
        assert subprocess.check_output([str(archiver), 'p', archive, name]) == subprocess.check_output(
            [str(archiver), 'p', previous_archive, name])
    for name in ('source', 'prelink'):
        report = json.loads((ANALYSIS / ('early-' + name + '-alignment.json')).read_text())
        assert report['entry_completed'] and not report['alignment_fault']
    host = json.loads((ANALYSIS / 'host-tests.json').read_text())
    assert host['longrun_after_64_samples'] and host['blocked_storage_cannot_block_renderer']
    assert host['real_1gib_seed_sparse_import_and_io']
    memory = json.loads((ANALYSIS / 'memory-tests.json').read_text())
    assert memory['actual_boot_args_both_memory_sizes_4gib'] and memory['actual_packed_layout_validated']
    assert not memory['actual_uefi_allocation_observed']
    assert metadata['image_sha256'] == digest(raw) and metadata['payload_kernel_sha256'] == digest(kernel)
    result = dict(image_sha256=digest(raw), image_bytes=len(raw), prelinked_sha256=digest(kernel),
                  requested_owned_memory_bytes=4 * 1024**3, logical_ram_data_bytes=1024**3,
                  data_encoded_bytes=len(encoded), firmware_and_android_container_preserved=True,
                  trust_and_config_identical_to_run94=True, only_memory_request_and_ramdisk_kind_changed_in_adt=True,
                  default_run92_adt_reproduced=True, same_28_original_components=True,
                  source_and_reused_hashes_verified=True, run94_diagnostic_objects_reused=True,
                  root_reflash_required=False, actual_early_arm64_alignment_passed=True,
                  no_runtime_success_substitutions=True, actual_uefi_allocation_observed=False,
                  phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
