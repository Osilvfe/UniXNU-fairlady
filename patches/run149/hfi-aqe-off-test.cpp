#define FAIRLADY_AQE_TEST_ONLY
#include "hfi-start-test.cpp"

struct OffPort : StartPort {
    bool secure = false;
    void write(unsigned word, uint32_t value)
    {
        const unsigned before = doorbells;
        StartPort::write(word, value);
        if (word == gmuBootDoorbell && before == 6 && secure) {
            hfi[28] = hfi[29] = 0;
            enqueue(1, {0xd00b14, 1, 0, 0, 0x1007, 5, 0, 13, 0, 0x13f000, 0});
        }
    }
};

int main()
{
    auto qualified = input();
    qualified.startEnabled = qualified.aqeConfigure = true;
    FairladyGmuBootReport report;
    for (unsigned offset = 0; offset < 1024; offset += 4) {
        OffPort port; port.aqeMode = true; port.aqeEnable = false; port.ringOffset = offset;
        assert(!gmuBootSequence(port, qualified, &report));
        assert(report.phase == 12 && report.ack == 7 && report.aqeConfigured && !report.aqeEnabled);
        assert(gmuBootReadyForGpu(qualified, report));
        auto mismatched = report; mismatched.aqeEnabled = 1;
        assert(!gmuBootReadyForGpu(qualified, mismatched));
        mismatched = report; mismatched.aqeConfigured = 0;
        assert(!gmuBootReadyForGpu(qualified, mismatched));
        mismatched = report; mismatched.ack--;
        assert(!gmuBootReadyForGpu(qualified, mismatched));
        assert(port.startHeader == 0x70010a && !port.resets);
        assert(!gmuBootPoll(port, qualified, report));
    }
    OffPort negative; negative.aqeMode = true; negative.aqeEnable = false; negative.aqeStatus = 0xffffffffU;
    assert(gmuBootSequence(negative, qualified, &report) == 83);
    assert(report.phase == 14 && !report.aqeConfigured && !negative.startHeader && report.reset == 1);
    OffPort protectedRequest; protectedRequest.aqeMode = true; protectedRequest.aqeEnable = false;
    protectedRequest.secure = true;
    assert(gmuBootSequence(protectedRequest, qualified, &report) == 90);
    assert(report.phase == 11 && report.ack == 6 && !report.services.allocations);
    assert(report.services.kind == 5 && report.services.flags == 0x1007 && report.reset == 1);
    assert(!gmuBootReadyForGpu(qualified, report) && !protectedRequest.memory.count);
    for (unsigned feature : {1U, 16U, 29U}) for (unsigned value = 0; value < 3; value++) {
        uint32_t command[] = {0x60040b, feature, value, 0};
        assert(gmuHfiBootPayloadAllowed(command, 4) == (feature == 29 ? value <= 1 : value == 1));
        command[3] = 1;
        assert(!gmuHfiBootPayloadAllowed(command, 4));
    }
    puts("PASS: explicit AQE-off ACK and START all256 offsets, profile-aware execution gate, refusal/secure requests fail closed");
}
