---
name: lightapm-release
description: 'Prepare and publish a LightAPM release - bump version, build, test, package, update backup, tag, push and publish the GitHub release. Use when the user asks to release, tag or publish LightAPM.'
---

# LightAPM Release

Run only on an explicit release request. Never soften a step below.

## Checklist

1. **Bump version** — `src\app_version.h` only (`LIGHTAPM_VERSION_MAJOR/MINOR/PATCH`, `LIGHTAPM_VERSION_ANSI`, `LIGHTAPM_VERSION_WIDE`); also `src\setup\setup.manifest` → `<version>.0`. Title, both `.rc` VERSIONINFO files consume the header.
2. **Build, test, package locally**:
   ```powershell
   .\scripts\build.bat
   .\scripts\test_installer.ps1
   .\scripts\release-local.ps1   # -BackupDir <dir> only to also sync a backup copy
   ```
   - `build.bat` (no `skip-tests`) must end `TEST_OK` + `BUILD_OK`; it builds `LightAPM.exe`, `LightAPM-tests.exe`, `LightAPM-Setup.exe`.
   - `test_installer.ps1` must end `TEST_INSTALLER_OK` (sandboxed `--no-system`, no UAC/system registration).
   - `release-local.ps1` rebuilds/tests and writes `dist\LightAPM-v<version>-win64.zip`, `dist\LightAPM-v<version>-Setup-win64.exe` and both `.sha256`. Zip = `LightAPM.exe`, `README.md`, `LICENSE`, `scripts\`, `resources\`, `docs\screenshots\`, `src\`.
3. **Verify**: both `.sha256` match (`Get-FileHash`); zip+setup+hashes exist; `git status` lists only intended release changes (no build artifacts, personal paths, test data).
4. **Commit, tag, publish** (only when explicitly requested):
   ```powershell
   git status --porcelain   # ONLY intended release paths; stop and sort anything else first
   git add src\app_version.h src\setup\setup.manifest   # + other intended files, listed explicitly — never git add -A
   git commit -m "chore(release): v<version>"   # Conventional, English, imperative, lowercase
   git tag v<version>
   git push origin main        # explicit release request authorizes direct-to-main (sole exception to branch-first)
   git push origin v<version>  # triggers .github\workflows\release.yml
   ```
   Workflow rebuilds (MSYS2 UCRT64), tests, checks tag == `src\app_version.h`, packages zip+`.sha256`, attests provenance, creates the GitHub release. Confirm:
   ```powershell
   gh run list --workflow Release --limit 3
   gh release view v<version> --json name,assets,url   # 4 assets: zip, setup exe, both .sha256
   ```
   Manual fallback only if the workflow is unavailable:
   ```powershell
   gh release create v<version> "<out>\LightAPM-v<version>-win64.zip" "<out>\LightAPM-v<version>-win64.zip.sha256" --title "LightAPM v<version>" --generate-notes
   ```
5. Confirm `git status` clean and all release assets exist.

## Pitfalls (do not weaken)

- Tag must be exactly `v<version>` matching `LIGHTAPM_VERSION_ANSI`; the workflow aborts on mismatch.
- `release-local.ps1` force-stops any running `LightAPM.exe` before rebuilding (verified in script) — run release automation only when authorized, from the elevated QA shell so UAC never prompts mid-run from medium integrity; never touch Desktop backup folders during automation.
- Setup is all-users (`%ProgramFiles%\LightAPM`, UAC auto-continue, unelevated launch from `Finish`); `test_installer.ps1` is the only local installer test and does not touch the system.
- Never commit `build/`, `dist/`, `*.exe`, `*.res` or backups (see `.gitignore`).
- Release notes/assets/docs in English only; never expose local user paths or machine-specific config. Update README screenshots/GIF only with clean captures (no desktop/user data in frame).
