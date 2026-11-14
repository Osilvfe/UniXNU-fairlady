#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

using IOReturn = int32_t;
enum : IOReturn { kIOReturnSuccess = 0, kIOReturnUnsupported = (int32_t)0xe00002c7U };
struct IOExternalMethodArguments {
    uint32_t version, selector, asyncWakePort;
    uint64_t *asyncReference;
    uint32_t asyncReferenceCount;
    const uint64_t *scalarInput;
    uint32_t scalarInputCount;
    const void *structureInput;
    uint32_t structureInputSize;
    void *structureInputDescriptor;
    uint64_t *scalarOutput;
    uint32_t scalarOutputCount;
    void *structureOutput;
    uint32_t structureOutputSize;
    void *structureOutputDescriptor;
};
class IOService {
public:
    bool display = true;
    void *metaCast(const char *name) { return display && !strcmp(name, "NativeLegacyDisplay") ? this : nullptr; }
};
class IOUserClient {
public:
    IOService *provider = nullptr;
    IOService *getProvider() { return provider; }
    virtual IOReturn externalMethod(uint32_t, IOExternalMethodArguments *) = 0;
    virtual ~IOUserClient() = default;
};
