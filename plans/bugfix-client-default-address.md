# Bugfix: client default address remains loopback in test instance

## Bugs

### Saved client address remains 127.0.0.1 (2026-12-22): fixed in saved config, runtime launch pending
- **Complaint (verbatim):** "it is still 127.0.0.1 like here C:\AI\Games\SpaghettiKart\netplay\client"
- **Expected:** The general client default should be 192.168.1.1. Same-PC pairing may explicitly use 127.0.0.1.
- **Actual:** [`netplay/client/spaghettify.cfg.json`](netplay/client/spaghettify.cfg.json:479) contains saved `HostIp: 127.0.0.1`. The current [`client.bat`](netplay/client.bat:7) default is 192.168.1.1, while [`pair.bat`](netplay/pair.bat:10) explicitly passes 127.0.0.1 for same-PC pairing. The instance executable timestamp is 18:03, older than the 23:49 build executable despite equal sizes. The latest instance log starts `Spaghetti Kart 1.0.0-60-gce0f9358f`, confirming that this log was produced by an older binary.
- **Cause:** unknown; preserved saved setting, explicit loopback pairing, and a stale instance executable are separate possible contributors.
- **Attempts:**
  1. Inspected the saved client configuration, launcher defaults/arguments, executable/config timestamps, and latest startup log without changing user settings. Found the saved loopback value and evidence of an older instance binary; no source edit or build performed.
  2. Confirmed no `Spaghettify.exe` process was running, then ran the existing [`common.bat`](netplay/common.bat:1) sync for `netplay/client`. The instance executable timestamp changed from 18:03 to 23:49, matching the build; the saved configuration timestamp/content was not changed. The old log also showed a connection failure.
- **Fix:** Changed only the saved `HostIp` in [`netplay/client/spaghettify.cfg.json`](netplay/client/spaghettify.cfg.json:479) from 127.0.0.1 to 192.168.1.1 after owner approval. The file is nested under `CVars.gMultiplayer`; JSON validation confirmed `192.168.1.1`, preserved the other settings, and the existing save path writes later address changes back to this file.

## Next step
Runtime-verify the next launch through [`client.bat`](netplay/client.bat:1), confirm the new binary reports its build, and verify that editing/joining with another address saves that address back into the same JSON configuration.

## Open questions / blockers
- Which file contains the reported 127.0.0.1 value, and was the game launched through `client.bat`, `pair.bat`, or directly?
- Is a game window still open, preventing [`common.bat`](netplay/common.bat:38) from replacing the instance executable?
