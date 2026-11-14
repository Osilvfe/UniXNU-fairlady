import hashlib
import io
import json
from pathlib import Path
import tarfile


DEVICE = Path(__file__).resolve().parents[2]
ANALYSIS = DEVICE / 'out/current/run160/analysis'


def digest(content):
    return hashlib.sha256(content).hexdigest()


def main():
    archive = ANALYSIS / 'source-snapshot.tar.gz'
    if archive.exists():
        raise ValueError('Refuse to overwrite a Run160 source snapshot')
    source = json.loads((ANALYSIS / 'source-build.json').read_text())
    paths = {DEVICE / name for name in source['source_sha256']}
    paths.update(path for path in (DEVICE / 'patches/run160').rglob('*')
                 if path.is_file() and '__pycache__' not in path.parts)
    paths.update(path for path in (ANALYSIS / 'upstream').rglob('*')
                 if path.is_file())
    paths.update(path for path in (ANALYSIS / 'nativeadreno-host-tests').rglob('*')
                 if path.is_file())
    paths.update(path for path in (ANALYSIS / 'nativeufs-host-tests').rglob('*')
                 if path.is_file())
    paths.update((ANALYSIS / 'gpu-adapter').glob('*.cpp'))
    paths.update((ANALYSIS / 'gpu-ucode').glob('*.cpp'))
    paths.update((ANALYSIS / 'ap-ring-tests').glob('*.cpp'))
    paths.update((ANALYSIS / 'gpu-context-tests').glob('*.cpp'))
    paths.update((ANALYSIS / 'bootstrap-va-tests').glob('*.cpp'))
    paths.update(DEVICE / name for name in ('docs/history/run159-sqe-halt-only.md',
        'patches/run159/hardware-20261105-1953.json'))
    paths.update(DEVICE / name for name in ('docs/history/run158-pre-sqe.md',
        'patches/run158/hardware-20261105-1832.json'))
    paths.update(DEVICE / name for name in ('docs/history/run157-sqe-halt.md',
        'patches/run157/hardware-20261105-1810.json'))
    paths.update(DEVICE / name for name in ('docs/history/run156-sqe-isolate.md',
        'patches/run156/hardware-20261105-1720.json'))
    paths.update(DEVICE / name for name in ('docs/history/run155-ap-bus.md',
        'patches/run155/hardware-20261105-1446.json'))
    paths.update(DEVICE / name for name in ('docs/history/run154-bootstrap-va.md',
        'docs/history/run154-bringup-retrospective.md', 'docs/history/run160-sqe-readback.md'))
    paths.update(DEVICE / name for name in ('docs/history/run153-gpu-context.md',
        'patches/run153/hardware-20261105-1305.json'))
    paths.update(DEVICE / name for name in ('docs/history/run152-sqe-handoff.md',
        'patches/run152/hardware-20261105-1242.json'))
    paths.update(DEVICE / name for name in ('docs/history/run151-pre-sqe.md',
        'patches/run151/hardware-20261105-1216.json', 'docs/history/run150-ap-ring.md',
        'patches/run150/hardware-20261105-1130.json'))
    paths.update(DEVICE / name for name in ('docs/history/run149-pagani-reference.md',
        'docs/history/run149-security-review.md', 'patches/run149/pagani-reference-review.json',
        'patches/run149/pagani-reference.py', 'patches/run149/security-reference-review.json',
        'patches/run149/hardware-20261104-2248.json'))
    paths.update(path for path in ANALYSIS.glob('*.json') if not path.name.startswith('source-snapshot'))
    paths.update(path for path in ANALYSIS.glob('*.log'))
    paths.update((ANALYSIS / 'nc-memory-assembly').glob('*.txt'))
    paths.update(DEVICE / name for name in (
        'README.md', 'docs/README.md', 'docs/current-boot.md', 'docs/workspace-layout.md',
        'docs/history/run107-hid-buttons.md', 'docs/history/run108-touch-start.md',
        'docs/history/run109-touch-protocol-panic.md', 'docs/history/run110-touch-recovery.md',
        'docs/history/run111-gpu-preflight.md', 'docs/history/run112-touch-contact.md',
        'docs/history/run113-panic-repaint.md', 'docs/history/run114-gpu-bringup-plan.md',
        'docs/history/run115-gpu-power.md', 'docs/history/run116-gpu-clocks.md',
        'docs/history/run117-gpu-gcc-address.md', 'docs/history/run118-gmu-tcm.md', 'docs/history/run119-gmu-ddr.md', 'docs/history/run120-gmu-ecats.md', 'docs/history/run121-gmu-context.md', 'docs/history/run122-gmu-qtb500.md', 'docs/history/run123-qtb500-pa.md', 'docs/history/run124-gmu-hfi-prepare.md', 'docs/history/run129-arc-completion.md', 'docs/history/run130-gmu-clocks.md', 'docs/history/run131-gpll0-vote.md', 'docs/history/run132-pll-readback.md', 'docs/history/run133-gmu-coldboot.md', 'docs/history/run134-nc-word-access.md', 'docs/history/run135-ao-mask-readback.md', 'docs/history/run136-gmu-vendor-order.md', 'docs/history/run137-gmu-privileged.md', 'docs/history/run138-hfi-tables.md', 'docs/history/run139-hfi-protocol.md', 'docs/history/run140-hwsched-core.md', 'docs/history/run141-hfi-start.md', 'docs/history/run142-gpu-exec.md', 'docs/history/run143-gx-status.md', 'docs/history/run143-900e-dump.md', 'docs/history/run144-gx-guard.md', 'docs/history/run145-cp-start.md', 'docs/history/run160-sqe-readback.md', 'docs/gpu-start-audit.md',
        'docs/history/run125-gmu-cx-prereq.md',
        'docs/history/run126-counter-identity.md',
        'docs/history/run127-timer-readback.md',
        'docs/history/run128-arc-rails.md',
        'docs/component-repositories.md', 'scripts/README.md',
        'scripts/export-component-sources.py', 'scripts/audit-fairlady-gpu-profile.py',
        'out/current/run109/analysis/component-sources.tar.gz',
        'out/current/run109/analysis/component-snapshot-validation.json',
        'patches/README.md', 'patches/catalog.json', 'patches/run92/profile.py',
        'patches/run108/hardware-20261031-1738.json', 'patches/run109/hardware-20261031-touch-feedback.json',
        'patches/run111/hardware-20261031-run110-feedback.json',
        'patches/run114/hardware-20261031-2229.json',
        'patches/run115/hardware-20261031-2238.json',
        'patches/run116/hardware-20261031-2245.json',
        'patches/run117/hardware-20261031-2253.json',
        'patches/run118/hardware-20261102-2206.json',
        'patches/run119/hardware-20261102-2237.json',
        'patches/run120/hardware-20261102-2310.json',
        'patches/run121/hardware-20261102-2328.json',
        'patches/run122/hardware-20261102-2346.json',
        'patches/run123/hardware-20261103-1153.json',
        'patches/run124/hardware-20261103-1356.json',
        'patches/run125/hardware-20261103-1441.json',
        'patches/run126/hardware-20261103-1456.json',
        'patches/run127/hardware-20261103-1514.json',
        'patches/run128/hardware-20261103-1717.json',
        'patches/run129/hardware-20261103-1915.json',
        'patches/run130/hardware-20261103-2053.json',
        'patches/run131/hardware-20261103-2123.json',
        'patches/run132/hardware-20261103-2308.json',
        'patches/run133/hardware-20261104-1148.json',
        'patches/run134/hardware-20261104-1336.json',
        'patches/run135/hardware-20261104-1347.json',
        'patches/run136/hardware-20261104-1416.json',
        'patches/run137/hardware-20261104-1437.json',
        'patches/run138/hardware-20261104-1518.json',
        'patches/run139/hardware-20261104-1544.json',
        'patches/run140/hardware-20261104-1622.json',
        'patches/run141/hardware-20261104-1701.json',
        'patches/run142/hardware-20261104-1835.json',
        'patches/run143/hardware-20261104-1906.json',
        'patches/run144/hardware-20261104-2018.json',
        'patches/run145/hardware-20261104-2046.json',
        'patches/run146/hardware-20261104-2115.json',
        'patches/run147/hardware-20261104-2155.json',
        'patches/run148/hardware-20261104-2225.json',
        'docs/history/run148-csw-memory.md',
        'docs/history/run147-aqe-contract.md',
        'docs/history/run146-cp-aperture.md', 'docs/history/run160-sqe-readback.md',
        'scripts/capture-fairlady-sahara.py', 'scripts/test-fairlady-sahara-capture.py',
        'out/current/run160/build/fairlady/kernel/link.filelist',
        'out/current/run160/image/boot.json', 'out/current/run160/image/unixnu.toml',
        'out/current/run160/prelink/kernel.prelinked.json',
        'out/current/run160/analysis/final-hid-abi/OriginalHidDeviceABI.h'))
    content = {}
    for path in sorted(paths):
        relative = str(path.relative_to(DEVICE))
        assert path.is_file() and not path.is_symlink(), path
        assert '/private/' not in relative and path.suffix not in ('.pem', '.key', '.p12', '.dtb', '.dts'), relative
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
                  private_keys_included=False, full_board_dtb_included=False,
                  standalone_clean_build=False, old_release_snapshots_untouched=True,
                  phone_operated=False, hardware_tested=False)
    (ANALYSIS / 'source-snapshot-validation.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
