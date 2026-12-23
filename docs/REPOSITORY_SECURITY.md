# Repository security setup

## Local baseline
- Git initialized on main; Git LFS filters and local hooks installed.
- Generated Unreal and private local files ignored.
- Git LFS configured for Unreal packages and selected large binary formats.
- Dependabot configured for GitHub Actions. Add supported dependency ecosystems only as actual manifests are introduced.
- Secret scanning workflow configured with immutable action commit references and read-only repository permissions. It does not fetch LFS binaries.
- Gitleaks Action is intended for a personal-account repository; organization repositories require its license secret. Do not place a license or token in source.
- Local Gitleaks CLI is optional and not yet installed; the CI workflow runs after a GitHub push or pull request, not before local commits.

## Remote checklist (verify after creating the repository)
- [ ] Repository is public, owned by the intended account, with no secrets or unlicensed assets in Git history.
- [ ] Enable dependency graph, Dependabot alerts and security updates where available.
- [ ] Verify the secret-scanning workflow succeeds after pushing.
- [ ] Verify native secret scanning and enable repository push protection and private vulnerability reporting where available; do not purchase add-ons without approval.
- [ ] Protect main (if supported): require pull requests, block force pushes and deletion, require conversation resolution and the verified Secret scan check.
- [ ] For solo development, use zero required external approvals initially; increase when collaborators join.
- [ ] Set default GitHub Actions workflow permissions to read-only and disable Actions-created pull requests.
- [ ] Enable two-factor authentication at the account level; confirm recovery methods.
- [ ] Confirm GitHub usage and LFS storage/bandwidth limits before uploading large assets.

Do not enable mandatory checks until the relevant workflow has completed successfully. Do not commit material that must remain private: on a public repository, repository contents and commit history are visible to anyone.

## Later
Add Unreal C++ compile and automation checks when the engine/project version is selected and an appropriate build runner is available. Consider signed commits and code scanning with suitable build configuration. No paid security products, deploy credentials, or external integrations are necessary for Phase 0.
