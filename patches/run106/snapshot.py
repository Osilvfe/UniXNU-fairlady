import hashlib
import io
import json
from pathlib import Path
import tarfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run106/analysis'


def digest(content):
    return hashlib.sha256(content).hexdigest()


def main():
    archive = ANALYSIS / 'source-snapshot.tar.gz'
    if archive.exists():
        raise ValueError('Refuse to overwrite a Run106 source snapshot')
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    paths = {DEVICE / name for name in source['source_sha256']}
    paths.update(path for path in (DEVICE / 'patches/run106').rglob('*')
                 if path.is_file() and '__pycache__' not in path.parts)
    paths.update(path for path in (ANALYSIS / 'upstream').iterdir() if path.suffix in ('.md', '.json', '.cpp', '.py'))
    paths.update(path for path in ANALYSIS.glob('*.json') if not path.name.startswith('source-snapshot'))
    paths.update(DEVICE / name for name in (
        'README.md', 'docs/README.md', 'docs/current-boot.md', 'docs/workspace-layout.md',
        'docs/history/run105-idle-display.md', 'docs/history/run106-ram-keystore.md',
        'patches/README.md', 'patches/catalog.json', 'patches/run92/profile.py',
        'patches/run105/hardware-20261031-user-feedback.json',
        'drivers/AppleKeyStoreState/NativeKeyStoreEvents.cpp', 'drivers/AppleKeyStoreState/README.md',
        'out/reference-sheng-display/package/KeyStoreProbe.cpp', 'out/reference-sheng-display/board.toml',
        'out/current/run106/build/fairlady/kernel/link.filelist',
        'out/current/run106/image/boot.json', 'out/current/run106/image/unixnu.toml',
        'out/current/run106/prelink/kernel.prelinked.json'))
    content = {}
    for path in sorted(paths):
        relative = str(path.relative_to(DEVICE))
        assert path.is_file() and not path.is_symlink(), path
        assert '/private/' not in relative and path.suffix not in ('.pem', '.key', '.p12'), relative
        raw = path.read_bytes()
        assert b'PRIVATE ' + b'KEY-----' not in raw, relative
        content[relative] = raw
    manifest = {name: dict(bytes=len(raw), sha256=digest(raw)) for name, raw in content.items()}
    manifest_bytes = (json.dumps(manifest, indent=2, ensure_ascii=False) + '\n').encode()
    with tarfile.open(archive, 'w:gz') as output:
        for name, raw in [*content.items(), ('snapshot-manifest.json', manifest_bytes)]:
            entry = tarfile.TarInfo(name)
            entry.size = len(raw)
            entry.mode = 0o644
            output.addfile(entry, io.BytesIO(raw))
    with tarfile.open(archive, 'r:gz') as incoming:
        assert set(incoming.getnames()) == set(manifest) | {'snapshot-manifest.json'}
        assert json.load(incoming.extractfile('snapshot-manifest.json')) == manifest
        for name, expected in manifest.items():
            raw = incoming.extractfile(name).read()
            assert dict(bytes=len(raw), sha256=digest(raw)) == expected, name
    report = dict(path=str(archive.relative_to(DEVICE)), sha256=digest(archive.read_bytes()),
                  source_and_evidence_files=len(manifest), roundtrip_verified=True,
                  private_keys_included=False, standalone_clean_build=False,
                  old_release_snapshots_untouched=True, phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'source-snapshot-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
