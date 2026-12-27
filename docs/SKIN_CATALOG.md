# GTA San Andreas skin catalogue

The Skin Profiles page includes the standard single-player ped model catalogue:

- 311 entries, IDs 0–311 with ID 74 omitted.
- Each entry stores the numeric model ID and canonical model/file stem (for example, ID 91 is `wfyri`).
- The catalogue is used for searching by numeric ID or model name. It does not switch the player's in-game model.

## IFP availability

For each standard entry, the UI reports an IFP match only when the resolver inventory contains a file whose stem matches the catalogue model name, case-insensitively. For example, `WFYRI.ifp` matches model ID 91 (`wfyri`).

"IFP not detected" means no matching file was found in the directories currently scanned by the plugin. It does not prove that no copy exists elsewhere on the device. Files with names outside the standard catalogue remain visible in a separate custom-profile section.

Selecting a profile updates the saved `selected_skin` setting. It does not force GTA to change the active player model; runtime model detection remains a separate mechanism.

## Data references and validation

The model-name sequence for standard ped IDs is cross-checked against the community Plugin-SDK-derived `ePedModel` enumeration:
https://github.com/CyberMor/sampvoice/blob/master/client/libraries/game/ePedModel.h

The complete 0–311 skin listing, including mission characters and special IDs, is cross-checked against:
https://gtamidori.com/skins

The host test `tests/skin_catalog_test.cpp` checks the expected 311 entries, the omitted ID 74, uniqueness of IDs and model names, and representative mappings at the start, middle, and end of the catalogue.
