#include "skin_applier.h"

#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/sdk/schema/classes/CAttributeContainer.h>
#include <source2mod/sdk/schema/classes/CAttributeList.h>
#include <source2mod/sdk/schema/classes/CBasePlayerWeapon.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController_InventoryServices.h>
#include <source2mod/sdk/schema/classes/CCSPlayerPawn.h>
#include <source2mod/sdk/schema/classes/CCSPlayer_ItemServices.h>
#include <source2mod/sdk/schema/classes/CCSPlayer_WeaponServices.h>
#include <source2mod/sdk/schema/classes/CCSWeaponBase.h>
#include <source2mod/sdk/schema/classes/CEconEntity.h>
#include <source2mod/sdk/schema/classes/CEconItemView.h>
#include <source2mod/sdk/schema/classes/CPlayerSprayDecal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

SOURCE2MOD_GLOBALVARS();

namespace s2m_weaponskins
{

namespace
{

uint32_t AccountIdFromSteam64(uint64_t steamId64)
{
    return static_cast<uint32_t>(steamId64 & 0xFFFFFFFFULL);
}

int NormalizeCsTeam(SharedTeams_t team)
{
    const int t = static_cast<int>(team);
    if (t == kTeamT || t == kTeamCT)
        return t;
    return kTeamT;
}

std::string CurrentMapName()
{
    if (!g_pSource2ModMaps)
        return {};
    const char* m = g_pSource2ModMaps->GetCurrentMap();
    return m ? std::string(m) : std::string();
}

} // namespace

void SkinApplier::Initialize(ConfigManager* config, EconCatalog* catalog, StorageManager* storage)
{
    m_config = config;
    m_catalog = catalog;
    m_storage = storage;

    if (g_pSource2ModEntities && !m_listenerAdded)
    {
        g_pSource2ModEntities->AddEntityListener(this);
        m_listenerAdded = true;
    }

    if (g_pSource2ModEvents)
    {
        m_hPlayerSpawn = g_pSource2ModEvents->HookGameEvent(
            "player_spawn",
            [this](IGameEvent* ev, bool post, bool& db) { return OnPlayerSpawnEvent(ev, post, db); },
            true);
        m_hRoundStart = g_pSource2ModEvents->HookGameEvent(
            "round_start",
            [this](IGameEvent* ev, bool post, bool& db) { return OnRoundStartEvent(ev, post, db); },
            false);
        m_hPlayerDeath = g_pSource2ModEvents->HookGameEvent(
            "player_death",
            [this](IGameEvent* ev, bool post, bool& db) { return OnPlayerDeathPre(ev, post, db); },
            false);
        m_hRoundMvp = g_pSource2ModEvents->HookGameEvent(
            "round_mvp",
            [this](IGameEvent* ev, bool post, bool& db) { return OnRoundMvpPre(ev, post, db); },
            false);
    }
}

void SkinApplier::Shutdown()
{
    if (g_pSource2ModEntities && m_listenerAdded)
    {
        g_pSource2ModEntities->RemoveEntityListener(this);
        m_listenerAdded = false;
    }
    if (g_pSource2ModEvents)
    {
        if (m_hPlayerSpawn) g_pSource2ModEvents->UnhookGameEvent(m_hPlayerSpawn);
        if (m_hRoundStart) g_pSource2ModEvents->UnhookGameEvent(m_hRoundStart);
        if (m_hPlayerDeath) g_pSource2ModEvents->UnhookGameEvent(m_hPlayerDeath);
        if (m_hRoundMvp) g_pSource2ModEvents->UnhookGameEvent(m_hRoundMvp);
    }
    m_hPlayerSpawn = m_hRoundStart = m_hPlayerDeath = m_hRoundMvp = 0;
}

void SkinApplier::OnEntityCreated(CEntityInstance* pEntity)
{
    // Zero-flicker: weapons are finalized right on spawn once owner handle is bound.
    (void)pEntity;
}

void SkinApplier::OnEntitySpawned(CEntityInstance* pEntity)
{
    if (!pEntity || !pEntity->m_pEntity)
        return;

    const char* designer = pEntity->GetClassname();
    if (!designer || std::strncmp(designer, "weapon_", 7) != 0)
        return;

    auto* weapon = reinterpret_cast<CBasePlayerWeapon*>(pEntity);
    CBaseEntity* ownerEnt = weapon->m_hOwnerEntity().Get();
    if (!ownerEnt)
        return;

    CCSPlayerPawn* pawn = ownerEnt->IsPlayerPawn();
    if (!pawn)
        return;

    CCSPlayerController* controller = pawn->GetController();
    if (!controller || controller->IsBot())
        return;

    ApplyForPlayerWeapon(controller, weapon);
}

void SkinApplier::OnEntityDeleted(CEntityInstance* pEntity)
{
    (void)pEntity;
}

const WeaponSkinConfig* SkinApplier::ResolveWeaponConfig(PlayerSkinState& state, int team, uint16_t defIndex) const
{
    if (auto itOv = state.apiWeaponOverrides.find(defIndex); itOv != state.apiWeaponOverrides.end())
        return &itOv->second;

    const auto& prof = state.ActiveProfile();
    const auto& map = prof.WeaponsForTeam(team);
    if (auto it = map.find(defIndex); it != map.end())
        return &it->second;

    return nullptr;
}

void SkinApplier::ApplyAttributesToEconEntity(CEconEntity* econ, uint32_t accountId, const WeaponSkinConfig& cfg)
{
    if (!econ)
        return;

    CEconItemView& item = econ->m_AttributeManager().m_Item();

    if (cfg.defIndex > 0)
        item.m_iItemDefinitionIndex = cfg.defIndex;

    item.m_iItemIDHigh = ~0u;
    item.m_iItemIDLow = static_cast<uint32_t>((cfg.defIndex << 16) ^ static_cast<uint32_t>(cfg.paintKit));
    item.m_iAccountID = accountId;
    item.m_bInitialized = true;

    econ->m_OriginalOwnerXuidLow = accountId;
    econ->m_OriginalOwnerXuidHigh = 0;

    if (cfg.paintKit > 0)
    {
        econ->m_nFallbackPaintKit = cfg.paintKit;
        econ->m_nFallbackSeed = cfg.seed;
        econ->m_flFallbackWear = std::clamp(cfg.wear, 0.0001f, 1.0f);
        econ->m_nFallbackStatTrak = cfg.statTrakEnabled ? cfg.statTrakKills : -1;

        item.m_AttributeList().SetOrAddAttributeValueByName("set item texture prefab", static_cast<float>(cfg.paintKit));
        item.m_AttributeList().SetOrAddAttributeValueByName("set item texture seed", static_cast<float>(cfg.seed));
        item.m_AttributeList().SetOrAddAttributeValueByName("set item texture wear", std::clamp(cfg.wear, 0.0001f, 1.0f));
    }

    if (cfg.statTrakEnabled)
    {
        item.m_iEntityQuality = 9;
        item.m_AttributeList().SetOrAddAttributeValueByName("kill eater", static_cast<float>(cfg.statTrakKills));
        item.m_AttributeList().SetOrAddAttributeValueByName("kill eater score type", 0.0f);
    }

    if (cfg.nameTag[0] != '\0')
    {
        std::snprintf(item.m_szCustomName(), 161, "%s", cfg.nameTag);
        item.m_szCustomName.NetworkStateChanged();
    }

    for (int i = 0; i < 5; ++i)
    {
        const auto& st = cfg.stickers[i];
        if (st.id == 0) continue;

        char attr[64];
        std::snprintf(attr, sizeof(attr), "sticker slot %d id", i);
        float idFloat = 0.0f;
        std::memcpy(&idFloat, &st.id, sizeof(uint32_t));
        item.m_AttributeList().SetOrAddAttributeValueByName(attr, idFloat);

        std::snprintf(attr, sizeof(attr), "sticker slot %d wear", i);
        item.m_AttributeList().SetOrAddAttributeValueByName(attr, std::clamp(st.wear, 0.0f, 1.0f));

        std::snprintf(attr, sizeof(attr), "sticker slot %d scale", i);
        item.m_AttributeList().SetOrAddAttributeValueByName(attr, std::clamp(st.scale, 0.5f, 2.0f));

        std::snprintf(attr, sizeof(attr), "sticker slot %d rotation", i);
        item.m_AttributeList().SetOrAddAttributeValueByName(attr, st.rotation);

        std::snprintf(attr, sizeof(attr), "sticker slot %d offset x", i);
        item.m_AttributeList().SetOrAddAttributeValueByName(attr, st.offsetX);

        std::snprintf(attr, sizeof(attr), "sticker slot %d offset y", i);
        item.m_AttributeList().SetOrAddAttributeValueByName(attr, st.offsetY);
    }

    if (cfg.charm.id > 0)
    {
        float charmIdFloat = 0.0f;
        std::memcpy(&charmIdFloat, &cfg.charm.id, sizeof(uint32_t));
        item.m_AttributeList().SetOrAddAttributeValueByName("keychain slot 0 id", charmIdFloat);
        item.m_AttributeList().SetOrAddAttributeValueByName("keychain slot 0 seed", static_cast<float>(cfg.charm.seed));
        item.m_AttributeList().SetOrAddAttributeValueByName("keychain slot 0 offset x", cfg.charm.offsetX);
        item.m_AttributeList().SetOrAddAttributeValueByName("keychain slot 0 offset y", cfg.charm.offsetY);
        item.m_AttributeList().SetOrAddAttributeValueByName("keychain slot 0 offset z", cfg.charm.offsetZ);
    }

    item.m_NetworkedDynamicAttributes.NetworkStateChanged();
    item.m_AttributeList.NetworkStateChanged();
}

bool SkinApplier::ApplyWeaponSkin(CCSPlayerController* player, CBasePlayerWeapon* weapon, const WeaponSkinConfig& cfg)
{
    if (!player || !weapon)
        return false;

    const uint64_t steamId = player->GetSteamID();
    const uint32_t accountId = AccountIdFromSteam64(steamId);
    ApplyAttributesToEconEntity(weapon, accountId, cfg);

    if (cfg.customModelId[0] != '\0' && m_catalog && m_config)
    {
        if (const auto* model = m_catalog->FindWorkshopModel(cfg.customModelId))
        {
            if (m_config->IsCategoryAllowedOnMap(CurrentMapName(), SkinCategory::WorkshopModels) &&
                m_config->HasCustomModelPermission(player, *model))
            {
                weapon->SetModel(model->modelPath.c_str());
            }
        }
    }

    return true;
}

void SkinApplier::ApplyForPlayerWeapon(CCSPlayerController* player, CBasePlayerWeapon* weapon)
{
    if (!player || !weapon || !m_storage || !m_config)
        return;

    const uint64_t steamId = player->GetSteamID();
    if (steamId == 0) return;

    auto* state = m_storage->GetPlayerState(steamId);
    if (!state) return;

    const std::string mapName = CurrentMapName();
    if (!m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Weapons) ||
        state->categoryLocks[static_cast<size_t>(SkinCategory::Weapons)] ||
        !m_config->HasCategoryPermission(player, SkinCategory::Weapons))
    {
        return;
    }

