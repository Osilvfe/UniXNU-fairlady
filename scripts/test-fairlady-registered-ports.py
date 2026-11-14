#!/usr/bin/env python3
"""Exercise the applied iOS 16 registered-port adapters and actual MIG checkers."""
import argparse
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile


DEVICE = Path(__file__).resolve().parents[1]


def function(source, name):
    match = re.search(r'\b(?:kern_return_t|novalue)\s+' + re.escape(name) + r'\s*\([^;{}]*\)\s*\{', source)
    if not match:
        raise ValueError('missing function: ' + name)
    opening = source.index('{', match.start())
    depth, position = 1, opening + 1
    while depth:
        depth += (source[position] == '{') - (source[position] == '}')
        position += 1
    return source[match.start():position]


def structure(source, name):
    ending = source.index('} ' + name + ' ')
    start = source.rindex('typedef struct {', 0, ending)
    return source[start:source.index(';', ending) + 1]


def run_c(directory, name, source):
    path = directory / (name + '.c')
    executable = directory / name
    path.write_text(source)
    subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-g', str(path), '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)


OWNERSHIP = r'''
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#define TASK_PORT_REGISTER_MAX 3
#define TASK_NULL NULL
#define IP_NULL NULL
#define IP_DEAD ((ipc_port_t)(uintptr_t)UINTPTR_MAX)
#define IP_VALID(port) ((port) != IP_NULL && (port) != IP_DEAD)
#define KERN_SUCCESS 0
#define KERN_INVALID_ARGUMENT 4
#define KERN_INVALID_RIGHT 17
#define Z_WAITOK 1
#define Z_ZERO 2
#define Z_NOFAIL 4
typedef int kern_return_t;
typedef unsigned mach_msg_type_number_t;
struct ipc_port { unsigned refs; bool ip_immovable_send; };
typedef struct ipc_port *ipc_port_t;
typedef ipc_port_t mach_port_t;
typedef struct { mach_port_t port; } mach_port_ool_t;
typedef mach_port_ool_t *mach_port_array_t;
struct task { bool ipc_active; ipc_port_t itk_registered[3]; };
typedef struct task *task_t;
static unsigned allocations, frees, locks;
static size_t allocation_count;
static void itk_lock(task_t task) { assert(task && !locks); locks++; }
static void itk_unlock(task_t task) { assert(task && locks == 1); locks--; }
static void ipc_port_release_send(ipc_port_t port)
{
    assert(!locks);
    if (IP_VALID(port)) { assert(port->refs); port->refs--; }
}
static ipc_port_t ipc_port_copy_send_any(ipc_port_t port)
{
    assert(locks == 1);
    if (IP_VALID(port)) { assert(port->refs); port->refs++; }
    return port;
}
static mach_port_array_t mach_port_array_alloc(size_t count, unsigned flags)
{
    assert(!locks && count && (flags & Z_WAITOK));
    mach_port_array_t memory = calloc(count, sizeof(*memory));
    assert(memory);
    allocation_count = count;
    allocations++;
    return memory;
}
static void mach_port_array_free(mach_port_array_t memory, size_t count)
{
    assert(!locks && memory && count == allocation_count);
    frees++;
    free(memory);
}
'''


