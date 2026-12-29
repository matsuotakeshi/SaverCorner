# SignPath Foundation application readiness

This is a preparation checklist, not a submitted or accepted application.
The official terms and any onboarding instructions take precedence.

## Project information for the application

- Project: SaverCorner (Windows 11 x64).
- Repository: https://github.com/matsuotakeshi/SaverCorner
- Downloads: https://github.com/matsuotakeshi/SaverCorner/releases
- Maintainer: GitHub account `matsuotakeshi`.
- License: BSD-2-Clause; see LICENSE.
- Programming language: C11 with Win32 APIs.
- Build: GitHub Actions, Windows runners, MSYS2 UCRT64 GCC/binutils,
  generated original application icons, self-tests and format checks.
- Artifact: `SaverCorner.exe` packaged with documentation and LICENSE in a ZIP.
- Purpose: a user-controlled hot-corner and hotkey controller for non-secure
  screen savers, with temporary inhibition of automatic activation and
  duplicate-start prevention. Password-protected or policy-managed screen
  savers remain under Windows control. Starting with v0.1.5, SaverCorner refuses suppression when protection cannot be verified or is enabled,
  rechecks active suppression, and explains temporary system-setting changes in
  the download-page README, manual and user-opened About dialog. There is no
  first-run confirmation; suppression status is shown by the tray icon.
- Privacy: local settings and optional local diagnostics only. No telemetry
  or network transfers by SaverCorner.

## Before submission

- [x] Public source repository, README, build instructions and release history.
- [x] BSD 2-Clause license and license included in future binary packages.
- [x] Documented code signing roles, privacy and uninstall procedure.
- [x] Application product name and version metadata present.
- [x] Maintainer review and merge of the preparation changes (PR #2).
- [x] User confirmed normal operation of the main-branch test build before v0.1.5.
- [ ] Verify the v0.1.5 release and record the individual manual protection checks:
  non-secure suppression, password-protected refusal, policy refusal, secure
  state changes during suppression, normal restoration and recovery watchdog.
- [ ] Confirm multi-factor authentication on GitHub and, when created, SignPath.
- [ ] Supply truthful evidence of project reputation and real-world usage.
  No minimum is asserted; the Foundation decides eligibility.
- [ ] Confirm with the Foundation that the ordinary non-secure screen saver
  inhibition behavior and the documented, non-blocking warning approach are
  acceptable under its security policy.
- [ ] Submit the official application: https://signpath.org/apply.html

## If accepted

- [ ] Set up the SignPath project, trusted GitHub build system, repository and
  allowed main branch, signing roles and manual approval policy.
- [ ] Restrict the artifact definition to SaverCorner.exe and enforce product
  name/version metadata. Do not sign externally supplied screen savers.
- [ ] Integrate the official signing action and protected credentials with
  release CI: upload the verified-source unsigned artifact, submit a signing
  request, wait for maintainer approval and retrieve the signed executable.
- [ ] Verify the signed executable and timestamp before creating the release ZIP.
  Fail the signed release if signing or verification fails.
- [ ] Update CODE_SIGNING.md, README/download pages and release notes with the
  required SignPath attribution only after authorization.
- [ ] Verify the complete signed-release workflow using a test run.

References:

- https://signpath.org/terms
- https://docs.signpath.io/trusted-build-systems/github
- https://docs.signpath.io/origin-verification/
