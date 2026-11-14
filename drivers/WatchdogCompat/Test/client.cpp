#include <cassert>
#include "../NativeWatchdogCompat.cpp"

int main()
{
    NativeWatchdogCompat service;
    void *administrator = &service;
    testServiceStarts = false;
    assert(!service.start(nullptr) && !testRegistrations);
    testServiceStarts = true;
    testPropertySucceeds = false;
    assert(!service.start(nullptr) && !testRegistrations);
    testPropertySucceeds = true;
    assert(service.start(nullptr) && testRegistrations == 1);
    assert(native_watchdog_compat_started == 1 && !testHardwareAvailable && !testMonitoringEnabled);
    assert(testPMUPrimaryIsNumber && testPMUPrimary == 1 && testPMUPrimaryBits == 32);
    assert(!testHardwarePMUAvailable);
    assert(testSandboxGrant == "watchdogd");

    OSDictionary properties;
    OSNumber stage(0xff), wrongStage(1);
    properties.setObject("IOPMUBootStage", &stage);
    assert(service.setProperties(&properties) == kIOReturnNotPrivileged);
    testCurrentTask = administrator;
    assert(service.setProperties(nullptr) == kIOReturnUnsupported);
    assert(service.setProperties(&stage) == kIOReturnUnsupported);
    properties.setObject("IOPMUBootStage", &wrongStage);
    assert(service.setProperties(&properties) == kIOReturnUnsupported);
    properties.setObject("IOPMUBootStage", &stage);
    testPropertySucceeds = false;
    assert(service.setProperties(&properties) == kIOReturnNoMemory);
    assert(!native_watchdog_compat_boot_stage_writes);
    testPropertySucceeds = true;
    assert(service.setProperties(&properties) == kIOReturnSuccess);
    assert(native_watchdog_compat_boot_stage_writes == 1 && native_watchdog_compat_boot_stage == 0xff);
    properties.setObject("another-key", &stage);
    assert(service.setProperties(&properties) == kIOReturnUnsupported);
    assert(native_watchdog_compat_boot_stage_writes == 1);

    IOUserClient *client = nullptr;
    assert(service.newUserClient(administrator, administrator, 1, nullptr) == kIOReturnBadArgument);
    assert(service.newUserClient(administrator, administrator, 0, &client) == kIOReturnUnsupported);
    assert(service.newUserClient(administrator, nullptr, 1, &client) == kIOReturnNotPrivileged);
    assert(!client && !testLiveClients && !native_watchdog_compat_opens);
    testClientInitializes = false;
    assert(service.newUserClient(administrator, administrator, 1, &client) == kIOReturnError);
    assert(!client && !testLiveClients);
    testClientInitializes = true;
    testClientAttaches = false;
    assert(service.newUserClient(administrator, administrator, 1, &client) == kIOReturnError);
    assert(!client && !testLiveClients);
    testClientAttaches = true;
    testClientStarts = false;
    assert(service.newUserClient(administrator, administrator, 1, &client) == kIOReturnError);
    assert(!client && !testLiveClients && testDetaches == 1);
    testClientStarts = true;
    assert(service.newUserClient(administrator, administrator, 1, &client) == kIOReturnSuccess);
    assert(client && testLiveClients == 1 && native_watchdog_compat_opens == 1);

    uint64_t output = UINT64_MAX;
    IOExternalMethodArguments arguments;
    arguments.scalarOutput = &output;
    assert(client->externalMethod(0, &arguments, nullptr, nullptr, nullptr) == kIOReturnSuccess);
    assert(output == 0 && arguments.scalarOutputCount == 1 && native_watchdog_compat_checks == 1);
    output = UINT64_MAX;
    for (uint32_t selector = 1; selector <= 10; ++selector) {
        assert(client->externalMethod(selector, &arguments, nullptr, nullptr, nullptr) == kIOReturnUnsupported);
        assert(output == UINT64_MAX && native_watchdog_compat_checks == 1);
    }
    assert(client->externalMethod(0, nullptr, nullptr, nullptr, nullptr) == kIOReturnBadArgument);
    arguments.scalarInputCount = 1;
    assert(client->externalMethod(0, &arguments, nullptr, nullptr, nullptr) == kIOReturnBadArgument);
    arguments.scalarInputCount = 0;
    arguments.structureInputDescriptor = administrator;
    assert(client->externalMethod(0, &arguments, nullptr, nullptr, nullptr) == kIOReturnBadArgument);
    arguments.structureInputDescriptor = nullptr;
    arguments.scalarOutput = nullptr;
    assert(client->externalMethod(0, &arguments, nullptr, nullptr, nullptr) == kIOReturnBadArgument);
    assert(output == UINT64_MAX && native_watchdog_compat_checks == 1);
    assert(client->clientClose() == kIOReturnSuccess && native_watchdog_compat_closes == 1);
    client->release();
    assert(!testLiveClients);
    client = nullptr;
    assert(service.newUserClient(administrator, administrator, 1, nullptr, &client) == kIOReturnSuccess);
    assert(client && native_watchdog_compat_opens == 2);
    client->clientClose();
    client->release();
    assert(!testLiveClients);
}
