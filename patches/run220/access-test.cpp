#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>

using task_t = void *;
using IOReturn = uint32_t;
static bool authorized;
static unsigned authorizationCalls;
static task_t current_task() { return reinterpret_cast<task_t>(1); }
extern "C" int fairlady_gpu_probe_authorized(void) { authorizationCalls++; return authorized; }
struct MetaClass {
    const char *name;
    const char *getClassName() const { return name; }
};
struct IOService {
    MetaClass meta;
    IOService *provider = nullptr;
    const MetaClass *getMetaClass() const { return &meta; }
    IOService *getProvider() const { return provider; }
};
using IOUserClient = IOService;
using io_object_t = IOService *;
using mach_port_name_t = uint32_t;
static io_object_t lookupObject;
static unsigned lookupCalls, releaseCalls;
static io_object_t iokit_lookup_connect_ref_current_task(mach_port_name_t reference)
{
    lookupCalls++;
    return reference == 7 ? lookupObject : nullptr;
}
static void iokit_remove_connect_reference(io_object_t object)
{
    assert(object && object == lookupObject);
    releaseCalls++;
}
#define OSDynamicCast(className, object) (object)

#include "GpuSurfaceAccess.h"
struct mach_call_args { uint64_t arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8, arg9; };
#include "SurfaceMachGate.h"

@PARSER@

