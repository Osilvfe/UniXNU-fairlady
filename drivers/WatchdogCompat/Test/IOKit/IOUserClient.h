#pragma once
#include "IOService.h"
#include <cstddef>

constexpr const char *kIOClientPrivilegeAdministrator = "administrator";
struct IOExternalMethodDispatch {};
struct IOExternalMethodArguments {
    uint32_t scalarInputCount = 0;
    uint32_t scalarOutputCount = 1;
    size_t structureInputSize = 0;
    size_t structureOutputSize = 0;
    uint64_t *scalarOutput = nullptr;
    void *structureInputDescriptor = nullptr;
    void *structureOutputDescriptor = nullptr;
};

class IOUserClient : public IOService {
public:
    IOUserClient() { ++testLiveClients; }
    ~IOUserClient() override { --testLiveClients; }
    static IOReturn clientHasPrivilege(void *security, const char *) {
        return security ? kIOReturnSuccess : kIOReturnNotPrivileged;
    }
    bool initWithTask(task_t, void *, UInt32, OSDictionary *) { return testClientInitializes; }
    bool attach(IOService *) { return testClientAttaches; }
    void detach(IOService *) { ++testDetaches; }
    bool start(IOService *) override { return testClientStarts; }
    void terminate() {}
    virtual IOReturn clientClose() { return kIOReturnSuccess; }
    virtual IOReturn externalMethod(uint32_t, IOExternalMethodArguments *,
                                   IOExternalMethodDispatch *, OSObject *, void *) {
        return kIOReturnUnsupported;
    }
};
