import hashlib
import json
import os
from pathlib import Path
import re
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run182/analysis'


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    header = (PATCHES / 'GpuTaskImport.h').read_text()
    source = (PATCHES / 'GpuTaskImport.cpp').read_text()
    strip = lambda text: re.sub(r'^#(?:include|pragma)[^\n]*\n', '', text, flags=re.M)
    fixture = (PATCHES / 'task-import-test.cpp').read_text()
    fixture = fixture.replace('@HEADER@', strip(header)).replace('@IMPLEMENTATION@', strip(source))
    target = ANALYSIS / 'task-import-test'
    test_source = target.with_suffix('.cpp')
    test_source.write_text(fixture)
    host_command = ['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g',
        '-fsanitize=address,undefined', '-fno-sanitize-recover=all', str(test_source), '-o', str(target)]
    subprocess.run(host_command, check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True, check=True)
    print(result.stdout, end='', flush=True)
    os.environ.update(json.loads((DEVICE / 'out/build-support/run92/environment.json').read_text()))
    os.environ['TMPDIR'] = str(ANALYSIS)
    arguments = json.loads((DEVICE / 'out/current/run181/analysis/gpu-user-compile-command.json').read_text())
    arguments[arguments.index('-xc++') + 1] = str(PATCHES / 'GpuTaskImport.cpp')
    arguments[arguments.index('-o') + 1] = str(ANALYSIS / 'GpuTaskImport.o')
    cleaned = []
    index = 0
    while index < len(arguments):
        if arguments[index] in ('-MD', '-MMD'):
            index += 1
        elif arguments[index] == '-MF':
            index += 2
        else:
            cleaned.append(arguments[index])
            index += 1
    arguments = cleaned + ['-MMD', '-MF', str(ANALYSIS / 'task-import-dependencies.d')]
    arguments.insert(1, '-I' + str(PATCHES))
    cwd = DEVICE / 'out/build-support/xnu-sdk/build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/iokit/DEVELOPMENT'
    with (ANALYSIS / 'compile.log').open('wb') as stream:
        subprocess.run(arguments, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT, check=True)
    report = dict(source_preparation_only=True, current_run181_boot_unchanged=True,
        host_asan_ubsan_passed=True, actual_source_arm64_compile_passed=True,
        current_task_only=True, persistent_import_required=True, write_prepare_required=True,
        physical_output_bits=36, import_bytes=16384, page_count=4,
        in_flight_and_uncertain_completion_never_unpin=True,
        gpu_mapping_cache_sync_and_iokit_wiring_implemented=False,
        hardware_tested=False, host_command=host_command, kernel_compile_command=arguments,
        sources_sha256={str(path.relative_to(DEVICE)): hashlib.sha256(path.read_bytes()).hexdigest()
                        for path in PATCHES.iterdir() if path.suffix in ('.cpp', '.h', '.py')},
        stdout=result.stdout, stderr=result.stderr)
    (ANALYSIS / 'import-preparation.json').write_text(json.dumps(report, indent=2) + '\n')
    print('ARM64 production compile passed; import not yet connected to GPU or boot', flush=True)


if __name__ == '__main__':
    main()
