#include "GpuUser.h"
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLib.h>
#include <kern/task.h>
#include "GpuAddon.generated.h"
#include "GpuProbeLaunch.h"

extern "C" int fairlady_gpu_boot_addon(const uint8_t **data, uint64_t *bytes)
{
    if (!data || !bytes) return 0;
    *data = fairladyGpuBootAddon;
    *bytes = sizeof(fairladyGpuBootAddon);
    return 1;
}

class FairladyGpu2D : public IOService {
    OSDeclareDefaultStructors(FairladyGpu2D)
    IOService *owner = nullptr;
public:
    bool handleOpen(IOService *client, IOOptionBits, void *) override
    {
        if (owner) return false;
        owner = client; return true;
    }
    void handleClose(IOService *client, IOOptionBits) override { if (owner == client) owner = nullptr; }
    bool handleIsOpen(const IOService *client) const override { return client ? owner == client : owner != nullptr; }
    IOReturn newUserClient(task_t, void *, UInt32, OSDictionary *, IOUserClient **) override;
};

class FairladyGpu2DClient : public IOUserClient {
    OSDeclareDefaultStructors(FairladyGpu2DClient)
    FairladyGpu2D *controller = nullptr;
    IOLock *gate = nullptr;
    task_t ownerTask = TASK_NULL;
    FairladyGpuUserSession session = {};
    bool opened = false, active = false;
    static IOReturn action(OSObject *, void *, IOExternalMethodArguments *);
    IOReturn closeSession()
    {
        if (!gate) return kIOReturnSuccess;
        IOLockLock(gate);
        const IOReturn result = active ? FairladyGpuUserClose(session) : kIOReturnSuccess;
        active = false;
        IOLockUnlock(gate);
        return result;
    }
public:
    bool initWithTask(task_t task, void *security, UInt32 type, OSDictionary *properties) override
    {
        if (!task || task != current_task() || type || !fairlady_gpu_probe_authorized() || clientHasPrivilege(security, kIOClientPrivilegeAdministrator) != kIOReturnSuccess ||
            !IOUserClient::initWithTask(task, security, type, properties)) return false;
        gate = IOLockAlloc();
        if (!gate) return false;
        ownerTask = task; task_reference(task);
        return true;
    }
    bool start(IOService *provider) override
    {
        controller = OSDynamicCast(FairladyGpu2D, provider);
        if (!controller || !IOUserClient::start(provider)) return false;
        opened = controller->open(this);
        if (opened && !FairladyGpuUserOpened()) { controller->close(this); opened = false; }
        active = opened;
        return opened;
    }
    void stop(IOService *provider) override
    {
        closeSession();
        if (opened && controller) controller->close(this);
        opened = false; controller = nullptr;
        IOUserClient::stop(provider);
    }
    void free() override
    {
        closeSession();
        if (ownerTask) task_deallocate(ownerTask);
        if (gate) IOLockFree(gate);
        IOUserClient::free();
    }
    IOReturn clientClose() override
    {
        const IOReturn result = closeSession();
        terminate();
        return result;
    }
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
        IOExternalMethodDispatch *, OSObject *, void *) override
    {
        static const IOExternalMethodDispatch methods[] = {
            {action, 0, 0, 0, sizeof(FgpuInfo)},
            {action, 0, sizeof(FgpuAlloc), 0, sizeof(FgpuHandle)},
            {action, 0, sizeof(FgpuFill), 0, sizeof(FgpuFence)},
            {action, 0, sizeof(FgpuHandle), 0, sizeof(FgpuPixels)},
            {action, 0, sizeof(FgpuHandle), 0, 0},
            {action, 0, sizeof(FgpuFinish), 0, 0},
            {action, 0, sizeof(FgpuImport), 0, sizeof(FgpuHandle)},
            {action, 0, sizeof(FgpuPresent), 0, 0},
            {action, 0, sizeof(FgpuSubmit), 0, sizeof(FgpuFence)},
            {action, 0, sizeof(FgpuWait), 0, sizeof(FgpuFence)},
            {action, 0, sizeof(FgpuCommandCreate), 0, sizeof(FgpuHandle)},
            {action, 0, sizeof(FgpuHandle), 0, 0},
            {action, 0, sizeof(FgpuBatchSubmit), 0, sizeof(FgpuFence)},
            {action, 0, sizeof(FgpuResourceCreate), 0, sizeof(FgpuHandle)},
            {action, 0, sizeof(FgpuHandle), 0, sizeof(FgpuResourceInfo)},
            {action, 0, sizeof(FgpuProgramCreate), 0, sizeof(FgpuHandle)},
            {action, 0, sizeof(FgpuRender), 0, sizeof(FgpuFence)},
            {action, 0, sizeof(FgpuWait), 0, sizeof(FgpuFence)},
            {action, 0, sizeof(FgpuResourceRead), 0, sizeof(FgpuPixels)},
            {action, 0, sizeof(FgpuPresent), 0, 0},
            {action, 0, sizeof(FgpuHandle), 0, 0},
            {action, 0, sizeof(FgpuHandle), 0, 0},
            {action, 0, 0, 0, sizeof(FgpuCapabilities)},
            {action, 0, sizeof(FgpuHandle), 0, sizeof(FgpuCpuMapping)},
            {action, 0, sizeof(FgpuHandle), 0, 0},
            {action, 0, sizeof(FgpuHandle), 0, 0},
            {action, 0, sizeof(FgpuCompose), 0, sizeof(FgpuFence)}
        };
        if (selector >= sizeof(methods) / sizeof(methods[0])) return kIOReturnUnsupported;
        if (!arguments || arguments->structureInputDescriptor || arguments->structureOutputDescriptor ||
            current_task() != ownerTask) return kIOReturnBadArgument;
        return IOUserClient::externalMethod(selector, arguments,
            const_cast<IOExternalMethodDispatch *>(&methods[selector]), this, nullptr);
    }
};

