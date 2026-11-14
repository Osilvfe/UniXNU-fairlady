#!/usr/bin/env python3
"""Exercise the actual XNU dispatch wrapper and owned display filter on the host."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def function(source, name, prefix):
    start = source.index(prefix + name + '(')
    brace = source.index('{', start)
    depth, end = 1, brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--xnu-source', required=True, type=Path)
    args = parser.parse_args()
    source = (args.xnu_source / 'iokit/Kernel/IOUserClient.cpp').read_text()
    adapter = (ROOT / 'drivers/Display/FairladyDisplay.cpp').read_text()
    wrapper = function(source, 'IOUserClient::callExternalMethod', 'IOReturn\n')
    enter = function(adapter, 'native_legacy_userclient_enter', 'extern "C" uint32_t ')
    step = function(adapter, 'native_legacy_userclient_step', 'extern "C" void ')
    classifier = function(adapter, 'isDisplayClient', 'static bool ')
    rpc = function(adapter, 'native_legacy_rpc_observed', 'extern "C" void ')
    decisions = re.findall(r'#if \(DEVELOPMENT \|\| DEBUG\)[^\n]+\n\tnative_legacy_rpc_observed[^\n]+\n#endif\n\n\tif \(kIOReturnSuccess == ret\) \{\n\t\tret = client->callExternalMethod\([^\n]+\);\n\t\}', source)
    if len(decisions) != 3:
        raise AssertionError('Expected all three original method/filter decision observations')
    fixture = r'''
#include <cassert>
#include <cstring>
#include "DisplayTrace.h"
using IOReturn = int;
enum { kIPCLockNone, kIPCLockRead, kIPCLockWrite, kIOReturnSuccess = 0 };
struct IOExternalMethodArguments { unsigned marker; };
struct IOExternalMethodArgumentsOpaque {};
static DisplayTrace clientTrace;
static uint64_t clientIds[8];
static volatile uint32_t native_legacy_rpc_calls, native_legacy_rpc_selector;
static volatile int native_legacy_rpc_status = -1;
static bool matched;
static int proc_selfpid() { return 77; }
static void expectPhase(unsigned phase) {
    if (XNU_NATIVE_LEGACY_TRACE && matched)
        assert(display_trace_snapshot(&clientTrace).phase == phase);
}
class IOService {
public:
    bool display = false;
    void *metaCast(const char *name) {
        assert(!strcmp(name, "NativeLegacyDisplay")); return display ? this : nullptr;
    }
};
class IOUserClient {
public:
    bool defaultLocking = true, defaultLockingSingleThreadExternalMethod = false, uc2022 = false;
    IOService *provider = nullptr;
    unsigned enters = 0, exits = 0, calls = 0;
    uint64_t identifier = 0;
    IOService *getProvider() { return provider; }
    uint64_t getRegistryEntryID() { return identifier; }
    void ipcEnter(int lock) { assert(lock == (defaultLocking ? kIPCLockRead : kIPCLockNone)); enters++; expectPhase(1); }
    void ipcExit(int lock) { assert(lock == (defaultLocking ? kIPCLockRead : kIPCLockNone)); exits++; expectPhase(3); }
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *args) {
        assert(selector == 6 && args->marker == 42); calls++; expectPhase(2);
        args->marker = 43; return (int)0xe00002d5U;
    }
    IOReturn callExternalMethod(uint32_t, IOExternalMethodArguments *);
};
class IOUserClient2022 : public IOUserClient {
public:
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArgumentsOpaque *opaque) {
        return IOUserClient::externalMethod(selector, reinterpret_cast<IOExternalMethodArguments *>(opaque));
    }
};
'''
    fixture += '\n'.join((classifier, enter, step, rpc, wrapper))
    fixture += '\nIOReturn filterThenDispatch(IOUserClient *client, uint32_t selector, IOExternalMethodArguments &args, IOReturn ret) {\n'
    fixture += decisions[0] + '\nreturn ret;\n}\n'
    fixture += r'''
int main() {
    IOService display, unrelated;
    display.display = true;
    IOUserClient2022 client;
    for (unsigned mode = 0; mode < 4; mode++) {
        client.provider = mode ? &display : &unrelated;
        matched = mode != 0;
        client.defaultLocking = mode != 2;
        client.uc2022 = mode == 3;
        IOExternalMethodArguments args = {42};
        assert(client.callExternalMethod(6, &args) == (int)0xe00002d5U);
        assert(args.marker == 43 && client.enters == mode + 1 && client.exits == mode + 1 && client.calls == mode + 1);
        assert(clientTrace.methods == (XNU_NATIVE_LEGACY_TRACE ? mode : 0));
        if (XNU_NATIVE_LEGACY_TRACE && matched) {
            DisplayTraceEntry record = display_trace_snapshot(&clientTrace);
            assert(record.phase == 4 && record.status == (int)0xe00002d5U && record.pid == 77 && record.selector == 6);
            assert(clientTrace.method_returns == clientTrace.methods);
        }
    }
    client.provider = nullptr;
    assert(!native_legacy_userclient_enter(&client, 0, 6));
    assert(!native_legacy_userclient_enter(nullptr, 0, 6));
    clientIds[0] = 123;
    client.identifier = 123;
    uint32_t identityToken = native_legacy_userclient_enter(&client, 0, 6);
    assert(identityToken);
    native_legacy_userclient_step(identityToken, 4, 0);
    client.identifier = 124;
    assert(!native_legacy_userclient_enter(&client, 0, 6));
    client.provider = &display;
    matched = true;
    IOExternalMethodArguments args = {42};
    unsigned previousCalls = client.calls;
    assert(filterThenDispatch(&client, 6, args, (int)0xe00002c1U) == (int)0xe00002c1U);
    assert(client.calls == previousCalls && args.marker == 42);
    if (XNU_NATIVE_LEGACY_TRACE) assert(native_legacy_rpc_calls == 1 && native_legacy_rpc_status == (int)0xe00002c1U && native_legacy_rpc_selector == 6);
    assert(filterThenDispatch(&client, 6, args, 0) == (int)0xe00002d5U);
    assert(client.calls == previousCalls + 1 && args.marker == 43);
    assert(native_legacy_rpc_calls == (XNU_NATIVE_LEGACY_TRACE ? 2 : 0));
}
'''
    with tempfile.TemporaryDirectory(prefix='fairlady-display-trace-') as directory:
        directory = Path(directory)
        path = directory / 'dispatch.cpp'
        path.write_text(fixture)
        for enabled in (0, 1):
            output = directory / f'dispatch-{enabled}'
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-fsanitize=address,undefined', '-DDEVELOPMENT=1',
                            '-DXNU_NATIVE_LEGACY_DISPLAY=1', f'-DXNU_NATIVE_LEGACY_TRACE={enabled}',
                            '-I', str(ROOT / 'drivers/Display'),
                            str(path), '-o', str(output)], check=True)
            subprocess.run([output], check=True)
    print('PASS: actual XNU dispatch, owned provider filter, lock/dispatch/return phases, unchanged errors/outputs and disabled guard')


if __name__ == '__main__':
    main()
