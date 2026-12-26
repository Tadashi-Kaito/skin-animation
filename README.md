# Damz Skin Animation

AML plugin foundation for GTA San Andreas Android 2.10 (arm64-v8a).

## Current foundation
- ndk-build project structure and ARM64 target.
- AML 1.4-compatible bootstrap.
- Case-insensitive exact model-name IFP filename resolver (example: WFYRI -> wfyri.ifp).
- Recursive scan (maximum depth 8), deterministic result ordering, and symlink avoidance.
- Multiple search roots: dedicated DamzMods folder plus AML external and internal mod roots.
- IFP header inspector for ANP2, ANP3, and legacy ANPK/INFO containers.
- Bounded ANP3 structural inventory parser: animation names, node names/counts, per-node frame encodings, header hierarchy-compression flag, keyframe byte sizes, and file-bound checks. It does not decode keyframes or load game objects.
- Host tests for filename resolution, IFP headers, and ANP3 record traversal.
- Live player-model observation through a post-original `CGame::Process` hook and `FindPlayerPed(-1)`, with guarded model-index/model-name reads from the resolved model-info table.
- Matching loose IFP discovery and read-only ANP3 structural preflight, including animation/node/keyframe inventory.
- Diagnostic symbol probes for the RenderWare memory-stream and animation-manager entry points; these probes do not enable native loading.
- GitHub Actions build artifact: libDamzSkinAnimation64.so.

## Plugin log file\n\nOn plugin load, the plugin attempts to create and append diagnostics to:\n`<Android data/files path>/DamzMods/SkinAnimation/DamzSkinAnimation.log` (preferred), with AML config/private paths as fallbacks\n\nThe exact parent path is obtained from AML at runtime. The same messages are also sent to Android Logcat under tag `DamzSkinAnimation`. If the file cannot be created or opened, a warning is sent to Android Logcat.\n\n## Animation file locations

Dedicated folder:
`<AML config path>/DamzMods/SkinAnimation/Animations/WFYRI.ifp`

Additional discovery roots:
- `<Android data root>/mods/` (AML external mod directory; not the `files/` subdirectory).
- `<Android data path>/modloader/` (Android Mod Loader streamed-asset discovery root, typically under the game `files/` directory).
- `<AML internal mods path>/` (use the path returned directly by AML).

These are discovery roots only. Recursive filename matching does not mean AML or GTA's native streaming system has registered arbitrary IFP files found there. The Android Mod Loader path is included for locating candidate files, but its streamed-IMG integration is version-specific and has not been proven compatible with GTA SA 2.10.

## WFYRI sample file findings

The user-provided `wfyri.ifp` header identifies an ANP3 container, internal block `ped`, and 294 declared animation records. The record parser has been added and its host fixture test passes. The file name/model ID (`WFYRI`) and internal block name (`ped`) are separate identifiers.

The structural inventory parser checks each animation record and its node/keyframe bounds. It does not decode or play the keyframes, establish skeleton compatibility, or load the file into GTA.

## Important status

This is still a foundation build. Live player model-name detection, IFP loading/registration, animation association mapping, combat/weapon group switching, GUI, and in-game validation are not implemented. Successful header and structural inspection do not prove that an animation set is compatible with a particular skin. The current symbol probe is diagnostic only and does not enable player detection.

Technical notes:
- [Reverse-engineering findings](docs/REVERSE_ENGINEERING.md)
- [Native IFP streaming lifecycle and loose-file integration blocker](docs/ANIMATION_STREAMING.md)

## Build

`ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=Android.mk NDK_APPLICATION_MK=Application.mk`
