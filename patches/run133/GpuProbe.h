#ifndef FAIRLADY_GPU_PROBE_H
#define FAIRLADY_GPU_PROBE_H
#include <IOKit/IOTypes.h>

// Read-only inspection of the GPU clock controller window. No write, no GMU
// access, no firmware upload: it only answers "is GPUCC reachable, and what do
// the GDSC/branch registers currently say".
struct FairladyGpuProbeReport {
    IOReturn status;
    uint32_t cx_gdscr;      // GPUCC + 0x9080 hypothesis
    uint32_t cx_gds_hw;     // GPUCC + 0x9094, DTB syscon node 0x3d99094
    uint32_t gx_gdscr;      // GPUCC + 0x905c hypothesis
    uint32_t gx_clamp;      // GPUCC + 0x9504 hypothesis
    uint32_t ahb_branch;    // GPUCC + 0x90bc hypothesis
    uint32_t memnoc_branch; // GPUCC + 0x90ec hypothesis
    unsigned gdsc_like;     // count of bit31-set dwords in 0x9000..0x9200
    unsigned gdsc_like_at;  // first such offset, 0 when none
};

IOReturn FairladyGpuProbe(FairladyGpuProbeReport *report);
#endif
