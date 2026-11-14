#define FAIRLADY_AQE_TEST_ONLY
#include "hfi-start-test.cpp"

int main()
{
    auto qualified = input();
    qualified.startEnabled = qualified.aqeEnabled = true;
    FairladyGmuBootReport report;
    for (unsigned offset = 0; offset < 1024; offset += 4) {
        StartPort port; port.aqeMode = true; port.ringOffset = offset;
        assert(!gmuBootSequence(port, qualified, &report));
        assert(report.phase == 12 && report.ack == 7 && report.aqeEnabled);
        assert(report.sequence == 10 && report.services.allocations == 2 && port.replies == 3);
        assert(port.startHeader == 0x70010a && !port.resets);
        assert(!gmuBootPoll(port, qualified, report));
    }
    StartPort negative; negative.aqeMode = true; negative.aqeStatus = 0xffffffffU;
    assert(gmuBootSequence(negative, qualified, &report) == 83);
    assert(report.phase == 14 && report.ack == 6 && !report.aqeEnabled && !negative.startHeader);
    assert(report.reset == 1 && negative.resets == 1);
    StartPort gate;
    FairladyGmuBootReport unnegotiated = {};
    unnegotiated.phase = 11; unnegotiated.ack = 5;
    unnegotiated.context.totalKiB = 19708; unnegotiated.context.gmemKiB = 18432;
    const uint32_t premature = 0x60010a;
    assert(gmuBootTransfer(gate, qualified, &premature, 1, unnegotiated) == 94);
    assert(!gate.doorbells);
    const uint32_t allowed[] = {0x60040b, 29, 1, 0};
    assert(gmuHfiBootPayloadAllowed(allowed, 4));
    for (unsigned feature = 0; feature < 64; feature++) {
        const uint32_t command[] = {0x60040b, feature, 1, 0};
        assert(gmuHfiBootPayloadAllowed(command, 4) == (feature == 1 || feature == 16 || feature == 29));
    }
    puts("PASS: AQE feature29 ACK required before START, seven ACKs with services at all256 offsets and negative/missing negotiation fail closed");
}
