#!/usr/bin/env python3
"""Exercise the applied vnode failure hook without changing reference semantics."""
import argparse
from pathlib import Path
import subprocess
import tempfile


HARNESS = r'''
#include <assert.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
struct vnode { int32_t v_usecount; unsigned v_iocount, v_lflag, v_flag, v_tag, v_type; void *v_mount; };
typedef struct vnode *vnode_t;
static jmp_buf panic_environment;
static char panic_text[2048];
static unsigned trace_calls;
_Noreturn static void panic(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(panic_text, sizeof(panic_text), format, arguments);
    va_end(arguments);
    assert(length > 0 && (size_t)length < sizeof(panic_text));
    longjmp(panic_environment, 1);
}
#if XNU_VNODE_REF_TRACE && XNU_BOOT_PROGRESS
typedef unsigned backtrace_info_t;
#define BTI_NONE 0
struct process { char p_name[17]; int pid; };
struct uthread { uint16_t syscall_code; };
typedef struct process *proc_t;
typedef struct uthread *uthread_t;
static struct process process = {"keybagd", 17};
static struct uthread user_thread = {59};
static int kernel_thread;
static unsigned frame_count = 8;
static struct vnode root;
static vnode_t rootvnode = &root;
static proc_t current_proc(void) { return kernel_thread ? NULL : &process; }
static uthread_t current_uthread(void) { return kernel_thread ? NULL : &user_thread; }
static int proc_getpid(proc_t value) { return value->pid; }
static unsigned backtrace(uintptr_t *frames, unsigned capacity, void *control, backtrace_info_t *info)
{
    assert(capacity == 8 && !control && *info == BTI_NONE);
    trace_calls++;
    *info = 2;
    for (unsigned index = 0; index < frame_count; index++) frames[index] = 0x10001000 + index * 0x40;
    return frame_count;
}
#endif
#define os_atomic_dec_orig(pointer, order) ((*(pointer))--)
'''


CASES = r'''
static struct vnode victim = {1, 2, 0x8000, 0x84801, 0, 8, (void *)(uintptr_t)0xdead0000};
int main(void)
{
    if (!setjmp(panic_environment)) release_for_test(&victim);
    else assert(!"valid reference must not panic");
    assert(!victim.v_usecount && !trace_calls && !panic_text[0]);
    if (!setjmp(panic_environment)) { release_for_test(&victim); assert(!"underflow must panic"); }
    assert(victim.v_usecount == -1 && victim.v_iocount == 2 && victim.v_lflag == 0x8000);
    assert(strstr(panic_text, "usecount -ve : -1.") && strstr(panic_text, "v_type = 8"));
#if XNU_VNODE_REF_TRACE && XNU_BOOT_PROGRESS
    assert(trace_calls == 1 && strstr(panic_text, "VNODE CONTEXT keybagd[17] sc=59 io=2 lflag=8000"));
    assert(strstr(panic_text, "release=") && strstr(panic_text, "root=") && strstr(panic_text, "mount=0xdead0000"));
    assert(strstr(panic_text, "BT count=8 flags=2") && strstr(panic_text, "0x100011c0"));
    kernel_thread = 1;
    frame_count = 0;
    victim.v_usecount = 0;
    if (!setjmp(panic_environment)) { release_for_test(&victim); assert(!"kernel-thread underflow must panic"); }
    assert(trace_calls == 2 && strstr(panic_text, "VNODE CONTEXT <kernel>[0] sc=-1"));
    assert(strstr(panic_text, "BT count=0 flags=2"));
    assert(!strstr(panic_text, "0x10001000"));
#else
    assert(!trace_calls && !strstr(panic_text, "VNODE CONTEXT") && !strstr(panic_text, "BT count="));
#endif
    puts("PASS: valid refs untouched; underflow still panics; gated process/syscall and bounded stack formatting");
}
'''


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--xnu', required=True, type=Path)
    args = parser.parse_args()
    source = (args.xnu / 'bsd/vfs/vfs_subr.c').read_text()
    marker = '#if XNU_VNODE_REF_TRACE && XNU_BOOT_PROGRESS\n__attribute__'
    start = source.index(marker)
    end = source.index('\n#endif', start) + len('\n#endif')
    observer = source[start:end]
    start = source.index('\told_usecount = os_atomic_dec_orig(&vp->v_usecount, relaxed);', end)
    end = source.index('\n\tif (fmode & FWRITE)', start)
    release = 'static void release_for_test(vnode_t vp)\n{\nint32_t old_usecount;\n' + source[start:end] + '\n}\n'
    assert 'backtrace(frames, 8, NULL, &info)' in observer
    assert 'uintptr_t frames[8] = {0}' in observer
    assert source[start:end].count('panic("vnode_rele_ext:') == 1
    with tempfile.TemporaryDirectory(prefix='fairlady-vnode-ref-') as directory:
        path = Path(directory)
        fixture = path / 'vnode.c'
        fixture.write_text(HARNESS + observer + '\n' + release + CASES)
        for trace, progress in ((0, 0), (1, 0), (0, 1), (1, 1)):
            executable = path / f'vnode-{trace}-{progress}'
            subprocess.run(['cc', '-std=c11', '-Wall', '-Wextra', '-Werror', '-fsanitize=address,undefined',
                            f'-DXNU_VNODE_REF_TRACE={trace}', f'-DXNU_BOOT_PROGRESS={progress}',
                            str(fixture), '-o', str(executable)], check=True)
            subprocess.run([str(executable)], check=True)
            symbols = subprocess.check_output(['nm', '-a', str(executable)], text=True)
            assert ('native_vnode_rele_failure' in symbols) == bool(trace and progress)


if __name__ == '__main__':
    main()
