# Loose IFP files and GTA's streaming lifecycle

This note extends the integration findings for GTA SA Android 2.10 arm64.

## What the normal game path does

The reference source shows that the game does not normally load arbitrary IFP paths directly from an animation task:

1. While processing an IMG directory entry, `CFileLoader` sees an `.IFP` extension.
2. It calls `CAnimManager::RegisterAnimBlock(info.name)` and adds `RESOURCE_ID_IFP` to the returned block index.
3. The IMG directory metadata is copied into the corresponding `CStreaming::ms_aInfoForModel[]` entry (CD image, offset, size, and flags).
4. Animation consumers call `CStreaming::RequestAnimations(blockIndex, flags)`.
5. The streaming pipeline reads the resource into a RenderWare stream, calls `CAnimManager::LoadAnimFile(stream, true, NULL)`, then calls `CAnimManager::CreateAnimAssocGroups()`.
6. Unload/cleanup is coordinated through streaming status and animation-block reference counts.

Reference files:
- `src/Code/Core/FileLoader_overlay.cpp`: IFP extension registration and streaming metadata.
- `src/Code/Renderer/Streaming.h`: `RESOURCE_ID_IFP`, `RequestAnimations`, `RemoveAnimations`.
- `src/Code/Renderer/streaming.cpp`: IFP stream load and association-group creation.
- `src/Code/Task/TaskAnims.cpp`: an example consumer that requests an animation block, waits for it to be loaded, and holds/releases a block reference.

Reference repository: https://github.com/Almamu/gtasa-android-matching

## Why a loose ModLoader file is not automatically usable

The plugin's current recursive resolver can discover a file such as `BFYST.ifp` under an external folder. Discovery alone does not register the file in `CStreaming::ms_aInfoForModel[]`, provide a valid stream source, or make `CStreaming::RequestAnimations()` able to load it.

The game source's `CAnimManager::LoadAnimFile(const char *pShortName)` opens a RenderWare filename stream and immediately passes the result to the parser without checking for a null stream. Calling it with a guessed absolute path is therefore not an acceptable integration strategy.

## Required implementation choices

Before loading an external skin animation set, one of these routes must be established against the actual AML/ModLoader runtime:

- **ModLoader streaming integration:** prove that the installed ModLoader version can register loose IFP files into the game's native streaming index and expose the correct animation-block resource ID.
- **Explicit RenderWare stream integration:** resolve and validate the correct RenderWare stream API, open the external file through the same filesystem layer used by the game, check stream creation and size, and then use the native parser at a safe game-thread point.
- **A dedicated safe loader:** only if it can preserve the game's animation pool accounting, block lifecycle, association creation, reference counts, and cleanup semantics.

Do not manually write `ms_aInfoForModel[]`, invent resource IDs, call a parser on a null stream, or call animation-manager functions through guessed offsets.

## Per-skin association requirements

The animation block's internal name is not guaranteed to equal the skin filename. A valid implementation must:
- Match the active model name to the external filename (for example, `BFYST.ifp`).
- Inspect the IFP's internal block name separately.
- Determine which animation names and hierarchy node names exist in the file.
- Build or select an association definition that is compatible with the active ped's clump.
- Avoid creating an association array from missing animation hierarchies; the reference implementation's required-animation path assumes the requested hierarchy exists.
- Keep the original association group as a fallback and release custom block references when the active model changes.

### WFYRI sample: internal block-name collision risk

The user-provided `wfyri.ifp` is an ANP3 file whose filename maps to model ID `WFYRI`, but whose internal animation-block name is `ped`. The file declares 294 animation records. These are distinct identifiers: the filename is suitable for model-to-file discovery, while the internal block name is what the game's animation manager uses for block lookup.

The reference implementation's `GetAnimationBlock(name)` searches the global animation-block pool by that internal name, and `RegisterAnimBlock(name)` reuses an existing matching block. Therefore, registering this file unchanged as `ped` could collide with the game's shared pedestrian animation block; it must not be treated as an isolated WFYRI block. A safe per-skin design needs a unique internal block identity (or another verified isolation mechanism) plus a compatible association definition and cleanup path. Merely renaming the block header is not enough to create those associations.

The new host-side ANP3 inventory parser walks each declared animation and node record, checks supported keyframe record sizes and allocation totals, and records animation/node names. It does not decode keyframe values or load the IFP into GTA.

## Current status and blocker

The current plugin provides filename discovery, header inspection, a bounded ANP3 structural inventory parser, and a non-invasive symbol-availability probe. It does not yet detect the active skin, register external IFPs with native streaming, create custom association groups, replace player animations, or render a GUI. The next implementation milestone is to confirm a supported ModLoader loose-file streaming route or a verified RenderWare stream route, then implement a guarded test loader before changing player animations.


## AML 1.4 filesystem scope versus game streaming

