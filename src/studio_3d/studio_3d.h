#pragma once

#include "../core/config_manager.h"
#include "../econ_catalog/econ_catalog.h"
#include "../skin_applier/skin_applier.h"

#include <ehandle.h>
#include <playerslot.h>
#include <source2mod/ISource2ModHooks.h>

#include <array>
#include <functional>

class CBaseEntity;
class CCSPlayerController;

namespace s2m_weaponskins
{

class Studio3D
{
public:
    using DamageCloseCallback = std::function<void(CCSPlayerController*)>;

    void Initialize(ConfigManager* config, EconCatalog* catalog, SkinApplier* applier, DamageCloseCallback onDamageClose);
    void Shutdown();
    void OnLevelShutdown();
    void OnClientDisconnect(CPlayerSlot slot);

    void OpenSession(CCSPlayerController* player, PlayerSkinState& state);
    void CloseSession(CCSPlayerController* player);
    void UpdatePreviewEntity(CCSPlayerController* player, PlayerSkinState& state);

    void RotateYaw(CCSPlayerController* player, PlayerSkinState& state, float deltaDeg);
    void FlipSide(CCSPlayerController* player, PlayerSkinState& state);
    void ToggleViewMode(CCSPlayerController* player, PlayerSkinState& state);
    void TriggerInspect(CCSPlayerController* player, PlayerSkinState& state);

private:
    HookReturn<void> OnGameFrame(GameFrameContext& ctx, bool post);
    HookReturn<std::int64_t> OnTakeDamage(TakeDamageContext& ctx, bool post);
    void PositionEntityInFrontOfPlayer(CCSPlayerController* player, CBaseEntity* ent, const PlayerUiSession& ui);
    std::string ResolvePreviewModelPath(const PlayerUiSession& ui) const;

    struct ActivePreview
    {
        bool active = false;
        CHandle<CBaseEntity> entity;
        float lastYaw = 0.0f;
        bool lastFlipped = false;
        uint16_t lastDefIndex = 0;
        int32_t lastPaintKit = 0;
    };

    ConfigManager* m_config = nullptr;
    EconCatalog* m_catalog = nullptr;
    SkinApplier* m_applier = nullptr;
    DamageCloseCallback m_onDamageClose;
    std::array<ActivePreview, 64> m_previews{};
    Source2ModHookId m_hGameFrame = 0;
    Source2ModHookId m_hTakeDamage = 0;
};

} // namespace s2m_weaponskins
