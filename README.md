# s2m_weaponskins

Next-generation Counter-Strike 2 cosmetics plugin for **Source2Mod (C++20)**.

## Features
- **Zero-flicker cosmetic application** on entity spawn (`CEconItemView` / `CAttributeList`)
- **Full cosmetic suite:** Weapon skins (T/CT/Both, paintkit, seed, float, StatTrak, NameTag), knives (with real killfeed icon), gloves, 5 sticker slots (ID, wear, scale, rotation, offset X/Y), charms/keychains (ID, seed, offset X/Y/Z), agents + 5 agent patches, MVP music kits, collectible pins, graffiti sprays, and custom Workshop `.vmdl` models
- **Modern Econ Armory Panorama HUD (`s2m_weaponskins/armory`):**
  - Left command rail with 5 profiles (`P1–P5`), `T | CT | T+CT` + 1-click `T <-> CT Esitle`, and direct access to all 11 categories
  - Full-stage 2D `.econ-*` Hero Showcase + live 5 Sticker & 1 Charm attachment strip
  - 5-color `FN → BS` Float Wear Spectrum, Pattern Seed, StatTrak & NameTag controls, and real per-player Music Kit audio preview (`ISource2ModSounds`)
  - Bottom 5-card Dock with 1-click **Vitrin (5) ↔ Geniş Katalog (15 / 5×3)** toggle, rarity/type/finish filters, search, and `CenterHtmlMenu` fallback (`!ws html`)
- **Steam `!inspect <link>`** protobuf decoder + **5 Loadout Profiles** + CRC16 `S2M-...` Share Codes (`!loadout share/import`) + round-start Shuffle + `!copy <player>` + smart close on damage
- **Async Storage:** MySQL & SQLite (`s2m_skins_*` tables) via `ISource2ModSQL`
- **Shared C++ API:** `IWeaponSkinsAPI` (`S2MWeaponSkinsAPI001`)

## Installation
1. Download the release archive for your server OS (`linux` or `windows`) from **Releases**.
2. Extract `addons/` into your CS2 `game/csgo/` directory.
3. Configure `addons/source2mod/plugins/s2m_weaponskins/configs/config.json` (database driver/credentials, permissions, rules).
4. *(Panorama Econ Armory HUD)* Compile `panorama/layout/custom_game/s2m_weaponskins/armory.vxml` and `panorama/styles/custom_game/s2m_weaponskins/armory.vcss` into your CS2 Workshop addon (`resourcecompiler`) so clients receive `.vxml_c` and `.vcss_c`. Without the Workshop addon, chat commands and `CenterHtmlMenu` fallback (`!ws html`) continue to work.

## Building from Source
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --target s2m_weaponskins s2m_weaponskins_tests --parallel
```
