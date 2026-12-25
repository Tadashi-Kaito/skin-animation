# Damz Skin Animation

AML plugin foundation for GTA San Andreas Android 2.10 (arm64-v8a).

## Current foundation
- ndk-build project structure and ARM64 target.
- AML 1.4-compatible bootstrap.
- Case-insensitive exact model-name IFP filename resolver (example: BFYST -> BFYST.ifp).
- Recursive scan (maximum depth 8), deterministic result ordering, and symlink avoidance.
- Multiple search roots: dedicated DamzMods folder plus optional Android-data and AML-internal ModLoader roots.
- GitHub Actions build artifact: libDamzSkinAnimation64.so.

## Animation file locations
Dedicated folder:
`<AML config path>/DamzMods/SkinAnimation/Animations/BFYST.ifp`

Optional ModLoader discovery roots:
- `<Android data path>/ModLoader/`
- `<AML internal mods path>/ModLoader/`

The resolver recursively searches these roots for an exact filename match. It does not yet load or register the IFP.

## Important status
This is still a foundation build. Live player model-name detection, IFP parsing/loading, animation association mapping, combat/weapon group switching, UI, and in-game validation are not implemented. A filename match does not prove that the IFP's internal animation block/group is compatible with the skin.

## Build
`ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=Android.mk NDK_APPLICATION_MK=Application.mk`
