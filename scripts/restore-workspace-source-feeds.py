import hashlib
import json
import os
from pathlib import Path
import tarfile

from fairlady_layout import DEVICE, relocate


def main():
    maintenance = DEVICE / 'archive/maintenance'
    records = json.loads((maintenance / 'snapshot.json').read_text())['files']
    prefix = 'UniXNU-fairlady/out/run69-build/feeds/'
    wanted = {name: value for name, value in records.items() if name.startswith(prefix)}
    checksums = {value['sha256'] for value in wanted.values() if 'sha256' in value}
    contents, modes = {}, {}
    with tarfile.open(maintenance / 'historical-sources-and-evidence.tar.gz', 'r|gz') as archive:
        for member in archive:
            if member.name in wanted:
                modes[member.name] = member.mode & 0o777
            if member.isfile():
                checksum = records[member.name].get('sha256')
                if checksum in checksums and checksum not in contents:
                    content = archive.extractfile(member).read()
                    assert hashlib.sha256(content).hexdigest() == checksum
                    contents[checksum] = content
    assert set(contents) == checksums
    layout_path = maintenance / 'layout.json'
    layout = json.loads(layout_path.read_text())
    destination = DEVICE / 'out/build-support/feeds'
    layout['moves'][str(DEVICE / 'out/run69-build/feeds')] = str(destination)
    layout_path.write_text(json.dumps(layout, indent=2, ensure_ascii=False) + '\n')
    retained_path = maintenance / 'retained-sha256.json'
    retained = json.loads(retained_path.read_text())
    for name, record in wanted.items():
        relative = Path(name[len(prefix):])
        assert not relative.is_absolute() and '..' not in relative.parts
        path = destination / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        if 'symlink' in record:
            target = relocate(record['symlink'])
            if path.is_symlink():
                assert os.readlink(path) == target
            else:
                assert not path.exists()
                path.symlink_to(target)
        else:
            content = contents[record['sha256']]
            if path.exists():
                assert hashlib.sha256(path.read_bytes()).hexdigest() == record['sha256']
            else:
                path.write_bytes(content)
                path.chmod(modes[name])
            retained[str(path)] = record['sha256']
    repaired = []
    sdk = DEVICE / 'out/build-support/xnu-sdk'
    for path in (sdk / 'refer').iterdir():
        if path.is_symlink():
            target = os.readlink(path)
            replacement = relocate(target)
            if replacement != target:
                path.unlink()
                path.symlink_to(replacement)
                repaired.append(str(path))
    removed = []
    for path in (sdk / 'build/xnu/ios-obj').glob('mach.development*'):
        if path.is_symlink() and not path.exists():
            path.unlink()
            removed.append(str(path))
    retained_path.write_text(json.dumps(retained, indent=2) + '\n')
    report = dict(restored_source_entries=len(wanted), restored_content_bytes=sum(len(value) for value in contents.values()),
                  checksum_verified=True, repaired_sdk_references=repaired, obsolete_output_links_removed=removed)
    (maintenance / 'restored-source-feeds.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
