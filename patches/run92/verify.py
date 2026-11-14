import hashlib
import json
from pathlib import Path
import runpy
import struct
import subprocess
import tempfile
import uuid
import zlib
import tomllib

from profile import ANALYSIS, BASE, BOOT_IMAGE, DATA_UUID, DEVICE, FIRMWARE_BASE, OS_UUID, OUTPUT, ROOT_IMAGE, ROOT_SHA256, SYSTEM_UUID, TRUST, TRUST_SHA256, resolve_path


def digest(data):
    return hashlib.sha256(data).hexdigest()


def main():
    runpy.run_path(str(DEVICE / 'scripts/verify-fairlady-source-snapshot.py'))['verify'](DEVICE, OUTPUT, ANALYSIS, BASE)
    pack = runpy.run_path(str(DEVICE / 'scripts/build-run40-source-prelink.py'))
    baseline = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    old, shim, firmware, _, dtb, signature = baseline['unpack_baseline'](FIRMWARE_BASE)
    boot = BOOT_IMAGE
    raw = boot.read_bytes()
    report = json.loads(resolve_path('out/run92-image/boot.json').read_text())
    assert digest(raw) == report['image_sha256'] and len(raw) == report['image_bytes']
    header = bytearray(raw[:4096])
    size, = struct.unpack_from('<I', header, 8)
    header[8:12] = old[8:12]
    assert header == old[:4096]
    end = pack['align'](4096 + size)
    assert not any(raw[4096 + size:end]) and raw[end:] == signature
    inflater = zlib.decompressobj(31)
    combined = inflater.decompress(raw[4096:4096 + size])
    assert inflater.eof and inflater.unused_data == dtb
    assert combined[:len(shim)] == shim
    assert combined[len(shim):len(shim) + len(firmware)] == firmware
    fat = combined[len(shim) + len(firmware):]
    assert len(fat) == baseline['FAT_SIZE']
    kernel_path = resolve_path('out/run92-prelink/kernel.prelinked.macho')
    kernel = kernel_path.read_bytes()
    with tempfile.TemporaryDirectory(prefix='run92-readback-') as temporary:
        fat_path = Path(temporary) / 'payload.fat'
        fat_path.write_bytes(fat)
        files = {pack['KERNEL_PATH']: kernel_path,
                 pack['TRUST_PATH']: TRUST,
                 pack['DATA_PATH']: OUTPUT / 'data/ram-data.img',
                 pack['ADT_PATH']: resolve_path('out/run92-image/kernel.macho.adt'),
                 pack['CONFIG_PATH']: resolve_path('out/run92-image/unixnu.toml')}
        for name, path in files.items():
            assert pack['read_fat_file'](fat_path, name) == path.read_bytes(), name
    assert digest(kernel) == report['payload_kernel_sha256']
    assert digest(files[pack['TRUST_PATH']].read_bytes()) == TRUST_SHA256
    assert len(kernel) < 128 * 1024 * 1024
    pack['check_darwinboot_kernel'](kernel)
    tree = runpy.run_path(str(DEVICE / 'patches/run92/build-image.py'))['decode_tree'](files[pack['ADT_PATH']].read_bytes())
    properties = dict(tree[0])
    assert properties['model'] == b'iPad7,1\0' and properties['target-type'] == b'J120\0'
    assert properties['compatible'] == b'oneplus,fairlady\0qcom,sm8850\0'
    children = {dict(child[0])['name'].rstrip(b'\0'): child for child in tree[1]}
    chosen = dict(children[b'chosen'][0])
    assert struct.unpack('<Q', chosen['darwinboot-memory-size'])[0] == 0x20000000
    assert dict(children[b'product'][0])['artwork-device-idiom'] == b'pad\0'
    assert OS_UUID.encode() in files[pack['ADT_PATH']].read_bytes()
    for identity in (OS_UUID, SYSTEM_UUID, DATA_UUID):
        assert identity.encode() in kernel
    for identity in ('DADD93F8-DBBF-4B17-A1DF-0F11E64172F7', '96096B28-B6DC-4BC7-9D3A-2632A0FE53F1',
                     '8CA847AE-AF2D-4A76-B018-88F186C08488'):
        assert identity.encode() not in kernel
    config = tomllib.loads(files[pack['CONFIG_PATH']].read_text())['entry'][0]
    assert config['initrd'] == 'Payloads/scratch-data.img'
    for argument in ('sheng-data-persist=0', '-apfs_shared_datavolume', 'offline-legacy-unit-scale=2'):
        assert argument in config['args'].split()
    assert '-enable_kprintf_spam' not in config['args'].split()
    seed = files[pack['DATA_PATH']].read_bytes()
    assert len(seed) == 0x2000000 and digest(seed) == report['data']['sha256']
    assert seed[32:36] == b'NXSB' and uuid.UUID(DATA_UUID).bytes in seed
    display = OUTPUT / 'display/libNativeLegacyDisplay.late.a'
    members = subprocess.check_output(['llvm-ar', 't', str(display)], text=True).splitlines()
    assert 'Ios16DisplayBridge.o' not in members and 'Native17Wire.o' in members
    for name, flag in (('ipc', '-DXNU_IOS16_REGISTERED_PORTS=0'),
                       ('userclient', '-DXNU_FAIRLADY_DISPLAY_IOS16_ABI=0')):
        arguments = json.loads((ANALYSIS / (name + '-compile-command.json')).read_text())
        assert flag in arguments or any(arguments[index:index + 2] == ['-D', flag[2:]]
                                        for index in range(len(arguments) - 1))
    ports = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-registered-ports.py'))
    with tempfile.TemporaryDirectory(prefix='run92-native-mig-') as temporary:
        generated, header = ports['generate_mig'](Path(temporary) / 'native', BASE, 0)
        assert generated == (OUTPUT / 'mach/task_server.c').read_text()
        assert header == (OUTPUT / 'mach/task_server.h').read_text()
    root = json.loads(ROOT_IMAGE.with_suffix('.json').read_text())
    with ROOT_IMAGE.open('rb') as stream:
        assert hashlib.file_digest(stream, 'sha256').hexdigest() == ROOT_SHA256
        for window, directory in zip(root['windows'], ('os', 'systemos')):
            policy = OUTPUT / 'owner-policy' / directory
            metadata = json.loads((policy / 'manifest.json').read_text())
            assert metadata['volume_uuid'] == window['volume_uuid']
            assert metadata['image_sha256'] == window['sha256']
            hashes = hashlib.sha256()
            stream.seek(window['offset'])
            remaining = window['size']
            with (policy / 'hashes.bin').open('rb') as table:
                while remaining:
                    chunk = stream.read(min(1024 * 1024, remaining))
                    assert chunk
                    actual = b''.join(hashlib.sha256(chunk[index:index + 4096]).digest()
                                      for index in range(0, len(chunk), 4096))
                    assert table.read(len(actual)) == actual
                    hashes.update(actual)
                    remaining -= len(chunk)
                assert not table.read(1)
            assert hashes.hexdigest() == metadata['hash_table_sha256']
            signed_header = (policy / 'header.bin').read_bytes()
            assert struct.unpack('<8s4I2Q16s32s32s32sQ', signed_header) == (
                b'VROOT01\0', 1, 160, 4096, 0, window['size'], (window['size'] + 4095) // 4096,
                uuid.UUID(window['volume_uuid']).bytes, bytes.fromhex(window['sha256']), hashes.digest(),
                hashlib.sha256((policy / 'trusted-key.bin').read_bytes()).digest(), 1)
            subprocess.run(['openssl', 'dgst', '-sha256', '-verify',
                            str(resolve_path('out/linux-build/fairlady/owner-policy/keys/owner-public.pem')),
                            '-signature', str(policy / 'signature.bin'), str(policy / 'header.bin')], check=True)
            manifest = (policy / 'manifest.bin').read_bytes()
            assert manifest == signed_header + (policy / 'signature.bin').read_bytes() + (policy / 'hashes.bin').read_bytes()
            assert manifest in kernel and (policy / 'trusted-key.bin').read_bytes() in kernel
    result = dict(image_sha256=digest(raw), android_v4_header_and_signature_preserved=True,
                  shim_fd_dtb_unchanged=True, final_fat_files_read_back=True, fresh_32_mib_ram_data=True,
                  matching_ipad_identity=True, actual_owned_memory_mib=512,
                  native17_mig_regenerated_identically=True, ios16_display_bridge_absent=True,
                  root_sha256=ROOT_SHA256, both_signed_policies_embedded=True,
                  all_root_block_hashes_verified=True, hardware_tested=False)
    (ANALYSIS / 'container-validation.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2))


if __name__ == '__main__':
    main()
