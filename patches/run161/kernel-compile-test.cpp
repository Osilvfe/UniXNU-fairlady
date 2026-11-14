#include "GpuSecureAssign.h"

struct KernelPortContract {
    bool ownsIsolatedRegion(const fairlady_gpu_secure::Region &);
    bool dmaQuiescent(const fairlady_gpu_secure::Region &);
    bool publishMetadata(const fairlady_gpu_secure::Packet &, uint64_t);
    void smc(uint64_t registers[8]);
    void delayMilliseconds(unsigned);
};

fairlady_gpu_secure::Result fairladyGpuSecureCompileFixture(KernelPortContract &port,
    fairlady_gpu_secure::Region &region, bool reclaim, fairlady_gpu_secure::Workspace &workspace,
    fairlady_gpu_secure::TransferReport &report)
{
    return fairlady_gpu_secure::transfer(port, region, reclaim, workspace, report);
}
