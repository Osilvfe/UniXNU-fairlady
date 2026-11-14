#include "OriginalHidDeviceABI.h"
#include "SpmiV8.h"
#include "upstream/Buttons.h"
#include "upstream/Reports.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/c++/OSString.h>
#include <kern/clock.h>

extern "C" {
volatile uint32_t fairlady_keys_stage, fairlady_keys_sample, fairlady_keys_reports;
volatile uint32_t fairlady_keys_mask, fairlady_keys_bound, fairlady_keys_channels;
volatile int32_t fairlady_keys_result = -1;
volatile int32_t fairlady_keys_pon = -1, fairlady_keys_gpio = -1;
}

struct FairladyInputWindow {
    IOMemoryMap *mapping = nullptr;
    volatile uint32_t *registers = nullptr;
    bool map(uint64_t address, unsigned bytes)
    {
        IODeviceMemory *memory = IODeviceMemory::withRange(address, bytes);
        mapping = memory ? memory->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
        OSSafeReleaseNULL(memory);
        registers = mapping ? reinterpret_cast<volatile uint32_t *>(mapping->getVirtualAddress()) : nullptr;
        return registers != nullptr;
    }
    void release()
    {
        registers = nullptr;
        OSSafeReleaseNULL(mapping);
    }
    static uint32_t read(void *context, uint32_t offset)
    {
        uint32_t value = static_cast<FairladyInputWindow *>(context)->registers[offset / 4];
        __asm__ volatile("dmb sy" ::: "memory");
        return value;
    }
    static void write(void *context, uint32_t offset, uint32_t value)
    {
        static_cast<FairladyInputWindow *>(context)->registers[offset / 4] = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
    static void delay(void *, unsigned microseconds) { IODelay(microseconds); }
    fairlady_spmi_io io() { return {this, read, write, delay}; }
};

class FairladyButtons final : public IOHIDDevice {
    OSDeclareDefaultStructors(FairladyButtons)
    FairladyInputWindow core, mapping, owner, observer;
    IOWorkLoop *loop = nullptr;
    IOTimerEventSource *timer = nullptr;
    IOService *events = nullptr;
    pagani_button_filter debounce = {};
    unsigned channels = 0;
    int pon = -1, gpio = -1;
    uint8_t previous = 0;
    bool active = false, timerAdded = false;

    IOService *findEvents(IORegistryEntry *parent, unsigned depth)
    {
        if (!depth) return nullptr;
        OSIterator *iterator = parent->getChildIterator(gIOServicePlane);
        if (!iterator) return nullptr;
        IOService *found = nullptr;
        while (OSObject *object = iterator->getNextObject()) {
            IORegistryEntry *child = OSDynamicCast(IORegistryEntry, object);
            if (!child) continue;
            if (child->metaCast("IOHIDEventDriver")) {
                found = OSDynamicCast(IOService, child);
                if (found) found->retain();
            } else found = findEvents(child, depth - 1);
            if (found) break;
        }
        iterator->release();
        return found;
    }

    int setup()
    {
        fairlady_keys_stage = 2;
        if (!core.map(0x0c400000, 0x3000)) return -12;
        uint32_t version = core.registers[0];
        fairlady_keys_sample = version;
        if (version < 0x80000000U || version >= 0x90000000U) return -19;
        channels = core.registers[1] & 0x1fffU;
        fairlady_keys_channels = channels;
        if (!channels || channels > 8192) return -22;
        if (!mapping.map(0x0c403000, 0x8000) || !owner.map(0x0c42a000, 0x8000) ||
            !observer.map(0x0c4c0000, 0x400000)) return -12;
        fairlady_keys_stage = 3;
        auto map_io = mapping.io(), owner_io = owner.io();
        pon = fairlady_spmi_find(&map_io, &owner_io, channels, 0x013, 0);
        gpio = fairlady_spmi_find(&map_io, &owner_io, channels, 0x18d, 0);
        fairlady_keys_pon = pon; fairlady_keys_gpio = gpio;
        if (pon < 0 || gpio < 0) return pon < 0 ? pon : gpio;
        auto read_io = observer.io();
        uint8_t subtype = 0, type = 0;
        int result = fairlady_spmi_read8(&read_io, channels, pon, 5, &subtype);
        fairlady_keys_sample = subtype;
        if (result || subtype != 9) return result ? result : -19;
        result = fairlady_spmi_read8(&read_io, channels, gpio, 4, &type);
        if (!result) result = fairlady_spmi_read8(&read_io, channels, gpio, 5, &subtype);
        fairlady_keys_sample = ((uint32_t)type << 8) | subtype;
        if (result || type != 0x10 || subtype < 0x10 || subtype > 0x13) return result ? result : -19;
        uint8_t mode = 0, enabled = 0;
        result = fairlady_spmi_read8(&read_io, channels, gpio, 0x40, &mode);
        if (!result) result = fairlady_spmi_read8(&read_io, channels, gpio, 0x46, &enabled);
        fairlady_keys_sample = ((uint32_t)mode << 8) | enabled;
        if (result || (mode & 3U) || !(enabled & 0x80U)) return result ? result : -19;
        return 0;
    }

