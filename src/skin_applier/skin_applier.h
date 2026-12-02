#pragma once

#include "../core/config_manager.h"
#include "../econ_catalog/econ_catalog.h"
#include "../storage/storage_manager.h"

#include <entity2/entitysystem.h>
#include <playerslot.h>
#include <source2mod/ISource2ModEvents.h>
#include <source2mod/ISource2ModHooks.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

class CBaseEntity;
class CBasePlayerWeapon;
class CCSPlayerController;
class CCSPlayerPawn;
class CEconEntity;

namespace s2m_weaponskins
{

class SkinApplier final : public IEntityListener
{
public:
    using PreviewCheckFn = std::function<bool(const CEntityInstance*)>;
    using ModelAvailableFn = std::function<bool(std::string_view)>;

    void Initialize(ConfigManager* config,
                    EconCatalog* catalog,
                    StorageManager* storage,
                    PreviewCheckFn isPreviewEntity = {},
                    ModelAvailableFn isModelAvailable = {});
    void Shutdown();

    /// Applies attributes, fallback fields, stickers, charm, StatTrak, NameTag, and legacy bodygroup to any CEconEntity.
    static void ApplyAttributesToEconEntity(CEconEntity* econ,
                                            uint32_t accountId,
                                            uint64_t steamId64,
                                            const WeaponSkinConfig& cfg,
                                            bool useLegacyModel);

    /// Applies the full configured weapon skin directly to an existing weapon entity.
    bool ApplyWeaponSkin(CCSPlayerController* player, CBasePlayerWeapon* weapon, const WeaponSkinConfig& cfg);

    /// Applies the player's saved/overridden skin to a specific weapon entity.
    void ApplyForPlayerWeapon(CCSPlayerController* player, CBasePlayerWeapon* weapon);

    /// Destroys and regives the player's held weapon matching targetDefIndex so the new finish appears immediately.
    bool RegiveWeapon(CCSPlayerController* player, uint16_t targetDefIndex);

    /// Refreshes all weapons currently held by the player (regives when forceRegive is true).
    void RefreshAllHeldWeapons(CCSPlayerController* player, bool forceRegive = false);

    /// Applies knife (destroy + regive + ChangeSubclass), gloves, agent + patches, music kit, and pin.
    void ApplySpawnCosmetics(CCSPlayerController* player);
    void ApplyKnife(CCSPlayerController* player, bool switchToKnife = false);
    void ApplyGloves(CCSPlayerController* player, bool forceReset = false);
    void ApplyAgentAndPatches(CCSPlayerController* player);
    void ApplyMusicKitAndPin(CCSPlayerController* player);
    bool SpawnGraffiti(CCSPlayerController* player);

    /// Triggers the first-person inspect animation on the player's currently held weapon.
    void TriggerHeldInspect(CCSPlayerController* player);

    /// Performs round-start random shuffle from favorites for opted-in players.
    void RunRoundStartShuffle();

    // IEntityListener
    void OnEntityCreated(CEntityInstance* pEntity) override;
    void OnEntitySpawned(CEntityInstance* pEntity) override;
    void OnEntityDeleted(CEntityInstance* pEntity) override;

private:
    const WeaponSkinConfig* ResolveWeaponConfig(PlayerSkinState& state, int team, uint16_t defIndex) const;
    std::string FindRefreshAgentModel(std::string_view currentModel, std::string_view targetModel) const;

    Action OnPlayerSpawnEvent(IGameEvent* event, bool post, bool& dontBroadcast);
    Action OnRoundStartEvent(IGameEvent* event, bool post, bool& dontBroadcast);
    Action OnPlayerDeathPre(IGameEvent* event, bool post, bool& dontBroadcast);
    Action OnRoundMvpPre(IGameEvent* event, bool post, bool& dontBroadcast);

    ConfigManager* m_config = nullptr;
    EconCatalog* m_catalog = nullptr;
    StorageManager* m_storage = nullptr;
    PreviewCheckFn m_isPreviewEntity;
    ModelAvailableFn m_isModelAvailable;
    bool m_listenerAdded = false;
    Source2ModEventHookId m_hPlayerSpawn = 0;
    Source2ModEventHookId m_hRoundStart = 0;
    Source2ModEventHookId m_hPlayerDeath = 0;
    Source2ModEventHookId m_hRoundMvp = 0;

    std::unordered_set<int> m_regivingIndices;
    std::unordered_map<uint64_t, std::array<std::string, 2>> m_defaultAgentModels;
};

} // namespace s2m_weaponskins
