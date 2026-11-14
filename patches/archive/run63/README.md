# Run 63 source preservation

This round changes the device's source-built watchdog service and panic renderer,
not the original Apple programs or the generic kernel matching implementation.
The authoritative sources remain in `drivers/WatchdogCompat/`,
`drivers/BootProgress/`, and the corresponding build/test scripts.

`device-run62-to-run63.patch` contains the two production source deltas against
the Run 62 hashes, not against repository HEAD. Do not stack it on the already
modified working tree. `source-files.tar.gz` preserves the complete device
sources, tests and relevant scripts, including otherwise untracked files.
`source-manifest.json` hashes those inputs and the preservation artifacts.

The controller personality and userspace class alias are unchanged from Run 62;
the existing `patches/run62/native-watchdog-compat.patch` remains required.
No new general IOService matching exception is introduced.
The applied XNU working diff is retained in
`out/run63-analysis/xnu-working-full.patch`.

Build trees assemble device components as symlinks to the live working tree:
their source paths are not immutable per-run snapshots. Use the source hashes,
preserved patches/archive and original compiled artifacts when investigating
older photos; do not assume a Run 62 source symlink still contains Run 62 text.

Preserve `out/run63-{build,prelink,image,analysis}`, the existing dirty controller,
original boot/root/trust/Data inputs, and owner archive. This is not a complete
fresh-checkout reproduction package. Nothing is committed or uploaded.
See `docs/run63-pmu-compact.md` for the actual test boundaries and boot command.
