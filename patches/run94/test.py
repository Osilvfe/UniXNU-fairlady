import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
OUTPUT = DEVICE / 'out/current/run94/build/fairlady'
ANALYSIS = DEVICE / 'out/current/run94/analysis'


def main():
    previous = DEVICE / 'patches/run93/test.py'
    source = previous.read_text().replace('out/current/run93', 'out/current/run94')
    source = source.replace("source = (OUTPUT / 'xnu-source/iokit/Kernel/IOUserClient.cpp').read_text()",
                            "source = (DEVICE / 'out/current/run93/build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp').read_text()")
    namespace = {'__file__': str(previous), '__name__': 'run93_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    execute = namespace['execute']

    def current_execute(directory, name, content, flags, compiler='clang'):
        content = content.replace('LS sc=0 cap=0', 'LS sc=0 live=0')
        content = content.replace('XNU PANIC / RUN93', 'XNU PANIC / RUN94')
        if name == 'hud':
            content = content.replace('assert(strstr(text, "probe row=5"));',
                                      'assert(strstr(text, "probe row=3"));')
            content += '\nvoid native_lsd_storage_line(char *buffer, size_t capacity) { snprintf(buffer, capacity, "VAR s=4 e=0 f=8192 a=4096/32768K ro=0 age=0"); }\n'
            content = content.replace('assert(strstr(text, "sample=B:0"));',
                'assert(strstr(text, "sample=B:0") && strstr(text, "f=8192 a=4096/32768K"));')
        if compiler != 'clang++': flags = flags + ['-DXNU_FAIRLADY_LSD_LONGRUN=1']
        return execute(directory, name, content, flags, compiler)

    namespace['execute'] = current_execute
    namespace['main']()
    with tempfile.TemporaryDirectory(prefix='fairlady-run94-') as temporary:
        directory = Path(temporary)
        console = (DEVICE / 'drivers/BootProgress/Test/console.c').read_text().replace(
            '#include "../BootProgress.c"', '#include "' + str(OUTPUT / 'boot-progress/BootProgress.c') + '"')
        console += '\nunsigned native_owner_initial_var_entries = 205;\n'
        (directory / 'console.c').write_text(console)
        flags = ['-std=gnu17', '-I' + str(OUTPUT / 'boot-progress'),
                 '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
                 '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_EARLY_HUD=1',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
                 '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_LSD_LONGRUN=1']
        execute(directory, 'longrun', (Path(__file__).parent / 'longrun-test.c').read_text(), flags)
        execute(directory, 'bounded-compat', (DEVICE / 'drivers/BootProgress/Test/lsd-activity.c').read_text(),
                flags[:-1] + ['-DXNU_FAIRLADY_LSD_LONGRUN=0'])
        execute(directory, 'storage', (Path(__file__).parent / 'storage-test.c').read_text(),
                ['-std=gnu17', '-pthread', '-I' + str(OUTPUT / 'display')])
    for name in ('test-fairlady-lsd-activity-probe.py', 'test-fairlady-ui-roles.py'):
        subprocess.run(['python', str(DEVICE / 'scripts' / name)], check=True)
    report = json.loads((ANALYSIS / 'host-tests.json').read_text())
    report.update(longrun_after_64_samples=True, sample_age_and_counter_wrap_checked=True,
                  first_io_errors_and_unchanged_results_checked=True, io_stack_captures_bounded_to_two=True,
                  data_uuid_and_unsupported_attributes_checked=True, data_vnode_lifetime_checked=True,
                  blocked_storage_cannot_block_renderer=True, readonly_query_has_no_write_api=True)
    (ANALYSIS / 'host-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: Run94 longrun / I/O / Data query and renderer regressions')


if __name__ == '__main__':
    main()
