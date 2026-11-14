// Host model of the GPUCC/GCC power sequencer: register semantics only, no hardware.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include "GpuPowerSeq.h"

// The Run116 panic was pure arithmetic: GCC page was hand-written as 0x081000.
// These are the values the DTB-backed derivation must produce.
static_assert((0x100000 + 0x71010) == 0x171010, "gcc_gpu_gemnoc_gfx absolute address");
static_assert(((0x100000 + 0x71010) & ~0xfff) == 0x171000, "page base");
static_assert(((0x100000 + 0x71010) & 0xfff) == 0x10, "in-page offset");
static_assert(0x171010 != 0x81010, "Run116 mapped the wrong page");

struct Fake {
    uint32_t reg[0x9800 / 4] = {};
    uint32_t memnoc = 0;
    bool gcc = true;
    bool writable = true;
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
        if (offset == kGpuRegAhb && ahbRefusesEnable) return;
        if (offset == stuckBranch) return;
        reg[offset / 4] = value;
    }
    void delay(unsigned) {}
    bool gccMapped() const { return gcc; }
    bool gccWritable() const { return gcc && writable; }
    uint32_t gccRead() { return gcc ? memnoc : 0xffffffffu; }
    void gccWrite(uint32_t value) { writes++; if (gcc) memnoc = value; }
};

static void reset(Fake &fake)
{
    memset(fake.reg, 0, sizeof(fake.reg));
    fake.memnoc = 0;
    fake.gcc = true;
    fake.writable = true;
    fake.writes = 0;
    fake.gdscStuck = false;
    fake.stuckBranch = 0;
    fake.ahbRefusesEnable = false;
    fake.reg[kGpuRegGdscr / 4] = 0x0222f801u;
    fake.reg[kGpuRegGdsHw / 4] = 0x2a00010au;
    fake.reg[kGpuRegAhb / 4] = 0x08000000u;     // CLK_OFF clear: already running
    fake.reg[kGpuRegGmuRcg / 4] = 0x00000001u;
    fake.reg[kGpuRegHubRcg / 4] = 0x00000003u;
}

int main()
{
    FairladyGpuPowerSteps steps;
    {   // Kernel path this round: GCC is read-only, so five writes and n=0.
        Fake fake; reset(fake); fake.writable = false;
        fake.memnoc = 0x00000001u;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.writes == 5 && steps.gdscOn == 1 && steps.gccMapped == 1);
        assert(steps.gccState == 1 && (steps.enabled & kGpuEnableMemnoc));
        assert((steps.enabled & (kGpuEnableGmu | kGpuEnableCxo | kGpuEnableHub | kGpuEnableAhb)) == 0x17u);
    }
    {   // GCC read-only with the branch stopped: state captured, nothing written.
        Fake fake; reset(fake); fake.writable = false;
        fake.memnoc = 0x80000000u;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.writes == 5 && steps.gccState == 0 && !(steps.enabled & kGpuEnableMemnoc));
        assert(steps.mem == 0x80000000u);
    }
    {   // GCC writable path (next round): a plausible CC value gets enabled.
        Fake fake; reset(fake); fake.memnoc = 0x08000000u;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.writes == 6 && steps.gccState == 1 && (steps.enabled & kGpuEnableMemnoc));
        assert(fake.memnoc == 0x08000001u);
    }
    {   // GCC reads back as zero: treated as "not a CC register", never written.
        struct ZeroGcc : Fake {
            uint32_t gccRead() { return 0; }
            void gccWrite(uint32_t) {}
        } z; reset(z);
        assert(gpuPowerSequence(z, &steps) == kGpuPowerOk);
        assert(steps.gccState == 2 && !(steps.enabled & kGpuEnableMemnoc));
    }
    {   // GCC enable written but never latches.
        struct StuckGcc : Fake {
            void gccWrite(uint32_t) {}
        } g; reset(g); g.memnoc = 0x08000000u;
        assert(gpuPowerSequence(g, &steps) == kGpuPowerOk);
        assert(steps.gccState == 3 && !(steps.enabled & kGpuEnableMemnoc));
    }
    {   // Already powered and clocked: no register writes at all.
        Fake fake; reset(fake);
        fake.reg[kGpuRegGdscr / 4] &= ~1u;
        fake.reg[kGpuRegGdsHw / 4] |= 0x80000000u;
        fake.reg[kGpuRegCxGmu / 4] = 1; fake.reg[kGpuRegCxo / 4] = 1;
        fake.reg[kGpuRegHub / 4] = 1;  fake.reg[kGpuRegAhb / 4] = 1;
        fake.memnoc = 1;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.writes == 0 && (steps.enabled & 0x1fu) == 0x1fu);
    }
    {   // AHB accepts the write but never latches bit0: not fatal (no halt bit).
        Fake fake; reset(fake); fake.ahbRefusesEnable = true;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.enabled & kGpuEnableAhb);
        assert(steps.ahb == 0x08000000u);
    }
    {   // GDSC never comes up: bounded poll, rollback, no clock writes.
        Fake fake; reset(fake); fake.gdscStuck = true;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerGdscTimeout);
        assert(steps.failed == 1 && steps.gdscOn == 0 && steps.writes == 2);
        assert(steps.gdscrAfter & 1u);
    }
    {   // HUB branch stays stopped: named as step 12, earlier bits kept.
        Fake fake; reset(fake); fake.stuckBranch = kGpuRegHub;
        fake.reg[kGpuRegHub / 4] = 0x80000000u;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerBranchTimeout);
        assert(steps.failed == 12 && steps.enabled == 0x3);
    }
    {   // GCC window unavailable: soft, sequence still ok.
        Fake fake; reset(fake); fake.gcc = false;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerOk);
        assert(steps.gccMapped == 0 && steps.gccState == 4 && steps.mem == 0xffffffffu);
    }
    {   // GPUCC window not backed by hardware: refuse before any write.
        Fake fake; reset(fake);
        fake.reg[kGpuRegGdscr / 4] = 0xffffffffu;
        assert(gpuPowerSequence(fake, &steps) == kGpuPowerNoRegister);
        assert(steps.writes == 0 && steps.failed == 0);
    }
    puts("PASS: GPUCC CX power + GCC memnoc read-only (cold, warm, AHB no-halt-bit, GDSC rollback, HUB timeout, no GCC, unbaked)");
}
