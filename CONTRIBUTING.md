# Development workflow

## Branches
- `main` is the stable integration branch.
- Create a short-lived branch such as `feat/player-interaction`, `fix/inventory`, or `docs/design`.
- Open a pull request into `main`; describe the change, test it, and review the diff before merging.
- Do not force-push or delete `main`. Prefer small commits with explanatory messages.
- Don't make author approval mandatory for a solo project; use another reviewer when available.

## Unreal and assets
Commit the source, project configuration, and required game assets. Don't commit generated build outputs, machine-specific settings, saves, or the installed engine.
Binary Unreal packages and selected source-art extensions use Git LFS. Confirm with `git lfs ls-files` before pushing. Review the tracked list and storage usage regularly. Never copy commercial or third-party assets into the repository unless their license permits it.

## Testing
Each milestone needs reproducible acceptance criteria. Run the editor and applicable build/automation tests before integrating gameplay changes. The initial security workflow is not an Unreal build test.

## AI-assisted work
Explain architectural choices and meaningful C++ code. Keep scope incremental; don't introduce dependencies, secrets, new online services, or monetization without owner review. Do not treat provisional design decisions as final.
