// Host model of the GPUCC power sequencer: register semantics only, no hardware.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "GpuPowerSeq.h"

struct Fake {
    uint32_t reg[0x9800 / 4] = {};
    unsigned writes = 0;
    bool gdscStuck = false;
    unsigned stuckBranch = 0;
    unsigned stuckDelay = 0;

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
        if (offset == stuckBranch) { stuckDelay++; return; }
        reg[offset / 4] = value;
    }
    void delay(unsigned) {}
};

static void reset(Fake &fake)
{
    memset(fake.reg, 0, sizeof(fake.reg));
    fake.writes = 0;
    fake.gdscStuck = false;
    fake.stuckBranch = 0;
    fake.stuckDelay = 0;
    fake.reg[kGpuRegGdscr / 4] = 0x0222f801u;   // Run114 readback, CGX collapsed
    fake.reg[kGpuRegGdsHw / 4] = 0x2a00010au;
    fake.reg[kGpuRegGxGdscr / 4] = 0;
    fake.reg[kGpuRegGmuRcg / 4] = 0x00000001u;
    fake.reg[kGpuRegHubRcg / 4] = 0x00000003u;
}

int main()
{
    FairladyGpuPowerSteps steps;
    {   // Normal cold power-up: one GDSC write plus four branch writes.
        Fake fake; reset(fake);
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.writes == 5 && steps.gdscOn == 1 && steps.enabled == 0x0f);
        assert(!(steps.gdscrAfter & 1u));
        assert(steps.hwAfter & 0x80000000u);
        assert(steps.failed == 0xffffffffu);
        assert(steps.ahb == 1 && steps.gmu == 1 && steps.cxo == 1 && steps.hub == 1);
        // Wait fields from the firmware value must survive the collapse write.
        assert((steps.gdscrAfter & 0x00f0f000u) == (0x0222f801u & 0x00f0f000u));
        assert(steps.rcgGmu == 1 && steps.rcgHub == 3);
    }
    {   // Already powered: no register writes at all.
        Fake fake; reset(fake);
        fake.reg[kGpuRegGdscr / 4] &= ~1u;
        fake.reg[kGpuRegGdsHw / 4] |= 0x80000000u;
        for (unsigned offset : {kGpuRegCxGmu, kGpuRegCxo, kGpuRegAhb, kGpuRegHub})
            fake.reg[offset / 4] = 1;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.writes == 0 && steps.gdscOn == 1 && steps.enabled == 0x0f);
    }
    {   // Domain never comes up: bounded poll, then the original value is restored.
        Fake fake; reset(fake); fake.gdscStuck = true;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerGdscTimeout);
        assert(steps.failed == 1 && steps.gdscOn == 0 && steps.writes == 2);
        assert(steps.gdscrAfter & 1u);       // collapsed again
        assert(steps.enabled == 0);          // no clocks switched on
    }
    {   // AHB branch never acknowledges: earlier branches stay reported, step is named.
        Fake fake; reset(fake); fake.stuckBranch = kGpuRegAhb;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerBranchTimeout);
        assert(steps.failed == 12 && steps.enabled == 0x3 && steps.hub == 0);
    }
    {   // Window not backed by hardware: refuse before any write.
        Fake fake; reset(fake);
        fake.reg[kGpuRegGdscr / 4] = 0xffffffffu;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerNoRegister);
        assert(steps.writes == 0 && steps.failed == 0);
        reset(fake);
        fake.reg[kGpuRegGdscr / 4] = 0;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerNoRegister && steps.writes == 0);
    }
    puts("PASS: GPUCC CX power sequence (cold, warm, GDSC timeout rollback, branch timeout, unbaked window)");
}