OSDefineMetaClassAndStructors(FairladyGpu2D, IOService)
OSDefineMetaClassAndStructors(FairladyGpu2DClient, IOUserClient)

IOReturn FairladyGpu2DClient::action(OSObject *target, void *, IOExternalMethodArguments *arguments)
{
    auto *client = OSDynamicCast(FairladyGpu2DClient, target);
    if (!client || !client->gate || !arguments) return kIOReturnBadArgument;
    IOLockLock(client->gate);
    const IOReturn result = client->active ? FairladyGpuUserCall(client->session, arguments->selector,
        arguments->structureInput, arguments->structureInputSize,
        arguments->structureOutput, arguments->structureOutputSize) : kIOReturnNotOpen;
    IOLockUnlock(client->gate);
    return result;
}

IOReturn FairladyGpu2D::newUserClient(task_t task, void *security, UInt32 type,
    OSDictionary *properties, IOUserClient **output)
{
    if (!output || type) return kIOReturnBadArgument;
    *output = nullptr;
    FairladyGpuUserStatus status = {};
    if (!FairladyGpuUserStatusGet(&status) || status.poisoned) return kIOReturnNotReady;
    auto *client = new FairladyGpu2DClient;
    if (!client) return kIOReturnNoMemory;
    bool attached = false;
    if (!client->initWithTask(task, security, type, properties) ||
        !(attached = client->attach(this)) || !client->start(this)) {
        if (attached) client->detach(this);
        client->release(); return kIOReturnNotOpen;
    }
    *output = client;
    return kIOReturnSuccess;
}

#include "GpuNativeClient.inc"

bool FairladyGpuUserPublish()
{
    auto *service = new FairladyGpu2D;
    if (!service) return false;
    IOService *provider = IOService::getResourceService();
    bool attached = false;
    if (!provider || !service->init() || !(attached = service->attach(provider)) || !service->start(provider)) {
        if (attached) service->detach(provider);
        service->release(); return false;
    }
    service->setName("FairladyGpu2D");
    service->setProperty("FairladyGpuAbi", FGPU_ABI, 32);
    service->registerService();
    return publishNativeGpu();
}

