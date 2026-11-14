import hashlib
import io
import json
from pathlib import Path
import tarfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run216/analysis'


def sha256(raw):
    return hashlib.sha256(raw).hexdigest()


def main():
    target = ANALYSIS / 'source-snapshot.tar.gz'
    if target.exists():
        raise ValueError('Refuse to overwrite Run212 snapshot')
    baseline = DEVICE / 'out/current/run215/analysis/source-snapshot.tar.gz'
    assert sha256(baseline.read_bytes()) == 'bba071360d2ba05e36235cfe6cde9f6fc8c92541473854dfcf6f902ab39e092f'
    contents = {}
    with tarfile.open(baseline, 'r|gz') as archive:
        for entry in archive:
            if not entry.isfile():
                continue
            assert not Path(entry.name).is_absolute() and '..' not in Path(entry.name).parts
            contents[entry.name] = archive.extractfile(entry).read()
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    paths = {DEVICE / name for name in build['source_sha256']}
    for folder in (DEVICE / 'patches/run216', ANALYSIS):
        paths.update(path for path in folder.rglob('*') if path.is_file() and '__pycache__' not in path.parts
                     and path.suffix in ('.json', '.py', '.cpp', '.c', '.h', '.patch', '.md', '.txt', '.log', '.d', '.inc', '.jpg', '.xml', '.mm', '.rs', '.toml'))
    paths.update(DEVICE / name for name in ('README.md', 'docs/README.md', 'docs/current-boot.md',
        'docs/workspace-layout.md', 'docs/history/run198-surface-cache.md', 'docs/gpu-render-next.md', 'docs/history/run216-cpulimit-blocking-wait.md', 'docs/history/run215-probe-liveness.md', 'docs/gpu-iosurface-next.md', 'patches/README.md', 'patches/catalog.json',
        'out/current/run216/build/fairlady/kernel/link.filelist', 'out/current/run216/image/boot.json',
        'out/current/run216/image/unixnu.toml', 'out/current/run216/prelink/kernel.prelinked.json'))
    paths.update(DEVICE / name for name in ('patches/run160/reference/adreno_hfi.h',
        'patches/run160/reference/adreno_gen8_hwsched_hfi.c',
        'out/reference/unixnu-oneplus13t-shad0w/Adreno830/A830Hfi.cpp'))
    paths.update(path for path in (DEVICE / 'out/current/run216/user').rglob('*') if path.is_file())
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
