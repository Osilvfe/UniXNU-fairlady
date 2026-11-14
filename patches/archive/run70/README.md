# Run 70 source preservation

Run 69 hardware feedback stopped at the loader's green handoff marker.
Its linked entry code merges two 32-bit clears into an unaligned 64-bit store
before the first framebuffer write. Run 70 explicitly aligns the claim array
to eight bytes and retains the UI fault panels.

`device-run69-to-run70.patch` replays over the Run 69 source archive.
`source-files.tar.gz` and `source-manifest.json` preserve the source fix,
actual ARM64 entry regression, build/relink recipe, reports and documentation.
No new controller/XNU patch is required. See `docs/run70-entry-alignment.md`.

Keep the Run 69 build inputs: Run 70 recompiles the console and completely
relinks against the unchanged remaining objects, after byte-identical baseline
link verification. The source archive includes no Apple binaries, cache symbols,
disk images or owner keys, and is not a standalone toolchain/build snapshot.
Do not apply this delta over the already modified workspace.
Run 70 remains hardware-untested; prelink qualification flags remain false.
