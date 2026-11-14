#include <IOKit/IOLib.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>
#include "fairlady/FairladyGpuPreflight.h"

extern "C" {
extern volatile int native_owner_data_stage, native_owner_data_status;
}

static FairladyGpuReport gpu_report = {};
static const char *volatile gpu_phase = "off";
static volatile IOReturn gpu_result = kIOReturnNotReady;
static volatile int gpu_requested = -1;

extern "C" {
extern const FairladyGpuFirmware fairlady_gpu_firmware[];
extern const size_t fairlady_gpu_firmware_count;
}

static void fairlady_gpu_thread(void *, wait_result_t)
{
    gpu_phase = "preflight";
    gpu_result = FairladyGpuPreflight(FairladyGpuExpectedProfile, fairlady_gpu_firmware,
        fairlady_gpu_firmware_count, &gpu_report);
    gpu_phase = gpu_report.phase ? gpu_report.phase : "refused";
}

extern "C" void fairlady_gpu_start(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        unsigned requested = 0;
        PE_parse_boot_argn("fairlady-gpu", &requested, sizeof(requested));
        enabled = requested == 1;
        gpu_requested = enabled;
    }
    static unsigned attempted;
    if (!enabled || __atomic_load_n(&attempted, __ATOMIC_ACQUIRE)) return;
    if (native_owner_data_stage != 4 || native_owner_data_status) { gpu_phase = "wait-data"; return; }
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&attempted, &expected, 1U, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    gpu_phase = "queued";
    thread_t worker = THREAD_NULL;
    kern_return_t result = kernel_thread_start(fairlady_gpu_thread, nullptr, &worker);
    if (!result) thread_deallocate(worker);
    else { gpu_phase = "thread"; gpu_result = result; }
}

extern "C" void fairlady_gpu_status_line(char *buffer, size_t capacity)
{
    if (!buffer || !capacity) return;
    buffer[0] = 0;
    if (gpu_requested != 1) return;
    unsigned assets = 0;
    for (unsigned index = 0; index < 4; index++) assets += (gpu_report.firmware_present >> index) & 1U;
    if (gpu_result == kIOReturnNotReady || gpu_result == 0)
        snprintf(buffer, capacity, "GPU A840 %s fw=%u/4", gpu_phase, assets);
    else
        snprintf(buffer, capacity, "GPU A840 %s fw=%u/4 r=%x", gpu_phase, assets, (unsigned)gpu_result);
}
