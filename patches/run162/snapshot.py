import hashlib
import io
import json
from pathlib import Path
import tarfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run162/analysis'


def sha256(raw):
    return hashlib.sha256(raw).hexdigest()


def main():
    target = ANALYSIS / 'source-snapshot.tar.gz'
    if target.exists():
        raise ValueError('Refuse to overwrite Run162 snapshot')
    baseline = DEVICE / 'out/current/run160/analysis/source-snapshot.tar.gz'
    assert sha256(baseline.read_bytes()) == '3267d5d69d65960d9167df141c59e34e9937876cc6eae72bb5adeb185580c197'
    contents = {}
    with tarfile.open(baseline, 'r:gz') as archive:
        for entry in archive:
            if not entry.isfile():
                continue
            assert not Path(entry.name).is_absolute() and '..' not in Path(entry.name).parts
            contents[entry.name] = archive.extractfile(entry).read()
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    paths = {DEVICE / name for name in build['source_sha256']}
    for folder in (DEVICE / 'patches/run161', DEVICE / 'patches/run162', ANALYSIS):
        paths.update(path for path in folder.rglob('*') if path.is_file() and '__pycache__' not in path.parts
                     and path.suffix in ('.json', '.py', '.cpp', '.c', '.h', '.patch', '.md', '.txt', '.log'))
    paths.update(DEVICE / name for name in ('README.md', 'docs/README.md', 'docs/current-boot.md',
        'docs/gpu-secure-memory.md', 'docs/stock-gpu-reference.md', 'docs/gpu-start-audit.md',
        'docs/history/run162-secure-memory.md', 'patches/README.md', 'patches/catalog.json',
        'out/current/run162/build/fairlady/kernel/link.filelist',
        'out/current/run162/image/boot.json', 'out/current/run162/image/unixnu.toml',
        'out/current/run162/prelink/kernel.prelinked.json'))
    for path in paths:
        assert path.is_file() and not path.is_symlink(), path
        contents[str(path.relative_to(DEVICE))] = path.read_bytes()
    for name, expected in build['source_sha256'].items():
        assert sha256(contents[name]) == expected, name
    manifest = {name: dict(bytes=len(raw), sha256=sha256(raw)) for name, raw in sorted(contents.items())}
    with tarfile.open(target, 'x:gz') as archive:
        for name, raw in sorted(contents.items()):
            entry = tarfile.TarInfo(name)
            entry.size = len(raw)
            archive.addfile(entry, io.BytesIO(raw))
    with tarfile.open(target, 'r:gz') as archive:
        assert {entry.name for entry in archive} == set(contents)
        for entry in archive:
            assert archive.extractfile(entry).read() == contents[entry.name], entry.name
    report = dict(files=len(contents), archive_sha256=sha256(target.read_bytes()),
        baseline_archive_unchanged=True, compiled_sources_verified=True,
        roundtrip_bytes_verified=True, manifest=manifest, hardware_tested=False)
    (ANALYSIS / 'source-snapshot-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps({key: value for key, value in report.items() if key != 'manifest'}, indent=2))
    return report


if __name__ == '__main__':
    main()
