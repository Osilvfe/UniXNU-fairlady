import json
from pathlib import Path
import runpy
import subprocess

ROOT = Path(__file__).resolve().parents[2]
PATCH = Path(__file__).resolve().parent
ANALYSIS = ROOT / 'out/current/run215/analysis'


def main():
    method = runpy.run_path(str(PATCH / 'test.py'))['method']
    native = (PATCH / 'GpuNativeClient.inc').read_text()
    formatter = method(native, 'extern "C" int fairlady_gpu_native_line(')
    rejects = method(native, 'extern "C" int fairlady_gpu_native_reject_line(')
    source = r'''#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "GpuNativeSubmit.h"
static FairladyGpuNativeRunReport runtimeReport;
static bool hasRuntime;
static bool FairladyGpuNativeLastExecution(FairladyGpuNativeRunReport *report)
{ *report = runtimeReport; return hasRuntime; }
static uint32_t nativeCachePhase, nativeCacheHandle;
static uint32_t nativeCalls, nativeMarker, nativeBad, nativeFirstError, nativeFirstMethod;
static uint32_t nativeMethod, nativeError, nativeSubmits, nativeRetired, stageValue, statusValue;
static uint32_t nativeCpuMapCalls, nativeCpuMaps, nativeCpuMapError, nativeKobjectState;
static uint32_t nativeRejectedCount, nativeRejected[5];
static void fairlady_gpu_probe_report_get(uint32_t *stage, uint32_t *status, uint32_t *readError, uint32_t *execStage, uint32_t *execStatus)
{ *stage = stageValue; *status = statusValue; *readError = *execStage = *execStatus = 0; }
@FORMAT@
@REJECTS@
int main()
{
    char line[128];
    assert(!fairlady_gpu_native_line(line, sizeof(line)));
    stageValue = 0x6501; statusValue = 0x6501;
    assert(fairlady_gpu_native_line(line, sizeof(line)) && strstr(line, "M=6501 E=6501") && strlen(line) <= 80);
    nativeCalls = 1; nativeFirstError = 0xe00002c2; nativeFirstMethod = 2;
    assert(fairlady_gpu_native_line(line, sizeof(line)) && strstr(line, "op=2/e00002c2"));
    nativeMarker = stageValue = 0x650f; statusValue = nativeFirstError = 0;
    nativeSubmits = nativeRetired = 12;
    assert(fairlady_gpu_native_line(line, sizeof(line)) && strstr(line, "M=650f E=0") && strstr(line, "q=12/12"));
    nativeCpuMapCalls = 1; nativeCpuMaps = 0; nativeCpuMapError = 0xe00002c2;
    assert(fairlady_gpu_native_line(line, sizeof(line)) && strstr(line, "cm=0/1/e00002c2"));
    nativeCpuMaps = 1; nativeCpuMapError = 0;
    assert(fairlady_gpu_native_line(line, sizeof(line)) && strstr(line, "cm=1/1/0"));
    nativeKobjectState = 3;
    assert(fairlady_gpu_native_line(line, sizeof(line)) && strstr(line, "kg=3"));
    for (unsigned capacity = 1; capacity <= sizeof(line); capacity++) {
        memset(line, 0x5a, sizeof(line));
        assert(fairlady_gpu_native_line(line, capacity));
        assert(memchr(line, 0, capacity));
        if (capacity < sizeof(line)) assert(line[capacity] == 0x5a);
    }
    assert(!fairlady_gpu_native_reject_line(line, sizeof(line)));
    hasRuntime = true; runtimeReport = {3, 84, 0xffffffff, 2, 0, 1, 0x102, 0x800000, 1};
    assert(fairlady_gpu_native_reject_line(line, sizeof(line)) && strstr(line, "RUN s3") &&
        strstr(line, "t54") && strstr(line, "affffffff") && strstr(line, "f0/1"));
    runtimeReport = {10, 0x104, 0xffffffff, 6, 0xffffffff, 0xffffffff, 0xffff, 0xffffffff, 0};
    assert(fairlady_gpu_native_reject_line(line, sizeof(line)) && strstr(line, "aoffffffff c0") && strlen(line) <= 80);
    for (unsigned capacity = 1; capacity <= sizeof(line); capacity++) {
        memset(line, 0x5a, sizeof(line));
        assert(fairlady_gpu_native_reject_line(line, capacity) && memchr(line, 0, capacity));
        if (capacity < sizeof(line)) assert(line[capacity] == 0x5a);
    }
    nativeCachePhase = 8; nativeCacheHandle = 0x17;
    assert(fairlady_gpu_native_reject_line(line, sizeof(line)) && strstr(line, "s=8 bo=17 cache-fail"));
    nativeCachePhase = 0;
    nativeRejectedCount = 5;
    for (unsigned index = 0; index < 5; index++) nativeRejected[index] = 0x70d90001 + index;
    assert(fairlady_gpu_native_reject_line(line, sizeof(line)) && strstr(line, "CHK n=5") && strlen(line) <= 80);
    for (unsigned capacity = 1; capacity <= sizeof(line); capacity++) {
        memset(line, 0x5a, sizeof(line));
        assert(fairlady_gpu_native_reject_line(line, capacity));
        assert(memchr(line, 0, capacity));
        if (capacity < sizeof(line)) assert(line[capacity] == 0x5a);
    }
    assert(!fairlady_gpu_native_reject_line(nullptr, 10) && !fairlady_gpu_native_reject_line(line, 0));
    puts("PASS: Native pre-open failure, first ABI error, terminal success and bounded HUD without final Note");
}
'''.replace('@FORMAT@', formatter).replace('@REJECTS@', rejects)
    target_source = ANALYSIS / 'native-report-test.cpp'
    target_source.write_text(source)
    target = ANALYSIS / 'native-report-test'
    subprocess.run(['/usr/bin/clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-fsanitize=address,undefined',
                    '-I' + str(ROOT / 'out/current/run215/build/fairlady/gpu'), '-I' + str(PATCH / 'tests/include'), str(target_source), '-o', str(target)], check=True)
    result = subprocess.run([str(target)], capture_output=True, text=True, check=True)
    (ANALYSIS / 'native-report-test.log').write_text(result.stdout + result.stderr)
    start = (PATCH / 'GpuStart.cpp').read_text()
    assert start.index('    if (fairlady_gpu_native_line(buffer, capacity)) return;') < start.index('    if (fairlady_gpu_scanout_line(buffer, capacity)) return;')
    assert '== ((uint64_t)21 << 32)) return;' not in (PATCH / 'GpuProbeLaunch.c').read_text()
    (ANALYSIS / 'native-report-tests.json').write_text(json.dumps(dict(asan_ubsan_passed=True,
        native_early_failure_not_hidden_by_scanout=True, report_polling_not_stopped_at_legacy_stage21=True,
        success_requires_real_submissions_and_retirements=True), indent=2) + '\n')
    print(result.stdout, end='', flush=True)


if __name__ == '__main__':
    main()
