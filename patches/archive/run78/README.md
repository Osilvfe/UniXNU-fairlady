# Run 78 source initial-var bootstrap

`zzzl-fairlady-initial-var.patch` adds a default-off, device-only call after
actual RAM Data authorization and before the existing skeleton/launchd.
The existing fatal Data error also gains a bounded completed-entry count;
the panic condition is unchanged.

The implementation is `drivers/BootProgress/InitialVarSeed.h`. Its generated
read-only input comes from `scripts/build-fairlady-initial-var.py`, using the
audited 20H392 original files, not invented preferences, keys or service policy.
The recorded kern_exec compile explicitly enables the feature and supplies
both include paths. Generic full builds do not implicitly enable it.

The actual-code VFS/ASan/UBSan harness is `scripts/test-fairlady-initial-var.py`.
Source, generated-header and object hashes, complete-link inputs, final seed
readback and firmware/container checks are in `out/run78-analysis/`.
See `docs/run78-initial-var.md` for scope and limits.
