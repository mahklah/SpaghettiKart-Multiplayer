# Bugfix and release task: Windows-only CI and release publication

## Complaints (verbatim, owner order 2026-12-23)

1. "so the build of the windows releases was successful, but why arent they visible in the relases? what else do i have to do? how can i release this?"
2. "secondly: all other non windows builds failed, how can i prevent them from ever building? this project is windows only for now"

## Expected

1. The successful Windows Release x64 artifact is downloadable from a GitHub release named for version `1.0.1`, with no ROM included.
2. CI builds only Windows and does not attempt Linux, macOS, or Switch jobs.

## Actual

- The user reports a successful Windows release build at run `51206071365`, but the artifact is not visible in GitHub Releases.
- The same workflow also attempts non-Windows builds that fail.
- GitHub Releases and workflow artifacts are different things: a workflow artifact is uploaded to the run, while a GitHub release must be created separately or by a release workflow.

## Cause

- A workflow artifact is attached to an Actions run; it is not automatically attached to a GitHub release. The run already has `spaghetti-windows-x64`, so the missing release is a publication step, not a missing Windows build.
- [`.github/workflows/main.yml`](.github/workflows/main.yml:12) also defines `generate-port-o2r`, macOS, Linux, Docker, and Switch jobs. Other workflow files also build Linux/macOS, and the Doxygen workflow attempts a GitHub Pages deployment.

## Attempts

1. Recorded both complaints before code search, file reading, or builds.
2. Verified run `51206071365`: `build-windows (Release, x64)` completed successfully and artifact `spaghetti-windows-x64` exists (7,957,761 bytes). The release API currently returns an empty release list.

## Fix

- Owner explicitly requested “commit and push”. Committed only the four intended workflow files as `e761217be` (`Build and release Windows only`) and pushed `main` to `fork`; `origin` was not pushed.
- New run `51266025543` (`Generate Windows Build`) was queued with only `build-windows` in progress and no artifacts yet when checked. Local `libultraship` edit and three untracked plan notes remain uncommitted.

- Replaced [`.github/workflows/main.yml`](.github/workflows/main.yml:1) with a Windows-only workflow: configure/generate assets on `windows-2022`, build Release x64, zip the package, upload `spaghetti-windows-x64`, and publish to an existing tag’s GitHub release when `github.ref` is a tag.
- The workflow has `contents: write` and uses `gh release` with `github.token`; the release step is skipped for ordinary branch pushes.
- The existing `1.0.1` tag still points to `33eb221c3`; it was not moved. Publishing the successful existing artifact does not require changing that tag, but the new workflow will produce release packages from later commits.
- The workflow YAML parses with one job, `runs-on: windows-2022`, and the release step is conditional on a tag ref.
- The existing x64 artifact metadata is present in run `51206071365`, but downloading it through the unauthenticated API returned `401 Requires authentication`; its contents have not been locally inspected.
- Deleted the Linux, macOS, and Linux-based Doxygen deployment workflows so they cannot attempt those builds/deployments again. The Windows validation workflow and three disabled clang-format workflows remain.
- Do not commit or push until the owner explicitly requests it. Do not move the existing `1.0.1` tag without approval.

## Bugs

### Artifact visibility and manual re-upload concern (2026-12-23): open
- **Complaint (verbatim):** "i cannot see any artifact for download, at least not from the last run, the current one is still running. also downloading a zip and then uploading doesnt make sense, where is the security in that?"
- **Expected:** The owner can obtain the Windows package from a successful run or directly from a GitHub release without downloading and re-uploading it, and understands the security and integrity checks.
- **Actual:** The owner cannot see an artifact in the old run; the new run is still running. The owner objects to the manual download/re-upload workaround and questions its security.
- **Cause:** The old workflow run `51206071365` completed with overall `failure` because non-Windows jobs failed. Its API and public run page do list three artifacts (`spaghetti-windows-x64`, `spaghetti-windows-Win32`, and `spaghetti.o2r`), so the artifacts exist but are attached to a failed mixed-platform run. The new run is Windows-only and still in progress at `Configure and generate assets` when checked; it has no artifact yet.
- **Attempts:**
  1. Recorded the owner's feedback before further inspection.
- **Fix:** The new tag-driven workflow in [`.github/workflows/main.yml`](.github/workflows/main.yml:52) builds and packages in CI, uploads an Actions artifact, and uses `gh release` directly with the generated ZIP; no owner download/re-upload is required. The release step remains conditional on a tag and has not yet been exercised.

## Next step

Verify why the old artifact is not visible and confirm that the new tag workflow publishes directly from CI; do not recommend manual download/re-upload.

## Open questions / blockers

- The existing tag `1.0.1` points at `33eb221c3`, before the latest submodule correction and any Windows-only workflow change. Reusing it would make its release notes/source inconsistent unless the tag is deliberately moved; do not force-move it without owner approval.
- Publish the existing successful artifact for owner review, or rerun CI after the workflow change to produce a release artifact matching the final source.
- GitHub authentication is required to create a release or move a tag through the API. GitHub CLI is not installed in this workspace.
- The new workflow’s clean Windows CI run, asset generation, ZIP packaging, and tag-triggered release publication remain unverified; a branch push only builds/uploads, and a new tag is needed to exercise the release step.
