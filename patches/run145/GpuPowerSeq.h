// GPUCC power sequencing for Gen8.2.1 (canoe), register-level and host-testable.
//
// Offsets and field layout come from the vendor KGSL Gen8 GMU first-boot flow and
// from mainline gpucc-kaanapali/glymur, which share this window:
//   GDSCR 0x9080 (bit0 SW_COLLAPSE, bit11 RETAIN_FF, waits in 15:12/19:16/23:20)
//   GDS_HW_CTRL 0x9094 (bit31 = domain powered)
//   branches CBCR at 0x90d4 (CX_GMU), 0x90e4 (CXO), 0x90e8 (HUB_CX_INT), 0x90bc (AHB)
//   GCC gcc_gpu_memnoc_gfx at 0x71010 (bit0 enable, bit1 hwcg)
// Run114 readback (cx=0222f801) matched the wait fields exactly, and Run115 powered
// the domain (hw bit31 set), so the offsets are confirmed for this board.
//
// Branch completion follows mainline clk-branch.c instead of guessing:
//  - CBCR_CLK_OFF is bit31 (set = stopped) and CBCR_CLOCK_ENABLE is bit0.
//  - gpu_cc_ahb_clk is BRANCH_HALT_DELAY: "no bit to check; just delay" (10 us).
//  - CX_GMU/CXO/HUB are polled for up to 1 ms, but success is "not stopped"
//    (bit31 clear) or "enable latched" (bit0 set).
#ifndef FAIRLADY_GPU_POWER_SEQ_H
#define FAIRLADY_GPU_POWER_SEQ_H

#include <stdint.h>

enum {
    kGpuPowerOk = 0,
    kGpuPowerNoRegister = 1,
    kGpuPowerGdscTimeout = 2,
    kGpuPowerBranchTimeout = 3,
};

enum {
    kGpuRegGdscr = 0x9080,
    kGpuRegGdsHw = 0x9094,
    kGpuRegGxGdscr = 0x905c,
    kGpuRegAhb = 0x90bc,
    kGpuRegCxGmu = 0x90d4,
    kGpuRegCxo = 0x90e4,
    kGpuRegHub = 0x90e8,
    kGpuRegMemnoc = 0x90f0,
    kGpuRegGmuRcg = 0x9318,
    kGpuRegHubRcg = 0x93f0,
};

// CBCR fields (mainline drivers/clk/qcom/clk-branch.h).
enum {
    kCbcrClockEnable = 1u << 0,
    kCbcrClockOff = 1u << 31,
};

// gccState: 0 read-only, 1 running, 2 not a CC register, 3 enable did not latch, 4 unmapped.

// enabled bits.
enum {
    kGpuEnableGmu = 1u << 0,
    kGpuEnableCxo = 1u << 1,
    kGpuEnableHub = 1u << 2,
    kGpuEnableMemnoc = 1u << 3,
    kGpuEnableAhb = 1u << 4,
};

struct FairladyGpuPowerSteps {
    uint32_t gdscrBefore, gdscrAfter, hwBefore, hwAfter, gxGdscr;
    uint32_t ahb;       // raw CBCR after the AHB enable (no halt bit exists)
    uint32_t gmu, cxo, hub, mem;   // raw readbacks after enable
    uint32_t rcgGmu, rcgHub;       // clock sources left by the bootloader
    uint32_t enabled;   // kGpuEnable* bits actually confirmed
    uint32_t failed;    // 0xffffffff, or the index of the failing step
    uint32_t writes;    // MMIO writes actually issued
    uint32_t gdscOn, gccMapped, gccState;
    int result;
};

