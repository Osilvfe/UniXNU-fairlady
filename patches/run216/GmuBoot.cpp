#include "GmuBoot.h"
#include "GpuRegisterProfile.h"
#include "GpuSecureMemory.h"
#include "GpuAddressLayout.h"
#include "GpuSubmitSeq.h"
#include "GpuBlitSeq.h"
#include "GpuFillSeq.h"
#include "GpuUser.h"
#include "GpuSurfaceFill.h"
#include "GpuIndirectSeq.h"
#include "GpuNative.h"
#include "GpuBatchSeq.h"
#include "GpuVmSeq.h"
#include "GpuRenderSeq.h"
#include "GpuComposeSeq.h"
#include "GpuScanoutSeq.h"
#include "GpuScanout.h"

extern "C" void fairlady_gpu_fault_checkpoint(const FairladyGpuExecReport *);

bool FairladyGpuAuthenticateZap(FairladyGpuZapReport *report);
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOLib.h>
#include "fairlady/FairladyGpuPreflight.h"

extern "C" {
extern const FairladyGpuFirmware fairlady_gpu_firmware[];
extern const size_t fairlady_gpu_firmware_count;
}

namespace {
struct Window {
    IOMemoryMap *mapping = nullptr;
    uintptr_t base = 0;
    bool map(uint64_t physical, size_t bytes)
    {
        IODeviceMemory *memory = IODeviceMemory::withRange(physical, bytes);
        if (!memory) return false;
        mapping = memory->map(kIOMapAnywhere | kIOMapInhibitCache);
        memory->release();
        base = mapping ? uintptr_t(mapping->getVirtualAddress()) : 0;
        return base != 0;
    }
    uint32_t read(unsigned offset)
    {
        uint32_t value = *reinterpret_cast<volatile uint32_t *>(base + offset);
        __asm__ volatile("dmb sy" ::: "memory");
        return value;
    }
    void notify(unsigned offset, uint32_t value)
    {
        __asm__ volatile("dmb oshst" ::: "memory");
        *reinterpret_cast<volatile uint32_t *>(base + offset) = value;
        __asm__ volatile("dmb osh" ::: "memory");
    }
    void write(unsigned offset, uint32_t value)
    {
        *reinterpret_cast<volatile uint32_t *>(base + offset) = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
};

static FairladyGmuBootInput bootInput;
struct Port {
    Window gmu, gpu, gic, smmu, database;
    FairladyGpuBootMemory gpuMemory = {};
    FairladyGpuFaultWatch faultWatch = {};
    FairladyGmuBootReport *activeBoot = nullptr;
    bool gxActive = false, gxLease = false, rawInFlight = false;
    bool apPending = false, apStarted = false;
    unsigned accessDenied = 0, submitBusy = 0;
    bool scanoutSubmission = false;
    uint32_t idleReason = 0, idleAo = UINT32_MAX, rawResult = 0;
    FairladyGpuExecReport *activeExec = nullptr;
    FairladyGpuBootMemory *activeDrawMemory = nullptr;
    FairladyGpuFill *activeFill = nullptr;
    FairladyGpuIndirect *activeIndirect = nullptr;
    FairladyGpuNativeProgram *activeNative = nullptr;
    FairladyGpuBatch *activeBatch = nullptr;
    FairladyGpuCommandPool commandPool = {};
    FairladyGpuRender *activeRender = nullptr;
    FairladyGpuCompose *activeCompose = nullptr;
    FairladyGpuScanoutProgram scanoutProgram = {};
    FairladyGpuScanoutProgram *activeScanout = nullptr;
    uint32_t gxPower() { return read(gpuGfxPowerClockStatus); }
    bool prepareGpu(FairladyGpuBootMemory &memory)
    {
        return activeBoot && !bootInput.hostRing && FairladyGpuSecureReady() && FairladyGpuSecureBindings() == 1 &&
            gmuBootReadyForGpu(bootInput, *activeBoot) && activeBoot->context.count == 3 &&
            (read(0x27887) & 15U) == activeBoot->context.slices && FairladyGpuPrepareMemory(&memory);
    }
    bool activateGpu(FairladyGpuBootMemory &memory) { return FairladyGpuActivateMemory(&memory); }
    bool secureWindowReady()
    {
        if (rawInFlight || !gpuAccessReady()) return false;
        const unsigned words[] = {0xf803, 0xf800, 0xf801, 0xf802};
        const uint32_t values[] = {0, uint32_t(fairlady_gpu_secure::trustedBase),
            uint32_t(fairlady_gpu_secure::trustedBase >> 32), uint32_t(fairlady_gpu_secure::trustedBytes)};
        for (unsigned index = 0; index < 4; index++) {
            const uint32_t value = read(words[index]);
            if (value == UINT32_MAX || value != values[index] || accessDenied) {
                if (activeExec) {
                    activeExec->address = 0x3d00000 + words[index] * 4;
                    activeExec->value = value;
                }
                return false;
            }
        }
        return fairlady_gpu_secure::trustedRange(fairlady_gpu_secure::cswAddress, fairlady_gpu_secure::cswBytes);
    }
    bool startGpuQueue(FairladyGpuBootMemory &memory, FairladyGpuExecReport &state)
    {
        state.rawPending = 0;
        return !bootInput.hostRing && gpuAccessReady() && FairladyGpuSecureReady() &&
            FairladyGpuSecureBindings() == 1 && memory.frozen && memory.translation.attached &&
            memory.lpac.attached && memory.lpac.bank == 1 && memory.lpac.total &&
            memory.lpac.tested == memory.lpac.total && memory.lpac.executeTotal &&
            memory.lpac.executeTested == memory.lpac.executeTotal &&
            !rawInFlight && !apPending && !apStarted && secureWindowReady() &&
            gpuFaultWatchPrepare(smmu, memory.translation.context, context, &faultWatch, memory.lpac.context);
    }
    bool prepareGpuAperture(FairladyGpuBootMemory &memory, FairladyGpuApertureReport &report)
    {
        if (!memory.frozen || !memory.translation.attached || !memory.translation.total ||
            memory.translation.tested != memory.translation.total || !gpuGxCollapsed(gxPower())) {
            report = {}; report.bank = memory.translation.bank; report.result = 130;
            return false;
        }
        return FairladyGpuConfigureAperture(memory.translation.bank, &report);
    }
    bool gpuAccessReady()
    {
        return gxLease && !read(gmuBootReset) && gpuGxPowered(gxPower()) && read(0x23b10) == 0;
    }
    bool allowGpuAccess(FairladyGpuExecReport &state)
    {
        state.ahbFence = read(0x23b10);
        if (!(state.oob & (1U << 31)) || !gpuGxPowered(state.gx) || state.ahbFence) return false;
        gxLease = true;
        if (!gpuAccessReady()) { gxLease = false; return false; }
        state.lease = 1;
        return true;
    }
    bool gpuHealth(bool inspectGx = true)
    {
        if (!activeBoot || !FairladyGpuSecureReady() || read(gmuBootReset) || gmuBootFault(*this, *activeBoot)) return false;
        FairladyGpuExecReport faults = {};
        if (FairladyGpuMemoryFault(gpuMemory, &faults)) return false;
        const uint32_t power = gxPower();
        if (gxActive && (!gpuGxPowered(power) || !gpuAccessReady())) return false;
        if (gxActive && inspectGx) {
            const uint32_t status = read(0x8b5);
            if (status == UINT32_MAX || (status & 0x7f007fU)) return false;
            const uint32_t interrupts = read(0x6a);
            if (interrupts == UINT32_MAX || (interrupts & 0x13400042U)) return false;
        }
        return true;
    }
    static int sampleRawFault(Port &port, FairladyGmuBootReport &)
    {
        if (!port.activeExec) return 119;
        if (port.activeExec->fault.kind || port.activeExec->asyncFault.kind)
            return port.activeExec->asyncFault.kind ? 120 : 119;
        if (gpuAsyncFaultSample(port, &port.activeExec->asyncFault)) {
            fairlady_gpu_fault_checkpoint(port.activeExec);
            return 120;
        }
        if (!gpuFaultSample(port.smmu, port.faultWatch, &port.activeExec->fault)) return 0;
        fairlady_gpu_fault_checkpoint(port.activeExec);
        return 119;
    }
    bool gpuCommand(const uint32_t *command, unsigned words, unsigned id)
    {
        rawResult = 0x100;
        if (bootInput.hostRing || (scanoutSubmission && !fairlady_gpu_scanout_allowed())) return false;
        const bool owned = activeNative ? gpuOwnedNativeCommand(command, words, id, *activeNative) : activeScanout ? gpuOwnedScanoutCommand(command, words, id, *activeScanout) : activeCompose ? gpuOwnedComposeCommand(command, words, id, *activeCompose) : activeRender ? gpuOwnedRenderCommand(command, words, id, *activeRender) :
            activeBatch ? gpuOwnedBatchCommand(command, words, id, gpuMemory, *activeBatch) : activeIndirect ?
            gpuOwnedIndirectCommand(command, words, id, gpuMemory, *activeIndirect) :
            activeFill && activeDrawMemory ?
            gpuOwnedFillCommand(command, words, id, *activeDrawMemory, *activeFill) :
            activeExec && activeExec->phase >= 34 ?
            gpuOwnedBlitCommand(command, words, id, activeDrawMemory ? *activeDrawMemory : gpuMemory, *activeExec) :
            activeExec && activeExec->phase >= 31 ?
            gpuOwnedSubmitCommand(command, words, id, gpuMemory, *activeExec) :
            gpuOwnedCommand(command, words, id, gpuMemory);
        rawResult = 0x101;
        if (words > gpuRawMaxWords || !activeBoot) return false;
        rawResult = 0x102;
        if (!owned) return false;
        rawResult = 0x103;
        if (id == 131 && (rawInFlight || !gpuAccessReady() || !secureWindowReady())) return false;
        rawResult = 0x104;
        if (!activeBoot->sequenceRolling && activeBoot->sequence >= 4095) return false;
        uint32_t packet[gpuRawMaxWords] = {};
        for (unsigned index = 0; index < words; index++) packet[index] = command[index];
        packet[0] = (gmuBootNextSequence(*activeBoot) << 20) | (words << 8) | id;
        if (id == 131) {
            rawInFlight = true;
            if (activeExec) activeExec->rawPending = 1;
            gpuCheckpoint(activeExec ? activeExec->phase : 26, 4, id, packet[0]);
        }
        const int result = gmuBootTransfer(*this, bootInput, packet, words, *activeBoot,
            id == 131 ? sampleRawFault : nullptr);
        rawResult = uint32_t(result);
        if (id == 131 && result) sampleRawFault(*this, *activeBoot);
        if (id == 131) gpuCheckpoint(activeExec ? activeExec->phase : 26, 5, id, uint32_t(result));
        if (result) activeBoot->result = result;
        return !result;
    }
    bool gpuIdle()
    {
        idleReason = 0; idleAo = UINT32_MAX;
        if (bootInput.hostRing) { idleReason = 1; return false; }
        gpuCheckpoint(activeExec ? activeExec->phase : 26, 6, 0x3d8ec30, 0);
        const uint64_t start = ticks(), budget = frequency() / 5;
        for (unsigned attempt = 0; attempt < 10000; attempt++) {
            if (!activeBoot) { idleReason = 1; return false; }
            if (activeExec && sampleRawFault(*this, *activeBoot)) { idleReason = 2; return false; }
            if (!gpuHealth(false)) { idleReason = 3; return false; }
            const uint32_t status = read(0x23b0c);
            idleAo = status;
            if (status != UINT32_MAX && !(status & (1U << 23))) {
                rawInFlight = false;
                gpuCheckpoint(activeExec ? activeExec->phase : 26, 7, 0x3d8ec30, status);
                const bool healthy = gpuHealth();
                idleReason = healthy ? 6 : 5;
                return healthy;
            }
            if (ticks() - start >= budget) break;
            delay();
        }
        idleReason = 4;
        return false;
    }
    bool configureGpu(FairladyGpuExecReport &state)
    {
        if (!gpuAccessReady()) return false;
        gxActive = true;
        write(0x81c, 0);
        if (read(0x81c)) return false;
        const unsigned halts[] = {0x3c45U, 0xaU};
        for (unsigned word : halts) {
            state.address = 0x3d00000 + word * 4;
            write(word, 0);
            state.value = read(word);
            if (state.value || accessDenied) return false;
        }
        write(0x62, 0);
        if (read(0x62)) return false;
        unsigned aperture = UINT32_MAX;
        for (const auto &operation : fairladyGpuRegisters) {
            if (!gpuHealth()) return false;
            const unsigned next = operation.pipe << 12;
            if (next != aperture) {
                write(0x81c, next);
                if (read(0x81c) != next) return false;
                aperture = next;
            }
            state.address = 0x3d00000 + operation.word * 4; state.value = operation.value;
            write(operation.word, operation.value);
            if (operation.word >= 0x850 && operation.word < 0x890) {
                state.value = read(operation.word);
                if (state.value != operation.value) return false;
            }
            if (accessDenied) return false;
        }
        write(0x81c, 0);
        return gpuHealth() && read(0x81c) == 0 && read(0x62) == 0;
    }
    bool authenticateZap(FairladyGpuZapReport &report) { return FairladyGpuAuthenticateZap(&report); }
    bool finishGpuSecurity()
    {
        if (!gpuAccessReady()) return false;
        write(0x81c, 1U << 12);
        if (read(0x81c) != (1U << 12)) return false;
        write(fairladyGpuGmemProtect, 0x12000000);
        const bool protectedGmem = read(fairladyGpuGmemProtect) == 0x12000000;
        if (!gpuAccessReady()) return false;
        write(0x81c, 0);
        return protectedGmem && !accessDenied && read(0x81c) == 0;
    }
    bool snapshotGpu(FairladyGpuExecReport &state)
    {
        const bool faulted = FairladyGpuMemoryFault(gpuMemory, &state);
        state.gmuReset = read(gmuBootReset);
        return !faulted && state.gmuReset == 0;
    }
    void captureGpu(FairladyGpuExecReport &state)
    {
        state.lpacBank = gpuMemory.lpac.bank;
        state.lpacPhase = gpuMemory.lpac.phase;
        state.lpacResult = gpuMemory.lpac.result;
        state.lpacTested = gpuMemory.lpac.tested;
        state.lpacTotal = gpuMemory.lpac.total;
        state.bank = gpuMemory.translation.bank;
        state.tested = gpuMemory.translation.tested; state.total = gpuMemory.translation.total;
        state.mmuPhase = gpuMemory.translation.phase; state.mmuResult = gpuMemory.translation.result;
        state.rawPar = gpuMemory.translation.lastPar;
        if (state.phase == 21) state.smmuFar = gpuMemory.translation.lastAddress;
        if (activeDrawMemory || rawInFlight || state.fault.kind || state.asyncFault.kind) {
            state.rawPending = rawInFlight;
            state.gmuReset = UINT32_MAX;
            state.lease = gxLease;
            gxLease = false;
            gxActive = false;
            return;
        }
        if (gpuMemory.translation.attached) FairladyGpuMemoryFault(gpuMemory, &state);
        const uint32_t power = gxPower();
        state.gx = power;
        state.lease = gxLease;
        state.rawPending = rawInFlight || apPending;
        if (!rawInFlight && !apPending && gpuAccessReady()) {
            state.cpStatus = read(0x8b5); state.rbbm = read(0x12);
            state.gxDiagnosticValid = state.cpStatus != UINT32_MAX && state.rbbm != UINT32_MAX;
        }
        if (activeBoot) capture(*activeBoot);
        gxLease = false;
        gxActive = false;
        write(gmuBootReset, 1);
        state.gmuReset = read(gmuBootReset);
    }
    FairladyGmuHfiTables tables = {};
    uint32_t databaseOffset = 0, databaseValue = 0;
    unsigned context = 0;
    volatile uint32_t *hfi = nullptr;
    volatile uint32_t *vrb = nullptr;
    uint32_t ordinaryAllocations = 0, ordinaryBytes = 0;
    int allocate(FairladyGmuMemRequest &request, FairladyGmuServiceReport &report)
    {
        int result;
        if (request.kind == 5 || (request.flags & 0x1000U)) {
            result = FairladyGpuSecureAllocate(&request);
        } else {
            result = FairladyGmuAllocate(&request, &report);
            ordinaryAllocations = report.allocations;
            ordinaryBytes = report.bytes;
        }
        const unsigned secure = FairladyGpuSecureBindings();
        report.allocations = ordinaryAllocations + secure;
        report.bytes = ordinaryBytes + secure * 0x13f000;
        return result;
    }
    bool scaleGmu(unsigned level) { return level == 1; }
    uint32_t vrbRead(unsigned index) { uint32_t value = vrb[index]; fence(); return value; }
    void vrbWrite(unsigned index, uint32_t value) { vrb[index] = value; fence(); }
    bool prepareContext(FairladyGmuBootReport &state)
    {
        state.address = 0x3d9e21c;
        state.value = read(0x27887);
        if ((state.value & 15U) != (read(0x27887) & 15U)) {
            state.context.result = 1;
            state.replyData = 1;
            return false;
        }
        const FairladyGpuFirmware *image = nullptr;
        for (size_t index = 0; index < fairlady_gpu_firmware_count; index++) {
            const auto &candidate = fairlady_gpu_firmware[index];
            if (candidate.name && __builtin_strcmp(candidate.name, "gen80200_sqe.fw") == 0) {
                if (image) { state.replyData = 11; return false; }
                image = &candidate;
            }
        }
        if (!image || gmuPrepareContext(image->data, image->bytes, state.value, &state.context) ||
            !gmuPublishContext(*this, state.context)) {
            state.replyData = image ? uint32_t(state.context.result) : 2;
            return false;
        }
        return true;
    }
    uint32_t databaseRead(unsigned offset)
    {
        databaseOffset = offset;
        return databaseValue = database.read(offset);
    }
    bool prepareTables(FairladyGmuBootReport &state)
    {
        if (gmuBuildHfiTables(*this, &tables)) return true;
        state.address = 0x81c60000U + databaseOffset;
        state.value = databaseValue;
        return false;
    }
    uint32_t read(unsigned word)
    {
        if (gpuRegisterNeedsLease(word) && (rawInFlight || apPending || !gpuAccessReady())) {
            accessDenied = word + 1;
            return UINT32_MAX;
        }
        if (activeExec && activeExec->phase < 30 && gpuRegisterNeedsLease(word))
            gpuCheckpoint(activeExec->phase, 1, 0x3d00000 + word * 4);
        if (word >= 0xdc00 && word < (0x37000 + 0x68000) / 4) return gmu.read(word * 4 - 0x37000);
        if (word < 0xdc00) return gpu.read(word * 4);
        return 0xffffffffU;
    }
    void write(unsigned word, uint32_t value)
    {
        if (gpuRegisterNeedsLease(word) && (rawInFlight || apPending || !gpuAccessReady())) {
            accessDenied = word + 1;
            return;
        }
        if (activeExec && activeExec->phase < 30 &&
            (gpuRegisterNeedsLease(word) || (rawInFlight && word == gmuBootDoorbell)))
            gpuCheckpoint(activeExec->phase, 2, 0x3d00000 + word * 4, value);
        if (rawInFlight && word == gmuBootDoorbell) gmu.notify(word * 4 - 0x37000, value);
        else if (word >= 0xdc00 && word < (0x37000 + 0x68000) / 4) gmu.write(word * 4 - 0x37000, value);
        else if (word < 0xdc00) gpu.write(word * 4, value);
        if (rawInFlight && word == gmuBootDoorbell && activeExec)
            gpuCheckpoint(activeExec->phase, 9, 0x3d00000 + word * 4, value);
    }
    uint32_t hfiRead(unsigned index) { uint32_t value = hfi[index]; fence(); return value; }
    void hfiWrite(unsigned index, uint32_t value)
    {
        if (rawInFlight && index == 17 && activeExec)
            gpuCheckpoint(activeExec->phase, 8, bootInput.hfiAddress + index * 4, value);
        hfi[index] = value;
        fence();
    }
    void fence() { __asm__ volatile("dmb osh" ::: "memory"); }
    uint64_t ticks() { uint64_t value; __asm__ volatile("isb\n\tmrs %0, cntpct_el0" : "=r"(value)); return value; }
    uint64_t frequency() { uint64_t value; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(value)); return value; }
    void delay() { IOSleep(1); }
    void capture(FairladyGmuBootReport &state)
    {
        state.bootMark = read(0x1c400 + 0xff7);
        state.aoStatus = read(gmuBootAoStatus);
        state.smmuFsr = smmu.read(context + 0x58);
        state.globalFsr = smmu.read(0x48);
        const uint32_t high = smmu.read(context + 0x64);
        const uint32_t low = smmu.read(context + 0x60);
        state.smmuFar = (uint64_t(high) << 32) | low;
        state.smmuSyndrome = smmu.read(context + 0x68);
        state.captured = 1;
    }
    bool pollingSafe()
    {
        const uint32_t type = gic.read(4), first = gic.read(0x10c), second = gic.read(0x128);
        return type != 0xffffffffU && ((type & 31U) + 1) * 32 > 337 &&
            first != 0xffffffffU && second != 0xffffffffU && !(first & (1U << 16)) && !(second & 0x31000U);
    }
};
static Port bootPort;
}

