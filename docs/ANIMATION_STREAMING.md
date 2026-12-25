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

## Current status and blocker

The current plugin only discovers matching filenames, inspects IFP headers, and probes a possible player lookup symbol. It does not yet register external IFPs with the native streaming system. The next implementation milestone is to confirm a supported ModLoader loose-file streaming route or a verified RenderWare stream route, then implement a guarded test loader before changing player animations.


## AML 1.4 filesystem scope versus game streaming

The AML 1.4 development documentation distinguishes these paths:
- `GetAndroidDataPath()`: `/sdcard/Android/data/<package>/files/...`
- `GetAndroidDataRootPath()`: `/sdcard/Android/data/<package>/...` (without `/files/`)
- `GetInternalModsPath()`: the internal AML mods root (by default `/sdcard/AMLMods/<game>/`).

The plugin's external discovery root therefore uses `GetAndroidDataRootPath()/mods/`, not `GetAndroidDataPath()/ModLoader/`. The internal discovery root uses `GetInternalModsPath()` directly, without appending an assumed `ModLoader` directory. The dedicated config folder remains separate.

These AML paths describe where AML stores mods and data. The AML 1.4 documentation does not establish that placing an arbitrary `.ifp` file in those folders automatically adds it to GTA's `CStreaming` resource table or makes it loadable as an animation block.

A separate PC GTA ModLoader implementation was also found that explicitly merges loose streamed files (including IFPs) into a virtual streaming image and maps IFP names to `RESOURCE_ID_IFP`. This is useful architectural reference only; it is not evidence that Android AML's mod directory implements the same IFP streaming integration. Do not infer Android runtime support from that PC code.

References:
- AML 1.4 mod development documentation: https://github.com/MaikoTS/AndroidModLoader/blob/69a90017eaff4e32ac6ed2176838f8236ad59c62/docs/DOCUMENTATION_EN.MD
- PC ModLoader streaming reference: https://github.com/1therealcloud/ReSAMP/blob/db3db0491385175fbabe75bba8bd6586ea85af61/source/ModLoader/ModStreaming.cpp
