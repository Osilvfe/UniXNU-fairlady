import json
from pathlib import Path
import runpy
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run107'
PATCHES = Path(__file__).resolve().parent


def main():
    execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
    with tempfile.TemporaryDirectory(prefix='fairlady-run107-') as temporary:
        directory = Path(temporary)
        execute(directory, 'spmi', (PATCHES / 'spmi-test.cpp').read_text(),
                ['-std=c++17', '-Wall', '-Wextra', '-Werror', '-I' + str(PATCHES)], 'clang++')
        flags = ['-std=gnu17', '-I' + str(DEVICE / 'drivers/BootProgress'),
                 '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
                 '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_EARLY_HUD=1',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
                 '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_LSD_LONGRUN=1',
                 '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1', '-DXNU_FAIRLADY_SWAP_PATH=1']
        fixtures = DEVICE / 'drivers/BootProgress/Test'
        console = (fixtures / 'console.c').read_text().replace('#include "../BootProgress.c"',
            '#include "' + str(CURRENT / 'build/fairlady/boot-progress/BootProgress.c') + '"')
        (directory / 'console.c').write_text(console)
        original = (fixtures / 'scanout-hud.c').read_text()
        decoder = original[original.index('static void decode('):original.index('\nint main(void)')]
        source = (DEVICE / 'patches/run106/compact-hud.c').read_text().replace('@DECODE@', decoder).replace('RUN106', 'RUN107')
        source = source.replace('strstr(text, "SW5 c/l/d/e=")', 'strstr(text, "KEYS s=5")')
        source += '\nvoid fairlady_input_start(void) {}\nvoid fairlady_input_progress_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "KEYS s=5 r=0 n=3 b=1"); }\n'
        execute(directory, 'compact-hud', source, flags)
        functions = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-display-trace.py'))['function']
        probe = (CURRENT / 'build/fairlady/display/UiProcessProbe.c').read_text()
        body = functions(probe, 'native_ui_probe_start', 'void ')
        assert 'kernel_thread_start' not in body and 'native_lsd_storage_start' not in body
        quiet = 'static unsigned uiStarted, captures; static void uiWorker(void) {captures++;}\n' + body
        quiet += '\nint main(void) { native_ui_probe_start(); native_ui_probe_start(); return !uiStarted || captures; }\n'
        execute(directory, 'no-old-workers', quiet, ['-std=c11', '-Wall', '-Wextra', '-Werror'])
    report = dict(asan_ubsan=True, v8_map_and_observer_protocol_exercised=True,
                  only_observer_read_commands_written=True, no_pmic_configuration_writes=True,
                  duplicate_and_wrong_owner_refused=True, read_failure_does_not_change_output=True,
                  exact_real_key_masks_and_32ms_filter_exercised=True, failed_reads_release_keys=True,
                  four_row_hud_and_exception_priority=True, old_diagnostic_workers_not_started=True,
                  hardware_tested=False)
    (CURRENT / 'analysis/host-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
