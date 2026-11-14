#pragma once
#include "GmuServices.h"
#include "GpuAddressLayout.h"

namespace fairlady_gpu_secure {

struct CswLease {
    uint32_t handle, alignment, bound;
};

static inline bool cswWireAllowed(const FairladyGmuMemRequest &request)
{
    return request.kind == 5 && request.flags == 0x1007 && request.size == 0x13f000 &&
        !(request.align & 0xffff0000U) && (request.align & 255U) <= 21 &&
        ((request.align >> 8) & 255U) <= 21;
}

static inline int bindCsw(CswLease &lease, FairladyGmuMemRequest &request, bool ready,
    uint64_t address, uint32_t bytes)
{
    if (!cswWireAllowed(request)) return 90;
    if (!ready || bytes != request.size || address != cswAddress || !trustedRange(address, bytes)) return 118;
    const unsigned vaPower = (request.align & 255U) < 12 ? 12 : request.align & 255U;
    const unsigned sizePower = ((request.align >> 8) & 255U) < 12 ? 12 : (request.align >> 8) & 255U;
    if ((address & ((UINT64_C(1) << vaPower) - 1)) ||
        (bytes & ((UINT32_C(1) << sizePower) - 1))) return 119;
    if (!request.gmuHandle || request.gmuAddress ||
        (request.gpuAddress && request.gpuAddress != address) ||
        (request.hostHandle && request.hostHandle != request.gmuHandle)) return 89;
    if (lease.bound) {
        if (lease.handle != request.gmuHandle || lease.alignment != request.align) return 89;
    } else {
        if (request.hostHandle || request.gpuAddress) return 89;
        lease = {request.gmuHandle, request.align, 1};
    }
    request.gpuAddress = address;
    request.hostHandle = request.gmuHandle;
    return 0;
}

}
