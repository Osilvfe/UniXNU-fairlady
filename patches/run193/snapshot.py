import hashlib
import io
import json
from pathlib import Path
import tarfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run193/analysis'


def sha256(raw):
    return hashlib.sha256(raw).hexdigest()


def main():
    target = ANALYSIS / 'source-snapshot.tar.gz'
    if target.exists():
        raise ValueError('Refuse to overwrite Run193 snapshot')
    baseline = DEVICE / 'out/current/run192/analysis/source-snapshot.tar.gz'
    assert sha256(baseline.read_bytes()) == '2c0880098e73b972895ad76206b14374482f8df2553e4e7bb3f9a3eece187f52'
    contents = {}
    with tarfile.open(baseline, 'r|gz') as archive:
        for entry in archive:
            if not entry.isfile():
                continue
            assert not Path(entry.name).is_absolute() and '..' not in Path(entry.name).parts
            contents[entry.name] = archive.extractfile(entry).read()
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    paths = {DEVICE / name for name in build['source_sha256']}
    for folder in (DEVICE / 'patches/run193', ANALYSIS):
        paths.update(path for path in folder.rglob('*') if path.is_file() and '__pycache__' not in path.parts
                     and path.suffix in ('.json', '.py', '.cpp', '.c', '.h', '.patch', '.md', '.txt', '.log', '.d', '.inc', '.jpg', '.xml'))
    paths.update(DEVICE / name for name in ('README.md', 'docs/README.md', 'docs/current-boot.md',
        'docs/workspace-layout.md', 'docs/history/run192-resource-vm.md', 'docs/gpu-render-next.md', 'docs/history/run193-gpu-compose.md', 'docs/gpu-iosurface-next.md', 'patches/run192/hardware-20261108-1235.json', 'out/current/run192/analysis/run192-20261108-1235.jpg', 'patches/README.md', 'patches/catalog.json',
        'out/current/run193/build/fairlady/kernel/link.filelist', 'out/current/run193/image/boot.json',
        'out/current/run193/image/unixnu.toml', 'out/current/run193/prelink/kernel.prelinked.json'))
    paths.update(path for path in (DEVICE / 'out/current/run193/user').rglob('*') if path.is_file())
    paths.update(path for path in (DEVICE / 'patches/run182').rglob('*') if path.is_file() and '__pycache__' not in path.parts)
    for path in paths:
        assert path.is_file() and not path.is_symlink(), path
        contents[str(path.relative_to(DEVICE))] = path.read_bytes()
    for name, expected in build['source_sha256'].items():
        assert sha256(contents[name]) == expected, name
    manifest = {name: dict(bytes=len(raw), sha256=sha256(raw)) for name, raw in sorted(contents.items())}
    with tarfile.open(target, 'x:gz', compresslevel=1) as archive:
        for name, raw in sorted(contents.items()):
            entry = tarfile.TarInfo(name)
            entry.size = len(raw)
            archive.addfile(entry, io.BytesIO(raw))
    with tarfile.open(target, 'r|gz') as archive:
        seen = set()
        for entry in archive:
            assert entry.name not in seen
            seen.add(entry.name)
            assert archive.extractfile(entry).read() == contents[entry.name], entry.name
        assert seen == set(contents)
    report = dict(files=len(contents), archive_sha256=sha256(target.read_bytes()),
        baseline_archive_unchanged=True, compiled_sources_verified=True,
        roundtrip_bytes_verified=True, manifest=manifest, hardware_tested=False)
    (ANALYSIS / 'source-snapshot-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: value for key, value in report.items() if key != 'manifest'}, indent=2))


if __name__ == '__main__':
    main()
