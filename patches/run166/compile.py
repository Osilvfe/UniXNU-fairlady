import hashlib
import json
import os
from pathlib import Path
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
CURRENT = DEVICE / 'out/current/run166'


def main(source=None):
    output = CURRENT / 'build/fairlady/gpu'
    analysis = CURRENT / 'analysis'
    output.mkdir(parents=True, exist_ok=True)
    analysis.mkdir(parents=True, exist_ok=True)
    arguments = json.loads((DEVICE / 'out/current/run160/analysis/gmu-memory-compile-command.json').read_text())
    tag = 'secure-memory' if source else 'secure-memory-test'
    target = output / ('GpuSecureMemory.o' if source else 'GpuSecureMemory.sdk-test.o')
    source = source or DEVICE / 'out/current/run165/build/fairlady/gpu/GpuSecureMemory.cpp'
    arguments[arguments.index('-xc++') + 1] = str(source)
    arguments[arguments.index('-o') + 1] = str(target)
    arguments += ['-include', str(PATCHES / 'GmuMemoryAccess.h'), '-I' + str(source.parent), '-I' + str(DEVICE / 'patches/run163'), '-I' + str(DEVICE / 'patches/run162'), '-I' + str(DEVICE / 'patches/run161'), '-I' + str(DEVICE / 'patches/run160')]
    environment = dict(os.environ)
    environment.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    environment['TMPDIR'] = str(CURRENT)
    (analysis / (tag + '-compile-command.json')).write_text(json.dumps(arguments, indent=2) + '\n')
    with (analysis / (tag + '-compile.log')).open('wb') as stream:
        subprocess.run(arguments, cwd=DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT',
                       env=environment, stdout=stream, stderr=subprocess.STDOUT, check=True)
    report = dict(actual_xnu_sdk_compile=True, runtime_smc_executed=False,
                  object_path=str(target.relative_to(DEVICE)),
                  object_sha256=hashlib.sha256(target.read_bytes()).hexdigest())
    (analysis / (tag + '-compile.json')).write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: real IOKit/SCM64 backend compiled with existing XNU kernel flags')
    return report


if __name__ == '__main__':
    main()
