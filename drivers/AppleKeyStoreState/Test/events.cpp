#include <cassert>
#include <IOKit/IOService.h>
#include "../NativeKeyStoreEvents.cpp"

int main()
{
    AppleKeyStore service;
    testServiceStarts = false;
    assert(!service.start(nullptr) && !native_keyevents_started && !testRegistrations);
    testServiceStarts = true;
    testPropertySucceeds = false;
    assert(!service.start(nullptr) && !native_keyevents_started && !testRegistrations);
    testPropertySucceeds = true;
    assert(service.start(nullptr) && native_keyevents_started && testRegistrations == 1);
    IOUserClient *output;
    for (UInt32 type = 0; type < 256; type++) {
        output = reinterpret_cast<IOUserClient *>(&service);
        assert(service.newUserClient(nullptr, nullptr, type, &output) == kIOReturnNotReady && !output);
        output = reinterpret_cast<IOUserClient *>(&service);
        assert(service.newUserClient(&service, &service, type, nullptr, &output) == kIOReturnNotReady && !output);
        assert(service.newUserClient(nullptr, nullptr, type, nullptr) == kIOReturnNotReady);
    }
    assert(native_keyevents_open_refusals == 768 && !testLiveClients);
    IOService *allocated = native_keyevents_allocate();
    assert(allocated);
    allocated->release();
}
