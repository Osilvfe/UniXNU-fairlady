#!/usr/bin/env python3
"""Generate immutable initial-var source input from the audited original 20H392 files."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath


ROOT = Path(__file__).resolve().parents[1]
LISTING_SHA256 = '380ab96754a49e8e94385f0293c0136b9e0e623c6cdea22ac36f6af4fb4b3d61'


def generate(audit, files):
    if audit.get('listing_sha256') != LISTING_SHA256 or not audit.get('all_36_original_files_read_back'):
        raise ValueError('Require the audited original 20H392 initial var')
    entries = audit['entries']
    if len(entries) != 197 or len({entry['path'] for entry in entries}) != 197:
        raise ValueError('Unexpected or duplicate original entries')
    counts = {kind: sum(entry['kind'] == kind for entry in entries) for kind in ('directory', 'file', 'symlink')}
    if counts != dict(directory=160, file=36, symlink=1):
        raise ValueError('Unexpected original entry types')
    entries = sorted(entries, key=lambda entry: (entry['kind'] != 'directory', len(PurePosixPath(entry['path']).parts), entry['path']))
    data = bytearray()
    rows = []
    seen = {'/private/var'}
    for entry in entries:
        path = entry['path']
        if not path.startswith('/private/var/') or '..' in PurePosixPath(path).parts or '\x00' in path or len(path.encode()) >= 1024:
            raise ValueError('Unsafe initial-var path')
        if PurePosixPath(path).parent.as_posix() not in seen:
            raise ValueError('Initial-var parent absent or not a directory')
        if entry.get('bsd_flags', '') not in ('', 'UF_COMPRESSED'):
            raise ValueError('Unsupported original BSD flags')
        offset, size = len(data), 0
        if entry['kind'] == 'directory':
            seen.add(path)
        elif entry['kind'] == 'file':
            source = files / path.lstrip('/')
            if source.is_symlink() or not source.is_file():
                raise ValueError('Original file missing or substituted: ' + path)
            content = source.read_bytes()
            if len(content) != entry['size'] or hashlib.sha256(content).hexdigest() != entry.get('sha256'):
                raise ValueError('Original file hash mismatch: ' + path)
            size = len(content)
            data.extend(content)
        elif entry['target'] != '/var/db/timezone/zoneinfo/US/Pacific':
            raise ValueError('Unexpected original symlink target')
        kind = {'directory': 1, 'file': 2, 'symlink': 3}[entry['kind']]
        target = json.dumps(entry['target']) if kind == 3 else '0'
        rows.append('    {%s, %s, %s, %s, %s, %s, %s, %s},' % (
            json.dumps(path), target, oct(entry['mode']).replace('0o', '0'), entry['uid'], entry['gid'], offset, size, kind))
    if len(data) != 589907:
        raise ValueError('Unexpected original content size')
    header = ('struct FairladyInitialVarEntry { const char *path, *target; unsigned mode, owner, group, offset, size, kind; };\n'
              'enum { FAIRLADY_INITIAL_VAR_COUNT = 197 };\n'
              'static const struct FairladyInitialVarEntry fairlady_initial_var_entries[] = {\n' + '\n'.join(rows) + '\n};\n'
              'static const uint8_t fairlady_initial_var_bytes[] = {\n')
    header += '\n'.join('    ' + ','.join(f'0x{value:02x}' for value in data[offset:offset + 32]) + ','
                        for offset in range(0, len(data), 32)) + '\n};\n'
    return header, counts, hashlib.sha256(data).hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--audit', type=Path, default=ROOT / 'out/run77-analysis/initial-var-audit.json')
    parser.add_argument('--files', type=Path, default=ROOT / 'out/run77-analysis/initial-var-originals')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.output.exists():
        raise ValueError('Refuse to overwrite generated source input')
    header, counts, content_hash = generate(json.loads(args.audit.read_text()), args.files)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(header)
    report = dict(original_build='20H392', listing_sha256=LISTING_SHA256,
                  audit_sha256=hashlib.sha256(args.audit.read_bytes()).hexdigest(), counts=counts,
                  file_bytes=589907, original_content_sha256=content_hash,
                  generated_header_sha256=hashlib.sha256(header.encode()).hexdigest(),
                  compressed_source_files_decoded=True, compression_metadata_not_copied=True,
                  apple_keys_added=False, launch_policy_modified=False, hardware_tested=False)
    args.output.with_suffix('.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
