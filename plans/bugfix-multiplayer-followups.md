# Plan: Multiplayer and UI follow-up fixes

## Goal
Resolve the five reported follow-up issues in order, with investigation, a minimal fix or verification, the required build check, and documentation for each item.

## Decisions
- Use the user's original numbered complaint list as the canonical work order.
- Handle one bug at a time; do not pre-search for later bugs.
- Do not commit automatically.

## Bugs

### 1. Clients should see host-selected maps (build checked; runtime verification pending)
- **Complaint (verbatim):**
  1. clients should also see the maps selected from the host.
- **Expected:** clients can see the maps selected by the host.
- **Actual:** reported as missing or not visible to clients.
- **Cause:** `MultiplayerWindow.cpp` keeps the host GP map list in local `sGpTracks`/CVar state and hides that editor from clients. `LobbyPayload` carries only `trackId`, while the full host map sequence exists only in `GpStartPayload`, which is sent when the GP starts rather than as a lobby snapshot. Clients therefore cannot see the host's selected map list in the lobby.
- **Attempts:**
  1. Traced host GP map selection through `LoadGpTrackList()`/`SaveGpTrackList()` and `StartGrandPrix()`. Confirmed the list is local until `GpStart`; no code changed yet.
  2. Traced `GpStartPayload` and `NetSession::BeginGp()`. Confirmed clients already receive the full sequence when a GP starts, but no lobby-time replication exists. No code changed yet.
  3. Added lobby GP map-list replication, a read-only client map list, and a lobby round-trip self-check. During review, corrected a double `r.u8()` read in the new field and bumped the protocol version to 36. **Result:** first implementation applied; build and round-trip verification pending.
  4. Ran [`build_check.bat`](build_check.bat). **Result:** failed because `kMaxGpTracks` is declared after `LobbyPayload`; the new array used it before declaration. Moved the constant before `LobbyPayload` and reran the build. **Result:** `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.
  5. Review found that `mGpTracks` was reused for both lobby display and the live GP sequence, so a lobby snapshot with zero lobby maps could clear the active GP list. Separate `mLobbyGpTracks` for display and keep `mGpTracks` exclusively for the active GP. **Result:** regression correction applied; rebuild pending.
  6. A subsequent read found that `HandleLobby()` still cleared `mGpTracks`, bypassing the new separation. Changed that remaining block to clear and fill `mLobbyGpTracks` instead. **Result:** loop-guard correction applied; final rebuild pending before further bugs.
- **Fix:** Host GP map list is replicated in lobby snapshots and shown read-only to clients without activating the GP. Lobby display state is separate from the active GP sequence.
- **Status:** fixed in code, build checked; runtime verification pending. Final [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

### 2. Client reconnect leniency and clear disconnect signal (build checked; visual verification pending)
- **Complaint (verbatim):**
  2. if a client has problems, he shouldn't immediately disconnect, there should be some leniency, automatic retrying from the client. give a clear signal if disconnect happened, as in leave the track. show multiplayer menu again, with clear message.
- **Expected:** clients get leniency and automatic retry behavior after connection problems; a real disconnect returns them from the track to the multiplayer menu with a clear message.
- **Actual:** clients may disconnect immediately and lack a clear recovery/disconnect message.
- **Cause:** `NetSession::HandleEvent()` immediately called `Leave()` on the first client `PeerDisconnected`, preventing any retry and skipping the final disconnect-menu path.
- **Attempts:**
  1. Traced transport disconnect events, `NetSession::HandleEvent()`, `Leave()`, and the existing disconnect notice/menu flow. Confirmed immediate leave is the cause.
  2. Added saved host endpoint and a 5-second reconnect window with 1-second retries. Successful reconnects send `Hello` again; exhausted retries use the existing disconnect notice and menu recovery. **Result:** first implementation applied; build and runtime verification pending.
  3. Review found that `TcpTransport::IoLoop()` leaves `mRunning` true after the client peer closes, so `ConnectTo()` rejects every retry. Close the stale transport in the first client disconnect before starting the retry window. **Result:** transport lifecycle correction applied; build pending.
- **Fix:** Bounded automatic reconnect with a clear final disconnect message and multiplayer-menu recovery.
- **Status:** fixed in code, build checked; runtime verification pending. [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED` after closing the stale transport before retrying.

### 3. Client and server versions in multiplayer menu (build checked; visual verification pending)
- **Complaint (verbatim):**
  3. show your client and server version of the game in the multiplayer menu, next version will be 1.0.2
- **Expected:** the multiplayer menu shows the local client version and the server version; the next release version is 1.0.2.
- **Actual:** version information is not shown as requested.
- **Cause:** the multiplayer menu does not display a version, and the handshake has no server-version field. The project already defines `SPAGHETTI_VERSION` from its CMake version.
- **Attempts:**
  1. Located the existing version macro in [`cmake/SetFlags.cmake`](cmake/SetFlags.cmake:127) and the handshake in [`NetProtocol.h`](src/engine/network/NetProtocol.h:458). No code changed yet.
  2. Added a fixed-size server version to `WelcomePayload`, populated it from `SPAGHETTI_VERSION`, displayed client/server versions in the multiplayer menu, added a wire round-trip check, and set the project version to 1.0.2. Protocol version increased to 37. **Result:** implementation applied; build pending.
  3. Review found that [`GetVersion.cmake`](cmake/GetVersion.cmake:1) could replace the declared project version with an older Git tag. Changed it to preserve `CMAKE_PROJECT_VERSION` for the displayed/handshake version. **Result:** version-source correction applied; rebuild pending.
  3. Started [`build_check.bat`](build_check.bat). **Result:** still running; the version change triggered a broad rebuild. Do not mark bug 3 as build-checked until the active process exits successfully or fails.
  4. Repeated bounded waits and process checks. The build remained active without a final result, so further retries would repeat the same approach. **Result:** loop guard triggered; implementation remains untested pending build completion.
