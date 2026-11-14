#!/usr/bin/env python3
"""Compare the original initial var metadata with the actual RAM directory initializer."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re


ROOT = Path(__file__).resolve().parents[1]


def permissions(text):
    if len(text) != 10 or text[0] not in 'dl-':
        raise ValueError('Unsupported original mode: ' + text)
    mode = 0
    for index, character in enumerate(text[1:]):
        allowed = '-r' if index % 3 == 0 else '-w' if index % 3 == 1 else '-xtT' if index == 8 else '-xsS'
        if character not in allowed:
            raise ValueError('Invalid permission character')
        if character in 'rwxst':
            mode |= 1 << (8 - index)
        if character in 'sS':
            mode |= 0o4000 if index == 2 else 0o2000
        if character in 'tT':
            mode |= 0o1000
    return mode


def inventory(text):
    entries = {}
    for block in text.split('\n\n'):
        values = dict(line.split(' = ', 1) for line in block.splitlines() if ' = ' in line)
        path = values.get('Path', '')
        if not path.startswith('private/var/') or not values.get('Mode'):
            continue
        parts = PurePosixPath(path).parts
        if '..' in parts or '\x00' in path or PurePosixPath(path).is_absolute():
            raise ValueError('Unsafe original path')
        if parts[:3] == ('private', 'var', 'staged_system_apps'):
            continue
        path = '/' + path
        if path in entries:
            raise ValueError('Duplicate original path: ' + path)
        mode = values['Mode']
        entries[path] = dict(path=path, kind={'d': 'directory', '-': 'file', 'l': 'symlink'}[mode[0]],
                             mode=permissions(mode), uid=int(values['User ID']), gid=int(values['Group ID']),
                             size=int(values.get('Size') or 0), target=values.get('Symbolic Link') or None,
                             bsd_flags=values.get('BSD Flags') or '',
                             characteristics=values.get('Characteristics') or '')
    if not entries:
        raise ValueError('No initial var inventory')
    return entries


def compare(entries, source):
    start = source.index('native_owner_data_skeleton(')
    end = source.index('for (unsigned int', start)
    matches = re.findall(r'\{"([^"]+)", (0[0-7]+), (\d+), (\d+)\}', source[start:end])
    skeleton = {path: dict(mode=int(mode, 8), uid=int(uid), gid=int(gid)) for path, mode, uid, gid in matches}
    if not skeleton:
        raise ValueError('No actual directory initializer found')
    differences = []
    for path in sorted(set(entries) & set(skeleton)):
        original = entries[path]
        if original['kind'] != 'directory':
            raise ValueError('Initializer conflicts with original type: ' + path)
        expected = {key: original[key] for key in ('mode', 'uid', 'gid')}
        if expected != skeleton[path]:
            differences.append(dict(path=path, original=expected, skeleton=skeleton[path]))
    files = [entry for entry in entries.values() if entry['kind'] == 'file']
    return dict(original_entries=len(entries), original_directories=sum(entry['kind'] == 'directory' for entry in entries.values()),
                original_files=len(files), original_file_bytes=sum(entry['size'] for entry in files),
                original_symlinks=sum(entry['kind'] == 'symlink' for entry in entries.values()),
                skeleton_directories=len(skeleton), metadata_differences=differences,
                missing_original_directories=sorted(path for path, entry in entries.items()
                                                    if entry['kind'] == 'directory' and path not in skeleton),
                extra_skeleton_directories=sorted(set(skeleton) - set(entries)),
                missing_original_files=sorted(entry['path'] for entry in files),
                excluded_subtree='/private/var/staged_system_apps',
                compares_boot_initializer_only=True, runtime_daemon_creations_not_measured=True,
                data_equivalence_established=False)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--listing', type=Path, default=ROOT / 'out/run73-analysis/original-var-list.txt')
    parser.add_argument('--source', type=Path, default=ROOT / 'out/run73-build/fairlady/xnu-source/bsd/kern/kern_exec.c')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    listing, source = args.listing.read_bytes(), args.source.read_bytes()
    entries = inventory(listing.decode())
    report = compare(entries, source.decode())
    report.update(listing_sha256=hashlib.sha256(listing).hexdigest(),
                  kern_exec_sha256=hashlib.sha256(source).hexdigest(), entries=list(entries.values()))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: report[key] for key in (
        'original_entries', 'original_directories', 'original_files', 'original_file_bytes',
        'original_symlinks', 'skeleton_directories', 'metadata_differences')}, indent=2))


if __name__ == '__main__':
    main()
