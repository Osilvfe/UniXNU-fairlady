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
    const MetaClass *getMetaClass() const { return &meta; }
};
using IOUserClient = IOService;

#include "GpuSurfaceAccess.h"

@PARSER@

int main()
{
    IOService gpu = {{"FairladyGpu2D"}}, surface = {{"IOSurfaceRoot"}};
    IOUserClient gpuClient = {{"FairladyGpu2DClient"}}, surfaceClient = {{"IOSurfaceRootUserClient"}};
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
    for (unsigned stage : {12U, 21U, 22U, 23U, 24U, 25U, 32U, 45U, 95U}) {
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
    puts("PASS: production surface access helper exact class/task/type/identity and provider/client pairs, scoped atomic IOReturn, actual HUD parser");
}
