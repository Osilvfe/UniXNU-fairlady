#!/usr/bin/env python3
"""Build an isolated, unchanged 21H461 OS/SystemOS SHNGROOT image on Linux."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import plistlib
import runpy
import struct
import sys
import threading
import time
import tomllib
import zipfile
import zlib

import requests

from fairlady_layout import resolve_path


DEVICE = Path(__file__).resolve().parents[1]
CONTROLLER = DEVICE / 'out/linux-controller'
sys.path.insert(0, str(CONTROLLER / 'scripts'))
from unixnu.ipsw import RangeFile
from unixnu import udif

MIB = 1024**2


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def save_json(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n')


def get_range(url, first, length, total):
    if first < 0 or length <= 0 or first >= total or length > total - first:
        raise ValueError('HTTP range outside the IPSW')
    last = first + length - 1
    for attempt in range(5):
        try:
            response = requests.get(url, headers={'Range': f'bytes={first}-{last}',
                                                  'Accept-Encoding': 'identity'}, timeout=(20, 120))
            response.raise_for_status()
            expected = f'bytes {first}-{last}/{total}'
            if response.status_code != 206 or response.headers.get('Content-Range') != expected:
                raise ValueError(f'Wrong HTTP range: {response.status_code}, {response.headers.get("Content-Range")} != {expected}')
            if len(response.content) != length:
                raise ValueError('Short HTTP range')
            return response.content
        except (requests.RequestException, ValueError):
            if attempt == 4:
                raise
            time.sleep(1 + attempt)


class CheckedRangeFile(RangeFile):
    def _block(self, index):
        if index not in self.cache:
            if len(self.cache) >= 4:
                self.cache.pop(next(iter(self.cache)))
            first = index * self.block
            self.cache[index] = get_range(self.url, first, min(self.block, self.size - first), self.size)
        return self.cache[index]


def identity_for(manifest, spec):
    if (manifest['ProductVersion'], manifest['ProductBuildVersion']) != ('17.7.11', '21H461'):
        raise ValueError('Wrong IPSW version')
    if spec['product'] not in manifest['SupportedProductTypes']:
        raise ValueError('Wrong IPSW product')
    matches = [value for value in manifest['BuildIdentities']
               if value['Info']['DeviceClass'] == spec['device_class']
               and value['Info']['RestoreBehavior'] == 'Erase'
               and int(value['ApChipID'], 16) == spec['chip_id']
               and int(value['ApBoardID'], 16) == spec['board_id']]
    if len(matches) != 1:
        raise ValueError('Expected exactly one matching Erase identity')
    return matches[0]


def member_extent(source, info):
    source.seek(info.header_offset)
    header = source.read(30)
    if header[:4] != b'PK\x03\x04':
        raise ValueError('Bad ZIP local header')
    flags, compression = struct.unpack_from('<HH', header, 6)
    name_length, extra_length = struct.unpack_from('<HH', header, 26)
    name = source.read(name_length).decode('utf-8' if flags & 0x800 else 'cp437')
    if flags & 1 or compression != info.compress_type or name != info.filename:
        raise ValueError('ZIP local header differs from central directory')
    return info.header_offset + 30 + name_length + extra_length


def extract_member(source, archive, component, member, expected, cache, workers):
    info = archive.getinfo(member)
    target = cache / Path(member).name
    if target.is_file():
        if target.stat().st_size != info.file_size or expected and digest(target) != expected:
            raise ValueError('Existing component differs: ' + str(target))
        if not expected:
            crc = 0
            with target.open('rb') as stream:
                while content := stream.read(8 * MIB):
                    crc = zlib.crc32(content, crc)
            if crc != info.CRC:
                raise ValueError('Existing component CRC differs: ' + str(target))
        return target
    if info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
        raise ValueError('Unsupported ZIP compression')
    first = member_extent(source, info)
    if first < 0 or info.compress_size <= 0 or info.compress_size > source.size - first:
        raise ValueError('ZIP member outside the IPSW')
    parts = cache / (target.name + '.ranges')
    parts.mkdir(exist_ok=True)
    ranges = [(offset, min(16 * MIB, info.compress_size - offset))
              for offset in range(0, info.compress_size, 16 * MIB)]
    progress = {'bytes': 0, 'last': 0.0}
    lock = threading.Lock()
    started = time.monotonic()

    def fetch(item):
        offset, count = item
        path = parts / f'{offset:016x}-{count:x}'
        if not path.is_file() or path.stat().st_size != count:
            content = get_range(source.url, first + offset, count, source.size)
            partial = path.with_suffix('.partial')
            partial.write_bytes(content)
            partial.replace(path)
        with lock:
            progress['bytes'] += count
            now = time.monotonic()
            if now - progress['last'] > 5 or progress['bytes'] == info.compress_size:
                elapsed = now - started
                print(f'{component}: {progress["bytes"] / MIB:.0f}/{info.compress_size / MIB:.0f} MiB, '
                      f'{progress["bytes"] / MIB / max(elapsed, .01):.1f} MiB/s', flush=True)
                progress['last'] = now
        return path

    with ThreadPoolExecutor(max_workers=workers) as executor:
        downloaded = list(executor.map(fetch, ranges))
    partial = target.with_suffix(target.suffix + '.partial')
    sha = hashlib.sha256()
    crc, written = 0, 0
    decoder = zlib.decompressobj(-15) if info.compress_type == zipfile.ZIP_DEFLATED else None
    with partial.open('wb') as output:
        for path in downloaded:
            with path.open('rb') as stream:
                while packed := stream.read(2 * MIB):
                    content = decoder.decompress(packed) if decoder else packed
                    if written + len(content) > info.file_size:
                        raise ValueError('ZIP output exceeds declared size')
                    output.write(content)
                    sha.update(content)
                    crc = zlib.crc32(content, crc)
                    written += len(content)
        if decoder and (not decoder.eof or decoder.unused_data or decoder.unconsumed_tail):
            raise ValueError('ZIP deflate stream incomplete or trailing data')
        output.flush()
        os.fsync(output.fileno())
    if written != info.file_size or crc != info.CRC or expected and sha.hexdigest() != expected:
        raise ValueError('IPSW component size/CRC32/SHA256 mismatch: ' + member)
    partial.replace(target)
    save_json(target.with_suffix(target.suffix + '.json'), dict(component=component, member=member,
              bytes=written, sha256=sha.hexdigest(), zip_crc32=f'{crc:08x}', source=source.url,
              pinned_sha256=expected, original_unchanged=True))
    return target


def verify_components(paths, identity):
    report = {}
    for component, path in paths.items():
        expected = identity['Manifest'][component].get('Digest')
        if not expected or len(expected) not in (20, 32, 48):
            raise ValueError('Unsupported BuildManifest digest: ' + component)
        algorithm = {20: 'sha1', 32: 'sha256', 48: 'sha384'}[len(expected)]
        with path.open('rb') as stream:
            actual = hashlib.file_digest(stream, algorithm).digest()
        if actual != expected:
            raise ValueError('BuildManifest digest mismatch: ' + component)
        report[component] = dict(path=str(path), algorithm=algorithm, digest=actual.hex(), matched=True)
    return report


def build_trust(paths, profile, output):
    helper = runpy.run_path(str(DEVICE / 'scripts/build-fairlady-system-trust.py'))
    modules, report = [], []
    for component in ('StaticTrustCache', 'Cryptex1,SystemTrustCache'):
        path = paths[component]
        module = helper['im4p_payload'](path.read_bytes())
        entries = helper['module_entries'](module)
        report.append(dict(component=component, source=str(path), source_sha256=digest(path),
                           module_sha256=hashlib.sha256(module).hexdigest(), entries=len(entries)))
        modules.append(module)
    bundle = struct.pack('<III', 2, 12, 12 + len(modules[0])) + b''.join(modules)
    sha = hashlib.sha256(bundle).hexdigest()
    if sha not in profile['payload']['trust_cache_sha256']:
        raise ValueError('Original trust bundle differs from the OS profile pin')
    target = output / '21H461-original-system.bundle'
    if target.exists() and target.read_bytes() != bundle:
        raise ValueError('Refuse to replace a different trust bundle')
    target.write_bytes(bundle)
    save_json(output / 'original-trust.json', dict(build='21H461', bundle=str(target), bytes=len(bundle),
              sha256=sha, modules=report, entries_added=False, modules_modified=False,
              profile_pin_matched=True, digest_check_is_not_apple_manifest_signature_verification=True))
    return target


def build_root(sources, output, report_path, spec, identity, manifest_hash):
    if output.exists() or report_path.exists():
        raise ValueError('Refuse to overwrite an existing userland image/report')
    if [name for name, _ in sources] != ['OS', 'SystemOS']:
        raise ValueError('Require the original OS and SystemOS windows, in order')
    layout, position = [], MIB
    for name, path in sources:
        image = udif.Image(path)
        if image.size < 4096 or image.size % 512:
            raise ValueError('Invalid raw window size')
        layout.append((name, path, image, position))
        position += (image.size + MIB - 1) // MIB * MIB
    if position + 4 * MIB >= 0xfbdffe000:
        raise ValueError('New root would overlap the existing Run90 Data window')
    output.parent.mkdir(parents=True, exist_ok=True)
    partial = output.with_suffix('.img.partial')
    if partial.exists():
        raise ValueError('Previous partial root image exists; inspect it before retrying')
    entries = []
    with partial.open('xb+') as stream:
        stream.truncate(position)
        for name, path, image, offset in layout:
            print(f'Decoding {name}: {image.size} bytes at {offset:#x}', flush=True)
            sha, written = hashlib.sha256(), 0
            stream.seek(offset)
            for content in image.blocks():
                stream.write(content)
                sha.update(content)
                written += len(content)
            if written != image.size:
                raise ValueError('Decoded raw window size mismatch')
            entries.append(dict(name=name, offset=offset, size=written, sha256=sha.hexdigest(),
                                source=str(path), source_sha256=digest(path)))
            print(f'{name}: {sha.hexdigest()}', flush=True)
        header = bytearray(4096)
        header[:8] = b'SHNGROOT'
        struct.pack_into('<IIQ', header, 8, 1, len(entries), position)
        for index, entry in enumerate(entries):
            struct.pack_into('<32sQQII32s40s', header, 24 + 128 * index, entry['name'].encode(),
                             entry['offset'], entry['size'], 512, 1, bytes.fromhex(entry['sha256']), bytes(40))
        header[4064:] = hashlib.sha256(header[:4064]).digest()
        stream.seek(0)
        stream.write(header)
        stream.flush()
        os.fsync(stream.fileno())
    helper = runpy.run_path(str(DEVICE / 'scripts/build-fairlady-owner-policy.py'))
    with partial.open('rb') as stream:
        for entry in entries:
            volume_uuid, block_size = helper['volume_uuid'](stream, entry['offset'])
            entry.update(volume_uuid=str(volume_uuid).upper(), apfs_block_size=block_size)
            if block_size != 4096:
                raise ValueError('Expected actual 4K APFS blocks')
    sha = digest(partial)
    partial.rename(output)
    report = dict(image=str(output), image_bytes=position, image_sha256=sha, build_version='21H461',
                  product_version='17.7.11', product=spec['product'], device_class=spec['device_class'],
                  source_url=spec['url'], build_manifest_sha256=manifest_hash,
                  unique_erase_identity=True, hardware=identity['Info']['DeviceClass'], windows=entries,
                  root_content_modified=False, source_fixups_applied=False, security_checks_disabled=False,
                  existing_20h392_image_overwritten=False, phone_modified=False, hardware_tested=False,
                  safe_with_run90_boot=False, boot_pairing_required=True,
                  old_persistent_data_must_not_be_reused=True,
                  existing_data_relative_offset=0xfbdffe000,
                  existing_data_overlap=False)
    save_json(report_path, report)
    print(f'Userland image complete: {output}\nSHA256 {sha}', flush=True)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--profile', type=Path, default=DEVICE.parent / 'UniXNU/profiles/os/ipados-17.7.11-21H461/profile.toml')
    parser.add_argument('--cache', type=Path, default=DEVICE / 'out/ipsw/21H461')
    parser.add_argument('--output', type=Path, default=resolve_path(DEVICE.parent / 'out/dual_sys/21H461/unixnu-root-21H461.img'))
    parser.add_argument('--analysis', type=Path, default=resolve_path(DEVICE / 'out/run91-analysis'))
    parser.add_argument('--proxy')
    parser.add_argument('--workers', type=int, default=6)
    parser.add_argument('--download-only', action='store_true')
    args = parser.parse_args()
    if args.proxy:
        os.environ.update(HTTP_PROXY=args.proxy, HTTPS_PROXY=args.proxy)
    os.environ['UNIXNU_TOOLCHAIN'] = str(DEVICE / 'out/linux-toolchain')
    profile = tomllib.loads(args.profile.read_text())
    spec = profile['ipsw']
    if (spec['build'], spec['version'], spec['product'], spec['device_class']) != ('21H461', '17.7.11', 'iPad7,1', 'j120ap'):
        raise ValueError('Require the exact existing kernel/component OS profile')
    args.cache.mkdir(parents=True, exist_ok=True)
    args.analysis.mkdir(parents=True, exist_ok=True)
    source = CheckedRangeFile(spec['url'], block=MIB)
    archive = zipfile.ZipFile(source)
    manifest_data = archive.read('BuildManifest.plist')
    manifest = plistlib.loads(manifest_data)
    identity = identity_for(manifest, spec)
    (args.analysis / 'BuildManifest.plist').write_bytes(manifest_data)
    (args.analysis / 'Restore.plist').write_bytes(archive.read('Restore.plist'))
    paths = {}
    for component in ('StaticTrustCache', 'Cryptex1,SystemTrustCache', 'DeviceTree', 'OS', 'Cryptex1,SystemOS'):
        member = identity['Manifest'][component]['Info']['Path']
        paths[component] = extract_member(source, archive, component, member,
            spec['sha256'].get(Path(member).name), args.cache, args.workers)
    save_json(args.analysis / 'manifest-digests.json', verify_components(paths, identity))
    build_trust(paths, profile, args.analysis)
    save_json(args.analysis / 'input-components.json', dict(profile_sha256=digest(args.profile),
              controller_udif_sha256=digest(CONTROLLER / 'scripts/unixnu/udif.py'),
              build_manifest_sha256=hashlib.sha256(manifest_data).hexdigest(),
              source_url=spec['url'], source_bytes=source.size,
              components={key: {'path': str(path), 'bytes': path.stat().st_size, 'sha256': digest(path)}
                          for key, path in paths.items()}))
    if not args.download_only:
        build_root([('OS', paths['OS']), ('SystemOS', paths['Cryptex1,SystemOS'])],
                   args.output, args.output.with_suffix('.json'), spec, identity,
                   hashlib.sha256(manifest_data).hexdigest())


if __name__ == '__main__':
    main()