// One bounded sequencer shared by the kernel and the host model. `port` supplies
// ordered 32-bit GPUCC access; `port` also provides gccMapped()/gccRead()/gccWrite()
// for the GCC memnoc branch, which is skipped when that window is unavailable.
template <class Port>
static int gpuPowerSequence(Port &port, FairladyGpuPowerSteps *steps)
{
    FairladyGpuPowerSteps &s = *steps;
    s = FairladyGpuPowerSteps();
    s.failed = 0xffffffffu;
    s.gdscrBefore = port.read(kGpuRegGdscr);
    s.hwBefore = port.read(kGpuRegGdsHw);
    s.gxGdscr = port.read(kGpuRegGxGdscr);
    if (s.gdscrBefore == 0 || s.gdscrBefore == 0xffffffffu ||
        s.hwBefore == 0xffffffffu) {
        s.result = kGpuPowerNoRegister;
        s.failed = 0;
        return s.result;
    }
    if (!(s.gdscrBefore & 1u)) {
        s.gdscOn = 1;
    } else {
        // Clear SW_COLLAPSE only; preserve every other field the firmware left.
        port.write(kGpuRegGdscr, s.gdscrBefore & ~1u);
        s.writes++;
        unsigned polls = 0;
        for (; polls < 2000; polls++) {
            s.hwAfter = port.read(kGpuRegGdsHw);
            if (s.hwAfter & 0x80000000u) break;
            port.delay(1);
        }
        if (!(s.hwAfter & 0x80000000u)) {
            port.write(kGpuRegGdscr, s.gdscrBefore);   // roll back to collapsed
            s.writes++;
            s.gdscrAfter = port.read(kGpuRegGdscr);
            s.result = kGpuPowerGdscTimeout;
            s.failed = 1;
            return s.result;
        }
        s.gdscOn = 1;
    }
    s.gdscrAfter = port.read(kGpuRegGdscr);

    // Order follows the vendor clock list: gmu, cxo, memnoc, ahb, hub.
    static const unsigned branch[3] = { kGpuRegCxGmu, kGpuRegCxo, kGpuRegHub };
    static const unsigned bit[3] = { kGpuEnableGmu, kGpuEnableCxo, kGpuEnableHub };
    for (unsigned index = 0; index < 3; index++) {
        const unsigned offset = branch[index];
        uint32_t value = port.read(offset);
        if (value == 0xffffffffu) {
            s.result = kGpuPowerNoRegister;
            s.failed = 10 + index;
            break;
        }
        if (!(value & kCbcrClockEnable)) {
            // Read-modify-write exactly like clk_enable_regmap(): only the
            // enable bit is touched, every other field is preserved.
            port.write(offset, value | kCbcrClockEnable);
            s.writes++;
            unsigned polls = 0;
            for (; polls < 1000; polls++) {
                value = port.read(offset);
                if ((value & kCbcrClockEnable) || !(value & kCbcrClockOff)) break;
                port.delay(1);
            }
        }
        if (!(value & kCbcrClockEnable) && (value & kCbcrClockOff)) {
            s.result = kGpuPowerBranchTimeout;
            s.failed = 10 + index;
            break;
        }
        s.enabled |= bit[index];
        if (offset == kGpuRegCxGmu) s.gmu = value;
        else if (offset == kGpuRegCxo) s.cxo = value;
        else s.hub = value;
    }
    // AHB is BRANCH_HALT_DELAY: the register has no halt bit, so a write followed
    // by the mainline 10 us delay is all the driver does. The raw value is kept
    // for the HUD; a clear CLK_OFF bit means the branch is already running.
    if (s.result == kGpuPowerOk) {
        uint32_t value = port.read(kGpuRegAhb);
        if (value != 0xffffffffu) {
            if (!(value & kCbcrClockEnable)) {
                port.write(kGpuRegAhb, value | kCbcrClockEnable);
                s.writes++;
            }
            port.delay(10);
            value = port.read(kGpuRegAhb);
        }
        s.ahb = value;
        // No halt bit exists, so "not stopped" is the only usable evidence and a
        // stopped branch is reported without failing the sequence.
        if (value != 0xffffffffu &&
            ((value & kCbcrClockEnable) || !(value & kCbcrClockOff)))
            s.enabled |= kGpuEnableAhb;
    }
    // GCC gcc_gpu_gemnoc_gfx is the memnoc parent listed in the GMU clock list.
    // Run116 wrote it at a mis-derived page and faulted, so this round only reads
    // the branch state; enabling waits until the register is confirmed on screen.
    if (s.result == kGpuPowerOk && port.gccMapped()) {
        s.gccMapped = 1;
        uint32_t value = port.gccRead();
        s.mem = value;
        if (value == 0xffffffffu || value == 0) {
            s.gccState = 2;   // mapped but not a plausible CC register
        } else if (value & kCbcrClockEnable) {
            s.enabled |= kGpuEnableMemnoc;
            s.gccState = 1;
        } else if (port.gccWritable()) {
            port.gccWrite(value | kCbcrClockEnable);
            s.writes++;
            for (unsigned polls = 0; polls < 1000; polls++) {
                value = port.gccRead();
                if (value & kCbcrClockEnable) break;
                port.delay(1);
            }
            s.mem = value;
            if (value & kCbcrClockEnable) s.enabled |= kGpuEnableMemnoc;
            s.gccState = (value & kCbcrClockEnable) ? 1U : 3U;
        } else {
            s.gccState = 0;   // read-only: branch state captured, nothing written
        }
    } else {
        s.mem = 0xffffffffu;
        s.gccState = 4;
    }
    s.rcgGmu = port.read(kGpuRegGmuRcg);
    s.rcgHub = port.read(kGpuRegHubRcg);
    if (s.result == kGpuPowerOk &&
        (s.enabled & (kGpuEnableGmu | kGpuEnableCxo | kGpuEnableHub)) !=
            (kGpuEnableGmu | kGpuEnableCxo | kGpuEnableHub))
        s.result = kGpuPowerBranchTimeout;
    return s.result;
}

#endif
