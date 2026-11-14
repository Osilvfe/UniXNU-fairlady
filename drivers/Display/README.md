# fairlady display integration

The current matched 21H461 candidate is Run103. It adds default-off
XNU_FAIRLADY_UI_REPLY_PEER and XNU_FAIRLADY_SWAP_PATH observations. The first
uses the native special-reply server PID/linkage and the native SYNC_WAIT
semantics, with receive-right lookup, owner validation, referenced threads
and destinations, and no nested port locks. e6/e7/e8 name these sources;
ordinary receive-only e5 is not silently promoted. No send-path hook is added.
The second replaces the native17 summary with SW5 entry/lock/dispatch/endpoint
counts, actual method/endpoint results and backend validation. The GOP backend,
original bindings, IOUserClient93 object and real transfer/retirement path stay
unchanged. See `docs/history/run103-reply-swap.md` for limits and offline tests.

Run101 hardware shows separate
repeated synchronous waits in SB's MCProfileConnection, CH's ActivityKit/BSXPC
and LA's CoreDuetContext. Framework ownership does not identify a receiver PID.
The default-off XNU_FAIRLADY_UI_MACH_PEER follows sheng's Mach2 lookup design,
using the matching XNU x1/x3 ABI and referenced IPC spaces. Port lookup and
name resolution run only in the capture worker, outside task/scheduler locks
and process callbacks; the port unlock precedes name resolution. The same
14 rows show receiver PID/name and explicit status codes. Receive-only e5
is a candidate, not a proven send edge. See `docs/history/run102-mach-peers.md`.
No service policy, user code, UUID input, firmware, memory or root image changes.

Run102's 17:08 hardware video has two complete repeated SB Chrono-subscription,
CH ActivityKit/BSXPC and LA CoreDuetContext waits. Early e0 lookups find launchd,
but late samples are receive-only e5: SB names chronod while CH/LA have no PID.
These are not proven send edges, and -1 does not establish a missing service.
A send-time target/request association is needed before claiming the full chain.
The video was pulled read-only over ADB; this review does not rebuild the image.

Run100 hardware shows two
complete SpringBoard stacks waiting in CHSChronoServicesConnection extension
subscription; BB and LS main threads are in RunLoops, with no first frame.
The original matched plist assigns com.apple.chronoservices to chronod.
The default-off XNU_FAIRLADY_UI_CHRONO_CHAIN selects SB/chronod/liveactivitiesd
with SB/SW, CH/CW and LA/LW labels, ahead of all inherited modes. The last
role follows an upstream lead, not a proven runtime IPC edge. No daemon is
disabled. See `docs/history/run101-chrono-chain.md`. Native UUID inputs,
firmware, memory and the nonblocking 14-row budget remain unchanged.

Run99 hardware shows configd
and profiled main threads past the old waits and in RunLoops; no first frame
is established. A nehelper worker still sampled a LaunchServices server-store
request, so Run100's default-off XNU_FAIRLADY_UI_POST_UUID selects SB/BB/LS
with priority over inherited role macros. It retains the exact Run99 ADT and
native UUID inputs, firmware, memory and 14-row budget. See
`docs/history/run100-post-uuid-ui.md`; no service behavior is changed.

Run98 shows configd repeatedly
in gethostuuid (syscall 142); its actual ADT lacks both native platform-UUID
inputs. Run99 fixes the ADT generator and matched packer, retaining PD/NE/CD
and the exact Run98 probe source. It does not alter the syscall or publish a
synthetic UUID resource. The existing manifest seed is a development identifier,
not a measured hardware ECID. See `docs/history/run99-platform-uuid.md`.

Run97 video shows profiled
waiting synchronously in NEHelper configuration loading while SpringBoard still
waits for MCProfileConnection checkIn. The default-off
`XNU_FAIRLADY_UI_NETWORK_CHAIN` selects profiled/nehelper/configd with PD/PW,
NE/NW and CD/DW labels. The nehelper-to-configd hop remains unproven; no daemon
policy or service response changes. See `docs/history/run98-network-chain.md`
and `patches/run98/`. Memory, firmware and the 14-row HUD remain unchanged.

Run96 video distinguishes an
early CAMetalContextCreate sample from a later SpringBoard synchronous
MCProfileConnection checkIn wait; the former is not a proven lasting GPU block.
The default-off `XNU_FAIRLADY_UI_PROFILED` mode selects SB/profiled and alternates
root/mobile cfprefsd by four-pass groups. It retains Run96's 16-frame, four-page
frozen generations, bounded thread/map lifetimes and nonblocking publication.
The 14-row HUD and 4 GiB RAM/1 GiB volatile Data stay unchanged. This is observation,
not a service-response substitute or a first-frame fix. See
`docs/history/run97-profiled-wait.md` and `patches/run97/` in the device repository.

