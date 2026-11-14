from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
for name in ('audit-wire.py', 'test-original-dispatch.py'):
    previous = DEVICE / 'patches/run82' / name
    source = previous.read_text().replace('out/run82', 'out/run83')
    source = source.replace('unmapped_timestamps_and_all_other_nonzero_fields_refused',
                            'all_other_unmapped_nonzero_fields_refused')
    source = source.replace("'mapped_fields': ['swap ID'", "'mapped_fields': ['seven timestamps', 'swap ID'")
    exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