IOReturn FairladyGmuBoot(const FairladyGmuMemoryReport &memory,
    const FairladyGmuClockReport &clock, uint32_t hfiVersion, FairladyGmuBootReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    Port &port = bootPort;
    if (!FairladyGmuGetHfi(memory, &port.hfi) || !FairladyGmuGetVrb(memory, &port.vrb))
        { report->result = 71; return kIOReturnNotReady; }
    if (!port.gmu.map(0x03d37000, 0x68000) || !port.gpu.map(0x03d00000, 0x40000) ||
        !port.gic.map(0x17000000, 0x10000) || !port.smmu.map(0x03da0000, 0x40000) ||
        !port.database.map(0x81c60000, 0x20000))
        { report->result = 70; return kIOReturnVMError; }
    if ((memory.translation.context & 4095U) || memory.translation.context < 0x20000 ||
        memory.translation.context > 0x40000 - 4096) { report->result = 71; return kIOReturnNotReady; }
    port.context = unsigned(memory.translation.context);
    const FairladyGmuBootInput input = {memory.hfi.hfiAddress, memory.hfi.logAddress, memory.hfi.vrbAddress, hfiVersion,
        clock.phase == 8 && !clock.result && clock.lock == 1 && clock.reset == 1,
        !memory.status && memory.translation.attached && memory.hfiConfigured &&
        memory.translation.tested == memory.translation.total && memory.translation.total == memory.plan.bytes / 4096 &&
        memory.translation.executeTotal != 0 && memory.translation.executeTested == memory.translation.executeTotal,
        memory.hostUncached == 1, FairladyGmuServicesReady(memory) && FairladyGpuSecureReady(), true, true, false};
    if (!input.startEnabled) { report->result = 94; return kIOReturnNotReady; }
    bootInput = input;
    return gmuBootSequence(port, input, report) ? kIOReturnError : kIOReturnSuccess;
}