    const uint16_t defIndex = weapon->m_AttributeManager().m_Item().m_iItemDefinitionIndex();
    const int team = NormalizeCsTeam(player->GetTeam());

    // Check if this is a knife (defIndex == 42 / 59 / 500..526)
    const bool isKnife = (defIndex == 42 || defIndex == 59 || (defIndex >= 500 && defIndex <= 530));
    if (isKnife)
    {
        if (!m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Knives) ||
            state->categoryLocks[static_cast<size_t>(SkinCategory::Knives)] ||
            !m_config->HasCategoryPermission(player, SkinCategory::Knives))
        {
            return;
        }

        const auto& ex = state->ActiveProfile().ExtrasForTeam(team);
        if (ex.knifeDef != 0 || ex.knifePaint > 0 || ex.customKnifeModelId[0] != '\0')
        {
            WeaponSkinConfig knifeCfg;
            knifeCfg.defIndex = ex.knifeDef > 0 ? ex.knifeDef : defIndex;
            knifeCfg.paintKit = ex.knifePaint;
            knifeCfg.seed = ex.knifeSeed;
            knifeCfg.wear = ex.knifeWear;
            knifeCfg.statTrakEnabled = ex.knifeStatTrak && m_config->HasCategoryPermission(player, SkinCategory::StatTrak);
            knifeCfg.statTrakKills = ex.knifeStatTrakKills;
            std::snprintf(knifeCfg.nameTag, sizeof(knifeCfg.nameTag), "%s", ex.knifeNameTag);
            std::snprintf(knifeCfg.customModelId, sizeof(knifeCfg.customModelId), "%s", ex.customKnifeModelId);
            ApplyWeaponSkin(player, weapon, knifeCfg);
        }
        return;
    }

    const WeaponSkinConfig* cfg = ResolveWeaponConfig(*state, team, defIndex);
    if (!cfg)
        return;

    WeaponSkinConfig filtered = *cfg;
    if (!m_config->HasCategoryPermission(player, SkinCategory::Stickers))
        std::memset(filtered.stickers, 0, sizeof(filtered.stickers));
    if (!m_config->HasCategoryPermission(player, SkinCategory::Charms))
        filtered.charm = {};
    if (!m_config->HasCategoryPermission(player, SkinCategory::StatTrak))
        filtered.statTrakEnabled = false;

    ApplyWeaponSkin(player, weapon, filtered);
}

