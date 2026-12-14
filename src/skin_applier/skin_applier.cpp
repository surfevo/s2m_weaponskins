#include "skin_applier.h"

#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModScheduler.h>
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
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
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

uint64_t NextRandomItemId()
{
    static thread_local std::mt19937_64 rng{ std::random_device{}() };
    // Ensure m_iItemIDHigh is always >= 0x10000 so the CS2 client treats this as a custom server item
    constexpr uint64_t kMinItemId = (0x10000ULL << 32) | 1ULL;
    std::uniform_int_distribution<uint64_t> dist(kMinItemId, static_cast<uint64_t>(std::numeric_limits<int64_t>::max()));
    return dist(rng);
}

float FloatFromUint32Bits(uint32_t bits)
{
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(float));
    return f;
}

bool EqualsIgnoreCase(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
    {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    }
    return true;
}

int NormalizeCsTeam(SharedTeams_t team)
{
    const int t = static_cast<int>(team);
    if (t == kTeamT || t == kTeamCT)
        return t;
    return kTeamT;
}

bool IsKnifeDef(uint16_t defIndex)
{
    return defIndex == 42 || defIndex == 59 || (defIndex >= 500 && defIndex < 5000);
}

std::string CurrentMapName()
{
    if (!g_pSource2ModMaps)
        return {};
    const char* m = g_pSource2ModMaps->GetCurrentMap();
    return m ? std::string(m) : std::string();
}

void ClearAttributeList(CAttributeList& list)
{
    if (const auto manip = list.m_Attributes.GetManipulator())
    {
        manip(SCHEMA_COLLECTION_MANIPULATOR_ACTION_SET_COUNT, &list.m_Attributes(), 0, 0);
    }
}

} // namespace

void SkinApplier::Initialize(ConfigManager* config,
                             EconCatalog* catalog,
                             StorageManager* storage,
                             PreviewCheckFn isPreviewEntity,
                             ModelAvailableFn isModelAvailable)
{
    m_config = config;
    m_catalog = catalog;
    m_storage = storage;
    m_isPreviewEntity = std::move(isPreviewEntity);
    m_isModelAvailable = std::move(isModelAvailable);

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
    m_regivingIndices.clear();
    m_defaultAgentModels.clear();
}

void SkinApplier::OnEntityCreated(CEntityInstance* pEntity)
{
    if (!pEntity || !pEntity->m_pEntity || !g_pSource2ModScheduler)
        return;

    const char* designer = pEntity->GetClassname();
    if (!designer || std::strncmp(designer, "weapon_", 7) != 0)
        return;

    if (m_isPreviewEntity && m_isPreviewEntity(pEntity))
        return;

    auto* weapon = reinterpret_cast<CBasePlayerWeapon*>(pEntity);
    const CHandle<CBasePlayerWeapon> hWeapon = weapon->GetHandle();
    g_pSource2ModScheduler->NextFrame([this, hWeapon]() {
        auto* w = hWeapon.Get();
        if (!w || !w->m_pEntity)
            return;

        if (m_isPreviewEntity && m_isPreviewEntity(w))
            return;

        const int entIdx = w->GetEntityIndex().Get();
        if (m_regivingIndices.erase(entIdx) > 0)
            return;

        CBaseEntity* ownerEnt = w->m_hOwnerEntity().Get();
        if (!ownerEnt)
            return;

        CCSPlayerPawn* pawn = ownerEnt->IsPlayerPawn();
        if (!pawn)
            return;

        CCSPlayerController* controller = pawn->GetController();
        if (!controller || controller->IsBot())
            return;

        ApplyForPlayerWeapon(controller, w);
    });
}

void SkinApplier::OnEntitySpawned(CEntityInstance* pEntity)
{
    (void)pEntity;
}

