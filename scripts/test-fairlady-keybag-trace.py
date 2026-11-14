#!/usr/bin/env python3
"""Exercise actual source observers with explicit synthetic syscall dependencies."""
import argparse
from pathlib import Path
import subprocess
import tempfile


HARNESS = r'''
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define SYS_write 4
#define SYS_write_nocancel 397
#define CONFIG_MACF 1
#define DEVELOPMENT 0
#define DEBUG 0
#define __unused __attribute__((unused))
#define USER_ADDR_NULL 0
#define RB_PANIC 0x800
#define P_REBOOT 0x100
#define Z_WAITOK 1
#define Z_ZERO 2
#define kPanicStringMaxLen 1024
#define AUDIT_ARG(kind, value) ((void)(value))
typedef uintptr_t user_addr_t;
struct proc { char p_name[32]; unsigned p_acflag, p_flag; };
typedef struct proc *proc_t;
struct reboot_args { int opt; uintptr_t msg; };
static unsigned writes, copies, reboot_events, kernel_reboots, allocations;
static int copy_fault, root_error, mac_error, allocation_failure, last_gap;
static char captured[256], write_status[112], copied_message[1024];
static size_t captured_count;
int copyin(user_addr_t address, void *destination, size_t count)
{
    copies++;
    if (!address || copy_fault) return EFAULT;
    memcpy(destination, (const void *)address, count);
    return 0;
}
int copyinstr(user_addr_t address, void *destination, size_t count, size_t *copied)
{
    if (copy_fault) return EFAULT;
    size_t length = strlen((const char *)address) + 1;
    *copied = length < count ? length : count;
    memcpy(destination, (const void *)address, *copied);
    return length > count ? ENAMETOOLONG : 0;
}
void boot_progress_keybag_write(const char *bytes, size_t count, const char *status, int discontinuous)
{
    assert(count <= sizeof(captured));
    writes++;
    memcpy(captured, bytes, count);
    captured_count = count;
    last_gap = discontinuous;
    snprintf(write_status, sizeof(write_status), "%s", status);
}
int proc_getpid(proc_t process) { assert(!strcmp(process->p_name, "keybagd")); return 11; }
int kauth_cred_get(void) { return 1; }
int current_cached_proc_cred(proc_t process) { assert(process); return 1; }
int suser(int credential, unsigned *flags) { assert(credential == 1 && flags); return root_error; }
int mac_system_check_reboot(int credential, int options) { assert(credential == 1); (void)options; return mac_error; }
void *kalloc_data(size_t size, int flags)
{
    assert(size == 1024 && flags == (Z_WAITOK | Z_ZERO));
    allocations++;
    return allocation_failure ? NULL : calloc(1, size);
}
void kfree_data(void *memory, size_t size) { assert(size == 1024); free(memory); }
void boot_progress_reboot(const char *name, int pid, unsigned options, const char *message)
{
    assert(!strcmp(name, "keybagd") && pid == 11);
    assert(options == 0 || options == RB_PANIC);
    reboot_events++;
    assert(reboot_events == kernel_reboots + 1);
    snprintf(copied_message, sizeof(copied_message), "%s", message ? message : "<null>");
}
void OSBitOrAtomic(unsigned mask, unsigned *flags) { *flags |= mask; }
int reboot_kernel(int options, char *message)
{
    kernel_reboots++;
    assert(reboot_events == (XNU_INIT_CACHE_TRACE && XNU_BOOT_PROGRESS ? kernel_reboots : 0));
    if (options & RB_PANIC) assert(message);
    else assert(!message);
    return 77;
}
'''


