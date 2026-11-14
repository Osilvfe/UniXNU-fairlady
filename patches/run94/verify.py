import hashlib
import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run94'
ANALYSIS = CURRENT / 'analysis'
BOOT = DEVICE / 'artifacts/current/run94/UniXNU-fairlady-run94-longrun-seeding-boot.img'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def main():
    helper = runpy.run_path(str(DEVICE / 'patches/run93/verify.py'))
    unpack = helper['unpack']
    template = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    pack = runpy.run_path(str(DEVICE / 'scripts/build-run40-source-prelink.py'))
    baseline, shim, firmware, _, dtb, signature = template['unpack_baseline'](DEVICE / 'artifacts/firmware/run36-boot.img')
    raw, size, combined, actual_dtb = unpack(BOOT)
    header = bytearray(raw[:4096]); header[8:12] = baseline[8:12]
    assert header == baseline[:4096] and actual_dtb == dtb
    end = pack['align'](4096 + size)
    assert not any(raw[4096 + size:end]) and raw[end:] == signature
    prefix = len(shim) + len(firmware)
    assert combined[:prefix] == shim + firmware
    old_raw, _, old_combined, old_dtb = unpack(DEVICE / 'artifacts/current/run93/UniXNU-fairlady-run93-precopy-hud-boot.img')
    assert digest(old_raw) == '87e799a62a2281478717e30a25d89d6e08b923f5598249fae9160e18dac713e2'
    assert old_dtb == dtb
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run94-verify-') as temporary:
        previous = Path(temporary) / 'previous.fat'; previous.write_bytes(old_combined[prefix:])
        current = Path(temporary) / 'current.fat'; current.write_bytes(combined[prefix:])
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](previous, name) == pack['read_fat_file'](current, name), name
        assert pack['read_fat_file'](current, pack['KERNEL_PATH']) == kernel
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN94 / 21H461' in kernel and b'RUN93 / 21H461' not in kernel
    before = json.loads((DEVICE / 'out/current/run93/prelink/kernel.prelinked.json').read_text())
    after = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for name in ('components', 'early_security_initializers', 'original_executable_sha256'):
        assert before[name] == after[name]
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    for name, expected in source['source_sha256'].items():
        assert digest((DEVICE / name).read_bytes()) == expected, name
    for path in (output_path := CURRENT / 'build/fairlady/boot-progress').glob('*.h'):
        assert path.read_bytes() == (DEVICE / 'drivers/BootProgress' / path.name).read_bytes(), path.name
    for name in ('UiProcessProbe.c', 'LsdStorageProbe.c', 'LsdStorageProbe.h'):
        assert (CURRENT / 'build/fairlady/display' / name).read_bytes() == (DEVICE / 'drivers/Display' / name).read_bytes()
    subprocess.run(['git', 'apply', '--recount', '--unidiff-zero', '--reverse', '--check',
                    '--directory=' + str(output_path.relative_to(DEVICE)),
                    str(DEVICE / 'patches/run94/console.patch')], cwd=DEVICE, check=True)
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        with Path(name).open('rb') as stream:
            assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected, name
    old_source = DEVICE / 'out/current/run93/build/fairlady'
    output = CURRENT / 'build/fairlady'
    assert (old_source / 'kernel/link.filelist').read_bytes() == (output / 'kernel/link.filelist').read_bytes()
    old_display = DEVICE / 'out/current/run92/build/fairlady/display/libNativeLegacyDisplay.late.a'
    display = output / 'display/libNativeLegacyDisplay.late.a'
    archiver = DEVICE / 'out/linux-toolchain/CommandLineTools/usr/bin/ar'
    members = [name for name in subprocess.check_output([str(archiver), 't', display], text=True).splitlines()
               if not name.startswith('__.SYMDEF')]
    assert members == [name for name in subprocess.check_output([str(archiver), 't', old_display], text=True).splitlines()
                       if not name.startswith('__.SYMDEF')]
    assert len(members) == len(set(members)) and members.count('UiProcessProbe.o') == 1
    for member in members:
        actual = subprocess.check_output([str(archiver), 'p', display, member])
        if member == 'UiProcessProbe.o':
            assert actual == (output / 'display/UiProcessProbe.o').read_bytes()
        else:
            assert actual == subprocess.check_output([str(archiver), 'p', old_display, member]), member
    boot_archive = output / 'boot-progress/libBootProgress.a'
    assert [name for name in subprocess.check_output([str(archiver), 't', boot_archive], text=True).splitlines()
            if not name.startswith('__.SYMDEF')] == [
        'BootProgress.o', 'Entry.o', 'LsdStorageProbe.o']
    for name in ('source', 'prelink'):
        report = json.loads((ANALYSIS / ('early-' + name + '-alignment.json')).read_text())
        assert report['entry_completed'] and not report['alignment_fault']
    host = json.loads((ANALYSIS / 'host-tests.json').read_text())
    assert host['longrun_after_64_samples'] and host['blocked_storage_cannot_block_renderer']
    metadata = json.loads((CURRENT / 'image/boot.json').read_text())
    assert metadata['image_sha256'] == digest(raw) and metadata['payload_kernel_sha256'] == digest(kernel)
    result = dict(image_sha256=digest(raw), image_bytes=len(raw), prelinked_sha256=digest(kernel),
                  firmware_and_android_container_preserved=True, trust_seed_adt_config_identical_to_run93=True,
                  root_reflash_required=False, same_28_original_components=True,
                  source_and_reused_hashes_verified=True, display_only_probe_member_changed=True,
                  actual_early_arm64_alignment_passed=True, no_runtime_success_substitutions=True,
                  phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
