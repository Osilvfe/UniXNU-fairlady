#include <IOKit/IOService.h>

extern "C" {
volatile uint32_t native_keyevents_started;
volatile uint32_t native_keyevents_open_refusals;
}

class AppleKeyStore final : public IOService {
    OSDeclareDefaultStructors(AppleKeyStore)

    IOReturn refuse(IOUserClient **output)
    {
        if (output) *output = nullptr;
        __atomic_fetch_add(&native_keyevents_open_refusals, 1U, __ATOMIC_RELAXED);
        return kIOReturnNotReady;
    }

public:
    bool start(IOService *provider) override
    {
        if (!IOService::start(provider)) return false;
        setName("Native keystore event-only service");
        if (!setProperty("NativeKeyStoreEvents", true) ||
            !setProperty("KeyOperationsAvailable", false) ||
            !setProperty("HardwareSEPAvailable", false)) {
            IOService::stop(provider);
            return false;
        }
        native_keyevents_started = 1;
        registerService();
        return true;
    }

    IOReturn newUserClient(task_t, void *, UInt32, OSDictionary *, IOUserClient **output) override
    {
        return refuse(output);
    }

    IOReturn newUserClient(task_t, void *, UInt32, IOUserClient **output) override
    {
        return refuse(output);
    }
};

OSDefineMetaClassAndStructors(AppleKeyStore, IOService)

extern "C" IOService *native_keyevents_allocate(void)
{
    return new AppleKeyStore;
}