    IOReturn send(uint8_t mask)
    {
        if (!events) events = findEvents(this, 4);
        fairlady_keys_bound = events && !events->isInactive();
        if (!fairlady_keys_bound) return kIOReturnNotReady;
        uint8_t bytes[] = {2, mask};
        IOBufferMemoryDescriptor *report = IOBufferMemoryDescriptor::withBytes(bytes, sizeof(bytes), kIODirectionNone);
        if (!report) return kIOReturnNoMemory;
        IOReturn result = handleReport(report, 0, 0);
        report->release();
        if (!result) __atomic_fetch_add(&fairlady_keys_reports, 1U, __ATOMIC_RELAXED);
        return result;
    }

    static void tick(OSObject *object, IOTimerEventSource *)
    {
        auto device = static_cast<FairladyButtons *>(object);
        if (!device->active) return;
        uint8_t pon_value = 0, gpio_value = 0xff;
        auto read_io = device->observer.io();
        int result = fairlady_spmi_read8(&read_io, device->channels, device->pon, 0x10, &pon_value);
        if (!result) result = fairlady_spmi_read8(&read_io, device->channels, device->gpio, 0x10, &gpio_value);
        fairlady_keys_sample = ((uint32_t)pon_value << 8) | gpio_value;
        uint64_t absolute, nanoseconds;
        clock_get_uptime(&absolute);
        absolutetime_to_nanoseconds(absolute, &nanoseconds);
        uint8_t mask = pagani_buttons_filter(&device->debounce, !result,
            pagani_buttons(pon_value, gpio_value), nanoseconds / 1000000);
        if (mask != device->previous || !fairlady_keys_bound) {
            IOReturn submitted = device->send(mask);
            fairlady_keys_result = result ? result : submitted;
            if (!submitted) {device->previous = mask; fairlady_keys_mask = mask;}
        } else fairlady_keys_result = result;
        device->timer->setTimeoutMS(16);
    }

    void cleanup()
    {
        active = false;
        if (timer) {timer->cancelTimeout(); if (timerAdded) loop->removeEventSource(timer);}
        timerAdded = false;
        OSSafeReleaseNULL(timer); OSSafeReleaseNULL(loop); OSSafeReleaseNULL(events);
        observer.release(); owner.release(); mapping.release(); core.release();
    }

public:
    IOWorkLoop *getWorkLoop() const override { return loop; }
    OSString *newTransportString() const override { return OSString::withCString("SPMI"); }
    OSString *newProductString() const override { return OSString::withCString("Fairlady PMIC buttons"); }
    IOReturn newReportDescriptor(IOMemoryDescriptor **output) const override
    {
        if (!output) return kIOReturnBadArgument;
        *output = IOBufferMemoryDescriptor::withBytes(buttonsDescriptor, sizeof(buttonsDescriptor), kIODirectionNone);
        return *output ? kIOReturnSuccess : kIOReturnNoMemory;
    }
    bool start(IOService *provider) override
    {
        loop = IOWorkLoop::workLoop();
        if (!loop) {fairlady_keys_result = kIOReturnNoMemory; return false;}
        int result = setup();
        if (result) {fairlady_keys_result = result; cleanup(); return false;}
        if (!setProperty("Built-In", true) || !setProperty("HIDDefaultBehavior", true)) {cleanup(); return false;}
        fairlady_keys_stage = 4;
        if (!IOHIDDevice::start(provider)) {fairlady_keys_result = kIOReturnError; cleanup(); return false;}
        timer = IOTimerEventSource::timerEventSource(this, tick);
        timerAdded = timer && loop->addEventSource(timer) == kIOReturnSuccess;
        if (!timerAdded) {fairlady_keys_result = kIOReturnNoResources; IOHIDDevice::stop(provider); cleanup(); return false;}
        active = true; fairlady_keys_stage = 5; fairlady_keys_result = 0;
        timer->setTimeoutMS(1);
        return true;
    }
    void stop(IOService *provider) override
    {
        active = false;
        if (timer) timer->cancelTimeout();
        send(0);
        IOHIDDevice::stop(provider);
        cleanup();
    }
    void free() override { cleanup(); IOHIDDevice::free(); }
};

OSDefineMetaClassAndStructors(FairladyButtons, IOHIDDevice)
extern "C" IOService *fairlady_buttons_allocate(void) { return new FairladyButtons; }
