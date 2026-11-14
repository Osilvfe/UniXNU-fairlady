import argparse
import difflib
import hashlib
import io
import json
from pathlib import Path
import shutil
import subprocess
import tarfile


DEVICE = Path(__file__).resolve().parents[1]
WORKSPACE = DEVICE.parent
CONTROLLER = DEVICE / 'out/linux-controller'
GPU_REFERENCE = DEVICE / 'out/reference/nativeadreno-myron-a8xx'
GPU_REVISION = '5bbeb3b8d049a637a595090319835a49e58a8b56'


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def revision(directory):
    return subprocess.check_output(['git', '-C', str(directory), 'rev-parse', 'HEAD'], text=True).strip()


def store(destination, raw, replace_generated=False):
    if destination.exists():
        assert destination.is_file() and not destination.is_symlink(), destination
        if not replace_generated:
            assert destination.read_bytes() == raw, 'Refuse to overwrite changed export: ' + str(destination)
            return
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(raw)


def export(name, inputs, metadata, extra=None, adaptations=None):
    target = WORKSPACE / name
    origins = {}
    for relative, source in sorted(inputs.items()):
        assert source.is_file() and not source.is_symlink(), source
        raw = source.read_bytes()
        assert source.suffix not in ('.dtb', '.dts', '.pem', '.key', '.p12', '.img', '.o', '.a'), source
        assert b'PRIVATE ' + b'KEY-----' not in raw, source
        exported = (adaptations or {}).get(relative, raw)
        store(target / relative, exported)
        origins[relative] = dict(path=str(source.relative_to(DEVICE)), sha256=digest(source),
            exported_sha256=hashlib.sha256(exported).hexdigest())
    for relative, raw in (extra or {}).items():
        store(target / relative, raw.encode())
    files = {}
    for path in sorted(target.rglob('*')):
        if not path.is_file() or any(part in ('.git', 'out', '__pycache__') for part in path.relative_to(target).parts):
            continue
        relative = str(path.relative_to(target))
        if relative == 'SOURCE-MANIFEST.json':
            continue
        assert not path.is_symlink(), path
        assert b'PRIVATE ' + b'KEY-----' not in path.read_bytes(), path
        files[relative] = dict(bytes=path.stat().st_size, sha256=digest(path))
    report = dict(name=name, purpose='source-only component publication preparation',
        metadata=metadata, files=files, imported_sources=origins,
        existing_build_inputs_moved=False, existing_boots_modified=False,
        git_initialized=False, remote_configured=False, pushed=False,
        private_keys_included=False, full_device_dtb_included=False, publish_ready=False)
    store(target / 'SOURCE-MANIFEST.json', (json.dumps(report, indent=2, ensure_ascii=False) + '\n').encode(), replace_generated=True)
    for relative, expected in files.items():
        assert digest(target / relative) == expected['sha256'], relative
    print(name + ': ' + str(len(files)) + ' source/documentation files verified')


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--snapshot', action='store_true')
    arguments = parser.parse_args()
    assert revision(GPU_REFERENCE) == GPU_REVISION
    frozen = DEVICE / 'out/current/run92/build/fairlady/ufs-source'
    record = json.loads((DEVICE / 'out/current/run92/analysis/source-build.json').read_text())
    inputs = {}
    patch = []
    for source in sorted(frozen.iterdir()):
        if not source.is_file() or source.suffix not in ('.h', '.cpp'):
            continue
        historical = 'out/run92-build/fairlady/ufs-source/' + source.name
        assert digest(source) == record['source_sha256'][historical], source
        inputs[source.name] = source
        previous = CONTROLLER / 'drivers/NativeUfs' / source.name
        before = previous.read_text().splitlines(keepends=True) if previous.exists() else []
        patch.extend(difflib.unified_diff(before, source.read_text().splitlines(keepends=True),
            fromfile='a/' + source.name if previous.exists() else '/dev/null', tofile='b/' + source.name))
    upstream = CONTROLLER / 'drivers/NativeUfs'
    for source in (upstream / 'tests').rglob('*'):
        if source.is_file() and source.suffix in ('.cpp', '.h', '.py', '.S'):
            inputs[str(source.relative_to(upstream))] = source
    inputs['LICENSE'] = upstream / 'LICENSE'
    inputs['upstream/README.md'] = upstream / 'README.md'
    inputs['upstream/Info.plist'] = upstream / 'Info.plist'
    for source in (DEVICE / 'drivers/StoreProbe').iterdir():
        if source.is_file() and source.suffix in ('.h', '.cpp', '.md'):
            inputs['fairlady/StoreProbe/' + source.name] = source
    fixture_path = 'tests/RootWindowRead.cpp'
    fixture = inputs[fixture_path].read_text()
    assert fixture.count('{0ULL,UINT64_MAX}') == 1
    portable_fixture = fixture.replace('{0ULL,UINT64_MAX}', '{uint64_t(0),UINT64_MAX}')
    fixture_patch = ''.join(difflib.unified_diff(fixture.splitlines(keepends=True),
        portable_fixture.splitlines(keepends=True), fromfile='a/' + fixture_path, tofile='b/' + fixture_path))
    export('NativeUfs-fairlady', inputs,
        dict(source_profile='Run92 frozen UFS sources, reused unchanged through Run109',
             upstream='https://github.com/UniXNU/UniXNU', controller_revision=revision(CONTROLLER),
             upstream_inputs_are_recorded_worktree_bytes=True,
             required_defines=['NATIVE_VERIFIED_BLOCK=1', 'NATIVE_VERIFIED_BLOCK_MULTI_POLICY=1',
                 'NATIVE_VERIFIED_BLOCK_UFS_EXPORTS=1', 'XNU_FAIRLADY_STORE_PROBE=1'],
             persistence_boot_argument='sheng-data-persist=0', physical_writes_enabled=False,
             dependencies=['XNU/IOKit/native storage ABI', 'VerifiedRoot', 'VerifiedBlockPolicy',
                 'external board identity and root policy inputs'],
             release_blockers=['license SPDX/text reconciliation', 'standalone XNU build integration',
                 'inherited SMMU fixture qualification']),
        {'patches/fairlady-current.patch': ''.join(patch), 'patches/linux-tests.patch': fixture_patch},
        {fixture_path: portable_fixture.encode()})
    inputs = {}
    for source in GPU_REFERENCE.rglob('*'):
        relative = source.relative_to(GPU_REFERENCE)
        if not source.is_file() or '.git' in relative.parts:
            continue
        if source.name == 'README.md':
            inputs['upstream/README.md'] = source
        elif source.name == 'Info.plist':
            inputs['upstream/Info.plist'] = source
        elif source.suffix in ('.h', '.c', '.cpp', '.S') or source.name == 'LICENSE':
            inputs[str(relative)] = source
    for source in (CONTROLLER / 'kits/AdrenoPM4').iterdir():
        if source.is_file() and (source.suffix in ('.h', '.c') or source.name == 'LICENSE'):
            inputs['kits/AdrenoPM4/' + source.name] = source
    export('NativeAdreno-fairlady', inputs,
        dict(upstream='https://github.com/zg7681/NativeAdreno-myron', branch='a8xx', revision=GPU_REVISION,
             fairlady_target='Adreno840v2 / Gen8.2.1 / 0x44050a01',
             shared_a8xx_components_available=True, fairlady_board_adaptation_implemented=False,
             gpu_acceleration_enabled=False, gpu_mmio_accesses=False,
             dependencies=['XNU/IOKit/native17 ABI', 'board GMU/SMMU helpers', 'Turnip/Metal user-space'],
             release_blockers=['fairlady power/clock and GMU/AQE startup', 'validated gen80200 firmware',
                 'dedicated GPU/GMU SMMU and fences', 'native17 render/present integration']))
    if arguments.snapshot:
        snapshot()


