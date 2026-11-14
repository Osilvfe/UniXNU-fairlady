#include <cassert>
#include <cstdio>
#include "GpuHostVisibility.h"

struct Port {
    uint64_t physical = UINT64_C(0x900000000), alias = 0;
    uint32_t attribute = 0xc, faultPage = UINT32_MAX, calls = 0;
    uintptr_t base = 0x10000000;
    uint64_t translate(uintptr_t address) {
        const unsigned page = unsigned((address - base) / 4096);
        calls++;
        return page == faultPage ? 0x81 : uint64_t(attribute) << 56 | (physical + page * 4096 + alias);
    }
};

int main()
{
    for (unsigned attribute = 0; attribute < 256; attribute++) {
        Port port; port.attribute = attribute;
        FairladyGpuHostReport state = {};
        const bool expected = attribute == 0 || attribute == 1 || attribute == 4 || attribute == 8 ||
            attribute == 12 || attribute == 13 || attribute == 0x40 || attribute == 0x44;
        assert(gpuVerifyHostRange(port, port.base, port.physical, 3 * 4096, true, state) == expected);
        assert(state.kind == (expected ? 0U : 4U));
        assert(state.tested == (expected ? 3U : 0U));
        assert(port.calls == (expected ? 3U : 1U));
    }
    Port fault; fault.faultPage = 1;
    FairladyGpuHostReport state = {};
    assert(!gpuVerifyHostRange(fault, fault.base, fault.physical, 3 * 4096, true, state));
    assert(state.kind == 2 && state.tested == 1 && state.par == 0x81 && fault.calls == 2);
    const unsigned calls = fault.calls;
    assert(!gpuVerifyHostRange(fault, fault.base, fault.physical, 4096, true, state) && fault.calls == calls);
    Port alias; alias.alias = 4096; state = {};
    assert(!gpuVerifyHostRange(alias, alias.base, alias.physical, 4096, true, state));
    assert(state.kind == 3 && state.physical == state.expectedPhysical + 4096);
    Port cached; cached.attribute = 0xff; state = {};
    assert(gpuVerifyHostRange(cached, cached.base, cached.physical, 4096, false, state));
    assert(!state.kind && state.tested == 1 && !state.devicePages && !state.normalNcPages);
    for (unsigned bad = 0; bad < 6; bad++) {
        Port port; state = {};
        const uintptr_t address = bad == 0 ? 0 : bad == 1 ? port.base + 1 : port.base;
        const uint64_t physical = bad == 2 ? 0 : bad == 3 ? UINT64_C(1) << 36 : port.physical;
        const size_t bytes = bad == 4 ? 4095 : bad == 5 ? 33 * 1024 * 1024 : 4096;
        assert(!gpuVerifyHostRange(port, address, physical, bytes, true, state));
        assert(state.kind == 1 && !port.calls);
    }
    puts("PASS: live-host PAR decoder all256 attributes including XS, exact PA, translation fault, bounds, first-error latch");
}
