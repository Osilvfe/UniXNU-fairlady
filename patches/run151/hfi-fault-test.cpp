#define main legacy_boot_test_main
#include "hfi-boot-test.cpp"
#undef main
#include <cstring>

static std::vector<uint32_t> fault(unsigned words = 16)
{
    std::vector<uint32_t> packet(words);
    packet[0] = 0xabc00000U | (words << 8) | 150;
    packet[1] = 2; packet[2] = 7; packet[4] = 123; packet[8] = 623;
    packet[9] = (6U << 16) | 1U;
    packet[10] = 11; packet[11] = 0xdead;
    packet[12] = 12; packet[13] = 0xbeef;
    packet[14] = 30; packet[15] = 0x1234;
    return packet;
}
static void publish(Port &port, unsigned queue, unsigned start, const std::vector<uint32_t> &packet)
{
    const unsigned header = 6 + queue * 12, base = 212 + queue * 1024;
    port.hfi[header + 10] = start;
    for (unsigned index = 0; index < packet.size(); index++)
        port.hfi[base + (start + index) % 1024] = packet[index];
    port.hfi[header + 11] = (start + ((packet.size() + 3) & ~3U)) % 1024;
}
int main()
{
    FairladyGmuHfiFault report;
    auto packet = fault();
    assert(gmuHfiDecodeFault(packet.data(), packet.size(), &report) == 95);
    assert(report.error == 623 && report.version == 2 && report.context == 7 && report.timestamp == 123);
    assert(report.key == 11 && report.value == 0xdead && !report.malformed);
    assert(report.keys == ((1U << 11) | (1U << 12) | (1U << 30)));
    for (unsigned words = 0; words < 9; words++)
        assert(gmuHfiDecodeFault(packet.data(), words, &report) == 96);
    assert(gmuHfiDecodeFault(nullptr, 0, &report) == 96);
    for (unsigned length : {1U, 5U, 7U, 65535U}) {
        auto bad = packet; bad[9] = (length << 16) | 1;
        assert(gmuHfiDecodeFault(bad.data(), bad.size(), &report) == 96 && report.malformed);
    }
    auto unknown = packet;
    unknown[9] = (6U << 16) | 99;
    assert(gmuHfiDecodeFault(unknown.data(), unknown.size(), &report) == 95 && !report.key && report.sections == 1);
    for (unsigned size : {16U, 65U, 254U, 255U}) {
        for (unsigned queue : {1U, 2U}) for (unsigned start = 0; start < 1024; start += 4) {
            Port port;
            auto message = fault(size);
            publish(port, queue, start, message);
            uint32_t output[257] = {};
            output[0] = output[256] = 0xa55a;
            unsigned count = 0;
            if (size > 64) {
                assert(gmuBootReadMessage(port, queue, output + 1, &count) == -81);
                assert(port.hfi[6 + queue * 12 + 10] == start);
            }
            assert(gmuBootReadMessage(port, queue, output + 1, &count, 255) == 1 && count == size);
            assert(!memcmp(output + 1, message.data(), count * 4));
            assert(output[0] == 0xa55a && output[256] == 0xa55a);
            assert(gmuHfiDecodeFault(output + 1, count, &report) == 95);
        }
    }
    for (unsigned queue : {1U, 2U}) {
        Port port; FairladyGmuBootReport state = {};
        state.phase = 12; state.released = 1;
        port.registers[gmuBootReset] = 0;
        publish(port, queue, 1020, fault(255));
        assert(gmuBootPoll(port, input(), state) == 95);
        assert(state.fault.error == 623 && state.fault.key == 11 && state.phase == 13);
        assert(state.reset == 1 && state.captured);
    }
    Port concurrent; FairladyGmuBootReport concurrentState = {};
    concurrentState.phase = 12; concurrentState.released = 1;
    concurrent.registers[gmuBootReset] = 0;
    concurrent.registers[gmuBootAoStatus] = 1;
    publish(concurrent, 1, 0, {(1U << 16) | (3U << 8) | 131, 0x800b83, 0});
    publish(concurrent, 2, 1020, fault(255));
    assert(gmuBootPoll(concurrent, input(), concurrentState) == 95);
    assert(concurrentState.fault.error == 623 && concurrentState.reset == 1 && !concurrent.doorbells);
    Port truncated;
    publish(truncated, 1, 0, fault());
    truncated.hfi[29] = 12;
    uint32_t output[255]; unsigned count = 0;
    assert(gmuBootReadMessage(truncated, 1, output, &count, 255) == -81 && !truncated.hfi[28]);
    puts("PASS: Gen8 fixed9 context fault with packed sections, max255 words, all queue wraps, unknown keys, malformed/truncated rejection and runtime capture");
}
