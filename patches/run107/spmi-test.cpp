#include <array>
#include <cassert>
#include <cstdio>
#include "SpmiV8.h"
#include "upstream/Buttons.h"

struct Registers {
    std::array<uint32_t, 8192> values{};
    unsigned reads = 0, writes = 0, waits = 0;
    unsigned expectedChannel = 0, expectedOffset = 0;
    uint32_t status = 1;
    uint8_t response = 0;
    static uint32_t table(void *context, uint32_t offset)
    {
        auto registers = static_cast<Registers *>(context);
        assert(!(offset & 3) && offset / 4 < registers->values.size());
        registers->reads++;
        return registers->values[offset / 4];
    }
    static uint32_t observer(void *context, uint32_t offset)
    {
        auto registers = static_cast<Registers *>(context);
        registers->reads++;
        unsigned base = registers->expectedChannel * 0x20;
        if (offset == base + 8) return registers->status;
        assert(offset == base + 0x18 && registers->status == 1);
        return registers->response;
    }
    static void command(void *context, uint32_t offset, uint32_t value)
    {
        auto registers = static_cast<Registers *>(context);
        assert(offset == registers->expectedChannel * 0x20);
        assert(value == ((1U << 27) | (registers->expectedOffset << 4)));
        registers->writes++;
    }
    static void delay(void *context, unsigned microseconds)
    {
        assert(microseconds == 1);
        static_cast<Registers *>(context)->waits++;
    }
};

int main()
{
    Registers mapping, owner;
    fairlady_spmi_io map_io{&mapping, Registers::table, nullptr, nullptr};
    fairlady_spmi_io owner_io{&owner, Registers::table, nullptr, nullptr};
    mapping.values[0] = 0x80000013U; owner.values[0] = 1;
    mapping.values[1] = 0x80000013U;
    mapping.values[2] = 0x8000018dU;
    assert(fairlady_spmi_find(&map_io, &owner_io, 4, 0x13, 0) == 1);
    assert(fairlady_spmi_find(&map_io, &owner_io, 4, 0x18d, 0) == 2);
    assert(fairlady_spmi_find(&map_io, &owner_io, 4, 0x99, 0) == -19);
    owner.values[0] = 0;
    assert(fairlady_spmi_find(&map_io, &owner_io, 4, 0x13, 0) == -16);
    assert(fairlady_spmi_find(&map_io, &owner_io, 0, 0x13, 0) == -22);
    assert(fairlady_spmi_find(&map_io, &owner_io, 8193, 0x13, 0) == -22);
    assert(fairlady_spmi_find(&map_io, &owner_io, 4, 0x2000, 0) == -22);
    assert(fairlady_spmi_find(&map_io, &owner_io, 4, 0x13, 8) == -22);
    assert(!mapping.writes && !owner.writes);
    Registers observer;
    observer.expectedChannel = 8191; observer.expectedOffset = 255; observer.response = 0xa5;
    fairlady_spmi_io read_io{&observer, Registers::observer, Registers::command, Registers::delay};
    uint8_t output = 0;
    assert(!fairlady_spmi_read8(&read_io, 8192, 8191, 255, &output) && output == 0xa5);
    for (uint32_t status : {3U, 5U, 9U, 15U}) {
        observer.status = status; output = 0xcc;
        assert(fairlady_spmi_read8(&read_io, 8192, 8191, 255, &output) < 0 && output == 0xcc);
    }
    observer.status = 0; observer.waits = 0; output = 0xcc;
    assert(fairlady_spmi_read8(&read_io, 8192, 8191, 255, &output) == -110 && output == 0xcc && observer.waits == 1000);
    unsigned writes = observer.writes;
    assert(fairlady_spmi_read8(&read_io, 8192, -1, 255, &output) == -22);
    assert(fairlady_spmi_read8(&read_io, 8192, 8192, 255, &output) == -22);
    assert(fairlady_spmi_read8(&read_io, 8192, 8191, 256, &output) == -22);
    assert(fairlady_spmi_read8(&read_io, 8192, 8191, 255, nullptr) == -22 && observer.writes == writes);
    assert(pagani_buttons(0, 1) == 0);
    assert(pagani_buttons(0x80, 1) == 2);
    assert(pagani_buttons(0x40, 1) == 4);
    assert(pagani_buttons(0, 0) == 8);
    assert(pagani_buttons(0xc0, 0) == 14);
    pagani_button_filter filter{};
    assert(pagani_buttons_filter(&filter, 1, 2, 0) == 0);
    assert(pagani_buttons_filter(&filter, 1, 2, 31) == 0);
    assert(pagani_buttons_filter(&filter, 1, 2, 32) == 2);
    assert(pagani_buttons_filter(&filter, 1, 0, 33) == 2);
    assert(pagani_buttons_filter(&filter, 1, 0, 65) == 0);
    assert(pagani_buttons_filter(&filter, 1, 14, 66) == 0);
    assert(pagani_buttons_filter(&filter, 1, 14, 98) == 14);
    assert(pagani_buttons_filter(&filter, 0, 14, 99) == 0);
    assert(pagani_buttons_filter(&filter, 1, 14, 100) == 0);
    assert(pagani_buttons_filter(&filter, 1, 14, 132) == 14);
    assert(pagani_buttons_filter(&filter, 1, 14, 1) == 14);
    puts("PASS: v8 PPID/owner mapping, duplicate refusal, bounded observer reads, failures and key debounce/release");
}
