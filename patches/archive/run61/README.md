# Run 61 source patch manifest

Run 61 is a source-built diagnostic revision. It does not use the legacy
absolute-address kernel patcher.

Hardware result recorded from `2026-10-26-23-42-40-576.jpg`: the fixed RUN61
banner and all exception/exit hooks are visible. Two watchdogd ASLR slides
normalize to BRK `0x10000b1d8`, immediately after the unchanged program's
missing-`IOWatchdog` assertion. The raw FP chain also matches the connection
function and main. See `docs/run61-ux-exception-trace.md` for the evidence.

Authoritative working sources:

- `drivers/BootProgress/BootProgress.c`
- `drivers/BootProgress/Test/user-trap.c`
- `out/linux-controller/patches/xnu/zzz-boot-progress.patch`

The Run 60 full device diff remains in
`patches/run60/device-boot-progress-full.patch`. Run 61 adds the fixed version
markers, all-process exit record, critical-exit display, prioritized first or
watchdogd breakpoint record, and the XNU `handle_ux_exception` hook described
in `docs/run61-ux-exception-trace.md`.

The controller checkout is intentionally dirty and contains required earlier
source patches. Do not replace it with a clean checkout or apply this round in
isolation. Preserve `out/run61-build`, `out/run61-prelink`, and the controller
tree until the device result has been recorded.

Verified outputs:

```text
source     eef26f539c0b3acaff115b03c99ef0f2111af96f264ed489cfa1d068126c83c3
prelinked  80a6eb39a1567504032e3783ea8185e6598f8ae747952660df21deb54fb42aaf
boot image 2fccb270bdc672ba8e731641ae0104012ed89db15829de22345f095958dc36c0
```
