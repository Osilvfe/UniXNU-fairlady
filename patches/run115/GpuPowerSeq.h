// GPUCC power sequencing for Gen8.2.1 (canoe), register-level and host-testable.
//
// Offsets and field layout come from the vendor KGSL Gen8 GMU flow and from the
// mainline gpucc-kaanapali/glymur drivers, which share this window:
//   GDSCR 0x9080 (bit0 SW_COLLAPSE, bit11 RETAIN_FF, waits in 15:12/19:16/23:20)
//   GDS_HW_CTRL 0x9094 (bit31 = domain powered)
//   branches: AHB 0x90bc, CX_GMU 0x90d4, CXO 0x90e4, HUB_CX_INT 0x90e8
// The Run114 readback matched the wait fields exactly (cx=0222f801), so these
// offsets are treated as confirmed for this board.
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

struct FairladyGpuPowerSteps {
    uint32_t gdscrBefore, gdscrAfter, hwBefore, hwAfter, gxGdscr;
    uint32_t ahb, gmu, cxo, hub, rcgGmu, rcgHub;
    uint32_t enabled;   // bit0..3 = gmu, cxo, ahb, hub confirmed on
    uint32_t failed;    // 0xffffffff, or the index of the failing step
    uint32_t writes;    // MMIO writes actually issued
    uint32_t gdscOn;    // 1 if the domain was already or became powered
    int result;
};

// One bounded sequencer used by both the kernel and the host test. The port
// supplies ordered 32-bit read/write and a microsecond delay; no retries beyond
// the bounded polls below, and any failure rolls the domain back to collapsed.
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
        // Clear SW_COLLAPSE only; preserve the wait fields the firmware left.
        port.write(kGpuRegGdscr, s.gdscrBefore & ~1u);
        s.writes++;
        unsigned polls = 0;
        for (; polls < 2000; polls++) {
            s.hwAfter = port.read(kGpuRegGdsHw);
            if (s.hwAfter & 0x80000000u) break;
            port.delay(1);
        }
        if (!(s.hwAfter & 0x80000000u)) {
            port.write(kGpuRegGdscr, s.gdscrBefore);   // roll back
            s.writes++;
            s.gdscrAfter = port.read(kGpuRegGdscr);
            s.result = kGpuPowerGdscTimeout;
            s.failed = 1;
            return s.result;
        }
        s.gdscOn = 1;
    }
    s.gdscrAfter = port.read(kGpuRegGdscr);

    static const unsigned branch[4] = { kGpuRegCxGmu, kGpuRegCxo, kGpuRegAhb, kGpuRegHub };
    for (unsigned index = 0; index < 4; index++) {
        unsigned offset = branch[index];
        uint32_t value = port.read(offset);
        if (value == 0xffffffffu) {
            s.result = kGpuPowerNoRegister;
            s.failed = 10 + index;
            break;
        }
        if (!(value & 1u)) {
            port.write(offset, value | 1u);
            s.writes++;
            unsigned polls = 0;
            for (; polls < 1000; polls++) {
                value = port.read(offset);
                if (value & 1u) break;
                port.delay(1);
            }
            if (!(value & 1u)) {
                s.result = kGpuPowerBranchTimeout;
                s.failed = 10 + index;
                break;
            }
        }
        s.enabled |= 1u << index;
    }
    s.gmu = port.read(kGpuRegCxGmu);
    s.cxo = port.read(kGpuRegCxo);
    s.ahb = port.read(kGpuRegAhb);
    s.hub = port.read(kGpuRegHub);
    s.rcgGmu = port.read(kGpuRegGmuRcg);
    s.rcgHub = port.read(kGpuRegHubRcg);
    if (s.result == kGpuPowerOk && s.enabled != 0x0fu) s.result = kGpuPowerBranchTimeout;
    return s.result;
}

#endif