CASES = r'''
int main(void)
{
    struct proc process = {"keybagd", 0, 0};
#if XNU_INIT_CACHE_TRACE && XNU_BOOT_PROGRESS
    char input[700];
    for (unsigned index = 0; index < sizeof(input); index++) input[index] = 'A' + index % 26;
    uint64_t arguments[8] = {3, (uintptr_t)input, sizeof(input)};
    uint64_t original[8]; memcpy(original, arguments, sizeof(original));
    native_keybag_write_trace(&process, 4, arguments, sizeof(input), 0);
    assert(writes == 1 && copies == 1 && captured_count == sizeof(captured) && last_gap);
    assert(!memcmp(captured, input + sizeof(input) - sizeof(captured), sizeof(captured)));
    assert(!memcmp(arguments, original, sizeof(original)) && strstr(write_status, "copy=0"));
    native_keybag_write_trace(&process, 397, arguments, 7, 0);
    assert(writes == 2 && captured_count == 7 && !memcmp(captured, input, 7) && !last_gap);
    native_keybag_write_trace(&process, 4, arguments, EIO, 1);
    assert(writes == 3 && !captured_count && copies == 2 && strstr(write_status, "C=1"));
    native_keybag_write_trace(&process, 4, arguments, 0, 0);
    assert(writes == 4 && !captured_count && copies == 2);
    copy_fault = 1;
    native_keybag_write_trace(&process, 4, arguments, 5, 0);
    assert(writes == 5 && !captured_count && copies == 3 && strstr(write_status, "copy=14"));
    copy_fault = 0;
    native_keybag_write_trace(&process, 4, arguments, 701, 0);
    assert(writes == 6 && !captured_count && copies == 3 && strstr(write_status, "copy=22"));
    arguments[1] = UINT64_MAX - 1;
    native_keybag_write_trace(&process, 4, arguments, 700, 0);
    assert(writes == 7 && !captured_count && copies == 3 && strstr(write_status, "copy=14"));
    native_keybag_write_trace(&process, 5, arguments, 700, 0);
    strcpy(process.p_name, "launchd");
    native_keybag_write_trace(&process, 4, arguments, 700, 0);
    assert(writes == 7 && copies == 3);
    strcpy(process.p_name, "keybagd");
#endif
    struct reboot_args request = {0, 0};
    assert(reboot(&process, &request, NULL) == 77 && kernel_reboots == 1 && (process.p_flag & P_REBOOT));
    assert(!allocations && !request.opt && !request.msg);
    root_error = EPERM;
    assert(reboot(&process, &request, NULL) == EPERM && kernel_reboots == 1);
    root_error = 0; mac_error = EPERM;
    assert(reboot(&process, &request, NULL) == EPERM && kernel_reboots == 1);
    mac_error = 0;
    request.opt = RB_PANIC; request.msg = (uintptr_t)"real copied userspace panic";
    allocation_failure = 1;
    assert(reboot(&process, &request, NULL) == ENOMEM && kernel_reboots == 1);
    allocation_failure = 0;
    assert(reboot(&process, &request, NULL) == 77 && kernel_reboots == 2);
#if XNU_INIT_CACHE_TRACE && XNU_BOOT_PROGRESS
    assert(!strcmp(copied_message, "real copied userspace panic"));
#else
    assert(!writes && !copies && !reboot_events && !copied_message[0]);
#endif
    copy_fault = 1;
    assert(reboot(&process, &request, NULL) == 77 && kernel_reboots == 3);
#if XNU_INIT_CACHE_TRACE && XNU_BOOT_PROGRESS
    assert(!strcmp(copied_message, "user space RB_PANIC message copyin failed"));
#endif
    assert(request.opt == RB_PANIC && request.msg == (uintptr_t)"real copied userspace panic");
    puts("PASS: bounded accepted-write capture; authorized reboot still calls original cleanup and preserves arguments");
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--xnu', required=True, type=Path)
    args = parser.parse_args()
    syscalls = (args.xnu / 'bsd/dev/arm/systemcalls.c').read_text()
    start = syscalls.index('static void\nnative_keybag_write_trace(')
    end = syscalls.index('\nuint64_t native_init_cache_syscalls;', start)
    observer = syscalls[start:end]
    hook = syscalls.index('native_keybag_write_trace(proc, code,')
    assert syscalls.rindex('arm_prepare_syscall_return(callp, state, uthread, error);', 0, hook) < hook
    source = (args.xnu / 'bsd/kern/kern_xxx.c').read_text()
    start = source.index('int\nreboot(')
    end = source.index('\nint\nsys_panic_with_data(', start)
    reboot = source[start:end]
    assert reboot.index('mac_system_check_reboot(') < reboot.index('boot_progress_reboot(') < reboot.index('reboot_kernel(')
    with tempfile.TemporaryDirectory(prefix='fairlady-keybag-trace-') as directory:
        path = Path(directory)
        fixture = path / 'observer.c'
        fixture.write_text(HARNESS + '\n#if XNU_INIT_CACHE_TRACE && XNU_BOOT_PROGRESS\n' + observer + '\n#endif\n' + reboot + CASES)
        for trace, progress in ((0, 0), (0, 1), (1, 0), (1, 1)):
            executable = path / f'observer-{trace}-{progress}'
            subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                            f'-DXNU_INIT_CACHE_TRACE={trace}', f'-DXNU_BOOT_PROGRESS={progress}',
                            str(fixture), '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True)


if __name__ == '__main__':
    main()
