# WatchdogCompat

`NativeWatchdogCompat` is a source-built userspace ABI bridge for boards that
do not have a qualified hardware watchdog. It exposes only connection type 1
to an administrator and implements selector 0 (`CheckEnabled`) as success with
one scalar output set to zero. Every other selector and malformed request is
rejected.

The service never maps registers, arms a timer, claims hardware monitoring, or
changes the original `watchdogd`. A guarded XNU matching alias maps the
userspace class request `IOWatchdog` to this distinct service class, avoiding a
metaclass collision with the prelinked Apple watchdog dependency.

The unchanged daemon also discovers `IOService` with an integer `IOPMUPrimary=1` before
checking selector 0, then writes `IOPMUBootStage=0xff` on its disabled exit path.
This must be an OSNumber, not OSBoolean: XNU property matching is type-sensitive.
This service exposes that bookkeeping interface, stores the stage only in the
registry/RAM, and sets `HardwarePMUAvailable=false`. `setProperties` accepts
only an administrator's single OSNumber property with that exact key/value.
Other properties and PMU operations are unsupported. No hardware PMU function
or persistent boot-stage storage is provided.

Run 81 sets the upstream `NativeSandboxGrantProcess` OSString to exactly
`watchdogd` on this service. The existing source IOKit grant mechanism covers
the native service's open/filter and property checks, not other services or
global Sandbox decisions. This name is a compatibility selector, not a
cryptographic identity: administrator/type checks in `newUserClient` and the
single-property administrator check in `setProperties` remain mandatory.
The original Sandbox remains loaded. See `docs/run81-native-services.md`.
