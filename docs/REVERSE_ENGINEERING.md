# GTA SA Android 2.10 animation integration notes

This document records the reference-source findings used to plan runtime integration. It is not proof that a function is exported by the installed game binary or safe to call from an AML callback.

## Player skin lookup path

The public `Almamu/gtasa-android-matching` reference source declares:

- `FindPlayerPed(Int32 Player = -1)` in `src/Code/Core/player.h`.
- `FindPlayerPed` resolves the focused player ped from `CWorld::Players` in `src/Code/Core/player.cpp`.
- `CEntity::GetModelIndex()` reads the entity model index.
- `CModelInfo::GetModelInfo(index)` returns the model-info object.
- `CBaseModelInfo::GetModelName()` returns the model name buffer.

Conceptual chain: player ped -> model index -> model info -> model name. The plugin currently only probes whether the candidate dynamic symbol `_Z13FindPlayerPedi` can be resolved through AML 1.4 `GetSym`. It deliberately does not call or hook it. Export availability, ABI safety, callback timing, and object validity must be verified before enabling live detection.

Reference source: https://github.com/Almamu/gtasa-android-matching

## Animation block loading and association setup

The reference source shows that:

- `CAnimManager::RegisterAnimBlock(name)` creates/finds an animation-block slot and assigns its first association-group index. It does not parse an IFP or create the association arrays.
- `CAnimManager::LoadAnimFile(RwStream*, ...)` parses animation container data, marks the block loaded, and fills animation hierarchy data.
- `CAnimManager::CreateAnimAssocGroups()` creates association groups only for definitions whose referenced block is present and loaded.
- `CAnimBlendAssocGroup::CreateAssociations(...)` builds the per-group static associations against the loaded block and requested animation names.
- `CAnimManager::AddAnimation/BlendAnimation` attaches an association to a clump. This requires a valid animated clump and initialized animation blend data.

Therefore, merely calling `RegisterAnimBlock` after finding `BFYST.ifp` would not make that IFP playable. The internal IFP block name must be read from the file, the stream/parser path must be correct, association definitions must be valid, and the target ped's clump must be ready. Replacing broad player animation groups also requires a safe strategy for original-group fallback and cleanup.

## Safety gates before runtime integration

1. Confirm the exact installed `libGTASA.so` build (Android 2.10 arm64) and verify its symbols/addresses against that binary.
2. Verify the `FindPlayerPed` symbol in the dynamic symbol table; do not infer export status from decompiled source.
3. Confirm AML callback timing and ensure the player ped, model info, clump, and animation system are initialized before access.
4. Validate the complete IFP parser format and bounds, not only the header.
5. Register/load blocks through the game's expected streaming lifecycle; avoid calling the path-based loader blindly because the reference implementation opens a RenderWare stream and immediately passes it to the parser.
6. Create associations only after the block and target clump are valid; restore original associations when the active skin changes or the plugin unloads.
7. Test on-device with logs and crash capture before declaring animation replacement functional.

## Current implementation status

The plugin currently provides filename discovery, header inspection, an AML bootstrap, and a non-invasive symbol-availability probe. It does not yet detect the active skin, load/register IFP animation data, replace animation associations, or render a GUI. Host tests and CI compilation do not substitute for in-game validation.
