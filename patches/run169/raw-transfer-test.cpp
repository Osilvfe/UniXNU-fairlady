#define main prior_hfi_test_main
#include "../run163/tests/hfi-boot-test.cpp"
#undef main

static unsigned observations, failAt;
static int observe(Port &, FairladyGmuBootReport &)
{
    observations++;
    return observations == failAt ? 119 : 0;
}

int main()
{
    for (unsigned failure : {0U, 1U, 2U, 8U}) {
        Port port;
        port.registers[gmuBootFwResult] = 0x100;
        port.registers[gmuBootHfiStatus] = 1;
        port.ackTimeout = failure == 8;
        FairladyGmuBootReport report = {};
        assert(port.prepareTables(report));
        observations = 0;
        failAt = failure;
        const int result = gmuBootTransfer(port, input(), port.tables.perf, 17, report, observe);
        assert(result == (failure ? 119 : 0));
        assert(port.doorbells == (failure == 1 ? 0U : 1U));
        assert(report.ack == (failure ? 0U : 1U));
        assert(!port.resets && port.registers[gmuBootReset] == 1);
        if (failure == 1) assert(!port.hfi[17]);
        if (failure == 8) assert(observations == 8 && port.now > 0);
    }
    puts("PASS: actual transfer observer before publish and every wait iteration; pre-fault blocks notification, post-fault precedes ACK parsing, timeout polling aborts without reset, healthy ACK retained");
}