OWNERSHIP_CASES = r'''
int main(void)
{
    struct ipc_port old = {1, false}, first = {1, false}, second = {1, false};
    struct task active = {true, {&old, IP_NULL, IP_DEAD}}, dead = {false, {0}};
    mach_port_array_t memory = mach_port_array_alloc(1, Z_WAITOK);
    memory[0].port = &first;
    assert(mach_ports_register(TASK_NULL, memory, 1) == KERN_INVALID_ARGUMENT);
    assert(mach_ports_register(&dead, memory, 1) == KERN_INVALID_ARGUMENT);
    assert(mach_ports_register(&active, memory, 4) == KERN_INVALID_ARGUMENT);
    assert(mach_ports_register(&active, NULL, 1) == KERN_INVALID_ARGUMENT);
    assert(!frees && first.refs == 1 && old.refs == 1);
    first.ip_immovable_send = true;
    assert(mach_ports_register(&active, memory, 1) == KERN_INVALID_RIGHT);
    assert(!frees && active.itk_registered[0] == &old && first.refs == 1);
    first.ip_immovable_send = false;
    assert(mach_ports_register(&active, memory, 1) == KERN_SUCCESS);
    assert(frees == 1 && !old.refs && first.refs == 1);
    assert(active.itk_registered[0] == &first);
    assert(!active.itk_registered[1] && !active.itk_registered[2]);
    mach_port_array_t output = (void *)(uintptr_t)123;
    mach_msg_type_number_t count = 99;
    assert(mach_ports_lookup(TASK_NULL, &output, &count) == KERN_INVALID_ARGUMENT);
    assert(allocations == 1 && count == 99 && output == (void *)(uintptr_t)123);
    assert(mach_ports_lookup(&dead, &output, &count) == KERN_INVALID_ARGUMENT);
    assert(allocations == 2 && frees == 2 && first.refs == 1);
    assert(count == 99 && output == (void *)(uintptr_t)123);
    assert(mach_ports_lookup(&active, &output, &count) == KERN_SUCCESS);
    assert(count == 3 && output[0].port == &first && !output[1].port && !output[2].port);
    assert(first.refs == 2);
    for (unsigned port_index = 0; port_index < count; port_index++) {
        ipc_port_release_send(output[port_index].port);
    }
    mach_port_array_free(output, count);
    assert(first.refs == 1);
    memory = mach_port_array_alloc(3, Z_WAITOK);
    memory[0].port = &second;
    memory[1].port = IP_DEAD;
    assert(mach_ports_register(&active, memory, 3) == KERN_SUCCESS);
    assert(!first.refs && second.refs == 1 && active.itk_registered[1] == IP_DEAD);
    assert(mach_ports_lookup(&active, &output, &count) == KERN_SUCCESS);
    assert(count == 3 && output[1].port == IP_DEAD);
    for (unsigned port_index = 0; port_index < count; port_index++) {
        ipc_port_release_send(output[port_index].port);
    }
    mach_port_array_free(output, count);
    assert(mach_ports_register(&active, NULL, 0) == KERN_SUCCESS);
    assert(!second.refs && !active.itk_registered[0] && !active.itk_registered[1]);
    assert(allocations == frees && !locks);
    puts("PASS: real helpers/adapters, padding, immovable refusal, dead tasks, rights and array ownership");
}
'''