Run 85 hardware resolves SB's main-thread wait and BB/RB candidate-worker waits
to the original LaunchServices blocking server-store request, not an established
RunningBoard handshake failure. Run 86 explicitly enables the default-off
`XNU_FAIRLADY_LSD_TRACE` mode: LS/CM/SB slots, 16-frame bounded chains, four
display pages and rotating candidate-worker selection. The backend, adapter,
bridge and original bindings remain byte-identical. A separate source syscall
observer records bounded lsd filesystem results without changing service behavior.
See `docs/run86-lsd-diagnostic.md` for field interpretation and limits.

Run 84 hardware shows `copy=3/0 retire=3 sample=B:0 n=3` and
`ABI5 n=3 map=3 reject=0 rc=0`. The latest sample is an explicit blank request;
the cumulative sample count does not classify every earlier frame. No nonblank
UI frame is established. Run 85 leaves the backend, adapter and wire bridge
objects unchanged and exposes existing BB/SB fault/exit evidence after handoff.
An explicit default-off role-probe mode samples SB, BB and RunningBoard, each
with a separately referenced main thread/map and at most one candidate worker.
The 12-row HUD skips unchanged rows during idle polls and repaints after real
copies. See `docs/run85-ui-waits.md` for bounds and upstream comparisons.

Run 83's corrected user report is a last visible `ABI5 n=0`, an unspecified
`ABI74 n=x`, then black output. Neither a swap nor a frame is established by
that report. Run 84 adds a default-off, explicitly enabled three-row diagnostic
HUD after copy completion and during idle polls. It reports actual copy and
retirement observations, bounded source samples, and existing ABI failures.
The original GOP backend remains byte-identical; the HUD is not UI or a black
screen fix. See `docs/run84-scanout-hud.md` for draw budget and evidence limits.

Run 82 hardware confirms selector 5 reaches the adapter but is refused on the
unclassified first timestamp. Run 83 preserves the seven audited 64-bit timestamp
slots in place, with no second clock conversion. Other nonzero unknown fields,
including the pointer at 0x38, remain refused. Original setter/ingest and kernel
store instructions are exercised with the actual source translator; this is not
hardware frame validation. See `docs/run83-display-timestamps.md`.

Run 81 hardware reaches repeated completed display methods without a captured
BB/SB exit, but selectors 5 and 74 still return BadArgument. Run 82 adds an
explicit, default-off source dispatch adapter for the exact iOS 16 wire shapes.
Only audited basic swap fields translate; every unknown nonzero field, including
timestamps, is refused rather than discarded. Frame-info preserves the original
Unsupported result. No original code or client vtable changes. See
`docs/run82-display-wire.md` for qualification limits and the three compact ABI rows.

Run 68 restricts the launchd sample to PID 1 and reports PID/parent PID for
each role. Other names can still be inherited by fork children; the first
BSD thread is not necessarily a renderer. BootProgress separately retains
named BB/SB/xpcproxy exit counts and first nonzero exit information without
drawing on the exit path. See `docs/run68-ui-exit.md` for interpretation.

Run 68 hardware captured a first SpringBoard-name SIGTRAP and a first
backboardd-name SIGABRT. Run 69 adapts sheng's `BootFaultProbe.c` design in
BootProgress: trap hooks retain raw registers, while same-PID ordinary exits
with interrupts enabled perform bounded user reads. The existing UI area
switches to fixed SB/BB fault panels after capture, retaining its row budget
and exit counters. See `docs/run69-ui-fault.md` for fields and capture limits.

This board adapter connects the existing firmware GOP scanout to the upstream
`GopFramebuffer/NativeLegacyDisplay.cpp` CPU presentation backend. The original
21H461 IOMobileGraphicsFamily and IOSurface implementations remain unchanged.
The device keeps its SM8850 firmware display configuration and framebuffer.

`scripts/build-fairlady-display.py` checks the exact original executable hash,
constructor ancestry, 358 virtual slots, nine abstract leaves, compiled overrides,
IOSurface getters and selected original callsites before creating the archive.
`LegacyABI.template.h` derives from the sheng builder's opaque Legacy declaration;
the rest of its virtual declarations are generated from the audited layout.
The adapter also checks the original metaclass size at runtime before allocation.
These checks do not establish complete ABI or hardware qualification.

The source references used for this port are:

- `UniXNU/GopFramebuffer`: `cf3b42979a9c44219e7bb149543e6fc3388b58ed`.
- `UniXNU/UniXNU-sheng`: `08cde20edc3254ed6f7df8d0f5384fb887786e8f`,
  `scripts/build-gop-legacy-display.py` and the display lifecycle in `package/LegacyDisplayProbe.cpp`.
