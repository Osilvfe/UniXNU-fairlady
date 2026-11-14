#include <IOKit/IOLib.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>
#include "fairlady/FairladyGpuPreflight.h"
#include "GpuProbe.h"
#include "GpuPower.h"

extern "C" {
extern volatile int native_owner_data_stage, native_owner_data_status;
}

static FairladyGpuReport gpu_report = {};
static FairladyGpuProbeReport gpu_probe = {};
static volatile unsigned gpu_probe_state;   // 0 idle, 1 done, 2 skipped
static FairladyGpuPowerReport gpu_power = {};
static volatile unsigned gpu_power_state;   // 0 idle, 1 done, 2 skipped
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
    // Only after the profile and firmware inventory are known good.
    if (gpu_report.profile_valid) {
        IOReturn probed = FairladyGpuProbe(&gpu_probe);
        __atomic_store_n(&gpu_probe_state, probed == kIOReturnSuccess ? 1U : 2U, __ATOMIC_RELEASE);
        if (probed != kIOReturnSuccess) {
            gpu_probe.status = probed;
            __atomic_store_n(&gpu_power_state, 2U, __ATOMIC_RELEASE);
            return;
        }
        // Probe confirmed the window is readable, so the offsets are real.
        // Power only; firmware load and GMU start stay off.
        gpu_phase = "power";
        FairladyGpuPowerOn(&gpu_power);
        __atomic_store_n(&gpu_power_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = gpu_power.status == kIOReturnSuccess ? "powered" : "power-fail";
    } else {
        __atomic_store_n(&gpu_probe_state, 2U, __ATOMIC_RELEASE);
        __atomic_store_n(&gpu_power_state, 2U, __ATOMIC_RELEASE);
    }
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

extern "C" void fairlady_gpu_probe_line(char *buffer, size_t capacity)
{
    if (!buffer || !capacity) return;
    buffer[0] = 0;
    if (__atomic_load_n(&gpu_power_state, __ATOMIC_ACQUIRE) == 1) {
        const FairladyGpuPowerSteps &s = gpu_power.steps;
        unsigned n = gpu_power.probe.gccMap ? (s.enabled >> 3) & 1U : 2U;
        if (gpu_power.status == kIOReturnSuccess)
            snprintf(buffer, capacity, "GPUP g=1 m=%u x=%u h=%u n=%u a=%x rg=%x rh=%x cx=%x hw=%x",
                     s.enabled & 1U, (s.enabled >> 1) & 1U, (s.enabled >> 2) & 1U, n,
                     s.ahb, s.rcgGmu, s.rcgHub, s.gdscrAfter, s.hwAfter);
        else
            snprintf(buffer, capacity, "GPUP FAIL r=%x f=%u g=%u m=%u x=%u h=%u n=%u a=%x cx=%x hw=%x",
                     (unsigned)gpu_power.status, s.failed, s.gdscOn, s.enabled & 1U,
                     (s.enabled >> 1) & 1U, (s.enabled >> 2) & 1U, n, s.ahb,
                     s.gdscrAfter ? s.gdscrAfter : s.gdscrBefore, s.hwAfter ? s.hwAfter : s.hwBefore);
        return;
    }
    unsigned state = __atomic_load_n(&gpu_probe_state, __ATOMIC_ACQUIRE);
    if (state == 0) { snprintf(buffer, capacity, "GPUC wait"); return; }
    if (state == 2) { snprintf(buffer, capacity, "GPUC unavailable r=%x", (unsigned)gpu_probe.status); return; }
    // Hypothesis offsets for canoe; the coarse counter tells us if they are wrong.
    snprintf(buffer, capacity, "GPUC cx=%x hw=%x gx=%x ahb=%x n=%u/%x",
             gpu_probe.cx_gdscr, gpu_probe.cx_gds_hw, gpu_probe.gx_gdscr,
             gpu_probe.ahb_branch, gpu_probe.gdsc_like, gpu_probe.gdsc_like_at);
}