IOReturn FairladyGmuPoll(FairladyGmuBootReport *report)
{
    if (!report) return kIOReturnBadArgument;
    if (!FairladyGpuSecureReady()) {
        report->phase = 15;
        gmuBootFail(bootPort, *report, 118);
        return kIOReturnNotReady;
    }
    if (bootPort.smmu.read(bootPort.context + 0x58) & 0xc00001feU) {
        report->phase = 13;
        gmuBootFail(bootPort, *report, 77);
        return kIOReturnError;
    }
    return gmuBootPoll(bootPort, bootInput, *report) ? kIOReturnError : kIOReturnSuccess;
}

IOReturn FairladyGpuExecute(FairladyGmuBootReport *boot, FairladyGpuExecReport *report)
{
    if (!report) return kIOReturnBadArgument;
    *report = {};
    if (!boot || bootInput.hostRing || !FairladyGpuSecureReady() ||
        FairladyGpuSecureBindings() != 1 || !gmuBootReadyForGpu(bootInput, *boot)) {
        report->phase = 20;
        report->result = 100;
        return kIOReturnNotReady;
    }
    bootPort.activeBoot = boot;
    bootPort.activeExec = report;
    const int result = gpuExecSequence(bootPort, bootPort.gpuMemory, report);
    return result ? kIOReturnError : kIOReturnSuccess;
}

bool FairladyGpuCheck(FairladyGpuExecReport *report)
{
    if (!report || report->result || report->quarantined ||
        (report->phase != 30 && report->phase != 31 && report->phase != 32 &&
         report->phase != 34 && report->phase != 35 && report->phase != 36)) return false;
    if (bootPort.gpuHealth()) return true;
    report->phase = 33;
    gpuCheckpoint(33);
    gpuExecFail(bootPort, *report, 111);
    return false;
}

IOReturn FairladyGpuSubmitNext(FairladyGmuBootReport *boot, FairladyGpuExecReport *report)
{
    if (!boot || !report) return kIOReturnBadArgument;
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&bootPort.submitBusy, &expected, 1U, false,
        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return kIOReturnBusy;
    IOReturn status = kIOReturnNotReady;
    if (bootPort.activeBoot == boot && !bootInput.hostRing && !boot->result && boot->phase == 12 &&
        !bootPort.rawInFlight && !bootPort.apPending && !bootPort.apStarted &&
        FairladyGpuSecureReady() && FairladyGpuSecureBindings() == 1) {
        FairladyGpuExecReport *previous = bootPort.activeExec;
        bootPort.activeExec = report;
        status = gpuSubmitStep(bootPort, bootPort.gpuMemory, *report) ? kIOReturnError : kIOReturnSuccess;
        bootPort.activeExec = previous;
    }
    __atomic_store_n(&bootPort.submitBusy, 0U, __ATOMIC_RELEASE);
    return status;
}

IOReturn FairladyGpuBlitNext(FairladyGmuBootReport *boot, FairladyGpuExecReport *report)
{
    if (!boot || !report) return kIOReturnBadArgument;
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&bootPort.submitBusy, &expected, 1U, false,
        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return kIOReturnBusy;
    IOReturn status = kIOReturnNotReady;
    if (bootPort.activeBoot == boot && !bootInput.hostRing && !boot->result && boot->phase == 12 &&
        !bootPort.rawInFlight && !bootPort.apPending && !bootPort.apStarted &&
        FairladyGpuSecureReady() && FairladyGpuSecureBindings() == 1 &&
        boot->context.count == 3 && boot->context.gmemKiB == 18432) {
        FairladyGpuExecReport *previous = bootPort.activeExec;
        bootPort.activeExec = report;
        status = gpuBlitStep(bootPort, bootPort.gpuMemory, *report) ? kIOReturnError : kIOReturnSuccess;
        bootPort.activeExec = previous;
    }
    __atomic_store_n(&bootPort.submitBusy, 0U, __ATOMIC_RELEASE);
    return status;
}

