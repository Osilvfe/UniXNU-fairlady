#include <stdio.h>
#include <stdlib.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <mach/mach.h>
#include <mach/semaphore.h>
#include <unistd.h>
#include "MetalProbeMessage.h"
#include "MetalLibraryCheck.h"
#include "TurnipIdentity.generated.h"
#include <IOKit/IOKitLib.h>
#include <CoreFoundation/CoreFoundation.h>
typedef struct __IOSurface *IOSurfaceRef;
extern const CFStringRef kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerRow;
extern const CFStringRef kIOSurfaceBytesPerElement, kIOSurfacePixelFormat, kIOSurfaceAllocSize;
extern IOSurfaceRef IOSurfaceCreate(CFDictionaryRef);
extern void *IOSurfaceGetBaseAddress(IOSurfaceRef);
extern size_t IOSurfaceGetWidth(IOSurfaceRef), IOSurfaceGetHeight(IOSurfaceRef);
extern size_t IOSurfaceGetBytesPerRow(IOSurfaceRef), IOSurfaceGetAllocSize(IOSurfaceRef);
extern uint32_t IOSurfaceGetPixelFormat(IOSurfaceRef);
extern uint32_t IOSurfaceLock(IOSurfaceRef, uint32_t, uint32_t *);
extern uint32_t IOSurfaceUnlock(IOSurfaceRef, uint32_t, uint32_t *);
enum { kIOSurfaceLockReadOnly = 1 };
typedef struct NativeAdrenoAbiSubmitBuffer NativeAdrenoAbiSubmitBuffer;
#include "NativeAdrenoABI.h"
#include "reference/upstream/adreno-metal/bridge/NativeMetalBridge.h"

extern uint32_t nmb_fairlady_surface(const char *, void *, size_t, uint32_t, uint32_t, uint32_t, void (*)(unsigned));
extern uint32_t nmb_stage_digest(uint32_t *);

