from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run85/build-image.py'
source = previous.read_text().replace('out/run85', 'out/run86').replace('out/run84', 'out/run85')
source = source.replace("replace('run84', 'run85')", "replace('run85', 'run86')")
source = source.replace("replace('scanout-hud-boot', 'ui-waits-boot')", "replace('ui-waits-boot', 'lsd-diagnostic-boot')")
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
