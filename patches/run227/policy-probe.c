#include "verified_root.h"
#include "PackedRoot.h"
#include <libkern/libkern.h>
#include <vm/vm_kern.h>
#include <vm/vm_map.h>

struct FairladyOwnerPolicy {
    const uint8_t *manifest;
    uint64_t manifestBytes;
};

extern const uint8_t verified_root_key[];
extern const struct FairladyOwnerPolicy verified_root_policies[];
extern const uint64_t verified_root_policy_count;
extern const struct vr_crypto vr_xnu_crypto;
volatile uint32_t native_verified_root_status;
volatile uint32_t native_verified_root_results[8];
volatile uint64_t native_verified_root_block_count;
void native_verified_root_checkpoint(const volatile void *, const volatile void *);
void native_verified_root_probe(void);

__attribute__((noinline)) void native_verified_root_checkpoint(const volatile void *policies, const volatile void *key)
{
    __asm__ volatile("" : : "r"(policies), "r"(key) : "memory");
}

void native_verified_root_probe(void)
{
    uint32_t status = 1;
    uint64_t blocks = 0;
    native_verified_root_status = 0;
    for (unsigned index = 0; index < 8; index++) native_verified_root_results[index] = 0;
    native_verified_root_block_count = 0;
    if (!verified_root_policy_count || verified_root_policy_count > 8) {
        native_verified_root_checkpoint(&verified_root_policies, &verified_root_key);
        return;
    }
    for (uint64_t index = 0; index < verified_root_policy_count; index++) {
        const struct FairladyOwnerPolicy *policy = &verified_root_policies[index];
        struct vr_view view = {};
        int result = VR_FORMAT;
        const size_t expanded = fairlady_root_size(policy->manifest, policy->manifestBytes);
        vm_offset_t storage = 0;
        const vm_size_t allocated = round_page(expanded);
        if (expanded && kmem_alloc(kernel_map, &storage, allocated, KMA_KOBJECT | KMA_DATA,
            VM_KERN_MEMORY_SECURITY) == KERN_SUCCESS) {
            if (fairlady_root_expand(policy->manifest, policy->manifestBytes, (uint8_t *)storage, expanded) &&
                vm_map_protect(kernel_map, storage, storage + allocated, VM_PROT_READ, TRUE) == KERN_SUCCESS)
                result = vr_open((const uint8_t *)storage, expanded, verified_root_key, 1, &vr_xnu_crypto, &view);
            if (result == VR_OK) blocks += view.block_count;
            kmem_free(kernel_map, storage, allocated);
        }
        native_verified_root_results[index] = (uint32_t)result;
        if (result != VR_OK) status = 0;
    }
    native_verified_root_status = status;
    native_verified_root_block_count = blocks;
    native_verified_root_checkpoint(&verified_root_policies, &verified_root_key);
}

