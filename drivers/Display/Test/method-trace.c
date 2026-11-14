#include <assert.h>
#include <stdio.h>
#include "../DisplayTrace.h"

int main(void)
{
    struct DisplayTrace trace = {0};
    struct DisplayTraceEntry snapshot = display_trace_snapshot(&trace);
    assert(!snapshot.phase && snapshot.status == -1);
    uint32_t waiting = display_trace_begin(&trace, 0, 6, 77);
    display_trace_step(&trace, waiting, 2, -1);
    for (uint32_t index = 0; index < 1000; index++) {
        uint32_t token = display_trace_begin(&trace, 0, 12, 88);
        assert(token && token != waiting);
        display_trace_step(&trace, token, 3, 0);
        display_trace_step(&trace, token, 4, 0);
    }
    snapshot = display_trace_snapshot(&trace);
    assert(snapshot.selector == 6 && snapshot.pid == 77 && snapshot.phase == 2);
    assert(trace.methods == 1001 && trace.method_returns == 1000 && !trace.dropped);
    display_trace_step(&trace, waiting, 3, (int32_t)0xe00002d5U);
    display_trace_step(&trace, waiting, 4, (int32_t)0xe00002d5U);
    assert(trace.method_returns == 1001);
    uint32_t notification = display_trace_begin(&trace, 1, 0, 77);
    display_trace_step(&trace, notification, 2, -1);
    snapshot = display_trace_snapshot(&trace);
    assert(snapshot.kind == 1 && snapshot.phase == 2);
    display_trace_step(&trace, notification, 3, 0);
    display_trace_step(&trace, notification, 4, 0);
    snapshot = display_trace_snapshot(&trace);
    assert(snapshot.kind == 1 && snapshot.phase == 4 && snapshot.status == 0);
    assert(trace.notifications == 1 && trace.notification_returns == 1);
    uint32_t tokens[DISPLAY_TRACE_SLOTS];
    for (uint32_t index = 0; index < DISPLAY_TRACE_SLOTS; index++) {
        tokens[index] = display_trace_begin(&trace, 0, index, 99);
        assert(tokens[index]);
    }
    assert(!display_trace_begin(&trace, 0, 99, 99) && trace.dropped == 1);
    snapshot = display_trace_snapshot(&trace);
    assert(snapshot.selector == 0 && snapshot.phase == 1);
    display_trace_step(&trace, 0, 4, 0);
    display_trace_step(&trace, DISPLAY_TRACE_SLOTS + 1, 4, 0);
    for (uint32_t index = 0; index < DISPLAY_TRACE_SLOTS; index++)
        display_trace_step(&trace, tokens[index], 4, 0);
    assert(trace.methods == trace.method_returns + trace.dropped);
    puts("PASS: bounded method/notification trace, retained oldest wait, return phases and nonblocking overflow");
    return 0;
}
