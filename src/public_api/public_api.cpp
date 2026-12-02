#include "public_api.h"

#include <source2mod/sdk/schema/classes/CCSPlayerController.h>

namespace s2m_weaponskins
{

void PublicApiImpl::Initialize(StorageManager* storage, SkinApplier* applier, UiController* ui)
{
    m_storage = storage;
    m_applier = applier;
    m_ui = ui;
}

bool PublicApiImpl::ApplyTemporaryWeaponSkin(CCSPlayerController* player, CBasePlayerWeapon* weapon, const WeaponSkinConfig& config)
{
    if (!m_applier) return false;
    return m_applier->ApplyWeaponSkin(player, weapon, config);
}

bool PublicApiImpl::SetWeaponOverride(CCSPlayerController* player, uint16_t defIndex, const WeaponSkinConfig& config)
{
    if (!player || !m_storage || defIndex == 0) return false;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return false;
    state->apiWeaponOverrides[defIndex] = config;
    if (m_applier) m_applier->RefreshAllHeldWeapons(player);
    return true;
}

bool PublicApiImpl::ClearWeaponOverride(CCSPlayerController* player, uint16_t defIndex)
{
    if (!player || !m_storage) return false;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return false;
    const bool erased = state->apiWeaponOverrides.erase(defIndex) > 0;
    if (erased && m_applier) m_applier->RefreshAllHeldWeapons(player);
    return erased;
}

void PublicApiImpl::LockCategoryForPlayer(CCSPlayerController* player, SkinCategory category, bool locked)
{
    if (!player || !m_storage || category >= SkinCategory::Count) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;
    state->categoryLocks[static_cast<size_t>(category)] = locked;
}

int PublicApiImpl::GetPlayerActiveProfileSlot(CCSPlayerController* player)
{
    if (!player || !m_storage) return 0;
    const auto* state = m_storage->GetPlayerState(player->GetSteamID());
    return state ? state->activeProfileSlot : 0;
}

bool PublicApiImpl::OpenStudioForPlayer(CCSPlayerController* player, SkinCategory initialCategory)
{
    if (!m_ui) return false;
    return m_ui->OpenStudio(player, initialCategory);
}

} // namespace s2m_weaponskins