- **Fix:** Reuse the project version macro, replicate the server version in the welcome handshake, and show both versions in the multiplayer menu.
- **Status:** fixed in code, build checked; visual verification pending. Final [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED` and printed `Spaghetti Kart version: 1.0.2 Bravo`.

### 4. Linux font rendering shows scattered brackets (build checked; Linux runtime verification pending)
- **Complaint (verbatim):**
  4. people running this on linux seem to be having problems with the font, and just have scattered brackets like this ||||||
- **Expected:** Linux renders the game font correctly without scattered bracket glyphs.
- **Actual:** Linux users report scattered bracket glyphs instead of correct font text.
- **Cause:** `GameEngine::CreateFontWithSize()` assumes the custom font resource loads and that `AddFontFromMemoryTTF()` returns a valid font. A failed font load can therefore produce invalid ImGui font state instead of a safe default. The requested font files are present in `assets/fonts`.
- **Attempts:**
  1. Checked font loading in [`GameEngine::CreateFontWithSize()`](src/port/Engine.cpp:600), the custom font resource factory, and available font assets. The assets exist; the loader lacks null/failure handling. No code changed yet.
  2. Added a null-resource fallback to `AddFontDefault()` and a null-return fallback for `AddFontFromMemoryTTF()`. **Result:** first fallback implementation applied; build and Linux runtime verification pending.
- **Fix:** Use ImGui’s default font when a custom font cannot be loaded or created, preventing broken glyph output on Linux.
- **Status:** fixed in code, build checked; Linux runtime verification pending. [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

### 5. Exact km/h speedometer not showing (build checked; visual verification pending)
- **Complaint (verbatim):**
  5. why won't the new speedometer in top middle that shows exact speed in km/h show?
- **Expected:** the top-middle speedometer displays exact speed in km/h.
- **Actual:** the new speedometer is not showing.
- **Cause:** `gEnableDigitalSpeedometer` defaulted to false. In single-player, `func_80058F78()` only drew it when `D_801657E6` was true, tying the digital readout to the analog HUD’s R-button state. In netplay it drew independently when enabled.
- **Attempts:**
  1. Traced `gEnableDigitalSpeedometer`, `func_80058F78()`, and `render_digital_speedometer()`. The top-center render function and netplay branch already exist; the option is disabled by default and the single-player draw path is HUD-state dependent.
  2. Changed the draw condition so `gEnableDigitalSpeedometer` controls the digital readout in both single-player and netplay, while the analog speedometer keeps its existing `D_801657E6` gate. **Result:** first implementation applied; build and visual verification pending.
  3. Enabled the option by default in [`PortMenu.cpp`](src/port/ui/PortMenu.cpp:357) and the CVar fallback so the new top-center readout is visible without requiring a settings change. **Result:** default-on correction applied; final rebuild pending.
- **Fix:** Draw the digital speedometer by default whenever enabled, independent of the analog HUD flag.
- **Status:** fixed in code, build checked; visual verification pending. Final [`build_check.bat`](build_check.bat) completed with `BUILD+SELFCHECK OK` and `ALL NET SELF-CHECKS PASSED`.

## Tasks
- [x] 1. Complete the remaining lobby/GP map-state regression correction, rebuild, and record the build result; runtime verification remains pending.
- [x] 2. Investigate and fix bug 2, run [`build_check.bat`](build_check.bat), and record the attempt; runtime verification remains pending.
- [x] 3. Investigate and fix bug 3, run [`build_check.bat`](build_check.bat), and record the attempt; visual verification remains pending.
- [x] 4. Investigate and fix bug 4, run [`build_check.bat`](build_check.bat), and record the attempt; Linux runtime verification remains pending.
- [x] 5. Investigate and fix bug 5, run [`build_check.bat`](build_check.bat), and record the attempt; visual verification remains pending.

## Next step
Verify the five follow-ups in-game, especially client map visibility, reconnect/disconnect recovery, version display, Linux font rendering, and the digital speedometer. Do not commit automatically.

## Changed files
- [`CMakeLists.txt`](CMakeLists.txt): project version 1.0.2.
- [`cmake/GetVersion.cmake`](cmake/GetVersion.cmake): preserve the declared project version.
- [`src/engine/network/NetProtocol.h`](src/engine/network/NetProtocol.h): lobby GP map list, server version handshake, protocol 37, reconnect-window helper.
- [`src/engine/network/NetSession.h`](src/engine/network/NetSession.h): lobby map state, server version, reconnect state.
- [`src/engine/network/NetSession.cpp`](src/engine/network/NetSession.cpp): lobby map replication, bounded reconnect, final disconnect notice.
- [`src/port/ui/MultiplayerWindow.cpp`](src/port/ui/MultiplayerWindow.cpp): client map list and client/server version display.
- [`src/port/Engine.cpp`](src/port/Engine.cpp): safe font-loading fallback.
- [`src/code_80057C60.c`](src/code_80057C60.c): digital speedometer draw condition and default-on fallback.
- [`src/port/ui/PortMenu.cpp`](src/port/ui/PortMenu.cpp): enable digital speedometer by default.
- [`tests/net_selfcheck.cpp`](tests/net_selfcheck.cpp): lobby map list, server version, and reconnect boundary checks.
- [`plans/bugfix-multiplayer-followups.md`](plans/bugfix-multiplayer-followups.md): canonical complaint list and verification status.

## Open questions / blockers
- None at intake.
