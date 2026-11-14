#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "S3910.h"

struct V1Controller {
    std::vector<std::vector<uint8_t>> reads, writes;
    size_t next = 0;
    bool crc, extraRc, mismatch = false;
    explicit V1Controller(bool crcEnabled = false, bool rcEnabled = false) : crc(crcEnabled), extraRc(rcEnabled) {}
    static int read(void *context, uint8_t *buffer, size_t bytes)
    {
        auto &device = *static_cast<V1Controller *>(context);
        if (device.next == device.reads.size()) return -110;
        const auto &packet = device.reads[device.next++];
        if (packet.size() != bytes) {device.mismatch = true; return -90;}
        memcpy(buffer, packet.data(), bytes);
        return 0;
    }
    static int write(void *context, const uint8_t *buffer, size_t bytes)
    {
        static_cast<V1Controller *>(context)->writes.emplace_back(buffer, buffer + bytes);
        return 0;
    }
    static void sleep(void *, unsigned) {}
    s3910 device() {s3910 state = {}; state.bus = {this, read, write, sleep}; return state;}
    void message(uint8_t code, const std::vector<uint8_t> &payload = {}, bool identify = false)
    {
        reads.push_back({0xa5, code, (uint8_t)payload.size(), (uint8_t)(payload.size() >> 8)});
        if (payload.empty()) return;
        std::vector<uint8_t> body = {0xa5, 3};
        body.insert(body.end(), payload.begin(), payload.end()); body.push_back(0x5a);
        if (crc || identify) {body.push_back(crc ? 0x12 : 0x5a); body.push_back(crc ? 0x34 : 0x5a);}
        if (extraRc || identify) body.push_back(extraRc ? 7 : 0x5a);
        if (crc || extraRc || identify) body.push_back(0x5a);
        reads.push_back(body);
    }
    void startup()
    {
        std::vector<uint8_t> identify(28), app(38);
        identify[1] = 1; identify[23] = 2; message(0x10, identify, true);
        app[12] = 16; app[33] = 0x4c; app[35] = 0xa5; app[36] = 10;
        message(1); message(1, app); message(1); message(1); message(1, {2, 0}); message(1);
        message(1, {0x18, 8, 1, 6, 8, 7, 8, 8, 16, 9, 16, 3, 0, 0, 0, 0}); message(1);
    }
};

int main(int argumentCount, char **)
{
    if (argumentCount > 1) {
        V1Controller old; old.startup(); auto device = old.device();
        assert(s3910_start(&device) == -90 && old.mismatch);
        puts("REPRODUCED Run108: fixed continuation read exceeds negotiated no-CRC message length");
        return 0;
    }
    for (bool crc : {false, true}) for (bool extra : {false, true}) {
        V1Controller bus(crc, extra); bus.startup(); auto device = bus.device();
        assert(!s3910_start(&device) && device.ready && !bus.mismatch);
        assert(device.version == 1 && device.crc == crc && device.extra_rc == extra);
        assert(bus.next == bus.reads.size());
        s3910_frame frame = {}, saved = {};
        frame.contact[1] = {123, 456, 1}; saved = frame;
        size_t commands = bus.writes.size();
        for (unsigned count = 1; count <= 2; count++) {
            bus.message(0xfe);
            assert(s3910_poll(&device, &frame) == -74 && device.ready && device.corrupt_reports == count);
            assert(!memcmp(&frame, &saved, sizeof(frame)) && bus.writes.size() == commands);
        }
        bus.message(0x11, {1, 2, 1, 0, 0x26, 0, 0x52});
        assert(s3910_poll(&device, &frame) == 1 && frame.contact[2].active && !device.consecutive_corrupt);
        saved = frame;
        for (unsigned count = 0; count < 500; count++) {
            bus.message(0xfe);
            assert(s3910_poll(&device, &frame) == -74 && device.ready);
            const unsigned delays[] = {8, 16, 32, 64, 128, 250};
            assert(s3910_recovery_delay_ms(&device) == delays[count < 5 ? count : 5]);
            assert(!memcmp(&frame, &saved, sizeof(frame)));
        }
        assert(device.ready && device.corrupt_reports == 502 && device.consecutive_corrupt == UINT8_MAX);
        bus.message(0x11, {0});
        assert(s3910_poll(&device, &frame) == 1 && !device.consecutive_corrupt);
        assert(s3910_recovery_delay_ms(&device) == 8);
        device.corrupt_reports = UINT32_MAX;
        bus.message(0xfe);
        assert(s3910_poll(&device, &frame) == -74 && device.corrupt_reports == UINT32_MAX);
    }
    V1Controller malformed; malformed.startup(); auto bad = malformed.device();
    assert(!s3910_start(&bad));
    malformed.reads.push_back({0, 0, 0, 0}); s3910_frame frame = {};
    assert(s3910_poll(&bad, &frame) == -71);
    puts("PASS: exact negotiated v1 trailers, 500-packet bounded backoff and recovery, saturating counters, no fake contacts or commands");
}
