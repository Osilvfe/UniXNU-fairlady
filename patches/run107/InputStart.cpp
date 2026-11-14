#include <IOKit/IOService.h>
#include <libkern/c++/OSKext.h>
#include <kern/thread.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>

extern "C" {
extern kmod_info_t g_kernel_kmod_info;
extern volatile int native_owner_data_stage, native_owner_data_status;
extern volatile uint32_t fairlady_keys_stage, fairlady_keys_sample, fairlady_keys_reports;
extern volatile uint32_t fairlady_keys_mask, fairlady_keys_bound, fairlady_keys_channels;
extern volatile int32_t fairlady_keys_result, fairlady_keys_pon, fairlady_keys_gpio;
IOService *fairlady_buttons_allocate(void);
void fairlady_buttons_static_init(void) __asm__("__GLOBAL__sub_I_FairladyButtons.cpp");
}

static void fairlady_input_thread(void *, wait_result_t)
{
    fairlady_keys_stage = 1;
    IOReturn status = OSKext::loadKextWithIdentifier("com.apple.iokit.IOHIDFamily", true, false,
        kOSKextExcludeNone, kOSKextExcludeNone, nullptr);
    if (!status) status = OSKext::loadKextWithIdentifier("com.apple.iokit.IOHIDEventDriver", true, false,
        kOSKextExcludeNone, kOSKextExcludeNone, nullptr);
    if (status) {fairlady_keys_result = status; return;}
    IOService *provider = IOService::getResourceService();
    if (!provider) {fairlady_keys_result = kIOReturnNotReady; return;}
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) {fairlady_keys_result = kIOReturnNotReady; return;}
    fairlady_buttons_static_init();
    status = OSMetaClass::postModLoad(handle);
    if (status) {fairlady_keys_result = status; return;}
    IOService *device = fairlady_buttons_allocate();
    bool initialized = device && device->init();
    bool attached = initialized && device->attach(provider);
    bool started = attached && device->start(provider);
    if (!started) {
        if (attached) device->detach(provider);
        OSSafeReleaseNULL(device);
        return;
    }
}

extern "C" void fairlady_input_start(void)
{
    static int enabled = -1;
    if (enabled < 0) {
        unsigned requested = 0;
        PE_parse_boot_argn("fairlady-input", &requested, sizeof(requested));
        enabled = requested == 1;
    }
    if (!enabled || native_owner_data_stage != 4 || native_owner_data_status) return;
    static unsigned attempted;
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&attempted, &expected, 1U, false, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    thread_t worker = THREAD_NULL;
    kern_return_t result = kernel_thread_start(fairlady_input_thread, nullptr, &worker);
    if (!result) thread_deallocate(worker);
    else fairlady_keys_result = result;
}

extern "C" void fairlady_input_progress_line(char *buffer, size_t capacity)
{
    snprintf(buffer, capacity, "KEYS s=%u r=%x p/g=%d/%d v=%x m=%x n=%u b=%u",
        fairlady_keys_stage, (unsigned)fairlady_keys_result, fairlady_keys_pon, fairlady_keys_gpio,
        fairlady_keys_sample, fairlady_keys_mask, fairlady_keys_reports, fairlady_keys_bound);
}
