# Run 69 source preservation

Run 68 hardware captured a first SpringBoard-name SIGTRAP and a first
backboardd-name SIGABRT. This build records bounded same-PID fault details
using the trap/exit separation in sheng's pinned `BootFaultProbe.c` design.
See `docs/run69-ui-fault.md` for the evidence, upstream limits and boot command.

`device-run68-to-run69.patch` records changes against the Run 68 source archive.
The existing XNU trap and exit hooks are reused; no new controller patch is
required. Preserve all earlier dirty controller work and source patches.
`source-files.tar.gz` and `source-manifest.json` preserve sources, tests,
documentation and diagnostic inputs without Apple binaries, symbols, disk
images or owner keys. The manifest verifies exact replay over the Run 68 archive.

Do not apply this delta over the already modified working tree. Build driver
paths are live links, not snapshots. Keep the Run 68 hardware record, Run 69
source kernel/object/archive, prelink report and independent container checks
under `out/run69-*`, along with the fixed Run 36 firmware chain.
Run 69 remains hardware-untested and the prelink qualification flags remain false.
