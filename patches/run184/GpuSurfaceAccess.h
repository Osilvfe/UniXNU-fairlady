#pragma once

extern "C" int fairlady_gpu_probe_authorized(void);
static uint64_t fairladySurfaceResult;

static bool
fairlady_gpu_open_grant(IOService *service, task_t task, uint32_t type)
{
	if (!service || task != current_task() || type) return false;
	const char *name = service->getMetaClass()->getClassName();
	return (!strcmp(name, "FairladyGpu2D") || !strcmp(name, "IOSurfaceRoot")) &&
	    fairlady_gpu_probe_authorized();
}

static bool
fairlady_gpu_client_grant(IOService *service, IOUserClient *client)
{
	if (!service || !client) return false;
	const char *provider = service->getMetaClass()->getClassName();
	const char *name = client->getMetaClass()->getClassName();
	return (!strcmp(provider, "FairladyGpu2D") && !strcmp(name, "FairladyGpu2DClient")) ||
	    (!strcmp(provider, "IOSurfaceRoot") && !strcmp(name, "IOSurfaceRootUserClient"));
}

static void
fairlady_gpu_surface_observed(IOUserClient *client, uint32_t selector, IOReturn status)
{
	if (!client || selector >= 64 ||
	    strcmp(client->getMetaClass()->getClassName(), "IOSurfaceRootUserClient") ||
	    !fairlady_gpu_probe_authorized()) return;
	__atomic_store_n(&fairladySurfaceResult, ((uint64_t)(selector + 1) << 32) | (uint32_t)status, __ATOMIC_RELEASE);
}

extern "C" uint64_t
fairlady_gpu_surface_result(void)
{
	return __atomic_load_n(&fairladySurfaceResult, __ATOMIC_ACQUIRE);
}
