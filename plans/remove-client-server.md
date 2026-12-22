# Completed: client-server netplay removal

## Outcome

The client-server simulation model was retired on 2026-12-21. The current model lets
each machine simulate its own kart and uses the host for shared items, ranks, and race
results. The obsolete input stream, session mode, puppet branches, engine hooks, wire
fields, tests, launch flags, and launcher files were removed. The wire protocol was
bumped from 33 to 34 so incompatible builds are rejected during the handshake.

## Current documentation

- [`multiplayer-plan.md`](multiplayer-plan.md): current multiplayer architecture.
- [`classic-contact-plan.md`](classic-contact-plan.md): remote pose and shared bumps.
- [`multiplayer-plan.md`](multiplayer-plan.md): current fixed gameplay rules.
- [`client-server-plan.md`](client-server-plan.md): short historical summary.
- [`netcode-architecture.md`](netcode-architecture.md): historical measurements only.

## Verification

The removal was followed by successful builds and network self-checks. Later cleanup
also removed the inert pacing compatibility flag; [`build_check.bat`](../build_check.bat)
passed again during the current cleanup. Manual verification of
[`pair.bat`](../netplay/pair.bat) remains required for steering, items, bumps, ranks,
race end, Battle, and mid-race join.

Generated instance settings and logs under [`netplay/host`](netplay/host) and
[`netplay/client`](netplay/client) are local artifacts, not source, and were left
untouched. No pre-existing submodule change was modified by the removal work.
