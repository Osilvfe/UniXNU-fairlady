# Fairlady read-only store probe

Run 88 uses the existing NativeUfs store API to inspect a window below the
dedicated unixnu partition's final 1 GiB reserve. The default-off
`XNU_FAIRLADY_STORE_PROBE` build profile rejects physical store, export and log
writes and cache synchronization, including when mode 2 is requested.

The shared inspector validates the dedicated 64 GiB layout, current root image
length and guard, and checks GPT CRCs before and after. The Run 88 profile reads
only the first and last 4 KiB blocks. Run 89 explicitly enables the default-off
`XNU_FAIRLADY_STORE_SCAN` profile to scan every block in a separate worker, using
32-block batches and a 60-second budget. It records nonzero-block counts and
the first relative nonzero-block index. Neither profile restores overlay pages.

`StoreProbeState.h` provides atomic scan progress and publishes terminal state
before the fourteen-row HUD reads its completed details. `Test.cpp` covers the
endpoint inspector; `ScanTest.cpp` covers the full scan and actual worker entry,
including lifetime and allocation failures. The common source patch remains
under `patches/run88/`. See `docs/run89-store-fullscan.md` for current limits,
tests and the hardware evidence needed.
