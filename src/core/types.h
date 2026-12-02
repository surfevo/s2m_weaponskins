#pragma once

#include "../../public/s2m_weaponskins_api.h"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace s2m_weaponskins
{

inline constexpr int kTeamBoth = 0;
inline constexpr int kTeamT = 2;
inline constexpr int kTeamCT = 3;
inline constexpr int kMaxProfiles = 5;

enum class UiMode : uint8_t
{
    Studio = 0,
    Html = 1
};

enum class StudioInspectorTab : uint8_t
{
    General = 0,
    Stickers = 1,
    Charm = 2
};

enum class PendingChatPrompt : uint8_t
{
    None = 0,
    PatternSeed,
    CharmSeed,
    NameTag,
    InspectUrl,
    Search
};

struct LoadoutProfile
{
    int64_t dbId = 0;
    int slotIndex = 1; // 1..5
    std::string name = "Varsayilan";
    std::string shareCode;

    // Keyed by team (kTeamT, kTeamCT) -> defIndex -> WeaponSkinConfig
    std::unordered_map<uint16_t, WeaponSkinConfig> weaponsT;
    std::unordered_map<uint16_t, WeaponSkinConfig> weaponsCT;

    LoadoutExtrasConfig extrasT;
    LoadoutExtrasConfig extrasCT;

    std::unordered_map<uint16_t, WeaponSkinConfig>& WeaponsForTeam(int team)
    {
        return (team == kTeamCT) ? weaponsCT : weaponsT;
    }
    const std::unordered_map<uint16_t, WeaponSkinConfig>& WeaponsForTeam(int team) const
    {
        return (team == kTeamCT) ? weaponsCT : weaponsT;
    }

    LoadoutExtrasConfig& ExtrasForTeam(int team)
    {
        return (team == kTeamCT) ? extrasCT : extrasT;
    }
    const LoadoutExtrasConfig& ExtrasForTeam(int team) const
    {
        return (team == kTeamCT) ? extrasCT : extrasT;
    }
};

struct FavoriteEntry
{
    std::string itemType; // "weapon", "knife", "glove", "agent", "music", "pin", "graffiti", "workshop"
    std::string itemKey;  // e.g. "7:44" (defIndex:paintKit) or "models/..."
};

struct PlayerUiSession
{
    bool open = false;
    SkinCategory category = SkinCategory::Weapons;
    int drillLevel = 0;       // 0=base weapon/knife/glove picker (or flat list), 1=finishes for selected item
    int filterMode = 0;       // 0=all, 1=favorites, 2=held
    int weaponGroupFilter = 0;// 0=all, 1=pistols, 2=smgs, 3=rifles, 4=snipers, 5=heavy
    int agentTeamFilter = 0;  // 0=all, 1=T, 2=CT
    int extrasSubTab = 0;     // 0=music, 1=pins, 2=patches, 3=graffiti
    int editTeam = kTeamBoth; // 0=both, 2=T, 3=CT
    int page = 0;
    int selectedItemIdx = -1;
    std::string searchQuery;
    StudioInspectorTab inspectorTab = StudioInspectorTab::General;
    int activeStickerSlot = 0; // 0..4
    int activePatchSlot = 0;   // 0..4
    bool uiHidden = false;
    bool orbitMode = false;
    bool firstPersonMode = false;
    float previewYaw = 0.0f;
    float previewPitch = 0.0f;
    float previewDistance = 36.0f;
    float previewShiftX = 0.0f;
    bool previewFlipped = false;

    // Working copy edited in the Studio before/during instant apply
    uint16_t editingDefIndex = 7;     // default AK-47
    uint16_t editingKnifeDef = 507;   // default Karambit
    uint16_t editingGloveDef = 5030;  // default Sport Gloves
    WeaponSkinConfig draftWeapon;
    LoadoutExtrasConfig draftExtras;
};

struct PlayerSkinState
{
    uint64_t steamId64 = 0;
    int slotIndex = -1;
    bool loadedFromDb = false;
    bool dirty = false;
    int activeProfileSlot = 1; // 1..5
    std::array<LoadoutProfile, kMaxProfiles> profiles;
    std::vector<FavoriteEntry> favorites;

    bool shuffleEnabled = false;
    UiMode preferredUiMode = UiMode::Studio;

    std::array<bool, static_cast<size_t>(SkinCategory::Count)> categoryLocks{};
    std::unordered_map<uint16_t, WeaponSkinConfig> apiWeaponOverrides;

    PendingChatPrompt pendingPrompt = PendingChatPrompt::None;
    PlayerUiSession ui;

    LoadoutProfile& ActiveProfile()
    {
        int idx = activeProfileSlot - 1;
        if (idx < 0 || idx >= kMaxProfiles) idx = 0;
        return profiles[static_cast<size_t>(idx)];
    }

    const LoadoutProfile& ActiveProfile() const
    {
        int idx = activeProfileSlot - 1;
        if (idx < 0 || idx >= kMaxProfiles) idx = 0;
        return profiles[static_cast<size_t>(idx)];
    }
};

struct StorageConfig
{
    std::string driver = "sqlite"; // "sqlite" | "mysql"
    std::string namedConnection;   // optional databases.json name
    std::string host = "127.0.0.1";
    std::string user = "root";
    std::string password;
    std::string database = "s2m_weaponskins.sqlite3";
    int port = 3306;
    int timeout = 30;
};

struct StudioConfig
{
    std::string layoutName = "s2m_weaponskins/studio";
    bool smartCloseOnDamage = true;
    bool freezeWhileOpen = false;
    bool enable3dPreview = true;
    float cameraDistance = 42.0f;
    UiMode defaultUiMode = UiMode::Studio;
};

struct MapRule
{
    std::string pattern; // exact map or prefix wildcard e.g. "jb_*"
    std::vector<SkinCategory> disabledCategories;
    bool allowCustomModels = true;
};

struct CustomWorkshopModel
{
    std::string id;
    std::string displayName;
    SkinCategory category = SkinCategory::Knives;
    uint16_t targetDefIndex = 0;
    int team = kTeamBoth; // 0=both, 2=T, 3=CT
    std::string modelPath;
    std::string permission;
};

struct PluginConfig
{
    StorageConfig storage;
    StudioConfig studio;
    std::vector<std::string> econLanguages = { "turkish", "english" };
    std::string itemsGamePath = "scripts/items/items_game.txt";
    std::string itemsLocalizeDir = "resource";
    float autoSaveIntervalSec = 15.0f;

    std::array<std::string, static_cast<size_t>(SkinCategory::Count)> categoryPermissions{};
};

} // namespace s2m_weaponskins
