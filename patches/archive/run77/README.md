# Run 77 software identity correction

The source ADT generator now emits the matching iPhone10,3 / D22 / phone
identity and home-button metadata while preserving fairlady hardware matching,
the owned memory window and existing security fields. Exact legacy ADTs are
recognized only for guarded source regeneration, not arbitrary byte mutation.

The console changes only its run marker. No new diagnostic or XNU patch is
introduced. Original initial-var metadata and files were audited, not silently
seeded or declared equivalent. See `docs/run77-ios-identity.md` and the recipes,
hashes and readback reports in `out/run77-analysis/`.
