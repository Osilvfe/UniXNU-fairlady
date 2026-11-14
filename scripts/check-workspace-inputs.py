import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

from fairlady_layout import DEVICE, LAYOUT, load_json, relocate


def main():
    support = DEVICE / 'out/build-support/run92'
    output = DEVICE / 'out/current/run92'
    environment = dict(os.environ, **load_json(support / 'environment.json'))
    environment['PATH'] = str(DEVICE / 'out/linux-toolchain/CommandLineTools/usr/bin') + ':' + os.environ['PATH']
    objects = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    for directory in ('xnu-sdk', 'feeds'):
        broken = [str(path) for path in (DEVICE / 'out/build-support' / directory).rglob('*')
                  if path.is_symlink() and not path.exists()]
        assert not broken, broken
    directories = {'kern-exec': 'bsd', 'ipc': 'osfmk', 'task-mig': 'osfmk', 'userclient': 'iokit',
                   'ufs': 'iokit', 'native17-display': 'iokit', 'console': 'osfmk'}
    with tempfile.TemporaryDirectory(prefix='fairlady-layout-rebuild-') as temporary:
        temporary = Path(temporary)
        for name, directory in directories.items():
            arguments = load_json(support / 'recipes' / (name + '-compile-command.json'))
            arguments[arguments.index('-o') + 1] = str(temporary / (name + '.o'))
            subprocess.run(arguments, cwd=objects / directory / 'DEVELOPMENT', env=environment, check=True)
            print('PASS: relocated compiler inputs for ' + name, flush=True)
        filelist = temporary / 'link.filelist'
        filelist.write_text(relocate((support / 'link.filelist').read_text()))
        assert all(Path(name).is_file() for name in filelist.read_text().splitlines())
        arguments = load_json(support / 'recipes/kernel-link-command.json')
        arguments[arguments.index('-filelist') + 1] = str(filelist)
        arguments[arguments.index('-o') + 1] = str(temporary / 'kernel.macho')
        subprocess.run(arguments, cwd=objects, env=environment, check=True)
        assert (temporary / 'kernel.macho').stat().st_size > 0
    for name in ('host-tests.json', 'container-validation.json'):
        path = output / 'analysis' / name
        assert path.stat().st_mtime_ns > LAYOUT.stat().st_mtime_ns, 'Rerun validation after relocation: ' + name
    retained = load_json(DEVICE / 'archive/maintenance/retained-sha256.json')
    for name, expected in retained.items():
        with Path(name).open('rb') as stream:
            assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected, name
    report = dict(actual_relocated_compiles=list(directories), actual_relocated_kernel_link=True,
                  released_artifact_hashes_unchanged=True, post_layout_host_and_container_tests=True,
                  temporary_outputs_removed=True, sdk_and_source_symlinks_resolve=True, phone_operated=False)
    if (DEVICE / 'archive/maintenance/cleanup-result.json').exists():
        assert not list((DEVICE / 'out').glob('run*-build'))
        report['verified_after_old_builds_deleted'] = True
    path = DEVICE / 'archive/maintenance/post-migration-validation.json'
    path.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
