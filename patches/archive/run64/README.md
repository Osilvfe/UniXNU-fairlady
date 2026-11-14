# Run 64 source preservation

The process-stage hook records process name, PID and stage in the existing RAM
ring without drawing text or issuing a display barrier. Low-frequency stages,
the existing heartbeat and compact panic page remain enabled.

`device-run63-to-run64.patch` preserves the renderer and test deltas against the
sources archived for Run 63, verified against that round's manifest. Do not stack
it onto the already modified working tree. `source-files.tar.gz` preserves the
complete device BootProgress/WatchdogCompat sources, tests and relevant scripts.
No owner keys are included. `source-manifest.json` hashes those files and artifacts.

No controller or XNU patch changes were made this round. Existing controller
modifications and `patches/run62/native-watchdog-compat.patch` remain necessary.
The applied XNU working diff is in `out/run64-analysis/xnu-working-full.patch`.

Preserve `out/run64-{build,prelink,image,analysis}`, the dirty controller and
original boot/root/trust/Data inputs. Build-tree component symlinks point at the
live working tree; they are not frozen historical sources. See
`docs/run64-quiet-exec.md` for evidence, test boundaries and the boot command.
Nothing is committed, flashed or uploaded.