void SkinApplier::OnEntityDeleted(CEntityInstance* pEntity)
{
    if (!pEntity || !pEntity->m_pEntity)
        return;
    m_regivingIndices.erase(pEntity->GetEntityIndex().Get());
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

void SkinApplier::ApplyAttributesToEconEntity(CEconEntity* econ,
                                              uint32_t accountId,
                                              uint64_t steamId64,
                                              const WeaponSkinConfig& cfg,
                                              bool useLegacyModel)
{
    if (!econ)
        return;

    CEconItemView& item = econ->m_AttributeManager().m_Item();

    if (cfg.defIndex > 0)
    {
        item.m_iItemDefinitionIndex = cfg.defIndex;
        item.m_iItemDefinitionIndex.NetworkStateChanged();
    }

    const bool isKnife = IsKnifeDef(cfg.defIndex > 0 ? cfg.defIndex : item.m_iItemDefinitionIndex());
    const uint64_t itemId = NextRandomItemId();
    item.m_iItemID = itemId;
    item.m_iItemIDLow = static_cast<uint32_t>(itemId & 0xFFFFFFFFULL);
    item.m_iItemIDHigh = static_cast<uint32_t>(itemId >> 32);
    item.m_iAccountID = accountId;
    item.m_bInitialized = true;
    item.m_iEntityQuality = cfg.statTrakEnabled ? 9 : (isKnife ? 3 : 4);

    econ->m_OriginalOwnerXuidLow = static_cast<uint32_t>(steamId64 & 0xFFFFFFFFULL);
    econ->m_OriginalOwnerXuidHigh = static_cast<uint32_t>(steamId64 >> 32);

    // Clear existing dynamic/item attributes so cleared stickers/charms/StatTrak don't linger
    ClearAttributeList(item.m_AttributeList());
    ClearAttributeList(item.m_NetworkedDynamicAttributes());

    auto setAttr = [&](const char* name, float val) {
        item.m_AttributeList().SetOrAddAttributeValueByName(name, val);
        item.m_NetworkedDynamicAttributes().SetOrAddAttributeValueByName(name, val);
    };

    const float clampedWear = std::clamp(cfg.wear, 0.0001f, 1.0f);
    const int32_t clampedSeed = std::clamp(cfg.seed, 0, 1000);
    const int32_t validPaint = (cfg.paintKit > 0 && cfg.paintKit < 10000) ? cfg.paintKit : 0;
    if (validPaint > 0)
    {
        econ->m_nFallbackPaintKit = validPaint;
        econ->m_nFallbackSeed = clampedSeed;
        econ->m_flFallbackWear = clampedWear;
        econ->m_nFallbackStatTrak = cfg.statTrakEnabled ? std::max(0, cfg.statTrakKills) : -1;

        setAttr("set item texture prefab", static_cast<float>(validPaint));
        setAttr("set item texture seed", static_cast<float>(clampedSeed));
        setAttr("set item texture wear", clampedWear);
    }
    else
    {
        econ->m_nFallbackPaintKit = 0;
        econ->m_nFallbackSeed = 0;
        econ->m_flFallbackWear = 0.001f;
        econ->m_nFallbackStatTrak = cfg.statTrakEnabled ? std::max(0, cfg.statTrakKills) : -1;
    }

    if (cfg.statTrakEnabled)
    {
        const uint32_t kills = static_cast<uint32_t>(std::max(0, cfg.statTrakKills));
        setAttr("kill eater", FloatFromUint32Bits(kills));
        setAttr("kill eater score type", 0.0f);
    }

    std::snprintf(item.m_szCustomName(), 161, "%s", cfg.nameTag);

    for (int i = 0; i < 5; ++i)
    {
        const auto& st = cfg.stickers[i];
        if (st.id == 0) continue;

        char attr[64];
        std::snprintf(attr, sizeof(attr), "sticker slot %d id", i);
        setAttr(attr, FloatFromUint32Bits(st.id));

        if (std::fabs(st.offsetX) > 0.0001f || std::fabs(st.offsetY) > 0.0001f)
        {
            std::snprintf(attr, sizeof(attr), "sticker slot %d schema", i);
            setAttr(attr, FloatFromUint32Bits(0u));

            std::snprintf(attr, sizeof(attr), "sticker slot %d offset x", i);
            setAttr(attr, st.offsetX);

            std::snprintf(attr, sizeof(attr), "sticker slot %d offset y", i);
            setAttr(attr, st.offsetY);
        }

        std::snprintf(attr, sizeof(attr), "sticker slot %d wear", i);
        setAttr(attr, std::clamp(st.wear, 0.0f, 1.0f));

        std::snprintf(attr, sizeof(attr), "sticker slot %d scale", i);
        setAttr(attr, std::clamp(st.scale, 0.5f, 2.0f));

        std::snprintf(attr, sizeof(attr), "sticker slot %d rotation", i);
        setAttr(attr, st.rotation);
    }

    if (cfg.charm.id > 0)
    {
        setAttr("keychain slot 0 id", FloatFromUint32Bits(cfg.charm.id));
        setAttr("keychain slot 0 seed", FloatFromUint32Bits(std::max(1u, cfg.charm.seed)));
        setAttr("keychain slot 0 offset x", cfg.charm.offsetX);
        setAttr("keychain slot 0 offset y", cfg.charm.offsetY);
        setAttr("keychain slot 0 offset z", cfg.charm.offsetZ);
    }

    item.m_iItemID.NetworkStateChanged();
    item.m_iItemIDLow.NetworkStateChanged();
    item.m_iItemIDHigh.NetworkStateChanged();
    item.m_iAccountID.NetworkStateChanged();
    item.m_bInitialized.NetworkStateChanged();
    item.m_iEntityQuality.NetworkStateChanged();
    item.m_szCustomName.NetworkStateChanged();
    item.m_AttributeList.NetworkStateChanged();
    item.m_NetworkedDynamicAttributes.NetworkStateChanged();

    econ->m_OriginalOwnerXuidLow.NetworkStateChanged();
    econ->m_OriginalOwnerXuidHigh.NetworkStateChanged();
    econ->m_nFallbackPaintKit.NetworkStateChanged();
    econ->m_nFallbackSeed.NetworkStateChanged();
    econ->m_flFallbackWear.NetworkStateChanged();
    econ->m_nFallbackStatTrak.NetworkStateChanged();

    // Knives do not use the gun legacy UV bodygroup (setting body=1 breaks knife models when
    // applying legacy weapon paintkits like Asiimov onto a Karambit).
    if (!isKnife)
        econ->SetBodyGroupByName("body", (validPaint > 0 && useLegacyModel) ? 1 : 0);
}

bool SkinApplier::ApplyWeaponSkin(CCSPlayerController* player, CBasePlayerWeapon* weapon, const WeaponSkinConfig& cfg)
{
    if (!player || !weapon)
        return false;

    const uint64_t steamId = player->GetSteamID();
    const uint32_t accountId = AccountIdFromSteam64(steamId);
    const uint16_t effectiveDef = cfg.defIndex > 0 ? cfg.defIndex : weapon->m_AttributeManager().m_Item().m_iItemDefinitionIndex();
    bool useLegacy = false;
    if (cfg.paintKit > 0 && !IsKnifeDef(effectiveDef) && m_catalog)
    {
        if (const auto* pk = m_catalog->FindPaintKit(cfg.paintKit))
            useLegacy = pk->useLegacyModel;
    }

    ApplyAttributesToEconEntity(weapon, accountId, steamId, cfg, useLegacy);

    if (cfg.customModelId[0] != '\0' && m_catalog && m_config)
    {
        if (const auto* model = m_catalog->FindWorkshopModel(cfg.customModelId))
        {
            if (m_config->IsCategoryAllowedOnMap(CurrentMapName(), SkinCategory::WorkshopModels) &&
                m_config->HasCustomModelPermission(player, *model) &&
                (!m_isModelAvailable || m_isModelAvailable(model->modelPath)))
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
    const uint16_t defIndex = weapon->m_AttributeManager().m_Item().m_iItemDefinitionIndex();
    const int team = NormalizeCsTeam(player->GetTeam());

    if (IsKnifeDef(defIndex))
    {
        if (!m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Knives) ||
            state->categoryLocks[static_cast<size_t>(SkinCategory::Knives)] ||
            !m_config->HasCategoryPermission(player, SkinCategory::Knives))
        {
            return;
        }

        const auto& ex = state->ActiveProfile().ExtrasForTeam(team);
        if (ex.knifeDef != 0 || ex.knifePaint > 0 || ex.knifeStatTrak || ex.knifeNameTag[0] != '\0' || ex.customKnifeModelId[0] != '\0')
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

            if (ex.knifeDef > 0 && defIndex != ex.knifeDef && ex.knifeDef >= 500)
                weapon->AcceptInput("ChangeSubclass", nullptr, nullptr, std::to_string(ex.knifeDef).c_str());

            ApplyWeaponSkin(player, weapon, knifeCfg);
        }
        return;
    }

    if (!m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Weapons) ||
        state->categoryLocks[static_cast<size_t>(SkinCategory::Weapons)] ||
        !m_config->HasCategoryPermission(player, SkinCategory::Weapons))
    {
        return;
    }

    const WeaponSkinConfig* cfg = ResolveWeaponConfig(*state, team, defIndex);
    if (!cfg)
        return;

    WeaponSkinConfig filtered = *cfg;
    if (!m_config->HasCategoryPermission(player, SkinCategory::Stickers))
    {
        for (auto& st : filtered.stickers)
            st = {};
    }
    if (!m_config->HasCategoryPermission(player, SkinCategory::Charms))
        filtered.charm = {};
    if (!m_config->HasCategoryPermission(player, SkinCategory::StatTrak))
        filtered.statTrakEnabled = false;

    ApplyWeaponSkin(player, weapon, filtered);
}

