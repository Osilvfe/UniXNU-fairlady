import argparse
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import tarfile


DEVICE = Path(__file__).resolve().parents[1]
WORKSPACE = DEVICE.parent
MAINTENANCE = DEVICE / 'archive/maintenance'
MEDIA = {'.png', '.jpg', '.jpeg', '.webp', '.mp4', '.svg', '.pbm', '.gz', '.zst'}
PRIVATE = {'.pem', '.key', '.p12', '.pfx'}


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def write_json(path, value):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + '\n')


def files_under(path):
    if path.is_symlink() or path.is_file():
        yield path
        return
    for directory, subdirectories, files in os.walk(path, followlinks=False):
        subdirectories[:] = sorted(name for name in subdirectories if name not in ('.git', '__pycache__'))
        for name in files:
            yield Path(directory) / name


def preserve(path):
    if path.suffix.lower() in PRIVATE or 'keys' in path.parts:
        return False
    if path.is_symlink():
        return True
    if path.suffix.lower() in MEDIA:
        return True
    if path.suffix.lower() in ('.o', '.a', '.img', '.macho', '.fat', '.dmg', '.pyc', '.efi', '.fd'):
        return False
    with path.open('rb') as stream:
        prefix = stream.read(4096)
    if b'\0' not in prefix:
        try:
            prefix.decode('utf-8')
            return True
        except UnicodeDecodeError:
            pass
    return path.suffix == '.bin' and path.stat().st_size <= 8 * 1024**2


def candidates():
    output = DEVICE / 'out'
    paths = [path for path in output.iterdir() if path.name.startswith('run')]
    paths += [output / name for name in ('linux-build', 'fairlady', 'feeds') if (output / name).exists()]
    paths += list(WORKSPACE.glob('UniXNU-fairlady*boot.img*'))
    paths += list(WORKSPACE.glob('UniXNU-fairlady*boot.json'))
    paths += list(WORKSPACE.glob('DO-NOT-BOOT-run*.txt'))
    for name in ('fairlady-usb-payload', 'fairlady-usb-payload-run38', 'run36-baseline-audit',
                 'run38-ramdisk-field-probe', 'run38-ramdisk-field-probe-strict'):
        if (WORKSPACE / 'out' / name).exists():
            paths.append(WORKSPACE / 'out' / name)
    for path in (WORKSPACE / 'out').glob('UniXNU-fairlady*'):
        paths.append(path)
    for name in ('os-window-inspect.img', 'unixnu-root.img'):
        if (WORKSPACE / 'out/dual_sys' / name).exists():
            paths.append(WORKSPACE / 'out/dual_sys' / name)
    return sorted(set(paths))


def snapshot(paths):
    archive = MAINTENANCE / 'historical-sources-and-evidence.tar.gz'
    if archive.exists():
        raise ValueError('Refuse to replace the original workspace snapshot')
    selected, seen, records, removed = [], set(), {}, []
    for directory in paths + [DEVICE / 'docs', DEVICE / 'patches']:
        for path in files_under(directory):
            if path in seen:
                continue
            seen.add(path)
            if not path.exists() and not path.is_symlink():
                continue
            size = path.lstat().st_size
            name = str(path.relative_to(WORKSPACE))
            if preserve(path):
                selected.append((path, name))
            else:
                record = dict(path=name, bytes=size)
                if path.parent == WORKSPACE and 'boot.img' in path.name:
                    record['sha256'] = digest(path)
                removed.append(record)
    unique = {}
    with tarfile.open(archive, 'w:gz', compresslevel=3) as output:
        for path, name in selected:
            entry = output.gettarinfo(str(path), arcname=name)
            if path.is_symlink():
                output.addfile(entry)
                records[name] = dict(symlink=os.readlink(path))
                continue
            content = path.read_bytes()
            checksum = hashlib.sha256(content).hexdigest()
            records[name] = dict(bytes=len(content), sha256=checksum)
            if checksum in unique:
                entry.type = tarfile.LNKTYPE
                entry.linkname = unique[checksum]
                entry.size = 0
                output.addfile(entry)
            else:
                unique[checksum] = name
                output.addfile(entry, io.BytesIO(content))
    with tarfile.open(archive, 'r:gz') as output:
        verified = set()
        for member in output:
            record = records[member.name]
            if member.issym():
                assert member.linkname == record['symlink']
            elif member.islnk():
                assert member.linkname in verified
                assert records[member.linkname]['sha256'] == record['sha256']
            else:
                assert hashlib.sha256(output.extractfile(member).read()).hexdigest() == record['sha256']
            verified.add(member.name)
    record = dict(archive=str(archive), sha256=digest(archive), files=records,
                  skipped_generated_files=removed, private_key_contents_excluded=True)
    write_json(MAINTENANCE / 'snapshot.json', record)
    print(f'Archived and verified {len(records)} source/evidence files ({archive.stat().st_size} bytes)', flush=True)


