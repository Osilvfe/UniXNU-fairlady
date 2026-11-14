#include "StoreProbe.h"

#ifndef XNU_FAIRLADY_STORE_SCAN
#define XNU_FAIRLADY_STORE_SCAN 0
#endif
#if XNU_FAIRLADY_STORE_SCAN
#include "StoreScan.h"
#endif

extern "C" {
struct FairladyStoreProbeState fairlady_store_probe;
extern const char fairlady_store_probe_readonly_build[] = "Fairlady store probe: physical writes disabled";
}

#if XNU_FAIRLADY_STORE_SCAN
struct FairladyStoreScanContext {
    bool dedicated;
    uint64_t first;
    uint64_t last;
    uint64_t image;
};

static void fairlady_store_scan_worker(void *argument, wait_result_t wait_result)
{
    (void)wait_result;
    FairladyStoreScanContext *context = static_cast<FairladyStoreScanContext *>(argument);
    struct Operations {
        uint64_t deadline;
        unsigned gpt() { return native_ufs_store_gpt_check(); }
        bool open(uint64_t blocks, uint64_t *first) {
            return native_ufs_store_open(blocks, first, nullptr);
        }
        bool read(uint64_t relative, uint32_t blocks, void *buffer) {
            return native_ufs_store_read(relative, blocks, buffer);
        }
        bool expired() { return mach_absolute_time() >= deadline; }
        void pause() { IOSleep(1); }
    } operations;
    clock_interval_to_deadline(60, kSecondScale, &operations.deadline);
    uint8_t *scratch = static_cast<uint8_t *>(IOMalloc(fairlady_store::scan_buffer_bytes));
    fairlady_store::scan(operations, fairlady_store_probe, scratch, context->dedicated,
                        context->first, context->last, context->image, storeMode(),
                        static_cast<unsigned>(reserveBlocks() / 256));
    if (scratch) IOFree(scratch, fairlady_store::scan_buffer_bytes);
    IOFree(context, sizeof(*context));
}

extern "C" void fairlady_store_probe_run(const RootLayout *layout)
{
    unsigned expected = 0;
    if (!__atomic_compare_exchange_n(&fairlady_store_probe.state, &expected, 1, false,
                                      __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return;
    __atomic_store_n(&fairlady_store_probe.gpt_before, 0xff, __ATOMIC_RELAXED);
    __atomic_store_n(&fairlady_store_probe.gpt_after, 0xff, __ATOMIC_RELAXED);
    FairladyStoreScanContext *context = static_cast<FairladyStoreScanContext *>(IOMalloc(sizeof(*context)));
    if (!context) {
        __atomic_store_n(&fairlady_store_probe.state, 3, __ATOMIC_RELEASE);
        return;
    }
    *context = {layout->dedicatedUnixnu, layout->userdataFirst, layout->userdataLast, layout->imageBytes};
    thread_t worker = nullptr;
    if (kernel_thread_start(fairlady_store_scan_worker, context, &worker) != KERN_SUCCESS) {
        IOFree(context, sizeof(*context));
        __atomic_store_n(&fairlady_store_probe.state, 10, __ATOMIC_RELEASE);
        return;
    }
    thread_deallocate(worker);
}
#else
extern "C" void fairlady_store_probe_run(const RootLayout *layout)
{
    if (__atomic_load_n(&fairlady_store_probe.state, __ATOMIC_ACQUIRE)) return;
    fairlady_store_probe.gpt_before = 0xff;
    fairlady_store_probe.gpt_after = 0xff;
    __atomic_store_n(&fairlady_store_probe.state, 1, __ATOMIC_RELEASE);
    struct Operations {
        unsigned gpt() { return native_ufs_store_gpt_check(); }
        bool open(uint64_t blocks, uint64_t *first) {
            return native_ufs_store_open(blocks, first, nullptr);
        }
        bool read(uint64_t relative, uint32_t blocks, void *buffer) {
            return native_ufs_store_read(relative, blocks, buffer);
        }
    } operations;
    uint8_t *scratch = static_cast<uint8_t *>(IOMalloc(4096));
    fairlady_store::inspect(operations, fairlady_store_probe, scratch, layout->dedicatedUnixnu,
                           layout->userdataFirst, layout->userdataLast, layout->imageBytes,
                           storeMode(), static_cast<unsigned>(reserveBlocks() / 256));
    if (scratch) IOFree(scratch, 4096);
}
#endif
