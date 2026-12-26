# GTA SA Android 2.10 animation integration notes

This document records the reference-source findings used to plan runtime integration. It is not proof that a function is exported by the installed game binary or safe to call from an AML callback.

## Player skin lookup path

The public `Almamu/gtasa-android-matching` reference source declares:

- `FindPlayerPed(Int32 Player = -1)` in `src/Code/Core/player.h`.
- `FindPlayerPed` resolves the focused player ped from `CWorld::Players` in `src/Code/Core/player.cpp`.
- `CEntity::GetModelIndex()` reads the entity model index.
- `CModelInfo::GetModelInfo(index)` returns the model-info object.
- `CBaseModelInfo::GetModelName()` returns the model name buffer.

Conceptual chain: player ped -> model index -> model info -> model name. The current plugin resolves `_Z13FindPlayerPedi`, the `CModelInfo::ms_modelInfoPtrs` table, and `CGame::Process` through AML 1.4. It hooks `CGame::Process`, calls `FindPlayerPed(-1)` after the original process function, then reads candidate model-index/name fields only after checking the relevant ranges against `/proc/self/maps`. The user-provided logs confirm this path detects skin names and resolves matching IFP files on-device. The offsets remain source-derived and guarded; they should be revalidated if the game binary/version changes.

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

The plugin currently provides live player-model observation, matching loose-file discovery, header inspection, ANP3 structural inventory, and diagnostic symbol probes. It does not yet load/register IFP animation data, replace animation associations, or render a GUI. Host tests and CI compilation do not substitute for in-game animation validation.

## Per-skin IFP association design findings

- CAnimBlendSequence::m_iNumKeyFrames is an int16, so the inspector's 32,767-key-per-node bound matches the native sequence field.
- In the ANP3 loader, the hierarchy compression state is initially read from the animation header flag (`flags & 1`), then overridden when the first node is processed: types 1/2 set it false and types 3/4 set it true. Each sequence independently selects its keyframe structure from its own type; mixed node types are valid. The inspector therefore preserves the raw header bit separately and derives the effective hierarchy flag from the first node.
- CAnimBlendAssocGroup::CreateAssociations(block, clump, requiredNames, count) can build static associations against a supplied clump after the target block is loaded. The ordinary CreateAnimAssocGroups() path, however, iterates the game's fixed association-definition table and only creates groups for definitions already registered there.
- The sample WFYRI.ifp has filename/model key WFYRI but internal IFP block name ped. The native loader looks up blocks by the internal name. Loading this file unchanged after the game's normal ped block exists would reuse that block's slot and risks writing the custom animation records into the vanilla ped block's animation range. The internal block therefore needs a collision-free private name before it is passed to the native loader; the external filename can remain WFYRI.ifp. The native CAnimBlock name buffer is 16 bytes, so a private block name must be at most 15 printable characters plus a terminator.
- A private CAnimBlendAssocGroup alone is not enough to activate animations: the resulting association must be attached to the live ped clump using the game's expected association-list and animation-block reference lifecycle. A made-up group ID, direct writes to manager arrays, or an unverified call into the manager is not acceptable.

### Current safe boundary

The repository inspects ANP3 node types and preserves the animation-header hierarchy compression flag independently of per-node frame encodings. Live skin detection and file matching are enabled. Private IFP loading, hierarchy attachment, and streaming-reference management remain disabled until the memory-stream, pool-capacity, and cleanup path is proven.


## Inline model accessors: confirmed source-level detail

A targeted inspection of the Android 2.10 matching headers clarifies why the earlier model-info symbol probes were removed:

- `CEntity::GetModelIndex() const` is defined inline in `src/Code/Core/Entity.h` and directly returns `m_nModelIndex`.
- `CModelInfo::GetModelInfo(int32 index)` is defined inline in `src/Code/ModelInfo/ModelInfo.h` and directly indexes `ms_modelInfoPtrs[index]`.
- `CBaseModelInfo::GetModelName()` is defined inline in `src/Code/ModelInfo/BaseModelInfo.h` and returns `m_modelName`.

These source declarations do not imply standalone exported ELF symbols. A plugin cannot safely call them by inventing mangled names or by treating inline source as an exported ABI. The model-name path requires validated object layouts and safe access to the relevant fields/pointer table, or a verified exported wrapper from the exact installed binary. No such runtime access has been enabled.

This confirms that the removed probes were not an appropriate way to establish model-info access. The remaining `FindPlayerPed` probe is only a dynamic-symbol availability check; it is not called and does not prove callback timing or object validity.


## Model-info pointer table and current runtime blocker

The matching Android 2.10 source defines `CModelInfo::ms_modelInfoPtrs` as a private static array in `src/Code/ModelInfo/ModelInfo.cpp`; the inline `GetModelInfo(int32)` accessor simply indexes that array. The header does not expose a public accessor that a third-party plugin can call, and source visibility does not establish that the array is exported from the installed `libGTASA.so`.

The relevant model-name field is declared as `char m_modelName[21]` in `CBaseModelInfo`, while the entity model index is an `int16` member. These declarations are useful reverse-engineering evidence, but they are not enough to safely dereference arbitrary runtime addresses: exact object layout, base offsets, static-array address/visibility, pointer validity, initialization timing, and binary identity must all be validated against the user's installed Android 2.10 library. The plugin therefore remains in diagnostic/bootstrap mode until those checks are complete.

The runtime currently uses the source-derived candidate offsets (player model index at +50, model-name buffer at model-info +12) with mapped-range checks before each read. This is an implementation-specific 2.10 assumption, not a general ABI guarantee; a changed binary requires revalidation.

## Device log confirmation (v0.1.5)

The user's GTA SA Android device log from 2026-12-25 confirms that AML 1.4 `GetSym` resolves both candidate symbols in the running `libGTASA.so`:

- `_Z13FindPlayerPedi` (`FindPlayerPed(int)`).
- `_ZN10CModelInfo16ms_modelInfoPtrsE` (`CModelInfo::ms_modelInfoPtrs`).

This updates the earlier uncertainty about dynamic export visibility: both symbols are visible to AML's dynamic symbol lookup on this device. It does **not** prove that the returned address is safe to dereference at the time `OnModLoad` runs, that the table has been initialized, or that any entry points to a live model-info object. The log explicitly records that no runtime call was made.

The reference header also confirms the source-level data model: `ms_modelInfoPtrs` is an array of 20,000 `CBaseModelInfo*` entries; `CEntity::m_nModelIndex` is an `int16`; and `CBaseModelInfo::m_modelName` is a 21-byte character array. `CEntity::GetModelIndex`, `CModelInfo::GetModelInfo`, and `CBaseModelInfo::GetModelName` are inline accessors, not separate calls required by the plugin. These declarations still do not establish a verified byte offset for a base-class subobject inside the complete ped object, nor the correct callback frame for reading it.

### Next validation gate

The current hook provides the post-original `CGame::Process` callback, validates the player/model-info ranges, bounds-checks the model index, and checks the 21-byte name field before reading it. This is supported by the user's successful on-device model-detection logs. Continue to treat the offsets as version-specific. The next validation gate is no longer skin detection; it is safe native IFP loading, capacity accounting, hierarchy use, and cleanup.