WIRE = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define __MigTypeCheck 1
#define MACH_MSGH_BITS_COMPLEX 0x80000000u
#define MACH_MSG_PORT_DESCRIPTOR 0
#define MACH_MSG_OOL_PORTS_DESCRIPTOR 2
#define MACH_MSG_SUCCESS 0
#define MIG_BAD_ARGUMENTS (-304)
#define MIG_TYPE_ERROR (-300)
typedef int kern_return_t;
typedef uint32_t mach_msg_size_t;
typedef uint32_t mach_msg_type_number_t;
typedef struct {
    uint32_t msgh_bits, msgh_size;
    uintptr_t msgh_remote_port, msgh_local_port;
    uint32_t msgh_voucher_port, msgh_id;
} mach_msg_header_t;
typedef struct { uint32_t msgh_descriptor_count; } mach_msg_body_t;
typedef struct {
    uintptr_t name;
    unsigned pad2:16, disposition:8, type:8;
    uint32_t pad_end;
} mach_msg_port_descriptor_t;
typedef struct {
    uintptr_t address;
    unsigned deallocate:8, copy:8, disposition:8, type:8;
    uint32_t count;
} mach_msg_ool_ports_descriptor_t;
typedef struct { uint8_t bytes[8]; } NDR_record_t;
typedef struct { uint32_t type, size; } mach_msg_max_trailer_t;
'''


WIRE_CASES = r'''
int main(void)
{
    __RequestKData__mach_ports_register_t legacy = {0};
    __RequestUData__mach_ports_register_t data = {0};
    legacy.Head.msgh_bits = MACH_MSGH_BITS_COMPLEX;
    legacy.Head.msgh_size = sizeof(__Request__mach_ports_register_t);
    legacy.msgh_body.msgh_descriptor_count = 1;
    legacy.init_port_set.type = MACH_MSG_OOL_PORTS_DESCRIPTOR;
    legacy.init_port_set.disposition = 17;
    legacy.init_port_set.count = data.init_port_setCnt = 1;
    assert(__MIG_check__Request__mach_ports_register_t(&legacy, &data, NULL) == MACH_MSG_SUCCESS);
    __RequestKData___kernelrpc_mach_ports_register3_t modern = {0};
    modern.Head = legacy.Head;
    modern.msgh_body = legacy.msgh_body;
    assert(__MIG_check__Request___kernelrpc_mach_ports_register3_t(&modern, NULL, NULL) == MIG_BAD_ARGUMENTS);
    legacy.init_port_set.count = 2;
    assert(__MIG_check__Request__mach_ports_register_t(&legacy, &data, NULL) == MIG_TYPE_ERROR);
    legacy.init_port_set.count = 1;
    legacy.init_port_set.disposition = 16;
    assert(__MIG_check__Request__mach_ports_register_t(&legacy, &data, NULL) == MIG_TYPE_ERROR);
    legacy.init_port_set.disposition = 17;
    legacy.init_port_set.type = MACH_MSG_PORT_DESCRIPTOR;
    assert(__MIG_check__Request__mach_ports_register_t(&legacy, &data, NULL) == MIG_TYPE_ERROR);
    legacy.init_port_set.type = MACH_MSG_OOL_PORTS_DESCRIPTOR;
    legacy.Head.msgh_size--;
    assert(__MIG_check__Request__mach_ports_register_t(&legacy, &data, NULL) == MIG_BAD_ARGUMENTS);
    legacy.Head.msgh_size++;
    legacy.Head.msgh_bits = 0;
    assert(__MIG_check__Request__mach_ports_register_t(&legacy, &data, NULL) == MIG_BAD_ARGUMENTS);
    modern.Head.msgh_bits = MACH_MSGH_BITS_COMPLEX;
    modern.Head.msgh_size = sizeof(__Request___kernelrpc_mach_ports_register3_t);
    modern.msgh_body.msgh_descriptor_count = 3;
    modern.port1.disposition = modern.port2.disposition = modern.port3.disposition = 17;
    assert(__MIG_check__Request___kernelrpc_mach_ports_register3_t(&modern, NULL, NULL) == MACH_MSG_SUCCESS);
    puts("PASS: generated MIG checks reject the old shape in modern mode, accept legacy mode and reject malformed messages");
}
'''


def generate_mig(directory, tree, mode):
    toolchain = Path(os.environ.get('UNIXNU_TOOLCHAIN', DEVICE / 'out/linux-toolchain'))
    compiler = toolchain / 'llvm/bin/clang'
    includes = tree / 'build/xnu/ios-obj/EXPORT_HDRS/osfmk'
    source = tree / '.cache/xnu-work/osfmk'
    environment = dict(os.environ, CROSS_CLANG=str(compiler), DARWIN_TRIPLE='arm64-apple-ios17.0',
                       MIGCC=str(toolchain / 'CommandLineTools/usr/bin/cc'),
                       MIGCOM=str(toolchain / 'CommandLineTools/usr/libexec/migcom'))
    directory.mkdir()
    flags = [] if mode is None else [f'-DXNU_IOS16_REGISTERED_PORTS={mode}']
    subprocess.run([str(toolchain / 'CommandLineTools/usr/bin/mig'), '-mach_msg2', '-arch', 'arm64',
                    '-DKERNEL=1', '-DKERNEL_SERVER=1', '-DMACH_KERNEL_PRIVATE', '-DPRIVATE',
                    '-DXNU_TARGET_OS_IOS', *flags,
                    '-I' + str(source), '-I' + str(includes), '-user', '/dev/null', '-header', '/dev/null',
                    '-server', 'task_server.c', '-sheader', 'task_server.h', str(source / 'mach/task.defs')],
                   cwd=directory, env=environment, check=True, capture_output=True)
    return (directory / 'task_server.c').read_text(), (directory / 'task_server.h').read_text()


def mode_cache(directory):
    patch = (DEVICE / 'patches/run54/controller-registered-ports.patch').read_text()
    lines = patch.split('+python3 - "$IOS16_REGISTERED_PORTS" <<\'PY\'\n', 1)[1].split('\n+PY', 1)[0]
    code = '\n'.join(line[1:] for line in lines.splitlines())
    outputs = ('osfmk/DEVELOPMENT/ipc_tt.o', 'osfmk/DEVELOPMENT/task_server.o',
               'osfmk/DEVELOPMENT/mach/task_server.c', 'osfmk/DEVELOPMENT/mach/task_server.h',
               'osfmk/mach/task.h', 'mach.development.bcm2837.unstripped.noctf',
               '../EXPORT_HDRS/osfmk/mach/task.h')
    root = directory / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837'
    for mode in ('1', '1', '0'):
        for relative in outputs:
            path = root / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('stale')
        stamp = root / '.ios16-registered-ports-mode'
        unchanged = stamp.exists() and stamp.read_text() == mode
        subprocess.run([sys.executable, '-c', code, mode], cwd=directory, check=True)
        assert stamp.read_text() == mode
        assert all((root / relative).exists() == unchanged for relative in outputs)
    print('PASS: profile changes invalidate both generated MIG interfaces, helpers and linked kernel')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tree', required=True, type=Path)
    args = parser.parse_args()
    tree = args.tree.resolve()
    source = (tree / '.cache/xnu-work/osfmk/kern/ipc_tt.c').read_text()
    adapters = '\n'.join(function(source, name) for name in (
        '_kernelrpc_mach_ports_register3', '_kernelrpc_mach_ports_lookup3',
        'mach_ports_register', 'mach_ports_lookup'))
    assert '#if XNU_IOS16_REGISTERED_PORTS\nkern_return_t\nmach_ports_register' in source
    with tempfile.TemporaryDirectory(prefix='fairlady-registered-ports-') as temporary:
        directory = Path(temporary)
        mode_cache(directory)
        run_c(directory, 'ownership', OWNERSHIP + adapters + OWNERSHIP_CASES)
        wire = WIRE + '\n#pragma pack(push, 4)\n'
        checkers = []
        for mode in (0, 1):
            generated, header = generate_mig(directory / str(mode), tree, mode)
            if not mode:
                assert (generated, header) == generate_mig(directory / 'default', tree, None)
            name = 'mach_ports_register' if mode else '_kernelrpc_mach_ports_register3'
            for kind in ('Request', 'RequestKData', 'RequestUData'):
                wire += structure(header, f'__{kind}__{name}_t') + '\n'
            checkers.append(function(generated, f'__MIG_check__Request__{name}_t'))
            lookup = function(generated, '_Xmach_ports_lookup' if mode else '_X_kernelrpc_mach_ports_lookup3')
            assert '__BeforeRcvRpc(3403, "' + name + '")' in generated
            assert '__BeforeRcvRpc(3404, "' in lookup
            if mode:
                assert 'MACH_MSG_OOL_PORTS_DESCRIPTOR' in lookup
                assert 'init_port_set.count = OutUP->init_port_setCnt' in lookup
                assert 'OutKP->msgh_body.msgh_descriptor_count = 1' in lookup
                registration = function(generated, '_Xmach_ports_register')
                actual = tree / 'build/xnu/ios-obj/DEVELOPMENT_ARM64_BCM2837/osfmk/DEVELOPMENT/mach/task_server.c'
                checker = '__MIG_check__Request__mach_ports_register_t'
                assert function(actual.read_text(), checker) == function(generated, checker)
                assert 'convert_port_to_task_mig' in registration
                assert 'task_deallocate_mig' in registration
                assert 'mach_ports_register(target_task' in registration
                reply = structure(header, '__Reply__mach_ports_lookup_t')
                assert 'mach_msg_ool_ports_descriptor_t init_port_set' in reply
            else:
                assert 'OutKP->msgh_body.msgh_descriptor_count = 3' in lookup
        wire += '\n#pragma pack(pop)\n' + '\n'.join(checkers) + WIRE_CASES
        run_c(directory, 'wire', wire)


if __name__ == '__main__':
    main()
