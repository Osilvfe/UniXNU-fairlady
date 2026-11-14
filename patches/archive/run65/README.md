# Run 65 source preservation

This round enables the source-built GOP CPU display backend and its original
21H461 MobileGraphics/IOSurface dependencies. Hardware and GPU acceleration
remain unverified. See `docs/run65-gop-display.md` for the boot command and scope.

`device-run64-to-run65.patch` contains the device source/configuration delta
against the Run 64 archive hashes. `source-files.tar.gz` preserves the complete
device display, observer, watchdog, tests and relevant build scripts, plus the
pinned upstream GOP source/header/license used by this build. No owner keys or
disk images are included. `source-manifest.json` records all source and artifact hashes.

The controller source was not edited this round. Existing dirty modifications
and the original display-load/late-start patches remain required. Preserve the
actual applied XNU diff in `out/run65-analysis/xnu-working-full.patch`.

Keep `out/run65-{build,prelink,image,analysis}`, `out/run65-display-reference`,
the dirty controller and original boot/root/trust/Data inputs. Device component
paths in build trees are live symlinks, not immutable historical source snapshots.
The archive is a preservation aid, not a complete standalone build environment.
Do not stack its incremental patch on the already modified working tree.