bool SkinApplier::RegiveWeapon(CCSPlayerController* player, uint16_t targetDefIndex)
{
    if (!player || !m_catalog || targetDefIndex == 0)
        return false;

    if (IsKnifeDef(targetDefIndex))
    {
        ApplyKnife(player, false);
        return true;
    }

    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive())
        return false;

    auto* ws = pawn->m_pWeaponServices();
    auto* is = pawn->m_pItemServices();
    if (!ws || !is)
        return false;

    CBasePlayerWeapon* found = nullptr;
    auto& myWeapons = ws->m_hMyWeapons();
    for (int i = 0; i < myWeapons.Count(); ++i)
    {
        CBasePlayerWeapon* w = myWeapons[i].Get();
        if (!w) continue;
        if (w->m_AttributeManager().m_Item().m_iItemDefinitionIndex() == targetDefIndex)
        {
            found = w;
            break;
        }
    }
    if (!found)
        return false;

    std::string giveName;
    if (const auto* wDef = m_catalog->FindWeaponByDefIndex(targetDefIndex); wDef && !wDef->designerName.empty())
        giveName = wDef->designerName;
    else if (const char* cls = found->GetClassname(); cls && *cls)
        giveName = cls;
    if (giveName.empty())
        return false;

    const int32_t clip1 = found->m_iClip1();
    const int32_t reserve0 = found->m_pReserveAmmo() ? found->m_pReserveAmmo()[0] : 0;
    const bool wasActive = (ws->m_hActiveWeapon().Get() == found);

    ws->Destroy(found);
    CBasePlayerWeapon* newWeapon = is->GiveNamedItem(giveName.c_str());
    if (!newWeapon)
        return false;

    if (newWeapon->m_pEntity)
        m_regivingIndices.insert(newWeapon->GetEntityIndex().Get());

    newWeapon->m_iClip1 = clip1;
    newWeapon->m_iClip1.NetworkStateChanged();
    if (newWeapon->m_pReserveAmmo())
    {
        newWeapon->m_pReserveAmmo()[0] = reserve0;
        newWeapon->m_pReserveAmmo.NetworkStateChanged();
    }

    ApplyForPlayerWeapon(player, newWeapon);
    if (wasActive)
        ws->SelectItem(newWeapon);

    return true;
}

