# Run 73 source increment

`zzzi-owner-data-service-homes.patch` extends the existing verified RAM Data
directory initializer with two original 20H392 directories:

- `/private/var/empty`: 0755, uid 0, gid 3.
- `/private/var/installd`: 0755, uid 33, gid 33.

These metadata values come from the original APFS directory records, not
inferred accounts or a fabricated container. No keys, user records, container
metadata, resource files or setup-completion markers are supplied.

The controller carries the same patch and reverses it before the earlier
overlapping directory patches when preparing an existing tree. Run 73 compiles
an independent `kern_exec.c` copy and the console, then replaces only their
link inputs in a complete link. It does not modify Run 69 objects or patch
kernel machine code. Commands and hashes are in `out/run73-analysis/`.

The console's existing XP exit row now records both original container-daemon
names as CM. It retains the first abnormal named exit, does not read user memory
or draw in the exit-counter path, and adds no screen rows.

The missing directories are confirmed; whether they resolve backboardd's nil
system-container path remains a hardware-test question. Full archival is
deferred to keep the test-image turnaround short.
