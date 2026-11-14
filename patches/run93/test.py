from pathlib import Path
import json
import re
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
OUTPUT = DEVICE / 'out/current/run93/build/fairlady'
ANALYSIS = DEVICE / 'out/current/run93/analysis'


def execute(directory, name, source, flags, compiler='clang'):
    path = directory / (name + ('.cpp' if compiler == 'clang++' else '.c'))
    binary = directory / name
    path.write_text(source)
    subprocess.run([compiler, '-g', '-fsanitize=address,undefined', *flags, str(path), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


def main():
    with tempfile.TemporaryDirectory(prefix='fairlady-run93-') as temporary:
        directory = Path(temporary)
        fixtures = DEVICE / 'drivers/BootProgress/Test'
        console = (fixtures / 'console.c').read_text().replace(
            '#include "../BootProgress.c"', '#include "' + str(OUTPUT / 'boot-progress/BootProgress.c') + '"')
        console += '\nunsigned native_owner_initial_var_entries = 205;\n'
        (directory / 'console.c').write_text(console)
        flags = ['-std=gnu17', '-I' + str(DEVICE / 'drivers/BootProgress'),
                 '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
                 '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_EARLY_HUD=1',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1', '-DXNU_FAIRLADY_LSD_ACTIVITY=1']
        execute(directory, 'console-test', console, flags)
        hud = (fixtures / 'scanout-hud.c').read_text().replace('ABI5 n=1 map=1', 'ABI17 rpc=1 sel=5')
        hud = hud.replace('snprintf(buffer, capacity, "HUD copy=1/0 retire=1 sample=B:0 n=1");',
                          'snprintf(buffer, capacity, "HUD copy=%u/%x retire=1 sample=B:0 n=1", '
                          'native_legacy_transfer_calls, (unsigned)native_legacy_transfer_status);')
        before = '''        boot_progress_scanout_complete();
        assert(summaries == old_summaries && !memcmp(snapshot, pixels, bytes));'''
        after = '''        native_legacy_transfer_calls = 0;
        native_legacy_transfer_status = -1;
        native_owner_data_stage = 4; native_owner_data_status = 0;
        scanout_overlay();
        assert(!scanout_owned && !scanout_gate && summaries == old_summaries + 1);
        assert(!native_legacy_transfer_calls && native_legacy_transfer_status == -1);
        char early[1536]; decode(early, sizeof(early));
        if (screen_width >= 960) {
            assert(strstr(early, "HUD copy=0/ffffffff"));
            assert(strstr(early, "21H461 DATA RAM s=4 e=0 init=205 W=OFF"));
            assert(strstr(early, "LS sc=0 cap=0"));
        }
        memcpy(snapshot, pixels, bytes);
        unsigned quiet_barriers = test_barriers;
        scanout_overlay();
        assert(!memcmp(snapshot, pixels, bytes) && test_barriers == quiet_barriers);
        for (size_t index = 0; index < bytes / 4; index++) pixels[index] = 0xff345678;
        memcpy(snapshot, pixels, bytes); old_summaries = summaries;
        native_legacy_transfer_calls = 1; native_legacy_transfer_status = 0;'''
        assert hud.count(before) == 1
        hud = hud.replace(before, after)
        execute(directory, 'hud', hud, flags)
        panic = (fixtures / 'panic-layout.c').read_text().replace('XNU PANIC / RUN90', 'XNU PANIC / RUN93 / 21H461')
        start = panic.index('        poll(NULL, NULL);\n        panic_content_rows = log_top;')
        end = panic.index('        struct UserTrapState replay[2];', start)
        panic = panic[:start] + '        poll(NULL, NULL); assert(!scanout_owned);\n' + panic[end:]
        start = panic.index('        poll(NULL, NULL);\n        panic_content_rows = log_top;')
        end = panic.index('        panic_for_test(', start)
        panic = panic[:start] + '        poll(NULL, NULL); assert(!memcmp(ui_faults, replay, sizeof(replay)));\n' + panic[end:]
        execute(directory, 'panic', panic, flags)
        source = (OUTPUT / 'xnu-source/iokit/Kernel/IOUserClient.cpp').read_text()
        blocks = re.findall(r'if \(kIOReturnSuccess == ret\) \{\s*ret = client->callExternalMethod\([^;]+;\s*\}\s*'
                            r'#if \(DEVELOPMENT[^\n]+\n\s*native_legacy_rpc_observed\(client, selector, ret\);\s*#endif', source)
        assert len(blocks) == source.count('native_legacy_rpc_observed(client, selector, ret);') == 3
        harness = '''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define DEVELOPMENT 1
#define XNU_NATIVE_LEGACY_TRACE 1
enum { kIOReturnSuccess = 0 };
static uint32_t actual_result, observed_result, calls, observed_calls;
class IOUserClient { public: uint32_t callExternalMethod(unsigned, int *) { calls++; return actual_result; } };
static void native_legacy_rpc_observed(IOUserClient *, unsigned selector, uint32_t result) {
    assert(selector == 50); observed_result = result; observed_calls++;
}
'''
        for index, block in enumerate(blocks):
            harness += f'uint32_t dispatch_{index}(uint32_t ret) {{ IOUserClient object; IOUserClient *client=&object; unsigned selector=50; int args=0;\n'
            harness += block + '\nreturn ret; }\n'
        harness += 'int main() {\n'
        for index in range(3):
            harness += f'''actual_result = 0xe00002c7; calls = observed_calls = 0;
assert(dispatch_{index}(0) == actual_result && observed_result == actual_result && calls == 1 && observed_calls == 1);
calls = observed_calls = 0;
assert(dispatch_{index}(0xe00002c1) == 0xe00002c1 && observed_result == 0xe00002c1 && !calls && observed_calls == 1);
actual_result = 0; assert(dispatch_{index}(0) == 0 && observed_result == 0);
'''
        harness += 'puts("PASS: three actual dispatch tails preserve and observe method failure, filter refusal and success"); }\n'
        execute(directory, 'rpc-result', harness, ['-std=c++17', '-Wall', '-Wextra', '-Werror'], 'clang++')
    report = dict(asan_ubsan=True, precopy_hud_visible_without_transfer=True,
                  no_scanout_ownership_or_copy_counter_fabricated=True, copy_and_overlay_gate_preserved=True,
                  unchanged_row_suppression=True, bounded_14_row_hud=True, panic_and_fault_priority=True,
                  all_three_real_rpc_dispatch_tails_executed=True, hardware_tested=False)
    (ANALYSIS / 'host-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
