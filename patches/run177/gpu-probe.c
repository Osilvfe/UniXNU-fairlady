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
    if (status || info.version != FGPU_ABI || info.flags != (FGPU_R32_UINT_FILL | FGPU_READBACK) ||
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
    const FgpuFinish finish = {8, 8, {0, 0}};
    status = call(connection, FGPU_FINISH, &finish, sizeof(finish), 0, 0);
    if (status) return report(10, status);
    status = IOServiceClose(connection);
    return report(11, status);
}
