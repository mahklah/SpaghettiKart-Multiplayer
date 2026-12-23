# Bugfix: CI cannot fetch libultraship submodule commit

## Bugs

### CI submodule fetch fails for c5fd8b2 (2026-12-23): fixed and uploaded, Windows artifact pending
- **Complaint (verbatim, key error):** "Error: fatal: remote error: upload-pack: not our ref c5fd8b28f9082328168382ed3ce9d08c87dcbd6b"
- **Expected:** The fork's CI should be able to fetch every submodule commit referenced by the uploaded branch and build the Windows artifact.
- **Actual:** The CI checkout reaches `libultraship`, then fails with `not our ref c5fd8b28f9082328168382ed3ce9d08c87dcbd6b`; the Windows build cannot start.
- **Cause:** The uploaded `readme changes` commit changed the `libultraship` gitlink back to local-only `c5fd8b28f9082328168382ed3ce9d08c87dcbd6b`, after the earlier upstream-pointer correction. CI therefore requests a commit that is not published in the upstream submodule repository.
- **Attempts:**
  1. Recorded the CI failure before further investigation. The next step is to inspect `HEAD`, `origin/main`, `fork/main`, and the `libultraship` gitlink without changing local edits.
  2. Verified `c17ca4311` contains gitlink `c5fd8b2`; the earlier correction `33eb221c3` contained upstream gitlink `60c9bb7`. The later README commit reintroduced the bad pointer.
- **Fix:** Restored the `libultraship` gitlink to upstream commit `60c9bb713ed0850da66559fc17c556d03da649cd` in commit `da3d879fd` and pushed it to `mahklah/SpaghettiKart-Multiplayer`. The commit includes no local `Fast3dGui.cpp` edit and no plan note.

## Next step
Open run `51206071365` at https://github.com/mahklah/SpaghettiKart-Multiplayer/actions/runs/51206071365 and wait for `build-windows (Release, x64)` plus the `spaghetti-windows-x64` artifact. The submodule checkout succeeded; GitHub API rate limiting prevented further status polling.

## Open questions / blockers
- The uploaded branch may contain an older submodule pointer despite the later pointer-correction commit; verify the exact refs before changing anything.
