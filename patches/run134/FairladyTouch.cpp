#include "OriginalHidDeviceABI.h"
#include "TouchPlatform.h"
#include "RpmhGuard.h"
#include "upstream/SmmuTakeover.h"
#include "upstream/Reports.h"
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOCatalogue.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOTimerEventSource.h>
#include <libkern/c++/OSArray.h>
#include <libkern/c++/OSBoolean.h>
#include <libkern/c++/OSDictionary.h>
#include <libkern/c++/OSNumber.h>
#include <libkern/c++/OSString.h>
#include <libkern/c++/OSUnserialize.h>
extern "C" {
#include "upstream/GeniSpi.h"
#include "upstream/S3910.h"
volatile int32_t fairlady_touch_result = -1;
volatile uint32_t fairlady_touch_sample, fairlady_touch_reports, fairlady_touch_bound, fairlady_touch_header;
volatile uint32_t fairlady_touch_frames, fairlady_touch_corrupt, fairlady_touch_version, fairlady_touch_command;
volatile uint32_t fairlady_touch_contacts, fairlady_touch_last_x, fairlady_touch_last_y, fairlady_touch_last_slot;
const char *volatile fairlady_touch_phase = "off";
}

struct TouchWindow {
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
    void release() {registers = nullptr; OSSafeReleaseNULL(mapping);}
    static uint32_t read(void *context, uint32_t offset)
    {
        uint32_t value = static_cast<TouchWindow *>(context)->registers[offset / 4];
        __asm__ volatile("dmb sy" ::: "memory");
        return value;
    }
    static void write(void *context, uint32_t offset, uint32_t value)
    {
        static_cast<TouchWindow *>(context)->registers[offset / 4] = value;
        __asm__ volatile("dsb sy" ::: "memory");
    }
    static void delay(void *, unsigned microseconds) {IODelay(microseconds);}
    fairlady_spmi_io io() {return {this, read, write, delay};}
};

