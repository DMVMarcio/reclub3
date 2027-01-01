# Release & Deploy Workflow

Canonical end-to-end procedure for accumulating release notes, cutting a new version, packaging, and publishing **ReClub 3** to GitHub Releases.

---

## 1. Continuous Release Notes (Every Task, Every Chat/Agent)

[`docs/RELEASE_NOTES.md`](../../docs/RELEASE_NOTES.md) is the **single living source of truth** for the next release across sessions and AI agents.

1. Whenever a task delivers a **player-facing** change (`feat`, `fix`, meaningful `perf` or behavior `change`), update `## [Unreleased]` in `docs/RELEASE_NOTES.md` **before committing the task** (or in the same task commit).
2. Place each bullet under the matching subsection:
   - `### Added` — new features or capabilities
   - `### Changed` — changes to existing behavior, defaults, or protocols
   - `### Fixed` — bug and crash fixes
   - `### Notes` — breaking protocol compatibility, upgrade caveats, or known issues
3. Keep wording **concise and player-facing** in English: the launcher auto-updater (`src/launcher/updater.cpp`) renders up to ~750 characters of the GitHub Release body inside its update modal.
4. Keep `## [Unreleased]` cumulative until the version is actually released — never erase entries written by previous chats/agents.
5. Check `git log <last-tag>..HEAD --oneline` when preparing a release to ensure nothing user-visible was missed.

---

## 2. Version Bump Locations

The release version string lives in exactly **two** source files (both must match the Git tag `vX.Y.Z` without the `v` prefix inside C++):

1. [`src/launcher/updater.h`](../../src/launcher/updater.h):
   ```cpp
   inline constexpr const char* kCurrentVersion = "X.Y.Z";
   ```
2. [`release.bat`](../../release.bat):
   ```bat
   set "RELEASE_NAME=ReClub3-vX.Y.Z-Windows-x64"
   ```

> **Auto-updater & RecompLauncher contracts (`src/launcher/updater.cpp`, `recomplauncher.json`):**
> - Updater queries `https://api.github.com/repos/DMVMarcio/reclub3/releases/latest`.
> - Git tag must be strict semver: `vX.Y.Z` (e.g. `v1.0.2`).
> - Asset filename must contain `Windows` and `x64` and end with `.zip` (e.g. `ReClub3-v1.0.2-Windows-x64.zip`).
> - The Linux asset must be `ReClub3-vX.Y.Z-Linux-x64.tar.gz`: the Linux updater takes a `.tar.gz` with "linux" in its name, and the Windows one of 1.0.3 takes **any** `.zip` with "reclub3", so never attach a second `.zip`.
> - Updater preserves player data (`assets`, `hdd`, `save_packs`, `addons`, `mods`, `textures`, `logs`, `CrashDumps`, `settings.toml`) and skips itself when `RECOMPLAUNCHER=1`.

---

## 3. Pre-Release Validation & Build

1. Ensure the working tree is clean (`git status --short`) and all changes are reviewed and committed.
2. Confirm `git log <last-tag>..HEAD --oneline` matches `docs/RELEASE_NOTES.md` under `## [Unreleased]`.
3. Format any touched `src/` files with `clang-format`.
4. Build the release executable through `./dev.ps1`:
   ```powershell
   ./dev.ps1 -Target ReClub3
   ```
5. Run the relevant validation from the impact matrix in `.claude/rules/agent-persistence.md` (and note clearly in the release notes / `docs/STATUS.md` anything that still requires live user testing, e.g. cross-PC VPN multiplayer or physical input).
6. Write the compiled shaders of our own passes for the package, about seven minutes; needed again whenever a shader or the compiler changed, and harmless when old (they are found by their source):
   ```powershell
   ./tools/shader_pack.ps1
   ```
7. For breaking multiplayer protocol changes, note in `### Notes` that host and guests must run the same version.

---

## 4. Packaging (`release.bat`)

Run from the repository root (requires `7z`, Windows SDK `d3dcompiler_47.dll`, and Visual C++ runtime via `vswhere`):

```powershell
.\release.bat
```

Or pass an explicit archive name:

```powershell
.\release.bat ReClub3-vX.Y.Z-Windows-x64
```

This creates `ReClub3-vX.Y.Z-Windows-x64.zip` in the repository root.

### Mandatory Zip Safety Audit (Before Publishing!)