void SkinApplier::RefreshAllHeldWeapons(CCSPlayerController* player, bool forceRegive)
{
    if (!player) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    auto* ws = pawn->m_pWeaponServices();
    if (!ws) return;

    std::vector<uint16_t> defs;
    std::vector<CBasePlayerWeapon*> ptrs;
    auto& weapons = ws->m_hMyWeapons();
    for (int i = 0; i < weapons.Count(); ++i)
    {
        CBasePlayerWeapon* w = weapons[i].Get();
        if (!w) continue;
        const uint16_t def = w->m_AttributeManager().m_Item().m_iItemDefinitionIndex();
        if (IsKnifeDef(def)) continue;
        defs.push_back(def);
        ptrs.push_back(w);
    }

    if (forceRegive)
    {
        for (uint16_t def : defs)
            RegiveWeapon(player, def);
    }
    else
    {
        for (CBasePlayerWeapon* w : ptrs)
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
        if (IsKnifeDef(def))
        {
            existingKnife = w;
            break;
        }
    }
    if (!existingKnife)
        return;

    const int team = NormalizeCsTeam(player->GetTeam());
    const auto& ex = state->ActiveProfile().ExtrasForTeam(team);
    const uint16_t curDef = existingKnife->m_AttributeManager().m_Item().m_iItemDefinitionIndex();
    const bool hasCustom = (ex.knifeDef != 0 || ex.knifePaint > 0 || ex.knifeStatTrak || ex.knifeNameTag[0] != '\0' || ex.customKnifeModelId[0] != '\0');
    if (!hasCustom && (curDef == 42 || curDef == 59) && existingKnife->m_nFallbackPaintKit() == 0 &&
        existingKnife->m_nFallbackStatTrak() < 0 && existingKnife->m_AttributeManager().m_Item().m_szCustomName()[0] == '\0')
        return;

    const bool wasActive = (ws->m_hActiveWeapon().Get() == existingKnife);
    ws->Destroy(existingKnife);

    const char* baseKnifeName = (team == kTeamT) ? "weapon_knife_t" : "weapon_knife";
    CBasePlayerWeapon* newKnife = is->GiveNamedItem(baseKnifeName);
    if (!newKnife)
        return;

    if (newKnife->m_pEntity)
        m_regivingIndices.insert(newKnife->GetEntityIndex().Get());

    if (hasCustom)
        ApplyForPlayerWeapon(player, newKnife);

    if (wasActive || switchToKnife)
        ws->SelectItem(newKnife);
}