void SkinApplier::RefreshAllHeldWeapons(CCSPlayerController* player)
{
    if (!player) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    auto* ws = pawn->m_pWeaponServices();
    if (!ws) return;

    auto& weapons = ws->m_hMyWeapons();
    for (int i = 0; i < weapons.Count(); ++i)
    {
        CBasePlayerWeapon* w = weapons[i].Get();
        if (w)
            ApplyForPlayerWeapon(player, w);
    }
}

void SkinApplier::ApplyKnife(CCSPlayerController* player, bool switchToKnife)
{
    if (!player || !m_storage || !m_config) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    const uint64_t steamId = player->GetSteamID();
    auto* state = m_storage->GetPlayerState(steamId);
    if (!state) return;

    const std::string mapName = CurrentMapName();
    if (!m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Knives) ||
        state->categoryLocks[static_cast<size_t>(SkinCategory::Knives)] ||
        !m_config->HasCategoryPermission(player, SkinCategory::Knives))
    {
        return;
    }

    const int team = NormalizeCsTeam(player->GetTeam());
    const auto& ex = state->ActiveProfile().ExtrasForTeam(team);
    if (ex.knifeDef == 0 && ex.knifePaint == 0 && ex.customKnifeModelId[0] == '\0')
        return;

    auto* ws = pawn->m_pWeaponServices();
    auto* is = pawn->m_pItemServices();
    if (!ws || !is) return;

    CBasePlayerWeapon* existingKnife = nullptr;
    auto& myWeapons = ws->m_hMyWeapons();
    for (int i = 0; i < myWeapons.Count(); ++i)
    {
        CBasePlayerWeapon* w = myWeapons[i].Get();
        if (!w) continue;
        const uint16_t def = w->m_AttributeManager().m_Item().m_iItemDefinitionIndex();
        if (def == 42 || def == 59 || (def >= 500 && def <= 530))
        {
            existingKnife = w;
            break;
        }
    }

    if (ex.knifeDef > 0 && existingKnife && m_catalog)
    {
        if (const auto* kDef = m_catalog->FindWeaponByDefIndex(ex.knifeDef))
        {
            if (existingKnife->m_AttributeManager().m_Item().m_iItemDefinitionIndex() != ex.knifeDef)
            {
                ws->DropWeapon(existingKnife);
                existingKnife->Remove();
                CBasePlayerWeapon* newKnife = is->GiveNamedItem(kDef->designerName.c_str());
                if (newKnife)
                {
                    ApplyForPlayerWeapon(player, newKnife);
                    if (switchToKnife)
                        ws->SelectItem(newKnife);
                }
                return;
            }
        }
    }

    if (existingKnife)
    {
        ApplyForPlayerWeapon(player, existingKnife);
        if (switchToKnife)
            ws->SelectItem(existingKnife);
    }
}

