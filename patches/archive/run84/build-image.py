from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run83/build-image.py'
source = previous.read_text().replace('out/run83', 'out/run84')
source = source.replace('out/run82-analysis', 'out/run83-analysis')
source = source.replace("replace('run82', 'run83')", "replace('run83', 'run84')")
source = source.replace("replace('display-wire-boot', 'display-timestamps-boot')",
                        "replace('display-timestamps-boot', 'scanout-hud-boot')")
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
