import hashlib
import json
from pathlib import Path
import struct
import subprocess

ROOT = Path(__file__).resolve().parents[2]
CURRENT = ROOT / 'out/current/run205'
OUTPUT = CURRENT / 'build/fairlady'
ORIGINAL = ROOT / 'out/current/run92/build/fairlady/owner-policy'


def symbols(raw):
    cursor = 32
    sections = []
    table = None
    for unused in range(struct.unpack_from('<I', raw, 16)[0]):
        command, size = struct.unpack_from('<II', raw, cursor)
        if command == 0x19:
            protection = struct.unpack_from('<I', raw, cursor + 60)[0]
            for index in range(struct.unpack_from('<I', raw, cursor + 64)[0]):
                offset = cursor + 72 + index * 80
                address, length, file_offset = struct.unpack_from('<QQI', raw, offset + 32)
                sections.append((address, length, file_offset, protection))
        if command == 2:
            table = struct.unpack_from('<4I', raw, cursor + 8)
        cursor += size
    assert table
    offset, count, strings, string_bytes = table
    found = {}
    for index in range(count):
        name, kind, section, description, address = struct.unpack_from('<IBBHQ', raw, offset + index * 16)
        if kind & 0xe0 or kind & 0xe != 0xe or not section:
            continue
        assert name < string_bytes
        end = raw.index(b'\0', strings + name, strings + string_bytes)
        spelling = raw[strings + name:end].decode()
        if spelling.startswith('_fairlady_os_manifest_') or spelling.startswith('_fairlady_systemos_manifest_') or spelling == '_verified_root_key':
            base, length, file_offset, protection = sections[section - 1]
            assert base <= address <= base + length and protection == 1
            found[spelling] = (address, file_offset + address - base)
    return found


def main():
    for kernel in (OUTPUT / 'kernel/kernel.macho', CURRENT / 'prelink/kernel.prelinked.macho'):
        raw = kernel.read_bytes()
        found = symbols(raw)
        for name in ('os', 'systemos'):
            start, offset = found['_fairlady_' + name + '_manifest_start']
            end, unused = found['_fairlady_' + name + '_manifest_end']
            packed = (OUTPUT / 'owner-policy' / (name + '.packed')).read_bytes()
            assert end - start == len(packed) and raw[offset:offset + len(packed)] == packed
        unused, offset = found['_verified_root_key']
        key = (ORIGINAL / 'os/trusted-key.bin').read_bytes()
        assert len(key) == 395 and raw[offset:offset + len(key)] == key
    archive = OUTPUT / 'owner-policy/libVerifiedRootProbe.a'
    for name in ('verified_root', 'xnu_crypto'):
        member = 'original-' + name + '.o'
        assert subprocess.check_output(['llvm-ar', 'p', str(archive), member]) == (ORIGINAL / member).read_bytes()
    previous = ROOT / 'out/current/run185/build/fairlady/native-ufs/libNativeUfs.a'
    current = OUTPUT / 'native-ufs/libNativeUfs.a'
    members = subprocess.check_output(['llvm-ar', 't', str(previous)], text=True).splitlines()
    assert subprocess.check_output(['llvm-ar', 't', str(current)], text=True).splitlines() == members
    for member in members:
        data = subprocess.check_output(['llvm-ar', 'p', str(current), member])
        expected = (OUTPUT / 'native-ufs/NativeUfs.o').read_bytes() if member == 'NativeUfs.o' else subprocess.check_output(['llvm-ar', 'p', str(previous), member])
        assert data == expected
    image = ROOT / 'artifacts/current/run205/UniXNU-fairlady-run205-turnip-metal-boot.img'
    image_hash = hashlib.sha256(image.read_bytes()).hexdigest()
    kernel_bytes = (CURRENT / 'prelink/kernel.prelinked.macho').stat().st_size
    report = dict(boot_sha256=image_hash, boot_bytes=image.stat().st_size, prelinked_bytes=kernel_bytes,
        uefi_128mib_headroom=128 * 1024**2 - kernel_bytes, exact_packed_policies_linked_and_prelinked_readonly=True,
        original_crypto_and_verified_root_object_bytes_unchanged=True, original_trusted_key_byte_preserved=True,
        native_ufs_only_expected_archive_member_replaced=True, hardware_tested=False)
    assert report['uefi_128mib_headroom'] > 0
    (CURRENT / 'analysis/packed-policy-link-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()

