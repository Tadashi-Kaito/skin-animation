# Damz Skin Animation

AML plugin foundation for GTA San Andreas Android 2.10 (arm64-v8a).

## Stage 1
- ndk-build project structure and ARM64 target.
- AML bootstrap using the AML 1.4-compatible header carried from the user's existing DamzStance project.
- Case-insensitive exact model-name IFP filename resolver. Example: model name BFYST searches for BFYST.ifp.\n- Recursive folder scan (maximum depth 8), deterministic result ordering, and symlink avoidance.
- GitHub Actions workflow builds and uploads libDamzSkinAnimation64.so.

## Runtime data folder
Place animation files under the AML config directory: DamzMods/SkinAnimation/Animations/ . Example: BFYST.ifp.

## Important status
This is the foundation only. Model-name detection from the live player ped, IFP parsing/loading, animation association mapping, ModLoader integration, combat/weapon group switching, and in-game testing are not implemented yet. A filename match alone does not prove that the internal IFP animation block/group is compatible.

## Build
ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=Android.mk NDK_APPLICATION_MK=Application.mk
