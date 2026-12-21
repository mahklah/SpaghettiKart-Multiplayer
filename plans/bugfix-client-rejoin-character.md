# Bugfix: Client rejoin character selection and running-lobby choice

## Goal

A client rejoining a session automatically requests its last character, falls back safely if it is taken, and can use the existing character tile picker in the lobby during the running game without forcing a rejoin.

## Bugs

### Client rejoin lacks the new character selection and running-lobby option (2026-12-21): implemented, build passed, in-game verification pending

- **Complaint (verbatim):** "if i rejoin as the client, is still don't have the new character selection. it should automatically select my last character but leave the option to \"choose character\" in the lobby of the running game"
- **Expected:**
  1. Rejoining as client automatically selects the client's last character when available.
  2. If that character is taken, the client gets a safe fallback instead of being blocked.
  3. The client can still open the lobby's "Choose character" tile picker while the game is running.
- **Actual:** The client does not get the expected new character selection or running-lobby choice after rejoining.
- **Status:** fixed, build passed, in-game verification pending
- **Cause:** the running-game rejoin enters the spectator branch, which only shows kart takeover buttons. The character tile picker is limited to lobby/result states, and spectators have no slot for the normal `Select` path.
- **Findings:** [`NetSession::AdmitSpectator()`](src/engine/network/NetSession.cpp:686) sends `spectating=1` with no slot. [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:417) shows takeover buttons. [`NetSession::RequestTakeover()`](src/engine/network/NetSession.cpp:1888) already sends the selected grid row to the host, and [`HandleTakeover()`](src/engine/network/NetSession.cpp:720) performs the host-authoritative handoff.
- **Decision:** reuse the existing character tile grid for takeable CPU karts. Preselect the saved character when it matches an available kart; selecting another tile requests that kart's takeover. Do not send `Select` for a spectator or change the handoff character after the race has started.
- **Attempts:**
  1. Traced normal rejoin and running-game spectator admission > identified the UI branch mismatch; no networking change yet.
  2. Reuse the existing takeover row flow with a character tile picker > initial implementation built, but review found duplicate-character row selection and missing no-kart message.
  3. Kept the first available row per character, restored the spectator no-kart message, and added a Takeover packet round-trip check > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Fix:** shared character tile picker in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:338), running-game takeover mapping in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:488), and takeover `Welcome` guard in [`NetSession.cpp`](src/engine/network/NetSession.cpp:1310).

### Lobby should visibly preselect the last character without forcing a rejoin (2026-12-21): in progress

- **Complaint (verbatim):** "in the lobby, the last character should already be preselected an visible as icon in the list. they can just say start race or choose character like in original lobby"
- **Expected:**
  1. The last character is already selected and visibly shown as an icon in the lobby list.
  2. The lobby keeps the original "start race" and "choose character" controls.
  3. Rejoining does not require another selection step before those controls are usable.
- **Actual:** The current lobby behavior does not make the saved character visibly preselected in the lobby list.
- **Status:** implemented, build passed, in-game verification pending
- **Owner clarification (2026-12-21):** "NO READY BUTTONS PLEASE. THIS IS JUST ABOUT REJOINING THE BATTLE MID RACE."
- **Scope decision:** no ready button and no start-permission changes. Keep the existing host start controls unchanged. This complaint is only about client rejoin into a running Battle.
- **Cause:** the running-game spectator UI hides the saved-character selection behind a popup and does not visibly mark the preselected character in the lobby list.
- **Attempts:**
  1. Re-read the lobby restore, roster, picker, and start flow repeatedly without changing code > loop guard triggered; no implementation attempt for this complaint yet.
  2. Added a visible selected-character preview and takeover-only character tiles > review found an invalid spectator `SetCharacter` call; removed it and restored the no-kart fallback > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Fix:** selected-character preview in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:348) and saved-character preselection/fallback in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:516). No ready or start button was added.

### Mid-race rejoin needs a primary Rejoin race action with optional character selection (2026-12-21): implemented, build passed, in-game verification pending

- **Complaint (verbatim):** "for human sakes, there should be first an option to \"rejoin race\" and character selection should be optional above."
- **Expected:**
  1. The mid-race client lobby presents a clear "Rejoin race" action first.
  2. Character selection is optional and appears above that action.
  3. The client can rejoin with the preselected last character without being forced through character selection.
- **Actual:** The current spectator tiles request a takeover immediately when clicked, and there is no dedicated "Rejoin race" action.
- **Status:** implemented, build passed, in-game verification pending
- **Cause:** spectator tile clicks immediately requested takeover instead of separating preference selection from the explicit rejoin action.
- **Attempts:**
  1. Made the picker return the selected character and moved `RequestTakeover` behind a dedicated "Rejoin race" button > [`build_check.bat`](build_check.bat) passed with `ALL NET SELF-CHECKS PASSED` and `BUILD+SELFCHECK OK`.
- **Fix:** optional character selection in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:338), with the explicit takeover action in [`MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp:521).

## Next step

Verify in a two-instance running Battle that the saved character is preselected, "Choose character" changes only the preference, and "Rejoin race" performs the host-authoritative takeover. Changes remain uncommitted for owner review.
