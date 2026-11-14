#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOLib.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSSymbol.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include <sys/proc.h>
#include "DisplayTrace.h"
#include "GpuScanout.h"
#ifndef XNU_FAIRLADY_SWAP_PATH
#define XNU_FAIRLADY_SWAP_PATH 0
#endif
#if XNU_FAIRLADY_SWAP_PATH
#include "SwapPathTrace.h"
#endif

extern "C" {
extern kmod_info_t g_kernel_kmod_info;
void fairlady_display_static_init(void) __asm__("__GLOBAL__sub_I_NativeLegacyDisplay.cpp");
IOService *native_legacy_display_allocate(void);
kern_return_t OSKextLoadKextWithIdentifier(const char *);
int boot_progress_prepare_scanout(void);
void boot_progress_cancel_scanout(void);
void boot_progress_scanout_complete(void);
void boot_progress_stage(const char *);
void native_ui_probe_start(void);
volatile uint32_t native_legacy_stage;
volatile int native_legacy_meta_status = -1;
volatile int native_legacy_surface_status = -1;
volatile uint32_t native_legacy_start_result;
volatile uint32_t native_legacy_client_calls;
volatile uint32_t native_legacy_client_returns;
volatile int native_legacy_client_status = -1;
volatile uint32_t native_legacy_open_returns;
volatile int native_legacy_open_status = -1;
volatile uint32_t native_legacy_rpc_calls;
volatile int native_legacy_rpc_status = -1;
volatile uint32_t native_legacy_rpc_selector;
volatile uint32_t native_legacy_swap_validation_calls;
volatile uint32_t native_legacy_swap_validation_reason;
volatile uint32_t native_legacy_transfer_calls;
volatile int native_legacy_transfer_status = -1;
volatile uint64_t native_legacy_transfer_bytes;
volatile uint32_t native_legacy_retirement_calls;
volatile uint32_t native_legacy_guard_slot;
volatile uint64_t native_legacy_vsync_events[6];
volatile uint32_t native_legacy_vsync_hz;
volatile uint32_t native_legacy_gop_width, native_legacy_gop_height;
volatile uint64_t native_legacy_frame_pixels;
volatile uint32_t native_legacy_frame_samples;
volatile uint32_t native_legacy_frame_kind = 2;
}

static IOService *pendingDisplay;
static IOService *activeDisplay;
static DisplayTrace clientTrace;
#if XNU_FAIRLADY_SWAP_PATH
static DisplaySwapTrace swapTrace = {0, 0, 0, 0, 0, 0, -1, -1};
#endif
static int clientPid;
static uint32_t clientType;
static char clientName[16];
static uint64_t clientIds[8];

static bool isDisplayClient(IOUserClient *client)
{
    if (!client) return false;
    IOService *provider = client->getProvider();
    if (provider && provider->metaCast("NativeLegacyDisplay")) return true;
    uint64_t identifier = client->getRegistryEntryID();
    if (identifier) for (uint64_t known : clientIds) if (known == identifier) return true;
    return false;
}

extern "C" uint32_t native_legacy_userclient_enter(IOUserClient *client, uint32_t kind, uint32_t selector)
{
    if (!isDisplayClient(client)) return 0;
#if XNU_FAIRLADY_SWAP_PATH
    if (!kind && selector == 5) display_swap_enter(&swapTrace);
#endif
    return display_trace_begin(&clientTrace, kind, selector, proc_selfpid());
}

extern "C" void native_legacy_userclient_step(uint32_t token, uint32_t phase, IOReturn status)
{
#if XNU_FAIRLADY_SWAP_PATH
    if (token && token <= DISPLAY_TRACE_SLOTS) {
        const DisplayTraceEntry *entry = &clientTrace.entries[token - 1];
        if (!__atomic_load_n(&entry->kind, __ATOMIC_RELAXED) &&
            __atomic_load_n(&entry->selector, __ATOMIC_RELAXED) == 5)
            display_swap_step(&swapTrace, phase, status);
    }
#endif
    display_trace_step(&clientTrace, token, phase, status);
}

extern "C" void native_legacy_rpc_observed(IOUserClient *client, uint32_t selector, IOReturn status)
{
    if (!isDisplayClient(client)) return;
#if XNU_FAIRLADY_SWAP_PATH
    if (selector == 5) display_swap_endpoint(&swapTrace, status);
#endif
    native_legacy_rpc_selector = selector;
    native_legacy_rpc_status = status;
    native_legacy_rpc_calls = native_legacy_rpc_calls + 1;
}

