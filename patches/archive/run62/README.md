# Run 62 source manifest

The authoritative new component is `drivers/WatchdogCompat/`, with its actual
client and ABI tests. Its builder and original-program instruction tests are
`scripts/build-fairlady-watchdog-compat.py` and
`scripts/test-fairlady-watchdog-compat.py`.

`native-watchdog-compat.patch` is the new guarded XNU personality and userspace
matching alias. The effective build uses the identical file under
`out/linux-controller/patches/xnu/`. Generic kernel IOService matching remains
unchanged. The userspace bridge has a distinct metaclass, avoiding collision
with the original AppleARMWatchdogTimer dependency.

The two `*-full-current.patch` files describe the current tracked files against
their respective repository HEADs, including earlier uncommitted changes.
They are preservation snapshots, not standalone incremental patches to apply
on top of a dirty controller. Earlier patches, original inputs, external
headers and owner archives remain required.

`source-manifest.json` records the exact component, builder, tests, display and
preservation patch hashes. New files remain in the normal source directories;
they are not automatically included by a diff of previously tracked files.

Preserve `out/run62-{build,prelink,image,analysis}` and the dirty controller.
The complete applied XNU working diff is also retained in
`out/run62-analysis/xnu-working-full.patch`. Nothing is committed or uploaded
by this round.

Verified outputs:

```text
source     c30ba80855843babd72db1f30e6fd6d462299b08edbdb15afefc748a8b3000a7
prelinked  2b0c2d0fdece057ea62b5da07675bf23e7b252830d79047a82f70d892b256e01
boot image f9fde7787b4c6c8a4aed64cc2b172a190054729c5ce44568ec271acbd8e09e95
```

Host tests and container readback pass. Hardware remains untested. See
`docs/run62-watchdog-compat.md` for ABI boundaries and the required next photo.