The AML 1.4 development documentation distinguishes these paths:
- `GetAndroidDataPath()`: `/sdcard/Android/data/<package>/files/...`
- `GetAndroidDataRootPath()`: `/sdcard/Android/data/<package>/...` (without `/files/`)
- `GetInternalModsPath()`: the internal AML mods root (by default `/sdcard/AMLMods/<game>/`).

The plugin keeps these locations separate: `GetAndroidDataRootPath()/mods/` for AML's external native-mod folder, `GetInternalModsPath()` directly for AML's internal mod root, and `GetAndroidDataPath()/modloader/` as an additional candidate-discovery root for Android Mod Loader streamed assets. The dedicated config folder remains separate. The latter is only a file search path; it does not imply AML itself streams those files.

These AML paths describe where AML stores mods and data. The AML 1.4 documentation does not establish that placing an arbitrary `.ifp` file in those folders automatically adds it to GTA's `CStreaming` resource table or makes it loadable as an animation block.

A separate PC GTA ModLoader implementation was also found that explicitly merges loose streamed files (including IFPs) into a virtual streaming image and maps IFP names to `RESOURCE_ID_IFP`. This is useful architectural reference only; it is not evidence that Android AML's mod directory implements the same IFP streaming integration. Do not infer Android runtime support from that PC code.

References:
- AML 1.4 mod development documentation: https://github.com/MaikoTS/AndroidModLoader/blob/69a90017eaff4e32ac6ed2176838f8236ad59c62/docs/DOCUMENTATION_EN.MD
- PC ModLoader streaming reference: https://github.com/1therealcloud/ReSAMP/blob/db3db0491385175fbabe75bba8bd6586ea85af61/source/ModLoader/ModStreaming.cpp


## Android Mod Loader port: concrete reference implementation, but wrong target version

A separate open-source project, `RAZORRZR0/modloader-android`, documents itself as a port for GTA SA Android **2.11**. Its `android/std.stream.cpp` provides a concrete loose-IFP streaming design:

- It accepts `.ifp` alongside other streamed resource files.
- It indexes mod files by lowercased IMG entry name and resolves collisions by mod priority.
- It packs the mod streamed files into a cached `stream.img` (VER2).
- It registers that image with `CStreaming::AddImageToList("MLSTREAM\\\\GTA3.IMG", true)`.
- It hooks `CStreaming::LoadCdDirectory` so the mod image directory is read before the game's original image directories; the game's own streaming thread then reads the IFP as a normal IMG entry.
- It handles a loose `anim/ped.ifp` as a special case through a file-path transform. That special case is specifically for `ped.ifp`, not arbitrary skin-named IFPs.

Relevant source:
- https://github.com/RAZORRZR0/modloader-android/blob/android/android/std.stream.cpp
- https://github.com/RAZORRZR0/modloader-android/blob/android/README.md

The Android 2.10 matching source independently confirms the corresponding native concepts and methods: `CStreaming::AddImageToList`, `CStreaming::LoadCdDirectory`, `RESOURCE_ID_IFP`, and the normal IFP request/load path. This is useful evidence that an IMG-based route is conceptually applicable to the 2.10 game engine.

However, the Android Mod Loader port explicitly targets 2.11. Its hook signatures, binary assumptions, layout checks, and loader interfaces must not be copied as if they were verified for 2.10. The current AML plugin also does not have the Mod Loader port's `modloader::file` registry, priority model, or path-transform layer.

### Safe next step

For 2.10, first verify the exact dynamic symbols and signatures for `CStreaming::AddImageToList` and `CStreaming::LoadCdDirectory` in the actual target runtime, then confirm that the IMG directory registration order and cache path work on 2.10. Only after those checks should an isolated prototype create a tiny test IMG containing one known IFP. Do not hook either function or register a synthetic IMG using 2.11 assumptions before that verification.


## Build artifact verification (2026-12-25)

GitHub Actions run #64 completed successfully. Its uploaded `libDamzSkinAnimation64.so` was downloaded and independently inspected: ELF64, AArch64, Android API 24, NDK r26d, 916,096 bytes. SHA-256: `7e21992dc4a1e58739eccf644fd88a529a734998122628659c58e69c4ac9f624`. This verifies the native library artifact only; it does not verify in-game skin detection, IFP registration, animation playback, or UI.


## Isolating a per-skin ANP2/ANP3 block name

A per-skin file may use an internal block name already owned by the game (the supplied WFYRI sample uses `ped`). The native loader looks up blocks by this internal name and reuses an existing block record. In the matching source, when that record already has a nonzero animation count, the loader retains its existing animation range; loading another file with the same block name can therefore write into the existing range rather than creating an independent block.

The repository now includes `RewriteANP23BlockName` as a host-testable preparation step. It:
- accepts ANP2/ANP3 only;
- validates a 1-15 character ASCII alphanumeric/underscore block name (the Android matching source defines CAnimBlock::m_name as 16 bytes and copies at most 16 bytes);
- copies the source and changes only the 24-byte block-name field;
- refuses to overwrite the source file;
- writes through a temporary file and verifies the output header and animation count.

