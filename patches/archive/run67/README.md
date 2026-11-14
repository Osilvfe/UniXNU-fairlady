# Run 67 source preservation

This is a UI-process and display-RPC observation build, not a first-frame fix.
See `docs/run67-ui-state.md` for runtime fields, source references and limits.

`native-legacy-z-rpc-trace.patch` adds the new guarded XNU observations.
`controller-run66-to-run67.patch` preserves only this round's recipe delta;
keep all pre-existing dirty controller changes. `device-run66-to-run67.patch`
records changes against the Run 66 source archive. `source-files.tar.gz`
preserves current board code, tests, recipes and upstream references; its
manifest records hashes. Apple binaries, disk images and owner keys are absent.
Keep `out/run67-analysis/xnu-working-full.patch` and the actual build reports.

Driver paths in resolved build trees are live links, not historical snapshots.
Do not apply these increments again to the already modified workspace. Preserve
Run 66 and the fixed Run 36 firmware inputs. This is not a standalone toolchain.