IOReturn FairladyGpuVmTest(FairladyGmuBootReport *boot, FairladyGpuExecReport *report)
{
    if (!boot || !report) return kIOReturnBadArgument;
    if (report->vmVerified) return kIOReturnSuccess;
    if (report->vmStage || report->result || report->quarantined) return kIOReturnNotReady;
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&bootPort.submitBusy, &expected, 1U, false,
        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return kIOReturnBusy;
    report->vmStage = 1;
    int failure = 0;
    uint32_t handles[2] = {};
    FairladyGpuBootMemory views[2] = {};
    FairladyGpuExecReport draw = *report;
    FairladyGpuExecReport *previous = bootPort.activeExec;
    bootPort.activeExec = &draw;
    if (bootPort.activeBoot != boot || bootInput.hostRing || boot->result || boot->phase != 12 ||
        bootPort.rawInFlight || bootPort.apPending || bootPort.apStarted || report->phase != 36 ||
        !report->blitVerified || report->blitPending || !FairladyGpuSecureReady() ||
        FairladyGpuSecureBindings() != 1 || boot->context.count != 3 || boot->context.gmemKiB != 18432 ||
        !bootPort.gpuIdle() || !gpuBlitLedgerValid(bootPort.gpuMemory, gpuBlitRounds)) failure = 191;
    if (!failure) {
        report->vmStage = 2;
        for (unsigned index = 0; index < 2 && !failure; index++) {
            handles[index] = FairladyGpuBoAllocate(4);
            if (!handles[index] || !FairladyGpuBoView(handles[index], &views[index], &report->vmPhysical[index])) failure = 192;
        }
        if (!failure && report->vmPhysical[0] == report->vmPhysical[1]) failure = 192;
    }
    for (unsigned index = 0; index < 2 && !failure; index++) {
        report->vmStage = index ? 6 : 3;
        failure = FairladyGpuBoMap(handles[index], true);
        if (failure) break;
        if (!FairladyGpuBoReference(handles[index], true)) { failure = 193; break; }
        report->vmPending = 1;
        report->vmStage = index ? 7 : 4;
        bootPort.activeDrawMemory = &views[index];
        draw = *report;
        draw.phase = 32;
        draw.blitRound = draw.blitExpected = draw.blitObserved = draw.blitFence = 0;
        draw.blitPending = draw.blitVerified = draw.blitPart = 0;
        for (unsigned round = 0; round < gpuBlitRounds && !failure; round++) {
            failure = gpuBlitStep(bootPort, views[index], draw);
            report->vmRound += failure == 0;
        }
        bootPort.activeDrawMemory = nullptr;
        if (failure) break;
        bootPort.fence();
        if (!bootPort.gpuIdle() || !gpuBlitLedgerValid(views[index], gpuBlitRounds) ||
            (index && !gpuBlitLedgerValid(views[0], gpuBlitRounds)) ||
            !gpuBlitLedgerValid(bootPort.gpuMemory, gpuBlitRounds)) { failure = 194; break; }
        for (unsigned buffer = 0; buffer < 2; buffer++)
            for (unsigned word = 3072; word < 4096; word++)
                if (views[buffer].ring.host[word]) failure = 194;
        if (failure) break;
        report->vmPending = 0;
        if (!FairladyGpuBoReference(handles[index], false)) { failure = 193; break; }
        report->vmStage = index ? 8 : 5;
        failure = FairladyGpuBoMap(handles[index], false);
    }
    if (!failure) {
        report->vmStage = 9;
        if (!FairladyGpuBoFree(handles[0]) || !FairladyGpuBoFree(handles[1]) ||
            !FairladyGpuVmReleased()) failure = 195;
    }
    bootPort.activeDrawMemory = nullptr;
    if (failure) {
        report->vmResult = failure;
        report->result = failure;
        report->quarantined = 1;
        if (draw.fault.kind) report->fault = draw.fault;
        if (draw.asyncFault.kind) report->asyncFault = draw.asyncFault;
    } else {
        report->vmStage = 10;
        report->vmVerified = 1;
    }
    bootPort.activeExec = previous;
    __atomic_store_n(&bootPort.submitBusy, 0U, __ATOMIC_RELEASE);
    return failure ? kIOReturnError : kIOReturnSuccess;
}

#include "GpuPresent.h"

