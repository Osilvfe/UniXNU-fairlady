#pragma once

extern int fairlady_gpu_native_kobject_grant(io_object_t, task_t, unsigned, uint32_t,
    uint64_t, uint64_t, uint32_t);

static inline bool
fairlady_gpu_native_kobject_gate(const mach_msg_header_t *header, const void *data)
{
    if (!header || !data || !(header->msgh_bits & MACH_MSGH_BITS_COMPLEX)) return false;
    mach_port_t target_port;
    uint32_t token, flags = 0;
    uint64_t address, bytes = 0;
    if (header->msgh_id == 2863) {
        if (header->msgh_size != sizeof(__Request__io_connect_map_memory_into_task_t)) return false;
        const __RequestKData__io_connect_map_memory_into_task_t *request = (const void *)header;
        const __RequestUData__io_connect_map_memory_into_task_t *arguments = data;
        if (request->msgh_body.msgh_descriptor_count != 1 ||
            request->into_task.type != MACH_MSG_PORT_DESCRIPTOR ||
            request->into_task.disposition != MACH_MSG_TYPE_PORT_SEND ||
            memcmp(&arguments->NDR, &NDR_record, sizeof(NDR_record))) return false;
        target_port = request->into_task.name;
        token = arguments->memory_type;
        address = arguments->address;
        bytes = arguments->size;
        flags = arguments->flags;
    } else if (header->msgh_id == 2864) {
        if (header->msgh_size != sizeof(__Request__io_connect_unmap_memory_from_task_t)) return false;
        const __RequestKData__io_connect_unmap_memory_from_task_t *request = (const void *)header;
        const __RequestUData__io_connect_unmap_memory_from_task_t *arguments = data;
        if (request->msgh_body.msgh_descriptor_count != 1 ||
            request->from_task.type != MACH_MSG_PORT_DESCRIPTOR ||
            request->from_task.disposition != MACH_MSG_TYPE_PORT_SEND ||
            memcmp(&arguments->NDR, &NDR_record, sizeof(NDR_record))) return false;
        target_port = request->from_task.name;
        token = arguments->memory_type;
        address = arguments->address;
    } else {
        return false;
    }
    task_t target = convert_port_to_task_mig(target_port);
    io_object_t connection = iokit_lookup_connect_port(header->msgh_remote_port);
    const bool granted = target && connection && fairlady_gpu_native_kobject_grant(
        connection, target, (unsigned)header->msgh_id, token, address, bytes, flags);
    task_deallocate_mig(target);
    iokit_remove_connect_reference(connection);
    return granted;
}
