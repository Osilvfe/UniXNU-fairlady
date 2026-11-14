#include <IOKit/IOLib.h>
#include <kern/thread.h>
#include <pexpert/pexpert.h>
#include "fairlady/FairladyGpuPreflight.h"
#include "GpuProbe.h"
#include "GpuPower.h"
#include "GmuLoad.h"
#include "GmuMemory.h"
#include "GmuCx.h"
#include "GmuRails.h"
#include "GmuClock.h"
#include "GmuBoot.h"
#include "GpuSecureMemory.h"
#include "GpuSubmitSeq.h"
#include "GpuBlitSeq.h"
#include "GpuUser.h"
#include "GpuProbeLaunch.h"

extern "C" {
extern volatile int native_owner_data_stage, native_owner_data_status;
}

static FairladyGpuReport gpu_report = {};
static FairladyGpuProbeReport gpu_probe = {};
static volatile unsigned gpu_probe_state;   // 0 idle, 1 done, 2 skipped
static FairladyGpuPowerReport gpu_power = {};
static volatile unsigned gpu_power_state;   // 0 idle, 1 done, 2 skipped
static FairladyGmuLoadReport gmu_load = {};
static volatile unsigned gmu_load_state;    // 0 idle, 1 done, 2 skipped
static FairladyGmuMemoryReport gmu_memory = {};
static FairladyGpuSecureReport gpu_secure = {};
static volatile unsigned gpu_secure_state;
static volatile unsigned gmu_memory_state;
static FairladyGmuCxReport gmu_cx = {};
static FairladyGmuRailsReport gmu_rails = {};
static volatile unsigned gmu_rails_state;
static FairladyGmuBusReport gmu_bus = {};
static volatile unsigned gmu_bus_state;
static FairladyGmuClockReport gmu_clock = {};
static volatile unsigned gmu_clock_state;
static FairladyGmuBootReport gmu_boot = {};
static volatile unsigned gmu_boot_state;
static FairladyGpuExecReport gpu_exec = {};
static volatile unsigned gpu_exec_started;
static volatile unsigned gpu_exec_state;
static volatile unsigned gpu_checkpoint_ready;
static char gpu_checkpoint_line[96];
static volatile unsigned gpu_fault_ready;
static char gpu_fault_line[128];
extern "C" void boot_progress_gpu_checkpoint(const char *) __attribute__((weak));

extern "C" void fairlady_gpu_checkpoint(unsigned phase, unsigned operation, uint32_t address, uint64_t value)
{
    if (__atomic_load_n(&gpu_fault_ready, __ATOMIC_ACQUIRE)) return;
    static unsigned lastPhase;
    const bool boundaryRead = operation == 1 && phase >= 25 && phase <= 26 &&
        (address == 0x3d02054 || address == 0x3d022d4 || address == 0x3d001a8);
    const bool rawDeferred = phase >= 26 && phase < 30 &&
        (operation == 1 || operation == 2 || operation == 5 || operation == 6 || operation == 8 || operation == 9);
    const bool repaint = phase != 31 && phase != 34 && phase != 35 && !rawDeferred && (operation != 1 || phase != lastPhase || boundaryRead);
    __atomic_store_n(&gpu_checkpoint_ready, 0U, __ATOMIC_RELEASE);
    const char *kind = operation == 1 ? "R" : operation == 2 ? "W" : operation == 3 ? "SMC" :
        operation == 4 ? "TX" : operation == 5 ? "ACK" : operation == 6 ? "BUSY" : operation == 7 ? "IDLE" : operation == 8 ? "PUBLISH" : operation == 9 ? "NOTIFY" : operation == 10 ? "SQE-RET" : operation == 11 ? "SQE-HOLD" : operation == 12 ? "SQE-PRE" : operation == 13 ? "HALT-READ" : operation == 14 ? "PRE-WAIT" : "step";
    FairladyGpuHostReport host = {};
    const bool hostReady = FairladyGpuHostStatus(&host) && !host.kind && host.stage == 2;
    FairladyGmuTranslationReport lpac = {};
    const bool lpacReady = FairladyGpuLpacStatus(&lpac) && lpac.attached && !lpac.result;
    snprintf(gpu_checkpoint_line, sizeof(gpu_checkpoint_line), "GPUX live s=%u %s=%x v=%llx B=%u C=%u S=%u L=%u",
        phase, kind, address, (unsigned long long)value,
        __atomic_load_n(&gmu_bus_state, __ATOMIC_ACQUIRE) == 1 ? gmu_bus.groups : 0U,
        hostReady ? host.tested : 0U, gpu_secure.probe.complete ? gpu_secure.probe.tested : 0U, unsigned(lpacReady));
    __atomic_store_n(&gpu_checkpoint_ready, 1U, __ATOMIC_RELEASE);
    lastPhase = phase;
    if (repaint && boot_progress_gpu_checkpoint) boot_progress_gpu_checkpoint(gpu_checkpoint_line);
}
static bool formatGpuFault(const FairladyGpuExecReport &state, char *buffer, size_t capacity)
{
    if (state.asyncFault.kind) {
        const auto &fault = state.asyncFault;
        snprintf(buffer, capacity, "GMUC %s s=%u hi=%x ao=%x fw=%x rd=%x pend=%u",
            gpuAsyncFaultLabel(fault), state.phase, fault.hostInfo, fault.aoStatus,
            fault.firmwareResult, fault.readable, state.rawPending);
        return true;
    }
    if (!state.fault.kind) return false;
    const auto &fault = state.fault;
    snprintf(buffer, capacity, "GPUF %s cb=%x fs=%x va=%llx sy=%x sid=%x gf=%x fv=%u",
        gpuFaultLabel(fault), fault.bank, fault.fsr, (unsigned long long)fault.far,
        fault.syndrome, fault.stream, fault.globalFsr, fault.farValid);
    return true;
}

