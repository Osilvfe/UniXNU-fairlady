# Run 66 source preservation

This is an owned-display client observation build, not a first-frame fix.
See `docs/run66-display-trace.md` for the runtime fields and verification limits.

`native-legacy-userclient-trace.patch` is the new XNU source patch.
`controller-run65-to-run66.patch` records only this round's controller recipe
delta; preserve all pre-existing dirty controller work. `source-files.tar.gz`
preserves the device sources, relevant tests and build recipes, the new patch,
and the pinned upstream GOP backend. `source-manifest.json` records hashes.
No keys or disk images are included. The full applied XNU diff remains in
`out/run66-analysis/xnu-working-full.patch`.

Keep Run 65 and the unchanged Run 36 UEFI baseline. Build-tree driver links
are live, not historical snapshots. Do not stack these deltas on the already
modified workspace. This archive is not a complete standalone toolchain.
