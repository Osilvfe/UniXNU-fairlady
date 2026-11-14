import hashlib
import json
from pathlib import Path, PurePosixPath
import runpy
import shutil
import struct
import subprocess
import sys


sys.path.insert(0, str(Path(__file__).resolve().parent))
from profile import ANALYSIS, BASE, CONTAINER_UUID, DATA_UUID, DEVICE, OS_UUID, OUTPUT, SYSTEM_UUID


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    for name in ('initial-var', 'data', 'owner-policy'):
        (OUTPUT / name).mkdir(parents=True, exist_ok=True)
    frozen = DEVICE / 'out/build-support/run92/sources'
    for source in frozen.rglob('*'):
        if source.is_file():
            destination = OUTPUT / source.relative_to(frozen)
            destination.parent.mkdir(parents=True, exist_ok=True)
            if not destination.exists():
                shutil.copy2(source, destination)
    listing = ANALYSIS / 'initial-var-list.txt'
    if not listing.exists():
        with listing.open('wb') as stream:
            subprocess.run(['7z', 'l', '-slt', '-ba', '-r',
                            str(DEVICE / 'out/ipsw/21H461/044-76040-038.dmg'), 'private/var/*'],
                           stdout=stream, check=True)
    entries = list(runpy.run_path(str(DEVICE / 'scripts/audit-fairlady-initial-var.py'))['inventory'](listing.read_text()).values())
    files = [entry for entry in entries if entry['kind'] == 'file']
    original = ANALYSIS / 'initial-var-originals'
    original.mkdir(exist_ok=True)
    selection = ANALYSIS / 'initial-var-files.txt'
    selection.write_text(''.join(entry['path'].lstrip('/') + '\n' for entry in files))
    arguments = ['7z', 'x', '-y', '-spd', '-o' + str(original),
                 str(DEVICE / 'out/ipsw/21H461/044-76040-038.dmg'), '@' + str(selection)]
    (ANALYSIS / 'initial-var-extract-command.json').write_text(json.dumps(arguments, indent=2) + '\n')
    with (ANALYSIS / 'initial-var-extract.log').open('wb') as stream:
        subprocess.run(arguments, cwd=DEVICE, stdout=stream, stderr=subprocess.STDOUT, check=True)
    entries.sort(key=lambda entry: (entry['kind'] != 'directory', len(PurePosixPath(entry['path']).parts), entry['path']))
    data, rows, seen = bytearray(), [], {'/private/var'}
    for entry in entries:
        path = entry['path']
        if (not path.startswith('/private/var/') or '..' in PurePosixPath(path).parts or
                '\n' in path or '\0' in path or len(path.encode()) >= 1024 or
                str(PurePosixPath(path).parent) not in seen):
            raise ValueError('Unsafe original var path: ' + path)
        if entry.get('bsd_flags', '') not in ('', 'UF_COMPRESSED'):
            raise ValueError('Unsupported original var flags: ' + path)
        offset, size = len(data), 0
        if entry['kind'] == 'directory':
            seen.add(path)
        elif entry['kind'] == 'file':
            source = original / path.lstrip('/')
            if source.is_symlink() or not source.is_file():
                raise ValueError('Missing original file: ' + path)
            content = source.read_bytes()
            if len(content) != entry['size']:
                raise ValueError('Original file length mismatch: ' + path)
            entry['sha256'] = hashlib.sha256(content).hexdigest()
            size = len(content)
            data.extend(content)
        elif entry['kind'] != 'symlink' or not entry['target'] or len(entry['target']) >= 1024:
            raise ValueError('Unsupported original var entry: ' + path)
        kind = {'directory': 1, 'file': 2, 'symlink': 3}[entry['kind']]
        target = json.dumps(entry['target']) if kind == 3 else '0'
        rows.append('    {%s, %s, %s, %u, %u, %u, %u, %u},' % (
            json.dumps(path), target, oct(entry['mode']).replace('0o', '0'),
            entry['uid'], entry['gid'], offset, size, kind))
    header = ('struct FairladyInitialVarEntry { const char *path, *target; unsigned mode, owner, group, offset, size, kind; };\n'
              f'enum {{ FAIRLADY_INITIAL_VAR_COUNT = {len(entries)} }};\n'
              'static const struct FairladyInitialVarEntry fairlady_initial_var_entries[] = {\n' + '\n'.join(rows) + '\n};\n'
              'static const uint8_t fairlady_initial_var_bytes[] = {\n')
    header += '\n'.join('    ' + ','.join(f'0x{value:02x}' for value in data[offset:offset + 32]) + ','
                        for offset in range(0, len(data), 32)) + '\n};\n'
    (OUTPUT / 'initial-var/FairladyInitialVarInput.h').write_text(header)
    report = dict(build='21H461', listing_sha256=digest(listing), entries=entries,
                  counts={kind: sum(entry['kind'] == kind for entry in entries) for kind in ('directory', 'file', 'symlink')},
                  file_bytes=len(data), content_sha256=hashlib.sha256(data).hexdigest(),
                  header_sha256=hashlib.sha256(header.encode()).hexdigest(),
                  source_os_sha256=digest(DEVICE / 'out/ipsw/21H461/044-76040-038.dmg'),
                  no_launch_policy_changes=True, no_setup_completion_flags_added=True,
                  compression_metadata_not_copied=True, hardware_tested=False)
    (ANALYSIS / 'initial-var-input.json').write_text(json.dumps(report, indent=2) + '\n')
    tools = DEVICE / 'out/user-tools/apfsprogs'
    if digest(tools / 'apfsprogs.pkg.tar.zst') != 'b34a05c92dfd87da9fdf8224512319e44bfdc02eaed2acfd6963cd3d2b33b0f6':
        raise ValueError('Unexpected APFS formatter package')
    seed = OUTPUT / 'data/ram-data.img'
    if seed.exists():
        raise ValueError('Refuse to overwrite an existing matched Data seed')
    with seed.open('xb') as stream:
        stream.truncate(32 * 1024**2)
    arguments = [str(tools / 'usr/bin/mkapfs'), '-L', 'Fairlady21H461RAM', '-U', CONTAINER_UUID, '-u', DATA_UUID, str(seed)]
    subprocess.run(arguments, check=True)
    check = subprocess.check_output([str(tools / 'usr/bin/apfsck'), str(seed)], stderr=subprocess.STDOUT, text=True)
    owner = runpy.run_path(str(DEVICE / 'scripts/build-fairlady-owner-policy.py'))
    with seed.open('rb') as stream:
        actual, block_size = owner['volume_uuid'](stream, 0)
        assert str(actual).upper() == DATA_UUID and block_size == 4096
    seed_report = dict(path=str(seed), bytes=seed.stat().st_size, sha256=digest(seed), volume_uuid=DATA_UUID,
                       container_uuid=CONTAINER_UUID, source_os_build='21H461', empty_seed=True, encrypted=False,
                       persistent=False, apfsck_passed=True, apfsck=check, old_data_reused=False)
    seed.with_suffix('.json').write_text(json.dumps(seed_report, indent=2) + '\n')
    (OUTPUT / 'volume-identities.h').write_text(
        f'#define XNU_OWNER_ROOT_VOLUME_UUID "{OS_UUID}"\n'
        f'#define XNU_OWNER_CACHE_VOLUME_UUID "{SYSTEM_UUID}"\n'
        f'#define XNU_OWNER_DATA_VOLUME_UUID "{DATA_UUID}"\n')
    print(json.dumps(dict(entries=len(entries), file_bytes=len(data), data_uuid=DATA_UUID), indent=2), flush=True)


if __name__ == '__main__':
    main()