int main()
{
    IOService gpu = {{"FairladyGpu2D"}}, surface = {{"IOSurfaceRoot"}};
    IOUserClient gpuClient = {{"FairladyGpu2DClient"}}, surfaceClient = {{"IOSurfaceRootUserClient"}};
    gpuClient.provider = &gpu;
    surfaceClient.provider = &surface;
    authorized = true;
    assert(fairlady_gpu_open_grant(&gpu, current_task(), 0));
    assert(fairlady_gpu_open_grant(&surface, current_task(), 0));
    assert(authorizationCalls == 2);
    for (const char *name : {"IOSurfaceRootX", "IOWatchdog", "FairladyGpu2DClient", "FairladyGpu2DX"}) {
        IOService other = {{name}};
        assert(!fairlady_gpu_open_grant(&other, current_task(), 0));
    }
    for (auto *service : {&gpu, &surface}) {
        assert(!fairlady_gpu_open_grant(service, nullptr, 0));
        assert(!fairlady_gpu_open_grant(service, reinterpret_cast<task_t>(2), 0));
        assert(!fairlady_gpu_open_grant(service, current_task(), 1));
    }
    assert(!fairlady_gpu_open_grant(nullptr, current_task(), 0));
    assert(authorizationCalls == 2);
    authorized = false;
    assert(!fairlady_gpu_open_grant(&gpu, current_task(), 0));
    assert(!fairlady_gpu_open_grant(&surface, current_task(), 0));
    assert(fairlady_gpu_client_grant(&gpu, &gpuClient));
    assert(fairlady_gpu_client_grant(&surface, &surfaceClient));
    assert(!fairlady_gpu_client_grant(&gpu, &surfaceClient));
    assert(!fairlady_gpu_client_grant(&surface, &gpuClient));
    assert(!fairlady_gpu_client_grant(nullptr, &surfaceClient));
    assert(!fairlady_gpu_client_grant(&surface, nullptr));
    IOUserClient other = {{"IOSurfaceRootUserClientX"}};
    assert(!fairlady_gpu_client_grant(&surface, &other));
    fairlady_gpu_surface_observed(&surfaceClient, 0, 0xe00002e2U);
    assert(!fairlady_gpu_surface_result());
    authorized = true;
    fairlady_gpu_surface_observed(&other, 0, 0xe00002e2U);
    fairlady_gpu_surface_observed(&gpuClient, 0, 0xe00002e2U);
    fairlady_gpu_surface_observed(nullptr, 0, 0xe00002e2U);
    fairlady_gpu_surface_observed(&surfaceClient, 64, 0xe00002e2U);
    assert(!fairlady_gpu_surface_result());
    fairlady_gpu_surface_observed(&surfaceClient, 0, 0xe00002e2U);
    assert(fairlady_gpu_surface_result() == ((UINT64_C(1) << 32) | 0xe00002e2U));
    authorized = false;
    fairlady_gpu_surface_observed(&surfaceClient, 13, 0xe00002bcU);
    assert(fairlady_gpu_surface_result() == ((UINT64_C(1) << 32) | 0xe00002e2U));
    authorized = true;
    fairlady_gpu_surface_observed(&surfaceClient, 13, 0);
    assert(fairlady_gpu_surface_result() == (UINT64_C(14) << 32));
    lookupObject = &surfaceClient;
    mach_call_args arguments = {7, 2, 5, 0, 0x1000, 0, 0, 0, 0};
    assert(fairlady_gpu_surface_mach_gate(100, &arguments));
    arguments.arg2 = 3;
    arguments.arg4 = 1;
    arguments.arg5 = 0;
    assert(fairlady_gpu_surface_mach_gate(100, &arguments));
    assert(lookupCalls == 2 && releaseCalls == 2);
    for (unsigned number = 0; number < 128; number++)
        if (number != 100) assert(!fairlady_gpu_surface_mach_gate(number, &arguments));
    assert(!fairlady_gpu_surface_mach_gate(100, nullptr));
    for (unsigned index = 0; index < 8; index++) {
        mach_call_args invalid = arguments;
        uint64_t *fields[] = {&invalid.arg1, &invalid.arg2, &invalid.arg3, &invalid.arg4,
            &invalid.arg5, &invalid.arg6, &invalid.arg7, &invalid.arg8};
        *fields[index] = UINT64_MAX;
        assert(!fairlady_gpu_surface_mach_gate(100, &invalid));
    }
    arguments.arg1 = 8;
    assert(!fairlady_gpu_surface_mach_gate(100, &arguments));
    arguments.arg1 = 7;
    arguments.arg5 = 0x1001;
    assert(!fairlady_gpu_surface_mach_gate(100, &arguments));
    arguments.arg5 = 0;
    authorized = false;
    assert(!fairlady_gpu_surface_mach_gate(100, &arguments));
    assert(lookupCalls == 2 && releaseCalls == 2);
    authorized = true;
    lookupObject = nullptr;
    assert(!fairlady_gpu_surface_mach_gate(100, &arguments));
    assert(lookupCalls == 3 && releaseCalls == 2);
    lookupObject = &gpuClient;
    assert(!fairlady_gpu_surface_mach_gate(100, &arguments));
    lookupObject = &surfaceClient;
    surfaceClient.provider = &gpu;
    assert(!fairlady_gpu_surface_mach_gate(100, &arguments));
    surfaceClient.provider = nullptr;
    assert(!fairlady_gpu_surface_mach_gate(100, &arguments));
    surfaceClient.provider = &surface;
    assert(lookupCalls == 6 && releaseCalls == 5);
    for (unsigned index : {0U, 1U, 4U, 63U}) {
        arguments.arg2 = index;
        assert(!fairlady_gpu_surface_mach_gate(100, &arguments));
    }
    for (unsigned stage : {12U, 21U, 22U, 23U, 24U, 25U, 26U, 27U, 28U, 29U, 32U, 45U, 95U}) {
        char message[37];
        snprintf(message, sizeof(message), "FGPU stage=%08x status=%08x\n", stage, 0xe00002e2U);
        uint64_t record = 0;
        assert(!parseReport(message, &record));
        assert(record == ((uint64_t(stage) << 32) | 0xe00002e2U));
    }
    for (unsigned stage : {0U, 96U}) {
        char message[37];
        snprintf(message, sizeof(message), "FGPU stage=%08x status=00000000\n", stage);
        uint64_t record = 0;
        assert(parseReport(message, &record) == EINVAL);
    }
    IOService nativeGpu = {{"NativeAdrenoGpuPublished"}};
    IOUserClient nativeClient = {{"FairladyNativeGpuClient"}};
    authorized = true;
    assert(fairlady_gpu_open_grant(&nativeGpu, current_task(), 0));
    assert(fairlady_gpu_client_grant(&nativeGpu, &nativeClient));
    assert(!fairlady_gpu_client_grant(&nativeGpu, &gpuClient));
    assert(!fairlady_gpu_client_grant(&gpu, &nativeClient));
    assert(!fairlady_gpu_open_grant(&nativeGpu, reinterpret_cast<task_t>(2), 0));
    assert(!fairlady_gpu_open_grant(&nativeGpu, current_task(), 1));
    authorized = false;
    assert(!fairlady_gpu_open_grant(&nativeGpu, current_task(), 0));
    puts("PASS: actual mach100 gate and owned-port helper: only signed owner surface lock/unlock, flags/arguments/client/provider rejection, balanced port references, unchanged method grants and HUD parser");
}