extern "C" void native_legacy_open_observed(IOService *service, IOReturn status)
{
    if (!service || !service->metaCast("NativeLegacyDisplay")) return;
    native_legacy_open_status = status;
    native_legacy_open_returns = native_legacy_open_returns + 1;
}

static const char *displayStatus(int status, char *buffer, size_t capacity)
{
    if (status == -1) return "NA";
    snprintf(buffer, capacity, "%x", (unsigned)status);
    return buffer;
}

extern "C" void native_legacy_progress_line(unsigned line, char *buffer, size_t capacity)
{
    char openStatus[12], copyStatus[12], methodStatus[12], factoryStatus[12];
    DisplayTraceEntry entry = display_trace_snapshot(&clientTrace);
    if (line == 0) {
        snprintf(buffer, capacity, "DISPLAY s=%u open=%u/%u rc=%s copy=%u/%s",
                 native_legacy_stage, native_legacy_open_returns, native_legacy_client_calls,
                 displayStatus(native_legacy_open_status, openStatus, sizeof(openStatus)),
                 native_legacy_transfer_calls,
                 displayStatus(native_legacy_transfer_status, copyStatus, sizeof(copyStatus)));
    } else if (line == 1) {
        snprintf(buffer, capacity, "UC %.10s[%d] t=%u F=%u/%s",
                 clientName, clientPid, clientType, native_legacy_client_returns,
                 displayStatus(native_legacy_client_status, factoryStatus, sizeof(factoryStatus)));
    } else {
        snprintf(buffer, capacity, "%c=%u/%u s=%u p=%u rc=%s V=%u/%u v=%llu",
                 entry.kind ? 'N' : 'M',
                 entry.kind ? clientTrace.notification_returns : clientTrace.method_returns,
                 entry.kind ? clientTrace.notifications : clientTrace.methods,
                 entry.selector, entry.phase,
                 displayStatus(entry.status, methodStatus, sizeof(methodStatus)),
                 native_legacy_swap_validation_calls, native_legacy_swap_validation_reason,
                 (unsigned long long)native_legacy_vsync_events[1]);
    }
}

extern "C" void native_legacy_display_probe(void)
{
    if (native_legacy_stage) return;
    native_legacy_stage = 1;
    const OSSymbol *parentName = OSSymbol::withCString("IOMobileFramebufferLegacy");
    const OSMetaClass *parent = parentName ? OSMetaClass::getMetaClassWithName(parentName) : nullptr;
    OSSafeReleaseNULL(parentName);
    if (!parent || parent->getClassSize() != 0x18a0) {
        boot_progress_stage("DISPLAY: original Legacy ABI unavailable");
        return;
    }
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) return;
    fairlady_display_static_init();
    native_legacy_meta_status = OSMetaClass::postModLoad(handle);
    if (native_legacy_meta_status) return;
    native_legacy_stage = 2;
    PE_Video video = {};
    if (PE_current_console(&video) || !video.v_baseAddr || !video.v_width ||
        !video.v_height || video.v_depth != 32 || video.v_rotate ||
        video.v_width > 16384 || video.v_height > 16384 ||
        video.v_rowBytes < video.v_width * 4 || video.v_rowBytes > UINT64_MAX / video.v_height ||
        video.v_rowBytes * video.v_height > 64 * 1024 * 1024) return;
    IOService *display = native_legacy_display_allocate();
    if (!display) return;
    native_legacy_stage = 3;
    if (!display->init()) { display->release(); return; }
    pendingDisplay = display;
}

