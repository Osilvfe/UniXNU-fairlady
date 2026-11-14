# Run 71 source preservation

Run 70 hardware confirms the corrected early entry and captures SpringBoard's
main-CADisplay assertion, plus backboardd's libc++abi/ObjC terminate path.
Run 71 reads bounded original crash annotations on the same-PID ordinary
backboardd SIGABRT exit, gated by the exact original cache UUID and v5 layout.
See `docs/run71-bb-reason.md` for evidence, field limits and the boot command.

`device-run70-to-run71.patch` replays over the Run 70 source archive.
The archive/manifest include source headers, positive/negative host checks,
actual entry validation, original cache analysis and recorded build recipes.
No new XNU/controller patch is required and existing hooks/policies remain.

Keep the unchanged Run 69 link inputs and each round's actual binaries outside
this source archive. No Apple binaries, symbols, disk images or owner keys are
included. Do not apply this delta over the already modified workspace.
Run 71 is hardware-untested; prelink qualification flags remain false.