extern "C" void fairlady_gpu_fault_checkpoint(const FairladyGpuExecReport *state)
{
    if (!state || __atomic_load_n(&gpu_fault_ready, __ATOMIC_ACQUIRE)) return;
    if (!formatGpuFault(*state, gpu_fault_line, sizeof(gpu_fault_line))) return;
    __atomic_store_n(&gpu_fault_ready, 1U, __ATOMIC_RELEASE);
    if (boot_progress_gpu_checkpoint) boot_progress_gpu_checkpoint(gpu_fault_line);
}
static volatile unsigned gmu_cx_state;
static IOReturn gmu_cx_status = kIOReturnNotReady;
static const char *volatile gpu_phase = "off";
static volatile IOReturn gpu_result = kIOReturnNotReady;
static volatile int gpu_requested = -1;

extern "C" {
extern const FairladyGpuFirmware fairlady_gpu_firmware[];
extern const size_t fairlady_gpu_firmware_count;
}

static void fairlady_gpu_thread(void *, wait_result_t)
{
    struct CheckpointScope {
        ~CheckpointScope() { __atomic_store_n(&gpu_checkpoint_ready, 0U, __ATOMIC_RELEASE); }
    } checkpointScope;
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
        gpu_phase = "power";
        fairlady_gpu_checkpoint(1, 0, 0, 0);
        IOReturn powered = FairladyGpuPowerOn(&gpu_power);
        __atomic_store_n(&gpu_power_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = powered == kIOReturnSuccess ? "powered" : "power-fail";
        if (powered != kIOReturnSuccess) {
            __atomic_store_n(&gmu_load_state, 2U, __ATOMIC_RELEASE);
            return;
        }
        gpu_phase = "gmu-rails";
        fairlady_gpu_checkpoint(2, 0, 0, 0);
        IOReturn voted = FairladyGmuRailsInitialize(&gmu_rails);
        __atomic_store_n(&gmu_rails_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = voted == kIOReturnSuccess ? "gmu-rails-ok" : "gmu-railfail";
        if (voted != kIOReturnSuccess) return;
        gpu_phase = "gmu-clocks";
        fairlady_gpu_checkpoint(3, 0, 0, 0);
        IOReturn clocked = FairladyGmuClockInitialize(gmu_rails, &gmu_clock);
        __atomic_store_n(&gmu_clock_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = clocked == kIOReturnSuccess ? "gmu-clocks-ok" : "gmu-clkfail";
        if (clocked != kIOReturnSuccess) return;
        gpu_phase = "gmu-cx";
        fairlady_gpu_checkpoint(4, 0, 0, 0);
        gmu_cx_status = FairladyGmuCxInitialize(&gmu_cx);
        __atomic_store_n(&gmu_cx_state, 1U, __ATOMIC_RELEASE);
        if (gmu_cx_status != kIOReturnSuccess) { gpu_phase = "gmu-cxfail"; return; }
        gpu_phase = "gmu-bus";
        fairlady_gpu_checkpoint(8, 0, 0, 0);
        IOReturn bus = FairladyGmuBusInitialize(&gmu_bus);
        __atomic_store_n(&gmu_bus_state, bus == kIOReturnSuccess ? 1U : 2U, __ATOMIC_RELEASE);
        gpu_phase = bus == kIOReturnSuccess ? "gmu-bus-ok" : "gmu-bus-fail";
        if (bus != kIOReturnSuccess) return;
        // The GMU window is in the CX domain that just came up. Uploading the
        // ITCM/DTCM blocks proves the register path without releasing the CM3
        // reset or sending any HFI.
        gpu_phase = "gmu-load";
        fairlady_gpu_checkpoint(5, 0, 0, 0);
        IOReturn loaded = FairladyGmuLoad(&gmu_load);
        __atomic_store_n(&gmu_load_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = loaded == kIOReturnSuccess ? "gmu-tcm" : "gmu-fail";
        if (loaded != kIOReturnSuccess || gmu_load.steps.matched != 3) return;
        gpu_phase = "gmu-memory";
        fairlady_gpu_checkpoint(6, 0, 0, 0);
        IOReturn mapped = FairladyGmuMemoryTest(&gmu_memory);
        __atomic_store_n(&gmu_memory_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = mapped == kIOReturnSuccess ? "gmu-prepared" : "gmu-memfail";
        if (mapped != kIOReturnSuccess) return;
        gpu_phase = "gpu-secure-memory";
        fairlady_gpu_checkpoint(40, 0, 0, 0);
        const IOReturn secured = FairladyGpuSecurePrepare(gmu_memory, &gpu_secure);
        __atomic_store_n(&gpu_secure_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = secured == kIOReturnSuccess ? "secure-memory-ready" : "secure-memory-stop";
        if (secured != kIOReturnSuccess) return;
        gpu_phase = "gmu-coldboot";
        fairlady_gpu_checkpoint(7, 0, 0, 0);
        IOReturn booted = FairladyGmuBoot(gmu_memory, gmu_clock, gmu_load.steps.versionHfi, &gmu_boot);
        __atomic_store_n(&gmu_boot_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = booted == kIOReturnSuccess ? "gmu-start-ready" : "gmu-bootfail";
        if (booted != kIOReturnSuccess) return;
        gpu_phase = "gpu-coldboot";
        __atomic_store_n(&gpu_exec_started, 1U, __ATOMIC_RELEASE);
        fairlady_gpu_checkpoint(20, 0, 0, 0);
        const IOReturn executed = FairladyGpuExecute(&gmu_boot, &gpu_exec);
        __atomic_store_n(&gpu_exec_state, 1U, __ATOMIC_RELEASE);
        gpu_phase = executed == kIOReturnSuccess ? "gpu-cp-write" : "gpu-exec-fail";
        if (executed != kIOReturnSuccess) return;
        unsigned reportTicks = 0;
        for (;;) {
            IOSleep(100);
            if (gpu_exec.vmVerified) {
                if (++reportTicks >= 10) {
                    reportTicks = 0;
                    fairlady_gpu_probe_report_poll();
                }
                const IOReturn health = FairladyGpuUserPoll();
                if (health != kIOReturnSuccess && health != kIOReturnBusy) {
                    gpu_phase = "gpu-runtime-fail"; return;
                }
                continue;
            }
            FairladyGmuBootReport next = gmu_boot;
            const IOReturn health = FairladyGmuPoll(&next);
            __atomic_store_n(&gmu_boot_state, 0U, __ATOMIC_RELEASE);
            gmu_boot = next;
            __atomic_store_n(&gmu_boot_state, 1U, __ATOMIC_RELEASE);
            FairladyGpuExecReport gpuNext = gpu_exec;
            const bool gpuHealthy = FairladyGpuCheck(&gpuNext);
            IOReturn submitted = kIOReturnSuccess;
            if (health == kIOReturnSuccess && gpuHealthy) {
                __atomic_store_n(&gpu_exec_state, 0U, __ATOMIC_RELEASE);
                if (gpuNext.phase <= 32) submitted = FairladyGpuSubmitNext(&gmu_boot, &gpuNext);
                if (submitted == kIOReturnSuccess && gpuNext.phase >= 32)
                    submitted = FairladyGpuBlitNext(&gmu_boot, &gpuNext);
                if (submitted == kIOReturnSuccess && gpuNext.phase == 36)
                    submitted = FairladyGpuVmTest(&gmu_boot, &gpuNext);
                if (submitted != kIOReturnSuccess && !gpuNext.result) {
                    gpuNext.phase = gpuNext.phase >= 32 ? 34 : 31;
                    gpuNext.result = gpuNext.phase == 34 ? 150 : 140;
                    gpuNext.quarantined = 1;
                }
            }
            __atomic_store_n(&gpu_exec_state, 0U, __ATOMIC_RELEASE);
            gpu_exec = gpuNext;
            __atomic_store_n(&gpu_exec_state, 1U, __ATOMIC_RELEASE);
            if (health != kIOReturnSuccess || !gpuHealthy || submitted != kIOReturnSuccess) {
                gpu_phase = "gpu-health-fail";
                return;
            }
            if (gpuNext.vmVerified) {
                if (!FairladyGpuUserInitialize(&gmu_boot, gpuNext) || !FairladyGpuUserPublish()) {
                    gpu_phase = "gpu-publish-fail"; return;
                }
                gpu_phase = "gpu-user-ready";
            }
        }
    } else {
        __atomic_store_n(&gpu_probe_state, 2U, __ATOMIC_RELEASE);
        __atomic_store_n(&gpu_power_state, 2U, __ATOMIC_RELEASE);
        __atomic_store_n(&gmu_load_state, 2U, __ATOMIC_RELEASE);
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

static void formatGpuUser(char *buffer, size_t capacity, const FairladyGpuUserStatus &user,
    uint32_t presented, uint32_t draws, uint32_t stage, uint32_t status,
    uint32_t readError, uint32_t execStage, uint32_t execStatus)
{
    if (user.detail && user.idleReason) {
        snprintf(buffer, capacity, "GPUUSR e=%u z=%u/%x/%x n=%u/%u i=%u/%u b=%u/%u p=%u u=%u/%x",
            user.detail, user.idleReason, user.idleAo, user.observedFence, user.fills, user.reads,
            user.imports, user.surfaceFills, user.submits, user.waits, user.poisoned, stage, status);
        return;
    }
    if (user.composed) {
        snprintf(buffer, capacity, "GPUUSR C=%u/%u L=%u/%u g=%u/%u/%u v=%u/%u m=%u a=%u ok=%u p=%u e=%u u=%u/%x",
            user.composed, user.composeWaits, user.resourcesCreated, user.resourcesFreed,
            user.gpuCommandsPublished, user.gpuCommandIbs, user.gpuCommandsFreed, presented, draws,
            user.cpuMaps, user.residentPeak, user.finished, user.poisoned, user.detail, stage, status);
        return;
    }
    if (user.resourcesCreated) {
        snprintf(buffer, capacity, "GPUUSR L=%u/%u R=%u/%u g=%u/%u/%u m=%u a=%u v=%u/%u ok=%u p=%u e=%u u=%u/%x",
            user.resourcesCreated, user.resourcesFreed, user.rendered, user.renderWaits,
            user.gpuCommandsPublished, user.gpuCommandIbs, user.gpuCommandsFreed, user.cpuMaps, user.residentPeak, presented, draws,
            user.finished, user.poisoned, user.detail, stage, status);
        return;
    }
    if (user.commandsCreated || user.batchIbs) {
        snprintf(buffer, capacity, "GPUUSR n=%u/%u i=%u/%u b=%u/%u g=%u/%u/%u v=%u/%u ok=%u p=%u e=%u u=%u/%x",
            user.fills, user.reads, user.imports, user.surfaceFills, user.submits, user.waits,
            user.gpuCommandsPublished, user.gpuCommandIbs, user.gpuCommandsFreed, presented, draws,
            user.finished, user.poisoned, user.detail, stage, status);
        return;
    }
    snprintf(buffer, capacity, "GPUUSR s=%u/%x c=%u n=%u/%u i=%u/%u b=%u/%u v=%u/%u ok=%u p=%u e=%u u=%u/%x r=%u x=%u/%x",
        user.stage, unsigned(user.result), user.opens, user.fills, user.reads,
        user.imports, user.surfaceFills, user.submits, user.waits, presented, draws, user.finished, user.poisoned, user.detail,
        stage, status, readError, execStage, execStatus);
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

#include "GpuPresent.h"

extern "C" void fairlady_gpu_probe_line(char *buffer, size_t capacity)
{
    if (!buffer || !capacity) return;
    buffer[0] = 0;
    if (__atomic_load_n(&gmu_memory_state, __ATOMIC_ACQUIRE) == 1) {
        const auto &memory = gmu_memory;
        const auto &translation = memory.translation;
        if (memory.status == kIOReturnSuccess)
            snprintf(buffer, capacity, "GMUM E=%u n=%u pg=%u cb=%u hw=%u/%u sid=5 on=%u",
                translation.method, memory.plan.count, memory.plan.bytes / 4096,
                translation.bank, translation.tested, translation.total, translation.attached);
        else if (memory.detail == 9)
            snprintf(buffer, capacity, "GMUM PA s=%u/%u cb=%x hw=%u/%u va=%llx raw=%llx got=%llx want=%llx off=%u",
                memory.phase, memory.detail, translation.bank, translation.tested, translation.total,
                (unsigned long long)translation.lastAddress, (unsigned long long)translation.lastPar,
                (unsigned long long)translation.lastPhysical,
                (unsigned long long)translation.lastExpectedPhysical, translation.restored);
        else if (memory.detail == 3 && translation.bank == 0xffffffffu)
            snprintf(buffer, capacity, "GMUM CB s=%u/%u sc=%x scan=%u/%u/%u ctl=%x",
                memory.phase, memory.detail, translation.scr0, translation.bankChecked,
                translation.bankRouted, translation.bankEnabled, translation.bankSctlr);
        else
            snprintf(buffer, capacity, "GMUM FAIL s=%u/%u cb=%x e=%u f=%llx/%llx t=%llx st=%llx p=%llx off=%u",
                memory.phase, memory.detail, translation.bank, translation.ecats.phase,
                (unsigned long long)translation.ecats.fenceRequest,
                (unsigned long long)translation.ecats.fenceAck,
                (unsigned long long)translation.ecats.trigger,
                (unsigned long long)translation.ecats.status,
                (unsigned long long)translation.lastPar, translation.restored);
        return;
    }
    if (__atomic_load_n(&gpu_power_state, __ATOMIC_ACQUIRE) == 1) {
        const FairladyGpuPowerSteps &s = gpu_power.steps;
        if (gpu_power.status == kIOReturnSuccess)
            snprintf(buffer, capacity, "GPUP g=1 m=%u x=%u h=%u n=%u gm=%x a=%x cx=%x hw=%x",
                     s.enabled & 1U, (s.enabled >> 1) & 1U, (s.enabled >> 2) & 1U, s.gccState,
                     s.mem, s.ahb, s.gdscrAfter, s.hwAfter);
        else
            snprintf(buffer, capacity, "GPUP FAIL r=%x f=%u g=%u m=%u x=%u h=%u n=%u gm=%x a=%x cx=%x hw=%x",
                     (unsigned)gpu_power.status, s.failed, s.gdscOn, s.enabled & 1U,
                     (s.enabled >> 1) & 1U, (s.enabled >> 2) & 1U, s.gccState, s.mem, s.ahb,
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

extern "C" int fairlady_gpu_scanout_line(char *, size_t);
extern "C" int fairlady_gpu_native_line(char *, size_t);
extern "C" int fairlady_gpu_native_summary(uint32_t *, uint32_t *, uint32_t *, uint32_t *);

extern "C" void fairlady_gmu_progress_line(char *buffer, size_t capacity)
{
    if (!buffer || !capacity) return;
    buffer[0] = 0;
    if (gpu_requested != 1) return;
    FairladyGpuHostReport host = {};
    if (FairladyGpuHostStatus(&host) && host.kind) {
        snprintf(buffer, capacity, "GPUC HOST k=%u r=%u p=%u/%u va=%llx pa=%llx par=%llx a=%x",
            host.kind, host.region, host.tested, host.total, (unsigned long long)host.address,
            (unsigned long long)host.expectedPhysical, (unsigned long long)host.par, host.attribute);
        return;
    }
    if (__atomic_load_n(&gpu_fault_ready, __ATOMIC_ACQUIRE)) {
        snprintf(buffer, capacity, "%s", gpu_fault_line);
        return;
    }
    if (fairlady_gpu_scanout_line(buffer, capacity)) {
        uint32_t marker = 0, bad = 0, submitted = 0, retired = 0;
        if (fairlady_gpu_native_summary(&marker, &bad, &submitted, &retired)) {
            char scanout[81];
            snprintf(scanout, sizeof(scanout), "%s", buffer);
            snprintf(buffer, capacity < 81 ? capacity : 81, "GPUR M=%x b=%x q=%u/%u %.40s", marker, bad, submitted, retired, scanout);
        }
        return;
    }
    if (fairlady_gpu_native_line(buffer, capacity)) return;
    FairladyGpuUserStatus user = {};
    if (FairladyGpuUserStatusGet(&user)) {
        uint32_t stage, status, readError, execStage, execStatus;
        uint32_t presented = 0, draws = 0;
        fairlady_gpu_present_status(&presented, &draws);
        fairlady_gpu_probe_report_get(&stage, &status, &readError, &execStage, &execStatus);
        formatGpuUser(buffer, capacity, user, presented, draws, stage, status, readError, execStage, execStatus);
        return;
    }
    if (__atomic_load_n(&gpu_exec_started, __ATOMIC_ACQUIRE) &&
        !__atomic_load_n(&gpu_exec_state, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&gpu_checkpoint_ready, __ATOMIC_ACQUIRE)) {
        snprintf(buffer, capacity, "%s", gpu_checkpoint_line);
        return;
    }
    if (__atomic_load_n(&gpu_exec_state, __ATOMIC_ACQUIRE) == 1) {
        const auto &state = gpu_exec;
        if (formatGpuFault(state, buffer, capacity)) return;
        if (state.vmStage) {
            snprintf(buffer, capacity, "GPUVM s=%u/%d n=%u/8 A=%llx B=%llx ok=%u p=%u",
                state.vmStage, state.vmResult, state.vmRound,
                (unsigned long long)state.vmPhysical[0], (unsigned long long)state.vmPhysical[1],
                state.vmVerified, state.vmPending);
            return;
        }
        if (state.phase >= 34 && state.phase <= 36) {
            snprintf(buffer, capacity, "GPU2D s=%u/%d n=%u/4 t=%u h=%d/%x f=%x px=%x ok=%u p=%u",
                state.phase, state.result, state.blitRound, state.blitPart, gmu_boot.result, gmu_boot.replyData,
                state.blitFence, state.blitObserved,
                state.blitVerified, state.blitPending);
            return;
        }
        if (state.phase >= 31 && state.phase <= 33) {
            snprintf(buffer, capacity, "GPUQ s=%u/%d n=%u/%u f=%x want=%x ok=%u p=%u",
                state.phase, state.result, state.completed, state.submitted, state.submitObserved,
                state.submitExpected, state.submitVerified, state.submitPending);
            return;
        }
        if (!state.result)
            snprintf(buffer, capacity, "GPUX s=%u/0 cb=%u hw=%u/%u cp=%u zap=%u fence=%x",
                state.phase, state.bank, state.tested, state.total, state.cpReady, state.zap.authenticated, state.fence);
        else if (gmu_boot.fault.header)
            snprintf(buffer, capacity, "GMUF s=%u/%d e=%x ctx=%x ts=%x k=%x v=%x fmt=%u rst=%u pend=%u",
                state.phase, gmu_boot.result, gmu_boot.fault.error, gmu_boot.fault.context,
                gmu_boot.fault.timestamp, gmu_boot.fault.key, gmu_boot.fault.value,
                gmu_boot.fault.malformed, state.gmuReset, state.rawPending);
        else if (state.phase == 23)
            snprintf(buffer, capacity, "GPUX s=23/%d o=%x gx=%x d=%u f=%x fs=%x rd=%u rst=%u",
                state.result, state.oob, state.gx, state.powerReason,
                state.ahbFence, state.smmuFsr, state.gxDiagnosticValid, state.gmuReset);
        else if (state.phase == 27)
            snprintf(buffer, capacity, "GPUX s=27/%d z=%u/%d smc=%llx/%llx cp=%u rst=%u",
                state.result, state.zap.phase, state.zap.result, (unsigned long long)state.zap.status,
                (unsigned long long)state.zap.reply, state.cpReady, state.gmuReset);
        else if (state.phase == 21 && state.result == 102)
            snprintf(buffer, capacity, "GPUX s=21/102 ap=%u/%d cb=%u smc=%llx/%llx q=%u n=%u",
                state.aperture.phase, state.aperture.result, state.aperture.bank,
                (unsigned long long)state.aperture.status, (unsigned long long)state.aperture.reply,
                state.aperture.available, state.aperture.calls);
        else if (state.phase == 21 && state.lpacPhase && state.lpacResult)
            snprintf(buffer, capacity, "GPUL s=%u/%d cb=%u hw=%u/%u rst=%u",
                state.lpacPhase, state.lpacResult, state.lpacBank, state.lpacTested, state.lpacTotal, state.gmuReset);
        else if (state.phase == 21)
            snprintf(buffer, capacity, "GPUX s=21/%d m=%u/%d cb=%u hw=%u/%u va=%llx par=%llx rst=%u",
                state.result, state.mmuPhase, state.mmuResult, state.bank, state.tested, state.total,
                (unsigned long long)state.smmuFar, (unsigned long long)state.rawPar, state.gmuReset);
        else if (state.phase == 24 || state.phase == 25)
            snprintf(buffer, capacity, "GPUX s=%u/%d cp=%x at=%x v=%x rst=%u",
                state.phase, state.result, state.cpStatus, state.address, state.value, state.gmuReset);
        else
            snprintf(buffer, capacity, "GPUX s=%u/%d h=%d/%x/%x cp=%x fs=%x va=%llx rst=%u pend=%u",
                state.phase, state.result, gmu_boot.result, gmu_boot.replyData, gmu_boot.replyStatus,
                state.cpStatus, state.smmuFsr, (unsigned long long)state.smmuFar, state.gmuReset, state.rawPending);
        return;
    }
    if (__atomic_load_n(&gmu_boot_state, __ATOMIC_ACQUIRE) == 1) {
        const auto &state = gmu_boot;
        if (!state.result && state.phase == 12)
            snprintf(buffer, capacity, "HFI READY s=12/0 ack=%u aq=%u sec=%u mem=%u rq=%u rst=%u",
                state.ack, state.aqeEnabled, gpu_secure.csw.bound, state.services.allocations,
                state.services.requests, state.reset);
        else if (state.fault.header)
            snprintf(buffer, capacity, "HFI FAULT s=%u/%d e=%x k=%x v=%x rst=%u",
                state.phase, state.result, state.fault.error, state.fault.key, state.fault.value, state.reset);
        else
            snprintf(buffer, capacity, "HFI STOP s=%u/%d ack=%u k=%u fl=%x sz=%x sec=%u fs=%x rst=%u",
                state.phase, state.result, state.ack, state.services.kind, state.services.flags,
                state.services.size, gpu_secure.csw.bound, gpu_secure.domain.fsr, state.reset);
        return;
    }
    if (__atomic_load_n(&gpu_secure_state, __ATOMIC_ACQUIRE) == 1) {
        const auto &state = gpu_secure;
        if (state.phase == 8 && state.status != kIOReturnSuccess) {
            const auto &probe = state.probe;
            snprintf(buffer, capacity, "GPUS AT p=%u/%u cb=%x hw=%u/%u va=%llx par=%llx clean=%u fs=%x",
                probe.phase, probe.result, state.domain.bank, probe.tested, probe.total,
                (unsigned long long)probe.address, (unsigned long long)probe.par, probe.restored, probe.fsr);
            return;
        }
        if (state.status == kIOReturnSuccess)
            snprintf(buffer, capacity, "GPUS READY s=%u/%u b=%u pt=%u/%u data=%u cb=%x sid=2 on=%u",
                state.phase, state.result, unsigned(state.bridge.registered), state.sharedPages,
                state.tablePages, state.dataPages, state.domain.bank, state.domain.active);
        else {
            const auto &call = state.phase >= 5 ? state.transfer.assignment :
                state.bridge.create.calls ? state.bridge.create :
                state.bridge.enable.calls ? state.bridge.enable :
                state.bridge.createQuery.calls ? state.bridge.createQuery : state.bridge.enableQuery;
            snprintf(buffer, capacity, "GPUS STOP s=%u/%u b=%u pt=%u/%u cb=%x smc=%llx/%llx q=%u",
                state.phase, state.result, unsigned(state.bridge.registered), state.sharedPages,
                state.tablePages, state.domain.bank, (unsigned long long)call.status,
                (unsigned long long)call.reply, state.quarantined);
        }
        return;
    }
    if (!__atomic_load_n(&gpu_exec_state, __ATOMIC_ACQUIRE) &&
        __atomic_load_n(&gpu_checkpoint_ready, __ATOMIC_ACQUIRE)) {
        snprintf(buffer, capacity, "%s", gpu_checkpoint_line);
        return;
    }
    if (__atomic_load_n(&gmu_bus_state, __ATOMIC_ACQUIRE) == 2) {
        snprintf(buffer, capacity, "GPUB s=%u/%d B=%u L=%u t=%x ack=%x st=%x irq=%x rst=%u",
            gmu_bus.phase, gmu_bus.result, gmu_bus.groups, gmu_bus.ddrLevel, gmu_bus.tcs,
            gmu_bus.acknowledgements, gmu_bus.tcsStatus, gmu_bus.irqStatus, gmu_bus.reset);
        return;
    }
    if (__atomic_load_n(&gmu_boot_state, __ATOMIC_ACQUIRE) == 1) {
        if (gmu_boot.fault.header) {
            snprintf(buffer, capacity, "GMUF s=%u/%d e=%x ctx=%x ts=%x k=%x v=%x fmt=%u rst=%u",
                gmu_boot.phase, gmu_boot.result, gmu_boot.fault.error, gmu_boot.fault.context,
                gmu_boot.fault.timestamp, gmu_boot.fault.key, gmu_boot.fault.value,
                gmu_boot.fault.malformed, gmu_boot.reset);
            return;
        }
        if (!gmu_boot.result && gmu_boot.phase == 12) {
            snprintf(buffer, capacity, "GMUB s=12/0 fw=%x ack=%u mem=%u/%uK cn=%u rst=%u",
                gmu_boot.fwResult, gmu_boot.ack, gmu_boot.services.allocations,
                gmu_boot.services.bytes / 1024, gmu_boot.services.counters, gmu_boot.reset);
            return;
        }
        if (gmu_boot.result >= 89 && gmu_boot.result <= 94) {
            snprintf(buffer, capacity, "GMUB s=%u/%d ack=%u mem=%u k=%u fl=%x sz=%x d=%x rst=%u",
                gmu_boot.phase, gmu_boot.result, gmu_boot.ack, gmu_boot.services.allocations,
                gmu_boot.services.kind, gmu_boot.services.flags, gmu_boot.services.size,
                gmu_boot.value, gmu_boot.reset);
            return;
        }
        if (gmu_boot.result && gmu_boot.captured && (gmu_boot.phase == 4 || gmu_boot.result == 77)) {
            snprintf(buffer, capacity, "GMUB s=%u/%d fw=%x b=%x fs=%x/%x va=%llx sy=%x ao=%x rst=%u",
                gmu_boot.phase, gmu_boot.result, gmu_boot.fwResult, gmu_boot.bootMark,
                gmu_boot.smmuFsr, gmu_boot.globalFsr, static_cast<unsigned long long>(gmu_boot.smmuFar),
                gmu_boot.smmuSyndrome, gmu_boot.aoStatus, gmu_boot.reset);
            return;
        }
        snprintf(buffer, capacity, "GMUB s=%u/%d fw=%x h=%x ack=%u d=%x e=%x rst=%u at=%x v=%x",
            gmu_boot.phase, gmu_boot.result, gmu_boot.fwResult, gmu_boot.hfiStatus, gmu_boot.ack,
            gmu_boot.replyData, gmu_boot.replyStatus, gmu_boot.reset, gmu_boot.address, gmu_boot.value);
        return;
    }
    if (__atomic_load_n(&gmu_clock_state, __ATOMIC_ACQUIRE) == 1 &&
        __atomic_load_n(&gmu_cx_state, __ATOMIC_ACQUIRE) == 0) {
        if (!gmu_clock.result)
            snprintf(buffer, capacity, "GMUCK s=%u/%d lock=%u gv=%u MHz=475/150 g=%x h=%x rst=%u",
                gmu_clock.phase, gmu_clock.result, gmu_clock.lock, gmu_clock.voteMode,
                gmu_clock.gmuConfig, gmu_clock.hubConfig, gmu_clock.reset);
        else
            snprintf(buffer, capacity, "GMUCK s=%u/%d lock=%u gp=%u/%x/%x/%x/%x at=%x v=%x rst=%u",
                gmu_clock.phase, gmu_clock.result, gmu_clock.lock, gmu_clock.parentMHz,
                gmu_clock.globalMode, gmu_clock.globalOp, gmu_clock.globalUser, gmu_clock.globalVote,
                gmu_clock.offset, gmu_clock.sample, gmu_clock.reset);
        return;
    }
    if (__atomic_load_n(&gmu_rails_state, __ATOMIC_ACQUIRE) == 1 &&
        __atomic_load_n(&gmu_clock_state, __ATOMIC_ACQUIRE) == 0) {
        snprintf(buffer, capacity, "GMUV s=%u/%d cx=%x/%u mx=%x/%u v=%x/%x a=%x h=%x/%x tcs=%u rst=%u",
            gmu_rails.phase, gmu_rails.result, gmu_rails.cx.address, gmu_rails.cx.index,
            gmu_rails.mx.address, gmu_rails.mx.index, gmu_rails.cx.level, gmu_rails.mx.level,
            gmu_rails.acknowledgements, gmu_rails.tcsStatus, gmu_rails.irqStatus, gmu_rails.tcs, gmu_rails.reset);
        return;
    }
    if (__atomic_load_n(&gmu_memory_state, __ATOMIC_ACQUIRE) == 1 && gmu_memory.translation.attached) {
        if (gmu_memory.status == kIOReturnSuccess && __atomic_load_n(&gmu_cx_state, __ATOMIC_ACQUIRE) == 1) {
            snprintf(buffer, capacity, "GMUCX s=%u/%d q=%llx/%llx r=%llx/%llx t=%u hz=%llu clk=%x/%x reset=%u",
                gmu_cx.phase, gmu_cx.result, (unsigned long long)gmu_cx.queryStatus,
                (unsigned long long)gmu_cx.queryReply, (unsigned long long)gmu_cx.status,
                (unsigned long long)gmu_cx.reply, gmu_cx.timerMoving,
                (unsigned long long)gmu_cx.frequency, gmu_cx.gmuConfig, gmu_cx.hubConfig, gmu_cx.reset);
            return;
        }
        snprintf(buffer, capacity, "GMUH q=3 tbl=%x log=%x cfg=%u reset=%u",
            gmu_memory.hfi.hfiAddress, gmu_memory.hfi.logAddress, gmu_memory.hfiConfigured, gmu_memory.reset);
        return;
    }
    if (__atomic_load_n(&gmu_cx_state, __ATOMIC_ACQUIRE) == 1 && gmu_cx_status != kIOReturnSuccess) {
        if (gmu_cx.result == 28) {
            snprintf(buffer, capacity, "GMUCX AHB s=%u/%d n=%u at=%x want=%x got=%x rst=%u",
                gmu_cx.phase, gmu_cx.result, gmu_cx.ahbVerified, gmu_cx.ahbOffset,
                gmu_cx.ahbControl, gmu_cx.ahbValue, gmu_cx.reset);
            return;
        }
        snprintf(buffer, capacity, "GMUCX FAIL s=%u/%d q=%llx/%llx r=%llx/%llx calls=%u irq=%u reset=%u",
            gmu_cx.phase, gmu_cx.result, (unsigned long long)gmu_cx.queryStatus,
            (unsigned long long)gmu_cx.queryReply, (unsigned long long)gmu_cx.status,
            (unsigned long long)gmu_cx.reply, gmu_cx.calls, gmu_cx.interrupted, gmu_cx.reset);
        return;
    }
    unsigned state = __atomic_load_n(&gmu_load_state, __ATOMIC_ACQUIRE);
    if (state == 0) {
        if (__atomic_load_n(&gpu_power_state, __ATOMIC_ACQUIRE) == 1)
            snprintf(buffer, capacity, "GMUL wait-load");
        return;
    }
    if (state == 2) { snprintf(buffer, capacity, "GMUL skipped"); return; }
    const FairladyGmuLoadSteps &s = gmu_load.steps;
    if (gmu_load.status == kIOReturnSuccess)
        snprintf(buffer, capacity, "GMUL it=%u dt=%u sk=%u m=%u v=%x p=%x h=%x",
                 s.itcmWords, s.dtcmWords, s.ddrBlocks, s.matched, s.versionCore,
                 s.versionPwr, s.versionHfi);
    else
        snprintf(buffer, capacity, "GMUL FAIL r=%x b=%u a=%x s=%u it=%u dt=%u v=%x",
                 (unsigned)gmu_load.status, s.failed, s.faultAddr, s.faultSize,
                 s.itcmWords, s.dtcmWords, s.versionCore);
}
