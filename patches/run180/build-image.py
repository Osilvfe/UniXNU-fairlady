import gzip
import hashlib
import json
import os
from pathlib import Path
import runpy
import shlex
import shutil
import struct
import subprocess
import sys
import tempfile
import tomllib
import zlib


sys.path.insert(0, str(Path(__file__).resolve().parent))
from profile import ANALYSIS, BOOT_IMAGE, DATA_UUID, DEVICE, FIRMWARE_BASE, OS_UUID, OUTPUT, ROOT_IMAGE, ROOT_SHA256, TRUST, TRUST_SHA256, relocate, resolve_path


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def decode_tree(raw):
    def read(offset):
        count, children = struct.unpack_from('<II', raw, offset)
        offset += 8
        properties = []
        for _ in range(count):
            key, size = struct.unpack_from('<32sI', raw, offset)
            offset += 36
            properties.append((key.rstrip(b'\0').decode(), raw[offset:offset + size]))
            offset += (size + 3) & ~3
        nested = []
        for _ in range(children):
            child, offset = read(offset)
            nested.append(child)
        return [properties, nested], offset
    result, end = read(0)
    if end != len(raw): raise ValueError('Trailing ADT bytes')
    return result


def ipad_tree(random_seed, owned_memory_bytes=0x20000000, packed_ramdisk=False,
              chip_id=None, unique_chip_id=None):
    generator = runpy.run_path(str(DEVICE / 'scripts/make-fairlady-adt.py'))
    raw = generator['make_tree'](owned_memory_bytes, random_seed, ramdisk=not packed_ramdisk,
                                 packed_ramdisk=packed_ramdisk, trust_cache=True,
                                 root_match_uuid=OS_UUID, ephemeral_data=True,
                                 chip_id=chip_id, unique_chip_id=unique_chip_id)
    tree = decode_tree(raw)

    def update(node, values):
        properties = dict(node[0])
        properties.update(values)
        node[0] = list(properties.items())

    update(tree, {'model': b'iPad7,1\0', 'target-type': b'J120\0'})
    for child in tree[1]:
        name = dict(child[0])['name'].rstrip(b'\0')
        if name == b'chosen':
            update(child, {key: struct.pack('<I', value) for key, value in (
                ('certificate-production-status', 0), ('effective-production-status-ap', 0),
                ('certificate-security-mode', 1), ('effective-security-mode-sep', 1), ('display-scale', 2))})
        elif name == b'product':
            update(child, {'model': b'iPad7,1\0', 'product-name': b'iPad Pro (12.9-inch) (2nd generation)\0',
                           'product-description': b'iPad Pro (12.9-inch) (2nd generation)\0',
                           'artwork-device-idiom': b'pad\0', 'artwork-display-gamut': b'P3\0',
                           'compatible-device-fallback': b'iPad6,7\0',
                           'artwork-device-subtype': struct.pack('<I', 2732), 'artwork-scale-factor': struct.pack('<I', 2)})

    def encode(node):
        properties = dict(node[0])
        name = properties.pop('name').rstrip(b'\0').decode()
        return generator['node'](name, list(properties.items()), [encode(child) for child in node[1]])
    return encode(tree)


