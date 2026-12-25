# Damz Skin Animation

AML plugin foundation for GTA San Andreas Android 2.10 (arm64-v8a).

## Current foundation
- ndk-build project structure and ARM64 target.
- AML 1.4-compatible bootstrap.
- Case-insensitive exact model-name IFP filename resolver (example: BFYST -> BFYST.ifp).
- Recursive scan (maximum depth 8), deterministic result ordering, and symlink avoidance.
- Multiple search roots: dedicated DamzMods folder plus AML external and internal mod roots.
- Read-only IFP header inspector for ANP2, ANP3, and legacy ANPK/INFO containers.
- Host tests for filename resolution and IFP header inspection.
- Non-invasive AML GetLib/GetSym availability probe for the candidate GTA player lookup symbol; the resolved address is not called or hooked.
- GitHub Actions build artifact: libDamzSkinAnimation64.so.

## Animation file locations

Dedicated folder:
`<AML config path>/DamzMods/SkinAnimation/Animations/BFYST.ifp`

Additional discovery roots:
- `<Android data root>/mods/` (AML external mod directory; not the `files/` subdirectory).
- `<Android data path>/modloader/` (Android Mod Loader streamed-asset discovery root, typically under the game `files/` directory).
- `<AML internal mods path>/` (use the path returned directly by AML).

These are discovery roots only. Recursive filename matching does not mean AML or GTA's native streaming system has registered arbitrary IFP files found there. The Android Mod Loader path is included for locating candidate files, but its streamed-IMG integration is version-specific and has not been proven compatible with GTA SA 2.10.

The inspector reads the IFP container format, internal animation block name, and declared animation count without loading animation data into the game.

## Important status

This is still a foundation build. Live player model-name detection, IFP loading/registration, animation association mapping, combat/weapon group switching, GUI, and in-game validation are not implemented. The IFP internal block name can differ from the filename; successful header inspection does not prove that an animation set is compatible with a particular skin. The current symbol probe is diagnostic only and does not enable player detection.

Technical notes:
- [Reverse-engineering findings](docs/REVERSE_ENGINEERING.md)
- [Native IFP streaming lifecycle and loose-file integration blocker](docs/ANIMATION_STREAMING.md)

## Build

`ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=Android.mk NDK_APPLICATION_MK=Application.mk`
