#include <atomic>
#include <cassert>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <pthread.h>
#include <thread>
#include <unistd.h>
using VkResult = int;
enum { VK_SUCCESS = 0, VK_TIMEOUT = 2, VK_ERROR_DEVICE_LOST = -4 };
enum vk_sync_wait_flags { VK_SYNC_WAIT_COMPLETE = 0, VK_SYNC_WAIT_PENDING = 1, VK_SYNC_WAIT_ANY = 2 };
struct vk_device {};
struct vk_sync {};
struct vk_sync_wait { struct vk_sync *sync; uint64_t wait_value; };
struct tu_device {
    struct vk_device vk;
    pthread_mutex_t submit_mutex = PTHREAD_MUTEX_INITIALIZER;
    pthread_cond_t timeline_cond = PTHREAD_COND_INITIALIZER;
};
#define container_of(pointer, type, member) reinterpret_cast<type *>(reinterpret_cast<char *>(pointer) - offsetof(type, member))
static uint64_t dw_sync_cond_waits __attribute__((unused));
static uint64_t dw_sync_signals __attribute__((unused));
static std::atomic<unsigned> gpuWaits;
static std::atomic<int> gpuResult{VK_SUCCESS};
static bool failClock, failCondition;
static uint64_t os_time_get_nano()
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
static int checked_clock_gettime(clockid_t clock, timespec *time)
{ return failClock ? -1 : clock_gettime(clock, time); }
static int checked_cond_wait(pthread_cond_t *condition, pthread_mutex_t *mutex)
{ return failCondition ? EINVAL : pthread_cond_wait(condition, mutex); }
static int checked_cond_timedwait(pthread_cond_t *condition, pthread_mutex_t *mutex, const timespec *time)
{ return failCondition ? EINVAL : pthread_cond_timedwait(condition, mutex, time); }
[[maybe_unused]] static VkResult vk_device_set_lost(struct vk_device *, const char *, ...) { return VK_ERROR_DEVICE_LOST; }
static VkResult dw_wait_fence_locked_free(struct tu_device *device, uint32_t fence, uint64_t)
{
    assert(fence == 42);
    assert(pthread_mutex_trylock(&device->submit_mutex) == 0);
    pthread_mutex_unlock(&device->submit_mutex);
    gpuWaits++;
    return gpuResult;
}
#define clock_gettime checked_clock_gettime
#define pthread_cond_wait checked_cond_wait
#define pthread_cond_timedwait checked_cond_timedwait
@TYPES@
@WAIT@
@SINGLE@
@MANY@
#undef clock_gettime
#undef pthread_cond_wait
#undef pthread_cond_timedwait
int main()
{
    tu_device device;
    struct vk_darwin_sync first = {}, second = {};
    const auto pending = VK_SYNC_WAIT_PENDING;
    const auto any = static_cast<vk_sync_wait_flags>(VK_SYNC_WAIT_ANY | VK_SYNC_WAIT_PENDING);
    struct vk_sync_wait waits[2] = {{&first.vk, 0}, {&second.vk, 0}};
#ifdef BASELINE_BUGS
    assert(vk_darwin_sync_wait(&device.vk, &first.vk, 0, pending, 0) == VK_SUCCESS);
    first.state = DARWIN_SYNC_FENCE; first.fence = 42; gpuResult = VK_ERROR_DEVICE_LOST;
    assert(vk_darwin_sync_wait_many(&device.vk, 1, waits, VK_SYNC_WAIT_ANY,
        os_time_get_nano() + 2000000) == VK_TIMEOUT);
    assert(vk_darwin_sync_wait_many(&device.vk, 0, waits, VK_SYNC_WAIT_ANY, 0) == VK_TIMEOUT);
    (void)any;
    puts("PASS: original false pending success, swallowed WAIT_ANY device error and zero-count timeout reproduced");
#else
    assert(vk_darwin_sync_wait(&device.vk, &first.vk, 0, pending, 0) == VK_TIMEOUT && !gpuWaits);
    first.state = DARWIN_SYNC_FENCE; first.fence = 42; gpuResult = VK_TIMEOUT;
    assert(vk_darwin_sync_wait(&device.vk, &first.vk, 0, pending, 0) == VK_SUCCESS && !gpuWaits);
    assert(vk_darwin_sync_wait(&device.vk, &first.vk, 0, VK_SYNC_WAIT_COMPLETE, 0) == VK_TIMEOUT && gpuWaits == 1);
    second.state = DARWIN_SYNC_SIGNALED;
    assert(vk_darwin_sync_wait_many(&device.vk, 2, waits, VK_SYNC_WAIT_ANY, 0) == VK_SUCCESS);
    gpuResult = VK_ERROR_DEVICE_LOST;
    assert(vk_darwin_sync_wait_many(&device.vk, 2, waits, VK_SYNC_WAIT_ANY, UINT64_MAX) == VK_ERROR_DEVICE_LOST);
    assert(vk_darwin_sync_wait_many(&device.vk, 2, waits, pending, 0) == VK_SUCCESS);
    first.state = DARWIN_SYNC_UNSIGNALED;
    assert(vk_darwin_sync_wait_many(&device.vk, 2, waits, any, 0) == VK_SUCCESS);
    second.state = DARWIN_SYNC_UNSIGNALED;
    assert(vk_darwin_sync_wait_many(&device.vk, 2, waits, any, 0) == VK_TIMEOUT);
    assert(vk_darwin_sync_wait_many(&device.vk, 0, waits, any, UINT64_MAX) == VK_SUCCESS);
    assert(vk_darwin_sync_wait_many(&device.vk, 0, waits, VK_SYNC_WAIT_COMPLETE, UINT64_MAX) == VK_SUCCESS);
    const auto before = gpuWaits.load();
    for (unsigned iteration = 0; iteration < 64; iteration++) {
        first.state = DARWIN_SYNC_UNSIGNALED; first.fence = 0;
        VkResult result = VK_ERROR_DEVICE_LOST;
        const uint64_t deadline = iteration & 1 ? UINT64_MAX : os_time_get_nano() + 1000000000;
        std::thread waiter([&] { result = vk_darwin_sync_wait(&device.vk, &first.vk, 0, pending, deadline); });
        usleep(1000);
        pthread_mutex_lock(&device.submit_mutex);
        first.fence = 42; first.state = DARWIN_SYNC_FENCE;
        pthread_cond_broadcast(&device.timeline_cond);
        pthread_mutex_unlock(&device.submit_mutex);
        waiter.join();
        assert(result == VK_SUCCESS && gpuWaits == before);
    }
    first.state = DARWIN_SYNC_UNSIGNALED;
    assert(vk_darwin_sync_wait(&device.vk, &first.vk, 0, pending, os_time_get_nano() + 1000000) == VK_TIMEOUT);
    failClock = true;
    assert(vk_darwin_sync_wait(&device.vk, &first.vk, 0, pending, os_time_get_nano() + 1000000) == VK_ERROR_DEVICE_LOST);
    failClock = false; failCondition = true;
    assert(vk_darwin_sync_wait(&device.vk, &first.vk, 0, pending, UINT64_MAX) == VK_ERROR_DEVICE_LOST);
    assert(vk_darwin_sync_wait(&device.vk, &first.vk, 0, pending, os_time_get_nano() + 1000000) == VK_ERROR_DEVICE_LOST);
    failCondition = false;
    assert(!pthread_mutex_trylock(&device.submit_mutex));
    pthread_mutex_unlock(&device.submit_mutex);
    puts("PASS: production pending/complete/ANY/ALL, zero-count, 64 late producers, finite/infinite waits, timeout/error propagation and unlocked GPU wait");
#endif
    pthread_mutex_destroy(&device.submit_mutex);
    pthread_cond_destroy(&device.timeline_cond);
}
