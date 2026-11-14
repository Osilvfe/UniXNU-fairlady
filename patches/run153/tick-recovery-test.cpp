#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
#include "S3910.h"

@PEER@

struct OSObject {};
struct IOTimerEventSource {
    unsigned delay = 0, calls = 0;
    void setTimeoutMS(unsigned value) {delay = value; calls++;}
};
struct TouchWindow {
    static unsigned read(const unsigned *, unsigned) {return 0;}
};
static uint32_t fairlady_touch_bound = 31, fairlady_touch_corrupt, fairlady_touch_frames, fairlady_touch_reports;
static uint32_t fairlady_touch_contacts, fairlady_touch_last_x, fairlady_touch_last_y, fairlady_touch_last_slot;
static int32_t fairlady_touch_result;
static const char *last_phase;
struct FairladyTouch : OSObject {
    bool active = true;
    unsigned pins[6] = {};
    s3910 controller = {};
    s3910_frame previous = {};
    IOTimerEventSource *timer;
    int bindEvents() {return 0;}
    static void phase(const char *name, uint32_t) {last_phase = name;}
    int send(const s3910_frame &frame) {previous = frame; fairlady_touch_reports++; return 0;}
    @RELEASE@
    @TICK@
};

int main()
{
    V1Controller bus;
    bus.startup();
    FairladyTouch device;
    IOTimerEventSource timer;
    device.timer = &timer;
    device.controller = bus.device();
    assert(!s3910_start(&device.controller));
    device.previous.contact[1].active = 1;
    for (unsigned count = 0; count < 500; count++) {
        bus.message(0xfe);
        FairladyTouch::tick(&device, &timer);
        const unsigned delays[] = {8, 16, 32, 64, 128, 250};
        assert(device.active && device.controller.ready && timer.calls == count + 1);
        assert(timer.delay == delays[count < 5 ? count : 5]);
    assert(fairlady_touch_corrupt == count + 1 && !fairlady_touch_frames);
        assert(fairlady_touch_reports == 1 && fairlady_touch_result == -74);
        assert(!strcmp(last_phase, "recover"));
    }
    bus.message(0x11, {1, 2, 1, 0, 0x26, 0, 0x52});
    FairladyTouch::tick(&device, &timer);
    assert(device.active && timer.delay == 8 && timer.calls == 501);
    assert(fairlady_touch_frames == 1 && fairlady_touch_reports == 2);
    assert(fairlady_touch_contacts == 1 && fairlady_touch_last_slot == 2 &&
           fairlady_touch_last_x != 0 && fairlady_touch_last_y != 0);
    assert(!device.controller.consecutive_corrupt && !fairlady_touch_result && !strcmp(last_phase, "report"));
    bus.reads.push_back({0, 0, 0, 0});
    FairladyTouch::tick(&device, &timer);
    assert(!device.active && timer.calls == 501 && fairlady_touch_result == -71);
    assert(fairlady_touch_reports == 3 && fairlady_touch_frames == 1);
    puts("PASS: actual timer resumes after 500 corrupt packets, bounded delays and single release; fatal header still stops");
}
