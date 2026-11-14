import hashlib
import io
import json
from pathlib import Path
import tarfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run180/analysis'


def sha256(raw):
    return hashlib.sha256(raw).hexdigest()


def main():
    target = ANALYSIS / 'source-snapshot.tar.gz'
    if target.exists():
        raise ValueError('Refuse to overwrite Run180 snapshot')
    baseline = DEVICE / 'out/current/run179/analysis/source-snapshot.tar.gz'
    assert sha256(baseline.read_bytes()) == '7a09fe32c95f58f51f3184f735cadc6290564018abf05b5d79a4327b62dcb263'
    contents = {}
    with tarfile.open(baseline, 'r:gz') as archive:
        for entry in archive:
            if not entry.isfile():
                continue
            assert not Path(entry.name).is_absolute() and '..' not in Path(entry.name).parts
            contents[entry.name] = archive.extractfile(entry).read()
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    paths = {DEVICE / name for name in build['source_sha256']}
    for folder in (DEVICE / 'patches/run180', ANALYSIS):
        paths.update(path for path in folder.rglob('*') if path.is_file() and '__pycache__' not in path.parts
                     and path.suffix in ('.json', '.py', '.cpp', '.c', '.h', '.patch', '.md', '.txt', '.log', '.d', '.inc'))
    paths.update(DEVICE / name for name in ('README.md', 'docs/README.md', 'docs/current-boot.md',
        'docs/gpu-secure-memory.md', 'docs/stock-gpu-reference.md', 'docs/gpu-start-audit.md',
        'docs/history/run162-secure-memory.md', 'docs/history/run163-hfi-secure-csw.md',
        'docs/history/run167-split-global.md', 'docs/history/run170-memory-preflight.md', 'docs/history/run169-full-chain-review.md',
        'docs/history/run171-smmu-store.md', 'docs/history/run172-lpac-nsh.md', 'patches/run170/hardware-20261106-1752.json',
        'docs/history/run180-user-2d.md', 'patches/run172/hardware-20261106-1843.json', 'docs/gpu-render-next.md',
        'docs/history/run165-cp-first-fetch-review.md', 'patches/run169/hardware-20261106-1640.json',
        'scripts/audit-fairlady-cp-first-fetch.py', 'scripts/test-fairlady-cp-first-fetch.py',
        'patches/run164/hardware-20261106-0954.json', 'patches/run163/hardware-20261105-2347.json',
        'patches/run162/hardware-20261105-2309.json', 'patches/README.md', 'patches/catalog.json',
        'out/current/run180/build/fairlady/kernel/link.filelist',
        'out/current/run180/image/boot.json', 'out/current/run180/image/unixnu.toml',
        'out/current/run180/prelink/kernel.prelinked.json'))
    paths.add(DEVICE / 'patches/run173/hardware-20261106-1911.json')
    paths.add(DEVICE / 'patches/run177/hardware-20261106-2115.json')
    paths.add(DEVICE / 'patches/run178/hardware-20261106-2145.json')
    paths.add(DEVICE / 'docs/history/run178-user-2d.md')
    paths.update(path for path in (DEVICE / 'out/current/run174/reference').iterdir() if path.is_file())
    user = DEVICE / 'out/current/run180/user'
    paths.update(path for path in user.rglob('*') if path.is_file())
    paths.add(DEVICE / 'patches/run180/RamBlock-LICENSE')
    tools = DEVICE / 'out/current/run177/tools/ldid'
    paths.update(tools / name for name in ('COPYING', 'ldid.cpp', 'ldid.hpp', 'machine.h', 'Makefile'))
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
    return report


if __name__ == '__main__':
    main()