static uint32_t surface_probe(void (*mark)(unsigned))
{
    CFMutableDictionaryRef properties = CFDictionaryCreateMutable(NULL, 0,
        &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    if (!properties) return 0x6510;
    const CFStringRef keys[] = {kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerRow,
        kIOSurfaceBytesPerElement, kIOSurfacePixelFormat, kIOSurfaceAllocSize};
    const int64_t values[] = {64, 64, 256, 4, 0x42475241, 16384};
    for (unsigned index = 0; index < sizeof(values) / sizeof(values[0]); index++) {
        CFNumberRef number = CFNumberCreate(NULL, kCFNumberSInt64Type, values + index);
        if (!number) { CFRelease(properties); return 0x6510; }
        CFDictionarySetValue(properties, keys[index], number); CFRelease(number);
    }
    IOSurfaceRef surface = IOSurfaceCreate(properties);
    CFRelease(properties);
    if (!surface) return 0x6510;
    uint32_t status = 0x6510;
    if (IOSurfaceGetWidth(surface) == 64 && IOSurfaceGetHeight(surface) == 64 &&
        IOSurfaceGetBytesPerRow(surface) == 256 && IOSurfaceGetAllocSize(surface) >= 16384 &&
        IOSurfaceGetPixelFormat(surface) == 0x42475241 && !IOSurfaceLock(surface, 0, NULL)) {
        volatile uint32_t *pixels = IOSurfaceGetBaseAddress(surface);
        if (pixels) {
            for (unsigned index = 0; index < 4096; index++) pixels[index] = 0x5a5a5a5a;
            if (!IOSurfaceUnlock(surface, 0, NULL)) {
                status = nmb_fairlady_surface("/private/var/ngpu/libvulkan_freedreno.dylib",
                    (void *)pixels, IOSurfaceGetAllocSize(surface), 64, 64, 256, mark);
                if (!status) {
                    status = IOSurfaceLock(surface, kIOSurfaceLockReadOnly, NULL);
                    if (!status) {
                        pixels = IOSurfaceGetBaseAddress(surface);
                        if (!pixels) status = 0x651d;
                        else for (unsigned index = 0; index < 4096; index++) {
                            const uint32_t expected = index % 64 < 32 && index / 64 < 32 ? 0xffff3300 : 0xff0000ff;
                            if (pixels[index] != expected) { status = 0x651d; break; }
                        }
                        const uint32_t unlock = IOSurfaceUnlock(surface, kIOSurfaceLockReadOnly, NULL);
                        if (!status && unlock) status = unlock;
                    }
                }
            }
        } else IOSurfaceUnlock(surface, 0, NULL);
    }
    CFRelease(surface);
    return status;
}

/* The survey line, kept so the failure message can carry it: the file is
 * rewritten once the wait ends, and the earlier line would otherwise be the
 * only record of whether `nanosleep` with a remainder pointer works. */
static char sleep_report[32];
static void (*sync_counters)(uint64_t *);

/* Records which blocking primitives this userland actually honours. The probe
 * rewrites this file with its real failure message later; the kernel re-reads
 * it every poll, so the HUD follows. */
static void sleep_survey(void)
{
    struct timespec one_millisecond = {0, 1000000};
    struct timespec one_second = {1, 0};
    struct timespec remaining = {0, 0};
    const int milliseconds = nanosleep(&one_millisecond, NULL) ? errno : 0;
    const int whole_seconds = nanosleep(&one_second, NULL) ? errno : 0;
    const int with_remainder = nanosleep(&one_millisecond, &remaining) ? errno : 0;
    const int microseconds = usleep(1000) ? errno : 0;
    mach_port_t semaphore = MACH_PORT_NULL;
    const int created = semaphore_create(mach_task_self(), &semaphore, SYNC_POLICY_FIFO, 0);
    const mach_timespec_t one_tick = {0, 1000000};
    const int waited = created == KERN_SUCCESS ? semaphore_timedwait(semaphore, one_tick) : created;
    char message[96] = {0};
    snprintf(message, sizeof(message), "SLP m=%x s=%x r=%x u=%x c=%x t=%x",
        milliseconds, whole_seconds, with_remainder, microseconds, created, waited);
    snprintf(sleep_report, sizeof(sleep_report), "r=%x", with_remainder);
    const int descriptor = open("/private/var/ngpu/metal-error.txt", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (descriptor >= 0) {
        write(descriptor, message, sizeof(message));
        close(descriptor);
    }
}

/* The runtime publishes its live progress here: the kernel re-reads the file
 * every poll, so the HUD follows a wait instead of showing only its end. */
void fairlady_metal_publish(const char *text)
{
    char content[80] = {0};
    snprintf(content, sizeof(content), "%.70s", text ? text : "");
    if (sync_counters) {
        uint64_t values[10] = {0};
        sync_counters(values);
        const size_t used = strlen(content);
        if (used < sizeof(content) - 1)
            snprintf(content + used, sizeof(content) - used, " Q=%llu/%llu/%llu",
                (unsigned long long)values[7], (unsigned long long)values[8],
                (unsigned long long)values[9]);
    }
    char line[96] = {0};
    if (sleep_report[0])
        snprintf(line, sizeof(line), "%s | %s", sleep_report, content);
    else
        snprintf(line, sizeof(line), "%s", content);
    const int descriptor = open("/private/var/ngpu/metal-error.txt", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (descriptor >= 0) {
        const ssize_t written = write(descriptor, line, sizeof(line));
        (void)written;
        close(descriptor);
    }
}

uint32_t fairlady_metal_probe(void (*mark)(unsigned))
{
    sleep_survey();
    /* Keep the runtime's stage ring: without it a timeout says only where the command
     * buffer stopped, not where the scheduler's thread did. Read once, before the device. */
    setenv("SHENG_DIAG", "1", 1);
    setenv("TU_DARWIN_SERVICE", "NativeAdrenoGpuPublished", 1);
    setenv("TU_DARWIN_OPEN_TYPE", "0", 1);
    setenv("TU_DEBUG", "sysmem,noubwc", 1);
    struct NmbSelftest result = {0};
    char message[96] = {0};
    const int invalid = fairlady_metal_library_check("/private/var/ngpu/libvulkan_freedreno.dylib",
        fairladyTurnipBytes, fairladyTurnipSha256, message);
    void *library = invalid ? NULL : dlopen("/private/var/ngpu/libvulkan_freedreno.dylib", RTLD_NOW | RTLD_LOCAL);
    if (library) sync_counters = dlsym(library, "tu_fairlady_sync_counters");
    uint32_t status = invalid ? 0x6501 : 0;
    if (invalid) {
        status = 0x6501;
    } else if (!library) {
        status = 0x6501;
        fairlady_metal_message(message, dlerror());
    } else if (!dlsym(library, "vkGetInstanceProcAddr")) {
        status = 0x6501;
        fairlady_metal_message(message, dlerror());
    } else {
        status = nmb_selftest("/private/var/ngpu/libvulkan_freedreno.dylib",
            "/private/var/ngpu/metal-cache", NULL, 0, mark, &result);
        fairlady_metal_message(message, result.message);
        if (status == 0x6501 && strstr(result.message, "Vulkan(")) {
            uint32_t (*error_text)(char *, uint32_t) = dlsym(library, "tu_fairlady_boot_error");
            char backend_message[96] = {0};
            if (error_text && error_text(backend_message, sizeof(backend_message)))
                fairlady_metal_message(message, backend_message);
        }
    }
    if (status) {
        uint32_t digest[5] = {0};
        if (nmb_stage_digest(digest)) {
            char suffix[48] = {0};
            snprintf(suffix, sizeof(suffix), " ST=%u/%u SB=%u/%u/%u",
                digest[0], digest[1], digest[2], digest[3], digest[4]);
            const size_t used = strlen(message);
            if (used < sizeof(message) - 1)
                snprintf(message + used, sizeof(message) - used, "%s", suffix);
        }
    }
    if (status && library) {
        void (*counters)(uint64_t *) = dlsym(library, "tu_fairlady_sync_counters");
        uint64_t values[10] = {0};
        if (counters) {
            counters(values);
            char suffix[64] = {0};
            snprintf(suffix, sizeof(suffix), " Q=%llu/%llu/%llu W=%llu/%llu/%llu",
                (unsigned long long)values[7], (unsigned long long)values[8],
                (unsigned long long)values[9],
                (unsigned long long)values[0], (unsigned long long)values[1],
                (unsigned long long)values[2]);
            const size_t used = strlen(message);
            if (used < sizeof(message) - 1)
                snprintf(message + used, sizeof(message) - used, "%s", suffix);
        }
    }
    if (!status && (result.compute_bad || result.render_bad || result.import_bad)) status = 0x65fd;
    if (!status) status = surface_probe(mark);
    if (status) {
        if (!message[0]) fairlady_metal_message(message, "IOSurface or pixel validation failed");
        char line[96] = {0};
        if (sleep_report[0]) snprintf(line, sizeof(line), "%s | %s", sleep_report, message);
        else memcpy(line, message, sizeof(line));
        const int descriptor = open("/private/var/ngpu/metal-error.txt", O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
        if (descriptor >= 0) {
            const ssize_t written = write(descriptor, line, sizeof(line));
            if (written != (ssize_t)sizeof(message)) fprintf(stderr, "Metal error text write failed\n");
            close(descriptor);
        }
    }
    fprintf(stderr, "Metal/Turnip stage=%x bad=%u/%u/%u message=%.*s\n", status,
        result.compute_bad, result.render_bad, result.import_bad, (int)sizeof(message), message);
    io_service_t service = IOServiceGetMatchingService(0, IOServiceMatching("NativeAdrenoGpuPublished"));
    io_connect_t connection = 0;
    if (service) {
        if (!IOServiceOpen(service, mach_task_self(), 0, &connection)) {
            struct NativeAdrenoAbiNote note = {0};
            note.kind = status ? status : 0x650f;
            note.count = 3;
            note.words[0] = result.compute_bad + result.render_bad + result.import_bad;
            note.words[1] = result.stage; note.words[2] = status;
            IOConnectCallStructMethod(connection, NativeAdrenoMethodNote, &note, sizeof(note), NULL, NULL);
            IOServiceClose(connection);
        }
        IOObjectRelease(service);
    }
    return status;
}
