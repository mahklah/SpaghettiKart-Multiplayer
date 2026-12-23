# Bugfix: deploy step fails with Git exit code 128

## Bugs

### Deploy step fails with Git exit code 128 (2026-12-23): GitHub Pages configuration required
- **Complaint (verbatim):** "there is still the error: The deploy step encountered an error: The process '/usr/bin/git' failed with exit code 128 ❌"
- **Expected:** The deploy step should complete without a Git exit code 128 error and produce the requested Windows build/release artifact.
- **Actual:** The deploy step fails with `/usr/bin/git` exit code 128. The exact failed run, workflow, step, and Git ref are not yet established.
- **Cause:** The failing workflow is `Doxygen GitHub Pages Deploy Action`, run `51206071458`, job `deploy`. Its `Deploy to GitHub Pages` step fails after documentation generation. The fork’s public Pages API returns `Not Found`, and the workflow deploys to `gh-pages`; the exact log is not publicly downloadable without repository admin access.
- **Attempts:**
  1. Recorded the complaint before code search, file reading, or builds. Next inspect the failed workflow run and its deploy-step log.
  2. Identified run `51206071458`, job `158160730924`, and the failing `Deploy to GitHub Pages` step. The public log endpoint requires repository admin access; Pages configuration was not found.
- **Fix:** pending

## Next step
In the fork’s repository Settings, open **Pages** and choose a valid Pages source. The current workflow deploys to `gh-pages`, but the public Pages API returned `Not Found`. Alternatively, disable only the Doxygen deploy workflow if Pages is not wanted; this is independent of the Windows `GenerateBuilds` artifact.

## Open questions / blockers
- Is this the Doxygen Pages deploy workflow or the GenerateBuilds workflow?
- Which ref or submodule command produced exit code 128?
