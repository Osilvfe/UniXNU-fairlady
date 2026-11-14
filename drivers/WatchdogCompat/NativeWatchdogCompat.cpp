#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <kern/task.h>
#include <libkern/c++/OSNumber.h>
#include "WatchdogCompatABI.h"

extern "C" {
volatile uint32_t native_watchdog_compat_started;
volatile uint32_t native_watchdog_compat_opens;
volatile uint32_t native_watchdog_compat_checks;
volatile uint32_t native_watchdog_compat_closes;
volatile uint32_t native_watchdog_compat_rejections;
volatile uint32_t native_watchdog_compat_boot_stage_writes;
volatile uint32_t native_watchdog_compat_boot_stage;
}

static void increment(volatile uint32_t *counter)
{
    __atomic_fetch_add(counter, 1U, __ATOMIC_RELAXED);
}

class NativeWatchdogCompatUserClient final : public IOUserClient {
    OSDeclareDefaultStructors(NativeWatchdogCompatUserClient)
public:
    IOReturn clientClose() override
    {
        increment(&native_watchdog_compat_closes);
        terminate();
        return kIOReturnSuccess;
    }

    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
                            IOExternalMethodDispatch *, OSObject *, void *) override
    {
        if (!arguments) {
            increment(&native_watchdog_compat_rejections);
            return kIOReturnBadArgument;
        }
        NativeWatchdogABI::MethodShape shape = {
            selector,
            arguments->scalarInputCount,
            arguments->scalarOutputCount,
            arguments->structureInputSize,
            arguments->structureOutputSize,
            arguments->scalarOutput != nullptr,
            arguments->structureInputDescriptor != nullptr,
            arguments->structureOutputDescriptor != nullptr,
        };
        switch (NativeWatchdogABI::decideMethod(shape)) {
        case NativeWatchdogABI::MethodDecision::MonitoringDisabled:
            arguments->scalarOutput[0] = 0;
            arguments->scalarOutputCount = 1;
            increment(&native_watchdog_compat_checks);
            return kIOReturnSuccess;
        case NativeWatchdogABI::MethodDecision::BadArguments:
            increment(&native_watchdog_compat_rejections);
            return kIOReturnBadArgument;
        case NativeWatchdogABI::MethodDecision::UnsupportedSelector:
            increment(&native_watchdog_compat_rejections);
            return kIOReturnUnsupported;
        }
        increment(&native_watchdog_compat_rejections);
        return kIOReturnUnsupported;
    }
};

OSDefineMetaClassAndStructors(NativeWatchdogCompatUserClient, IOUserClient)

class NativeWatchdogCompat final : public IOService {
    OSDeclareDefaultStructors(NativeWatchdogCompat)

    IOReturn open(task_t task, void *security, UInt32 type, OSDictionary *properties,
                  IOUserClient **output)
    {
        bool administrator = IOUserClient::clientHasPrivilege(
            security, kIOClientPrivilegeAdministrator) == kIOReturnSuccess;
        switch (NativeWatchdogABI::decideOpen(output != nullptr, type, administrator)) {
        case NativeWatchdogABI::OpenDecision::MissingOutput:
            increment(&native_watchdog_compat_rejections);
            return kIOReturnBadArgument;
        case NativeWatchdogABI::OpenDecision::WrongType:
            if (output) *output = nullptr;
            increment(&native_watchdog_compat_rejections);
            return kIOReturnUnsupported;
        case NativeWatchdogABI::OpenDecision::NotAdministrator:
            if (output) *output = nullptr;
            increment(&native_watchdog_compat_rejections);
            return kIOReturnNotPrivileged;
        case NativeWatchdogABI::OpenDecision::Allowed:
            *output = nullptr;
            break;
        }

        NativeWatchdogCompatUserClient *client = new NativeWatchdogCompatUserClient;
        if (!client) return kIOReturnNoMemory;
        if (!client->initWithTask(task, security, type, properties) || !client->attach(this)) {
            client->release();
            return kIOReturnError;
        }
        if (!client->start(this)) {
            client->detach(this);
            client->release();
            return kIOReturnError;
        }
        increment(&native_watchdog_compat_opens);
        *output = client;
        return kIOReturnSuccess;
    }

public:
    bool start(IOService *provider) override
    {
        if (!IOService::start(provider)) return false;
        setName("Native watchdog compatibility service");
        if (!setProperty("NativeWatchdogCompat", true) ||
            !setProperty("HardwareWatchdogAvailable", false) ||
            !setProperty("HardwarePMUAvailable", false) ||
            !setProperty("UserspaceMonitoringEnabled", false) ||
            !setProperty("NativeSandboxGrantProcess", "watchdogd") ||
            !setProperty("IOPMUPrimary", 1ULL, 32) ||
            !setProperty("IOWatchdogClassAlias", true)) {
            IOService::stop(provider);
            return false;
        }
        native_watchdog_compat_started = 1;
        registerService();
        return true;
    }

    IOReturn setProperties(OSObject *properties) override
    {
        if (IOUserClient::clientHasPrivilege(current_task(), kIOClientPrivilegeAdministrator) !=
            kIOReturnSuccess) {
            increment(&native_watchdog_compat_rejections);
            return kIOReturnNotPrivileged;
        }
        OSDictionary *dictionary = OSDynamicCast(OSDictionary, properties);
        OSNumber *stage = dictionary && dictionary->getCount() == 1
            ? OSDynamicCast(OSNumber, dictionary->getObject("IOPMUBootStage")) : nullptr;
        if (!stage || stage->unsigned64BitValue() != 0xff) {
            increment(&native_watchdog_compat_rejections);
            return kIOReturnUnsupported;
        }
        if (!setProperty("IOPMUBootStage", stage)) return kIOReturnNoMemory;
        native_watchdog_compat_boot_stage = 0xff;
        increment(&native_watchdog_compat_boot_stage_writes);
        return kIOReturnSuccess;
    }

    IOReturn newUserClient(task_t task, void *security, UInt32 type, OSDictionary *properties,
                           IOUserClient **output) override
    {
        return open(task, security, type, properties, output);
    }

    IOReturn newUserClient(task_t task, void *security, UInt32 type, IOUserClient **output) override
    {
        return open(task, security, type, nullptr, output);
    }
};

OSDefineMetaClassAndStructors(NativeWatchdogCompat, IOService)