def snapshot():
    analysis = DEVICE / 'out/current/run109/analysis'
    archive = analysis / 'component-sources.tar.gz'
    if archive.exists():
        raise ValueError('Refuse to overwrite a component source snapshot')
    content = {}
    for name in ('NativeUfs-fairlady', 'NativeAdreno-fairlady'):
        root = WORKSPACE / name
        manifest_path = root / 'SOURCE-MANIFEST.json'
        manifest = json.loads(manifest_path.read_text())
        for relative, expected in manifest['files'].items():
            path = root / relative
            raw = path.read_bytes()
            assert not path.is_symlink() and dict(bytes=len(raw), sha256=digest(path)) == expected, path
            assert b'PRIVATE ' + b'KEY-----' not in raw, path
            content[name + '/' + relative] = raw
        content[name + '/SOURCE-MANIFEST.json'] = manifest_path.read_bytes()
    manifest = {name: dict(bytes=len(raw), sha256=hashlib.sha256(raw).hexdigest()) for name, raw in content.items()}
    content['snapshot-manifest.json'] = (json.dumps(manifest, indent=2) + '\n').encode()
    with tarfile.open(archive, 'w:gz') as output:
        for name, raw in sorted(content.items()):
            entry = tarfile.TarInfo(name)
            entry.size = len(raw)
            entry.mode = 0o644
            output.addfile(entry, io.BytesIO(raw))
    with tarfile.open(archive, 'r:gz') as incoming:
        assert set(incoming.getnames()) == set(content)
        for name, raw in content.items():
            assert incoming.extractfile(name).read() == raw, name
    report = dict(path=str(archive.relative_to(DEVICE)), sha256=digest(archive),
        source_files=len(manifest), roundtrip_verified=True, private_keys_included=False,
        full_device_dtb_included=False, git_initialized=False, pushed=False, phone_operated=False)
    (analysis / 'component-snapshot-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
