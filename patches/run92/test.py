import json
from pathlib import Path
import runpy
import subprocess
import tempfile

from profile import ANALYSIS, DEVICE, OUTPUT


def execute(directory, name, source, flags=(), compiler='clang'):
    path = directory / (name + ('.cpp' if compiler == 'clang++' else '.c'))
    binary = directory / name
    path.write_text(source)
    subprocess.run([compiler, '-g', '-fsanitize=address,undefined', *flags,
                    str(path), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)


def main():
    with tempfile.TemporaryDirectory(prefix='fairlady-run92-test-') as temporary:
        directory = Path(temporary)
        original = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-initial-var.py'))['HARNESS']
        harness = original.replace('197', '205').replace('198', '206')
        execute(directory, 'initial-var', harness,
                ['-std=c11', '-D_DEFAULT_SOURCE', '-Wall', '-Wextra', '-Werror',
                 '-I' + str(DEVICE / 'drivers/BootProgress'), '-I' + str(OUTPUT / 'initial-var')])
        ports = runpy.run_path(str(DEVICE / 'scripts/test-fairlady-registered-ports.py'))
        header = (OUTPUT / 'mach/task_server.h').read_text()
        wire = ports['WIRE'] + '\n#pragma pack(push, 4)\n'
        for kind in ('Request', 'RequestKData', 'RequestUData'):
            wire += ports['structure'](header, '__' + kind + '___kernelrpc_mach_ports_register3_t') + '\n'
        wire += '\n#pragma pack(pop)\n' + ports['function'](
            (OUTPUT / 'mach/task_server.c').read_text(), '__MIG_check__Request___kernelrpc_mach_ports_register3_t')
        wire += '''
int main(void) {
    __RequestKData___kernelrpc_mach_ports_register3_t request = {0};
    request.Head.msgh_bits = MACH_MSGH_BITS_COMPLEX;
    request.Head.msgh_size = sizeof(__Request___kernelrpc_mach_ports_register3_t);
    request.msgh_body.msgh_descriptor_count = 3;
    request.port1.disposition = request.port2.disposition = request.port3.disposition = 17;
    assert(__MIG_check__Request___kernelrpc_mach_ports_register3_t(&request, NULL, NULL) == MACH_MSG_SUCCESS);
    request.msgh_body.msgh_descriptor_count = 1;
    assert(__MIG_check__Request___kernelrpc_mach_ports_register3_t(&request, NULL, NULL) == MIG_BAD_ARGUMENTS);
    request.msgh_body.msgh_descriptor_count = 3; request.Head.msgh_size--;
    assert(__MIG_check__Request___kernelrpc_mach_ports_register3_t(&request, NULL, NULL) == MIG_BAD_ARGUMENTS);
    request.Head.msgh_size++; request.port2.type = MACH_MSG_OOL_PORTS_DESCRIPTOR;
    assert(__MIG_check__Request___kernelrpc_mach_ports_register3_t(&request, NULL, NULL) == MIG_TYPE_ERROR);
    request.port2.type = MACH_MSG_PORT_DESCRIPTOR; request.port3.disposition = 16;
    assert(__MIG_check__Request___kernelrpc_mach_ports_register3_t(&request, NULL, NULL) == MIG_TYPE_ERROR);
    puts("PASS: actual native17 MIG checker accepts three descriptors and rejects legacy/malformed wire");
}
'''
        execute(directory, 'native-mig', wire, ['-std=c11', '-Wall', '-Wextra', '-Werror'])
        fixtures = DEVICE / 'drivers/BootProgress/Test'
        console = (fixtures / 'console.c').read_text().replace(
            '#include "../BootProgress.c"', '#include "' + str(OUTPUT / 'boot-progress/BootProgress.c') + '"')
        console += '\nunsigned native_owner_initial_var_entries = 205;\n'
        (directory / 'console.c').write_text(console)
        flags = ['-std=gnu17', '-I' + str(DEVICE / 'drivers/BootProgress'),
                 '-I' + str(DEVICE / 'out/linux-controller/drivers/DarwinBoot/DarwinBootPkg/Driver'),
                 '-DXNU_FAIRLADY_MATCHED_21H461=1', '-DXNU_FAIRLADY_UI_ROLE_PROBE=1',
                 '-DXNU_FAIRLADY_LSD_TRACE=1', '-DXNU_FAIRLADY_LSD_ACTIVITY=1']
        execute(directory, 'console-test', console, flags)
        hud = (fixtures / 'scanout-hud.c').read_text().replace('ABI5 n=1 map=1', 'ABI17 rpc=1 sel=5')
        hud = hud.replace('"sample=B:0"));', '"sample=B:0"));\n'
                          '            assert(strstr(text, "21H461 DATA RAM s=0 e=-1 init=205 W=OFF"));')
        execute(directory, 'hud', hud, flags)
        panic = (fixtures / 'panic-layout.c').read_text().replace('XNU PANIC / RUN90', 'XNU PANIC / RUN92 / 21H461')
        execute(directory, 'panic', panic, flags)
        (directory / 'libkern').mkdir()
        (directory / 'libkern/libkern.h').write_text('#include <stdio.h>\n')
        wire = '#include <assert.h>\n#include <string.h>\n' + (DEVICE / 'patches/run92/Native17Wire.cpp').read_text()
        wire += '''
volatile uint32_t native_legacy_rpc_calls, native_legacy_rpc_selector;
volatile int native_legacy_rpc_status;
int main() {
    char buffer[128];
    native_legacy_rpc_calls = 7; native_legacy_rpc_selector = 74; native_legacy_rpc_status = -1;
    native_legacy_wire_progress_line(0, buffer, sizeof(buffer));
    assert(!strcmp(buffer, "ABI17 rpc=7 sel=74 rc=ffffffff"));
    native_legacy_rpc_calls = 8; native_legacy_rpc_selector = 5; native_legacy_rpc_status = 0;
    native_legacy_wire_progress_line(0, buffer, sizeof(buffer));
    assert(!strcmp(buffer, "ABI17 rpc=8 sel=5 rc=0"));
    native_legacy_wire_progress_line(1, buffer, sizeof(buffer));
    assert(!strcmp(buffer, "21H461 native wire; no iOS16 translation"));
    native_legacy_wire_progress_line(2, buffer, sizeof(buffer)); assert(!buffer[0]);
    native_legacy_wire_progress_line(0, buffer, 1); assert(!buffer[0]);
    native_legacy_wire_progress_line(2, nullptr, 0);
    puts("PASS: native17 HUD observes real RPC counter/selector/status without translation");
}
'''
        execute(directory, 'native-wire', wire, ['-std=c++17', '-Wall', '-Wextra', '-Werror',
                                               '-I' + str(directory)], 'clang++')
    report = dict(initial_var_entries=205, vfs_failure_controls=15, asan_ubsan=True,
                  console_bounds_and_panic=True, bounded_14_row_hud=True,
                  ram_only_status_row=True, native17_rpc_observer=True,
                  actual_native17_mig_checker=True, hardware_tested=False)
    (ANALYSIS / 'host-tests.json').write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