void SkinApplier::ApplyGloves(CCSPlayerController* player, bool forceReset)
{
    if (!player || !m_storage || !m_config) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    const uint64_t steamId = player->GetSteamID();
    auto* state = m_storage->GetPlayerState(steamId);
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
    const bool equipped = (ex.gloveDef > 0 && ex.glovePaint >= 10000);

    CEconItemView& gloves = pawn->m_EconGloves();
    if (!equipped && !forceReset && !gloves.m_bInitialized())
        return;

    ClearAttributeList(gloves.m_AttributeList());
    ClearAttributeList(gloves.m_NetworkedDynamicAttributes());

    if (equipped)
    {
        const uint64_t itemId = NextRandomItemId();
        gloves.m_iItemDefinitionIndex = ex.gloveDef;
        gloves.m_iItemID = itemId;
        gloves.m_iItemIDLow = static_cast<uint32_t>(itemId & 0xFFFFFFFFULL);
        gloves.m_iItemIDHigh = static_cast<uint32_t>(itemId >> 32);
        gloves.m_iAccountID = AccountIdFromSteam64(steamId);
        gloves.m_bInitialized = true;

        const float wear = std::clamp(ex.gloveWear, 0.0001f, 1.0f);
        auto setAttr = [&](const char* name, float val) {
            gloves.m_AttributeList().SetOrAddAttributeValueByName(name, val);
            gloves.m_NetworkedDynamicAttributes().SetOrAddAttributeValueByName(name, val);
        };
        setAttr("set item texture prefab", static_cast<float>(ex.glovePaint));
        setAttr("set item texture seed", static_cast<float>(ex.gloveSeed));
        setAttr("set item texture wear", wear);
    }
    else
    {
        gloves.m_iItemDefinitionIndex = 0;
        gloves.m_iItemID = 0;
        gloves.m_iItemIDLow = 0;
        gloves.m_iItemIDHigh = 0;
        gloves.m_iAccountID = 0;
        gloves.m_bInitialized = false;
    }

    gloves.m_iItemDefinitionIndex.NetworkStateChanged();
    gloves.m_iItemID.NetworkStateChanged();
    gloves.m_iItemIDLow.NetworkStateChanged();
    gloves.m_iItemIDHigh.NetworkStateChanged();
    gloves.m_iAccountID.NetworkStateChanged();
    gloves.m_bInitialized.NetworkStateChanged();
    gloves.m_AttributeList.NetworkStateChanged();
    gloves.m_NetworkedDynamicAttributes.NetworkStateChanged();

    pawn->m_nEconGlovesChanged = static_cast<uint8_t>(pawn->m_nEconGlovesChanged() + 1);
    pawn->m_nEconGlovesChanged.NetworkStateChanged();
    pawn->m_EconGloves.NetworkStateChanged();

    pawn->AcceptInput("SetBodygroup", nullptr, nullptr, "first_or_third_person,0");
    if (g_pSource2ModScheduler)
    {
        const CHandle<CCSPlayerPawn> hPawn = pawn->GetHandle();
        g_pSource2ModScheduler->AddTimer(0.2f, [hPawn]() {
            if (auto* p = hPawn.Get(); p && p->IsAlive())
                p->AcceptInput("SetBodygroup", nullptr, nullptr, "first_or_third_person,1");
        });
    }
}

