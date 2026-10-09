# Contributing

Create a focused topic branch, keep commits reviewable, and preserve unrelated
local work. Do not reset or clean a dirty checkout to make a change easier.
Do not force-push or rewrite shared history.

Before submitting a change:

1. Configure a fresh build directory with the feature profile the change affects.
2. Build barony and editor when shared source or editor behavior is involved.
3. Run CTest and record disabled or unavailable tests explicitly.
4. For VR, test both the desktop/OpenXR-disabled and OpenXR-enabled compile
   paths. A math test is not a headset acceptance test.
5. For Playable-Z, map serialization, networking, or persistence changes,
   review the relevant characterization and manual acceptance procedures.
6. Update focused documentation when behavior or build requirements change.

Use the status categories in docs/STATUS.md precisely. Do not call a feature
stable solely because its source compiles. Do not weaken or delete an
assertion to make a test pass.

Much of the source retains long-standing Barony formatting conventions. Match
surrounding code, keep new interfaces explicit, validate network input and
serialized data at boundaries, and do not commit secrets or machine-specific
paths.

Review license and notice files before redistributing source, binaries, assets,
SDKs, or middleware.
