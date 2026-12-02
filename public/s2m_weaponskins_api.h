#pragma once

#include <cstdint>

#define S2M_WEAPONSKINS_INTERFACE_VERSION "S2MWeaponSkinsAPI001"

class CCSPlayerController;
class CBasePlayerWeapon;

namespace s2m_weaponskins
{

enum class SkinCategory : uint8_t
{
    Weapons = 0,
    Knives,
    Gloves,
    Agents,
    Patches,
    MusicKits,
    Pins,
    Graffiti,
    Stickers,
    Charms,
    WorkshopModels,
    StatTrak,
    Count
};

struct SkinStickerSlot
{
    uint32_t id = 0;
    float wear = 0.0f;
    float scale = 1.0f;
    float rotation = 0.0f;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
};

struct SkinCharmConfig
{
    uint32_t id = 0;
    uint32_t seed = 1;
    float offsetX = 0.0f;
    float offsetY = 0.0f;
    float offsetZ = 0.0f;
};

struct WeaponSkinConfig
{
    uint16_t defIndex = 0;
    int32_t paintKit = 0;
    int32_t seed = 0;
    float wear = 0.001f;
    bool statTrakEnabled = false;
    int32_t statTrakKills = 0;
    char nameTag[32] = {};
    SkinStickerSlot stickers[5] = {};
    SkinCharmConfig charm = {};
    char customModelId[64] = {};
};

struct LoadoutExtrasConfig
{
    uint16_t knifeDef = 0;
    int32_t knifePaint = 0;
    int32_t knifeSeed = 0;
    float knifeWear = 0.001f;
    bool knifeStatTrak = false;
    int32_t knifeStatTrakKills = 0;
    char knifeNameTag[32] = {};

    uint16_t gloveDef = 0;
    int32_t glovePaint = 0;
    int32_t gloveSeed = 0;
    float gloveWear = 0.001f;

    char agentModel[128] = {};
    uint32_t patches[5] = {};
    uint16_t musicKit = 0;
    uint32_t pinId = 0;
    uint32_t graffitiId = 0;
    uint32_t graffitiTint = 0;
    char customKnifeModelId[64] = {};
    char customGloveModelId[64] = {};
    char customAgentModelId[64] = {};
};

class IWeaponSkinsAPI
{
public:
    virtual ~IWeaponSkinsAPI() = default;

    /// Applies a temporary skin config directly to an existing weapon entity.
    virtual bool ApplyTemporaryWeaponSkin(CCSPlayerController* player, CBasePlayerWeapon* weapon, const WeaponSkinConfig& config) = 0;

    /// Sets an in-memory per-weapon override for a connected player (does not overwrite DB).
    virtual bool SetWeaponOverride(CCSPlayerController* player, uint16_t defIndex, const WeaponSkinConfig& config) = 0;

    /// Clears a previously set weapon override for a connected player.
    virtual bool ClearWeaponOverride(CCSPlayerController* player, uint16_t defIndex) = 0;

    /// Locks or unlocks a cosmetic category for a player (e.g. during Jailbreak events).
    virtual void LockCategoryForPlayer(CCSPlayerController* player, SkinCategory category, bool locked) = 0;

    /// Returns active loadout profile slot (1..5), or 0 if not loaded.
    virtual int GetPlayerActiveProfileSlot(CCSPlayerController* player) = 0;

    /// Opens the 3D Panorama Studio (or fallback menu) for the player.
    virtual bool OpenStudioForPlayer(CCSPlayerController* player, SkinCategory initialCategory = SkinCategory::Weapons) = 0;
};

} // namespace s2m_weaponskins
