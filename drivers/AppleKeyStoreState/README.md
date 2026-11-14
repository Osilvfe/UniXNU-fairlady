# AppleKeyStoreState: event-only device adaptation

Run106 retains this event-only source as the Run105 fallback. Its separate, RAM-only
candidate uses pinned upstream state handling with explicit guards and no secure key operations;
see `patches/run106/README.md` and `docs/history/run106-ram-keystore.md`.
This directory's default service remains event-only; the candidate does not rewrite old release inputs.

This adapts the matching/publication part of UniXNU/AppleKeyStoreState at
`42ff83e08b2265fe741d4adaf084bebe003452ba`. `LICENSE.upstream` retains its
BSD-2-Clause-Patent terms. Source basename, `AppleKeyStore` runtime class,
component identity and `native_keyevents_allocate` entry are preserved.

Only the ordinary IOService notification/matching endpoint is provided.
Both `newUserClient` overloads always clear the output and return NotReady,
including for administrators. No state client, selector implementation,
unlock assertion, DER state encoder, keybag, passcode or cryptographic
operation is compiled. `sheng-aks` cannot enable one in this adaptation.
The upstream optional state implementation is deliberately not included.

`NativeKeyStoreEvents=true`, `KeyOperationsAvailable=false` and
`HardwareSEPAvailable=false` describe the boundary. Publication permits
the original `MKBEventsRegister` to find a service and request an ordinary
IOKit interest registration; it does not synthesize a keybag state event,
guarantee successful delivery, or provide protected storage.

The device-specific catalog personality is default-off and explicitly
compiled with `XNU_FAIRLADY_KEYSTORE_EVENTS=1` in Run 81. It uses an independent
IOBSD matching category. The existing original Sandbox, trust/root checks
and disposable RAM Data policy remain in place.

Build and evidence: `patches/run81/`, `docs/run81-native-services.md`.
The host boundary test uses the neighboring WatchdogCompat IOKit fixture;
it does not claim to simulate the real IOKit notification subsystem.