void SkinApplier::ApplyGloves(CCSPlayerController* player)
{
    if (!player || !m_storage || !m_config) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;

    const std::string mapName = CurrentMapName();
    if (!m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Gloves) ||
        state->categoryLocks[static_cast<size_t>(SkinCategory::Gloves)] ||
        !m_config->HasCategoryPermission(player, SkinCategory::Gloves))
    {
        return;
    }

    const int team = NormalizeCsTeam(player->GetTeam());
    const auto& ex = state->ActiveProfile().ExtrasForTeam(team);
    if (ex.gloveDef == 0 || ex.glovePaint == 0)
        return;

    CEconItemView& gloves = pawn->m_EconGloves();
    gloves.m_iItemDefinitionIndex = ex.gloveDef;
    gloves.m_iItemIDHigh = ~0u;
    gloves.m_iItemIDLow = static_cast<uint32_t>((ex.gloveDef << 16) ^ static_cast<uint32_t>(ex.glovePaint));
    gloves.m_iAccountID = AccountIdFromSteam64(player->GetSteamID());
    gloves.m_bInitialized = true;

    gloves.m_AttributeList().SetOrAddAttributeValueByName("set item texture prefab", static_cast<float>(ex.glovePaint));
    gloves.m_AttributeList().SetOrAddAttributeValueByName("set item texture seed", static_cast<float>(ex.gloveSeed));
    gloves.m_AttributeList().SetOrAddAttributeValueByName("set item texture wear", std::clamp(ex.gloveWear, 0.0001f, 1.0f));

    pawn->m_nEconGlovesChanged = static_cast<uint8_t>(pawn->m_nEconGlovesChanged() + 1);
    pawn->m_EconGloves.NetworkStateChanged();
}