- `ShueiTsuki/data-a-live`: `81b71b1bfc7fdbfdd4c33cdc0e79f65f0c438177`,
  a same-SoC display/GPU reference. Its independent surface replacement is not used here.

`LICENSE.upstream` preserves the upstream BSD-2-Clause-Patent terms for the
reused declarations and implementation. The adapter omits sheng peripherals,
board register writes and original user-client vtable interposition.

The original families load normally. The owned Legacy subclass initializer runs
after its original parent is available. After IOBSD publication, the adapter waits
up to five seconds for IOSurfaceRoot, attaches the actual GOP memory resource
under `/arm-io`, and starts the display. Runtime scale is three scanout pixels per
logical point. A work-loop timer provides requested 60 Hz notifications; this is
not a measured panel vblank rate. No GPU acceleration or panel brightness control
is provided by this adapter.

The first transfer claims framebuffer ownership from BootProgress. Normal logs
and heartbeat then stop drawing, while bounded RAM observations continue. A failed
copy returns console ownership; panic takes it back and freezes diagnostics.
The original swap lifecycle retains IOSurface ownership and retires accepted CPU
copies through the unchanged original completion path.

Build with `CONFIG_XNU_NATIVE_LEGACY_DISPLAY=y`, the board archive recipe and
`XNU_DISPLAY_REFERENCE` pointing to the matching display-reference prelink.
The reference and final prelinks must contain IOMobileGraphicsFamily and IOSurface.
See `docs/run65-gop-display.md` for the image, arguments and required hardware evidence.

Run 65 hardware feedback reaches stage 10 and one client request, but has not
established a completed open or a frame transfer. Its transfer status of -1 is
the initial sentinel, not a measured copy failure.

The board enables the default-off `XNU_NATIVE_LEGACY_TRACE` source hook for
Run 66. It observes the common IOServiceOpen return, external-method dispatch
and notification-port registration only for clients whose provider is the owned
NativeLegacyDisplay. It never replaces the original client vtable or changes
arguments, return values, locking, permissions or completion behavior.
`DisplayTrace.h` keeps at most 16 concurrent observations without waiting;
completed slots may be reused, but outstanding calls are not overwritten.
Snapshots select the oldest outstanding call, or the newest completed call.
Overflow increments the RAM-only dropped counter and does not block dispatch.
The progress page shows three bounded lines at most once per second, skips
unchanged lines, and prints the initial sentinel as `NA`. See
`docs/run66-display-trace.md` for field definitions and test boundaries.

Run 66 hardware confirms a successful open by `IOMFB_FDR_…`, not a compositor
open. Run 67 additionally observes each of the three common method dispatch
filter decisions without changing them. This does not cover MIG rejection,
earlier argument validation, traps or every possible IOKit operation. A zero
counter is not proof that userspace sent no requests. Filtering also recognizes
the unique registry IDs of the last eight successfully constructed owned
clients, without retaining clients or depending on recyclable object addresses.

`UiProcessProbe.c` adapts the isolated worker/nonblocking publication design of
sheng's `BootProcessProbe.c` at `08cde20edc3254ed6f7df8d0f5384fb887786e8f`.
It instead obtains one referenced BSD thread under `proc_lock`, rather than
walking a raw `proc_task` thread list across exec transitions. It records saved
registers only for a waiting, non-runnable thread, never suspends a process, and
uses a try-lock for scheduler/task state. Map references survive collection;
at most two small dyld metadata reads per selected process occur only after
`proc_iterate` releases its process references. Capture may wait, but only its
separate five-second worker does so; the renderer copies complete snapshots
without waiting. These are observations, not replacements for missing devices.
See `docs/run67-ui-state.md` for the sampled roles, interpretation and limits.

With `XNU_FAIRLADY_UI_ROLE_PROBE=1`, role slots are disjoint main/worker pairs;
the older CM/C1/C2 mode remains the default. At most 16 task-list entries and
12 frame-chain pairs per selected thread are inspected every five seconds.
The first sampled waiting worker outside the parked-workqueue trap is only a
candidate, not a proven render thread. Names may be inherited across fork;
PID, parent, executable base, cache slide and read errors remain observable.
Only the independent probe worker performs potentially blocking user-map reads.

Run 87 explicitly enables the default-off `XNU_FAIRLADY_LSD_ACTIVITY` profile,
which selects only LS/LW (lsd) and IN/IW (installd), with up to 16 frame pairs.
The separate syscall-return observer also reads the actual calling lsd thread's
saved user stack outside the IRQ lock; this read may block in that thread.
Its bounded activity snapshots and matching paths share the existing fourteen-row
HUD. See `docs/run87-seeding-activity.md` for quotas, generation/page matching,
test results and the distinction between candidate waiters and actual callers.
