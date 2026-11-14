#pragma once
#include <stdint.h>

struct FairladyGmuHfiAck {
    uint32_t matched, data, status;
};

static inline bool gmuHfiGenericCommand(unsigned id)
{
    return id == 3 || id == 14 || id == 15;
}

static inline bool gmuHfiValueCommand(unsigned id)
{
    return id == 11 || id == 12 || id == 13;
}

static inline bool gmuHfiBootCommandAllowed(uint32_t header)
{
    const unsigned id = header & 255U, words = (header >> 8) & 255U;
    return !(header & 0x70000U) && (header >> 20) &&
        ((id == 3 && words == 160) || (id == 15 && words == 17));
}

static inline int gmuHfiDecodeAck(const uint32_t *packet, unsigned words,
    uint32_t sent, uint32_t version, FairladyGmuHfiAck *reply)
{
    *reply = {};
    const unsigned id = sent & 255U;
    const bool generic = gmuHfiGenericCommand(id), value = gmuHfiValueCommand(id);
    if (!generic && !value) return 79;
    const bool extended = value && ((version >> 16) & 0xfffU) > 4;
    if (!packet || words < (extended ? 4U : 3U) || words > 4 ||
        ((packet[0] >> 8) & 255U) != words) return 81;
    if (((packet[0] >> 16) & 15U) != 1 || (packet[0] & 255U) != id ||
        ((packet[1] ^ sent) & ~(1U << 19))) return 82;
    reply->matched = 1;
    reply->data = packet[2];
    reply->status = words == 4 ? packet[3] : 0;
    return reply->status || ((!extended || generic) && reply->data) ? 83 : 0;
}