def main(OUTPUT=OUTPUT, ANALYSIS=ANALYSIS, BOOT_IMAGE=BOOT_IMAGE,
         prelink_directory=None, image_directory=None, owned_memory_bytes=0x20000000,
         data_bytes=0x2000000, packed_ramdisk=False, platform_identity=None):
    prelink_directory = prelink_directory or resolve_path('out/run92-prelink')
    image_directory = image_directory or resolve_path('out/run92-image')
    ANALYSIS.mkdir(exist_ok=True)
    command = json.loads(resolve_path('out/run90-analysis/prelink-command.json').read_text())
    command = relocate([value.replace('run90', 'run92') for value in command])
    command[command.index('--kernel') + 1] = str(OUTPUT / 'kernel/kernel.macho')
    command[command.index('--output') + 1] = str(prelink_directory / 'kernel.prelinked.macho')
    command += ['--root', 'com.apple.iokit.IOHIDFamily', '--root', 'com.apple.iokit.IOHIDEventDriver']
    (ANALYSIS / 'prelink-command.json').write_text(json.dumps(command, indent=2) + '\n')
    with (ANALYSIS / 'prelink.log').open('wb') as stream:
        subprocess.run(command, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    print('prelink passed', flush=True)
    pack = runpy.run_path(str(DEVICE / 'scripts/build-run40-source-prelink.py'))
    unpack = runpy.run_path(str(DEVICE / 'scripts/build-run39-native4k.py'))
    baseline = FIRMWARE_BASE
    _, shim, firmware, original_fat, dtb, signature = unpack['unpack_baseline'](baseline)
    assert hashlib.sha256(original_fat).hexdigest() == pack['FAT_SHA256']
    kernel = prelink_directory / 'kernel.prelinked.macho'
    raw_kernel = kernel.read_bytes()
    prelink = json.loads(kernel.with_suffix('.json').read_text())
    pack['check_prelink'](prelink, raw_kernel)
    pack['check_symbols'](kernel, pack['REQUIRED_SYMBOLS'] | {'_fairlady_matched_21h461_build'})
    load_layout = pack['check_darwinboot_kernel'](raw_kernel)
    assert b'Fairlady matched 21H461; native17 RPC; isolated RAM Data\0' in raw_kernel
    for old in (b'DADD93F8-DBBF-4B17-A1DF-0F11E64172F7', b'96096B28-B6DC-4BC7-9D3A-2632A0FE53F1',
                b'8CA847AE-AF2D-4A76-B018-88F186C08488'):
        assert old not in raw_kernel
    assert all(value.encode() in raw_kernel for value in (OS_UUID, DATA_UUID))
    assert digest(TRUST) == TRUST_SHA256
    root = json.loads(ROOT_IMAGE.with_suffix('.json').read_text())
    assert root['image_sha256'] == ROOT_SHA256 and root['image_bytes'] == 9382658048
    policy = json.loads((OUTPUT / 'owner-policy/policy-report.json').read_text())
    assert [value['uuid'] for value in policy['windows']] == [value['volume_uuid'] for value in root['windows']]
    seed = OUTPUT / 'data/ram-data.img'
    seed_report = json.loads(seed.with_suffix('.json').read_text())
    assert seed_report['volume_uuid'] == DATA_UUID and seed_report['empty_seed'] is True
    assert seed_report['bytes'] == data_bytes
    if packed_ramdisk:
        assert seed_report['packed'] is True and seed_report['encoded_sha256'] == digest(seed)
        assert seed_report['encoded_bytes'] == seed.stat().st_size
    else:
        assert seed_report['sha256'] == digest(seed) and seed.stat().st_size == data_bytes
    assert seed_report['source_os_build'] == '21H461' and seed_report['persistent'] is False
    original_args = json.loads(resolve_path('out/run90-analysis/pack-command.json').read_text())
    additions = []
    for index, value in enumerate(original_args):
        if value == '--append-kernel-arg': additions.append(original_args[index + 1])
        elif value.startswith('--append-kernel-arg='): additions.append(value.split('=', 1)[1])
    additions = [value.replace('sheng-data-persist=2', 'sheng-data-persist=0')
                  .replace('offline-legacy-unit-scale=3', 'offline-legacy-unit-scale=2')
                 for value in additions if not value.startswith('sheng-log-reserve=')]
    assert 'sheng-data-persist=0' in additions and '-apfs_shared_datavolume' in additions
    assert not any(value.startswith(('sheng-log=', 'sheng-data-reset=', 'sheng-aks=')) for value in additions)
    additions.append('sheng-aks=1')
    additions.append('fairlady-input=1')
    additions.append('fairlady-touch=1')
    additions.append('fairlady-gpu=1')
    additions.append('sheng-gpu-addon=1')
    image_directory.mkdir(exist_ok=True)
    fat = image_directory / 'payload.fat'
    output = BOOT_IMAGE
    if output.exists(): raise ValueError('Refuse to overwrite an existing Run92 boot')
    with tempfile.TemporaryDirectory(prefix='run92-pack-') as temporary:
        temporary = Path(temporary)
        baseline_fat = temporary / 'baseline.fat'
        baseline_fat.write_bytes(original_fat)
        original_config = pack['read_fat_file'](baseline_fat, pack['CONFIG_PATH'])
        config, changed_args = pack['append_kernel_args'](original_config, additions, ['-enable_kprintf_spam'])
        marker = b'path = "Payloads/kernel.macho"\n'
        assert config.count(marker) == 1
        config = config.replace(marker, marker + b'initrd = "Payloads/scratch-data.img"\n')
        pack['check_boot_probes'](config)
        original_tree = pack['read_fat_file'](baseline_fat, pack['ADT_PATH'])
        generator = runpy.run_path(str(DEVICE / 'scripts/make-fairlady-adt.py'))
        tree = ipad_tree(generator['chosen_properties'](original_tree)['random-seed'],
                         owned_memory_bytes, packed_ramdisk, **(platform_identity or {}))
        tree_file = image_directory / 'kernel.macho.adt'
        tree_file.write_bytes(tree)
        config_file = image_directory / 'unixnu.toml'
        config_file.write_bytes(config)
        files = {pack['KERNEL_PATH']: kernel, pack['TRUST_PATH']: TRUST, pack['DATA_PATH']: seed,
                 pack['ADT_PATH']: tree_file, pack['CONFIG_PATH']: config_file}
        before = pack['fat_files'](baseline_fat, temporary / 'before', files)
        shutil.copyfile(baseline_fat, fat)
        for name in files:
            if name != pack['DATA_PATH']:
                subprocess.run(['mdel', '-i', str(fat), '::/' + name], check=True, capture_output=True)
        for name, path in files.items():
            subprocess.run(['mcopy', '-m', '-o', '-i', str(fat), str(path), '::/' + name], check=True, capture_output=True)
            assert pack['read_fat_file'](fat, name) == path.read_bytes()
        after = pack['fat_files'](fat, temporary / 'after', files)
        assert before == after
    combined = shim + firmware + fat.read_bytes()
    kernel_field = gzip.compress(combined, compresslevel=9, mtime=0) + dtb
    header = bytearray(baseline.read_bytes()[:4096])
    struct.pack_into('<I', header, 8, len(kernel_field))
    raw_image = bytes(header) + kernel_field
    raw_image += bytes(pack['align'](len(raw_image)) - len(raw_image)) + signature
    recovered = zlib.decompressobj(31)
    assert recovered.decompress(raw_image[4096:4096 + len(kernel_field)]) == combined
    assert recovered.eof and recovered.unused_data == dtb
    assert raw_image[pack['align'](4096 + len(kernel_field)):] == signature
    output.write_bytes(raw_image)
    report = dict(image=str(output), image_bytes=len(raw_image), image_sha256=hashlib.sha256(raw_image).hexdigest(),
                  matched_userland=str(ROOT_IMAGE), matched_userland_sha256=ROOT_SHA256,
                  payload_kernel_sha256=digest(kernel), payload_kernel_bytes=len(raw_kernel),
                  trust_sha256=TRUST_SHA256, data=seed_report, owned_memory_bytes=owned_memory_bytes,
                  packed_ramdisk=packed_ramdisk,
                  old_overlay_not_opened=True, physical_store_writes_disabled=True,
                  ipad_model='iPad7,1', target_type='J120', product_idiom='pad',
                  root_volume_uuid=OS_UUID, darwinboot_load_layout=load_layout,
                  shim_sha256=hashlib.sha256(shim).hexdigest(), fd_sha256=hashlib.sha256(firmware).hexdigest(),
                  dtb_sha256=hashlib.sha256(dtb).hexdigest(), unchanged_firmware_chain=True,
                  other_fat_files=after, payload_kernel_arguments=changed_args,
                  instruction_relocation_complete=prelink['instruction_relocation_complete'],
                  abi_qualified=prelink['abi_qualified'], register_dataflow_qualified=prelink['register_dataflow_qualified'],
                  loadable=prelink['loadable'], runtime_qualified=False, hardware_tested=False,
                  no_apple_userspace_instruction_fixups=True)
    (image_directory / 'boot.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: report[key] for key in ('image', 'image_bytes', 'image_sha256', 'payload_kernel_bytes')}, indent=2), flush=True)


if __name__ == '__main__':
    main()
