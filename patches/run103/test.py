import json
from pathlib import Path
import runpy
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run103'


def main():
    previous = DEVICE / 'patches/run102/test.py'
    source = previous.read_text().replace('out/current/run102', 'out/current/run103').replace('RUN102', 'RUN103')
    namespace = {'__file__': str(previous), '__name__': 'run102_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    namespace['main']()
    execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
    prefix = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-ui-probe.py'))['PREFIX']
    replacements = {
        'uint64_t pc,lr,trap,sp,fp;': 'uint64_t pc,lr,trap,sp,fp,options,remote,receive;',
        'struct task {unsigned': 'struct ipc_space; typedef struct ipc_space *ipc_space_t;\nstruct task {ipc_space_t itk_space;unsigned',
        'assert(index==16);return registers->trap;': 'if(index==1)return registers->options;if(index==3)return registers->remote;if(index==5)return registers->receive;assert(index==16);return registers->trap;',
    }
    for before, after in replacements.items():
        assert prefix.count(before) == 1, before
        prefix = prefix.replace(before, after)
    probe = (CURRENT / 'build/fairlady/display/UiProcessProbe.c').read_text()
    body = probe[probe.index('struct proc;'):]
    fixture = Path(__file__).with_name('reply-test.c').read_text().replace('@PROBE_SOURCE@', body)
    with tempfile.TemporaryDirectory(prefix='fairlady-run103-') as temporary:
        directory = Path(temporary)
        flags = ['-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation', '-pthread',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
                 '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_PROFILED=1', '-DXNU_FAIRLADY_UI_NETWORK_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_POST_UUID=1', '-DXNU_FAIRLADY_UI_CHRONO_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_MACH_PEER=1', '-DXNU_FAIRLADY_UI_REPLY_PEER=1']
        execute(directory, 'reply-peers', prefix + fixture, flags)
        functions = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-display-trace.py'))['function']
        adapter = (CURRENT / 'build/fairlady/display/FairladyDisplay.cpp').read_text()
        observers = '\n'.join(functions(adapter, name, declaration) for name, declaration in (
            ('isDisplayClient', 'static bool '),
            ('native_legacy_userclient_enter', 'extern "C" uint32_t '),
            ('native_legacy_userclient_step', 'extern "C" void '),
            ('native_legacy_rpc_observed', 'extern "C" void '),
            ('native_legacy_swap_validation_observed', 'extern "C" void '),
            ('displayStatus', 'static const char *'),
            ('native_legacy_swap_path_line', 'extern "C" void ')))
        wrapper = functions((DEVICE / 'out/current/run93/build/fairlady/xnu-source/iokit/Kernel/IOUserClient.cpp').read_text(),
                            'IOUserClient::callExternalMethod', 'IOReturn\n')
        fixture = Path(__file__).with_name('swap-test.cpp').read_text()
        fixture = fixture.replace('@OBSERVERS@', observers).replace('@WRAPPER@', wrapper)
        fixture = fixture.replace('@WIRE@', (CURRENT / 'build/fairlady/display/Native17Wire.cpp').read_text())
        (directory / 'libkern').mkdir()
        (directory / 'libkern/libkern.h').write_text('#include <stdio.h>\n')
        execute(directory, 'swap-path', fixture, ['-std=c++17', '-Wall', '-Wextra', '-Werror',
                '-DDEVELOPMENT=1', '-DXNU_NATIVE_LEGACY_TRACE=1', '-DXNU_FAIRLADY_SWAP_PATH=1',
                '-I' + str(CURRENT / 'build/fairlady/display'), '-I' + str(directory)], 'clang++')
    subprocess.run(['python', str(Path(__file__).with_name('native-dispatch-test.py'))], cwd=DEVICE, check=True)
    path = CURRENT / 'analysis/host-tests.json'
    report = json.loads(path.read_text())
    report.update(native_reply_peer_lifetimes_exercised=True, native_reply_peer_statuses=[6, 7, 8],
                  receive_only_candidate_not_promoted_without_native_evidence=True,
                  native17_swap_path_source_exercised=True, actual_native17_dispatch_instructions_exercised=True)
    path.write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
