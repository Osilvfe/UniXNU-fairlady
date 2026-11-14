#!/usr/bin/env python3
"""Create a fresh, unencrypted, disposable APFS Data seed in a regular file."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess


DEVICE = Path(__file__).resolve().parents[1]
VOLUME_UUID = '8CA847AE-AF2D-4A76-B018-88F186C08488'
CONTAINER_UUID = '70F7720B-6C82-4FC0-8E0D-BF6C481AA38B'
PACKAGE_SHA256 = 'b34a05c92dfd87da9fdf8224512319e44bfdc02eaed2acfd6963cd3d2b33b0f6'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    output = args.output.resolve()
    if output.exists():
        raise SystemExit('Refuse to overwrite an existing Data seed')
    tools = DEVICE / 'out/user-tools/apfsprogs'
    package = tools / 'apfsprogs.pkg.tar.zst'
    if hashlib.sha256(package.read_bytes()).hexdigest() != PACKAGE_SHA256:
        raise SystemExit('APFS tools package differs from the Arch extra database pin')
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open('xb') as handle:
        handle.truncate(32 * 1024**2)
    subprocess.run([str(tools / 'usr/bin/mkapfs'), '-L', 'FairladyEphemeralData',
                    '-U', CONTAINER_UUID, '-u', VOLUME_UUID, str(output)], check=True)
    data = output.read_bytes()
    assert len(data) == 32 * 1024**2 and data[32:36] == b'NXSB'
    assert struct.unpack_from('<IQ', data, 36) == (4096, 8192)
    assert b'APSB' in data
    check = subprocess.run([str(tools / 'usr/bin/apfsck'), str(output)],
                           check=True, capture_output=True, text=True)
    listing = subprocess.check_output(['7z', 'l', str(output)], text=True)
    assert 'vol_uuid: ' + VOLUME_UUID.replace('-', '').lower() in listing
    assert 'num_files: 0' in listing and 'num_symlinks: 0' in listing
    report = dict(path=str(output), bytes=len(data), sha256=hashlib.sha256(data).hexdigest(),
                  volume_uuid=VOLUME_UUID, container_uuid=CONTAINER_UUID,
                  formatter='Arch extra apfsprogs 0.2.1-2', package_sha256=PACKAGE_SHA256,
                  apfsck_passed=True, formatter_check_output=check.stdout + check.stderr,
                  empty_seed=True, encrypted=False, keys_or_user_records_added=False,
                  guest_mutable=True, persistent=False, initial_seed_signature_verified=False,
                  original_os_inputs_modified=False, apple_apfs_mount_observed=False,
                  hardware_tested=False)
    output.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