void SkinApplier::ApplyAgentAndPatches(CCSPlayerController* player)
{
    if (!player || !m_storage || !m_config) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;

    const std::string mapName = CurrentMapName();
    const int team = NormalizeCsTeam(player->GetTeam());
    const auto& ex = state->ActiveProfile().ExtrasForTeam(team);

    if (m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Agents) &&
        !state->categoryLocks[static_cast<size_t>(SkinCategory::Agents)] &&
        m_config->HasCategoryPermission(player, SkinCategory::Agents))
    {
        // Note: if player enabled !agents hide for themselves, also keep clean local consistency
        if (ex.customAgentModelId[0] != '\0' && m_catalog)
        {
            if (const auto* cm = m_catalog->FindWorkshopModel(ex.customAgentModelId))
            {
                if (m_config->HasCustomModelPermission(player, *cm))
                    pawn->SetModel(cm->modelPath.c_str());
            }
        }
        else if (ex.agentModel[0] != '\0')
        {
            pawn->SetModel(ex.agentModel);
        }
    }

    if (m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Patches) &&
        !state->categoryLocks[static_cast<size_t>(SkinCategory::Patches)] &&
        m_config->HasCategoryPermission(player, SkinCategory::Patches))
    {
        uint32_t* patchArr = pawn->m_vecPlayerPatchEconIndices();
        if (patchArr)
        {
            for (int i = 0; i < 5; ++i)
                patchArr[i] = ex.patches[i];
            pawn->m_vecPlayerPatchEconIndices.NetworkStateChanged();
        }
    }
}

void SkinApplier::ApplyMusicKitAndPin(CCSPlayerController* player)
{
    if (!player || !m_storage || !m_config) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;

    const std::string mapName = CurrentMapName();
    const int team = NormalizeCsTeam(player->GetTeam());
    const auto& ex = state->ActiveProfile().ExtrasForTeam(team);

    if (ex.musicKit > 0 &&
        m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::MusicKits) &&
        !state->categoryLocks[static_cast<size_t>(SkinCategory::MusicKits)] &&
        m_config->HasCategoryPermission(player, SkinCategory::MusicKits))
    {
        player->m_iMusicKitID = static_cast<int32_t>(ex.musicKit);
        if (auto* inv = player->m_pInventoryServices())
            inv->m_unMusicID = ex.musicKit;
    }

    if (ex.pinId > 0 &&
        m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Pins) &&
        !state->categoryLocks[static_cast<size_t>(SkinCategory::Pins)] &&
        m_config->HasCategoryPermission(player, SkinCategory::Pins))
    {
        if (auto* inv = player->m_pInventoryServices())
        {
            if (MedalRank_t* rank = inv->m_rank())
            {
                rank[5] = static_cast<MedalRank_t>(ex.pinId);
                inv->m_rank.NetworkStateChanged();
            }
        }
    }
}

