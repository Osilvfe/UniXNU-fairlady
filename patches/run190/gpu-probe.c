#include "GpuUserWire.h"
#include <stddef.h>

typedef uint32_t FgpuMachPort;
extern FgpuMachPort mach_task_self_;
extern void *IOServiceMatching(const char *);
extern FgpuMachPort IOServiceGetMatchingService(FgpuMachPort, void *);
extern uint32_t IOServiceOpen(FgpuMachPort, FgpuMachPort, uint32_t, FgpuMachPort *);
extern uint32_t IOServiceClose(FgpuMachPort);
extern uint32_t IOObjectRelease(FgpuMachPort);
extern uint32_t IOConnectCallStructMethod(FgpuMachPort, uint32_t, const void *, size_t, void *, size_t *);
extern int usleep(unsigned);
extern int open(const char *, int, ...);
extern int close(int);
extern long write(int, const void *, size_t);


extern void *CFDictionaryCreateMutable(void *, long, const void *, const void *);
extern void CFDictionarySetValue(void *, const void *, const void *);
extern void *CFNumberCreate(void *, int, const void *);
extern void CFRelease(const void *);
extern const unsigned char kCFTypeDictionaryKeyCallBacks[], kCFTypeDictionaryValueCallBacks[];
extern const void *kIOSurfaceWidth, *kIOSurfaceHeight, *kIOSurfaceBytesPerRow, *kIOSurfaceBytesPerElement;
extern const void *kIOSurfacePixelFormat, *kIOSurfaceAllocSize, *kIOSurfaceCacheMode;
extern void *IOSurfaceCreate(void *);
extern void *IOSurfaceGetBaseAddress(void *);
extern size_t IOSurfaceGetWidth(void *), IOSurfaceGetHeight(void *), IOSurfaceGetBytesPerRow(void *);
extern size_t IOSurfaceGetBytesPerElement(void *), IOSurfaceGetAllocSize(void *);
extern uint32_t IOSurfaceGetPixelFormat(void *);
extern uint32_t IOSurfaceLock(void *, uint32_t, uint32_t *);
extern uint32_t IOSurfaceUnlock(void *, uint32_t, uint32_t *);

static void *makeSurface(unsigned *stage, uint32_t *status)
{
    *stage = 23;
    *status = 1;
    void *properties = CFDictionaryCreateMutable(0, 0, kCFTypeDictionaryKeyCallBacks, kCFTypeDictionaryValueCallBacks);
    if (!properties) return 0;
    const void *keys[] = {kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerRow,
        kIOSurfaceBytesPerElement, kIOSurfacePixelFormat, kIOSurfaceAllocSize, kIOSurfaceCacheMode};
    const int64_t values[] = {32, 32, 128, 4, FGPU_BGRA8888, FGPU_BO_BYTES, 0};
    for (unsigned index = 0; index < sizeof(values) / sizeof(values[0]); index++) {
        *stage = 24;
        *status = index + 1;
        void *number = CFNumberCreate(0, 4, &values[index]);
        if (!number) { CFRelease(properties); return 0; }
        CFDictionarySetValue(properties, keys[index], number);
        CFRelease(number);
    }
    *stage = 25;
    *status = 0;
    void *surface = IOSurfaceCreate(properties);
    CFRelease(properties);
    return surface;
}

static int report(unsigned stage, uint32_t status)
{
    char message[] = "FGPU stage=00000000 status=00000000\n";
    const char *digits = "0123456789abcdef";
    for (unsigned index = 0; index < 8; index++) {
        message[11 + index] = digits[(stage >> ((7 - index) * 4)) & 15];
        message[27 + index] = digits[(status >> ((7 - index) * 4)) & 15];
    }
    const int descriptor = open("/private/var/ngpu/fgpu-report.txt", 0x701, 0600);
    if (descriptor >= 0) { write(descriptor, message, sizeof(message) - 1); close(descriptor); }
    return status ? 1 : 0;
}

