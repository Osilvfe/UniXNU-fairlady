#pragma once
#include <IOKit/IOReturn.h>
#include "GpuSecureBridge.h"
#include "GpuSecureDomain.h"
#include "GmuMemory.h"
#include "GpuSecureRequest.h"

struct FairladyGpuSecureReport {
    fairlady_gpu_secure::BridgeReport bridge;
    fairlady_gpu_secure::TransferReport transfer;
    fairlady_gpu_secure::DomainReport domain;
    uint32_t phase, result, dataPages, tablePages, sharedPages, zeroed, quarantined, cm3Reset, gxPower;
    uint64_t dataPhysical, tablePhysical, metadataPhysical;
    IOReturn status;
    fairlady_gpu_secure::CswLease csw;
};

IOReturn FairladyGpuSecurePrepare(const FairladyGmuMemoryReport &memory, FairladyGpuSecureReport *report);

bool FairladyGpuSecureReady();
int FairladyGpuSecureAllocate(FairladyGmuMemRequest *request);
unsigned FairladyGpuSecureBindings();
