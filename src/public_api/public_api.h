#pragma once

#include "../../public/s2m_weaponskins_api.h"
#include "../skin_applier/skin_applier.h"
#include "../storage/storage_manager.h"
#include "../ui_controller/ui_controller.h"

namespace s2m_weaponskins
{

class PublicApiImpl final : public IWeaponSkinsAPI
{
public:
    void Initialize(StorageManager* storage, SkinApplier* applier, UiController* ui);

    bool ApplyTemporaryWeaponSkin(CCSPlayerController* player, CBasePlayerWeapon* weapon, const WeaponSkinConfig& config) override;
    bool SetWeaponOverride(CCSPlayerController* player, uint16_t defIndex, const WeaponSkinConfig& config) override;
    bool ClearWeaponOverride(CCSPlayerController* player, uint16_t defIndex) override;
    void LockCategoryForPlayer(CCSPlayerController* player, SkinCategory category, bool locked) override;
    int GetPlayerActiveProfileSlot(CCSPlayerController* player) override;
    bool OpenStudioForPlayer(CCSPlayerController* player, SkinCategory initialCategory) override;

private:
    StorageManager* m_storage = nullptr;
    SkinApplier* m_applier = nullptr;
    UiController* m_ui = nullptr;
};

} // namespace s2m_weaponskins