static void touch_cache(void *buffer, size_t bytes, unsigned operation)
{
    uint64_t control;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(control));
    uintptr_t line = 4ULL << ((control >> 16) & 15), end = reinterpret_cast<uintptr_t>(buffer) + bytes;
    for (uintptr_t address = reinterpret_cast<uintptr_t>(buffer) & ~(line - 1); address < end; address += line) {
        if (operation == 0) __asm__ volatile("dc cvac, %0" :: "r"(address) : "memory");
        else if (operation == 1) __asm__ volatile("dc civac, %0" :: "r"(address) : "memory");
        else __asm__ volatile("dc ivac, %0" :: "r"(address) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}
static void touch_clean(void *, void *buffer, size_t bytes) {touch_cache(buffer, bytes, 0);}
static void touch_clean_invalidate(void *, void *buffer, size_t bytes) {touch_cache(buffer, bytes, 1);}
static void touch_invalidate(void *, void *buffer, size_t bytes) {touch_cache(buffer, bytes, 2);}

class FairladyTouch final : public IOHIDDevice {
    OSDeclareDefaultStructors(FairladyTouch)
    TouchWindow gcc, serial, wrapper, smmu, database, rsc, core, mapping, owner, observer, writer, pins[6];
    IOBufferMemoryDescriptor *dmaMemory = nullptr;
    IOWorkLoop *loop = nullptr;
    IOTimerEventSource *timer = nullptr;
    IOService *events = nullptr;
    geni_spi spi = {};
    s3910 controller = {};
    s3910_frame previous = {};
    uint32_t savedPins[6] = {}, savedReset = 0;
    unsigned configuredPins = 0;
    bool active = false, timerAdded = false, dmaExposed = false, engineConfigured = false, hidStarted = false;

    static void phase(const char *name, uint32_t sample = 0)
    {
        fairlady_touch_sample = sample;
        fairlady_touch_phase = name;
    }
    IOService *findEvents(IORegistryEntry *parent, unsigned depth)
    {
        if (!depth) return nullptr;
        OSIterator *iterator = parent->getChildIterator(gIOServicePlane);
        if (!iterator) return nullptr;
        IOService *found = nullptr;
        while (OSObject *object = iterator->getNextObject()) {
            IORegistryEntry *entry = OSDynamicCast(IORegistryEntry, object);
            if (!entry) continue;
            if (entry->metaCast("IOHIDEventDriver")) {
                found = OSDynamicCast(IOService, entry);
                if (found && found->isInactive()) found = nullptr;
                if (found) found->retain();
            } else found = findEvents(entry, depth - 1);
            if (found) break;
        }
        iterator->release();
        return found;
    }
    IOReturn bindEvents()
    {
        if (events && events->isInactive()) OSSafeReleaseNULL(events);
        if (!events) events = findEvents(this, 4);
        uint32_t bound = 0;
        if (events && !events->isInactive()) {
            bound = 1;
            OSNumber *page = OSDynamicCast(OSNumber, events->getProperty("PrimaryUsagePage"));
            OSNumber *usage = OSDynamicCast(OSNumber, events->getProperty("PrimaryUsage"));
            if (page && usage && page->unsigned32BitValue() == 13 && usage->unsigned32BitValue() == 4) bound |= 2;
            if (events->getProperty("Built-In") == kOSBooleanTrue) bound |= 4;
            if (events->getProperty("DisplayIntegrated") == kOSBooleanTrue) bound |= 8;
            OSDictionary *digitizer = OSDynamicCast(OSDictionary, events->getProperty("Digitizer"));
            if (digitizer && digitizer->getObject("collectionDispatch") == kOSBooleanTrue) bound |= 16;
        }
        fairlady_touch_bound = bound;
        return bound == 31 ? kIOReturnSuccess : kIOReturnNotReady;
    }
    IOReturn send(const s3910_frame &frame)
    {
        IOReturn result = bindEvents();
        if (result) return result;
        uint8_t bytes[62];
        s3910_hid_report(&frame, &previous, bytes);
        IOBufferMemoryDescriptor *report = IOBufferMemoryDescriptor::withBytes(bytes, sizeof(bytes), kIODirectionNone);
        if (!report) return kIOReturnNoMemory;
        result = handleReport(report, 0, 0);
        report->release();
        if (!result) {
            previous = frame;
            __atomic_fetch_add(&fairlady_touch_reports, 1U, __ATOMIC_RELAXED);
        }
        return result;
    }
    void releaseContacts()
    {
        bool held = false;
        for (const auto &contact : previous.contact) held |= contact.active != 0;
        if (!held) return;
        s3910_frame release = {};
        send(release);
    }
    int transfer(const uint8_t *transmit, uint8_t *receive, size_t bytes)
    {
        if (spi.use_dma) dmaExposed = true;
        int result = geni_spi_transfer(&spi, transmit, receive, bytes, 0);
        fairlady_touch_version = controller.version;
        fairlady_touch_command = controller.command;
        if (result) fairlady_touch_sample = spi.snap_irq;
        else if (receive && !fairlady_touch_header) {
            uint32_t header = 0;
            for (unsigned index = 0; index < bytes && index < 4; index++) header |= (uint32_t)receive[index] << (index * 8);
            fairlady_touch_header = header;
        }
        return result;
    }
    static int readTouch(void *context, uint8_t *buffer, size_t bytes)
    {
        if (!buffer || !bytes) return -22;
        uint8_t dummy[S3910_PAYLOAD_MAX + 7];
        if (bytes > sizeof(dummy)) return -90;
        memset(dummy, 0xff, bytes);
        return static_cast<FairladyTouch *>(context)->transfer(dummy, buffer, bytes);
    }
    static int writeTouch(void *context, const uint8_t *buffer, size_t bytes)
    {
        return static_cast<FairladyTouch *>(context)->transfer(buffer, nullptr, bytes);
    }
    static void sleepTouch(void *, unsigned milliseconds) {IOSleep(milliseconds);}
    int setupDma()
    {
        phase("DMA");
        dmaMemory = IOBufferMemoryDescriptor::inTaskWithOptions(kernel_task,
            static_cast<IOOptionBits>(kIODirectionInOut) | static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous) |
            static_cast<IOOptionBits>(kIOMemoryMapperNone), 8192, 4096);
        if (!dmaMemory) return -12;
        IOByteCount contiguous = 0;
        uint64_t physical = dmaMemory->getPhysicalSegment(0, &contiguous, kIOMemoryMapperNone);
        auto buffer = static_cast<uint8_t *>(dmaMemory->getBytesNoCopy());
        if (!buffer || !physical || (physical & 4095) || contiguous < 8192) return -14;
        phase("SMMU");
        if (!smmu.map(0x15000000, 0x100000)) return -12;
        auto read = [this](unsigned offset) {return TouchWindow::read(&smmu, offset);};
        auto write = [this](unsigned offset, uint32_t value) {TouchWindow::write(&smmu, offset, value);};
        unsigned count = read(0x20) & 255U;
        if (!count || count > 128) return -95;
        for (unsigned slot = 0; slot < count; slot++) {
            uint32_t match = read(0x800 + slot * 4);
            if ((match & 0x80000000U) && !((match ^ 0x523U) & 0xffffU & ~((match >> 16) & 0x7fffU))) {
                fairlady_touch_sample = match;
                return -16;
            }
        }
        UfsSmmuPlan plan = planUfsSmmu(0x523, physical, 8192, read);
        fairlady_touch_sample = (plan.slot << 16) | plan.bank;
        if (plan.error || configureUfsSmmu(plan, 0x523, read, write)) return -16;
        write(0x70, 0);
        unsigned attempt = 0;
        while (read(0x74) & 1U) {if (++attempt == 10000) return -110; IODelay(10);}
        memset(buffer, 0, 8192);
        touch_cache(buffer, 8192, 1);
        spi.use_dma = 1;
        spi.dma = {nullptr, touch_clean, touch_clean_invalidate, touch_invalidate,
                   buffer, buffer + 4096, physical, physical + 4096, 4096};
        return 0;
    }
    int setupPower()
    {
        FairladyRpmhGuard guard;
        if (!guard) { phase("RPMH-lock"); return -16; }
        phase("VDDI");
        if (!database.map(0x81c60000, 0x20000) || !rsc.map(0x18920000, 0x10000)) return -12;
        auto db = database.io(), power = rsc.io();
        uint32_t address = 0, sample = 0;
        int result = fairlady_touch_vddi_address(&db, &address);
        if (!result) result = fairlady_touch_vddi(&power, address, &sample);
        fairlady_touch_sample = result ? sample : address;
        if (result) return result;
        phase("AVDD");
        if (!core.map(0x0c400000, 0x3000) || !mapping.map(0x0c403000, 0x8000) ||
            !owner.map(0x0c42a000, 0x8000) || !observer.map(0x0c4c0000, 0x400000) ||
            !writer.map(0x0c900000, 0x400000)) return -12;
        uint32_t version = TouchWindow::read(&core, 0);
        if (version < 0x80000000U || version >= 0x90000000U) return -19;
        unsigned channels = TouchWindow::read(&core, 4) & 0x1fffU;
        auto map_io = mapping.io(), owner_io = owner.io(), read_io = observer.io(), write_io = writer.io();
        result = fairlady_touch_avdd(&map_io, &owner_io, &read_io, &write_io, channels, &sample);
        fairlady_touch_sample = sample;
        if (!result) IOSleep(20);
        return result;
    }
    int setup()
    {
        phase("clock");
        if (!gcc.map(0x00100000, 0xb0000)) return -12;
        auto clock = gcc.io();
        unsigned select = 0;
        int result = fairlady_touch_clock(&clock, &select);
        if (result) return result;
        phase("GENI");
        if (!serial.map(0x01a80000, 0x4000) || !wrapper.map(0x01ac0000, 0x2000)) return -12;
        spi.se = {&serial, TouchWindow::read, TouchWindow::write, TouchWindow::delay};
        spi.wrapper = {&wrapper, TouchWindow::read, TouchWindow::write, TouchWindow::delay};
        result = geni_spi_read_info(&spi);
        fairlady_touch_sample = (spi.info.fw_revision << 8) | (spi.info.if_disable & 255);
        if (result || spi.info.protocol != GENI_PROTO_SPI) return result ? result : -71;
        if (spi.info.geni_status & (GENI_STATUS_M_ACTIVE | (1U << 12))) return -16;
        if (spi.info.fifo_disabled) {result = setupDma(); if (result) return result;}
        phase("SPI");
        spi.poll_limit = 20000;
        spi.poll_only = spi.use_dma ? 2 : 1;
        result = geni_spi_init(&spi);
        if (!result) engineConfigured = true;
        if (!result) result = geni_spi_setup(&spi, 0, 0);
        if (!result) result = geni_spi_set_clock(&spi, 9600000, 19200000, select);
        if (result) return result;
        uint32_t delay = TouchWindow::read(&serial, 0x278);
        TouchWindow::write(&serial, 0x278, (delay & ~0xfffffU) | (50U << 10));
        if ((TouchWindow::read(&serial, 0x278) & 0xfffffU) != (50U << 10)) return -5;
        result = setupPower();
        if (result) return result;
        phase("pins");
        const unsigned numbers[] = {48, 49, 50, 51, 159, 158};
        for (unsigned index = 0; index < 6; index++) {
            if (!pins[index].map(0x0f100000ULL + numbers[index] * 0x1000, 0x1000)) return -12;
            savedPins[index] = TouchWindow::read(&pins[index], 0);
            if (index == 4) {
                savedReset = TouchWindow::read(&pins[index], 4) & 2U;
                TouchWindow::write(&pins[index], 4, 2);
            }
            uint32_t config = fairlady_touch_pin(index, savedPins[index]);
            TouchWindow::write(&pins[index], 0, config);
            configuredPins++;
            if (TouchWindow::read(&pins[index], 0) != config) return -5;
        }
        phase("reset");
        TouchWindow::write(&pins[4], 4, 0); IOSleep(10);
        TouchWindow::write(&pins[4], 4, 2); IOSleep(300);
        controller.bus = {this, readTouch, writeTouch, sleepTouch};
        phase("TouchComm");
        result = s3910_start(&controller);
        fairlady_touch_version = controller.version;
        fairlady_touch_command = controller.command;
        phase(controller.stage, controller.detail);
        return result;
    }
    void cleanup()
    {
        active = false;
        if (timer) {timer->cancelTimeout(); if (timerAdded) loop->removeEventSource(timer);}
        timerAdded = false;
        OSSafeReleaseNULL(timer); OSSafeReleaseNULL(loop); OSSafeReleaseNULL(events);
        for (unsigned index = 0; index < configuredPins; index++) {
            if (index == 4) TouchWindow::write(&pins[index], 4, savedReset);
            TouchWindow::write(&pins[index], 0, savedPins[index]);
        }
        configuredPins = 0;
        for (auto &pin : pins) pin.release();
        if (engineConfigured) TouchWindow::write(&serial, SE_IRQ_EN, 0);
        engineConfigured = false;
        if (dmaExposed) dmaMemory = nullptr;
        OSSafeReleaseNULL(dmaMemory);
        serial.release(); wrapper.release(); smmu.release(); gcc.release(); database.release(); rsc.release();
        core.release(); mapping.release(); owner.release(); observer.release(); writer.release();
    }
    static void tick(OSObject *object, IOTimerEventSource *)
    {
        auto device = static_cast<FairladyTouch *>(object);
        if (!device->active) return;
        unsigned delay = 8;
        if (fairlady_touch_bound != 31) device->bindEvents();
        if (!(TouchWindow::read(&device->pins[5], 4) & 1U)) {
            s3910_frame frame = {};
            int result = s3910_poll(&device->controller, &frame);
            fairlady_touch_corrupt = device->controller.corrupt_reports;
            if (result == 1) {
                __atomic_fetch_add(&fairlady_touch_frames, 1U, __ATOMIC_RELAXED);
                unsigned mask = 0;
                for (unsigned index = 0; index < S3910_CONTACTS; index++) if (frame.contact[index].active) mask |= 1U << index;
                if (mask) {
                    unsigned slot = 0;
                    while (slot < S3910_CONTACTS && !frame.contact[slot].active) slot++;
                    if (slot < S3910_CONTACTS) {
                        fairlady_touch_last_x = frame.contact[slot].x;
                        fairlady_touch_last_y = frame.contact[slot].y;
                        fairlady_touch_last_slot = slot;
                    }
                    __atomic_fetch_add(&fairlady_touch_contacts, 1U, __ATOMIC_RELAXED);
                }
                phase("report", mask);
                fairlady_touch_result = device->send(frame);
            } else if (result == -74 && device->controller.version == 1 && device->controller.code == 0xfe &&
                       device->controller.stage && !strcmp(device->controller.stage, "corrupt")) {
                device->releaseContacts();
                phase("recover", device->controller.detail);
                fairlady_touch_result = result;
                delay = s3910_recovery_delay_ms(&device->controller);
            } else if (result < 0) {
                device->releaseContacts();
                phase(device->controller.stage, device->controller.detail);
                fairlady_touch_result = result;
                device->active = false;
                return;
            }
        } else if (!fairlady_touch_reports) {
            phase("ATTN", 1);
            fairlady_touch_result = device->bindEvents();
        }
        device->timer->setTimeoutMS(delay);
    }
public:
    IOWorkLoop *getWorkLoop() const override {return loop;}
    OSString *newTransportString() const override {return OSString::withCString("SPI");}
    OSString *newProductString() const override {return OSString::withCString("Fairlady S3910");}
    IOReturn newReportDescriptor(IOMemoryDescriptor **output) const override
    {
        if (!output) return kIOReturnBadArgument;
        *output = IOBufferMemoryDescriptor::withBytes(touchDescriptor, sizeof(touchDescriptor), kIODirectionNone);
        return *output ? kIOReturnSuccess : kIOReturnNoMemory;
    }
    bool start(IOService *provider) override
    {
        loop = IOWorkLoop::workLoop();
        if (!loop) {fairlady_touch_result = kIOReturnNoMemory; return false;}
        const char xml[] = "<array><dict>"
            "<key>IOClass</key><string>IOHIDEventDriver</string>"
            "<key>IOProviderClass</key><string>IOHIDInterface</string>"
            "<key>CFBundleIdentifier</key><string>com.apple.iokit.IOHIDFamily</string>"
            "<key>HIDDefaultBehavior</key><string></string>"
            "<key>Transport</key><string>SPI</string>"
            "<key>IOPropertyMatch</key><dict><key>Product</key><string>Fairlady S3910</string></dict>"
            "<key>DeviceUsagePairs</key><array><dict><key>DeviceUsagePage</key><integer>13</integer>"
            "<key>DeviceUsage</key><integer>4</integer></dict></array>"
            "<key>PrimaryUsagePage</key><integer>13</integer><key>PrimaryUsage</key><integer>4</integer>"
            "<key>Built-In</key><true/><key>DisplayIntegrated</key><true/>"
            "<key>DigitizerCollectionDispatch</key><true/></dict></array>";
        OSObject *object = OSUnserializeXML(xml);
        OSArray *personalities = OSDynamicCast(OSArray, object);
        bool matched = personalities && gIOCatalogue && gIOCatalogue->addDrivers(personalities, false);
        OSSafeReleaseNULL(object);
        if (!matched || !setProperty("Built-In", true) || !setProperty("HIDDefaultBehavior", true) ||
            !setProperty("DisplayIntegrated", true) || !setProperty("DigitizerCollectionDispatch", true)) {
            fairlady_touch_result = kIOReturnUnsupported; cleanup(); return false;
        }
        int result = setup();
        if (result) {fairlady_touch_result = result; cleanup(); return false;}
        phase("HID");
        if (!IOHIDDevice::start(provider)) {fairlady_touch_result = kIOReturnError; cleanup(); return false;}
        hidStarted = true;
        timer = IOTimerEventSource::timerEventSource(this, tick);
        timerAdded = timer && loop->addEventSource(timer) == kIOReturnSuccess;
        if (!timerAdded) {
            fairlady_touch_result = kIOReturnNoResources;
            IOHIDDevice::stop(provider); hidStarted = false; cleanup(); return false;
        }
        active = true; phase("ready"); fairlady_touch_result = 0;
        timer->setTimeoutMS(1);
        return true;
    }
    void stop(IOService *provider) override
    {
        active = false;
        if (timer) timer->cancelTimeout();
        if (hidStarted) {releaseContacts(); IOHIDDevice::stop(provider); hidStarted = false;}
        cleanup();
    }
    void free() override {cleanup(); IOHIDDevice::free();}
};

OSDefineMetaClassAndStructors(FairladyTouch, IOHIDDevice)
extern "C" IOService *fairlady_touch_allocate(void) {return new FairladyTouch;}
