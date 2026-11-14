import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess
import tempfile
import zlib


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run93'
ANALYSIS = CURRENT / 'analysis'
BOOT = DEVICE / 'artifacts/current/run93/UniXNU-fairlady-run93-precopy-hud-boot.img'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def unpack(image):
    raw = image.read_bytes()
    size, = struct.unpack_from('<I', raw, 8)
    decoder = zlib.decompressobj(31)
    combined = decoder.decompress(raw[4096:4096 + size])
    assert decoder.eof
    return raw, size, combined, decoder.unused_data


def main():
    helper = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    pack = runpy.run_path(str(DEVICE / 'scripts/build-run40-source-prelink.py'))
    baseline, shim, firmware, _, dtb, signature = helper['unpack_baseline'](DEVICE / 'artifacts/firmware/run36-boot.img')
    raw, size, combined, actual_dtb = unpack(BOOT)
    header = bytearray(raw[:4096]); header[8:12] = baseline[8:12]
    assert header == baseline[:4096] and actual_dtb == dtb
    end = pack['align'](4096 + size)
    assert not any(raw[4096 + size:end]) and raw[end:] == signature
    assert combined[:len(shim) + len(firmware)] == shim + firmware
    old_raw, _, old_combined, old_dtb = unpack(DEVICE / 'artifacts/current/run92/UniXNU-fairlady-run92-21H461-boot.img')
    assert digest(old_raw) == '2065f5baa77eef9a074d57b5037b55146c38c8a6c439de0b38652dc9d7f6bda5'
    assert old_dtb == dtb
    prefix = len(shim) + len(firmware)
    kernel = (CURRENT / 'prelink/kernel.prelinked.macho').read_bytes()
    with tempfile.TemporaryDirectory(prefix='run93-verify-') as temporary:
        previous = Path(temporary) / 'previous.fat'; previous.write_bytes(old_combined[prefix:])
        current = Path(temporary) / 'current.fat'; current.write_bytes(combined[prefix:])
        for name in (pack['TRUST_PATH'], pack['DATA_PATH'], pack['ADT_PATH'], pack['CONFIG_PATH']):
            assert pack['read_fat_file'](previous, name) == pack['read_fat_file'](current, name), name
        assert pack['read_fat_file'](current, pack['KERNEL_PATH']) == kernel
    pack['check_darwinboot_kernel'](kernel)
    assert b'RUN93 / 21H461' in kernel and b'RUN92 / 21H461' not in kernel
    metadata = json.loads((CURRENT / 'image/boot.json').read_text())
    assert metadata['image_sha256'] == digest(raw) and metadata['payload_kernel_sha256'] == digest(kernel)
    before = json.loads((DEVICE / 'out/current/run92/prelink/kernel.prelinked.json').read_text())
    after = json.loads((CURRENT / 'prelink/kernel.prelinked.json').read_text())
    for name in ('components', 'early_security_initializers', 'original_executable_sha256'):
        assert before[name] == after[name]
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    for name, expected in source['source_sha256'].items():
        assert digest((DEVICE / name).read_bytes()) == expected, name
    for name, expected in json.loads((ANALYSIS / 'reused-link-inputs.json').read_text()).items():
        with Path(name).open('rb') as stream:
            assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected, name
    for name in ('early-hud', 'rpc-result'):
        directory = 'boot-progress' if name == 'early-hud' else 'xnu-source/iokit/Kernel'
        subprocess.run(['git', 'apply', '--recount', '--unidiff-zero', '--reverse', '--check',
                        '--directory=' + str((CURRENT / 'build/fairlady' / directory).relative_to(DEVICE)),
                        str(DEVICE / 'patches/run93' / (name + '.patch'))], cwd=DEVICE, check=True)
    for name in ('source', 'prelink'):
        report = json.loads((ANALYSIS / ('early-' + name + '-alignment.json')).read_text())
        assert report['entry_completed'] and not report['alignment_fault']
    assert json.loads((ANALYSIS / 'host-tests.json').read_text())['precopy_hud_visible_without_transfer']
    result = dict(image_sha256=digest(raw), firmware_and_android_container_preserved=True,
                  trust_seed_adt_config_identical_to_run92=True, root_reflash_required=False,
                  same_28_original_components=True, source_and_reused_hashes_verified=True,
                  both_source_patches_reverse_checked=True, actual_early_arm64_alignment_passed=True,
                  no_runtime_security_or_graphics_success_substitutions=True, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
