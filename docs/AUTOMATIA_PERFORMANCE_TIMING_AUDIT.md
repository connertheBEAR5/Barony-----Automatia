# Automatia performance and simulation timing audit

**Status: offline audit and opt-in instrumentation complete; live performance cause unproven.** No Barony process was launched and no MCP game-control or test-execution permission was enabled for this work.

## Findings

- There is no replay-specific FPS cap, simulation slowdown, or controlled-stepping mechanism. Replay dispatch remains tied to logical simulation ticks.
- Rendering uses the normal frame limiter (`src/game.cpp`, `frameRateLimit`) with a default FPS limit of 60 from `src/main.cpp`. It may sleep with `preciseSleep`; VSync is configured through `src/init.cpp`. These are deliberate presentation pacing, not replay slowdown.
- `handleEvents` accumulates elapsed fixed-step time at a 50 Hz step. It subtracts all whole steps from the accumulator before applying `SAMSpeed::maxTicksPerFrame(5)`. At default speed, excess steps beyond the cap are discarded, rather than retained for later catch-up. A 50 ms interval yields two steps and a 10 ms remainder, so a frame rate near 20 FPS alone does not discard simulation steps. An interval exceeding 100 ms at 1x exceeds five steps and loses the excess. This is pre-existing catch-up policy and was not changed.
- MCP polling is not a main-thread pause: the native UI polls available pipe input with `PeekNamedPipe`, while the Python side polls asynchronously. A screenshot request is different: screenshot service performs synchronous `glReadPixels`, surface conversion, and PNG writing on the game thread and can cause a frame-time spike.
- Evidence snapshot construction/hash/JSON work and timeline/state/log writes are synchronous in the evidence path. Snapshot/state output incurs per-sample serialization and file I/O. Event serialization was redundant: the same event was dumped twice for timeline and run log. It is now serialized once and the identical bytes are written to both destinations. No asynchronous evidence writer was introduced.
- The swap/present measurement covers the wall time of `SDL_GL_SwapWindow`; it does not isolate GPU execution from driver, synchronization, or VSync waiting. Existing Phase 3E evidence contains no FPS, frame-time, simulation-TPS, CPU, or GPU measurements. Therefore the observed approximately 20 FPS cannot be attributed conclusively to Automatia, evidence I/O, screenshots, VSync, or the host graphics pipeline.

## Offline instrumentation and changes

`--automatia-performance-metrics` opts into bounded metrics; default behavior is disabled. With the switch enabled, the collector measures actual present intervals, rendered FPS, frame-time average/p50/p95/p99/max, simulation ticks per wall-clock second, catch-up-cap events, discarded fixed steps and active-simulation steps, maximum pending steps/remainder, snapshot build/hash, JSON serialization, timeline/state/log writes, event append, swap-call time, screenshot readback, and screenshot encode/write.

Frame samples are capped at 4,096 per ten-second reporting window. Percentiles describe the captured sample window; the emitted completeness flag is false if a window contains more frames than its sample capacity. Metrics are aggregated in memory and summaries are emitted at most once per ten seconds, not once per frame. Measurement wrappers avoid clock reads when disabled. Instrumentation overhead itself has not been benchmarked in a live game, and bounded aggregation/sorting/logging is not claimed to be zero-cost.

The existing fixed-step policy was extracted into a production helper and covered with offline tests for ordinary intervals, a 20 FPS interval, long and repeated stalls, scaled speed, cap behavior, and active simulation versus non-simulation/loading steps. Deterministic replay tick scheduling was not altered. The evidence event path now performs one JSON serialization per event while retaining byte-identical timeline/run-log records.

## Verification

- Windows Release targets `automatia_performance_tests`, `automatia_evidence_tests`, and `barony` built successfully. Focused Release CTest: `automatia_performance` and `automatia_evidence`, **2/2 passed**.
- Phase 3E evaluator tests: **20/20 passed**.
- Release executable SHA-256 after the build: `ba5803d32b857bd8e3fd01d46031c7504ec5bacfc6833c3c450f91e483685f2f`.
- Build cache: Steamworks ON, `BARONY_SUPER_MULTIPLAYER` ON (15-player), EOS OFF, PlayFab OFF.
- `git diff --check` passed, with only existing line-ending conversion notices.
- No live FPS or simulation-rate measurements were available. Build success and offline tests do not establish smoothness or runtime overhead.

## Safe live comparison proposal

No launch is authorized. If separately authorized, compare normal gameplay (A) with equivalent Automatia evidence-enabled gameplay (B), keeping executable, scene, resolution, graphics settings, VSync, and FPS limit fixed. Use warm-up plus repeated fixed-duration measurement windows and record the new bounded summaries. Compare rendered FPS/frame-time percentiles separately from simulation TPS and discarded-step counts. Capture/screen-observation overhead (C) should be measured only as a separate, controlled condition. Do not disable mandatory evidence in an acceptance replay, change event ticks, or infer GPU time from swap duration. Each game launch requires fresh explicit authorization. If asynchronous evidence processing is later considered, immutable ordered records, exact tick/phase identity, hashes, bounded queue behavior, worker errors, and durable completion before acceptance must be preserved; overflow or unflushed output must remain non-PASS.

## Independent Phase 3E work remains outstanding

This performance work does not resolve the separate Phase 3E executable-identity mismatch or the 515-point baseline-state divergence from the latest replay. Historical normal replay acceptance remains **FAIL**; native diagnostic restoration remains **LIVE PASS**; Phase 3F and S6 remain **NOT TESTED**. Do not rewrite reference evidence or historical results as part of performance work.
