#pragma once

#include "../core/config_manager.h"
#include "../econ_catalog/econ_catalog.h"
#include "../skin_applier/skin_applier.h"

#include <ehandle.h>
#include <playerslot.h>
#include <source2mod/ISource2ModHooks.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string_view>
#include <unordered_set>

class CBaseEntity;
class CEntityInstance;
class CCSPlayerController;

namespace s2m_weaponskins
{

enum class StudioPreviewMode : uint8_t
{
    None = 0,       // Dead/spectating: 2D catalog only
    WeaponShowcase, // Real weapon_* entity + personal info_target camera
    AgentOrbit,     // 3rd-person orbit camera around player's own live pawn
    FirstPerson     // Normal 1st-person camera (Gloves or 1st-Person toggle)
};

class Studio3D
{
public:
    using DamageCloseCallback = std::function<void(CCSPlayerController*)>;
    using OrbitExitCallback = std::function<void(CCSPlayerController*)>;
    using ModelAvailableFn = std::function<bool(std::string_view)>;

    void Initialize(ConfigManager* config,
                    EconCatalog* catalog,
                    SkinApplier* applier,
                    StorageManager* storage,
                    DamageCloseCallback onDamageClose,
                    OrbitExitCallback onOrbitExit = {},
                    ModelAvailableFn isModelAvailable = {});
    void Shutdown();
    void OnLevelShutdown();
    void OnClientDisconnect(CPlayerSlot slot);

    void OpenSession(CCSPlayerController* player, PlayerSkinState& state);
    void CloseSession(CCSPlayerController* player);
    void UpdatePreview(CCSPlayerController* player, PlayerSkinState& state, bool respawnWeapon = false);

    void SetOrbitMode(CCSPlayerController* player, PlayerSkinState& state, bool enable);
    void RotateYaw(CCSPlayerController* player, PlayerSkinState& state, float deltaDeg);
    void TiltPitch(CCSPlayerController* player, PlayerSkinState& state, float deltaDeg);
    void AdjustZoom(CCSPlayerController* player, PlayerSkinState& state, float deltaDist);
    void SetFrontView(CCSPlayerController* player, PlayerSkinState& state);
    void SetBackView(CCSPlayerController* player, PlayerSkinState& state);
    void ResetCamera(CCSPlayerController* player, PlayerSkinState& state);
    void FlipSide(CCSPlayerController* player, PlayerSkinState& state);
    void ToggleViewMode(CCSPlayerController* player, PlayerSkinState& state);
    void TriggerInspect(CCSPlayerController* player, PlayerSkinState& state);

    bool IsPreviewEntity(const CEntityInstance* ent) const;
    bool IsPlayerDeadPreview(CCSPlayerController* player) const;

private:
    HookReturn<void> OnSetupMove(SetupMoveContext& ctx, bool post);
    HookReturn<std::int32_t> OnWeaponPickup(WeaponPickupContext& ctx, bool post);
    HookReturn<std::int64_t> OnTakeDamage(TakeDamageContext& ctx, bool post);

    StudioPreviewMode ResolveDesiredMode(CCSPlayerController* player, const PlayerSkinState& state) const;
    void DestroyPreviewEntities(int idx);
    void RestorePlayerCamera(CCSPlayerController* player);
    bool EnsureCameraEntity(CCSPlayerController* player, int idx);
    void RespawnShowcaseWeapon(CCSPlayerController* player, int idx, const PlayerSkinState& state);
    void PositionShowcaseAndCamera(CCSPlayerController* player, int idx, const PlayerSkinState& state);
    WeaponSkinConfig BuildActiveShowcaseConfig(const PlayerSkinState& state, uint16_t& outDefIndex, bool& outIsKnife) const;

    struct ActivePreview
    {
        bool active = false;
        uint32_t sessionGen = 0;
        StudioPreviewMode mode = StudioPreviewMode::None;
        bool orbitMode = false;
        bool hasLastCmdAngles = false;
        QAngle lastCmdAngles{};
        double orbitGraceEndTime = 0.0;

        CHandle<CBaseEntity> weaponEntity;
        CHandle<CBaseEntity> cameraEntity;
        int weaponEntIndex = -1;
        int cameraEntIndex = -1;

        Vector anchorEye{};
        QAngle anchorView{};
        float yaw = 0.0f;
        float pitch = 0.0f;
        float distance = 36.0f;
        float shiftX = 0.0f;
        bool flipped = false;
        uint16_t lastDefIndex = 0;
        std::string lastCustomModelId;
    };

    ConfigManager* m_config = nullptr;
    EconCatalog* m_catalog = nullptr;
    SkinApplier* m_applier = nullptr;
    StorageManager* m_storage = nullptr;
    DamageCloseCallback m_onDamageClose;
    OrbitExitCallback m_onOrbitExit;
    ModelAvailableFn m_isModelAvailable;
    bool m_spawningPreview = false;

    std::array<ActivePreview, 64> m_previews{};
    std::unordered_set<int> m_previewEntIndices;

    Source2ModHookId m_hSetupMove = 0;
    Source2ModHookId m_hWeaponPickup = 0;
    Source2ModHookId m_hTakeDamage = 0;
};

} // namespace s2m_weaponskins
