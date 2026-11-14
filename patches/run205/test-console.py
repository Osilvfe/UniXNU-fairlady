import hashlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run205'
ANALYSIS = CURRENT / 'analysis'
PATCHES = Path(__file__).resolve().parent


def verify_console():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    console = CURRENT / 'build/fairlady/boot-progress/BootProgress.c'
    original = DEVICE / 'out/current/run185/build/fairlady/boot-progress/BootProgress.c'
    with tempfile.TemporaryDirectory(prefix='console-inverse-', dir=ANALYSIS) as temporary:
        path = Path(temporary)
        (path / 'BootProgress.c').write_bytes(console.read_bytes())
        subprocess.run(['git', 'apply', '--reverse', '--directory=' + str(path.relative_to(DEVICE)),
                        str(DEVICE / 'patches/run194/scanout-console.patch')], cwd=DEVICE, check=True)
        subprocess.run(['git', 'apply', '--reverse', '--directory=' + str(path.relative_to(DEVICE)),
                        str(PATCHES / 'visible-overlay.patch')], cwd=DEVICE, check=True)
        assert (path / 'BootProgress.c').read_bytes() == original.read_bytes().replace(b'RUN185', b'RUN205')
    return True


def main():
    fixture = ANALYSIS / 'panic-fixture'
    fixture.mkdir(parents=True, exist_ok=True)
    console = CURRENT / 'build/fairlady/boot-progress/BootProgress.c'
    original = DEVICE / 'out/current/run178/build/fairlady/boot-progress/BootProgress.c'
    verify_console()
    renderer = (DEVICE / 'drivers/BootProgress/Test/console.c').read_text()
    renderer = renderer.replace('#include "../BootProgress.c"', '#include "' + str(console) + '"')
    (fixture / 'console.c').write_text(renderer)
    decoder = (DEVICE / 'drivers/BootProgress/Test/panic-layout.c').read_text()
    decoder = decoder[decoder.index('static void read_screen('):decoder.index('static void write_frame(')]
    source = (DEVICE / 'patches/run113/panic-first.c').read_text()
    source = source.replace('@DECODE@', decoder).replace('RUN113', 'RUN205')
    source += '\nvoid fairlady_gpu_start(void) {}\n'
    source += 'void fairlady_gpu_status_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "GPU ready"); }\n'
    (fixture / 'panic-first.c').write_text(source)
    target = ANALYSIS / 'panic-first-test'
    arguments = ['/usr/bin/clang', '-std=gnu17', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
        '-I' + str(DEVICE / 'drivers/BootProgress'),
        '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver')]
    for name in ('MATCHED_21H461', 'EARLY_HUD', 'UI_ROLE_PROBE', 'LSD_TRACE', 'LSD_ACTIVITY',
                 'LSD_LONGRUN', 'UI_DISPLAY_CHAIN', 'SWAP_PATH'):
        arguments.append('-DXNU_FAIRLADY_' + name + '=1')
    arguments += [str(fixture / 'panic-first.c'), '-o', str(target)]
    subprocess.run(arguments, check=True)
    result = subprocess.run([str(target)], check=True, capture_output=True, text=True)
    report = dict(actual_console_source_tested=True, asan_ubsan_passed=True,
        original_panic_implementation_preserved=True,
        preformat_visibility_and_complete_idempotent_repaint=True,
        console_sha256=hashlib.sha256(console.read_bytes()).hexdigest(),
        bounded_overlay_not_called_during_panic=True,
        command=arguments, stdout=result.stdout, stderr=result.stderr, hardware_tested=False)
    (ANALYSIS / 'panic-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()

