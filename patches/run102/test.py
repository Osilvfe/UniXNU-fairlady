import json
from pathlib import Path
import runpy
import tempfile


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run102'


def main():
    previous = DEVICE / 'patches/run101/test.py'
    source = previous.read_text().replace('out/current/run101', 'out/current/run102').replace('RUN101', 'RUN102')
    namespace = {'__file__': str(previous), '__name__': 'run101_harness'}
    exec(compile(source, str(previous), 'exec'), namespace)
    namespace['main']()
    execute = runpy.run_path(str(DEVICE / 'patches/run93/test.py'))['execute']
    prefix = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-ui-probe.py'))['PREFIX']
    replacements = {
        'uint64_t pc,lr,trap,sp,fp;': 'uint64_t pc,lr,trap,sp,fp,options,remote;',
        'struct task {unsigned': 'struct ipc_space; typedef struct ipc_space *ipc_space_t;\nstruct task {ipc_space_t itk_space;unsigned',
        'assert(index==16);return registers->trap;': 'if(index==1)return registers->options;if(index==3)return registers->remote;assert(index==16);return registers->trap;',
    }
    for before, after in replacements.items():
        assert prefix.count(before) == 1, before
        prefix = prefix.replace(before, after)
    probe = (CURRENT / 'build/fairlady/display/UiProcessProbe.c').read_text()
    body = probe[probe.index('struct proc;'):]
    fixture = Path(__file__).with_name('peer-test.c').read_text().replace('@PROBE_SOURCE@', body)
    with tempfile.TemporaryDirectory(prefix='fairlady-run102-') as temporary:
        flags = ['-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-misleading-indentation', '-pthread',
                 '-DXNU_FAIRLADY_UI_ROLE_PROBE=1', '-DXNU_FAIRLADY_LSD_TRACE=1',
                 '-DXNU_FAIRLADY_LSD_ACTIVITY=1', '-DXNU_FAIRLADY_UI_DISPLAY_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_PROFILED=1', '-DXNU_FAIRLADY_UI_NETWORK_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_POST_UUID=1', '-DXNU_FAIRLADY_UI_CHRONO_CHAIN=1',
                 '-DXNU_FAIRLADY_UI_MACH_PEER=1']
        execute(Path(temporary), 'mach-peers', prefix + fixture, flags)
    validate = runpy.run_path(str(DEVICE / 'patches/run93/analyze-hardware.py'))['photographed_address']
    for raw in ('21e609b4', '194b9e50', '0', '8000000000', '100000001'):
        try:
            validate(raw)
        except ValueError:
            continue
        raise AssertionError(raw)
    for path in (DEVICE / 'patches').glob('run*/hardware-*.json'):
        evidence = json.loads(path.read_text())
        if evidence.get('build') == '21H461':
            for page in evidence.get('stack_pages', []):
                for address in page['addresses']:
                    validate(address)
    original = DEVICE / 'out/build-support/feeds/xnu-0b4b910d/osfmk'
    assert '/* 47 */ MACH_TRAP(mach_msg2_trap, 8, 16, munge_llllllll)' in (original / 'kern/syscall_sw.c').read_text()
    assert '.msgh_remote_port  = (mach_port_name_t)(mr_lp)' in (original / 'ipc/mach_msg.c').read_text()
    path = CURRENT / 'analysis/host-tests.json'
    report = json.loads(path.read_text())
    report.update(mach_peer_lifetimes_and_errors_exercised=True, mach_peer_frontend_does_not_lookup_ports=True,
                  mach_peer_error_cases=[0, 1, 2, 3, 4, 5], photographed_native_address_guard_exercised=True,
                  matching_xnu_mach_msg2_argument_abi_checked=True)
    path.write_text(json.dumps(report, indent=2) + '\n')


if __name__ == '__main__':
    main()
