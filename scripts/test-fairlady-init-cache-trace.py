#!/usr/bin/env python3
"""Run the source cache observer with real C formatting and bounded user copies."""
import argparse
from pathlib import Path
import subprocess
import tempfile


DEVICE = Path(__file__).resolve().parents[1]


def observer_source(xnu):
    if xnu:
        source = (xnu / 'bsd/dev/arm/systemcalls.c').read_text()
        hook = source.index('native_init_cache_trace(code, uthread->uu_arg,')
        assert source.rindex('arm_prepare_syscall_return(callp, state, uthread, error);', 0, hook) < hook
        assert 'saved_state64(state)->x[0]' in source[hook:hook + 200]
        assert 'saved_state64(state)->cpsr & PSR64_CF' in source[hook:hook + 200]
    else:
        patch = (DEVICE / 'patches/run49/zzzd-init-cache-trace.patch').read_text()
        source = '\n'.join(line[1:] for line in patch.splitlines()
                           if line.startswith('+') and not line.startswith('+++'))
        with tempfile.TemporaryDirectory(prefix='fairlady-trace-patch-') as directory:
            target = Path(directory) / 'bsd/dev/arm/systemcalls.c'
            target.parent.mkdir(parents=True)
            target.write_text(source + '\n')
            subprocess.run(['patch', '--silent', '--fuzz=0', '-p1', '-d', directory, '-i',
                            str(DEVICE / 'patches/run50/zzze-cache-discovery-state.patch')], check=True)
            source = target.read_text()
    start = source.index('uint64_t native_init_cache_syscalls;')
    end = source.index('#endif', start)
    return source[start:end]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--xnu', type=Path)
    args = parser.parse_args()
    preamble = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uintptr_t user_addr_t;
static unsigned messages;
static char last_message[112];
static char *strnstr(const char *source, const char *needle, size_t limit)
{
    const char *match = strstr(source, needle);
    return match && (size_t)(match - source) + strlen(needle) <= limit ? (char *)match : NULL;
}
static size_t strlcpy(char *destination, const char *source, size_t capacity)
{
    snprintf(destination, capacity, "%s", source);
    return strlen(source);
}
static int copyinstr(user_addr_t address, char *destination, size_t capacity, size_t *copied)
{
    if (!address) return EFAULT;
    const char *source = (const char *)address;
    size_t length = strlen(source) + 1;
    if (length > capacity) return ENAMETOOLONG;
    memcpy(destination, source, length);
    *copied = length;
    return 0;
}
void boot_progress_cache_call(const char *message)
{
    assert(strlen(message) < sizeof(last_message));
    strcpy(last_message, message);
    messages++;
}
'''
    fixture = r'''
int main(void)
{
    uint64_t arguments[8] = {0};
    const char *directory = "/private/preboot/System/Library/Caches/com.apple.dyld";
    arguments[0] = (uintptr_t)directory;
    native_init_cache_trace(5, arguments, 0, 0);
    assert(native_init_cache_fds[0] && strstr(last_message, directory));
    assert(strstr(native_init_cache_discovery, directory));
    arguments[0] = 0;
    native_init_cache_trace(339, arguments, 0, 0);
    assert(!strcmp(last_message, "sc=339 fd=0 C=0 ret=0"));
    arguments[1] = (uintptr_t)"dyld_shared_cache_arm64";
    native_init_cache_trace(464, arguments, 1, 0);
    assert(native_init_cache_fds[1] && strstr(last_message, "dyld_shared_cache_arm64"));
    arguments[0] = 1;
    arguments[1] = 97;
    native_init_cache_trace(92, arguments, 0x55, 1);
    assert(!strcmp(last_message, "sc=92 fd=1 cmd=97 C=1 ret=55"));
    assert(!strcmp(native_init_cache_failure, last_message));
    native_init_cache_trace(406, arguments, 0, 0);
    assert(!strcmp(last_message, "sc=406 fd=1 cmd=97 C=0 ret=0"));
    arguments[0] = 0;
    arguments[4] = 1;
    native_init_cache_trace(197, arguments, 0x100123000ULL, 0);
    assert(!strcmp(last_message, "sc=197 fd=1 C=0 ret=100123000"));
    unsigned before = messages;
    arguments[4] = UINT64_MAX;
    native_init_cache_trace(197, arguments, 0x100124000ULL, 0);
    assert(messages == before);
    arguments[0] = 1;
    native_init_cache_trace(399, arguments, 0, 0);
    assert(!native_init_cache_fds[1]);
    before = messages;
    native_init_cache_trace(153, arguments, 0x4000, 0);
    assert(messages == before);
    arguments[0] = (uintptr_t)"dyld_shared_cache_arm64";
    native_init_cache_trace(5, arguments, 128, 0);
    arguments[0] = 128;
    before = messages;
    native_init_cache_trace(339, arguments, 0, 0);
    assert(messages == before);
    arguments[0] = 0;
    native_init_cache_trace(5, arguments, EFAULT, 1);
    assert(strstr(last_message, "path-copy="));
    arguments[0] = (uintptr_t)"/usr/lib/libSystem.B.dylib";
    native_init_cache_trace(5, arguments, 2, 1);
    assert(strstr(last_message, "C=1 ret=2 /usr/lib/libSystem.B.dylib"));
    arguments[0] = 53;
    native_init_cache_trace(536, arguments, 1, 1);
    assert(!strcmp(last_message, "sc=536 C=1 ret=1 arg0=35"));
    uint64_t snapshot[8];
    memcpy(snapshot, arguments, sizeof(snapshot));
    native_init_cache_trace(294, arguments, 12, 1);
    assert(!strcmp(last_message, "sc=294 C=1 ret=c arg0=35"));
    assert(!memcmp(arguments, snapshot, sizeof(snapshot)));
    assert(strstr(native_init_cache_discovery, directory));
    assert(!strcmp(native_init_cache_failure, "sc=92 fd=1 cmd=97 C=1 ret=55"));
    assert(native_init_cache_syscalls == 15);
    puts("PASS: fd zero, openat, errno/carry, full mmap address, close, bounds and unchanged arguments");
    return 0;
}
'''
    with tempfile.TemporaryDirectory(prefix='fairlady-cache-trace-') as directory:
        source = Path(directory) / 'trace.c'
        executable = Path(directory) / 'trace'
        source.write_text(preamble + observer_source(args.xnu) + fixture)
        subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-format-truncation',
                        '-fsanitize=address,undefined', str(source), '-o', str(executable)], check=True)
        subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    main()
