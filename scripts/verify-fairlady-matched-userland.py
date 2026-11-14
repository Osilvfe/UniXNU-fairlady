#!/usr/bin/env python3
"""Independently read back the new 21H461 root image and preserved old inputs."""
import hashlib
import json
from pathlib import Path
import plistlib
import runpy
import struct

from fairlady_layout import resolve_path


DEVICE = Path(__file__).resolve().parents[1]
ANALYSIS = resolve_path(DEVICE / 'out/run91-analysis')
IMAGE = resolve_path(DEVICE.parent / 'out/dual_sys/21H461/unixnu-root-21H461.img')
EXPECTED = {
    'OS': (6077580800, 'e5634d04a8ac35f024845f583394e0a35deb26a04cb0c00286a8674e25a9a4f2',
           '04769D26-2CA0-4825-B443-E2E5F88300F2'),
    'SystemOS': (3303014400, 'b4908cde41d23e6bc05e6af51a2c9eeb00cf0f863a6a18b1600c96a3fd70414f',
                 '8846FE78-2910-4297-AF97-D59BB6F8FC16'),
}


def digest(path):
    path = resolve_path(path)
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def range_digest(stream, offset, size):
    stream.seek(offset)
    sha = hashlib.sha256()
    while size:
        content = stream.read(min(size, 8 * 1024**2))
        if not content:
            raise ValueError('Truncated root window')
        sha.update(content)
        size -= len(content)
    return sha.hexdigest()


def main():
    report = json.loads(IMAGE.with_suffix('.json').read_text())
    owner = runpy.run_path(str(DEVICE / 'scripts/build-fairlady-owner-policy.py'))
    with IMAGE.open('rb') as stream:
        header = stream.read(4096)
        assert header[:8] == b'SHNGROOT'
        assert struct.unpack_from('<IIQ', header, 8) == (1, 2, IMAGE.stat().st_size)
        assert IMAGE.stat().st_size == report['image_bytes'] == 9382658048
        assert hashlib.sha256(header[:4064]).digest() == header[4064:]
        assert not any(header[24 + 2 * 128:4064])
        previous = 4096
        windows = []
        for index, name in enumerate(('OS', 'SystemOS')):
            raw_name, offset, size, block_size, flags, sha, reserved = struct.unpack_from('<32sQQII32s40s', header, 24 + index * 128)
            expected_size, expected_sha, expected_uuid = EXPECTED[name]
            assert raw_name == name.encode().ljust(32, b'\0') and block_size == 512 and flags == 1
            assert size == expected_size and offset % (1024**2) == 0 and offset >= previous
            assert size <= IMAGE.stat().st_size - offset and not any(reserved)
            stream.seek(previous)
            assert not any(stream.read(offset - previous))
            assert range_digest(stream, offset, size) == sha.hex() == expected_sha
            actual_uuid, apfs_block_size = owner['volume_uuid'](stream, offset)
            assert str(actual_uuid).upper() == expected_uuid and apfs_block_size == 4096
            entry = report['windows'][index]
            assert (entry['name'], entry['offset'], entry['size'], entry['sha256'], entry['volume_uuid']) == (
                name, offset, size, expected_sha, expected_uuid)
            windows.append(dict(name=name, bytes=size, offset=offset, uuid=expected_uuid, sha256=expected_sha))
            previous = offset + size
        stream.seek(previous)
        assert not any(stream.read())
    sha = digest(IMAGE)
    assert sha == report['image_sha256'] == 'fd43ee7035ce185ce4215ac93fdc006fd784a54b3b7442e21457c226cbe03093'
    version = plistlib.loads((ANALYSIS / 'SystemVersion.plist').read_bytes())
    assert (version['ProductVersion'], version['ProductBuildVersion']) == ('17.7.11', '21H461')
    manifest = plistlib.loads((ANALYSIS / 'BuildManifest.plist').read_bytes())
    assert 'iPad7,1' in manifest['SupportedProductTypes']
    assert not any(name.startswith('iPhone') for name in manifest['SupportedProductTypes'])
    assert digest(DEVICE / 'out/ipsw/21H461/kernelcache.decompressed') == 'f18b4df865405f2a287b84977d7aca745e056d656d9fc9df1662970ce2969de7'
    assert digest(ANALYSIS / '21H461-original-system.bundle') == '7416ca4f8377146626bb284e2133c76bee6cb4e3ee0af5d648b186235a7323a7'
    assert IMAGE.stat().st_size + 4 * 1024**2 < 0xfbdffe000
    old_image = resolve_path(DEVICE.parent / 'out/dual_sys/unixnu-root-full.img')
    old_report = json.loads(old_image.with_suffix('.json').read_text())
    assert old_report['build_version'] == '20H392' and old_image.stat().st_size == old_report['image_bytes'] == 8380219392
    with old_image.open('rb') as stream:
        for entry in old_report['windows']:
            assert range_digest(stream, entry['offset'], entry['size']) == entry['sha256']
    assert digest(DEVICE / 'out/run58-data/ram-data.img') == 'f88c589516222aa19e44d6a7fae3b3b761d5640fd1b405886b721a68dd82842f'
    assert digest(DEVICE.parent / 'UniXNU-fairlady-run90-persistent-data-boot.img') == 'd50d02159d988f6bb9a6052940ca63483024fcbb2d315c9e52ec3ddf98b52fac'
    result = dict(image=str(IMAGE), image_bytes=IMAGE.stat().st_size, image_sha256=sha,
                  full_window_readback=True, manifest_hash_and_layout_checked=True, windows=windows,
                  system_version_from_original_os=version, supported_products=manifest['SupportedProductTypes'],
                  matching_original_kernelcache_and_trust_pins=True, old_root_windows_rehashed_unchanged=True,
                  old_run90_boot_and_ram_seed_unchanged=True, dedicated_data_window_not_overlapped=True,
                  normal_shutdown_tested=False, phone_written=False, runtime_qualified=False,
                  run90_boot_incompatible=True, needs_matching_boot_and_fresh_data=True)
    (ANALYSIS / 'userland-validation.json').write_text(json.dumps(result, indent=2) + '\n')
    print('PASS: full SHNGROOT/OS/SystemOS readback, UUIDs, 21H461 SystemVersion, original trust/kernel pins, old root/boot/seed unchanged')


if __name__ == '__main__':
    main()