Verify the archive contents contain **no game data or local files**:
```powershell
7z l ReClub3-vX.Y.Z-Windows-x64.zip
```
Must **include**: `ReClub3.exe`, empty `assets/` folder, `compiler/` (without `work/`), `dxcompiler.dll`, `dxil.dll`, `d3dcompiler_47.dll`, VC++ runtime DLLs, `recomplauncher.json`, `README.md`, `THIRD_PARTY.md`, `OFL-Barlow.txt`, SDK `THIRD_PARTY.txt`, and optional `amd_fidelityfx_dx12.dll` and `shaders.bin` (only our own passes, never shaders made of the game's programs).
Must **never include**: `default.xbe`, `.iso`, extracted game files, `generated/`, `ReClub3.dll`, `nvngx_dlss.dll`, `nvngx_dlssg.dll`, `sl.*.dll`, `hdd/`, `settings.toml`, `logs/`, `CrashDumps/`, or `compiler/work/`.

> Note: `*.zip` is `.gitignore`d and must never be committed to Git.

### The Linux Package

With `shaders.bin` already made (Section 3), in the WSL distribution described in [linux-port.md](linux-port.md):
```powershell
wsl -d reclub3 -- bash tools/linux/build.sh ReClub3 ReClub3_code
wsl -d reclub3 -- bash /root/reclub3/tools/linux/package.sh X.Y.Z /opt/llvm-player $(wsl wslpath -a .)
```
`package.sh` refuses game content and programs that need more than the C library. `/opt/llvm-player` holds the small compiler of `tools/linux/toolchain.sh`
(twenty minutes, once per LLVM version). Attach the `.tar.gz` to the same release.

---

## 5. Roll Release Notes, Commit, and Tag

1. In [`docs/RELEASE_NOTES.md`](../../docs/RELEASE_NOTES.md):
   - Rename `## [Unreleased]` to `## vX.Y.Z — YYYY-MM-DD`.
   - Drop empty subsections (`_(none yet)_`).
   - Add a fresh empty `## [Unreleased]` section at the top for the next cycle.
2. Check staged diff and scan secrets:
   ```powershell
   git add src/launcher/updater.h release.bat docs/RELEASE_NOTES.md
   git diff --cached --check
   gitleaks git . --pre-commit --staged --redact=100 --no-banner
   ```
3. Commit and tag (never overwrite/move an already-published tag unless explicitly instructed by the user):
   ```powershell
   git commit -m "release(vX.Y.Z): <short summary>"
   git tag -a vX.Y.Z -m "ReClub 3 vX.Y.Z"
   ```

---

## 6. Publish to GitHub Releases

**Never push or publish without explicit user authorization.**

Once authorized:
1. Push branch and tag:
   ```powershell
   git push origin main
   git push origin vX.Y.Z
   ```
2. Create the GitHub Release for tag `vX.Y.Z` on `https://github.com/DMVMarcio/reclub3/releases/new` (or via `gh release create vX.Y.Z ReClub3-vX.Y.Z-Windows-x64.zip --title "ReClub 3 vX.Y.Z" --notes-file <notes>` if `gh` is installed):
   - **Tag**: `vX.Y.Z`
   - **Title**: `ReClub 3 vX.Y.Z`
   - **Asset**: upload `ReClub3-vX.Y.Z-Windows-x64.zip`
   - **Body**: paste the `## vX.Y.Z` section from `docs/RELEASE_NOTES.md` (translate or add a short PT-BR summary if desired, keeping the key highlights near the top for the 750-char launcher popup).
   - Mark as **Latest release** (required so `releases/latest` delivers it to the launcher auto-updater).
3. Remember: after publishing, do **not** forget to leave `docs/RELEASE_NOTES.md` with a clean empty `## [Unreleased]` section ready for the next task.

---

## 7. Quick Checklist

- [ ] `docs/RELEASE_NOTES.md` `## [Unreleased]` reviewed against `git log <last-tag>..HEAD --oneline`
- [ ] `src/launcher/updater.h` (`kCurrentVersion`) bumped to `X.Y.Z`
- [ ] `release.bat` (`RELEASE_NAME`) bumped to `ReClub3-vX.Y.Z-Windows-x64`
- [ ] Build (`./dev.ps1 -Target ReClub3`) and relevant checks passed
- [ ] `.\release.bat` built `ReClub3-vX.Y.Z-Windows-x64.zip`
- [ ] `7z l` confirmed zero game files / `ReClub3.dll` / `nvngx_dlss*.dll` / `sl.*.dll` / `compiler/work`
- [ ] `docs/RELEASE_NOTES.md` rolled (`## vX.Y.Z — YYYY-MM-DD` + fresh `## [Unreleased]`)
- [ ] `git diff --cached --check` and `gitleaks` clean
- [ ] Release commit & annotated tag `vX.Y.Z` created
- [ ] (With user authorization) `git push origin main` + `git push origin vX.Y.Z`
- [ ] GitHub Release published with `.zip` asset, concise notes, and marked as Latest
