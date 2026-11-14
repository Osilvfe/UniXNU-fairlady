#pragma once
#include <stdint.h>

struct FairladyGmuHfiAck {
    uint32_t matched, data, status;
};

static inline bool gmuHfiGenericCommand(unsigned id)
{
    return id == 3 || id == 10 || id == 14 || id == 15 || id == 30 || id == 131;
}

static inline bool gmuHfiValueCommand(unsigned id)
{
    return id == 11 || id == 12 || id == 13;
}

static inline bool gmuHfiBootCommandAllowed(uint32_t header)
{
    const unsigned id = header & 255U, words = (header >> 8) & 255U;
    return !(header & 0xf0000U) && (header >> 20) &&
        ((id == 3 && words == 160) || (id == 15 && words == 17) ||
         (id == 10 && words == 1) || (id == 11 && words == 4) || (id == 14 && words == 2));
}

static inline bool gmuHfiBootPayloadAllowed(const uint32_t *packet, unsigned words)
{
    const unsigned id = packet[0] & 255U;
    if (id == 11) return words == 4 && !packet[3] &&
        (((packet[1] == 1 || packet[1] == 16) && packet[2] == 1) ||
         (packet[1] == 29 && packet[2] <= 1));
    if (id == 14) return words == 2 && !packet[1];
    return id == 3 || id == 10 || id == 15;
}

static inline int gmuHfiDecodeAck(const uint32_t *packet, unsigned words,
    uint32_t sent, uint32_t version, FairladyGmuHfiAck *reply)
{
    *reply = {};
    const unsigned id = sent & 255U;
    const bool generic = gmuHfiGenericCommand(id), value = gmuHfiValueCommand(id);
    if (!generic && !value) return 79;
    const bool modern = value && ((version >> 16) & 0xfffU) > 4;
    if (!packet || words < (modern && id == 12 ? 4U : 3U) || words > 4 ||
        ((packet[0] >> 8) & 255U) != words) return 81;
    if (((packet[0] >> 16) & 15U) != 1 || (packet[0] & 255U) != id ||
        ((packet[1] ^ sent) & ~(1U << 19))) return 82;
    reply->matched = 1;
    reply->data = packet[2];
    reply->status = words == 4 ? packet[3] : 0;
    return reply->status || ((!modern || words == 3 || generic) && reply->data) ||
        (modern && (reply->data & 0x80000000U)) ? 83 : 0;
}
