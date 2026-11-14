// SPDX-License-Identifier: BSD-2-Clause-Patent
// Source probe for the fairlady owner policy bundle. It authenticates each
// signed policy envelope and its complete hash table with the independently
// embedded public key. Actual UFS reads authenticate their own blocks.
#include "verified_root.h"
#include <libkern/libkern.h>
#include <stddef.h>
#include <stdint.h>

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
void native_verified_root_checkpoint (const volatile void *, const volatile void *);
void native_verified_root_probe (void);

__attribute__((noinline)) void
native_verified_root_checkpoint (const volatile void *policies, const volatile void *key)
{
  __asm__ volatile ("" : : "r" (policies), "r" (key) : "memory");
}

void
native_verified_root_probe (void)
{
  uint32_t status = 1;
  uint64_t blocks = 0;
  native_verified_root_status = 0;
  for (unsigned index = 0; index < 8; ++index) {
    native_verified_root_results[index] = 0;
  }
  native_verified_root_block_count = 0;
  if (!verified_root_policy_count || verified_root_policy_count > 8) {
    native_verified_root_status = 0;
    native_verified_root_checkpoint (&verified_root_policies, &verified_root_key);
    return;
  }
  for (uint64_t index = 0; index < verified_root_policy_count; ++index) {
    const struct FairladyOwnerPolicy *policy = &verified_root_policies[index];
    struct vr_view view = {};
    int result = VR_FORMAT;
    if (policy->manifest && policy->manifestBytes >= VR_HEADER_BYTES + VR_SIGNATURE_BYTES) {
      result = vr_open (policy->manifest, policy->manifestBytes, verified_root_key, 1,
                        &vr_xnu_crypto, &view);
    }
    native_verified_root_results[index] = (uint32_t)result;
    if (result != VR_OK) {
      status = 0;
      continue;
    }
    blocks += view.block_count;
  }
  native_verified_root_status = status;
  native_verified_root_block_count = blocks;
  native_verified_root_checkpoint (&verified_root_policies, &verified_root_key);
}
