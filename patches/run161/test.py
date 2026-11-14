import hashlib
import json
import os
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
OUTPUT = DEVICE / 'out/current/run161/analysis'


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    provenance = runpy.run_path(str(PATCHES / 'source-audit.py'))['main']()
    compiler = os.environ.get('CXX', 'clang++')
    common = [compiler, '-std=c++17', '-Wall', '-Wextra', '-Werror']
    executable = OUTPUT / 'secure-assign-test'
    commands = [
        common + ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                  str(PATCHES / 'secure-assign-test.cpp'), '-o', str(executable)],
        [str(executable)],
        common + ['-target', 'arm64-apple-darwin', '-ffreestanding', '-fno-exceptions', '-fno-rtti',
                  '-c', str(PATCHES / 'kernel-compile-test.cpp'),
                  '-o', str(OUTPUT / 'secure-assign-kernel.macho.o')],
    ]
    logs = []
    for command in commands:
        result = subprocess.run(command, capture_output=True, text=True, check=True)
        logs.append(dict(command=command, stdout=result.stdout, stderr=result.stderr))
        if result.stdout:
            print(result.stdout, end='')
    report = dict(stage='source-only', source_sha256={path.name: hashlib.sha256(path.read_bytes()).hexdigest()
        for path in PATCHES.iterdir() if path.is_file()},
        commands=logs, provenance=provenance, asan_ubsan_passed=True,
        freestanding_arm64_macho_compiled=True, physical_addresses_above_4g_exercised=True,
        scm64_seven_arguments_spill_from_argument3_exercised=True,
        data_exclusive_rw_and_table_shared_rw_ro_exercised=True,
        pending_metadata_reuse_refused=True, failed_reclaim_quarantines_pages=True,
        run160_protected_csw_refusal_preserved=True,
        production_adapter_implemented=False, secure_domain_implemented=False,
        boot_built=False, phone_operated=False, hardware_tested=False,
        gpu_execution_qualified=False)
    (OUTPUT / 'secure-assign-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: source provenance, ASan/UBSan and freestanding ARM64 Mach-O compilation; no boot/device operations')
    return report


if __name__ == '__main__':
    main()