def prepare():
    if (MAINTENANCE / 'layout.json').exists():
        raise ValueError('Workspace is already migrated')
    MAINTENANCE.mkdir(parents=True, exist_ok=True)
    old_paths = candidates()
    before = shutil.disk_usage(WORKSPACE)
    snapshot(old_paths)
    moves, retained = {}, {}

    def move(original, destination):
        if not original.exists() and not original.is_symlink():
            raise FileNotFoundError(original)
        if destination.exists():
            raise FileExistsError(destination)
        destination.parent.mkdir(parents=True, exist_ok=True)
        original.rename(destination)
        moves[str(original)] = str(destination)

    def retain(original, destination):
        checksum = digest(original)
        move(original, destination)
        assert digest(destination) == checksum
        retained[str(destination)] = checksum

    for run, kind in ((90, 'baseline'), (92, 'current')):
        suffix = 'persistent-data' if run == 90 else '21H461'
        name = f'UniXNU-fairlady-run{run}-{suffix}-boot.img'
        retain(WORKSPACE / name, DEVICE / f'artifacts/{kind}/run{run}' / name)
        checksum = WORKSPACE / (name + '.sha256')
        if checksum.exists():
            move(checksum, DEVICE / f'artifacts/{kind}/run{run}' / checksum.name)
    retain(WORKSPACE / 'UniXNU-fairlady-run36-boot.img', DEVICE / 'artifacts/firmware/run36-boot.img')
    for original, destination in (
        (WORKSPACE / 'out/dual_sys/unixnu-root-full.img', DEVICE / 'artifacts/baseline/run90/unixnu-root-full.img'),
        (WORKSPACE / 'out/dual_sys/21H461/unixnu-root-21H461.img', DEVICE / 'artifacts/current/run92/unixnu-root-21H461.img'),
        (DEVICE / 'out/run58-data/ram-data.img', DEVICE / 'artifacts/baseline/run90/ram-data-seed.img'),
    ):
        retain(original, destination)
        if original.with_suffix('.json').exists():
            move(original.with_suffix('.json'), destination.with_suffix('.json'))
    support = DEVICE / 'out/build-support'
    move(DEVICE / 'out/run69-build/fairlady/tree', support / 'xnu-sdk')
    move(DEVICE / 'out/linux-build/fairlady/owner-policy/keys', DEVICE / 'out/private/owner-policy')
    environment = json.loads((DEVICE / 'out/run74-analysis/toolchain-environment.json').read_text())
    write_json(support / 'run92/environment.json', environment)
    reused = json.loads((DEVICE / 'out/run92-analysis/reused-link-inputs.json').read_text())
    for original in reused:
        path = Path(original)
        if str(DEVICE / 'out/run69-build/fairlady/tree') in original:
            continue
        relative = path.relative_to(DEVICE / 'out')
        run_directory = relative.parts[0]
        source_root = DEVICE / 'out' / run_directory
        destination_root = support / 'overrides' / run_directory
        destination = destination_root / Path(*relative.parts[1:])
        checksum = digest(path)
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, destination)
        assert digest(destination) == checksum
        retained[str(destination)] = checksum
        moves[str(source_root)] = str(destination_root)
    seed_files = {
        'native-ufs/libNativeUfs.a': 'libNativeUfs.a',
        'display/libNativeLegacyDisplay.late.a': 'libNativeLegacyDisplay.late.a',
        'owner-policy/original-verified_root.o': 'original-verified_root.o',
        'owner-policy/original-xnu_crypto.o': 'original-xnu_crypto.o',
        'owner-policy/original-fairlady-owner-policy-probe.o': 'original-fairlady-owner-policy-probe.o',
    }
    seeds = support / 'run92/seeds'
    seeds.mkdir(parents=True)
    for original, destination in seed_files.items():
        shutil.copy2(DEVICE / 'out/run92-build/fairlady' / original, seeds / destination)
    shutil.copy2(DEVICE / 'out/run78-build/fairlady/boot-progress/Entry.o', seeds / 'Entry.o')
    recipes = support / 'run92/recipes'
    recipes.mkdir()
    for path in (DEVICE / 'out/run92-analysis').glob('*-command.json'):
        shutil.copy2(path, recipes / path.name)
    shutil.copy2(DEVICE / 'out/run92-build/fairlady/kernel/link.filelist', support / 'run92/link.filelist')
    for kind in ('analysis', 'build', 'image', 'prelink'):
        move(DEVICE / f'out/run92-{kind}', DEVICE / 'out/current/run92' / kind)
    move(DEVICE / 'out/run91-analysis', DEVICE / 'out/inputs/21H461')
    for path in old_paths:
        if not path.exists() or not path.is_dir() or path.parent != DEVICE / 'out':
            continue
        match = re.fullmatch(r'run(\d+)-(analysis|prelink|image)', path.name)
        if not match:
            continue
        run, kind = match.groups()
        destination = DEVICE / f'archive/evidence/run{run}' / kind
        for source in path.iterdir():
            if source.is_file() and source.suffix in ('.json', '.log', '.txt', '.png', '.jpg'):
                destination.mkdir(parents=True, exist_ok=True)
                shutil.copy2(source, destination / source.name)
        moves[str(path)] = str(destination)
    move(DEVICE / 'docs/README.md', DEVICE / 'docs/history/status-through-run92.md')
    for path in sorted((DEVICE / 'docs').glob('*.md')):
        move(path, DEVICE / 'docs/history' / path.name)
    for path in sorted((DEVICE / 'patches').glob('run*')):
        if path.name != 'run92' and path.is_dir():
            move(path, DEVICE / 'patches/archive' / path.name)
    write_json(MAINTENANCE / 'layout.json', dict(version=1, moves=moves, baseline='run90', current='run92'))
    from fairlady_layout import resolve_path, relocate
    for original, expected in reused.items():
        actual = resolve_path(original)
        assert digest(actual) == expected, str(actual)
        retained[str(actual)] = expected
    for directory, subdirectories, files in os.walk(support / 'xnu-sdk', followlinks=False):
        for name in subdirectories + files:
            path = Path(directory) / name
            if path.is_symlink():
                target = os.readlink(path)
                replacement = relocate(target)
                if replacement != target:
                    path.unlink()
                    path.symlink_to(replacement)
    prune = [str(path) for path in old_paths if path.exists() or path.is_symlink()]
    prune += [str(path) for path in (DEVICE / 'out/ipsw/21H461').glob('*.ranges')]
    prune += [str(DEVICE / 'out/inputs/21H461/systemos-cache')]
    prune += [str(support / 'xnu-sdk/build/verified-root-fairlady-bundle')]
    for path in (support / 'xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837').glob('mach.development*'):
        prune.append(str(path))
    write_json(MAINTENANCE / 'retained-sha256.json', retained)
    write_json(MAINTENANCE / 'cleanup-plan.json', dict(paths=prune, before_disk_used=before.used,
               before_disk_free=before.free, snapshot_sha256=digest(MAINTENANCE / 'historical-sources-and-evidence.tar.gz')))
    print('Migration prepared; pruning requires successful post-migration validation.', flush=True)


