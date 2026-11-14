#include <IOKit/IOService.h>
#include <IOKit/IODeviceTreeSupport.h>
#include <libkern/c++/OSData.h>
#include <pexpert/pexpert.h>
#include "RamKeyStorePolicy.h"

extern "C" {
extern volatile int native_owner_data_stage, native_owner_data_status, native_owner_data_readonly;
volatile uint32_t native_keyevents_started, native_keyevents_open_refusals;
volatile uint32_t native_aks_opens, native_aks_calls, native_aks_queries7, native_aks_queries17, native_aks_queries35;
volatile uint32_t native_aks_last_selector;
volatile int32_t native_aks_last_result = -1;

bool native_aks_state_enabled(void)
{
    static int requested = -1;
    static unsigned persistent = 1, ephemeral;
    if (requested < 0) {
        unsigned enabled = 0;
        PE_parse_boot_argn("sheng-aks", &enabled, sizeof(enabled));
        PE_parse_boot_argn("sheng-data-persist", &persistent, sizeof(persistent));
        IORegistryEntry *chosen = IORegistryEntry::fromPath("/chosen", gIODTPlane);
        OSData *property = chosen ? OSDynamicCast(OSData, chosen->getProperty("ephemeral-storage")) : nullptr;
        if (property && property->getLength() == sizeof(ephemeral))
            memcpy(&ephemeral, property->getBytesNoCopy(), sizeof(ephemeral));
        OSSafeReleaseNULL(chosen);
        requested = enabled == 1 ? 1 : 0;
    }
    return fairlady_ram_keystore_allowed((unsigned)requested, persistent, ephemeral,
        __atomic_load_n(&native_owner_data_stage, __ATOMIC_ACQUIRE),
        __atomic_load_n(&native_owner_data_status, __ATOMIC_ACQUIRE),
        __atomic_load_n(&native_owner_data_readonly, __ATOMIC_ACQUIRE));
}

uint32_t native_aks_lock_state(void)
{
    return 0;
}

void native_keyevents_service_started(void)
{
    __atomic_store_n(&native_keyevents_started, 1U, __ATOMIC_RELEASE);
}

void native_keyevents_open_refused(void)
{
    __atomic_fetch_add(&native_keyevents_open_refusals, 1U, __ATOMIC_RELAXED);
}

void native_aks_opened(void)
{
    __atomic_fetch_add(&native_aks_opens, 1U, __ATOMIC_RELAXED);
}

void native_aks_call(uint32_t selector, int32_t result)
{
    __atomic_fetch_add(&native_aks_calls, 1U, __ATOMIC_RELAXED);
    if (selector == 7) __atomic_fetch_add(&native_aks_queries7, 1U, __ATOMIC_RELAXED);
    if (selector == 17) __atomic_fetch_add(&native_aks_queries17, 1U, __ATOMIC_RELAXED);
    if (selector == 35) __atomic_fetch_add(&native_aks_queries35, 1U, __ATOMIC_RELAXED);
    __atomic_store_n(&native_aks_last_selector, selector, __ATOMIC_RELAXED);
    __atomic_store_n(&native_aks_last_result, result, __ATOMIC_RELAXED);
}

void native_aks_progress_line(char *buffer, size_t capacity)
{
    snprintf(buffer, capacity, "AKS RAM on=%u o=%u q7/17/35=%u/%u/%u last=%u rc=%x",
        __atomic_load_n(&native_keyevents_started, __ATOMIC_ACQUIRE),
        __atomic_load_n(&native_aks_opens, __ATOMIC_RELAXED),
        __atomic_load_n(&native_aks_queries7, __ATOMIC_RELAXED),
        __atomic_load_n(&native_aks_queries17, __ATOMIC_RELAXED),
        __atomic_load_n(&native_aks_queries35, __ATOMIC_RELAXED),
        __atomic_load_n(&native_aks_last_selector, __ATOMIC_RELAXED),
        (unsigned)__atomic_load_n(&native_aks_last_result, __ATOMIC_RELAXED));
}
}