std::string SkinApplier::FindRefreshAgentModel(std::string_view currentModel, std::string_view targetModel) const
{
    if (!m_catalog)
        return {};
    for (const auto& a : m_catalog->Agents())
    {
        if (a.modelPath.empty()) continue;
        if (EqualsIgnoreCase(a.modelPath, currentModel)) continue;
        if (EqualsIgnoreCase(a.modelPath, targetModel)) continue;
        if (m_isModelAvailable && !m_isModelAvailable(a.modelPath)) continue;
        return a.modelPath;
    }
    return {};
}

void SkinApplier::ApplyAgentAndPatches(CCSPlayerController* player)
{
    if (!player || !m_storage || !m_config) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    const uint64_t steamId = player->GetSteamID();
    auto* state = m_storage->GetPlayerState(steamId);
    if (!state) return;

    const std::string mapName = CurrentMapName();
    const int team = NormalizeCsTeam(player->GetTeam());
    const int teamIdx = (team == kTeamCT) ? 1 : 0;
    const auto& ex = state->ActiveProfile().ExtrasForTeam(team);

    const char* curModelRaw = pawn->GetModelName().String();
    const std::string currentModel = curModelRaw ? std::string(curModelRaw) : std::string();

    if (!currentModel.empty() && m_catalog && !m_catalog->FindAgentByModel(currentModel))
    {
        auto& defArr = m_defaultAgentModels[steamId];
        if (defArr[teamIdx].empty())
            defArr[teamIdx] = currentModel;
    }

    auto applyPatches = [&](CCSPlayerPawn* targetPawn) {
        if (!targetPawn) return;
        if (m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Patches) &&
            !state->categoryLocks[static_cast<size_t>(SkinCategory::Patches)] &&
            m_config->HasCategoryPermission(player, SkinCategory::Patches))
        {
            if (uint32_t* patchArr = targetPawn->m_vecPlayerPatchEconIndices())
            {
                for (int i = 0; i < 5; ++i)
                    patchArr[i] = ex.patches[i];
                targetPawn->m_vecPlayerPatchEconIndices.NetworkStateChanged();
            }
        }
    };

    if (m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Agents) &&
        !state->categoryLocks[static_cast<size_t>(SkinCategory::Agents)] &&
        m_config->HasCategoryPermission(player, SkinCategory::Agents))
    {
        std::string targetModel;
        if (ex.customAgentModelId[0] != '\0' && m_catalog)
        {
            if (const auto* cm = m_catalog->FindWorkshopModel(ex.customAgentModelId))
            {
                if (m_config->HasCustomModelPermission(player, *cm))
                    targetModel = cm->modelPath;
            }
        }
        else if (ex.agentModel[0] != '\0')
        {
            targetModel = EconCatalog::NormalizeAgentModelPath(ex.agentModel);
        }
        else if (auto itDef = m_defaultAgentModels.find(steamId); itDef != m_defaultAgentModels.end())
        {
            targetModel = itDef->second[teamIdx];
        }

        if (!targetModel.empty() && m_isModelAvailable && !m_isModelAvailable(targetModel))
        {
            std::string alt;
            if (targetModel.rfind("agents/models/", 0) == 0)
                alt = "characters/models/" + targetModel.substr(14);
            else if (targetModel.rfind("characters/models/", 0) == 0)
                alt = "agents/models/" + targetModel.substr(18);
            if (!alt.empty() && m_isModelAvailable(alt))
                targetModel = std::move(alt);
            else
                targetModel.clear();
        }

        if (!targetModel.empty() && !EqualsIgnoreCase(currentModel, targetModel))
        {
            const std::string refreshModel = FindRefreshAgentModel(currentModel, targetModel);
            if (!refreshModel.empty() && !currentModel.empty())
            {
                pawn->SetModel(refreshModel.c_str());
                pawn->SetModel(currentModel.c_str());
            }

            if (g_pSource2ModScheduler)
            {
                const CHandle<CCSPlayerPawn> hPawn = pawn->GetHandle();
                const CHandle<CCSPlayerController> hCtrl = player->GetHandle();
                g_pSource2ModScheduler->NextFrame([this, hPawn, hCtrl, targetModel, steamId]() {
                    auto* p = hPawn.Get();
                    auto* pc = hCtrl.Get();
                    if (!p || !p->IsAlive() || !pc) return;
                    if (!m_isModelAvailable || m_isModelAvailable(targetModel))
                        p->SetModel(targetModel.c_str());
                    if (auto* st = m_storage ? m_storage->GetPlayerState(steamId) : nullptr)
                    {
                        const int t = NormalizeCsTeam(pc->GetTeam());
                        const auto& ext = st->ActiveProfile().ExtrasForTeam(t);
                        if (uint32_t* patchArr = p->m_vecPlayerPatchEconIndices())
                        {
                            for (int i = 0; i < 5; ++i)
                                patchArr[i] = ext.patches[i];
                            p->m_vecPlayerPatchEconIndices.NetworkStateChanged();
                        }
                    }
                });
                return;
            }
            if (!m_isModelAvailable || m_isModelAvailable(targetModel))
                pawn->SetModel(targetModel.c_str());
        }
    }

    applyPatches(pawn);
}

