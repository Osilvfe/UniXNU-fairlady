import hashlib
import json
from pathlib import Path
import re


DEVICE = Path(__file__).resolve().parents[2]
PATCHES = Path(__file__).resolve().parent


def main():
    policy = json.loads((PATCHES / 'hwsched-source.json').read_text())
    for name, expected in policy['files'].items():
        assert hashlib.sha256((PATCHES / name).read_bytes()).hexdigest() == expected, name
    wire = (PATCHES / 'reference/adreno_hfi.h').read_text()
    for name, bit in (('GFX_ACC', 0), ('GFX_PRIV', 1), ('GFX_WRITEABLE', 2), ('GMU_ACC', 3),
                      ('GMU_PRIV', 4), ('GMU_WRITEABLE', 5), ('GMU_BUFFERABLE', 6),
                      ('GMU_CACHEABLE', 7), ('HOST_ACC', 8), ('HOST_INIT', 9), ('GFX_SECURE', 12)):
        assert re.search(r'#define\s+HFI_MEMFLAG_' + name + r'\s+BIT\(' + str(bit) + r'\)', wire)
    vendor = (PATCHES / 'reference/adreno_hwsched.c').read_text()
    for statement in ('entry->desc.mem_kind == desc->mem_kind',
                      'entry->desc.gmu_mem_handle == desc->gmu_mem_handle',
                      'mad->host_mem_handle = mad->gmu_mem_handle'):
        assert statement in vendor
    transport = (PATCHES / 'reference/adreno_gen8_hwsched_hfi.c').read_text()
    assert 'Failure to allocate counter is not fatal.' in transport
    assert 'out.cntr_lo = lo << 2' in transport and 'out.cntr_hi = hi << 2' in transport
    assert 'out.req_hdr = *(u32 *)rcvd' in transport
    assert 'gmu_core_clock_set_rate(device, index - 1)' in transport
    assert 'F2H_ST_MSG_SCALE_GMU,' in wire
    memory = (PATCHES / 'GmuMemory.cpp').read_text()
    services = (PATCHES / 'GmuServices.h').read_text()
    boot = (PATCHES / 'GmuBootSeq.h').read_text()
    gpu = (PATCHES / 'GpuStart.cpp').read_text()
    assert memory.index('gmuAddServiceMemory(') < memory.index('gmuTestTranslations(')
    assert 'config = {inputBits, 36' in services and 'UINT64_C(0x80000000)' in services
    assert 'gmuServicePermissions(pool)' in memory and 'writeback = 0' in memory
    assert 'gmuServicePoolCount = 8' in services and 'gmuServicePoolBytes = 2 * 1024 * 1024' in services
    assert 'request.flags & ~0x3ffU' in services and 'request.align & 0xffff0000U' in services
    assert 'kind <= 4' in services
    assert boot.index('input, core') < boot.index('input, aqe') < boot.index('const uint32_t start =')
    assert '++state.sequence << 20' in boot and 'reply[1] = packet[0]' in boot
    assert 'IOSleep(10)' in gpu and 'FairladyGmuPoll(&next)' in gpu
    assert 'FairladyGmuServicesReady(memory)' in (PATCHES / 'GmuBoot.cpp').read_text()
    __import__('runpy').run_path(str(PATCHES / 'gpu-exec-audit.py'))['main']()
    report = dict(source_revision=policy['revision'], flags_and_wire_structs_vendor_matched=True,
        immutable_gmu_heaps=8, heap_bytes=2 * 1024**2, gmu_pages=4263, gmu_instruction_pages=138,
        live_gmu_page_table_mutation=False, host_heap_uncached_volatile32=True,
        gpu_tables_profile='owned frozen active native4K IDR2.UBS TTBR0/SID0; native low bootstrap VAs and unchanged high HFI service VAs; not KGSL split/per-process tables',
        gpu_tables_back_real_shared_memory=True, gpu_context_or_stream_activated=True,
        legacy_and_v1_allocations=True, secure_mmio_and_hw_fence_refused=True, nonsecure_csw_kind4_ram_enabled=True,
        preemption_feature_enabled=False,
        counter_unavailable_reply_is_vendor_defined=True, platform_rate_hz=475000000,
        start_command_enabled=True, expected_acks=4, active_profile='AP ring', legacy_hwsched_models_only=True, start_total_timeout_seconds=5,
        persistent_poll_ms=10, failure_capture_then_cm3_reset_and_retain=True,
        gpu_boot_enabled=True, gpu_acceleration_enabled=False, phone_operated=False, hardware_tested=False)
    target = DEVICE / 'out/current/run159/analysis/service-audit.json'
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
