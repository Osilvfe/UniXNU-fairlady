# Run 75 source diagnostic

The device-owned sources `drivers/Display/UiProcessProbe.c` and
`drivers/BootProgress/BootProgress.c` switch the normal fixed panel to the
container daemons and usermanagerd. The old fault snapshots and panic paths
remain intact. This round adds no XNU patch, service bypass or binary patch.

The source builder recompiles the real service probe, updates only its member
in an independent display archive and performs the complete recorded kernel
link. Run 74's sleh.o and Run 73's kern_exec.o are reused without modification.
Commands, input hashes and independent image readback are retained in
`out/run75-analysis/`; see `docs/run75-service-state.md`.
