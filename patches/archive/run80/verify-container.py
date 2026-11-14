from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'out/run74-analysis/verify-container.py'
source = previous.read_text().replace('run74', 'run80').replace('RUN74', 'RUN80')
source = source.replace('container-error-boot', 'sandbox-policy-boot').replace('run73', 'run79')
source = source.replace("analysis = Path(__file__).resolve().parent", "analysis = device / 'out/run80-analysis'")
source = source.replace("assert b'NativeWatchdogCompat\\0' in kernel",
                        "assert b'NativeWatchdogCompat\\0' in kernel\n"
                        "    assert b'NativePrelink: required Sandbox policy not registered @%s:%d\\0' in kernel\n"
                        "    assert b'/private/var/mobile/Library/Preferences/.GlobalPreferences.plist\\0' in kernel")
exec(compile(source, str(previous), 'exec'))
