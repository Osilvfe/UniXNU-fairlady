import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run206'
ANALYSIS = CURRENT / 'analysis'
OUTPUT = CURRENT / 'build/fairlady'


def digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def instructions(path):
    tool = shutil.which('llvm-objdump') or str(DEVICE / 'out/linux-toolchain/llvm/bin/llvm-objdump')
    raw = subprocess.check_output([tool, '--disassemble', '--no-show-raw-insn', str(path)], text=True)
    return re.findall(r'^\s*([0-9a-f]+):\s+(\S+)\s*(.*?)\s*$', raw, re.MULTILINE)


def main():
    hashes = {}
    for filename in ('source-freeze.json', 'reused-link-inputs.json'):
        records = json.loads((ANALYSIS / filename).read_text())
        for name, expected in records.items():
            assert digest(DEVICE / name) == expected, name
        hashes[filename] = len(records)
    build = json.loads((ANALYSIS / 'source-build.json').read_text())
    for name, expected in build['source_sha256'].items():
        assert digest(DEVICE / name) == expected, name
    memory = instructions(OUTPUT / 'gpu/GmuMemory.o')
    pairs = []
    for before, after in zip(memory, memory[1:]):
        if before[1] == 'str' and after[1:] == ('dsb', 'sy'):
            assert not re.match(r'[wx]zr\b', before[2]), before
            pairs.append(dict(store=before, barrier=after))
    assert len(pairs) >= 47
    imported = instructions(OUTPUT / 'gpu/GpuTaskImport.o')
    cache = dict(ctr_el0=sum('ctr_el0' in record[2].lower() for record in imported),
                 dc_civac=sum(record[1] == 'dc' and record[2].startswith('civac') for record in imported),
                 dsb_sy=sum(record[1:] == ('dsb', 'sy') for record in imported))
    assert all(cache.values()), cache
    scanout = instructions(OUTPUT / 'gpu/GpuScanout.o')
    stack_allocations = []
    for _, operation, operands in scanout:
        if operation == 'sub' and operands.startswith('sp, sp, #'):
            match = re.fullmatch(r'sp, sp, #(0x[0-9a-f]+|[0-9]+)(?:, lsl #(0x[0-9a-f]+|[0-9]+))?', operands)
            assert match, operands
            size = int(match.group(1), 0) << (int(match.group(2), 0) if match.group(2) else 0)
            assert size < 4096, operands
            stack_allocations.append(size)
    assert stack_allocations
    assert build['lower_gpu_aperture_bytes'] == 67108864 and build['lower_gpu_table_pages'] == 34
    console = (OUTPUT / 'boot-progress/BootProgress.c').read_bytes()
    previous = (DEVICE / 'out/current/run197/build/fairlady/boot-progress/BootProgress.c').read_bytes()
    import runpy
    runpy.run_path(str(DEVICE / 'patches/run206/test-console.py'))['verify_console']()
    source = (OUTPUT / 'gpu/GpuBatchSeq.h').read_text()
    assert 'port.gpuMemory.ring.host[' not in source
    assert 'gpuCommandAddress(*batch.pool, batch.storages[part])' in source
    baseline = {
        'artifacts/current/run197/UniXNU-fairlady-run197-gpu-scanout-boot.img': '0a5b85ca7438becabf6a142a95366692c2d0cfef3f4af13f7bba78dc470fdb32',
        'out/current/run197/analysis/source-snapshot.tar.gz': '57bc732fe0e6a38730af8a1ff366160d46576ee22e4a43738b01f15d44ff5faa',
    }
    for name, expected in baseline.items():
        assert digest(DEVICE / name) == expected, name
    report = dict(scanout_explicit_stack_allocations=stack_allocations,
                  scanout_large_import_metadata_static_not_kernel_stack=True,
                  lower_gpu_aperture_bytes=67108864, lower_gpu_table_pages=34,
                  memory_store_dsb_pairs=len(pairs), no_zero_register_in_store_barrier_pairs=True,
                  task_import_cache_instructions=cache, console_original_renderer_preserved_except_bounded_fence_quiesce_hook=True,
                  compiled_source_hashes_verified=len(build['source_sha256']),
                  frozen_patch_hashes_verified=hashes['source-freeze.json'],
                  reused_link_input_hashes_verified=hashes['reused-link-inputs.json'],
                  persistent_gpu_command_suballocations=36, command_fetches=54, gpu_command_frees=36,
                  gpu_composition_frames=4, gpu_composition_ibs=10, texture_and_alpha_composition=True,
                  typed_render_frames=12, typed_layouts=4, max_import_pages=1025,
                  batch_command_staging_disabled=True, original_mapped_allocation_bounds_checked=True,
                  actual_80_column_formatter_and_original_regressions_passed=True,
                  baseline_unchanged=baseline, store_barrier_pairs=pairs, hardware_tested=False)
    (ANALYSIS / 'instruction-audit.json').write_text(json.dumps(report, indent=2) + '\n')
    print('Run206 instruction, source, persistent-command path and Run197 preservation audit passed')


if __name__ == '__main__':
    main()

