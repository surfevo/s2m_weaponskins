#pragma once

#include "../core/config_manager.h"
#include "../econ_catalog/econ_catalog.h"
#include "../storage/storage_manager.h"

#include <entity2/entitysystem.h>
#include <playerslot.h>
#include <source2mod/ISource2ModEvents.h>
#include <source2mod/ISource2ModHooks.h>
#include <source2mod/ISource2ModTransmit.h>

#include <cstdint>
#include <string>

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
    void Initialize(ConfigManager* config, EconCatalog* catalog, StorageManager* storage);
    void Shutdown();

    /// Applies the full configured weapon skin (paintkit, seed, wear, StatTrak, NameTag, 5x sticker, charm, Workshop model).
    bool ApplyWeaponSkin(CCSPlayerController* player, CBasePlayerWeapon* weapon, const WeaponSkinConfig& cfg);

    /// Applies the player's saved/overridden skin to a specific weapon entity (zero-flicker path).
    void ApplyForPlayerWeapon(CCSPlayerController* player, CBasePlayerWeapon* weapon);

    /// Refreshes all weapons currently held by the player.
    void RefreshAllHeldWeapons(CCSPlayerController* player);

    /// Applies knife (or replaces knife entity), gloves, agent + patches, music kit, and pin.
    void ApplySpawnCosmetics(CCSPlayerController* player);
    void ApplyKnife(CCSPlayerController* player, bool switchToKnife = false);
    void ApplyGloves(CCSPlayerController* player);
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
    static void ApplyAttributesToEconEntity(CEconEntity* econ, uint32_t accountId, const WeaponSkinConfig& cfg);

    Action OnPlayerSpawnEvent(IGameEvent* event, bool post, bool& dontBroadcast);
    Action OnRoundStartEvent(IGameEvent* event, bool post, bool& dontBroadcast);
    Action OnPlayerDeathPre(IGameEvent* event, bool post, bool& dontBroadcast);
    Action OnRoundMvpPre(IGameEvent* event, bool post, bool& dontBroadcast);

    ConfigManager* m_config = nullptr;
    EconCatalog* m_catalog = nullptr;
    StorageManager* m_storage = nullptr;
    bool m_listenerAdded = false;
    Source2ModEventHookId m_hPlayerSpawn = 0;
    Source2ModEventHookId m_hRoundStart = 0;
    Source2ModEventHookId m_hPlayerDeath = 0;
    Source2ModEventHookId m_hRoundMvp = 0;
};

} // namespace s2m_weaponskins