namespace {
static FairladyGpuExecReport userExecution;
static FairladyGpuUserStatus userStatus;
static uint32_t userReady, userPoisoned, userStamp, scanoutClaimed, displayStamp, scanoutOwned;
static bool nativeOwned, nativeContextReady;

struct UserPort {
    bool healthy()
    {
        if (bootPort.commandPool.arena.host && !gpuCommandPoolValid(bootPort.commandPool)) {
            bootPort.commandPool.poisoned = 1; userStatus.detail = 230;
            return false;
        }
        return __atomic_load_n(&userReady, __ATOMIC_ACQUIRE) &&
            !__atomic_load_n(&userPoisoned, __ATOMIC_ACQUIRE) && FairladyGpuVmHealthy() && !bootPort.rawInFlight && bootPort.activeBoot &&
            !bootPort.activeBoot->result && !bootPort.apPending && !bootPort.apStarted &&
            bootPort.gpuHealth() && bootPort.gpuIdle();
    }
    uint32_t allocate() { return FairladyGpuBoAllocate(4); }
    IOReturn commandCreate(const FgpuCommandCreate &request, uint32_t *storage)
    {
        auto &pool = bootPort.commandPool;
        if (!pool.arena.host) {
            FairladyGpuBuffer arena = {};
            if (!FairladyGpuCommandArena(&arena) || !gpuCommandPoolInitialize(bootPort, pool, arena, gpuVmAddress)) {
                pool.poisoned = 1; userStatus.detail = 230; return kIOReturnError;
            }
        }
        const IOReturn status = gpuCommandPublish(bootPort, pool, request, storage);
        if (status == kIOReturnError) userStatus.detail = 230;
        return status;
    }
    bool commandFree(uint32_t storage) { return gpuCommandFree(bootPort, bootPort.commandPool, storage); }
    bool commandReference(uint32_t storage, bool acquire) { return gpuCommandReference(bootPort.commandPool, storage, acquire); }
    IOReturn resourceCreate(const FgpuResourceCreate &request, uint32_t *handle)
    {
        bootPort.fence();
        const IOReturn status = FairladyGpuResourceCreate(request, handle);
        bootPort.fence();
        return status;
    }
    uint64_t resourceAddress(uint32_t handle)
    {
        FairladyGpuBootMemory memory = {};
        return FairladyGpuResourceView(handle, &memory) ? memory.ring.address : 0;
    }
    bool resourceCpuMap(uint32_t handle, bool map, FgpuCpuMapping *output)
    { return FairladyGpuResourceCpuMap(handle, map, output); }
    IOReturn programCreate(uint32_t handle, const FgpuLayout &layout, const FgpuFrame &frame, uint32_t *storages)
    {
        auto &pool = bootPort.commandPool;
        if (!pool.arena.host) {
            FairladyGpuBuffer arena = {};
            if (!FairladyGpuCommandArena(&arena) || !gpuCommandPoolInitialize(bootPort, pool, arena, gpuVmAddress))
                return kIOReturnError;
        }
        const uint64_t target = resourceAddress(handle);
        if (!target || !gpuCommandPoolValid(pool) || !fgpuFrameValid(&layout, &frame)) return kIOReturnError;
        unsigned available = 0;
        for (const auto &slot : pool.slots) available += !slot.id;
        if (available < frame.count || pool.nextId > UINT32_MAX - frame.count) return kIOReturnNoResources;
        for (unsigned index = 0; index < frame.count; index++) {
            const IOReturn status = gpuCommandPublishRect(bootPort, pool, layout, frame.rects[index], target, &storages[index]);
            if (status) { pool.poisoned = 1; return status; }
        }
        return kIOReturnSuccess;
    }
    bool programReference(const uint32_t *storages, unsigned count, bool acquire)
    {
        auto &pool = bootPort.commandPool;
        if (!gpuCommandPoolValid(pool) || !count || count > 4) return false;
        for (unsigned index = 0; index < count; index++) {
            const auto *slot = gpuCommandStorage(pool, storages[index]);
            if (!slot || (acquire ? slot->references == UINT32_MAX : !slot->references)) return false;
            for (unsigned previous = 0; previous < index; previous++) if (storages[previous] == storages[index]) return false;
        }
        for (unsigned index = 0; index < count; index++)
            if (!gpuCommandReference(pool, storages[index], acquire)) return false;
        return true;
    }
    bool programFree(const uint32_t *storages, unsigned count)
    {
        auto &pool = bootPort.commandPool;
        if (!gpuCommandPoolValid(pool) || !count || count > 4) return false;
        for (unsigned index = 0; index < count; index++) {
            const auto *slot = gpuCommandStorage(pool, storages[index]);
            if (!slot || slot->references) return false;
            for (unsigned previous = 0; previous < index; previous++) if (storages[previous] == storages[index]) return false;
        }
        for (unsigned index = 0; index < count; index++) if (!gpuCommandFree(bootPort, pool, storages[index])) return false;
        return true;
    }
    IOReturn render(uint32_t handle, const FgpuLayout &layout, const FgpuFrame &previous, const FgpuFrame &frame,
        const uint32_t *storages, uint32_t previousStamp, uint32_t *stamp)
    {
        if (userStamp >= 65535) return kIOReturnNoResources;
        FairladyGpuBootMemory memory = {};
        if (!FairladyGpuResourceView(handle, &memory)) return kIOReturnNotReady;
        FairladyGpuRender render = {};
        render.layout = layout; render.frame = frame; render.pool = &bootPort.commandPool;
        render.target = memory.ring.address;
        render.stamp = 0x47330000U | ++userStamp; render.fence = memory.memptrs.address;
        for (unsigned index = 0; index < frame.count; index++) render.storages[index] = storages[index];
        struct RenderSurface {
            uint32_t handle;
            bool check(const FgpuFrame &expected, uint32_t fence) { return FairladyGpuResourceLedger(handle, expected, fence); }
        } surface = {handle};
        bootPort.idleReason = 0; bootPort.idleAo = UINT32_MAX;
        bootPort.activeDrawMemory = &memory; bootPort.activeRender = &render;
        const int result = gpuRenderStep(bootPort, surface, memory, userExecution, render, previous, previousStamp);
        userStatus.idleReason = bootPort.idleReason; userStatus.idleAo = bootPort.idleAo;
        userStatus.observedFence = memory.memptrs.host[0];
        bootPort.activeRender = nullptr; bootPort.activeDrawMemory = nullptr;
        if (result) { userStatus.detail = unsigned(result); return kIOReturnError; }
        *stamp = render.stamp; return kIOReturnSuccess;
    }
    bool sourceCommit(uint32_t handle) { return FairladyGpuSourceCommit(handle); }
    IOReturn compose(uint32_t handle, const FgpuCompose &scene, uint32_t *storages, uint32_t *stamp)
    {
        if (userStamp >= 65535) return kIOReturnNoResources;
        FairladyGpuBootMemory memory = {};
        FairladyGpuCompose compose = {};
        if (!FairladyGpuResourceView(handle, &memory) || !FairladyGpuCompositionDescribe(handle, &compose.destination))
            return kIOReturnNotReady;
        auto &pool = bootPort.commandPool;
        if (!pool.arena.host) {
            FairladyGpuBuffer arena = {};
            if (!FairladyGpuCommandArena(&arena) || !gpuCommandPoolInitialize(bootPort, pool, arena, gpuVmAddress)) return kIOReturnError;
        }
        if (!gpuCommandPoolValid(pool) || !FairladyGpuCompositionSources(scene)) return kIOReturnError;
        compose.scene = scene; compose.target = memory.ring.address; compose.fence = memory.memptrs.address;
        compose.stamp = 0x47330000U | ++userStamp; compose.pool = &pool;
        for (unsigned index = 0; index < scene.count; index++) {
            FairladyGpuBootMemory source = {};
            if (!FairladyGpuResourceView(scene.layers[index].source, &source) ||
                !FairladyGpuCompositionDescribe(scene.layers[index].source, &compose.sources[index])) return kIOReturnError;
            compose.sourceAddresses[index] = source.ring.address;
            const IOReturn status = gpuCommandPublishCompose(bootPort, pool, compose.destination, compose.sources[index],
                compose.target, source.ring.address, scene.layers[index], &storages[index]);
            if (status) return status;
            compose.storages[index] = storages[index];
            if (!gpuCommandReference(pool, storages[index], true)) return kIOReturnError;
        }
        struct CompositionSurface {
            uint32_t handle, previousStamp, stamp;
            const FgpuCompose *scene;
            bool prepare()
            {
                const FgpuFrame previous = {};
                return FairladyGpuCompositionSources(*scene) && FairladyGpuResourceLedger(handle, previous, previousStamp);
            }
            bool complete() { return FairladyGpuCompositionAccept(handle, *scene, stamp); }
        } surface = {handle, uint32_t(scene.priorFence), compose.stamp, &scene};
        bootPort.idleReason = 0; bootPort.idleAo = UINT32_MAX;
        bootPort.activeDrawMemory = &memory; bootPort.activeCompose = &compose;
        const int result = gpuComposeStep(bootPort, surface, memory, userExecution, compose);
        userStatus.idleReason = bootPort.idleReason; userStatus.idleAo = bootPort.idleAo;
        userStatus.observedFence = memory.memptrs.host[0];
        bootPort.activeCompose = nullptr; bootPort.activeDrawMemory = nullptr;
        if (result) { userStatus.detail = unsigned(result); return kIOReturnError; }
        *stamp = compose.stamp; return kIOReturnSuccess;
    }
    bool resourceCompleted(uint32_t handle, const FgpuFrame &frame, uint32_t stamp)
    {
        bootPort.fence();
        const bool completed = FairladyGpuResourceLedger(handle, frame, stamp) && gpuBlitLedgerValid(bootPort.gpuMemory, gpuBlitRounds);
        if (!completed) userStatus.detail = 246;
        return completed;
    }
    bool resourceRead(uint32_t handle, const FgpuFrame &frame, uint32_t stamp, unsigned offset, unsigned count, FgpuPixels *output)
    {
        bootPort.fence();
        const bool read = FairladyGpuResourceRead(handle, frame, stamp, offset, count, output->pixels);
        if (!read) userStatus.detail = 247;
        return read;
    }
    IOReturn resourcePresent(uint32_t handle, const FgpuFrame &frame, uint32_t stamp, unsigned tile)
    {
        FgpuPixels snapshot;
        bootPort.fence();
        if (!FairladyGpuResourceSnapshot(handle, frame, stamp, snapshot.pixels)) {
            userStatus.detail = 248; return kIOReturnError;
        }
        return FairladyGpuPresentResourceCopy(tile, snapshot.pixels, stamp);
    }
    IOReturn importBuffer(const FgpuImport &request, uint32_t *handle)
    {
        return FairladyGpuBoImport(request, handle);
    }
    struct Surface {
        uint32_t handle;
        bool prepare(uint32_t color, uint32_t stamp)
        {
            return FairladyGpuSurfaceSync(handle) && FairladyGpuSurfaceLedger(handle, color, stamp);
        }
        bool complete(uint32_t color, uint32_t stamp) { return prepare(color, stamp); }
    };
    bool release(uint32_t handle) { return FairladyGpuBoFree(handle); }
    bool reference(uint32_t handle, bool acquire) { return FairladyGpuBoReference(handle, acquire); }
    int map(uint32_t handle, bool attach)
    {
        const int result = FairladyGpuBoMap(handle, attach);
        if (result) userStatus.detail = unsigned(result);
        return result;
    }
    IOReturn fill(uint32_t handle, uint32_t oldColor, uint32_t oldStamp, uint32_t color, uint32_t *stamp)
    {
        if (userStamp >= 65535) return kIOReturnNoResources;
        FairladyGpuBootMemory memory = {};
        uint64_t physical = 0;
        if (!FairladyGpuBoView(handle, &memory, &physical)) return kIOReturnNotReady;
        FairladyGpuFill fill = {color, 0x47330000U | ++userStamp, 0, 0};
        bootPort.activeDrawMemory = &memory;
        bootPort.activeFill = &fill;
        Surface surface = {handle};
        const int result = FairladyGpuBoImported(handle) ?
            gpuSurfaceFillStep(bootPort, surface, memory, userExecution, fill, oldColor, oldStamp) :
            gpuFillStep(bootPort, memory, userExecution, fill, oldColor, oldStamp);
        bootPort.activeFill = nullptr;
        bootPort.activeDrawMemory = nullptr;
        if (result) { userStatus.detail = unsigned(result); return kIOReturnError; }
        *stamp = fill.stamp;
        return kIOReturnSuccess;
    }
    IOReturn indirect(uint32_t handle, uint32_t oldColor, uint32_t oldStamp, uint32_t color, uint32_t *stamp)
    {
        if (userStamp >= 65535) return kIOReturnNoResources;
        FairladyGpuBootMemory memory = {};
        uint64_t physical = 0;
        if (!FairladyGpuBoImported(handle) || !FairladyGpuBoView(handle, &memory, &physical)) return kIOReturnNotReady;
        FairladyGpuFill fill = {color, 0x47330000U | ++userStamp, 0, 0};
        FairladyGpuIndirect indirect = {};
        bootPort.idleReason = 0; bootPort.idleAo = UINT32_MAX;
        bootPort.activeDrawMemory = &memory;
        bootPort.activeFill = &fill;
        bootPort.activeIndirect = &indirect;
        Surface surface = {handle};
        const int result = gpuIndirectStep(bootPort, surface, memory, userExecution, fill, indirect, oldColor, oldStamp);
        userStatus.idleReason = bootPort.idleReason;
        userStatus.idleAo = bootPort.idleAo;
        userStatus.observedFence = memory.memptrs.host[0];
        bootPort.activeIndirect = nullptr;
        bootPort.activeFill = nullptr;
        bootPort.activeDrawMemory = nullptr;
        if (result) { userStatus.detail = unsigned(result); return kIOReturnError; }
        *stamp = fill.stamp;
        return kIOReturnSuccess;
    }
    bool completed(uint32_t handle, uint32_t color, uint32_t stamp)
    {
        bootPort.fence();
        return FairladyGpuBoImported(handle) && FairladyGpuSurfaceSync(handle) &&
            FairladyGpuSurfaceLedger(handle, color, stamp) &&
            gpuBlitLedgerValid(bootPort.gpuMemory, gpuBlitRounds);
    }
    IOReturn batch(uint32_t handle, const FgpuPattern &oldPattern, uint32_t oldStamp,
        const FgpuPattern &pattern, const FgpuCommandCreate *const *definitions, const uint32_t *storages, uint32_t *stamp)
    {
        if (userStamp >= 65535) return kIOReturnNoResources;
        FairladyGpuBootMemory memory = {};
        uint64_t physical = 0;
        if (!fgpuPatternValid(&pattern) || !FairladyGpuBoImported(handle) ||
            !FairladyGpuBoView(handle, &memory, &physical)) return kIOReturnNotReady;
        FairladyGpuBatch batch = {}; batch.pattern = pattern; batch.pool = &bootPort.commandPool;
        FairladyGpuFill fill = {pattern.colors[pattern.parts - 1], 0x47330000U | ++userStamp, 0, 0};
        for (unsigned part = 0; part < pattern.parts; part++) {
            batch.storages[part] = storages[part];
            for (unsigned index = 0; index < FGPU_IB_WORDS; index++) batch.words[part][index] = definitions[part]->commands[index];
            batch.words[part][26] = uint32_t(memory.ring.address); batch.words[part][27] = uint32_t(memory.ring.address >> 32);
            batch.words[part][40] = uint32_t(memory.memptrs.address); batch.words[part][41] = uint32_t(memory.memptrs.address >> 32);
            batch.words[part][42] = fill.stamp;
        }
        struct BatchSurface {
            uint32_t handle;
            bool prepare(const FgpuPattern &expected, uint32_t fence)
            {
                return FairladyGpuSurfaceSync(handle) && FairladyGpuSurfacePatternLedger(handle, expected, fence);
            }
            bool complete(const FgpuPattern &expected, uint32_t fence) { return prepare(expected, fence); }
        } surface = {handle};
        bootPort.idleReason = 0; bootPort.idleAo = UINT32_MAX;
        bootPort.activeDrawMemory = &memory; bootPort.activeFill = &fill; bootPort.activeBatch = &batch;
        const int result = gpuBatchStep(bootPort, surface, memory, userExecution, fill, batch, oldPattern, oldStamp);
        userStatus.idleReason = bootPort.idleReason; userStatus.idleAo = bootPort.idleAo;
        userStatus.observedFence = memory.memptrs.host[0];
        bootPort.activeBatch = nullptr; bootPort.activeFill = nullptr; bootPort.activeDrawMemory = nullptr;
        if (result) { userStatus.detail = unsigned(result); return kIOReturnError; }
        *stamp = fill.stamp;
        return kIOReturnSuccess;
    }
    bool completedPattern(uint32_t handle, const FgpuPattern &pattern, uint32_t stamp)
    {
        bootPort.fence();
        return FairladyGpuBoImported(handle) && FairladyGpuSurfaceSync(handle) &&
            FairladyGpuSurfacePatternLedger(handle, pattern, stamp) && gpuBlitLedgerValid(bootPort.gpuMemory, gpuBlitRounds);
    }
    bool readPattern(uint32_t handle, const FgpuPattern &pattern, uint32_t stamp, FgpuPixels *output)
    {
        FairladyGpuBootMemory memory = {}; uint64_t physical = 0;
        if (!output || !FairladyGpuBoView(handle, &memory, &physical) || !completedPattern(handle, pattern, stamp)) return false;
        for (unsigned index = 0; index < FGPU_PIXELS; index++) output->pixels[index] = memory.ring.host[index];
        return true;
    }
    IOReturn presentPattern(uint32_t handle, const FgpuPattern &pattern, uint32_t stamp, unsigned tile)
    {
        FairladyGpuBootMemory memory = {}; uint64_t physical = 0;
        if (!FairladyGpuBoView(handle, &memory, &physical) || !completedPattern(handle, pattern, stamp)) return kIOReturnError;
        return FairladyGpuPresentPatternCopy(tile, memory.ring.host, &pattern, stamp);
    }
    bool read(uint32_t handle, uint32_t color, uint32_t stamp, FgpuPixels *output)
    {
        FairladyGpuBootMemory memory = {};
        uint64_t physical = 0;
        if (!output || !FairladyGpuBoView(handle, &memory, &physical)) return false;
        bootPort.fence();
        if (FairladyGpuBoImported(handle)) {
            if (!FairladyGpuSurfaceSync(handle) || !FairladyGpuSurfaceLedger(handle, color, stamp)) return false;
        } else if (!gpuFillLedger(memory, color, stamp)) return false;
        for (unsigned index = 0; index < FGPU_PIXELS; index++) output->pixels[index] = memory.ring.host[index];
        return true;
    }
    IOReturn present(uint32_t handle, uint32_t color, uint32_t stamp, unsigned tile)
    {
        FairladyGpuBootMemory memory = {};
        uint64_t physical = 0;
        if (!FairladyGpuBoImported(handle) || !FairladyGpuBoView(handle, &memory, &physical)) return kIOReturnBadArgument;
        bootPort.fence();
        if (!FairladyGpuSurfaceSync(handle) || !FairladyGpuSurfaceLedger(handle, color, stamp)) return kIOReturnError;
        return FairladyGpuPresentCopy(tile, memory.ring.host, color, stamp);
    }
    void finished() { userStatus.finished++; userStatus.stage = 5; }
};

static bool userLock()
{
    unsigned expected = 0;
    return __atomic_compare_exchange_n(&bootPort.submitBusy, &expected, 1U, false,
        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}
static void userUnlock() { __atomic_store_n(&bootPort.submitBusy, 0U, __ATOMIC_RELEASE); }
}

bool FairladyGpuUserInitialize(FairladyGmuBootReport *boot, const FairladyGpuExecReport &report)
{
    if (userReady || bootPort.activeBoot != boot || !report.vmVerified || report.result ||
        report.quarantined || !FairladyGpuVmReleased()) return false;
    userExecution = report;
    userStatus.stage = 1;
    __atomic_store_n(&userReady, 1U, __ATOMIC_RELEASE);
    return true;
}

bool FairladyGpuUserOpened()
{
    if (!userLock()) return false;
    if (scanoutClaimed || scanoutOwned) { userUnlock(); return false; }
    userStatus.opens++;
    userStatus.stage = 2;
    userUnlock();
    return true;
}

IOReturn FairladyGpuUserCall(FairladyGpuUserSession &session, unsigned method,
    const void *input, size_t inputBytes, void *output, size_t outputBytes)
{
    if (!userLock()) return kIOReturnBusy;
    if (scanoutClaimed || scanoutOwned || nativeOwned) { userUnlock(); return kIOReturnBusy; }
    FairladyGpuExecReport *previous = bootPort.activeExec;
    bootPort.activeExec = &userExecution;
    UserPort port;
    const IOReturn status = gpuUserDispatch(port, session, method, input, inputBytes, output, outputBytes);
    userStatus.calls++;
    if (!status) {
        userStatus.fills = session.fills; userStatus.reads = session.reads;
        userStatus.imports = session.imports;
        userStatus.surfaceFills = session.surfaceFills;
        userStatus.surfaceReads = session.surfaceReads;
        userStatus.presents = session.presents;
        userStatus.submits = session.submits; userStatus.waits = session.waits;
        userStatus.batchIbs = session.batchIbs;
        userStatus.commandsCreated = session.commandsCreated; userStatus.commandsFreed = session.commandsFreed;
        userStatus.gpuCommandsPublished = bootPort.commandPool.published;
        userStatus.gpuCommandIbs = bootPort.commandPool.fetched;
        userStatus.gpuCommandsFreed = bootPort.commandPool.freed;
        userStatus.composed = session.resources.composed; userStatus.composeWaits = session.resources.composeWaits;
        userStatus.cpuMaps = session.resources.cpuMaps; userStatus.residentPeak = session.resources.residentPeak;
        userStatus.resourcesCreated = session.resources.created; userStatus.resourcesFreed = session.resources.freed;
        userStatus.rendered = session.resources.submitted; userStatus.renderWaits = session.resources.waited;
        if (method == FGPU_ALLOC) userStatus.stage = 3;
        if (method == FGPU_FILL) userStatus.stage = 4;
    }
    if (session.poisoned || userExecution.result || userExecution.quarantined || bootPort.commandPool.poisoned) {
        __atomic_store_n(&userPoisoned, 1U, __ATOMIC_RELEASE);
        userStatus.poisoned = 1;
        userStatus.result = status ? status : kIOReturnError;
    }
    bootPort.activeExec = previous;
    userUnlock();
    return status;
}

IOReturn FairladyGpuUserClose(FairladyGpuUserSession &session)
{
    bool empty = true;
    for (const auto &object : session.objects) if (object.handle) empty = false;
    for (const auto &command : session.commands) if (command.handle || command.references) empty = false;
    for (const auto &resource : session.resources.objects) if (resource.handle) empty = false;
    for (const auto &program : session.resources.programs) if (program.handle || program.references) empty = false;
    if (empty) return kIOReturnSuccess;
    if (!userLock()) { __atomic_store_n(&userPoisoned, 1U, __ATOMIC_RELEASE); return kIOReturnBusy; }
    UserPort port;
    IOReturn result = kIOReturnSuccess;
    if (session.poisoned || !port.healthy()) result = kIOReturnNotReady;
    for (const auto &command : session.commands) if (!result && command.references) result = kIOReturnBusy;
    for (const auto &program : session.resources.programs) if (!result && program.references) result = kIOReturnBusy;
    for (const auto &resource : session.resources.objects)
        if (!result && resource.handle && resource.stamp != resource.waited) result = kIOReturnBusy;
    if (!result && session.mapped) {
        if (port.map(session.mapped, false)) result = kIOReturnError;
        else session.mapped = 0;
    }
    for (auto &object : session.objects) if (!result && object.handle) {
        if (port.release(object.handle)) object = {};
        else result = kIOReturnError;
    }
    for (auto &program : session.resources.programs) if (!result && program.handle) {
        if (!port.programFree(program.storages, program.frame.count)) result = kIOReturnError;
        else { program = {}; session.resources.programsFreed++; }
    }
    for (auto &resource : session.resources.objects) if (!result && resource.handle && resource.composed) {
        if ((resource.cpuMapped && !port.resourceCpuMap(resource.handle, false, nullptr)) ||
            port.map(resource.handle, false) || !port.release(resource.handle)) result = kIOReturnError;
        else { resource = {}; session.resources.freed++; }
    }
    for (auto &resource : session.resources.objects) if (!result && resource.handle) {
        if ((resource.cpuMapped && !port.resourceCpuMap(resource.handle, false, nullptr)) ||
            port.map(resource.handle, false) || !port.release(resource.handle)) result = kIOReturnError;
        else { resource = {}; session.resources.freed++; }
    }
    for (auto &command : session.commands) if (!result && command.handle) {
        if (!port.commandFree(command.storage)) result = kIOReturnError;
        else { command = {}; session.commandsFreed++; }
    }
    if (result) {
        __atomic_store_n(&userPoisoned, 1U, __ATOMIC_RELEASE);
        session.poisoned = userStatus.poisoned = 1; userStatus.result = result;
    }
    userUnlock();
    return result;
}

IOReturn FairladyGpuUserPoll()
{
    if (!__atomic_load_n(&userReady, __ATOMIC_ACQUIRE)) return kIOReturnNotReady;
    if (!userLock()) return kIOReturnBusy;
    FairladyGpuExecReport *previous = bootPort.activeExec;
    bootPort.activeExec = &userExecution;
    const bool passed = !__atomic_load_n(&userPoisoned, __ATOMIC_ACQUIRE) && bootPort.activeBoot &&
        !gmuBootPoll(bootPort, bootInput, *bootPort.activeBoot) && bootPort.gpuHealth();
    bootPort.activeExec = previous;
    if (!passed) {
        __atomic_store_n(&userPoisoned, 1U, __ATOMIC_RELEASE);
        userStatus.poisoned = 1; userStatus.result = kIOReturnError;
    }
    userUnlock();
    return passed ? kIOReturnSuccess : kIOReturnError;
}

bool FairladyGpuUserStatusGet(FairladyGpuUserStatus *status)
{
    if (!status || !__atomic_load_n(&userReady, __ATOMIC_ACQUIRE)) return false;
    if (!userLock()) return false;
    *status = userStatus;
    status->poisoned |= __atomic_load_n(&userPoisoned, __ATOMIC_ACQUIRE);
    userUnlock();
    return true;
}

bool FairladyGpuScanoutReady()
{
    if (!userLock()) return false;
    bool ready = userReady && !userPoisoned && userStatus.finished == 1 && !scanoutClaimed && !nativeOwned &&
        !userExecution.result && !userExecution.quarantined && FairladyGpuScanoutResident() && !bootPort.rawInFlight &&
        bootPort.activeBoot && !bootPort.activeBoot->result;
    if (ready) {
        ready = gpuCommandPoolValid(bootPort.commandPool);
        for (const auto &slot : bootPort.commandPool.slots) if (slot.id || slot.references) ready = false;
    }
    userUnlock();
    return ready;
}

bool FairladyGpuNativeBegin()
{
    if (!userLock()) return false;
    bool ready = userReady && !userPoisoned && !nativeOwned && !scanoutClaimed && !scanoutOwned &&
        !userStatus.finished && !userExecution.result && !userExecution.quarantined &&
        !bootPort.rawInFlight && bootPort.activeBoot && !bootPort.activeBoot->result &&
        FairladyGpuNativeAvailable() && gpuCommandPoolValid(bootPort.commandPool);
    if (ready) for (const auto &slot : bootPort.commandPool.slots) if (slot.id || slot.references) ready = false;
    if (ready) ready = FairladyGpuNativeActivate(true);
    if (ready) { nativeOwned = true; nativeContextReady = false; }
    userUnlock();
    return ready;
}

bool FairladyGpuNativeLock()
{
    if (!userLock()) return false;
    if (!nativeOwned || userPoisoned || userExecution.quarantined) { userUnlock(); return false; }
    return true;
}

void FairladyGpuNativeUnlock() { userUnlock(); }
void FairladyGpuNativePoison() { userPoisoned = userStatus.poisoned = 1; }

uint64_t FairladyGpuNativeTimestamp()
{
    if (!nativeOwned || !bootPort.gpuAccessReady()) return 0;
    for (unsigned attempt = 0; attempt < 8; attempt++) {
        const uint32_t high = bootPort.read(0x8e8), low = bootPort.read(0x8e7);
        if (high == bootPort.read(0x8e8)) return (uint64_t(high) << 32) | low;
    }
    return 0;
}

bool FairladyGpuNativeEnd()
{
    if (!FairladyGpuNativeLock()) return false;
    const bool closed = FairladyGpuNativeActivate(false);
    if (closed) nativeOwned = nativeContextReady = false;
    else FairladyGpuNativePoison();
    userUnlock();
    return closed;
}

static FairladyGpuNativeRunReport nativeRunReport;
static unsigned nativeRunReady;

static void gpuNativeExecutionReport(const FairladyGpuNativeProgram &program, unsigned phase)
{
    if (__atomic_load_n(&nativeRunReady, __ATOMIC_ACQUIRE)) return;
    nativeRunReport = {phase, bootPort.rawResult,
        bootPort.activeBoot ? bootPort.activeBoot->replyStatus : UINT32_MAX,
        bootPort.idleReason, program.fenceHost ? program.fenceHost[0] : 0,
        program.stamp, userExecution.fault.kind | (userExecution.asyncFault.kind << 8),
        bootPort.idleAo, unsigned(nativeContextReady)};
    __atomic_store_n(&nativeRunReady, 1U, __ATOMIC_RELEASE);
}

bool FairladyGpuNativeLastExecution(FairladyGpuNativeRunReport *report)
{
    if (!report || !__atomic_load_n(&nativeRunReady, __ATOMIC_ACQUIRE)) return false;
    *report = nativeRunReport;
    return true;
}

IOReturn FairladyGpuNativeExecute(FairladyGpuNativeProgram &program, bool *safe)
{
    if (!safe || !nativeOwned || userPoisoned || program.pending || !program.stamp || !program.fenceHost ||
        !program.host || !gpuNativeSealedRoot(program)) return kIOReturnBadArgument;
    *safe = true;
    bootPort.rawResult = bootPort.idleReason = 0;
    const uint64_t frequency = bootPort.frequency();
    if (frequency < 1000 || frequency > 2000000000ULL || !bootPort.activeBoot ||
        !bootPort.gpuHealth() || gmuBootSerialReady(bootPort, bootInput, *bootPort.activeBoot)) {
        gpuNativeExecutionReport(program, 1);
        return kIOReturnNotReady;
    }
    program.fenceHost[0] = 0;
    bootPort.fence();
    auto *previous = bootPort.activeExec;
    bootPort.activeExec = &userExecution;
    bootPort.activeNative = &program;
    program.pending = 1;
    uint32_t command[gpuRawMaxWords];
    IOReturn result = kIOReturnSuccess;
    unsigned phase = 9;
    if (!nativeContextReady) {
        program.contextPending = 1;
        if (!gpuNativeContextEnvelope(program, command)) result = kIOReturnBadArgument;
        else {
            *safe = false;
            if (!bootPort.gpuCommand(command, GPU_NATIVE_CONTEXT_WORDS, 131)) result = kIOReturnIOError;
            else {
                phase = 10;
                if (!bootPort.gpuIdle()) result = kIOReturnIOError;
                else {
                    nativeContextReady = true; program.contextPending = 0; *safe = true;
                }
            }
        }
    }
    if (!result) {
        phase = 2;
        if (!gpuNativeEnvelope(program, command)) {
            program.pending = 0;
            result = kIOReturnBadArgument;
        } else {
            *safe = false;
            phase = 3;
            if (!bootPort.gpuCommand(command, GPU_NATIVE_RAW_WORDS, 131)) result = kIOReturnIOError;
            else {
                phase = 4;
                if (!bootPort.gpuIdle()) result = kIOReturnIOError;
                else {
                    phase = 5;
                    const uint64_t start = bootPort.ticks();
                    while (program.fenceHost[0] != program.stamp && bootPort.ticks() - start < frequency / 5) {
                        if (!bootPort.gpuHealth()) break;
                        bootPort.delay(); bootPort.fence();
                    }
                    if (program.fenceHost[0] != program.stamp || !bootPort.gpuHealth()) result = kIOReturnTimeout;
                    else { program.pending = 0; *safe = true; }
                }
            }
        }
    }
    if (result && *safe) program.pending = program.contextPending = 0;
    if (result) gpuNativeExecutionReport(program, phase);
    bootPort.activeExec = previous; bootPort.activeNative = nullptr;
    if (result && !*safe) FairladyGpuNativePoison();
    return result;
}

IOReturn FairladyGpuScanoutBegin(unsigned bands)
{
    if (!userLock()) return kIOReturnBusy;
    UserPort port;
    if (scanoutClaimed || userStatus.finished != 1 || !FairladyGpuScanoutResident() || !port.healthy() ||
        !gpuScanoutBudget(bootPort.activeBoot->sequence, displayStamp, bootPort.commandPool.nextId, bands)) {
        userUnlock(); return kIOReturnNotReady;
    }
    if (gmuBootSerialReady(bootPort, bootInput, *bootPort.activeBoot)) {
        userUnlock(); return kIOReturnNotReady;
    }
    scanoutClaimed = 1; scanoutOwned = 1;
    return kIOReturnSuccess;
}

void FairladyGpuScanoutEnd(bool safe)
{
    if (!safe) {
        userPoisoned = userStatus.poisoned = 1;
        userStatus.result = kIOReturnError;
    }
    scanoutClaimed = 0;
    userUnlock();
}

IOReturn FairladyGpuScanoutCopy(uint32_t target, uint32_t source, const FgpuLayout &destination,
    const FgpuLayout &texture, bool *safe)
{
    if (!safe || !scanoutClaimed || !bootPort.submitBusy) return kIOReturnBadArgument;
    *safe = true;
    if (!gpuScanoutBudget(bootPort.activeBoot->sequence, displayStamp, bootPort.commandPool.nextId, 1)) return kIOReturnNoResources;
    FairladyGpuBootMemory memory = {}, input = {};
    if (!FairladyGpuScanoutView(target, &memory) || !FairladyGpuScanoutView(source, &input) ||
        !FairladyGpuScanoutLedger(target, 0) || !FairladyGpuScanoutLedger(source, 0)) return kIOReturnNotReady;
    FairladyGpuCompose compose = {};
    compose.scene.count = 1;
    compose.scene.layers[0] = {source, 0, 0, 0, 0, destination.width, destination.height, FGPU_LAYER_COPY};
    compose.destination = destination; compose.sources[0] = texture;
    compose.target = memory.ring.address; compose.sourceAddresses[0] = input.ring.address;
    compose.pool = &bootPort.commandPool; compose.stamp = ++displayStamp;
    compose.fence = memory.memptrs.address;
    auto &pool = bootPort.commandPool;
    if (gpuCommandPublishCompose(bootPort, pool, destination, texture, compose.target,
        compose.sourceAddresses[0], compose.scene.layers[0], &compose.storages[0])) return kIOReturnError;
    if (!gpuCommandReference(pool, compose.storages[0], true)) return kIOReturnError;
    struct DisplaySurface {
        uint32_t target, source, stamp;
        bool prepare() { return FairladyGpuScanoutLedger(target, 0) && FairladyGpuScanoutLedger(source, 0); }
        bool complete() { return FairladyGpuScanoutLedger(target, stamp) && FairladyGpuScanoutLedger(source, 0); }
    } surface = {target, source, compose.stamp};
    FairladyGpuExecReport *previous = bootPort.activeExec;
    bootPort.activeExec = &userExecution;
    bootPort.activeDrawMemory = &memory; bootPort.activeCompose = &compose;
    if (!FairladyGpuScanoutArm(memory.memptrs.host, compose.stamp)) {
        bootPort.activeDrawMemory = nullptr; bootPort.activeCompose = nullptr; bootPort.activeExec = previous;
        gpuCommandReference(pool, compose.storages[0], false);
        gpuCommandFree(bootPort, pool, compose.storages[0]);
        return kIOReturnNotReady;
    }
    bootPort.scanoutSubmission = true;
    *safe = false;
    const int result = gpuComposeStep(bootPort, surface, memory, userExecution, compose);
    bootPort.scanoutSubmission = false;
    bootPort.activeDrawMemory = nullptr; bootPort.activeCompose = nullptr; bootPort.activeExec = previous;
    if (result) { userStatus.detail = unsigned(result); return kIOReturnError; }
    FairladyGpuScanoutDisarm();
    *safe = true;
    if (!gpuCommandReference(pool, compose.storages[0], false) ||
        !gpuCommandFree(bootPort, pool, compose.storages[0])) { *safe = false; return kIOReturnError; }
    return kIOReturnSuccess;
}

IOReturn FairladyGpuScanoutFrame(uint32_t target, uint32_t source,
    const FairladyGpuScanoutPlan &plan, bool *safe)
{
    if (!safe || !scanoutClaimed || !bootPort.submitBusy) return kIOReturnBadArgument;
    *safe = true;
    if (!gpuScanoutBudget(bootPort.activeBoot->sequence, displayStamp, 0, 1)) return kIOReturnNoResources;
    FairladyGpuBootMemory memory = {}, input = {};
    auto &program = bootPort.scanoutProgram;
    const uint32_t previousStamp = program.completedTarget == target ? program.completedStamp : 0;
    if (!FairladyGpuScanoutView(target, &memory) || !FairladyGpuScanoutView(source, &input) ||
        !FairladyGpuScanoutLedger(target, previousStamp) || !FairladyGpuScanoutLedger(source, 0)) return kIOReturnNotReady;
    for (unsigned index = 0; index < plan.bands; index++) {
        FairladyGpuScanoutBand band = {};
        if (!gpuScanoutBand(plan, index, &band) ||
            !FairladyGpuScanoutRange(target, band.destinationOffset, band.destination, false) ||
            !FairladyGpuScanoutRange(source, band.sourceOffset, band.source, true)) return kIOReturnBadArgument;
    }
    FairladyGpuBuffer originalArena = {};
    if (!FairladyGpuCommandArena(&originalArena) ||
        originalArena.address != bootPort.gpuMemory.ring.address + 8192 ||
        originalArena.host != bootPort.gpuMemory.ring.host + 2048) return kIOReturnNotReady;
    const FairladyGpuBuffer arena = {originalArena.address - 4096, 4096, originalArena.host - 1024};
    if (!gpuScanoutPublish(bootPort, program, arena, plan, memory.ring.address, input.ring.address))
        return kIOReturnError;
    if (!FairladyGpuBoReference(target, true)) return kIOReturnError;
    if (!FairladyGpuBoReference(source, true)) {
        if (!FairladyGpuBoReference(target, false)) *safe = false;
        return kIOReturnError;
    }
    memory.memptrs.host[0] = 0; bootPort.fence();
    program.stamp = ++displayStamp; program.fence = memory.memptrs.address;
    struct FrameSurface {
        uint32_t target, source, stamp;
        bool prepare() { return FairladyGpuScanoutLedger(target, 0) && FairladyGpuScanoutLedger(source, 0); }
        bool complete() { return FairladyGpuScanoutLedger(target, stamp) && FairladyGpuScanoutLedger(source, 0); }
    } surface = {target, source, program.stamp};
    FairladyGpuExecReport *previous = bootPort.activeExec;
    bootPort.activeExec = &userExecution;
    bootPort.activeDrawMemory = &memory; bootPort.activeScanout = &program;
    if (!FairladyGpuScanoutArm(memory.memptrs.host, program.stamp)) {
        bootPort.activeDrawMemory = nullptr; bootPort.activeScanout = nullptr; bootPort.activeExec = previous;
        const bool targetReleased = FairladyGpuBoReference(target, false);
        const bool sourceReleased = FairladyGpuBoReference(source, false);
        *safe = targetReleased && sourceReleased;
        program.completedTarget = target; program.completedStamp = 0;
        return kIOReturnNotReady;
    }
    bootPort.scanoutSubmission = true; *safe = false;
    const int result = gpuScanoutStep(bootPort, surface, memory, userExecution, program);
    bootPort.scanoutSubmission = false;
    bootPort.activeDrawMemory = nullptr; bootPort.activeScanout = nullptr; bootPort.activeExec = previous;
    if (result) { userStatus.detail = unsigned(result); return kIOReturnError; }
    FairladyGpuScanoutDisarm();
    program.completedTarget = target; program.completedStamp = program.stamp;
    const bool targetReleased = FairladyGpuBoReference(target, false);
    const bool sourceReleased = FairladyGpuBoReference(source, false);
    *safe = targetReleased && sourceReleased;
    return *safe ? kIOReturnSuccess : kIOReturnError;
}

uint32_t FairladyGpuScanoutWraps()
{
    if (!__atomic_load_n(&userReady, __ATOMIC_ACQUIRE) || !bootPort.activeBoot) return 0;
    return __atomic_load_n(&bootPort.activeBoot->sequenceWraps, __ATOMIC_ACQUIRE);
}
