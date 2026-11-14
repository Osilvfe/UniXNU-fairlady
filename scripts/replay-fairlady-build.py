import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess

from fairlady_layout import DEVICE, load_json, relocate, resolve_path


SUPPORT = DEVICE / 'out/build-support/run92'


def redirect_output(value, output):
    original = str(resolve_path('out/run92-build/fairlady'))
    return value.replace(original + '/', str(output) + '/') if value != original else str(output)


def replay(output, analysis, base):
    if (output / 'kernel/kernel.macho').exists():
        raise ValueError('Refuse to overwrite the released kernel')
    analysis.mkdir(parents=True, exist_ok=True)
    environment = load_json(SUPPORT / 'environment.json')
    environment['PATH'] = str(DEVICE / 'out/linux-toolchain/CommandLineTools/usr/bin') + ':' + os.environ['PATH']
    os.environ.update(environment)
    for path in (SUPPORT / 'sources').rglob('*'):
        if path.is_file():
            destination = output / path.relative_to(SUPPORT / 'sources')
            destination.parent.mkdir(parents=True, exist_ok=True)
            if not destination.exists():
                shutil.copy2(path, destination)
    for name in ('kernel', 'native-ufs', 'display', 'boot-progress', 'owner-policy'):
        (output / name).mkdir(parents=True, exist_ok=True)
    objects = base / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'

    def command(name, directory=DEVICE):
        arguments = [redirect_output(value, output) for value in
                     load_json(SUPPORT / 'recipes' / (name + '-command.json'))]
        (analysis / (name + '-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
        with (analysis / (name + '.log')).open('wb') as stream:
            subprocess.run(arguments, cwd=directory, stdout=stream, stderr=subprocess.STDOUT, check=True)
        print(name + ' passed', flush=True)

    if not (output / 'owner-policy/inputs.o').exists():
        command('owner-policy')
    directories = {'kern-exec': 'bsd', 'ipc': 'osfmk', 'task-mig': 'osfmk',
                   'userclient': 'iokit', 'ufs': 'iokit', 'native17-display': 'iokit', 'console': 'osfmk'}
    for name, directory in directories.items():
        command(name + '-compile', objects / directory / 'DEVELOPMENT')
    for seed, destination in (('libNativeUfs.a', output / 'native-ufs/libNativeUfs.a'),
                              ('libNativeLegacyDisplay.late.a', output / 'display/libNativeLegacyDisplay.late.a')):
        shutil.copy2(SUPPORT / 'seeds' / seed, destination)
    for name in ('ufs-archive', 'display-archive', 'console-archive'):
        command(name)
    for path in (SUPPORT / 'seeds').glob('original-*.o'):
        shutil.copy2(path, output / 'owner-policy' / path.name)
    command('policy-archive')
    policy = output / 'owner-policy/policy-report.json'
    metadata = json.loads(policy.read_text())
    metadata['archive_sha256'] = hashlib.sha256((output / 'owner-policy/libVerifiedRootProbe.a').read_bytes()).hexdigest()
    metadata['original_verified_root_runtime_reused'] = True
    policy.write_text(json.dumps(metadata, indent=2) + '\n')
    (output / 'kernel/link.filelist').write_text(redirect_output(relocate((SUPPORT / 'link.filelist').read_text()), output))
    reused = json.loads((SUPPORT / 'reused-link-inputs.json').read_text())
    for name, expected in reused.items():
        with resolve_path(name).open('rb') as stream:
            assert hashlib.file_digest(stream, 'sha256').hexdigest() == expected, name
    command('kernel-link', objects)
    record = json.loads((SUPPORT / 'source-build.json').read_text())
    source_hashes = {}
    for name in record['source_sha256']:
        path = Path(redirect_output(str(resolve_path(name)), output))
        source_hashes[str(path.relative_to(DEVICE))] = hashlib.sha256(path.read_bytes()).hexdigest()
    record['source_sha256'] = source_hashes
    record['source_kernel_sha256'] = hashlib.sha256((output / 'kernel/kernel.macho').read_bytes()).hexdigest()
    record['relocated_dependency_snapshot'] = True
    (analysis / 'source-build.json').write_text(json.dumps(record, indent=2) + '\n')
    (analysis / 'reused-link-inputs.json').write_text(json.dumps(reused, indent=2) + '\n')