extern "C" void native_legacy_display_late_probe(void)
{
    IOService *display = pendingDisplay;
    pendingDisplay = nullptr;
    if (!display || activeDisplay) return;
    native_legacy_surface_status = OSKextLoadKextWithIdentifier("com.apple.iokit.IOSurface");
    OSDictionary *matching = IOService::serviceMatching("IOSurfaceRoot");
    IOService *surface = matching && native_legacy_surface_status == KERN_SUCCESS
        ? IOService::waitForMatchingService(matching, 5000000000ULL) : nullptr;
    OSSafeReleaseNULL(matching);
    bool surfaceReady = native_legacy_surface_status == KERN_SUCCESS && surface;
    OSSafeReleaseNULL(surface);
    if (!surfaceReady) {
        boot_progress_stage("DISPLAY: IOSurfaceRoot unavailable");
        display->release();
        return;
    }
    PE_Video video = {};
    if (PE_current_console(&video) || !video.v_baseAddr || !video.v_height ||
        !video.v_rowBytes || video.v_rowBytes > UINT64_MAX / video.v_height) {
        display->release();
        return;
    }
    native_legacy_stage = 4;
    IOService *parent = IOService::getResourceService();
    IOPlatformDevice *nub = new IOPlatformDevice;
    IODeviceMemory *memory = IODeviceMemory::withRange(video.v_baseAddr, video.v_rowBytes * video.v_height);
    OSArray *ranges = OSArray::withCapacity(1);
    IORegistryEntry *treeParent = IORegistryEntry::fromPath("/arm-io", gIODTPlane);
    bool nubAttached = false, nubStarted = false, treeAttached = false, attached = false, started = false;
    if (parent && nub && memory && ranges && treeParent && nub->init()) {
        ranges->setObject(memory);
        nub->setDeviceMemory(ranges);
        nub->setName("NativeGOPFramebuffer");
        nubAttached = nub->attach(parent);
        if (nubAttached) nubStarted = nub->start(parent);
        const char type[] = "display-subsystem";
        OSData *data = OSData::withBytes(type, sizeof(type));
        if (nubStarted && data && nub->setProperty("device_type", data)) {
            nub->setName("gop-display", gIODTPlane);
            treeAttached = nub->attachToParent(treeParent, gIODTPlane);
        }
        OSSafeReleaseNULL(data);
        SInt32 score = 0;
        if (treeAttached && display->probe(nub, &score) == display) attached = display->attach(nub);
        if (attached) {
            native_legacy_stage = 5;
            started = display->start(nub);
            native_legacy_start_result = started;
        }
    }
    OSSafeReleaseNULL(ranges);
    OSSafeReleaseNULL(memory);
    if (started) {
        activeDisplay = display;
        native_legacy_stage = 10;
#if defined(XNU_NATIVE_LEGACY_TRACE) && XNU_NATIVE_LEGACY_TRACE
        native_ui_probe_start();
#endif
        boot_progress_stage("DISPLAY: GOP MobileFramebuffer published");
    } else {
        native_legacy_stage = 6;
        if (attached) display->detach(nub);
        if (treeAttached) nub->detachFromParent(treeParent, gIODTPlane);
        if (nubStarted) nub->stop(parent);
        if (nubAttached) nub->detach(parent);
        OSSafeReleaseNULL(nub);
        display->release();
        boot_progress_stage("DISPLAY: GOP MobileFramebuffer start failed");
    }
    OSSafeReleaseNULL(treeParent);
}

extern "C" bool native_legacy_gop_mapping_observed(IOService *, IOMemoryMap *mapping,
                                                   uint32_t width, uint32_t height)
{
    PE_Video video = {};
    if (!width || !height || !mapping || PE_current_console(&video) || mapping->getPhysicalAddress() != video.v_baseAddr ||
        video.v_rowBytes > UINT64_MAX / height || mapping->getLength() != video.v_rowBytes * height ||
        width != video.v_width || height != video.v_height || video.v_rotate) return false;
    IORegistryEntry *chosen = IORegistryEntry::fromPath("/chosen", gIODTPlane);
    if (!chosen) return false;
    const uint32_t scale = 3, rotation = 0;
    OSData *scaleData = OSData::withBytes(&scale, sizeof(scale));
    OSData *rotationData = OSData::withBytes(&rotation, sizeof(rotation));
    bool result = scaleData && rotationData && chosen->setProperty("display-scale", scaleData) &&
        chosen->setProperty("display-rotation", rotationData);
    OSSafeReleaseNULL(scaleData);
    OSSafeReleaseNULL(rotationData);
    chosen->release();
    if (result) {
        native_legacy_gop_width = width; native_legacy_gop_height = height;
        FairladyGpuScanoutRegister(mapping, width, height, video.v_rowBytes);
    }
    return result;
}

extern "C" __attribute__((noreturn)) void native_legacy_backend_guard(unsigned slot, void *, void *caller)
{
    native_legacy_guard_slot = slot;
    panic("DISPLAY leaf=%u caller=%llx stage=%u client=%u/%x swap=%u/%u copy=%x retire=%u",
          slot, (unsigned long long)(uintptr_t)caller, native_legacy_stage,
          native_legacy_client_calls, (unsigned)native_legacy_client_status,
          native_legacy_swap_validation_calls, native_legacy_swap_validation_reason,
          (unsigned)native_legacy_transfer_status, native_legacy_retirement_calls);
}