This helper does **not** register the renamed block with GTA, allocate native animation-pool slots, create associations, or guarantee that the game can unload it. The next native milestone still requires a verified RenderWare stream entry point, game-thread execution, available animation/block pool capacity, a per-skin association strategy, and cleanup/reference accounting. The helper must not be wired into runtime loading until those are established.

Reference source for the block lookup and load behavior: `src/Code/Animation/AnimManager.cpp` in https://github.com/Almamu/gtasa-android-matching (GTA SA Android 2.10 matching project).


## Additional native entry-point diagnostics

The bootstrap now probes (but does not call or hook) the RenderWare stream open/close symbols, the Android 2.10 matching-source signatures for `CAnimManager::LoadAnimFile`, block/hierarchy lookup, hierarchy-based blending, and the animation/block pool globals. These log entries only establish whether a name is present in the dynamic symbol table. They do not prove the address, object layout, pool capacity, game-thread timing, or unload lifecycle is safe. No runtime loader is enabled by these probes.


## Further 2.10 source verification: memory streams and association safety (2026-12-26)

The exact 2.10 matching source provides a concrete example of loading an IFP from memory in `CCutsceneMgr::LoadCutsceneData_postload`:

1. Allocate a byte buffer for the IFP payload and read the complete IFP bytes into it.
2. Fill `RwMemory` with `start` and `length`.
3. Open `RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &memInfo)`.
4. Pass the resulting stream to `CAnimManager::LoadAnimFile(memStream, true, ...)`.
5. Close the memory stream and free the backing buffer only after parsing completes.

This proves the engine has a native memory-stream route; it does not prove a third-party caller may skip the game's streaming-memory accounting. The cutscene caller surrounds this operation with `CStreaming::MakeSpaceFor`, `ImGonnaUseStreamingMemory`, and `IHaveUsedStreamingMemory`. Any plugin prototype must establish the correct memory budget/accounting behavior and verify stream creation before calling the parser. The parser itself does not return a success value and performs stream reads without checking every read length, so a complete preflight and a valid in-memory stream are mandatory.

The ANP2/ANP3 loader reads the internal block name, searches `GetAnimationBlock(name)`, and if absent creates a new entry in the global animation-block pool. If the name already exists and its animation count is nonzero, it reuses the existing block's animation range rather than allocating a private range. Therefore the sample's `ped` block must be rewritten to a collision-free private name before parsing. The loader also appends animation hierarchies to the global animation pool; the plugin must check both free block capacity and remaining hierarchy capacity before calling it. The reference pools are finite (180 animation blocks and 2,500 animation hierarchies).

### Association construction has a hard null-hierarchy hazard

The overload `CAnimBlendAssocGroup::CreateAssociations(blockName, clump, requiredNames, count)` calls `GetAnimation(requiredName, block)` and immediately passes the result to `CAnimBlendStaticAssociation::Init`. When a non-null clump is supplied, `Init` dereferences the hierarchy to read its sequence count. A missing animation name can therefore crash; the function does not safely skip missing names. The overload that creates associations for every hierarchy in a successfully loaded block avoids name lookup, but still assumes every pool entry and the clump's animation-blend data are valid.

The ordinary global association groups are allocated from the game's fixed association-definition table during animation-manager initialization. A private `CAnimBlendAssocGroup` object can be constructed as a C++ object in theory, but that alone does not register a group with the game's task system or assign a meaningful global group ID. Its required-name overload also does not provide a safe missing-name fallback. The plugin must not write into `ms_aAnimAssocGroups` or invent an association-group ID.

### More promising activation path, still not enabled

The source exposes a direct hierarchy-based `CAnimManager::BlendAnimation(clump, hierarchy, flags, delta)` overload. It creates an association directly from the supplied hierarchy, references its owning animation block, uncompresses the hierarchy, and inserts the association into the clump's animation list. This avoids pretending that a newly created private group has a valid global group ID. It may support a controlled single-animation proof-of-concept after the memory-stream loader is verified.

It does not by itself make every player task use the custom IFP. Normal ped tasks request animations through existing association groups and IDs. Automatic per-skin replacement still needs a carefully scoped interception/mapping strategy that preserves vanilla fallback for names absent from the custom block, and must release block references only after no clump association can still reference the block.

### Implementation gate

The next prototype should be staged in this order: (a) preflight and private-copy creation; (b) bounded animation/block-pool capacity checks; (c) game-thread memory-stream load with verified stream and streaming-memory lifecycle; (d) lookup of one known hierarchy; (e) one controlled hierarchy-based blend on a known player clump; (f) cleanup/reference tests. Do not jump directly to replacing the player's full animation group.
