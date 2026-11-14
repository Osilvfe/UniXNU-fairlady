#pragma once

#ifdef __cplusplus
extern "C" {
#endif
int fairlady_gpu_surface_mach_grant(uint64_t, uint64_t, uint64_t, uint64_t,
    uint64_t, uint64_t, uint64_t, uint64_t);
#ifdef __cplusplus
}
#endif

static inline bool
fairlady_gpu_surface_mach_gate(unsigned number, const struct mach_call_args *arguments)
{
    return number == 100 && arguments && fairlady_gpu_surface_mach_grant(
        arguments->arg1, arguments->arg2, arguments->arg3, arguments->arg4,
        arguments->arg5, arguments->arg6, arguments->arg7, arguments->arg8);
}

