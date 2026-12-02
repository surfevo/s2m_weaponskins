# s2m_weaponskins

Next-generation Counter-Strike 2 cosmetics plugin for **Source2Mod (C++20)**.

## Features
- **Zero-flicker cosmetic application** on entity spawn (`CEconItemView` / `CAttributeList`)
- **Full cosmetic suite:** Weapon skins (T/CT/Both, paintkit, seed, float, StatTrak, NameTag), knives (with real killfeed icon), gloves, 5 sticker slots (ID, wear, scale, rotation, offset X/Y), charms/keychains (ID, seed, offset X/Y/Z), agents + patches, MVP music kits, collectible pins, graffiti sprays, and custom Workshop `.vmdl` models
- **Per-player 3D Studio Preview** (`ISource2ModTransmit` isolated) + Smart Mode (auto-close on damage)
- **Native Panorama HUD (`CCSCustomHudLayout`):** `12x5` click-to-place grid for stickers/charms, 20-segment Float & Pattern Seed sliders, coordinate/rotation/scale sliders, chat input prompts (`!seed`, `!charm seed`, `!nametag`, `!inspect`), plus `CenterHtmlMenu` fallback
- **Steam `!inspect <link>`** protobuf decoder + **5 Loadout Profiles** + CRC16 `S2M-...` Share Codes (`!loadout share/import`) + round-start Shuffle + `!copy <player>` + `!agents hide`
- **Async Storage:** MySQL & SQLite (`s2m_skins_*` tables) via `ISource2ModSQL`
- **Shared C++ API:** `IWeaponSkinsAPI` (`S2MWeaponSkinsAPI001`)

## Installation
1. Download the release archive for your server OS (`linux` or `windows`) from **Releases**.
2. Extract `addons/` into your CS2 `game/csgo/` directory.
3. Configure `addons/source2mod/plugins/s2m_weaponskins/configs/config.json` (database driver/credentials, permissions, rules).
4. *(Optional for Panorama 3D Studio HUD)* Compile `panorama/layout/custom_game/s2m_weaponskins/studio.vxml` and `panorama/styles/custom_game/s2m_weaponskins/studio.vcss` into your CS2 Workshop addon (`resourcecompiler`) so clients receive `.vxml_c` and `.vcss_c`. Without the Workshop addon, chat commands and `CenterHtmlMenu` fallback continue to work.

## Building from Source
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target s2m_weaponskins s2m_weaponskins_tests --parallel
```
