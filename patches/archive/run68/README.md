# Run 68 source preservation

This is a targeted UI exit-reason observation build, not a first-frame fix.
See `docs/run68-ui-exit.md` for the Run 67 photos, qualified PC analysis,
the PID 1 sampling correction, named-exit limits and temporary boot command.

`device-run67-to-run68.patch` records this round against the Run 67 source
archive. No new XNU/controller patch is needed: the existing exit hook is
reused. Keep all earlier dirty controller changes and source patches.
`source-files.tar.gz` and `source-manifest.json` preserve the current inputs,
tests and documentation without Apple binaries, symbols, images or owner keys.

Do not replay this delta over the already changed workspace. Resolved build
driver paths are live links, not snapshots. Keep `out/run68-analysis` reports,
the source kernel, prelink report, Run 67 image and fixed Run 36 firmware chain.
The archive is not a standalone toolchain or a claim of runtime qualification.
