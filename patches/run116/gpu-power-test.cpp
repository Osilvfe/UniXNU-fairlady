// Host model of the GPUCC/GCC power sequencer: register semantics only, no hardware.
#include <cassert>
#include <cstdio>
#include <cstring>
#include "GpuPowerSeq.h"

struct Fake {
    uint32_t reg[0x9800 / 4] = {};
    uint32_t memnoc = 0;
    bool gcc = true;
    unsigned writes = 0;
    bool gdscStuck = false;
    unsigned stuckBranch = 0;
    bool ahbRefusesEnable = false;

    uint32_t read(unsigned offset) { return reg[offset / 4]; }
    void write(unsigned offset, uint32_t value)
    {
        writes++;
        if (offset == kGpuRegGdscr) {
            reg[offset / 4] = value;
            if (!(value & 1u)) {
                if (!gdscStuck) reg[kGpuRegGdsHw / 4] |= 0x80000000u;
            } else {
                reg[kGpuRegGdsHw / 4] &= ~0x80000000u;
            }
            return;
        }
        if (offset == kGpuRegAhb && ahbRefusesEnable) return;   // write ignored
        if (offset == stuckBranch) return;                      // halt sticks
        reg[offset / 4] = value;
    }
    void delay(unsigned) {}
    bool gccMapped() const { return gcc; }
    uint32_t gccRead() { return gcc ? memnoc : 0xffffffffu; }
    void gccWrite(uint32_t value) { writes++; if (gcc) memnoc = value; }
};

static void reset(Fake &fake)
{
    memset(fake.reg, 0, sizeof(fake.reg));
    fake.memnoc = 0;
    fake.gcc = true;
    fake.writes = 0;
    fake.gdscStuck = false;
    fake.stuckBranch = 0;
    fake.ahbRefusesEnable = false;
    fake.reg[kGpuRegGdscr / 4] = 0x0222f801u;   // Run114 readback, CGX collapsed
    fake.reg[kGpuRegGdsHw / 4] = 0x2a00010au;
    fake.reg[kGpuRegAhb / 4] = 0x08000000u;     // CLK_OFF clear: already running
    fake.reg[kGpuRegGmuRcg / 4] = 0x00000001u;
    fake.reg[kGpuRegHubRcg / 4] = 0x00000003u;
}

int main()
{
    FairladyGpuPowerSteps steps;
    {   // Cold power-up: GDSC + three polled branches + AHB + GCC memnoc.
        Fake fake; reset(fake);
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.writes == 6 && steps.gdscOn == 1 && steps.gccMapped == 1);
        assert(steps.enabled == 0x1fu);
        assert(!(steps.gdscrAfter & 1u));
        assert(steps.hwAfter & 0x80000000u);
        assert(steps.failed == 0xffffffffu);
        assert((steps.gdscrAfter & 0x00f0f000u) == (0x0222f801u & 0x00f0f000u));
        // The AHB branch has no halt bit: its stale value is reported verbatim.
        assert(steps.ahb == 0x08000001u);
        assert(steps.mem == 1u);
    }
    {   // Already powered and clocked: no register writes at all.
        Fake fake; reset(fake);
        fake.reg[kGpuRegGdscr / 4] &= ~1u;
        fake.reg[kGpuRegGdsHw / 4] |= 0x80000000u;
        fake.reg[kGpuRegCxGmu / 4] = 1; fake.reg[kGpuRegCxo / 4] = 1;
        fake.reg[kGpuRegHub / 4] = 1;  fake.reg[kGpuRegAhb / 4] = 1;
        fake.memnoc = 1;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.writes == 0 && steps.enabled == 0x1fu);
    }
    {   // AHB accepts the write but never latches bit0: not fatal (no halt bit).
        Fake fake; reset(fake); fake.ahbRefusesEnable = true;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.enabled & kGpuEnableAhb);      // CLK_OFF clear counts as running
        assert(steps.ahb == 0x08000000u);
    }
    {   // AHB reads stopped and enable does not latch: still reported, not fatal.
        Fake fake; reset(fake); fake.ahbRefusesEnable = true;
        fake.reg[kGpuRegAhb / 4] = 0x80000000u;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(!(steps.enabled & kGpuEnableAhb));
        assert(steps.ahb == 0x80000000u);
    }
    {   // GDSC never comes up: bounded poll, rollback, no branch writes.
        Fake fake; reset(fake); fake.gdscStuck = true;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerGdscTimeout);
        assert(steps.failed == 1 && steps.gdscOn == 0 && steps.writes == 2);
        assert(steps.gdscrAfter & 1u);
        assert(steps.enabled == 0);
    }
    {   // HUB branch stays stopped: named as step 12, earlier bits kept.
        Fake fake; reset(fake); fake.stuckBranch = kGpuRegHub;
        fake.reg[kGpuRegHub / 4] = 0x80000000u;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerBranchTimeout);
        assert(steps.failed == 12 && steps.enabled == 0x3);
        assert(steps.ahb == 0 && steps.gccMapped == 0);   // stopped before them
    }
    {   // GCC window unavailable: soft, memnoc bit missing, sequence still ok.
        Fake fake; reset(fake); fake.gcc = false;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.gccMapped == 0 && steps.mem == 0xffffffffu);
        assert(steps.enabled == 0x17u);   // AHB still confirmed by CLK_OFF
        assert(!(steps.enabled & kGpuEnableMemnoc));
    }
    {   // GPUCC window not backed by hardware: refuse before any write.
        Fake fake; reset(fake);
        fake.reg[kGpuRegGdscr / 4] = 0xffffffffu;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerNoRegister);
        assert(steps.writes == 0 && steps.failed == 0);
        reset(fake);
        fake.reg[kGpuRegGdscr / 4] = 0;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerNoRegister && steps.writes == 0);
        reset(fake);
        fake.reg[kGpuRegCxGmu / 4] = 0xffffffffu;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerNoRegister && steps.failed == 10);
    }
    puts("PASS: GPUCC CX power + GCC memnoc (cold, warm, AHB no-halt-bit, GDSC rollback, HUB timeout, no GCC, unbaked)");
}
