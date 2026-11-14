# Run 74 source diagnostic

The device console adds `ContainerCallTrace.h` and the matching host test.
`zzzk-fairlady-container-svc.patch` calls the observer through the existing
ARM64 syscall trace entry only when `XNU_FAIRLADY_CONTAINER_PROBE=1`.
It is disabled by default; Run 74's recorded compile command enables it only
for the independently compiled `sleh.o`.

The observer reads a bounded active user stack only in IRQ-enabled ordinary
SVC context. It checks the original BaseBoard error-path return addresses,
the containing frame's original caller, and the exact 20H392 cache UUID before
publishing an original container error local. A SVC during the error window is
required, so lack of a capture is not evidence of success.

No original Apple userspace code, signature, root image, syscall results or
exception/exit policy is changed. There is no new drawing from syscall entry.
The old CM row displays the result and bounded-attempt status.

Run 73's two real service directories are retained, but its hardware photo
proves they did not resolve the exception. Run 74 reuses its exact kern_exec.o;
the console and sleh.o are source compiled, then the complete kernel is linked.
Build inputs, commands, checks and hashes are in `out/run74-analysis/`.
See `docs/run74-container-error.md` for the latest upstream checks and limits.
