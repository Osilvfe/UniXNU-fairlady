#include "GpuUserWire.h"
#include "GpuComposePattern.h"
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
extern uint32_t fairlady_metal_probe(void (*mark)(unsigned));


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

static void *makeSurfaceLayout(const FgpuLayout *layout, unsigned *stage, uint32_t *status)
{
    *stage = 23;
    *status = 1;
    void *properties = CFDictionaryCreateMutable(0, 0, kCFTypeDictionaryKeyCallBacks, kCFTypeDictionaryValueCallBacks);
    if (!properties) return 0;
    const void *keys[] = {kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerRow,
        kIOSurfaceBytesPerElement, kIOSurfacePixelFormat, kIOSurfaceAllocSize, kIOSurfaceCacheMode};
    const int64_t values[] = {layout->width, layout->height, layout->rowBytes, 4,
        layout->pixelFormat, (int64_t)layout->bytes, 0};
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

static void *makeSurface(unsigned *stage, uint32_t *status)
{
    const FgpuLayout layout = {32, 32, 128, FGPU_BGRA8888, 0, FGPU_BO_BYTES};
    return makeSurfaceLayout(&layout, stage, status);
}

extern void fairlady_install_crash_handler(void);
extern volatile unsigned fgpuStage;

static int report(unsigned stage, uint32_t status)
{
    __atomic_store_n(&fgpuStage, stage, __ATOMIC_RELAXED);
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

static void metalMark(unsigned stage) { report(stage, 0); }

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

static FgpuFrame resourceFrame(const FgpuLayout *layout, unsigned paletteOffset)
{
    const uint32_t palette[] = {0xff13579bU, 0xffabcdefU, 0xff674521U, 0xff112233U};
    FgpuFrame frame = {0}; frame.count = 2;
    for (unsigned index = 0; index < 2; index++) {
        FgpuRect *rect = &frame.rects[index];
        rect->x = index ? layout->width / 2 : 0;
        rect->width = index ? layout->width - rect->x : layout->width / 2;
        rect->height = layout->height;
        rect->color = palette[(index + paletteOffset) & 3U];
    }
    return frame;
}

static int runResources(FgpuMachPort connection, uint64_t previousFence)
{
    FgpuCapabilities capabilities = {0};
    uint32_t status = call(connection, FGPU_CAPABILITIES, 0, 0, &capabilities, sizeof(capabilities));
    if (status || capabilities.version != FGPU_ABI || capabilities.flags != 15 ||
        capabilities.maxWidth != FGPU_MAX_WIDTH || capabilities.maxHeight != FGPU_MAX_HEIGHT ||
        capabilities.maxRowBytes != FGPU_MAX_ROW_BYTES || capabilities.rowAlignment != 64 ||
        capabilities.maxSurfaceBytes != FGPU_MAX_RESOURCE_BYTES || capabilities.maxBoBytes != FGPU_MAX_PRIVATE_BYTES ||
        capabilities.maxOffset != 4096 || capabilities.resourceSlots != 4 || capabilities.programSlots != 8 ||
        capabilities.rectangles != 4) return report(39, status ? status : 0xfffffffeU);
    const FgpuLayout layouts[] = {
        {1024, 256, 4096, FGPU_BGRA8888, 0, 1052672},
        {512, 512, 2112, FGPU_BGRA8888, 256, 1089536},
        {512, 384, 2048, FGPU_BGRA8888, 0, 790528},
        {720, 1280, 2944, FGPU_BGRA8888, 0, 3772416}
    };
    FgpuHandle resources[4] = {{0}}, programs[4][2] = {{{0}}};
    FgpuFrame frames[4] = {{0}};
    FgpuCpuMapping mappings[2] = {{0}};
    void *surfaces[4] = {0};
    volatile uint32_t *shared[4] = {0};
    uint64_t addresses[4] = {0}, fences[4] = {0};
    for (unsigned selected = 0; selected < 4; selected++) {
        const FgpuLayout *layout = &layouts[selected];
        const uint32_t initial = 0xa5c00000U | selected;
        const unsigned kind = selected < 2 ? FGPU_RESOURCE_BO : FGPU_RESOURCE_SURFACE;
        if (kind == FGPU_RESOURCE_SURFACE) {
            unsigned stage = 0;
            surfaces[selected] = makeSurfaceLayout(layout, &stage, &status);
            if (!surfaces[selected]) return report(40, status ? status : stage);
            if (IOSurfaceGetWidth(surfaces[selected]) != layout->width || IOSurfaceGetHeight(surfaces[selected]) != layout->height ||
                IOSurfaceGetBytesPerRow(surfaces[selected]) != layout->rowBytes || IOSurfaceGetAllocSize(surfaces[selected]) != layout->bytes ||
                IOSurfaceGetBytesPerElement(surfaces[selected]) != 4 || IOSurfaceGetPixelFormat(surfaces[selected]) != FGPU_BGRA8888)
                return report(40, 0xfffffffeU);
            status = IOSurfaceLock(surfaces[selected], 0, 0);
            if (status) return report(40, status);
            shared[selected] = IOSurfaceGetBaseAddress(surfaces[selected]);
            if (!shared[selected] || ((uintptr_t)shared[selected] & 4095)) return report(40, 0xfffffffdU);
            for (uint64_t word = 0; word < layout->bytes / 4; word++) shared[selected][word] = initial;
            status = IOSurfaceUnlock(surfaces[selected], 0, 0);
            if (status) return report(40, status);
        }
        const FgpuResourceCreate create = {FGPU_ABI, kind, initial, 0, (uintptr_t)shared[selected], *layout};
        report(40, 0);
        status = call(connection, FGPU_RESOURCE_CREATE, &create, sizeof(create), &resources[selected], sizeof(FgpuHandle));
        if (status || !resources[selected].handle || resources[selected].reserved) return report(40, status ? status : 0xfffffffeU);
        FgpuResourceInfo info = {0};
        status = call(connection, FGPU_RESOURCE_INFO, &resources[selected], sizeof(FgpuHandle), &info, sizeof(info));
        if (status || info.version != FGPU_ABI || info.handle != resources[selected].handle || info.kind != kind ||
            info.initialColor != initial || info.layout.width != layout->width || info.layout.height != layout->height ||
            info.layout.rowBytes != layout->rowBytes || info.layout.pixelFormat != layout->pixelFormat ||
            info.layout.offset != layout->offset || info.layout.bytes != layout->bytes || !info.gpuAddress ||
            (info.gpuAddress & 4095)) return report(41, status ? status : 0xfffffffeU);
        addresses[selected] = info.gpuAddress;
        for (unsigned previous = 0; previous < selected; previous++)
            if (addresses[previous] < info.gpuAddress + layout->bytes + 4096 &&
                info.gpuAddress < addresses[previous] + layouts[previous].bytes + 4096) return report(41, 0xfffffffdU);
        if (kind == FGPU_RESOURCE_BO) {
            report(49, 0);
            status = call(connection, FGPU_CPU_MAP, &resources[selected], sizeof(FgpuHandle),
                &mappings[selected], sizeof(FgpuCpuMapping));
            if (status || !mappings[selected].address || mappings[selected].bytes != layout->bytes ||
                (mappings[selected].address & 4095)) return report(49, status ? status : 0xfffffffeU);
            shared[selected] = (volatile uint32_t *)(uintptr_t)mappings[selected].address;
        }
        for (unsigned program = 0; program < 2; program++) {
            FgpuProgramCreate request = {0}; request.version = FGPU_ABI; request.handle = resources[selected].handle;
            request.frame = resourceFrame(layout, selected + program);
            report(42, 0);
            status = call(connection, FGPU_PROGRAM_CREATE, &request, sizeof(request), &programs[selected][program], sizeof(FgpuHandle));
            if (status || !programs[selected][program].handle || programs[selected][program].reserved)
                return report(42, status ? status : 0xfffffffeU);
            volatile uint32_t *uploaded = (volatile uint32_t *)&request;
            for (unsigned word = 0; word < sizeof(request) / 4; word++) uploaded[word] = 0xa5a5a5a5U;
        }
    }
    for (unsigned round = 0; round < 3; round++) {
        for (unsigned selected = 0; selected < 4; selected++) {
            const FgpuLayout *layout = &layouts[selected];
            const uint32_t initial = 0xa5c00000U | selected;
            const unsigned chosen = round & 1U;
            const FgpuFrame frame = resourceFrame(layout, selected + chosen);
            const FgpuRender render = {resources[selected].handle, programs[selected][chosen].handle, fences[selected]};
            FgpuFence fence = {0};
            report(43, 0);
            status = call(connection, FGPU_RENDER, &render, sizeof(render), &fence, sizeof(fence));
            if (status || fence.fence <= previousFence) return report(43, status ? status : 0xfffffffeU);
            previousFence = fences[selected] = fence.fence;
            const FgpuWait wait = {resources[selected].handle, 0, fence.fence};
            FgpuFence completed = {0};
            report(44, 0);
            status = call(connection, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &completed, sizeof(completed));
            if (status || completed.fence != fence.fence) return report(44, status ? status : 0xfffffffeU);
            frames[selected] = frame;
            report(50, 0);
            for (unsigned peer = 0; peer < 4; peer++) {
                FgpuResourceInfo info = {0};
                status = call(connection, FGPU_RESOURCE_INFO, &resources[peer], sizeof(FgpuHandle), &info, sizeof(info));
                if (status || info.gpuAddress != addresses[peer]) return report(50, status ? status : 0xfffffffeU);
                if (surfaces[peer]) {
                    status = IOSurfaceLock(surfaces[peer], 1, 0);
                    if (status) return report(50, status);
                }
                for (uint64_t word = 0; word < layouts[peer].bytes / 4; word++)
                    if (shared[peer][word] != fgpuFrameWord(&layouts[peer], &frames[peer], 0xa5c00000U | peer, word))
                        return report(50, (uint32_t)word + 1);
                if (surfaces[peer]) {
                    status = IOSurfaceUnlock(surfaces[peer], 1, 0);
                    if (status) return report(50, status);
                }
            }
            report(45, 0);
            const uint32_t offsets[] = {0, (uint32_t)(layout->offset / 4),
                (uint32_t)(layout->bytes / 8), (uint32_t)(layout->bytes / 4 - FGPU_PIXELS)};
            for (unsigned part = 0; part < 4; part++) {
                const FgpuResourceRead read = {resources[selected].handle, offsets[part], FGPU_PIXELS, 0};
                FgpuPixels pixels;
                status = call(connection, FGPU_RESOURCE_READ, &read, sizeof(read), &pixels, sizeof(pixels));
                if (status) return report(45, status);
                for (unsigned word = 0; word < FGPU_PIXELS; word++)
                    if (pixels.pixels[word] != fgpuFrameWord(layout, &frame, initial, offsets[part] + word))
                        return report(45, offsets[part] + word + 1);
            }
            const FgpuPresent present = {resources[selected].handle, selected, fence.fence};
            report(46, 0);
            status = call(connection, FGPU_RESOURCE_PRESENT, &present, sizeof(present), 0, 0);
            if (status) return report(46, status);
        }
    }
    report(47, 0);
    for (unsigned selected = 0; selected < 4; selected++) {
        for (unsigned program = 0; program < 2; program++) {
            status = call(connection, FGPU_PROGRAM_FREE, &programs[selected][program], sizeof(FgpuHandle), 0, 0);
            if (status) return report(47, status);
        }
        if (selected < 2) {
            status = call(connection, FGPU_CPU_UNMAP, &resources[selected], sizeof(FgpuHandle), 0, 0);
            if (status) return report(51, status);
        }
        status = call(connection, FGPU_RESOURCE_FREE, &resources[selected], sizeof(FgpuHandle), 0, 0);
        if (status) return report(47, status);
        if (surfaces[selected]) CFRelease(surfaces[selected]);
    }
    return 0;
}

static int runComposition(FgpuMachPort connection)
{
    const FgpuLayout layouts[3] = {
        {512, 384, 2048, FGPU_BGRA8888, 0, 790528},
        {320, 256, 1344, FGPU_BGRA8888, 256, 352256},
        {512, 384, 2112, FGPU_BGRA8888, 256, 819200}
    };
    FgpuHandle resources[3] = {{0}};
    void *surfaces[2] = {0};
    volatile uint32_t *shared[3] = {0};
    uint32_t status = 0;
    for (unsigned index = 0; index < 3; index++) {
        const FgpuLayout *layout = &layouts[index];
        const uint32_t initial = 0xc0a50000U | index;
        report(52, 0);
        if (index < 2) {
            unsigned stage = 0;
            surfaces[index] = makeSurfaceLayout(layout, &stage, &status);
            if (!surfaces[index]) return report(52, status ? status : stage);
            if (IOSurfaceGetBytesPerRow(surfaces[index]) != layout->rowBytes || IOSurfaceGetAllocSize(surfaces[index]) != layout->bytes)
                return report(52, 0xfffffffeU);
            status = IOSurfaceLock(surfaces[index], 0, 0);
            if (status) return report(52, status);
            shared[index] = IOSurfaceGetBaseAddress(surfaces[index]);
            if (!shared[index] || ((uintptr_t)shared[index] & 4095)) return report(52, 0xfffffffdU);
            for (uint64_t word = 0; word < layout->bytes / 4; word++) shared[index][word] = initial;
            status = IOSurfaceUnlock(surfaces[index], 0, 0);
            if (status) return report(52, status);
        }
        const FgpuResourceCreate create = {FGPU_ABI, index < 2 ? FGPU_RESOURCE_SURFACE : FGPU_RESOURCE_BO,
            initial, 0, (uintptr_t)shared[index], *layout};
        status = call(connection, FGPU_RESOURCE_CREATE, &create, sizeof(create), &resources[index], sizeof(FgpuHandle));
        if (status) return report(52, status);
        if (index < 2) {
            status = IOSurfaceLock(surfaces[index], 0, 0);
            if (status) return report(53, status);
            for (uint32_t vertical = 0; vertical < layout->height; vertical++)
                for (uint32_t horizontal = 0; horizontal < layout->width; horizontal++)
                    shared[index][layout->offset / 4 + (uint64_t)vertical * (layout->rowBytes / 4) + horizontal] =
                        fgpuProbeSourcePixel(index, horizontal, vertical);
            status = IOSurfaceUnlock(surfaces[index], 0, 0);
            if (status) return report(53, status);
            report(53, 0);
            status = call(connection, FGPU_SOURCE_COMMIT, &resources[index], sizeof(FgpuHandle), 0, 0);
            if (status) return report(53, status);
        }
    }
    FgpuCpuMapping mapping = {0};
    status = call(connection, FGPU_CPU_MAP, &resources[2], sizeof(FgpuHandle), &mapping, sizeof(mapping));
    if (status || !mapping.address || mapping.bytes != layouts[2].bytes) return report(52, status ? status : 0xfffffffeU);
    shared[2] = (volatile uint32_t *)(uintptr_t)mapping.address;
    uint64_t previous = 0;
    for (unsigned count = 1; count <= 4; count++) {
        FgpuCompose scene = {0};
        scene.version = FGPU_ABI; scene.handle = resources[2].handle; scene.count = count; scene.priorFence = previous;
        for (unsigned index = 0; index < count; index++) scene.layers[index] = fgpuProbeLayer(index, resources[index ? 1 : 0].handle);
        FgpuFence fence = {0};
        report(54, 0);
        status = call(connection, FGPU_COMPOSE, &scene, sizeof(scene), &fence, sizeof(fence));
        if (status || !fence.fence || fence.fence <= previous) return report(54, status ? status : 0xfffffffeU);
        previous = fence.fence;
        const FgpuWait wait = {resources[2].handle, 0, fence.fence};
        FgpuFence completed = {0};
        report(55, 0);
        status = call(connection, FGPU_RESOURCE_WAIT, &wait, sizeof(wait), &completed, sizeof(completed));
        if (status || completed.fence != fence.fence) return report(55, status ? status : 0xfffffffeU);
        report(56, 0);
        for (unsigned index = 0; index < 3; index++) {
            const FgpuLayout *layout = &layouts[index];
            if (index < 2) {
                status = IOSurfaceLock(surfaces[index], 1, 0);
                if (status) return report(56, status);
            }
            for (uint64_t word = 0; word < layout->bytes / 4; word++) {
                uint32_t horizontal = 0, vertical = 0;
                const int pixel = fgpuPixelCoordinates(layout, word, &horizontal, &vertical);
                const uint32_t expected = !pixel ? 0xc0a50000U | index : index < 2 ?
                    fgpuProbeSourcePixel(index, horizontal, vertical) : fgpuProbeScenePixel(count, horizontal, vertical);
                if (!fgpuCompositePixelEqual(shared[index][word], expected, index == 2 && pixel ? count - 1 : 0))
                    return report(56, (uint32_t)word + 1);
            }
            if (index < 2) {
                status = IOSurfaceUnlock(surfaces[index], 1, 0);
                if (status) return report(56, status);
            }
        }
        const FgpuResourceRead read = {resources[2].handle, (uint32_t)(layouts[2].offset / 4), FGPU_PIXELS, 0};
        FgpuPixels pixels;
        status = call(connection, FGPU_RESOURCE_READ, &read, sizeof(read), &pixels, sizeof(pixels));
        if (status) return report(56, status);
        for (unsigned word = 0; word < FGPU_PIXELS; word++) {
            const uint64_t absolute = layouts[2].offset / 4 + word;
            uint32_t horizontal = 0, vertical = 0;
            const int pixel = fgpuPixelCoordinates(&layouts[2], absolute, &horizontal, &vertical);
            const uint32_t expected = pixel ? fgpuProbeScenePixel(count, horizontal, vertical) : 0xc0a50002;
            if (!fgpuCompositePixelEqual(pixels.pixels[word], expected, pixel ? count - 1 : 0)) return report(56, word + 1);
        }
        const FgpuPresent present = {resources[2].handle, count - 1, fence.fence};
        status = call(connection, FGPU_RESOURCE_PRESENT, &present, sizeof(present), 0, 0);
        if (status) return report(56, status);
    }
    status = call(connection, FGPU_CPU_UNMAP, &resources[2], sizeof(FgpuHandle), 0, 0);
    if (status) return report(57, status);
    const unsigned releaseOrder[3] = {2, 0, 1};
    for (unsigned ordinal = 0; ordinal < 3; ordinal++) {
        const unsigned index = releaseOrder[ordinal];
        status = call(connection, FGPU_RESOURCE_FREE, &resources[index], sizeof(FgpuHandle), 0, 0);
        if (status) return report(57, status);
        if (index < 2) CFRelease(surfaces[index]);
    }
    return 0;
}

extern int memorystatus_control(uint32_t command, int32_t pid, uint32_t flags, void *buffer, size_t buffersize);
extern int getpid(void);

/* The diagnostic probe needs a bounded, explicit jetsam budget: the default
 * per-process limit kills it while the Metal runtime holds its command buffer. */
enum { kSetJetsamTaskLimit = 6, kProbeMemoryLimitMB = 1536 };

int main(void)
{
    fairlady_install_crash_handler();
    memorystatus_control(kSetJetsamTaskLimit, getpid(), kProbeMemoryLimitMB, 0, 0);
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
    if (runResources(connection, previousFence)) return 1;
    if (runComposition(connection)) return 1;
    const uint32_t metalStatus = fairlady_metal_probe(metalMark);
    if (metalStatus) report(metalStatus, metalStatus);
    const FgpuFinish finish = {16, 16, {0, 0}};
    status = call(connection, FGPU_FINISH, &finish, sizeof(finish), 0, 0);
    if (status) return report(20, status);
    status = IOServiceClose(connection);
    if (metalStatus) return report(metalStatus, metalStatus);
    return report(status ? 20 : 0x650f, status);
}

