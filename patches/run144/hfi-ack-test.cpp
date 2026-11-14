#include <cassert>
#include <cstdio>
#include <initializer_list>
#include "GmuHfiAck.h"

int main()
{
    const uint32_t version = 0x20070001;
    FairladyGmuHfiAck reply;
    for (unsigned id : {3U, 10U, 14U, 15U, 30U, 131U, 11U, 12U, 13U}) {
        for (unsigned minor : {4U, 7U}) {
            const uint32_t sent = 0x100300 | id;
            const bool extended = gmuHfiValueCommand(id) && minor > 4;
            uint32_t packet[] = {0x10000U | (3U << 8) | id, sent, 0, 0xfafafafa};
            assert(gmuHfiDecodeAck(packet, 3, sent, 0x20000001U | (minor << 16), &reply) == (extended && id == 12 ? 81 : 0));
            packet[0] = 0x10000U | (4U << 8) | id; packet[3] = 0;
            assert(!gmuHfiDecodeAck(packet, 4, sent, 0x20000001U | (minor << 16), &reply) && reply.matched);
            packet[2] = 19200000;
            assert(gmuHfiDecodeAck(packet, 4, sent, 0x20000001U | (minor << 16), &reply) == (extended ? 0 : 83));
            packet[2] = 0xffffffffU; packet[3] = 8;
            assert(gmuHfiDecodeAck(packet, 4, sent, version, &reply) == 83 && reply.matched && reply.status == 8);
        }
    }
    const uint32_t sent = 0x10110f;
    uint32_t packet[] = {0x1030f, sent, 0, 0xfafafafaU};
    assert(!gmuHfiDecodeAck(packet, 3, sent, version, &reply) && reply.data == 0 && reply.status == 0);
    packet[0] |= 1U << 20;
    assert(!gmuHfiDecodeAck(packet, 3, sent, version, &reply));
    packet[0] &= ~(1U << 20);
    assert(!gmuHfiDecodeAck(packet, 3, sent | (1U << 19), version, &reply));
    packet[1] |= 1U << 19;
    assert(!gmuHfiDecodeAck(packet, 3, sent, version, &reply));
    packet[1] ^= 1U << 20;
    assert(gmuHfiDecodeAck(packet, 3, sent, version, &reply) == 82 && !reply.matched);
    packet[1] = sent; packet[0] = 0x10303;
    assert(gmuHfiDecodeAck(packet, 3, sent, version, &reply) == 82);
    packet[0] = 0x5030f;
    assert(gmuHfiDecodeAck(packet, 3, sent, version, &reply) == 82);
    packet[0] = 0x1040f;
    assert(gmuHfiDecodeAck(packet, 3, sent, version, &reply) == 81);
    assert(gmuHfiDecodeAck(nullptr, 0, sent, version, &reply) == 81);
    assert(gmuHfiDecodeAck(packet, 5, sent, version, &reply) == 81);
    assert(gmuHfiBootCommandAllowed(sent) && gmuHfiBootCommandAllowed(0x20a003));
    for (unsigned id : {10U, 11U, 12U, 13U, 154U})
        assert(!gmuHfiBootCommandAllowed(0x100200 | id));
    assert(gmuHfiBootCommandAllowed(0x30040b) && gmuHfiBootCommandAllowed(0x50020e));
    const uint32_t hwsched[] = {0x30040b, 1, 1, 0}, unsafe[] = {0x30040b, 2, 1, 0};
    assert(gmuHfiBootPayloadAllowed(hwsched, 4) && !gmuHfiBootPayloadAllowed(unsafe, 4));
    uint32_t sentinel[] = {0x1040b, 0x30040b, 0xffffffffU, 0};
    assert(gmuHfiDecodeAck(sentinel, 4, 0x30040b, version, &reply) == 83);
    assert(!gmuHfiBootCommandAllowed(sent | (1U << 18)));
    puts("PASS: generic3/4 vs value-v5 ACK matrix, real1030f/padding, both-sided RECORD normalization, strict header/sequence/id and startup command allowlist");
}
