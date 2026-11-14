from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run85/verify-container.py'
source = previous.read_text().replace('run85', 'run86').replace('RUN85', 'RUN86')
source = source.replace('run84', 'run85').replace('ui-waits-boot', 'lsd-diagnostic-boot')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
