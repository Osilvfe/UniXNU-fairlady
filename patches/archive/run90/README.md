# Run90: strict persistent Data

The user explicitly authorized writing the dedicated `unixnu` partition. This
profile permits only the Run89-verified 8194-block window at 4K LBA `0x762bafe`.
It never flashes a phone, writes the root-image window, or enables log/export
storage. It retains the exact immutable Run58 APFS seed and uses the upstream
changed-page overlay, with a device-specific strict validation gate.

Build and check from the device repository:

```sh
python patches/run90/build-source.py
python patches/run90/build-image.py
python patches/run90/test.py
python patches/run90/verify-source.py
python patches/run90/verify-abi.py
python patches/run90/verify-container.py
```

The source builder applies the three source patches to isolated copies. It
recompiles UFS, RamBlock, kern_exec and the console and fully relinks the kernel;
other recorded objects and original storage bindings are reused with hashes.
The existing user-directory toolchain, controller modifications, original Apple
components, original trust bundle and historical build inputs are required.
The builder refuses to overwrite a previously linked Run90 kernel.

The Data marker skips the original-var bootstrap after its first successful
completion; it does not skip LaunchServices or manufacture database/service
success. The 32 MiB Data volume is unencrypted and remains capacity-limited.
The boot image is an experimental, unqualified prelink. Hardware FUA behavior,
successful reboot recovery, seeding completion and UI remain unverified.

See `docs/run90-persistent-data.md` for bounds, failure behavior and two-boot
acceptance criteria. There is no automatic reset or reformat command.
