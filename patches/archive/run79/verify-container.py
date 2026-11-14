from pathlib import Path


DEVICE = Path(__file__).resolve().parents[2]
previous = DEVICE / 'out/run74-analysis/verify-container.py'
source = previous.read_text().replace('run74', 'run79').replace('RUN74', 'RUN79')
source = source.replace('container-error-boot', 'xpc-reason-boot').replace('run73', 'run78')
source = source.replace("analysis = Path(__file__).resolve().parent", "analysis = device / 'out/run79-analysis'")
source = source.replace("assert b'NativeWatchdogCompat\\0' in kernel",
                        "assert b'NativeWatchdogCompat\\0' in kernel\n"
                        "    assert b'/private/var/mobile/Library/Preferences/.GlobalPreferences.plist\\0' in kernel\n"
                        "    assert b'com.apple.containermanagerd.system\\0' in kernel")
exec(compile(source, str(previous), 'exec'))
