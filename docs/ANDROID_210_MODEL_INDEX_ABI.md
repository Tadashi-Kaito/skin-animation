# GTA SA Android 2.10 ARM64: model-index ABI audit

Status: source-derived candidate; **model-memory reads are not enabled**. The current diagnostic build calls `FindPlayerPed(-1)` from a hook on `CGame::Process()` and records only whether the returned pointer is null or changes. It does not dereference that pointer.

## Evidence from the matching source tree

The Android 2.10 matching source declares:

- `CPlaceable` with a virtual destructor, followed by `CSimpleTransform m_transform` and `CMatrix *m_pMat`.
- `CSimpleTransform` contains a 12-byte `CVector` translation and a 4-byte heading.
- `CEntity : public CPlaceable` begins with `RwObject *m_pRwObject`, then its 8-byte flags storage, `uint16 RandomSeed`, and `int16 m_nModelIndex`.
- `CPed : public CPhysical`; `CPhysical` derives from `CEntity`.
- `CBaseModelInfo` is polymorphic (has a vtable); its protected fields begin with the vptr, then `uint32 m_hashKey`, then `char m_modelName[21]`.
- `CModelInfo::ms_modelInfoPtrs` has 20,000 pointer entries.
- The matching `player.h` declares `CPlayerPed *FindPlayerPed(Int32 Player = -1)`; `-1` is the source default for the local player.
- `Game.h` declares `CGame::Process()` as a static method. The current hook's no-argument function-pointer shape therefore matches the source declaration (the runtime hook still needs device confirmation).

## Derived ARM64 layout candidate

Assuming the source's ARM64 ABI layout and 8-byte pointers:

| Field | Offset from CPed/CEntity object |
|---|---:|
| CPlaceable vptr | 0 |
| CSimpleTransform | 8 |
| CMatrix* | 24 |
| CEntity::m_pRwObject | 32 |
| CEntity flags storage | 40 |
| RandomSeed | 48 |
| **m_nModelIndex** | **50** |

The table size is 20,000 × 8 = 160,000 bytes, matching the device's xDL symbol-size report for `CModelInfo::ms_modelInfoPtrs`.

For a model-info object, the polymorphic base contributes an 8-byte vptr at offset 0. The 32-bit hash key is therefore at offset 8 and `m_modelName[21]` has candidate offset **12** from the beginning of `CBaseModelInfo`.

## Current diagnostic behavior

- The plugin resolves `FindPlayerPed(int)` and `CGame::Process()`.
- It installs a hook on `CGame::Process()`.
- The hook calls the original game process function first, then calls `FindPlayerPed(-1)`.
- It logs a null result once while waiting for player initialization, or logs when the returned player pointer changes.
- These hook messages are written to the persistent `DamzSkinAnimation.log` as well as Android Logcat.
- It does **not** read `m_nModelIndex`, dereference `CModelInfo::ms_modelInfoPtrs`, or read a model name.

This diagnostic call path still requires confirmation on the user's actual device through a fresh log. A successful hook-install message alone does not prove that the hook is executing or that the returned pointer is valid.

## IFP loading and streaming safety findings

The matching source shows two relevant native paths:

- `CAnimManager::RegisterAnimBlock(name)` reserves/finds a block record and returns its index. It does not parse an IFP file or populate animation hierarchies.
- `CAnimManager::LoadAnimFile(RwStream*, ...)` parses from an already-open RenderWare stream and mutates the animation-block and animation pools.
- The convenience overload `CAnimManager::LoadAnimFile(const char*)` calls `RwStreamOpen(...)` and immediately passes the result to the parser without checking whether the stream is null.

Consequently, calling the filename overload with an arbitrary loose-file path is not a safe implementation strategy: a missing/unopenable path can pass a null stream into the parser. Calling `RegisterAnimBlock` alone is also insufficient. The plugin still needs a verified stream source, pool-capacity/lifecycle handling, association-group creation, and a safe way to attach the resulting animation to the current skin. None of those runtime operations is enabled yet.

## Safety gates before model-memory reads

The source-derived offsets are not a substitute for binary/runtime validation. Before enabling any read, verify:

1. The installed game binary matches the source revision/build being audited.
2. The function ABI and call timing for `FindPlayerPed(-1)` are verified on the game's process thread.
3. The returned pointer is non-null and its memory range is readable.
4. The model index is within [0, 19999], and the model table entry is non-null and readable.
5. The model-info name is bounded and NUL-terminated within its 21-byte field.

Until those gates are satisfied, do not dereference the player pointer or model table. This document records candidate offsets and the current pointer-only diagnostic stage; it does not claim live skin-name detection or IFP playback works.
