# Fork and release guide for SpaghettiKart 1.0.1

This guide is for publishing your reviewed local work to **your own GitHub fork**. It does not create a new feature branch and does not push to the upstream repository.

The commands below are manual instructions for you. They have not been run by the assistant. Run them from the repository root in **Command Prompt (cmd.exe)**.

Replace `YOUR_GITHUB_USERNAME` with your GitHub account name everywhere it appears.

## 1. Review the local change set first

Check what is changed and what is already committed:

```bat
git status --short
git diff --check
git log --oneline main..feature/multiplayer-netplay
build_check.bat
```

Expected build result:

```text
ALL NET SELF-CHECKS PASSED
BUILD+SELFCHECK OK
```

Important history check:

- `origin` currently points to `https://github.com/HarbourMasters/SpaghettiKart`.
- Local `main` is the upstream base.
- `feature/multiplayer-netplay` contains 17 existing commits beyond that base, plus the new cleanup commit you will create after reviewing the changes.
- Fast-forwarding `main` therefore publishes that existing netplay history as well as the cleanup. Review the `git log` output before continuing.

Do not stage or publish the pre-existing `libultraship` submodule modification unless you explicitly reviewed and want it included.

## 2. Create your GitHub fork

1. Open `https://github.com/HarbourMasters/SpaghettiKart` while signed in to GitHub.
2. Click **Fork** in the upper-right corner.
3. Choose your GitHub account.
4. Keep the repository name `SpaghettiKart` unless you have a reason to change it.
5. Click **Create fork**.

If you already have a fork, use that repository instead of creating another one.

## 3. Add your fork as a separate remote

Check the current remotes:

```bat
git remote -v
```

If a remote named `fork` does not exist, add it:

```bat
git remote add fork https://github.com/YOUR_GITHUB_USERNAME/SpaghettiKart.git
git fetch fork
git remote -v
```

If `fork` already exists and points to your fork, skip the `git remote add` command and run `git fetch fork`.

The important safety rule is:

- `origin` remains the upstream repository.
- `fork` is your personal repository.
- Never run `git push origin main` for this release.
- Do not use `git push --force` or overwrite an existing branch or tag.

## 4. Commit only the reviewed cleanup changes

After reviewing the diff and the build result, stage the intended paths. In this workspace, the intended paths are:

```bat
git add CMakeLists.txt docs/GITHUB_FORK_RELEASE.md netplay/README.txt netplay/client.bat netplay/host.bat netplay/pair.bat plans src/port/Game.cpp src/port/ui/MultiplayerWindow.cpp
git diff --cached --name-only
```

Review the output of `git diff --cached --name-only`. It must not contain `libultraship`, a ROM, a generated asset archive, an executable, a log, a local configuration file, or a test instance.

If the list is correct, create the commit:

```bat
git commit -m "Clean up netplay and prepare 1.0.1"
```

If the list contains anything unexpected, unstage it with `git restore --staged <path>` and investigate before committing.

## 5. Move the reviewed history into local `main`

The current branch is `feature/multiplayer-netplay`. To publish through the fork's `main` branch without creating another feature branch, fast-forward local `main` to the reviewed branch:

```bat
git checkout main
git merge --ff-only feature/multiplayer-netplay
git status --short
```

`--ff-only` stops instead of creating a merge commit if the branches cannot be fast-forwarded. If it stops, do not force the operation; review the branch history first.

## 6. Push `main` to your fork only

```bat
git push fork main
```

Confirm the output names your fork remote, not `origin`.

## 7. Create and push the `1.0.1` tag

Check that the tag does not already exist locally or on your fork:

```bat
git tag --list 1.0.1
git ls-remote --tags fork refs/tags/1.0.1
```

If either command returns a tag, stop and investigate. Do not replace it.

Create an annotated tag at the reviewed `main` commit and push it to your fork:

```bat
git tag -a 1.0.1 -m "SpaghettiKart 1.0.1"
git push fork 1.0.1
```

Verify the tag:

```bat
git tag --points-at HEAD
git ls-remote --tags fork refs/tags/1.0.1
```

## 8. Let the existing CI workflow build the release

The current [`.github/workflows/main.yml`](../.github/workflows/main.yml:3) triggers on **branch pushes**, not on tag pushes alone.

1. Open `https://github.com/YOUR_GITHUB_USERNAME/SpaghettiKart/actions`.
2. Find the successful **GenerateBuilds** run for `main`.
3. Wait for all required jobs to finish successfully.
4. Because the build reads the tag while checking out the repository, re-run that `main` workflow after pushing `1.0.1` if you need artifacts whose embedded version is exactly `1.0.1`.

The workflow uploads CI artifacts; it does not automatically create a GitHub release.

## 9. Download and attach release artifacts

In the successful **GenerateBuilds** run:

1. Open **Artifacts** at the bottom of the run.
2. Download the package you want to publish, for example `spaghetti-windows-x64` for the first Windows release.
3. Inspect the downloaded ZIP before uploading it.
4. Attach the ZIP to the GitHub release, or extract it and attach the package contents.

A Windows package should contain `Spaghettify.exe`, `spaghetti.o2r`, and its supporting configuration/assets. Do not attach:

- `baserom.us.z64` or any ROM.
- A generated `mk64.o2r` containing copyrighted game assets.
- Local `config.yml`, logs, saved settings, build folders, or test instances.

The project requires users to provide their own supported US ROM; see [`README.md`](../README.md:12).

If CI does not produce the artifact you need, use the manual packaging instructions in [`docs/BUILDING.md`](BUILDING.md:67) instead of inventing a new release pipeline.

## 10. Publish the GitHub release

1. Open `https://github.com/YOUR_GITHUB_USERNAME/SpaghettiKart/releases/new`.
2. Choose tag `1.0.1` and target `main`.
3. Use the title `SpaghettiKart 1.0.1`.
4. Add release notes, for example:

```text
## 1.0.1

- LAN multiplayer cleanup and client default updates.
- Compacted development plans and removed obsolete compatibility code.
- Requires a supported US Mario Kart 64 ROM; no ROM is included.
- Manual same-PC, two-machine, and visual verification is still recommended.
```

5. Attach the reviewed artifact ZIP or package contents.
6. Click **Publish release**.

Finally, open the release page and confirm that the tag, notes, and downloadable artifact are visible.

## Current project-specific notes

- The general client default is `192.168.1.1`; if that is your router address, pass the host PC's actual LAN IP with `client.bat <host-IP>`.
- Same-PC pairing explicitly uses `127.0.0.1` through [`netplay/pair.bat`](../netplay/pair.bat:10).
- [`netplay/common.bat`](../netplay/common.bat:19) still contains the existing machine-specific `SK_ROOT=c:\AI\Games\SpaghettiKart` test-harness setting. Review whether to publish that test tooling before including the whole `netplay` folder in the fork.
- Manual same-PC, two-machine, and visual verification remains pending; a green build and self-checks do not prove every multiplayer behavior.
