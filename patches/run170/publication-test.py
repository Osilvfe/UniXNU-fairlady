import json
from pathlib import Path
import runpy
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent
ANALYSIS = DEVICE / 'out/current/run170/analysis'


def main():
    method = runpy.run_path(str(DEVICE / 'patches/run168/gpu-adapter-test.py'))['method']
    implementation = (PATCHES / 'GpuStart.cpp').read_text()
    source = '''
#include <cstdio>
#include <cassert>
#include <cstring>
#include <string>
#include "GpuExecSeq.h"
#include "GpuHostVisibility.h"
static struct { struct { unsigned complete, tested; } probe; } gpu_secure;
static bool FairladyGpuHostStatus(FairladyGpuHostReport *report) { *report = {}; report->stage = 2; report->tested = 4328; return true; }
static volatile unsigned gpu_fault_ready, gpu_checkpoint_ready, gmu_bus_state;
static char gpu_fault_line[128], gpu_checkpoint_line[96];
static struct { unsigned groups; } gmu_bus;
static unsigned paints;
static std::string painted;
extern "C" void boot_progress_gpu_checkpoint(const char *) __attribute__((weak));
extern "C" void boot_progress_gpu_checkpoint(const char *line) { paints++; painted = line; }
'''
    for marker in ('extern "C" void fairlady_gpu_checkpoint(', 'static bool formatGpuFault(',
                   'extern "C" void fairlady_gpu_fault_checkpoint('):
        source += method(implementation, marker) + '\n'
    source += '''
int main() {
    gpu_secure.probe.complete = 1; gpu_secure.probe.tested = 319;
    fairlady_gpu_checkpoint(26, 4, 131, 0x1300b83);
    assert(painted.find("C=4328 S=319") != std::string::npos && painted.size() < 96);
    for (unsigned mode = 0; mode < 3; mode++) {
        gpu_fault_ready = gpu_checkpoint_ready = 0;
        paints = 0;
        painted.clear();
        FairladyGpuExecReport state = {};
        state.phase = 26; state.rawPending = 1;
        if (mode == 0) state.asyncFault = {1, 0x8000, 0, 0x100, 7};
        if (mode == 1) state.asyncFault = {2, UINT32_MAX, 0, 0, 0};
        if (mode == 2) state.fault = {1, 2, 0x408, 0x10, 2, 0, 0, 1, 0xf0001000};
        fairlady_gpu_fault_checkpoint(&state);
        assert(gpu_fault_ready == 1 && paints == 1);
        assert(painted == gpu_fault_line);
        assert(painted.find(mode == 0 ? "GMUC CM3" : mode == 1 ? "GMUC READ" : "GPUF FAULT") == 0);
        if (mode == 0) assert(painted.find("hi=8000 ao=0 fw=100 rd=7 pend=1") != std::string::npos);
        const std::string first = painted;
        state = {};
        fairlady_gpu_fault_checkpoint(&state);
        fairlady_gpu_checkpoint(26, 4, 131, 0x1300b83);
        fairlady_gpu_checkpoint(30, 0, 0, 0);
        assert(paints == 1 && painted == first && first == gpu_fault_line);
    }
    puts("PASS: actual production formatter/first-fault publisher/checkpoint functions paint once before worker completion; later TX/stage updates cannot erase CM3/READ/SMMU first fault");
}
'''
    target = ANALYSIS / 'publication.cpp'
    target.write_text(source)
    executable = ANALYSIS / 'publication-test'
    command = ['clang++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-g', '-O1',
               '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
               '-I' + str(ANALYSIS / 'fixture'), str(target), '-o', str(executable)]
    subprocess.run(command, check=True)
    result = subprocess.run([str(executable)], check=True, capture_output=True, text=True)
    progress = method(implementation, 'extern "C" void fairlady_gmu_progress_line(')
    assert progress.index('if (__atomic_load_n(&gpu_fault_ready') < progress.index('if (__atomic_load_n(&gpu_exec_started')
    print(result.stdout, end='')
    return dict(command=command, stdout=result.stdout, actual_production_functions_compiled=True,
                first_fault_immutable_after_release=True, hardware_tested=False)


if __name__ == '__main__':
    main()