def prune():
    plan = json.loads((MAINTENANCE / 'cleanup-plan.json').read_text())
    archive = MAINTENANCE / 'historical-sources-and-evidence.tar.gz'
    assert digest(archive) == plan['snapshot_sha256']
    report = json.loads((DEVICE / 'out/current/run92/analysis/container-validation.json').read_text())
    assert report['all_root_block_hashes_verified'] and report['shim_fd_dtb_unchanged']
    if not (MAINTENANCE / 'post-migration-validation.json').exists():
        raise ValueError('Run and record post-migration validation before pruning')
    retained = json.loads((MAINTENANCE / 'retained-sha256.json').read_text())
    for name, expected in retained.items():
        assert digest(Path(name)) == expected, name
    paths = [Path(name) for name in plan['paths']]
    for path in paths:
        assert path.is_absolute() and path.is_relative_to(WORKSPACE) and path != WORKSPACE
        assert path != DEVICE and not path.is_relative_to(DEVICE / 'out/private')
        assert not any(Path(name).is_relative_to(path) or Path(name) == path for name in retained), str(path)
        assert not any(path == DEVICE / name or path.is_relative_to(DEVICE / name)
                       for name in ('artifacts', 'drivers', 'patches', 'docs', 'scripts', 'archive'))
    removed = []
    for path in paths:
        if not path.exists() and not path.is_symlink():
            continue
        if path.is_symlink() or path.is_file():
            path.unlink()
        else:
            shutil.rmtree(path)
        removed.append(str(path))
    link = WORKSPACE / 'Build'
    if link.is_symlink() and not link.exists():
        link.unlink()
    after = shutil.disk_usage(WORKSPACE)
    write_json(MAINTENANCE / 'cleanup-result.json', dict(removed=removed,
               reclaimed_bytes=after.free - plan['before_disk_free'], after_disk_free=after.free,
               baseline='run90', current='run92', phone_operated=False))
    print(f'Removed {len(removed)} obsolete paths; free-space change {(after.free - plan["before_disk_free"]) / 1024**3:.2f} GiB', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('action', choices=('prepare', 'prune'))
    arguments = parser.parse_args()
    prepare() if arguments.action == 'prepare' else prune()
