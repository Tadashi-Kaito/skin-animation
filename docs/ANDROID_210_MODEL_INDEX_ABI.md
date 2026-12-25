# GTA SA Android 2.10 ARM64: model-index ABI audit

Status: source-derived candidate; **not yet runtime-enabled**.

## Evidence from the matching source tree

The Android 2.10 matching source declares:

- `CPlaceable` with a virtual destructor, followed by `CSimpleTransform m_transform` and `CMatrix *m_pMat`.
- `CSimpleTransform` contains a 12-byte `CVector` translation and a 4-byte heading.
- `CEntity : public CPlaceable` begins with `RwObject *m_pRwObject`, then its 8-byte flags storage, `uint16 RandomSeed`, and `int16 m_nModelIndex`.
- `CPed : public CPhysical`; `CPhysical` derives from `CEntity`.
- `CBaseModelInfo` is polymorphic (has a vtable); its protected fields begin with the vptr, then `uint32 m_hashKey`, then `char m_modelName[21]`.
- `CModelInfo::ms_modelInfoPtrs` has 20,000 pointer entries.
- The matching `player.h` declares `CPlayerPed *FindPlayerPed(Int32 Player = -1)`; `-1` is the source default for the local player. This confirms the intended argument from source, not that calling it from an AML lifecycle callback is safe.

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

## Safety gates before runtime reads

These calculations are not a substitute for DWARF/runtime validation. The plugin must not dereference the player pointer, model table, table entries, or model-name field merely because symbol lookup succeeded. Before enabling any read, verify:

1. The installed game binary matches the source revision/build being audited.
2. The function ABI and call timing for `FindPlayerPed(-1)` are verified; it must only be called on an appropriate game thread and after player initialization.
3. The player pointer and every subsequent address are readable mapped memory.
4. The model index is within [0, 19999], and the table entry is non-null and readable.
5. The model-info name is bounded and NUL-terminated within its 21-byte field.

The current plugin intentionally performs symbol discovery only. No player function is called and no game memory is read or written. This document records source-derived candidates for the next validation step; it does not claim live skin detection works.