void SkinApplier::ApplyMusicKitAndPin(CCSPlayerController* player)
{
    if (!player || !m_storage || !m_config) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;

    const std::string mapName = CurrentMapName();
    const int team = NormalizeCsTeam(player->GetTeam());
    const auto& ex = state->ActiveProfile().ExtrasForTeam(team);

    if (m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::MusicKits) &&
        !state->categoryLocks[static_cast<size_t>(SkinCategory::MusicKits)] &&
        m_config->HasCategoryPermission(player, SkinCategory::MusicKits))
    {
        player->m_iMusicKitID = static_cast<int32_t>(ex.musicKit);
        player->m_iMusicKitID.NetworkStateChanged();
        if (auto* inv = player->m_pInventoryServices())
        {
            inv->m_unMusicID = ex.musicKit;
            inv->m_unMusicID.NetworkStateChanged();
        }
    }

    if (m_config->IsCategoryAllowedOnMap(mapName, SkinCategory::Pins) &&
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
    RefreshAllHeldWeapons(player, false);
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
        const CHandle<CCSPlayerController> hPlayer = player->GetHandle();
        g_pSource2ModScheduler->NextFrame([this, hPlayer]() {
            if (auto* p = hPlayer.Get())
                ApplySpawnCosmetics(p);
        });
        g_pSource2ModScheduler->AddTimer(0.15f, [this, hPlayer]() {
            if (auto* p = hPlayer.Get())
            {
                ApplyGloves(p);
                ApplyAgentAndPatches(p);
            }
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
    auto* victim = reinterpret_cast<CCSPlayerController*>(event->GetPlayerController("userid"));
    if (!attacker || attacker->IsBot() || attacker == victim) return Action::Ignore;

    auto* state = m_storage->GetPlayerState(attacker->GetSteamID());
    if (!state) return Action::Ignore;

    const char* weaponName = event->GetString("weapon");
    if (!weaponName) return Action::Ignore;

    const int team = NormalizeCsTeam(attacker->GetTeam());
    if (std::strstr(weaponName, "knife") || std::strcmp(weaponName, "bayonet") == 0)
    {
        bool modifiedEvent = false;
        const auto& ex = state->ActiveProfile().ExtrasForTeam(team);
        if (ex.knifeDef > 0)
        {
            if (const auto* kDef = m_catalog->FindWeaponByDefIndex(ex.knifeDef))
            {
                std::string shortName = kDef->designerName;
                if (shortName.rfind("weapon_", 0) == 0)
                    shortName.erase(0, 7);
                event->SetString("weapon", shortName.c_str());
                modifiedEvent = true;
            }
        }
        if (ex.knifeStatTrak)
        {
            state->ActiveProfile().ExtrasForTeam(team).knifeStatTrakKills++;
            state->dirty = true;
            modifiedEvent = true;
        }
        if (modifiedEvent)
            return Action::Override;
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