static uint32_t call(FgpuMachPort connection, unsigned method, const void *input, size_t inputBytes,
    void *output, size_t outputBytes)
{
    for (unsigned attempt = 0; attempt < 200; attempt++) {
        size_t actual = outputBytes;
        const uint32_t status = IOConnectCallStructMethod(connection, method, input, inputBytes, output, &actual);
        if (!status) return actual == outputBytes ? 0 : 0xffffffffU;
        if (status != 0xe00002d5U) return status;
        usleep(1000);
    }
    return 0xe00002d5U;
}

static int reportSurfaceFailure(FgpuMachPort connection, unsigned stage, uint32_t status, unsigned trap)
{
    FgpuInfo observed = {0};
    if (!call(connection, FGPU_QUERY, 0, 0, &observed, sizeof(observed)) &&
        observed.surfaceMethod == trap + 1 && observed.surfaceError == status)
        return report(60 + trap, status);
    return report(stage, status);
}

int main(void)
{
    const int marker = open("/private/var/ngpu/.fgpu-probe-once", 0xb01, 0600);
    if (marker < 0) return 0;
    close(marker);
    report(1, 0);
    FgpuMachPort service = 0, connection = 0;
    for (unsigned attempt = 0; attempt < 120; attempt++) {
        service = IOServiceGetMatchingService(0, IOServiceMatching("FairladyGpu2D"));
        if (service) break;
        usleep(500000);
    }
    if (!service) return report(2, 0xffffffffU);
    uint32_t status = 0;
    for (unsigned attempt = 0; attempt < 200; attempt++) {
        status = IOServiceOpen(service, mach_task_self_, 0, &connection);
        if (!status) break;
        usleep(10000);
    }
    IOObjectRelease(service);
    if (status || !connection) return report(3, status ? status : 0xffffffffU);
    FgpuInfo info = {0};
    status = call(connection, FGPU_QUERY, 0, 0, &info, sizeof(info));
    if (status || info.version != FGPU_ABI || info.flags != (FGPU_R32_UINT_FILL | FGPU_READBACK | FGPU_HOST_IMPORT | FGPU_CPU_PRESENT | FGPU_INDIRECT | FGPU_COMMAND_RESOURCES | FGPU_MULTI_IB | FGPU_PERSISTENT_COMMANDS) ||
        info.width != 32 || info.height != 32 || info.bytes != FGPU_BO_BYTES || info.objects != FGPU_OBJECTS)
        return report(4, status ? status : 0xfffffffeU);
    FgpuHandle handles[2] = {{0}};
    const FgpuAlloc allocate = {FGPU_ABI, 0};
    for (unsigned index = 0; index < 2; index++) {
        status = call(connection, FGPU_ALLOC, &allocate, sizeof(allocate), &handles[index], sizeof(handles[index]));
        if (status || !handles[index].handle || handles[index].reserved) return report(5, status ? status : 0xfffffffeU);
    }
    if (handles[0].handle == handles[1].handle) return report(5, 0xfffffffdU);
    const uint32_t colors[8] = {0xff112233U, 0xff674521U, 0xffabcdefU, 0xff13579bU,
        0xff2468acU, 0xff347890U, 0xffbada55U, 0xffcc77eeU};
    uint64_t previousFence = 0;
    for (unsigned round = 0; round < 8; round++) {
        const FgpuFill fill = {handles[round & 1U].handle, colors[round], {0, 0}};
        FgpuFence fence = {0};
        status = call(connection, FGPU_FILL, &fill, sizeof(fill), &fence, sizeof(fence));
        if (status || fence.fence <= previousFence) return report(6, status ? status : 0xfffffffeU);
        previousFence = fence.fence;
        FgpuPixels pixels;
        status = call(connection, FGPU_READ, &handles[round & 1U], sizeof(FgpuHandle), &pixels, sizeof(pixels));
        if (status) return report(7, status);
        for (unsigned index = 0; index < FGPU_PIXELS; index++)
            if (pixels.pixels[index] != colors[round]) return report(8, index + 1);
    }
    for (unsigned index = 0; index < 2; index++) {
        status = call(connection, FGPU_FREE, &handles[index], sizeof(FgpuHandle), 0, 0);
        if (status) return report(9, status);
    }
    void *surfaces[2] = {0};
    const uint32_t initial[2] = {0xcca50000U, 0xcca50001U};
    report(12, 0);
    FgpuMachPort surfaceService = IOServiceGetMatchingService(0, IOServiceMatching("IOSurfaceRoot"));
    if (!surfaceService) return report(22, 0xffffffffU);
    FgpuMachPort surfaceConnection = 0;
    status = IOServiceOpen(surfaceService, mach_task_self_, 0, &surfaceConnection);
    IOObjectRelease(surfaceService);
    if (status || !surfaceConnection) return report(22, status ? status : 0xffffffffU);
    status = IOServiceClose(surfaceConnection);
    if (status) return report(22, status);
    for (unsigned index = 0; index < 2; index++) {
        unsigned stage = 0;
        surfaces[index] = makeSurface(&stage, &status);
        if (!surfaces[index]) {
            if (stage == 25) {
                FgpuInfo observed = {0};
                const uint32_t query = call(connection, FGPU_QUERY, 0, 0, &observed, sizeof(observed));
                if (query) return report(25, query);
                if (observed.surfaceMethod && observed.surfaceMethod <= 64 && observed.surfaceError)
                    return report(31 + observed.surfaceMethod, observed.surfaceError);
            }
            return report(stage, status ? status : index + 1);
        }
        if (IOSurfaceGetWidth(surfaces[index]) != 32 || IOSurfaceGetHeight(surfaces[index]) != 32 ||
            IOSurfaceGetBytesPerRow(surfaces[index]) != 128 ||
            IOSurfaceGetBytesPerElement(surfaces[index]) != 4 ||
            IOSurfaceGetAllocSize(surfaces[index]) != FGPU_BO_BYTES ||
            IOSurfaceGetPixelFormat(surfaces[index]) != FGPU_BGRA8888)
            return report(13, index + 1);
        status = IOSurfaceLock(surfaces[index], 0, 0);
        if (status) return reportSurfaceFailure(connection, 26, status, 2);
        volatile uint32_t *pixels = IOSurfaceGetBaseAddress(surfaces[index]);
        if (!pixels || ((uintptr_t)pixels & 4095)) return report(13, 0xfffffffdU);
        for (unsigned pixel = 0; pixel < FGPU_BO_BYTES / 4; pixel++) pixels[pixel] = initial[index];
        status = IOSurfaceUnlock(surfaces[index], 0, 0);
        if (status) return reportSurfaceFailure(connection, 27, status, 3);
        const FgpuImport import = {(uintptr_t)pixels, FGPU_BO_BYTES, FGPU_ABI,
            32, 32, 128, FGPU_BGRA8888, initial[index], {0, 0}};
        report(14, 0);
        status = call(connection, FGPU_IMPORT, &import, sizeof(import), &handles[index], sizeof(handles[index]));
        if (status || !handles[index].handle || handles[index].reserved)
            return report(14, status ? status : 0xfffffffeU);
    }
    if (handles[0].handle == handles[1].handle) return report(14, 0xfffffffdU);
    const uint32_t palette[4] = {0xff13579bU, 0xffabcdefU, 0xff674521U, 0xff112233U};
    FgpuHandle commands[FGPU_BATCH_MAX][FGPU_BATCH_MAX] = {{{0}}};
    for (unsigned parts = 1; parts <= FGPU_BATCH_MAX; parts++) {
        for (unsigned part = 0; part < parts; part++) {
            FgpuCommandCreate request = {0};
            request.version = FGPU_ABI; request.color = palette[part];
            request.first = fgpuPatternFirst(parts, part); request.pixels = fgpuPatternCount(parts, part);
            request.words = FGPU_IB_WORDS;
            if (!fgpuIbBuildRange(request.color, FGPU_IB_TARGET, FGPU_IB_FENCE, FGPU_IB_STAMP,
                    request.first, request.pixels, request.commands)) return report(36, 0xfffffffeU);
            report(36, 0);
            status = call(connection, FGPU_COMMAND_CREATE, &request, sizeof(request), &commands[parts - 1][part], sizeof(FgpuHandle));
            if (status || !commands[parts - 1][part].handle || commands[parts - 1][part].reserved)
                return report(36, status ? status : 0xfffffffeU);
            volatile uint32_t *uploaded = request.commands;
            for (unsigned index = 0; index < FGPU_IB_CAPACITY; index++) uploaded[index] = 0xa5a5a5a5U;
            request.color = 0;
        }
    }
    const unsigned batchSizes[8] = {1, 2, 3, 4, 4, 3, 2, 1};
    uint64_t surfaceFences[2] = {0, 0};
    for (unsigned round = 0; round < 8; round++) {
        const unsigned selected = round & 1U;
        const unsigned parts = batchSizes[round];
        FgpuPattern pattern = {parts, {0, 0, 0, 0}};
        for (unsigned part = 0; part < parts; part++) pattern.colors[part] = palette[part];
        FgpuFence fence = {0};
        FgpuBatchSubmit submitted = {0};
        submitted.handle = handles[selected].handle; submitted.version = FGPU_ABI; submitted.count = parts;
        submitted.priorFence = surfaceFences[selected];
        for (unsigned part = 0; part < parts; part++) submitted.commands[part] = commands[parts - 1][part].handle;
        report(37, 0);
        status = call(connection, FGPU_BATCH, &submitted, sizeof(submitted), &fence, sizeof(fence));
        if (status || fence.fence <= previousFence) return report(37, status ? status : 0xfffffffeU);
        previousFence = fence.fence;
        const FgpuWait wait = {handles[selected].handle, 0, fence.fence};
        FgpuFence completed = {0};
        report(35, 0);
        status = call(connection, FGPU_WAIT, &wait, sizeof(wait), &completed, sizeof(completed));
        if (status || completed.fence != fence.fence) return report(35, status ? status : 0xfffffffeU);
        surfaceFences[selected] = fence.fence;
        status = IOSurfaceLock(surfaces[selected], 1, 0);
        if (status) return reportSurfaceFailure(connection, 28, status, 2);
        const volatile uint32_t *pixels = IOSurfaceGetBaseAddress(surfaces[selected]);
        if (!pixels) return report(16, 0xfffffffdU);
        for (unsigned index = 0; index < FGPU_BO_BYTES / 4; index++)
            if (pixels[index] != (index < FGPU_PIXELS ? fgpuPatternPixel(&pattern, index) : initial[selected]))
                return report(17, index + 1);
        status = IOSurfaceUnlock(surfaces[selected], 1, 0);
        if (status) return reportSurfaceFailure(connection, 29, status, 3);
        FgpuPixels readback;
        status = call(connection, FGPU_READ, &handles[selected], sizeof(FgpuHandle), &readback, sizeof(readback));
        if (status) return report(18, status);
        for (unsigned index = 0; index < FGPU_PIXELS; index++)
            if (readback.pixels[index] != fgpuPatternPixel(&pattern, index)) return report(18, index + 1);
        const FgpuPresent present = {handles[selected].handle, round & 3U, fence.fence};
        report(30, 0);
        status = call(connection, FGPU_PRESENT, &present, sizeof(present), 0, 0);
        if (status) return report(30, status);
    }
    report(19, 0);
    for (unsigned index = 0; index < 2; index++) {
        status = call(connection, FGPU_FREE, &handles[index], sizeof(FgpuHandle), 0, 0);
        if (status) return report(19, status);
        CFRelease(surfaces[index]);
    }
    for (unsigned parts = 1; parts <= FGPU_BATCH_MAX; parts++) {
        for (unsigned part = 0; part < parts; part++) {
            report(38, 0);
            status = call(connection, FGPU_COMMAND_FREE, &commands[parts - 1][part], sizeof(FgpuHandle), 0, 0);
            if (status) return report(38, status);
        }
    }
    const FgpuFinish finish = {16, 16, {0, 0}};
    status = call(connection, FGPU_FINISH, &finish, sizeof(finish), 0, 0);
    if (status) return report(20, status);
    status = IOServiceClose(connection);
    return report(21, status);
}
