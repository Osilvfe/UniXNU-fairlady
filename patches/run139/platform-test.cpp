#include <cassert>
#include <cstdint>
#include <cstdio>
#include <map>
#include <utility>
#include <vector>
#include "TouchPlatform.h"

struct Registers {
    std::map<unsigned, uint32_t> values;
    std::vector<std::pair<unsigned, uint32_t>> writes;
    unsigned waited = 0;
    bool clearUpdate = true;
    static uint32_t read(void *context, uint32_t offset)
    {
        return static_cast<Registers *>(context)->values[offset];
    }
    static void write(void *context, uint32_t offset, uint32_t value)
    {
        auto &device = *static_cast<Registers *>(context);
        device.writes.emplace_back(offset, value);
        device.values[offset] = offset == 0xa9014 && device.clearUpdate ? value & ~1U : value;
    }
    static void delay(void *context, unsigned microseconds)
    {
        static_cast<Registers *>(context)->waited += microseconds;
    }
    fairlady_spmi_io io() {return {this, read, write, delay};}
};

struct Pmic {
    std::map<unsigned, uint8_t> registers;
    std::vector<std::pair<unsigned, uint8_t>> writes;
    unsigned readOffset = 0, readBytes = 1, writeValue = 0, waited = 0, identityReads = 0;
    std::vector<uint16_t> identities;
    unsigned status = 1;
    bool readback = true;
    Pmic() {registers[4] = 0x10; registers[5] = 0x12;}
    static uint32_t read(void *context, uint32_t offset)
    {
        auto &device = *static_cast<Pmic *>(context);
        if (offset == 7 * 0x20 + 8 || offset == 7 * 0x200 + 8) return device.status;
        assert(offset == 7 * 0x20 + 0x18);
        if (device.readBytes == 2) {
            assert(device.readOffset == 4);
            unsigned index = device.identityReads++;
            if (!device.identities.empty()) {
                if (index >= device.identities.size()) index = device.identities.size() - 1;
                return device.identities[index];
            }
            return device.registers[4] | (unsigned(device.registers[5]) << 8);
        }
        return device.registers[device.readOffset];
    }
    static void write(void *context, uint32_t offset, uint32_t value)
    {
        auto &device = *static_cast<Pmic *>(context);
        if (offset == 7 * 0x20) {
            assert((value & ~0xff1U) == (1U << 27));
            device.readOffset = (value >> 4) & 255;
            device.readBytes = (value & 1U) + 1;
        } else if (offset == 7 * 0x200 + 0x10) device.writeValue = value;
        else {
            assert(offset == 7 * 0x200 && !(value & ~0xff0U));
            unsigned target = (value >> 4) & 255;
            assert(target >= 0x40 && target <= 0x46);
            device.writes.emplace_back(target, device.writeValue);
            if (device.readback) device.registers[target] = device.writeValue;
        }
    }
    static void delay(void *context, unsigned microseconds) {static_cast<Pmic *>(context)->waited += microseconds;}
    fairlady_spmi_io io() {return {this, read, write, delay};}
};

struct Rsc : Registers {
    unsigned wait, message, stride, triggers = 0;
    unsigned ignored = ~0U;
    bool complete = true;
    explicit Rsc(unsigned major) : wait(major == 2 ? 0x10 : 0x20),
        message(major == 2 ? 0x30 : 0x34), stride(major == 2 ? 20 : 24)
    {
        values[0] = major << 16; values[0xc] = (3U << 12) | (16U << 27); values[0xd00] = 0x87;
        for (unsigned index = 0; index < 3; index++) values[0xd00 + index * 0x2a0 + wait + 8] = 1;
    }
    static void write(void *context, uint32_t offset, uint32_t value)
    {
        auto &device = *static_cast<Rsc *>(context);
        device.writes.emplace_back(offset, value);
        if (offset == device.ignored) return;
        device.values[offset] = value;
        for (unsigned index = 0; index < 3; index++) {
            unsigned base = 0xd00 + index * 0x2a0;
            if (offset != base + device.wait + 4 || value != 0x1010000) continue;
            device.triggers++;
            for (unsigned command = 0; command < 3; command++)
                device.values[base + device.message + 12 + command * device.stride] = device.complete ? 0x10100 : 0;
        }
    }
    fairlady_spmi_io io() {return {this, read, write, delay};}
};

static void clockTests()
{
    Registers device;
    auto io = device.io(); unsigned select = 99;
    device.values[0x52018] = 0x80000001;
    assert(!fairlady_touch_clock(&io, &select) && !select);
    assert(device.values[0x52018] == (0x80000001U | (0x1fU << 22)) && device.values[0xa9018] == 1);
    device = {}; device.values[0xa9028] = 1;
    device.values[0xa9030 + 3 * 4] = 1;
    assert(!fairlady_touch_clock(&io, &select) && select == 3 && !device.values[0xa9014]);
    device.values[0xa9030 + 3 * 4] = 0;
    assert(fairlady_touch_clock(&io, &select) == -95);
    device = {}; device.values[0x2354c] = 0x80000000;
    assert(fairlady_touch_clock(&io, &select) == -110 && device.waited == 9999);
    device = {}; device.clearUpdate = false;
    assert(fairlady_touch_clock(&io, &select) == -110 && device.waited == 5000);
    device = {}; device.values[0x52018] = 0xffffffff;
    assert(fairlady_touch_clock(&io, &select) == -19 && device.writes.empty());
}

