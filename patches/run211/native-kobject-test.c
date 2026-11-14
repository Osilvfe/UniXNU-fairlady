#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uintptr_t mach_port_t, task_t, io_object_t;
typedef uint64_t mach_vm_address_t, mach_vm_size_t;
typedef struct { uint8_t bytes[8]; } NDR_record_t;
static const NDR_record_t NDR_record = {{0, 0, 0, 0, 1, 0, 0, 0}};
enum { MACH_MSGH_BITS_COMPLEX = 0x80000000U, MACH_MSG_PORT_DESCRIPTOR = 0,
    MACH_MSG_TYPE_PORT_SEND = 17, KERN_SUCCESS = 0, KERN_DENIED = 53 };
#pragma pack(push, 4)
typedef struct {
    uint32_t msgh_bits, msgh_size;
    mach_port_t msgh_remote_port, msgh_local_port;
    uint32_t msgh_voucher_port;
    int32_t msgh_id;
} mach_msg_header_t;
typedef struct { uint32_t msgh_descriptor_count; } mach_msg_body_t;
typedef struct {
    mach_port_t name;
    uint32_t pad2 : 16, disposition : 8, type : 8;
    uint32_t pad_end;
} mach_msg_port_descriptor_t;
@STRUCTS@
#pragma pack(pop)
_Static_assert(sizeof(__Request__io_connect_map_memory_into_task_t) == 84, "kernel map request");
_Static_assert(sizeof(__Request__io_connect_unmap_memory_from_task_t) == 72, "kernel unmap request");
static unsigned taskRefs, connectRefs, grantCalls;
static bool allow = true;
static unsigned method;
static uint32_t tokenValue, flagValue;
static uint64_t addressValue, sizeValue;
static task_t convert_port_to_task_mig(mach_port_t port)
{
    if (port != 22 && port != 23) return 0;
    taskRefs++;
    return port - 20;
}
static void task_deallocate_mig(task_t task) { if (task) { assert(taskRefs); taskRefs--; } }
static io_object_t iokit_lookup_connect_port(mach_port_t port)
{
    if (port != 11) return 0;
    connectRefs++;
    return port;
}
static void iokit_remove_connect_reference(io_object_t connection)
{ if (connection) { assert(connectRefs); connectRefs--; } }
int fairlady_gpu_native_kobject_grant(io_object_t connection, task_t target, unsigned message,
    uint32_t token, uint64_t address, uint64_t bytes, uint32_t flags)
{
    assert(connection == 11 && taskRefs == 1 && connectRefs == 1);
    grantCalls++;
    method = message; tokenValue = token; addressValue = address; sizeValue = bytes; flagValue = flags;
    return allow && target == 2;
}
#include "NativeKobjectGate.h"
static int dispatch(int kr, const mach_msg_header_t *req_hdr, const void *req_data)
{
@DISPATCH@
    return kr;
}
static bool attempt(const mach_msg_header_t *header, const void *data)
{
    const bool result = fairlady_gpu_native_kobject_gate(header, data);
    assert(!taskRefs && !connectRefs);
    return result;
}
int main(void)
{
    __RequestKData__io_connect_map_memory_into_task_t map = {0};
    __RequestUData__io_connect_map_memory_into_task_t arguments = {0};
    map.Head.msgh_bits = MACH_MSGH_BITS_COMPLEX;
    map.Head.msgh_size = sizeof(__Request__io_connect_map_memory_into_task_t);
    map.Head.msgh_id = 2863; map.Head.msgh_remote_port = 11;
    map.msgh_body.msgh_descriptor_count = 1;
    map.into_task.name = 22; map.into_task.disposition = MACH_MSG_TYPE_PORT_SEND;
    arguments.NDR = NDR_record; arguments.memory_type = 41; arguments.flags = 0x31;
    assert(attempt(&map.Head, &arguments));
    assert(method == 2863 && tokenValue == 41 && !addressValue && !sizeValue && flagValue == 0x31);
    arguments.address = 0x100000; arguments.size = 20480;
    assert(attempt(&map.Head, &arguments) && addressValue == 0x100000 && sizeValue == 20480);
    unsigned before = grantCalls;
    assert(dispatch(0, &map.Head, &arguments) == 0);
    assert(dispatch(1, &map.Head, &arguments) == 1);
    assert(dispatch(2, &map.Head, &arguments) == 2);
    assert(dispatch(0xe00002c1U, &map.Head, &arguments) == (int)0xe00002c1U);
    assert(grantCalls == before);
    assert(dispatch(KERN_DENIED, &map.Head, &arguments) == KERN_SUCCESS && grantCalls == before + 1);
    allow = false;
    assert(dispatch(KERN_DENIED, &map.Head, &arguments) == KERN_DENIED);
    allow = true;
    map.Head.msgh_bits = 0; assert(!attempt(&map.Head, &arguments)); map.Head.msgh_bits = MACH_MSGH_BITS_COMPLEX;
    for (unsigned size = 0; size < 100; size++) if (size != sizeof(__Request__io_connect_map_memory_into_task_t)) {
        map.Head.msgh_size = size; assert(!attempt(&map.Head, &arguments));
    }
    map.Head.msgh_size = sizeof(__Request__io_connect_map_memory_into_task_t);
    for (unsigned count = 0; count < 4; count++) if (count != 1) {
        map.msgh_body.msgh_descriptor_count = count; assert(!attempt(&map.Head, &arguments));
    }
    map.msgh_body.msgh_descriptor_count = 1;
    map.into_task.type = 1; assert(!attempt(&map.Head, &arguments)); map.into_task.type = 0;
    for (unsigned disposition = 0; disposition < 256; disposition++) if (disposition != MACH_MSG_TYPE_PORT_SEND) {
        map.into_task.disposition = disposition; assert(!attempt(&map.Head, &arguments));
    }
    map.into_task.disposition = MACH_MSG_TYPE_PORT_SEND;
    map.into_task.name = 0; assert(!attempt(&map.Head, &arguments));
    map.into_task.name = 23; assert(!attempt(&map.Head, &arguments)); map.into_task.name = 22;
    map.Head.msgh_remote_port = 0; assert(!attempt(&map.Head, &arguments)); map.Head.msgh_remote_port = 11;
    arguments.NDR.bytes[4] = 0; assert(!attempt(&map.Head, &arguments)); arguments.NDR = NDR_record;
    for (int message = 2800; message < 2900; message++) if (message != 2863 && message != 2864) {
        map.Head.msgh_id = message; assert(!attempt(&map.Head, &arguments));
    }
    map.Head.msgh_id = 2863;
    assert(!attempt(NULL, &arguments) && !attempt(&map.Head, NULL));
    __RequestKData__io_connect_unmap_memory_from_task_t unmap = {0};
    __RequestUData__io_connect_unmap_memory_from_task_t undo = {0};
    unmap.Head = map.Head;
    unmap.Head.msgh_id = 2864;
    unmap.Head.msgh_size = sizeof(__Request__io_connect_unmap_memory_from_task_t);
    unmap.msgh_body.msgh_descriptor_count = 1;
    unmap.from_task = map.into_task;
    undo.NDR = NDR_record; undo.memory_type = 42; undo.address = 0x200000;
    assert(attempt(&unmap.Head, &undo));
    assert(method == 2864 && tokenValue == 42 && addressValue == 0x200000 && !sizeValue && !flagValue);
    assert(dispatch(KERN_DENIED, &unmap.Head, &undo) == KERN_SUCCESS);
    unmap.from_task.name = 23; assert(!attempt(&unmap.Head, &undo)); unmap.from_task.name = 22;
    undo.NDR.bytes[4] = 0; assert(!attempt(&unmap.Head, &undo)); undo.NDR = NDR_record;
    unmap.msgh_body.msgh_descriptor_count = 2; assert(!attempt(&unmap.Head, &undo)); unmap.msgh_body.msgh_descriptor_count = 1;
    unmap.from_task.type = 1; assert(!attempt(&unmap.Head, &undo)); unmap.from_task.type = 0;
    unmap.from_task.disposition = 18; assert(!attempt(&unmap.Head, &undo)); unmap.from_task.disposition = 17;
    unmap.Head.msgh_size--; assert(!attempt(&unmap.Head, &undo));
    assert(!taskRefs && !connectRefs);
    puts("PASS: actual kobject decoder, generated map/unmap types, scoped denial dispatch and balanced port references");
}
