#pragma once
#include <stdint.h>

struct image_params;
#ifdef __cplusplus
extern "C" {
#endif
extern volatile int native_gpu_probe_alias_stage, native_gpu_probe_alias_status;
const char *fairlady_gpu_probe_target(const char *, struct image_params *);
int fairlady_gpu_probe_launch_policy(struct image_params *);
void fairlady_gpu_probe_exec_status(struct image_params *, unsigned, int);
void fairlady_gpu_probe_report_poll(void);
void fairlady_gpu_probe_report_get(uint32_t *, uint32_t *, uint32_t *, uint32_t *, uint32_t *);
#ifdef __cplusplus
}
#endif