static void avddTests()
{
    Registers mapping, owner;
    mapping.values[7 * 4] = 0x390;
    auto map_io = mapping.io(), owner_io = owner.io();
    Pmic device; auto io = device.io(); uint32_t sample = 0;
    assert(!fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample));
    assert(device.registers[0x41] == 1 && device.registers[0x42] == 5 && device.registers[0x44] == 0x80 &&
           device.registers[0x45] == 2 && device.registers[0x40] == 1 && device.registers[0x46] == 0x80);
    assert(device.identityReads == 2);
    device = {}; device.identities = {0x1501, 0x1510, 0x1510};
    assert(!fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) && device.identityReads == 3);
    device = {}; device.identities = {0x1510, 0x1501, 0x1510, 0x1501};
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -11 && device.writes.empty());
    assert(sample == 0x0115 && device.identityReads == 4);
    device = {}; device.identities = {0x1501, 0x1501};
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -19 && device.writes.empty());
    assert(sample == 0x0115);
    device = {}; device.registers[0x41] = 0xa0;
    assert(!fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) && device.registers[0x41] == 0xa1);
    for (unsigned subtype : {1, 9}) {
        device = {}; device.registers[5] = subtype;
        device.registers[0x40] = 0xa6; device.registers[0x43] = 0x8f; device.registers[0x44] = 0x5a;
        assert(!fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample));
        assert(device.registers[0x40] == 0x91 && device.registers[0x43] == 0x80 && device.registers[0x44] == 0x5a);
        assert(device.registers[0x41] == 1 && device.registers[0x42] == 5 && device.registers[0x45] == 2);
        for (const auto &write : device.writes) assert(write.first != 0x44);
    }
    for (unsigned subtype : {2, 5, 13}) {
        device = {}; device.registers[5] = subtype;
        assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -19 && device.writes.empty());
    }
    device = {}; owner.values[7 * 4] = 1;
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -19 && device.writes.empty());
    owner.values[7 * 4] = 0; mapping.values[8 * 4] = 0x390;
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -16 && device.writes.empty());
    mapping.values[8 * 4] = 0; device.registers[4] = 0x11;
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -19 && device.writes.empty());
    device = {}; device.readback = false;
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -5 && device.writes.size() == 1);
    device = {}; device.status = 5;
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -1 && device.writes.empty());
    device = {}; device.status = 3;
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -5 && device.writes.empty());
    device = {}; device.status = 0;
    assert(fairlady_touch_avdd(&map_io, &owner_io, &io, &io, 10, &sample) == -110 && device.writes.empty());
    assert(device.waited == 1000 && !device.identityReads);
    device = {}; device.status = 5;
    assert(fairlady_touch_write8(&io, 10, 7, 0x40, 1) == -1);
    device = {}; device.status = 0;
    assert(fairlady_touch_write8(&io, 10, 7, 0x40, 1) == -110 && device.waited == 1000);
    device = {};
    assert(fairlady_touch_write8(&io, 10, 10, 0x40, 1) == -22 && device.writes.empty());
}

static void powerTests()
{
    Registers database; auto db = database.io(); uint32_t address = 0;
    database.values[4] = 0x0c0330db;
    database.values[8] = 4; database.values[12] = 1U << 16;
    database.values[144] = 0x5f42344c; database.values[148] = 0x3045; database.values[160] = 0x40900;
    assert(!fairlady_touch_vddi_address(&db, &address) && address == 0x40900 && database.writes.empty());
    database.values[160] = 0x840900;
    assert(fairlady_touch_vddi_address(&db, &address) == -71);
    database.values[160] = 0x40901;
    assert(fairlady_touch_vddi_address(&db, &address) == -71);
    database.values[8] |= 0xffff0000U;
    assert(fairlady_touch_vddi_address(&db, &address) == -71);
    uint32_t sample = 0;
    for (unsigned major : {2, 3, 4}) {
        Rsc device(major); auto io = device.io();
        assert(!fairlady_touch_vddi(&io, 0x40900, &sample) && device.triggers == 1);
        assert(device.values[0xd00] == 0x87 && !device.values[0xd00 + device.wait + 12]);
        assert(device.values[0xd00 + device.message + 4] == 0x40900);
        assert(device.values[0xd00 + device.message + 8] == 1800);
        assert(device.values[0xd00 + device.message + device.stride + 8] == 7);
        assert(device.values[0xd00 + device.message + 2 * device.stride + 8] == 1);
    }
    Rsc busy(4); auto io = busy.io();
    for (unsigned index = 0; index < 3; index++) busy.values[0xd00 + index * 0x2a0 + busy.wait] = 7;
    assert(fairlady_touch_vddi(&io, 0x40900, &sample) == -16 && busy.writes.empty());
    Rsc unknown(5); io = unknown.io();
    assert(fairlady_touch_vddi(&io, 0x40900, &sample) == -95 && unknown.writes.empty());
    Rsc ignored(4); ignored.ignored = 0xd20; io = ignored.io();
    assert(fairlady_touch_vddi(&io, 0x40900, &sample) == -5 && !ignored.triggers);
    Rsc stalled(4); stalled.complete = false; io = stalled.io();
    assert(fairlady_touch_vddi(&io, 0x40900, &sample) == -110 && stalled.waited == 100000);
    assert(fairlady_touch_vddi(&io, 0x30900, &sample) == -22);
}

int main()
{
    clockTests(); avddTests(); powerTests();
    assert(fairlady_touch_pin(0, 0x800) == 0x1844);
    assert(fairlady_touch_pin(4, 0) == 0x2c0);
    assert(fairlady_touch_pin(5, 0) == 0xc3);
    puts("PASS: Canoe clock, v8 GPIO9-only AVDD, exact L4B_E0 lookup, RSC v2/v3/v4, readback/refusal/timeouts, 15T pins");
}
