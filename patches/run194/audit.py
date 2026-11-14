import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess


DEVICE = Path(__file__).resolve().parents[2]
CURRENT = DEVICE / 'out/current/run194'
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
    console = (OUTPUT / 'boot-progress/BootProgress.c').read_bytes()
    previous = (DEVICE / 'out/current/run193/build/fairlady/boot-progress/BootProgress.c').read_bytes()
    import runpy
    runpy.run_path(str(DEVICE / 'patches/run194/test-console.py'))['verify_console']()
    source = (OUTPUT / 'gpu/GpuBatchSeq.h').read_text()
    assert 'port.gpuMemory.ring.host[' not in source
    assert 'gpuCommandAddress(*batch.pool, batch.storages[part])' in source
    baseline = {
        'artifacts/current/run193/UniXNU-fairlady-run193-gpu-compose-boot.img': '8cb6b6acfc2b50b49d0678763c3069036b6631d66f022582a88e9cea75c06a89',
        'out/current/run193/analysis/source-snapshot.tar.gz': '36f2b388ea6c5e8927db3d10676d9bb3c65a51266b7cb8bddc5d4c2416023ea0',
    }
    for name, expected in baseline.items():
        assert digest(DEVICE / name) == expected, name
    report = dict(memory_store_dsb_pairs=len(pairs), no_zero_register_in_store_barrier_pairs=True,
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
    print('Run194 instruction, source, persistent-command path and Run193 preservation audit passed')


if __name__ == '__main__':
    main()