bool SkinApplier::SpawnGraffiti(CCSPlayerController* player)
{
    if (!player || !m_storage || !m_config || !g_pSource2ModTrace)
        return false;

    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return false;

    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return false;

    const std::string mapName = CurrentMapName();
    if (!m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Graffiti) ||
        state->categoryLocks[static_cast<size_t>(SkinCategory::Graffiti)] ||
        !m_config->HasCategoryPermission(player, SkinCategory::Graffiti))
    {
        return false;
    }

    const int team = NormalizeCsTeam(player->GetTeam());
    const auto& ex = state->ActiveProfile().ExtrasForTeam(team);
    if (ex.graffitiId == 0) return false;

    const Vector eye = pawn->GetEyePosition();
    const QAngle ang = pawn->GetEyeAngles();
    const float pitch = ang.x * (3.14159265f / 180.0f);
    const float yaw = ang.y * (3.14159265f / 180.0f);
    const Vector fwd(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), -std::sin(pitch));
    const Vector endPos = eye + fwd * 128.0f;

    auto* decal = CPlayerSprayDecal::New("player_spray_decal", false);
    if (!decal) return false;

    decal->m_nUniqueID = static_cast<int32_t>(ex.graffitiId);
    decal->m_unAccountID = AccountIdFromSteam64(player->GetSteamID());
    decal->m_nTintID = static_cast<int32_t>(ex.graffitiTint);
    decal->m_vecStart = eye;
    decal->m_vecEndPos = endPos;
    decal->m_vecNormal = Vector(-fwd.x, -fwd.y, -fwd.z);
    decal->m_nPlayer = player->GetSlot();
    decal->Teleport(&endPos, &ang, nullptr);
    decal->DispatchSpawn();
    return true;
}

void SkinApplier::TriggerHeldInspect(CCSPlayerController* player)
{
    if (!player) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    auto* ws = pawn->m_pWeaponServices();
    if (!ws) return;

    auto* active = ws->m_hActiveWeapon().Get();
    if (!active) return;

    auto* csWeapon = reinterpret_cast<CCSWeaponBase*>(active);
    csWeapon->m_bInspectPending = true;
}

void SkinApplier::ApplySpawnCosmetics(CCSPlayerController* player)
{
    if (!player || player->IsBot()) return;
    ApplyMusicKitAndPin(player);
    ApplyAgentAndPatches(player);
    ApplyGloves(player);
    ApplyKnife(player, false);
    RefreshAllHeldWeapons(player);
}

void SkinApplier::RunRoundStartShuffle()
{
    if (!m_storage || !m_catalog)
        return;

    static std::mt19937 rng{ std::random_device{}() };
    for (const auto& [steamId, stPtr] : m_storage->AllStates())
    {
        if (!stPtr || !stPtr->shuffleEnabled || stPtr->favorites.empty())
            continue;

        std::vector<const FavoriteEntry*> weaponFavs;
        std::vector<const FavoriteEntry*> knifeFavs;
        for (const auto& f : stPtr->favorites)
        {
            if (f.itemType == "weapon") weaponFavs.push_back(&f);
            else if (f.itemType == "knife") knifeFavs.push_back(&f);
        }

        if (!weaponFavs.empty())
        {
            std::uniform_int_distribution<size_t> dist(0, weaponFavs.size() - 1);
            const auto* pick = weaponFavs[dist(rng)];
            const auto colon = pick->itemKey.find(':');
            if (colon != std::string::npos)
            {
                const uint16_t def = static_cast<uint16_t>(std::atoi(pick->itemKey.substr(0, colon).c_str()));
                const int32_t paint = std::atoi(pick->itemKey.substr(colon + 1).c_str());
                if (def > 0 && paint > 0)
                {
                    stPtr->ActiveProfile().weaponsT[def].defIndex = def;
                    stPtr->ActiveProfile().weaponsT[def].paintKit = paint;
                    stPtr->ActiveProfile().weaponsCT[def].defIndex = def;
                    stPtr->ActiveProfile().weaponsCT[def].paintKit = paint;
                }
            }
        }

        if (!knifeFavs.empty())
        {
            std::uniform_int_distribution<size_t> dist(0, knifeFavs.size() - 1);
            const auto* pick = knifeFavs[dist(rng)];
            const auto colon = pick->itemKey.find(':');
            if (colon != std::string::npos)
            {
                const uint16_t def = static_cast<uint16_t>(std::atoi(pick->itemKey.substr(0, colon).c_str()));
                const int32_t paint = std::atoi(pick->itemKey.substr(colon + 1).c_str());
                if (def > 0)
                {
                    stPtr->ActiveProfile().extrasT.knifeDef = def;
                    stPtr->ActiveProfile().extrasT.knifePaint = paint;
                    stPtr->ActiveProfile().extrasCT.knifeDef = def;
                    stPtr->ActiveProfile().extrasCT.knifePaint = paint;
                }
            }
        }
    }
}

