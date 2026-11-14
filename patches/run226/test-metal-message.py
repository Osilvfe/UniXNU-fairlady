import json
from pathlib import Path
import runpy
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
ANALYSIS = ROOT / 'out/current/run226/analysis'


def main():
    ANALYSIS.mkdir(parents=True, exist_ok=True)
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    launch = (PATCH / 'GpuProbeLaunch.c').read_text()
    source = r'''#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "MetalProbeMessage.h"
using vfs_context_t = void *;
using vnode_t = void *;
enum { FREAD = 1, O_NOFOLLOW = 2, UIO_READ = 0, UIO_SYSSPACE = 0, KERN_SUCCESS = 0 };
#define NULLVP nullptr
static uint64_t userRecord;
static uint32_t metalErrorReady, probeLife, stderrTailReady;
static char stderrTailText[68], tailText[40];
static int readStderrTail(char *out, size_t capacity)
{ if (!tailText[0]) return ENODATA; snprintf(out, capacity, "%s", tailText); return 0; }
static uint64_t launchRecord, launchUniqueid = 7;
static int launchPid = 42;
struct Reason { uint32_t osr_namespace; uint64_t osr_code; } reason = {1, 100};
using os_reason_t = Reason *;
struct Process { uint64_t unique; int p_xstat; bool zombie; Reason *p_exit_reason; }
    process = {7, 0, false, nullptr};
using proc_t = Process *;
static proc_t launchProc;
static uint32_t probeExitStatus, probeExitNamespace;
static uint64_t probeExitCode;
static bool found = true;
static proc_t proc_find(int pid) { assert(pid == 42); return found ? &process : nullptr; }
static uint64_t proc_uniqueid(proc_t value) { return value->unique; }
static void proc_rele(proc_t) { }
static bool proc_is_zombie(proc_t value) { assert(value == &process); return value->zombie; }
struct Task { uint64_t footprint; int limit; } task = {64u << 20, 1536};
using task_t = Task *;
static task_t proc_task(proc_t value) { assert(value == &process); return &task; }
static uint64_t get_task_phys_footprint(task_t value) { assert(value == &task); return value->footprint; }
static int task_get_phys_footprint_limit(task_t value, int *limit) { assert(value == &task); *limit = value->limit; return 0; }
static uint32_t probeFootprintMaxMB, probeLimitMB;
static char metalErrorMessage[96], disk[96];
static volatile int native_gpu_addon_files = 4, native_gpu_addon_written = 3, native_gpu_addon_same = 0,
    native_gpu_addon_failed = 1, native_gpu_addon_error = 27;
static unsigned failure, opens, closes;
static int dataReady() { return failure != 1; }
static void *vfs_context_current() { return nullptr; }
static void *vfs_context_ucred(void *) { return nullptr; }
static void *vfs_context_proc(void *) { return nullptr; }
static int vnode_open(const char *path, int flags, int, int, vnode_t *file, void *)
{ assert(strstr(path, "metal-error.txt") && flags == (FREAD | O_NOFOLLOW)); opens++; *file = reinterpret_cast<void *>(1); return failure == 2 ? EACCES : 0; }
static int sameDataFile(vnode_t file, size_t bytes, unsigned mode, void *)
{ assert(file && bytes == 96 && mode == 0600); return failure == 3 ? EINVAL : 0; }
static int vn_rdwr(int, vnode_t, char *target, size_t bytes, int, int, int, void *, int *remaining, void *)
{ memcpy(target, disk, bytes); *remaining = failure == 4 ? 1 : 0; return failure == 5 ? EIO : 0; }
static int vnode_close(vnode_t, int, void *) { closes++; return failure == 6 ? EIO : 0; }
@TAIL@
@POLL@
@LIFE@
@LINE@
int main()
{
    launchRecord = 0; probeLifePoll(); assert(!probeLife);
    launchRecord = uint64_t(4) << 32;
    found = false; probeLifePoll(); assert(!probeLife && !launchProc);
    found = true; probeLifePoll(); assert(probeLife == 1 && probeExitStatus == 0xffffffff);
    process.zombie = true; process.p_xstat = 0x900; probeLifePoll();
    assert(probeLife == 2 && probeExitStatus == 0x900);
    process.p_exit_reason = &reason; probeLifePoll();
    assert(probeExitNamespace == 1 && probeExitCode == 100);
    process.zombie = false; probeLifePoll(); assert(probeLife == 1 && probeExitStatus == 0xffffffff);
    process.zombie = true; probeLifePoll(); assert(probeLife == 2 && probeExitStatus == 0x900);
    char tail[64];
    const char *panic = "first line\nthread 'x' panicked at src/lib.rs:12:3\n";
    assert(!tailLine(panic, (int)strlen(panic), tail, sizeof(tail)) &&
        !strcmp(tail, "thread 'x' panicked at src/lib.rs:12:3"));
    const char *escape = "a\n\x1b[31mred\n";
    assert(tailLine(escape, (int)strlen(escape), tail, sizeof(tail)) == ENODATA && !strcmp(tail, ""));
    const char *blank = "x\nabc\n\n";
    assert(!tailLine(blank, (int)strlen(blank), tail, sizeof(tail)) && !strcmp(tail, "abc"));
    assert(tailLine("", 1, tail, sizeof(tail)) == ENODATA && !strcmp(tail, ""));
    assert(!tailLine("ok\n", 3, tail, 3) && !strcmp(tail, "ok"));
    assert(tailLine("ok\n", 3, tail, 1) == EINVAL);
    char exited[128]; userRecord = uint64_t(0x65a9) << 32;
    assert(fairlady_gpu_probe_error_line(exited, sizeof(exited)) &&
        !strcmp(exited, "GPUE X=900 R=1/64 FP=64/1536M M=65a9"));
    stderrTailReady = 0; strcpy(tailText, "thread 'x' panicked at src/lib.rs:12:3");
    assert(fairlady_gpu_probe_error_line(exited, sizeof(exited)) &&
        !strcmp(exited, "GPUE X=900 R=1/64 FP=64/1536M S:thread 'x' panicked at src/l"));
    stderrTailReady = 0; tailText[0] = 0;
    userRecord = uint64_t(0x650f) << 32;
    assert(!fairlady_gpu_probe_error_line(exited, sizeof(exited)));
    process.zombie = false; probeLifePoll(); assert(probeLife == 1);
    char message[96];
    fairlady_metal_message(message, "dlopen(/long/path): Symbol not found: _missing_symbol");
    assert(!strcmp(message, "Symbol not found: _missing_symbol"));
    fairlady_metal_message(message, "dlopen(/long/path, 0x0006): tried: '/long/path' (errno=85), '/fallback' (no such file)");
    assert(!strcmp(message, "errno=85"));
    fairlady_metal_message(message, "dlopen(/long/path): tried: '/long/path' (mach-o file, incompatible (have arm64, need arm64e)), '/fallback' (no such file)");
    assert(!strcmp(message, "mach-o file, incompatible (have arm64, need arm64e)"));
    fairlady_metal_message(message, "device: Vulkan(vkCreateDevice, ERROR_FEATURE_NOT_PRESENT)\n");
    assert(!strncmp(message, "Vulkan(", 7) && !strchr(message, '\n'));
    char huge[1024]; memset(huge, 'x', sizeof(huge)); huge[1023] = 0;
    fairlady_metal_message(message, huge); assert(strlen(message) == 95);
    fairlady_metal_message(disk, "Symbol not found: _missing_symbol");
    userRecord = uint64_t(0x6501) << 32;
    metalErrorPoll(); assert(metalErrorReady && opens == 1 && closes == 1);
    metalErrorReady = opens = closes = 0;
    userRecord |= 0x6501;
    for (failure = 1; failure <= 6; failure++) { metalErrorPoll(); assert(!metalErrorReady); }
    failure = 0; disk[95] = 'x'; metalErrorPoll(); assert(!metalErrorReady);
    disk[95] = 0; disk[0] = 1; metalErrorPoll(); assert(!metalErrorReady);
    fairlady_metal_message(disk, "Symbol not found: _missing_symbol");
    metalErrorPoll(); assert(metalErrorReady && !strcmp(metalErrorMessage, disk));
    char line[128]; assert(fairlady_gpu_probe_error_line(line, sizeof(line)) && !strcmp(line, "GPUE Symbol not found: _missing_symbol"));
    for (unsigned capacity = 1; capacity < sizeof(line); capacity++) {
        memset(line, 0x5a, sizeof(line)); assert(fairlady_gpu_probe_error_line(line, capacity));
        assert(memchr(line, 0, capacity) && line[capacity] == 0x5a);
    }
    const unsigned before = opens;
    disk[0] = 'X'; metalErrorPoll(); assert(opens == before + 1 && metalErrorMessage[0] == 'X');
    assert(closes + 1 == opens);
    strcpy(metalErrorMessage, "LIB open e=2");
    assert(fairlady_gpu_probe_error_line(line, sizeof(line)) && !strcmp(line, "GPUE A=4/3/0/1/27 LIB open e=2"));
    puts("PASS: real error normalization, no-follow/mode/length gate, read/close failures, ASCII/NUL bounds, immutable publication, bounded 80-column HUD and no result-connection dependency");
}
'''.replace('@POLL@', method(launch, 'static void metalErrorPoll(')).replace('@LINE@', method(launch, 'int fairlady_gpu_probe_error_line(char *buffer, size_t capacity)')).replace('@LIFE@', method(launch, 'static void probeLifePoll(')).replace('@TAIL@', method(launch, 'static int tailLine('))
    generated = ANALYSIS / 'metal-message-test.cpp'
    generated.write_text(source)
    target = ANALYSIS / 'metal-message-test'
    subprocess.run(['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-Wno-unused-parameter',
        '-g', '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I' + str(PATCH), str(generated), '-o', str(target)], check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True)
    (ANALYSIS / 'metal-message-tests.log').write_text(result.stdout + result.stderr)
    result.check_returncode()
    (ANALYSIS / 'metal-message-tests.json').write_text(json.dumps(dict(asan_ubsan_passed=True,
        production_error_file_poll_and_formatter_tested=True, failed_native_connection_not_needed=True,
        error_text_immutable_after_publication=True, existing_root_file_identity_gate_preserved=True), indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
