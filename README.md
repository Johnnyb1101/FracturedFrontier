# Fractured Frontier

Working title for an original dark-fantasy, open-world survival RPG developed in Unreal Engine 5 with C++ and Blueprints.

## Status

Phase 0: development environment, design, and repository setup. The Unreal Engine 5.9.0 C++ Third Person template builds and runs on Windows; original gameplay development has not begun.

- [Living design](docs/GAME_DESIGN.md)
- [Development workflow](CONTRIBUTING.md)
- [Security policy](SECURITY.md)
- [Repository security checklist](docs/REPOSITORY_SECURITY.md)

## Getting started

1. Install Git, Git LFS, Unreal Engine 5.9.0, and VS Code with the Microsoft C/C++ and C# extensions.
2. Install Visual Studio Build Tools 2022 with compatible MSVC v143 x64/x86 C++ build tools, Windows 11 SDK, .NET Framework 4.8 SDK, and .NET Framework 4.8 targeting pack. The full Visual Studio IDE is not required for the VS Code workflow.
3. Clone the public repository.
4. Run `git lfs install --local` and `git lfs pull` in the repository.
5. Open [`Game/FracturedFrontier/FracturedFrontier.uproject`](Game/FracturedFrontier/FracturedFrontier.uproject) in Unreal Editor and rebuild missing modules if prompted.
6. In Unreal Editor, select **Edit > Editor Preferences > General > Source Code**, choose Visual Studio Code, restart the editor, then select **Tools > Refresh Visual Studio Code Project**.
7. Use VS Code for source editing and Unreal Editor for assets, maps, and playtesting.

Keep generated Unreal directories untracked. Store project source and assets in the repository, not the installed engine itself.

The initial placeholder code and assets originate from Epic's Unreal Engine Third Person template and remain subject to the [Unreal Engine license](https://www.unrealengine.com/eula/unreal). Do not treat them as original Fractured Frontier assets or add marketplace content without verifying its redistribution rights.

Names, mechanics, and architecture are provisional until discussed. This is public development work, but no open-source or asset reuse license has been selected or granted yet.
