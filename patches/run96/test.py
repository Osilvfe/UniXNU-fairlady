import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run96'


def main():
    previous = DEVICE / 'patches/run93/test.py'
    source = previous.read_text().replace('out/current/run93', 'out/current/run96')
    source = source.replace("source = (OUTPUT / 'xnu-source/iokit/Kernel/IOUserClient.cpp').read_text()",
        "source = (DEVICE / 'out/current/run93/build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp').read_text()")
    namespace = {'__file__': str(previous), '__name__': 'run93_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    execute = namespace['execute']

    def current_execute(directory, name, content, flags, compiler='clang'):
        content = content.replace('XNU PANIC / RUN93', 'XNU PANIC / RUN96')
        if name == 'hud':
            content = content.replace('LS sc=0 cap=0', 'IO w=0')
            content = content.replace('ACT caller not captured', 'probe row=8')
            content = content.replace('assert(strstr(text, "probe row=5"));', 'assert(strstr(text, "probe row=8"));')
            content = content.replace('assert(strstr(text, "LS EXIT p=73"));', 'assert(strstr(text, "UI BB X=1 E=1"));')
            content = content.replace('ui_exits[0].count = ui_exits[0].failures = 1;',
                'ui_exits[2].count = 1; char exits[96]; scanout_service_line(0, exits, sizeof(exits)); '
                'assert(strstr(exits, "CM X=1 E=0") && !strstr(exits, "RB X=")); '
                'ui_exits[2].count = 0; ui_exits[0].count = ui_exits[0].failures = 1;')
            content += '\nvoid native_lsd_storage_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "VAR s=4 e=0 a=834812/1048576K ro=0 age=1"); }\n'
            content = content.replace('assert(strstr(text, "sample=B:0"));',
                'assert(strstr(text, "sample=B:0") && strstr(text, "834812/1048576K") && strstr(text, "probe row=0") && strstr(text, "probe row=6"));')
        if compiler != 'clang++':
            flags += ['-DXNU_FAIRLADY_LSD_LONGRUN=1', '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1']
        return execute(directory, name, content, flags, compiler)

    namespace['execute'] = current_execute
    namespace['main']()
    with tempfile.TemporaryDirectory(prefix='fairlady-run96-') as temporary:
        directory = Path(temporary)
        prefix = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-ui-probe.py'))['PREFIX']
        probe = (CURRENT / 'build/fairlady/display/UiProcessProbe.c').read_text()
        body = probe[probe.index('struct proc;'):]
        flags = ['-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation', '-pthread',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
                 '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1']
        execute(directory, 'probe', prefix + body + Path(__file__).with_name('probe-test.c').read_text(), flags)
        console = (DEVICE / 'drivers/BootProgress/Test/console.c').read_text().replace(
            '#include "../BootProgress.c"', '#include "' + str(CURRENT / 'build/fairlady/boot-progress/BootProgress.c') + '"')
        (directory / 'console.c').write_text(console + '\nunsigned native_owner_initial_var_entries = 205;\n')
        execute(directory, 'memory-hud', (DEVICE / 'patches/run95/memory-hud-test.c').read_text(),
                ['-std=gnu17', '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_EARLY_HUD=1',
                 '-I' + str(DEVICE / 'out/build-support/xnu-sdk/drivers/DarwinBoot/DarwinBootPkg/Driver'),
                 '-I' + str(CURRENT / 'build/fairlady/boot-progress')])
    for name in ('test-fairlady-ui-roles.py', 'test-fairlady-lsd-activity-probe.py'):
        subprocess.run(['python', str(DEVICE / 'scripts' / name)], check=True)
    report_path = CURRENT / 'analysis/host-tests.json'
    report = json.loads(report_path.read_text())
    report.update(display_roles_selected_with_lsd_macros_enabled=True, coherent_snapshot_four_pages=True,
                  blocked_probe_cannot_block_frontend=True, map_and_thread_references_balanced=True,
                  actual_ram_row_not_hardcoded=True, data_space_and_io_visible=True,
                  old_role_and_lsd_profiles_compatible=True)
    report_path.write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
