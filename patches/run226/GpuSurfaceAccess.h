#pragma once

extern "C" int fairlady_gpu_probe_authorized(void);
extern "C" IOReturn fairlady_gpu_native_cpu_map_policy(IOUserClient *, task_t, uint32_t, uint64_t);
extern "C" void fairlady_gpu_native_cpu_map_observed(IOUserClient *, IOReturn);
static uint64_t fairladySurfaceResult;

static bool
fairlady_gpu_open_grant(IOService *service, task_t task, uint32_t type)
{
	if (!service || task != current_task() || type) return false;
	const char *name = service->getMetaClass()->getClassName();
	return (!strcmp(name, "FairladyGpu2D") || !strcmp(name, "IOSurfaceRoot") || !strcmp(name, "NativeAdrenoGpuPublished")) &&
	    fairlady_gpu_probe_authorized();
}

static bool
fairlady_gpu_client_grant(IOService *service, IOUserClient *client)
{
	if (!service || !client) return false;
	const char *provider = service->getMetaClass()->getClassName();
	const char *name = client->getMetaClass()->getClassName();
	return (!strcmp(provider, "FairladyGpu2D") && !strcmp(name, "FairladyGpu2DClient")) ||
	    (!strcmp(provider, "NativeAdrenoGpuPublished") && !strcmp(name, "FairladyNativeGpuClient")) ||
	    (!strcmp(provider, "IOSurfaceRoot") && !strcmp(name, "IOSurfaceRootUserClient"));
}

extern "C" int
fairlady_gpu_surface_mach_grant(uint64_t reference, uint64_t index, uint64_t identifier,
    uint64_t options, uint64_t seed, uint64_t fourth, uint64_t fifth, uint64_t sixth)
{
	if (!reference || reference > UINT32_MAX || !(reference & 1) || (index != 2 && index != 3) ||
	    !identifier || identifier > UINT32_MAX || options > 1 ||
	    (seed && ((seed & 3) || seed > UINT64_C(0x0000fffffffffffc))) ||
	    fourth || fifth || sixth || !fairlady_gpu_probe_authorized()) return false;
	io_object_t object = iokit_lookup_connect_ref_current_task((mach_port_name_t)reference);
	IOUserClient *client = OSDynamicCast(IOUserClient, object);
	const bool granted = client &&
	    !strcmp(client->getMetaClass()->getClassName(), "IOSurfaceRootUserClient") &&
	    fairlady_gpu_client_grant(client->getProvider(), client);
	if (object) iokit_remove_connect_reference(object);
	return granted;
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
