# Plan: Netcode rubber-banding and tick prediction

## Goal
Investigate the reported host/client rubber-banding and the requested between-tick distance/acceleration behavior. Determine whether a safe, minimal correction is supported by evidence. No behavioral fix is currently retained.

## Bugs

### Netcode rubber-banding and asymmetric relative positions (2026-12-23): blocked pending owner decision
- **Complaint (verbatim, numbered as given):**
  1. can you check the netcode. in the tools folder there are powershell scripts to compare the host and client log files.
  2. "C:\AI\Games\SpaghettiKart\netplay\client\logs\Spaghetti Kart.log"
  3. "C:\AI\Games\SpaghettiKart\netplay\host\logs\Spaghetti Kart.log"
  4. i don't like the rubber banding of the client if i'm host. on the host sometimes the client is behind me, but on the client i'm ahead of the host.
  5. i know there is something that emulates the distance driven between the ticks. like a predictive acceleration simulation, make sure that is ok.
- **Expected vs actual:** Expected: stable remote-kart presentation without rubber-banding or a one-sided ahead/behind reversal; actual: the report describes client rubber-banding and position disagreement between peers.
- **Cause:** not proven. The evidence rules out horizontal engine acceleration as the dominant cause in the sampled moving human-puppet entries, but the current puppet probe measures logic updates rather than presented render frames. A snapshot-arrival continuity problem remains a plausible source-level candidate.
- **Attempts:**
  1. Recorded the complaint before exploration.
  2. Found that the initially supplied host and client logs were from different sessions; the client log had no useful puppet samples.
  3. Traced snapshot production, receipt, interpolation, engine movement, and the separate render interpolation path.
  4. Captured newer paired host/client logs and isolated races in [`netplay/analysis-latest`](netplay/analysis-latest) and [`netplay/analysis-instrumented`](netplay/analysis-instrumented).
  5. Added and built diagnostic-only engine entry/exit logging. Moving human-puppet samples showed zero horizontal position change and zero horizontal velocity/propulsion during the engine call on both peers.
  6. Tried removing the redundant position follow step and using the interpolated pose directly. The build and self-checks passed, but [`netplay/analysis-pose-fix`](netplay/analysis-pose-fix) still showed step variation and behind-target errors. This experiment was reverted.
  7. Tried a continuity-only snapshot handoff with shared helpers and a focused self-check. The build and self-checks passed, but [`netplay/analysis-handoff`](netplay/analysis-handoff) still had client step CV 71% and large behind-target errors. This experiment was also reverted.
- **Fix:** no behavioral source change retained. Both attempted corrections are reverted; only this investigation plan remains uncommitted.

## Decisions
- Do not add another predictor, extrapolation, or global fixed-timestep accumulator during this investigation.
- Treat [`PuppetDbg`](src/engine/network/NetPuppet.cpp:3100) as a logic-update probe, not as a measurement of presented render frames. [`GameEngine::ProcessGfxCommands()`](src/port/Engine.cpp:440) performs a separate interpolation of recorded matrices.
- Any next correction must preserve pose continuity when snapshots arrive early or late and must be checked with a paired runtime run and a render-time measurement.
- Preserve owner-driven physics, offline behavior, audio initialization, and the wire protocol.
- Do not commit automatically.

## Key findings
- [`NetSession::Tick()`](src/engine/network/NetSession.cpp:818) emits at most one state update per [`push_frame()`](src/port/Game.cpp:1022), while the configured 16 ms interval does not guarantee 60 Hz snapshots at the observed outer-loop cadence.
- [`NetPuppet::UpdatePuppets()`](src/engine/network/NetPuppet.cpp:2560) runs once per outer iteration after [`thread5_iteration()`](src/main.c:1177), so its probe samples logic updates rather than every interpolated present.
- On snapshot arrival, [`mPrevTargetPos`](src/engine/network/NetPuppet.h:254) is assigned the previous wire target. If the previous interpolation segment had not completed, the next drawn pose can jump instead of continuing from the current interpolated pose.
- [`GameEngine::ProcessGfxCommands()`](src/port/Engine.cpp:440) interpolates recorded matrices separately; the existing step-jitter metrics do not measure that presentation layer.
- Instrumented moving human-puppet samples showed no horizontal engine integration, so an engine-acceleration guard is not supported as the first fix.

## Tasks
- [x] Record the complaint and inspect the supplied logs and comparison tools.
- [x] Trace snapshot production/receipt, puppet interpolation, engine movement, and render interpolation.
- [x] Capture fresh paired logs and add diagnostic-only engine entry/exit evidence.
- [x] Try the direct interpolated-position experiment, record its failed paired result, and revert it.
- [x] Try the continuity-only snapshot handoff, record its mixed/failed paired result, and revert it.
- [ ] Owner decision: add a render-time diagnostic to measure the actual presentation seam, or stop with the clean source and retained investigation artifacts.

## Next step
Obtain owner approval for render-time instrumentation, or leave the source unchanged and preserve the investigation.

## Open questions / blockers
- The current logs do not independently prove the presented-frame cause because the puppet probe runs after rendering.
- Two behavioral correction attempts failed paired runtime verification and were reverted.
- No commit has been created; the only current workspace change is this untracked plan.
