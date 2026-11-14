#!/usr/bin/env python3
"""Build the documented UniXNU Linux toolchain in a user-owned directory."""

import argparse
import hashlib
import json
import os
import runpy
import subprocess
from pathlib import Path


DEVICE = Path(__file__).resolve().parents[1]


def build(upstream, prefix, jobs):
    source = upstream / 'scripts/linux/setup-toolchain.py'
    installer = runpy.run_path(str(source))
    host = installer['host_tools']()
    work = prefix / 'sources'
    work.mkdir(parents=True, exist_ok=True)
    clt = prefix / 'CommandLineTools/usr'
    xctoolchain = prefix / 'XcodeDefault.xctoolchain/usr'
    include = clt.parent / 'SDKs/MacOSX.sdk/usr/include'
    report = {
        'upstream_commit': subprocess.check_output(['git', '-C', str(upstream), 'rev-parse', 'HEAD'], text=True).strip(),
        'installer_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
        'llvm_commit': installer['LLVM_COMMIT'],
        'cctools_ref': installer['CCTOOLS_PORT_REF'],
        'prefix': str(prefix),
        'jobs': jobs,
        'ldflags': os.environ.get('LDFLAGS', ''),
        'completed': [],
    }

    def complete(stage):
        report['completed'].append(stage)
        (prefix / 'toolchain-build.json').write_text(json.dumps(report, indent=2) + '\n')
        print(f'COMPLETED: {stage}', flush=True)

    clang = installer['llvm'](prefix, work, jobs, host)
    complete('llvm')
    installer['shims'](clt, xctoolchain, clang)
    complete('shims')
    installer['cctools'](clt, include, work, jobs, host)
    report['cctools_commit'] = subprocess.check_output(
        ['git', '-C', str(work / 'cctools-port'), 'rev-parse', 'HEAD'], text=True).strip()
    complete('cctools')
    installer['mig'](clt, include, work, host)
    complete('mig')
    installer['iig'](xctoolchain, work, host)
    complete('iig')
    installer['host_cc'](clt, include, host)
    complete('host_cc')
    installer['lzfse'](prefix, work)
    complete('lzfse')
    for path in (clang, clt / 'bin/ld', clt / 'bin/libtool', clt / 'libexec/migcom',
                 xctoolchain / 'bin/iig', clt / 'bin/xnu-host-cc', prefix / 'bin/lzfse'):
        if not path.is_file():
            raise SystemExit(f'toolchain component missing: {path}')
    complete('ready')
    print(f'UNIXNU_TOOLCHAIN={prefix}', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--upstream', type=Path, default=DEVICE.parent / 'UniXNU')
    parser.add_argument('--prefix', type=Path, default=DEVICE / 'out/linux-toolchain')
    parser.add_argument('-j', '--jobs', type=int, default=2)
    arguments = parser.parse_args()
    if arguments.jobs < 1:
        parser.error('--jobs must be positive')
    build(arguments.upstream.resolve(), arguments.prefix.resolve(), arguments.jobs)


if __name__ == '__main__':
    main()
