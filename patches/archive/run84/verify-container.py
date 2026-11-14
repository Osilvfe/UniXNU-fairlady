from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'patches/run81/verify-container.py'
source = previous.read_text().replace('run81', 'run84').replace('RUN81', 'RUN84')
source = source.replace('native-services-boot', 'scanout-hud-boot').replace('run80', 'run83')
exec(compile(source, str(previous), 'exec'), {'__file__': str(previous)})
