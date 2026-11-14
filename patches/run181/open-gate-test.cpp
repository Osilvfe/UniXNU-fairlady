#include <cassert>
#include <cstdint>
#include <cstring>
#include <initializer_list>

using task_t = void *;
static unsigned authorizationCalls;
static bool authorized;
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

@GRANT@

int main()
{
    IOService service = {{"FairladyGpu2D"}};
    authorized = true;
    assert(fairlady_gpu_open_grant(&service, current_task(), 0));
    assert(authorizationCalls == 1);
    for (const char *name : {"IOSurfaceRoot", "IOWatchdog", "FairladyGpu2DClient", "FairladyGpu2DX"}) {
        service.meta.name = name;
        assert(!fairlady_gpu_open_grant(&service, current_task(), 0));
    }
    service.meta.name = "FairladyGpu2D";
    assert(!fairlady_gpu_open_grant(nullptr, current_task(), 0));
    assert(!fairlady_gpu_open_grant(&service, nullptr, 0));
    assert(!fairlady_gpu_open_grant(&service, reinterpret_cast<task_t>(2), 0));
    assert(!fairlady_gpu_open_grant(&service, current_task(), 1));
    assert(authorizationCalls == 1);
    authorized = false;
    assert(!fairlady_gpu_open_grant(&service, current_task(), 0));
    assert(authorizationCalls == 2);
}
