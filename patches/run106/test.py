import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run106'
PATCHES = Path(__file__).resolve().parent


def main():
    subprocess.run(['python', str(PATCHES / 'service-test.py')], cwd=DEVICE, check=True)
    execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
    with tempfile.TemporaryDirectory(prefix='fairlady-run106-') as temporary:
        directory = Path(temporary)
        flags = ['-std=gnu17', '-I' + str(DEVICE / 'drivers/BootProgress'),
                 '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
                 '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_EARLY_HUD=1',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
                 '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_LSD_LONGRUN=1',
                 '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1', '-DXNU_FAIRLADY_SWAP_PATH=1']
        fixture = DEVICE / 'drivers/BootProgress/Test'
        console = (fixture / 'console.c').read_text().replace('#include "../BootProgress.c"',
            '#include "' + str(CURRENT / 'build/fairlady/boot-progress/BootProgress.c') + '"')
        (directory / 'console.c').write_text(console)
        original = (fixture / 'scanout-hud.c').read_text()
        decoder = original[original.index('static void decode('):original.index('\nint main(void)')]
        source = (PATCHES / 'compact-hud.c').read_text().replace('@DECODE@', decoder)
        execute(directory, 'compact-hud', source, flags)
        policy = '#include <cassert>\n#include "' + str(PATCHES / 'RamKeyStorePolicy.h') + '"\n'
        policy += '''int main() {
    for (unsigned requested = 0; requested < 3; requested++)
    for (unsigned persistent = 0; persistent < 4; persistent++)
    for (unsigned ephemeral = 0; ephemeral < 3; ephemeral++)
    for (int stage = 0; stage < 6; stage++)
    for (int status = -1; status < 2; status++)
    for (int readonly = -1; readonly < 2; readonly++) {
        bool expected = requested == 1 && persistent == 0 && ephemeral == 1 && stage == 4 && status == 0 && readonly == 0;
        assert(fairlady_ram_keystore_allowed(requested, persistent, ephemeral, stage, status, readonly) == expected);
    }
}'''
        execute(directory, 'ram-guard', policy, ['-std=c++17', '-Wall', '-Wextra', '-Werror'], 'clang++')
    report = dict(asan_ubsan=True, actual_service_and_der_exercised=True, default_closed=True,
                  persistent_or_uninitialized_data_refused=True, guarded_at_every_call=True,
                  four_bounded_hud_rows=True, old_periodic_stack_rows_not_called=True,
                  unchanged_row_suppression=True, exit_fault_panic_priority=True,
                  unsupported_crypto_selectors_refused=True, short_descriptor_write_refused=True,
                  hardware_tested=False)
    (CURRENT / 'analysis/host-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
