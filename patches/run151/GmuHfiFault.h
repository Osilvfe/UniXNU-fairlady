#pragma once
#include <stdint.h>

struct FairladyGmuHfiFault {
    uint32_t header, version, context, timestamp, error, key, value, keys, sections, malformed;
};

static inline int gmuHfiDecodeFault(const uint32_t *packet, unsigned words,
    FairladyGmuHfiFault *report)
{
    *report = {};
    if (packet && words) report->header = packet[0];
    const unsigned fixed = 9;
    if (!packet || words < fixed || words > 255 ||
        ((packet[0] >> 8) & 255U) != words ||
        (packet[0] & 0xf0000U) || (packet[0] & 255U) != 150) {
        report->malformed = 1;
        return 96;
    }
    report->version = packet[1];
    report->context = packet[2];
    report->timestamp = packet[4];
    report->error = packet[fixed - 1];
    for (unsigned offset = fixed; offset < words;) {
        const uint32_t section = packet[offset++];
        const unsigned type = section & 65535U, count = section >> 16;
        if (count > words - offset || (type == 1 && (count & 1U))) {
            report->malformed = 1;
            return 96;
        }
        report->sections++;
        if (type == 1) {
            for (unsigned index = 0; index < count; index += 2) {
                const uint32_t key = packet[offset + index], value = packet[offset + index + 1];
                if (key < 32) report->keys |= 1U << key;
                if (!report->key && (key == 1 || key == 2 || key == 3 || key == 11 ||
                    key == 12 || key == 15 || key == 18 || key == 19 || key == 30 || key == 31)) {
                    report->key = key; report->value = value;
                }
            }
        }
        offset += count;
    }
    return 95;
}
