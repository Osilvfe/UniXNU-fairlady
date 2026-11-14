#include <IOKit/IOService.h>
#include <kern/thread.h>
#include <libkern/c++/OSKext.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>

extern "C" {
extern kmod_info_t g_kernel_kmod_info;
extern volatile int native_owner_data_stage, native_owner_data_status;
extern volatile uint32_t fairlady_keys_stage, fairlady_touch_reports, fairlady_touch_sample;
extern volatile uint32_t fairlady_touch_bound, fairlady_touch_header;
extern volatile uint32_t fairlady_touch_frames, fairlady_touch_corrupt, fairlady_touch_version, fairlady_touch_command;
extern volatile int32_t fairlady_touch_result;
extern const char *volatile fairlady_touch_phase;
IOService *fairlady_touch_allocate(void);
void fairlady_touch_static_init(void) __asm__("__GLOBAL__sub_I_FairladyTouch.cpp");
}

static void fairlady_touch_thread(void *, wait_result_t)
{
    fairlady_touch_phase = "register";
    IOService *provider = IOService::getResourceService();
    if (!provider) {fairlady_touch_result = kIOReturnNotReady; return;}
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) {fairlady_touch_result = kIOReturnNotReady; return;}
    fairlady_touch_static_init();
    IOReturn result = OSMetaClass::postModLoad(handle);
    if (result) {fairlady_touch_result = result; return;}
    IOService *device = fairlady_touch_allocate();
    bool initialized = device && device->init();
    bool attached = initialized && device->attach(provider);
    bool started = attached && device->start(provider);
    if (!started) {
        if (attached) device->detach(provider);
        OSSafeReleaseNULL(device);
    }
}

extern "C" void fairlady_touch_start(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        unsigned requested = 0;
        PE_parse_boot_argn("fairlady-touch", &requested, sizeof(requested));
        enabled = requested == 1;
    }
    if (!enabled || native_owner_data_stage != 4 || native_owner_data_status || fairlady_keys_stage != 5) return;
    static unsigned attempted;
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&attempted, &expected, 1U, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    thread_t worker = THREAD_NULL;
    kern_return_t result = kernel_thread_start(fairlady_touch_thread, nullptr, &worker);
    if (!result) thread_deallocate(worker);
    else fairlady_touch_result = result;
}

extern "C" void fairlady_touch_progress_line(char *buffer, size_t capacity)
{
    snprintf(buffer, capacity, "TOUCH T%u/%02x %s r=%x v=%x n=%u f=%u b=%x e=%u",
        fairlady_touch_version, fairlady_touch_command, fairlady_touch_phase,
        (unsigned)fairlady_touch_result, fairlady_touch_sample, fairlady_touch_reports,
        fairlady_touch_frames, fairlady_touch_bound, fairlady_touch_corrupt);
}
