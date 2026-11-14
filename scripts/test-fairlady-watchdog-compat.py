#!/usr/bin/env python3
"""Qualify the source watchdog bridge and execute the unchanged watchdogd disabled path."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile


DEVICE = Path(__file__).resolve().parents[1]
EXPECTED_WATCHDOGD = '7951d706d73f906b5e0a139b09c05982385469b46e872d75da5da53c1fc4b1e1'


def require(value, message):
    if not value:
        raise AssertionError(message)


def source_checks():
    source = (DEVICE / 'drivers/WatchdogCompat/NativeWatchdogCompat.cpp').read_text()
    abi = (DEVICE / 'drivers/WatchdogCompat/WatchdogCompatABI.h').read_text()
    patch = (DEVICE / 'out/linux-controller/patches/xnu/native-watchdog-compat.patch').read_text()
    board = (DEVICE / 'board.toml').read_text()
    config = (DEVICE / 'configs/fairlady_defconfig').read_text()
    build = (DEVICE / 'out/linux-controller/scripts/build-xnu-4k-baseline.sh').read_text()
    for text in ('HardwareWatchdogAvailable", false', 'UserspaceMonitoringEnabled", false',
                 'kIOClientPrivilegeAdministrator', 'kIOReturnUnsupported',
                 'arguments->scalarOutput[0] = 0'):
        require(text in source, f'missing source boundary: {text}')
    for forbidden in ('mapDeviceMemory', 'getPhysicalAddress', 'ml_io_map', 'IOMemoryMap'):
        require(forbidden not in source, f'hardware access forbidden in compatibility service: {forbidden}')
    require('kConnectionType = 1' in abi and 'kCheckEnabledSelector = 0' in abi,
            'watchdog ABI constants changed')
    require('shape.selector != kCheckEnabledSelector' in abi,
            'unknown selectors must be rejected before dispatch')
    require('IOWatchdog' in patch and 'NativeWatchdogCompat' in patch and
            'XNU_NATIVE_WATCHDOG_COMPAT' in patch, 'guarded class alias missing')
    require('build-fairlady-watchdog-compat.py' in board, 'board archive recipe missing')
    require('CONFIG_XNU_NATIVE_WATCHDOG_COMPAT=y' in config, 'fairlady opt-in missing')
    require('IOUserClient.cpo_CFLAGS_ADD=-DXNU_NATIVE_WATCHDOG_COMPAT=$NATIVE_WATCHDOG_COMPAT' in build,
            'userspace matching guard is not wired')
    require(build.count('IOUserClient.cpo_CFLAGS_ADD=') == 1,
            'another make assignment would discard the userspace matching guard')
    require('IOTaskRegistryCompatibilityMatching' in patch and
            'a/iokit/Kernel/IOService.cpp' not in patch,
            'alias must be confined to the userspace matching entry')
    require('libWatchdogCompat.a' in build, 'watchdog archive is not linked')
    require('setProperty("IOPMUPrimary", 1ULL, 32)' in source,
            'PMU discovery requires OSNumber(1), not OSBoolean(true)')


def property_type_checks(source):
    methods = []
    for name in ('OSNumber', 'OSBoolean'):
        text = (source / f'libkern/c++/{name}.cpp').read_text()
        start = text.index(f'bool\n{name}::isEqualTo(')
        end = text.index(f'bool\n{name}::serialize(', start)
        methods.append(text[start:end])
    service = (source / 'iokit/Kernel/IOService.cpp').read_text()
    require('match = matchProps->isEqualTo( nextDict, nextDict);' in service,
            'IOPropertyMatch equality changed; re-audit before trusting the model')
    fixture = r'''
#include <cassert>
#include <cstdint>
class OSMetaClassBase { public: virtual ~OSMetaClassBase() = default; };
#define OSDynamicCast(className, object) dynamic_cast<className *>(const_cast<OSMetaClassBase *>(object))
class OSNumber : public OSMetaClassBase {
    uint64_t value;
public:
    explicit OSNumber(uint64_t input) : value(input) {}
    uint64_t unsigned64BitValue() const { return value; }
    bool isEqualTo(const OSNumber *) const;
    bool isEqualTo(const OSMetaClassBase *) const;
};
class OSBoolean : public OSMetaClassBase {
public:
    bool isEqualTo(const OSBoolean *) const;
    bool isEqualTo(const OSMetaClassBase *) const;
};
'''
    checks = r'''
int main() {
    OSNumber query(1), same(1), wrong(0);
    OSBoolean legacy;
    assert(query.isEqualTo(&same));
    assert(!query.isEqualTo(&wrong));
    assert(!query.isEqualTo(static_cast<OSMetaClassBase *>(&legacy)));
    assert(!legacy.isEqualTo(static_cast<OSMetaClassBase *>(&query)));
}
'''
    with tempfile.TemporaryDirectory(prefix='fairlady-pmu-types-') as temporary:
        program = Path(temporary) / 'types.cpp'
        executable = Path(temporary) / 'types'
        program.write_text(fixture + ''.join(methods) + checks)
        subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                        str(program), '-o', str(executable)], check=True)
        subprocess.run([executable], check=True)
    return {'actual_xnu_equality_methods_executed': True,
            'number_one_matches_number_one': True,
            'boolean_rejected_in_both_directions': True,
            'wrong_integer_rejected': True,
            'source_methods_sha256': hashlib.sha256(''.join(methods).encode()).hexdigest()}


def matching_checks(source):
    text = (source / 'iokit/Kernel/IOUserClient.cpp').read_text()
    start = text.index('static void\nIOTaskRegistryCompatibilityMatching(')
    end = text.index('\n}\n', start) + 3
    function = text[start:end]
    fixture = r'''
#include <cassert>
#include <string>
using task_t = void *;
const char *gIOProviderClassKey = "provider";
const char *gIOServiceNotificationUserKey = "user";
const char *gIOCompatibilityMatchKey = "compat";
bool kOSBooleanTrue = true;
bool allocationFails;
class OSObject { public: virtual ~OSObject() = default; };
class OSString : public OSObject {
public:
    std::string value;
    explicit OSString(const char *input) : value(input) {}
    bool isEqualTo(const char *input) { return value == input; }
    static OSString *withCString(const char *input) {
        return allocationFails ? nullptr : new OSString(input);
    }
    void release() { delete this; }
};
class OSDictionary {
public:
    OSString provider;
    bool user = false;
    explicit OSDictionary(const char *input) : provider(input) {}
    OSObject *getObject(const char *) { return &provider; }
    void setObject(const char *, OSString *input) { provider.value = input->value; }
    void setObject(const char *, bool input) { user = input; }
};
#define OSDynamicCast(className, object) dynamic_cast<className *>(object)
bool IOTaskRegistryCompatibility(task_t) { return false; }
'''
    checks = r'''
int main() {
    OSDictionary watchdog("IOWatchdog"), unrelated("IOStorageFamily"), failed("IOWatchdog");
    IOTaskRegistryCompatibilityMatching(nullptr, &watchdog);
    assert(watchdog.user);
#if XNU_NATIVE_WATCHDOG_COMPAT
    assert(watchdog.provider.value == "NativeWatchdogCompat");
#else
    assert(watchdog.provider.value == "IOWatchdog");
#endif
    IOTaskRegistryCompatibilityMatching(nullptr, &unrelated);
    assert(unrelated.user && unrelated.provider.value == "IOStorageFamily");
    allocationFails = true;
    IOTaskRegistryCompatibilityMatching(nullptr, &failed);
    assert(failed.user && failed.provider.value == "IOWatchdog");
}
'''
    with tempfile.TemporaryDirectory(prefix='fairlady-watchdog-match-') as temporary:
        directory = Path(temporary)
        program = directory / 'matching.cpp'
        program.write_text(fixture + function + checks)
        for enabled in (0, 1):
            executable = directory / f'matching-{enabled}'
            subprocess.run(['c++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                            '-Wno-unused-parameter', f'-DXNU_NATIVE_WATCHDOG_COMPAT={enabled}',
                            str(program), '-o', str(executable)], check=True)
            subprocess.run([executable], check=True)
    return {'enabled_and_disabled_source_paths_passed': True,
            'source_function_sha256': hashlib.sha256(function.encode()).hexdigest(),
            'unrelated_matching_unchanged': True, 'allocation_failure_leaves_original_query': True}


def execute_watchdogd(path, modules, pmu_primary=1):
    sys.path[:0] = [str(modules), str(DEVICE / 'out/linux-controller/kits/XnuPrelink')]
    from unicorn import Uc, UC_ARCH_ARM64, UC_MODE_ARM, UC_HOOK_CODE
    from unicorn.arm64_const import (UC_ARM64_REG_LR, UC_ARM64_REG_PC, UC_ARM64_REG_SP,
                                     UC_ARM64_REG_X0, UC_ARM64_REG_X1, UC_ARM64_REG_X2,
                                     UC_ARM64_REG_X3, UC_ARM64_REG_X4, UC_ARM64_REG_X5)
    from native_prelink import macho, backed_offset

    raw = path.read_bytes()
    digest = hashlib.sha256(raw).hexdigest()
    require(digest == EXPECTED_WATCHDOGD, 'unqualified watchdogd revision')
    metadata = macho(raw)
    position = 32
    imports = None
    for _ in range(struct.unpack_from('<I', raw, 16)[0]):
        command, length = struct.unpack_from('<II', raw, position)
        if command == 0x80000034:
            offset, size = struct.unpack_from('<II', raw, position + 8)
            version, starts, table, symbols, count, kind, compression = struct.unpack_from('<7I', raw, offset)
            require(version == 0 and kind == 1 and compression == 0 and size > symbols,
                    'unsupported chained import format')
            imports = []
            for index in range(count):
                entry = struct.unpack_from('<I', raw, offset + table + index * 4)[0]
                start = offset + symbols + (entry >> 9)
                imports.append(raw[start:raw.index(0, start)].decode())
            segments = struct.unpack_from('<I', raw, offset + starts)[0]
            for index in range(segments):
                entry = struct.unpack_from('<I', raw, offset + starts + 4 + index * 4)[0]
                if entry:
                    require(struct.unpack_from('<H', raw, offset + starts + entry + 6)[0] == 6,
                            'expected DYLD_CHAINED_PTR_64_OFFSET')
        position += length
    require(imports is not None, 'watchdogd chained imports absent')

    def word(address):
        offset = backed_offset(metadata['segments'], address, 4, len(raw))
        return struct.unpack_from('<I', raw, offset)[0]

    def literal_address(address):
        instruction = word(address)
        require(instruction & 0xff000000 == 0x58000000, f'expected LDR literal at {address:#x}')
        immediate = (instruction >> 5) & 0x7ffff
        if immediate & 0x40000:
            immediate -= 0x80000
        return address + immediate * 4

    require(word(0x10000b1d8) == 0xd4200020, 'missing-service crash instruction changed')
    require(word(0x10000749c) == 0x34000920, 'main CheckEnabled branch changed')
    require(word(0x1000075dc) & 0xfc000000 == 0x94000000, 'main exit call changed')

    emulator = Uc(UC_ARCH_ARM64, UC_MODE_ARM)
    for segment in metadata['segments']:
        if segment['name'] == '__PAGEZERO' or not segment['size']:
            continue
        emulator.mem_map(segment['va'], (segment['size'] + 4095) & ~4095)
        emulator.mem_write(segment['va'], raw[segment['fileoff']:segment['fileoff'] + segment['filesize']])
    stack = 0x200000000
    sentinel = stack + 0x100
    emulator.mem_map(stack, 0x20000)
    emulator.mem_write(literal_address(0x100005420), struct.pack('<Q', stack + 0x200))
    emulator.mem_write(literal_address(0x10000544c), struct.pack('<Q', stack + 0x208))
    emulator.mem_write(stack + 0x200, struct.pack('<I', 7))
    emulator.mem_write(stack + 0x208, struct.pack('<I', 8))

    events = []
    selector_calls = []
    boot_stage_writes = []
    matching_class = None
    pmu_query = None
    result = {}

    def cstring(address):
        value = bytearray()
        for index in range(256):
            byte = bytes(emulator.mem_read(address + index, 1))
            if byte == b'\0':
                break
            value.extend(byte)
        return value.decode(errors='replace')

    def read64(address):
        return struct.unpack('<Q', bytes(emulator.mem_read(address, 8)))[0]

    def cfstring(address):
        pointer = 0x100000000 + (read64(address + 16) & 0xffffffff)
        return bytes(emulator.mem_read(pointer, read64(address + 24))).decode()

    def imported_class(address):
        pointer = read64(address)
        require(pointer >> 63 == 1, 'constant object isa is not a chained bind')
        return imports[pointer & 0xffffff]

    def return_from_stub(value=0):
        emulator.reg_write(UC_ARM64_REG_X0, value)
        emulator.reg_write(UC_ARM64_REG_PC, emulator.reg_read(UC_ARM64_REG_LR))

    def hook(current, address, size, unused):
        nonlocal matching_class, pmu_query
        del size, unused
        if address == sentinel:
            result['returned'] = current.reg_read(UC_ARM64_REG_X0)
            current.emu_stop()
        elif address == 0x10000bb2c:
            matching_class = cstring(current.reg_read(UC_ARM64_REG_X0))
            require(matching_class in ('IOWatchdog', 'IOService'), 'unexpected service class request')
            return_from_stub(stack + 0x300)
        elif address == 0x10000bb20:
            matched = type(pmu_primary) is int and pmu_query is not None and pmu_primary == pmu_query['value']
            return_from_stub(99 if matching_class == 'IOWatchdog' else 100 if matched else 0)
        elif address == 0x10000b9d0:
            require(cfstring(current.reg_read(UC_ARM64_REG_X1)) == 'IOPropertyMatch',
                    'PMU discovery property dictionary changed')
            dictionary = current.reg_read(UC_ARM64_REG_X2)
            require(read64(dictionary + 16) == 1, 'PMU discovery must use one property')
            keys = 0x100000000 + (read64(dictionary + 24) & 0xffffffff)
            key = 0x100000000 + (read64(keys) & 0xffffffff)
            require(cfstring(key) == 'IOPMUPrimary', 'PMU discovery property changed')
            require(imported_class(dictionary) == '_OBJC_CLASS_$_NSConstantDictionary',
                    'unexpected PMU constant dictionary type')
            values = 0x100000000 + (read64(dictionary + 32) & 0xffffffff)
            value = 0x100000000 + (read64(values) & 0xffffffff)
            require(imported_class(value) == '_OBJC_CLASS_$_NSConstantIntegerNumber',
                    'PMU discovery value is not an integer NSNumber')
            encoding = cstring(0x100000000 + (read64(value + 8) & 0xffffffff))
            require(encoding == 'i' and read64(value + 16) == 1,
                    'PMU integer encoding/value changed')
            pmu_query = {'key': 'IOPMUPrimary', 'type': 'OSNumber', 'value': 1,
                         'objc_class': imported_class(value), 'encoding': encoding}
            return_from_stub()
        elif address == 0x10000bb38:
            require(current.reg_read(UC_ARM64_REG_X2) == 1, 'watchdogd connection type changed')
            current.mem_write(current.reg_read(UC_ARM64_REG_X3), struct.pack('<I', 123))
            return_from_stub(0)
        elif address == 0x10000bacc:
            return_from_stub(0)
        elif address in (0x10000a16c, 0x10000a5f4):
            events.append(cstring(current.reg_read(UC_ARM64_REG_X1)))
            return_from_stub(0)
        elif address == 0x10000ba48:
            selector = current.reg_read(UC_ARM64_REG_X1)
            selector_calls.append(selector)
            require(current.reg_read(UC_ARM64_REG_X0) == 123, 'unexpected watchdog connection')
            require(selector == 0 and current.reg_read(UC_ARM64_REG_X2) == 0 and
                    current.reg_read(UC_ARM64_REG_X3) == 0, 'unexpected CheckEnabled scalar ABI')
            output = current.reg_read(UC_ARM64_REG_X4)
            output_count = current.reg_read(UC_ARM64_REG_X5)
            require(struct.unpack('<I', bytes(current.mem_read(output_count, 4)))[0] == 1,
                    'watchdogd did not request one scalar output')
            current.mem_write(output, struct.pack('<Q', 0))
            return_from_stub(0)
        elif address == 0x10000c018:
            return_from_stub(0)
        elif address == 0x10000c5e0:
            require(current.reg_read(UC_ARM64_REG_X2) == 0xff, 'PMU boot-stage value changed')
            return_from_stub(stack + 0x500)
        elif address == 0x10000bb08:
            require(current.reg_read(UC_ARM64_REG_X0) == 100 and
                    current.reg_read(UC_ARM64_REG_X2) == stack + 0x500 and
                    cfstring(current.reg_read(UC_ARM64_REG_X1)) == 'IOPMUBootStage',
                    'PMU boot-stage property ABI changed')
            boot_stage_writes.append(0xff)
            return_from_stub(0)
        elif address in (0x10000bb68, 0x10000bb74):
            return_from_stub(0)
        elif address == 0x10000c108:
            require(current.reg_read(UC_ARM64_REG_X0) == 2, 'disabled path sleep changed')
            return_from_stub(0)
        elif address == 0x10000bce8:
            result['exit_status'] = current.reg_read(UC_ARM64_REG_X0)
            current.emu_stop()
        elif 0x10000b988 <= address < 0x10000c2a0:
            raise AssertionError(f'unmodelled external stub {address:#x}')
        elif 0x100004658 <= address < 0x10000b988 and word(address) == 0xd4200020:
            result['breakpoint'] = hex(address)
            current.emu_stop()

    emulator.hook_add(UC_HOOK_CODE, hook)

    def start(address):
        result.clear()
        emulator.reg_write(UC_ARM64_REG_SP, stack + 0x1f000)
        emulator.reg_write(UC_ARM64_REG_LR, sentinel)
        emulator.emu_start(address, sentinel, count=20000)
        if not result and emulator.reg_read(UC_ARM64_REG_PC) == sentinel:
            result['returned'] = emulator.reg_read(UC_ARM64_REG_X0)
        require(result, f'instruction bound reached from {address:#x}')

    start(0x10000a01c)
    require(result == {'returned': 0}, 'release-build PMU initializer did not return')
    for address in (0x100009b24, 0x100009bc4):
        emulator.mem_write(literal_address(address), struct.pack('<Q', 0xffffffffffffffff))
    start(0x100005408)
    require(result == {'returned': 0}, 'connected service path did not return success')
    require(struct.unpack('<I', bytes(emulator.mem_read(0x10001b8b4, 4)))[0] == 123,
            'IOServiceOpen connection was not retained')
    start(0x1000054f0)
    require(result == {'returned': 0}, 'selector 0 output zero did not disable monitoring')
    start(0x100007490)
    if type(pmu_primary) is not int or pmu_primary != 1:
        require(result == {'breakpoint': '0x10000b82c'},
                'missing PMU must expose the unchanged native assertion')
        return {'published_primary_type': type(pmu_primary).__name__, 'published_primary': pmu_primary,
                'pmu_query': pmu_query, 'breakpoint': result['breakpoint'],
                'selectors_observed': selector_calls, 'boot_stage_writes': boot_stage_writes}
    require(result == {'exit_status': 0}, 'watchdogd disabled path did not exit successfully')
    require(selector_calls == [0, 0], 'only CheckEnabled may be called in the qualified path')
    require('connected to watchdog KEXT' in events and 'userspace monitoring disabled' in events,
            'unchanged watchdogd did not enter its native disabled branch')
    require(boot_stage_writes == [0xff], 'native disabled path must update its PMU boot stage')
    return {
        'watchdogd_sha256': digest,
        'service_class': 'IOWatchdog',
        'connection_type': 1,
        'selectors_observed': selector_calls,
        'check_enabled_output': 0,
        'boot_stage_writes': boot_stage_writes,
        'pmu_discovery_and_boot_stage_helpers_executed': True,
        'pmu_query': pmu_query,
        'property_matching_model_type_sensitive': True,
        'events': events,
        'exit_status': 0,
        'missing_service_brk': '0x10000b1d8',
        'original_program_modified': False,
        'external_apis_stubbed': True,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--watchdogd', type=Path,
                        default=DEVICE / 'out/run60-analysis/watchdogd')
    parser.add_argument('--python-modules', type=Path,
                        default=DEVICE / 'out/linux-toolchain/python')
    parser.add_argument('--report', type=Path)
    parser.add_argument('--xnu-source', type=Path)
    arguments = parser.parse_args()
    source_checks()
    report = execute_watchdogd(arguments.watchdogd, arguments.python_modules)
    report['missing_pmu_control'] = execute_watchdogd(
        arguments.watchdogd, arguments.python_modules, pmu_primary=None)
    report['legacy_boolean_control'] = execute_watchdogd(
        arguments.watchdogd, arguments.python_modules, pmu_primary=True)
    report['wrong_integer_control'] = execute_watchdogd(
        arguments.watchdogd, arguments.python_modules, pmu_primary=0)
    if arguments.xnu_source:
        report['userspace_matching'] = matching_checks(arguments.xnu_source)
        report['property_type_matching'] = property_type_checks(arguments.xnu_source)
    if arguments.report:
        arguments.report.parent.mkdir(parents=True, exist_ok=True)
        arguments.report.write_text(json.dumps(report, indent=2) + '\n')
    print('PASS: source boundary and unchanged watchdogd service/open/selector-0/disabled/exit path')


if __name__ == '__main__':
    main()
