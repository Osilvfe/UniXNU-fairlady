#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <utility>
#include "SmmuTakeover.h"

static uint32_t fairlady_touch_sample;
using RegisterArray = std::array<uint32_t, 0x100000 / 4>;

static int preflight(const RegisterArray &registers)
{
    auto read = [&](unsigned offset) {return registers.at(offset / 4);};
@PREFLIGHT@
    return 0;
}

int main()
{
    RegisterArray registers = {};
    auto reset = [&] {
        registers.fill(0);
        registers[0x20 / 4] = 0x40000080;
        registers[0x24 / 4] = 0x60000046;
        registers[0x28 / 4] = 0x5111;
    };
    auto read = [&](unsigned offset) {return registers.at(offset / 4);};
    std::vector<std::pair<unsigned, uint32_t>> writes;
    auto write = [&](unsigned offset, uint32_t value) {writes.emplace_back(offset, value); registers.at(offset / 4) = value;};
    reset();
    assert(!preflight(registers));
    auto plan = planUfsSmmu(0x523, 0x8cb5e9000ULL, 8192, read);
    assert(!plan.error && plan.bank == 69 && !configureUfsSmmu(plan, 0x523, read, write));
    assert(read(0x1800 + plan.bank * 4) == 1 && read(0x800 + plan.slot * 4) == 0x80000523);
    writes.clear();
    assert(preflight(registers) == -16 && writes.empty());
    reset(); registers[0x800 / 4] = 0x80000523; registers[0xc00 / 4] = 1;
    assert(preflight(registers) == -16);
    reset(); registers[0x800 / 4] = 0x80010522;
    assert(preflight(registers) == -16);
    reset(); registers[0x800 / 4] = 0x80000060; registers[0xc00 / 4] = 69;
    assert(!preflight(registers));
    plan = planUfsSmmu(0x523, 0x8cb5e9000ULL, 8192, read);
    assert(!plan.error && plan.bank == 68 && !configureUfsSmmu(plan, 0x523, read, write));
    assert(read(0x800) == 0x80000060 && read(0xc00) == 69);
    reset(); registers[(128 + 69) * 4096 / 4] = 1;
    plan = planUfsSmmu(0x523, 0x8cb5e9000ULL, 8192, read);
    assert(!plan.error && plan.bank == 68);
    reset();
    assert(planUfsSmmu(0x523, 1ULL << 40, 8192, read).error);
    registers[0x20 / 4] = 0x400000ff;
    assert(preflight(registers) == -95);
    puts("PASS: actual touch preflight rejects existing/masked streams; new exclusive high-DMA mapping preserves UFS and live banks");
}