Action SkinApplier::OnPlayerSpawnEvent(IGameEvent* event, bool post, bool& dontBroadcast)
{
    (void)post;
    (void)dontBroadcast;
    if (!event) return Action::Ignore;

    CCSPlayerController* player = reinterpret_cast<CCSPlayerController*>(event->GetPlayerController("userid"));
    if (!player || player->IsBot()) return Action::Ignore;

    if (g_pSource2ModScheduler)
    {
        CHandle<CCSPlayerController> hPlayer = player->GetHandle();
        g_pSource2ModScheduler->NextFrame([this, hPlayer]() {
            if (auto* p = hPlayer.Get())
                ApplySpawnCosmetics(p);
        });
    }
    return Action::Ignore;
}

Action SkinApplier::OnRoundStartEvent(IGameEvent* event, bool post, bool& dontBroadcast)
{
    (void)event;
    (void)post;
    (void)dontBroadcast;
    RunRoundStartShuffle();
    return Action::Ignore;
}

Action SkinApplier::OnPlayerDeathPre(IGameEvent* event, bool post, bool& dontBroadcast)
{
    (void)post;
    (void)dontBroadcast;
    if (!event || !m_storage || !m_catalog) return Action::Ignore;

    auto* attacker = reinterpret_cast<CCSPlayerController*>(event->GetPlayerController("attacker"));
    if (!attacker || attacker->IsBot()) return Action::Ignore;

    auto* state = m_storage->GetPlayerState(attacker->GetSteamID());
    if (!state) return Action::Ignore;

    const char* weaponName = event->GetString("weapon");
    if (!weaponName) return Action::Ignore;

    const int team = NormalizeCsTeam(attacker->GetTeam());
    // Rewrite killfeed icon when killed with knife
    if (std::strstr(weaponName, "knife") || std::strcmp(weaponName, "bayonet") == 0)
    {
        const auto& ex = state->ActiveProfile().ExtrasForTeam(team);
        if (ex.knifeDef > 0)
        {
            if (const auto* kDef = m_catalog->FindWeaponByDefIndex(ex.knifeDef))
            {
                std::string shortName = kDef->designerName;
                if (shortName.rfind("weapon_", 0) == 0)
                    shortName.erase(0, 7);
                event->SetString("weapon", shortName.c_str());
            }
        }
        if (ex.knifeStatTrak)
        {
            state->ActiveProfile().ExtrasForTeam(team).knifeStatTrakKills++;
            state->dirty = true;
            return Action::Override;
        }
    }
    else
    {
        std::string fullName = std::string("weapon_") + weaponName;
        if (const auto* wDef = m_catalog->FindWeaponByDesignerName(fullName))
        {
            auto& wMap = state->ActiveProfile().WeaponsForTeam(team);
            if (auto it = wMap.find(wDef->defIndex); it != wMap.end() && it->second.statTrakEnabled)
            {
                it->second.statTrakKills++;
                state->dirty = true;
            }
        }
    }

    return Action::Ignore;
}

Action SkinApplier::OnRoundMvpPre(IGameEvent* event, bool post, bool& dontBroadcast)
{
    (void)post;
    (void)dontBroadcast;
    if (!event || !m_storage || !m_config) return Action::Ignore;

    auto* player = reinterpret_cast<CCSPlayerController*>(event->GetPlayerController("userid"));
    if (!player || player->IsBot()) return Action::Ignore;

    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return Action::Ignore;

    const int team = NormalizeCsTeam(player->GetTeam());
    const uint16_t musicKit = state->ActiveProfile().ExtrasForTeam(team).musicKit;
    if (musicKit > 0 &&
        m_config->IsCategoryAllowedOnMap(CurrentMapName(), SkinCategory::MusicKits) &&
        m_config->HasCategoryPermission(player, SkinCategory::MusicKits))
    {
        event->SetInt("musickitid", static_cast<int>(musicKit));
        return Action::Override;
    }

    return Action::Ignore;
}

} // namespace s2m_weaponskins