extern "C" bool native_legacy_prepare_scanout(void)
{
    for (unsigned attempt = 0; attempt < 100; attempt++) {
        if (boot_progress_prepare_scanout()) return true;
        IOSleep(1);
    }
    return false;
}

extern "C" void native_legacy_transfer_observed(IOReturn status, const void *, uint64_t bytes)
{
    native_legacy_transfer_calls = native_legacy_transfer_calls + 1;
    native_legacy_transfer_status = status;
    native_legacy_transfer_bytes = bytes;
    if (status != kIOReturnSuccess) boot_progress_cancel_scanout();
    else boot_progress_scanout_complete();
}

extern "C" void native_legacy_scanout_line(char *buffer, size_t capacity)
{
    char kind = native_legacy_frame_kind == 1 ? 'B' : native_legacy_frame_kind == 0 ? 'S' : '?';
    snprintf(buffer, capacity, "HUD copy=%u/%x retire=%u sample=%c:%llu n=%u",
             native_legacy_transfer_calls, (unsigned)native_legacy_transfer_status,
             native_legacy_retirement_calls, kind, (unsigned long long)native_legacy_frame_pixels,
             native_legacy_frame_samples);
}

extern "C" void native_legacy_client_enter(task_t, uint32_t type)
{
    clientPid = proc_selfpid(); clientType = type;
    proc_selfname(clientName, sizeof(clientName));
    native_legacy_client_calls = native_legacy_client_calls + 1;
}
extern "C" void native_legacy_client_observed(IOReturn status, IOUserClient *client)
{
    if (status == kIOReturnSuccess && client)
        clientIds[native_legacy_client_returns % 8] = client->getRegistryEntryID();
    native_legacy_client_status = status;
    native_legacy_client_returns = native_legacy_client_returns + 1;
}
extern "C" void native_legacy_swap_validation_observed(bool accepted, unsigned reason, const void *, const void *)
{
#if XNU_FAIRLADY_SWAP_PATH
    display_swap_validation(&swapTrace, accepted);
#else
    (void)accepted;
#endif
    native_legacy_swap_validation_calls = native_legacy_swap_validation_calls + 1;
    native_legacy_swap_validation_reason = reason;
}
extern "C" void native_legacy_retirement_observed(IOService *) { native_legacy_retirement_calls = native_legacy_retirement_calls + 1; }
#if XNU_FAIRLADY_SWAP_PATH
extern "C" void native_legacy_swap_path_line(char *buffer, size_t capacity)
{
    DisplaySwapTrace snapshot = display_swap_snapshot(&swapTrace);
    char method[12], endpoint[12];
    snprintf(buffer, capacity, "SW5 c/l/d/e=%u/%u/%u/%u rc=%s/%s V=%u/%u why=%u",
             snapshot.entered, snapshot.locked, snapshot.dispatched, snapshot.endpoints,
             displayStatus(snapshot.method_status, method, sizeof(method)),
             displayStatus(snapshot.endpoint_status, endpoint, sizeof(endpoint)),
             snapshot.accepted, snapshot.validated, native_legacy_swap_validation_reason);
}
#endif
extern "C" void native_legacy_vsync_observed(unsigned event, unsigned hz)
{
    if (event < 6) native_legacy_vsync_events[event] = native_legacy_vsync_events[event] + 1;
    native_legacy_vsync_hz = hz;
}
extern "C" void native_legacy_frame_observed(unsigned kind, uint64_t count, uint64_t, uint64_t, uint64_t, uint64_t)
{
    native_legacy_frame_pixels = count;
    native_legacy_frame_kind = kind;
    native_legacy_frame_samples = native_legacy_frame_samples + 1;
}
extern "C" void native_legacy_frame_colors_observed(const uint32_t *, const uint64_t *, uint64_t) {}
extern "C" void native_legacy_surface_rejected(uint64_t, uint64_t, uint32_t, uint32_t, uint64_t, uint64_t, uint64_t) {}
extern "C" void native_legacy_copy_timing_observed(uint64_t, uint64_t) {}
extern "C" void native_legacy_swap_stage(unsigned) {}
extern "C" void native_legacy_registration_observed(IOService *) {}
extern "C" void native_legacy_pm_observed(unsigned, IOReturn, unsigned long) {}
extern "C" bool native_legacy_gpu_offer(void *display, IOMemoryDescriptor *memory, uint64_t stride, uint32_t width, uint32_t height)
{
    return FairladyGpuScanoutOffer(display, memory, stride, width, height);
}
extern "C" void native_legacy_gpu_fallback_observed(int status) { FairladyGpuScanoutFallback(status); }

