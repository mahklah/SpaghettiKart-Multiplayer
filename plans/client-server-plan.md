# Historical: client-server netplay

> **Retired 2026-12-21.** The host-simulates-all-karts model, its launchers, wire fields,
> and engine branches were removed. The current multiplayer model is documented in
> [`multiplayer-plan.md`](multiplayer-plan.md); the completed removal is recorded in
> [`remove-client-server.md`](remove-client-server.md).

The experiment compared each machine simulating only its own kart with one host
simulation for every kart. The measurements led to host-relayed items, ranks, race-end
state, and kart-bump events rather than retaining the client-server implementation.
This document is retained only to explain that decision; its implementation details and
open-item lists are obsolete.
