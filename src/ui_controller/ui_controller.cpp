#include "ui_controller.h"

#include "../inspect_codec/inspect_codec.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModTransmit.h>
#include <source2mod/sdk/schema/classes/CAttributeContainer.h>
#include <source2mod/sdk/schema/classes/CBasePlayerWeapon.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>
#include <source2mod/sdk/schema/classes/CCSPlayerPawn.h>
#include <source2mod/sdk/schema/classes/CCSPlayer_WeaponServices.h>
#include <source2mod/sdk/schema/classes/CEconItemView.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

SOURCE2MOD_GLOBALVARS();

namespace s2m_weaponskins
{

namespace
{

constexpr int kCardsPerPage = 12;
constexpr int kHudClassRecycleThreshold = 760;

std::string ToLowerAscii(std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool ContainsCaseInsensitive(std::string_view haystack, std::string_view needleLower)
{
    if (needleLower.empty()) return true;
    const std::string h = ToLowerAscii(haystack);
    return h.find(needleLower) != std::string::npos;
}

const char* RarityCssClass(EconRarity r)
{
    switch (r)
    {
        case EconRarity::Common:
        case EconRarity::Uncommon: return "r-common";
        case EconRarity::Ancient: return "r-covert";
        case EconRarity::Legendary: return "r-classified";
        case EconRarity::Mythical: return "r-restricted";
        case EconRarity::Immortal: return "r-gold";
        default: return "r-milspec";
    }
}

const char* WearTierLabel(float f)
{
    if (f < 0.07f) return "FN";
    if (f < 0.15f) return "MW";
    if (f < 0.38f) return "FT";
    if (f < 0.45f) return "WW";
    return "BS";
}

bool IsKnifeDef(uint16_t def)
{
    return def == 42 || def == 59 || (def >= 500 && def < 5000);
}

uint16_t GetHeldWeaponDefIndex(CCSPlayerController* player)
{
    if (!player) return 0;
    auto* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return 0;
    auto* ws = pawn->m_pWeaponServices();
    if (!ws) return 0;
    auto* w = ws->m_hActiveWeapon().Get();
    if (!w) return 0;
    return w->m_AttributeManager().m_Item().m_iItemDefinitionIndex();
}

bool IsFavorite(const PlayerSkinState& st, const std::string& type, const std::string& key)
{
    for (const auto& f : st.favorites)
    {
        if (f.itemType == type && f.itemKey == key)
            return true;
    }
    return false;
}

void ToggleFavorite(PlayerSkinState& st, const std::string& type, const std::string& key)
{
    for (auto it = st.favorites.begin(); it != st.favorites.end(); ++it)
    {
        if (it->itemType == type && it->itemKey == key)
        {
            st.favorites.erase(it);
            st.dirty = true;
            return;
        }
    }
    st.favorites.push_back({ type, key });
    st.dirty = true;
}

} // namespace

void UiController::Initialize(ConfigManager* config,
                              EconCatalog* catalog,
                              StorageManager* storage,
                              SkinApplier* applier,
                              Studio3D* studio)
{
    m_config = config;
    m_catalog = catalog;
    m_storage = storage;
    m_applier = applier;
    m_studio = studio;

    RegisterCommands();

    if (g_pSource2ModHooks)
    {
        m_hChatHook = g_pSource2ModHooks->Hook(
            HookPoint::PlayerChat, HookTarget::All(),
            [this](PlayerChatContext& ctx, bool post) { return OnPlayerChat(ctx, post); },
            false);
    }
}

void UiController::Shutdown()
{
    if (g_pSource2ModHooks && m_hChatHook)
    {
        g_pSource2ModHooks->Unhook(m_hChatHook);
        m_hChatHook = 0;
    }
    for (int i = 0; i < 64; ++i)
        DestroyPlayerHud(i);
    m_activeHtmlMenus.clear();
}

void UiController::OnAllPluginsLoaded()
{
    if (!g_pSource2ModAPI) return;
    int ret = SOURCE2MOD_IFACE_FAILED;
    GET_SOURCE2MOD_IFACE(m_customHudMgr, ICustomhudManager, CUSTOMHUD_MANAGER_INTERFACE_VERSION, ret, &m_customHudMgrPluginId);
    if (ret != SOURCE2MOD_IFACE_OK)
        m_customHudMgr = nullptr;
}

void UiController::OnPluginUnload(PluginId id)
{
    if (id != 0 && id == m_customHudMgrPluginId)
    {
        m_customHudMgr = nullptr;
        m_customHudMgrPluginId = 0;
    }
}

void UiController::OnLevelInit()
{
    for (auto& slot : m_playerHuds)
        slot = {};
}

void UiController::OnLevelShutdown()
{
    for (int i = 0; i < 64; ++i)
        DestroyPlayerHud(i);
}

void UiController::OnClientDisconnect(CPlayerSlot slot)
{
    DestroyPlayerHud(slot.Get());
}

bool UiController::IsCatalogWeaponDef(uint16_t defIndex) const
{
    return defIndex > 0 && !IsKnifeDef(defIndex) && m_catalog != nullptr &&
           m_catalog->FindWeaponByDefIndex(defIndex) != nullptr;
}

void UiController::DestroyPlayerHud(int slotIdx)
{
    if (slotIdx < 0 || slotIdx >= 64) return;
    auto& hs = m_playerHuds[slotIdx];
    if (auto* lay = hs.layout.Get())
    {
        SetHudClass(hs, lay, "studio_root", "show", false);
        if (auto* p = CCSPlayerController::FromSlot(slotIdx))
            lay->SetInputCaptureEnabled(false, p);
        lay->UnhookClicks();
        lay->Remove();
    }
    hs = {};
}

CCSCustomHudLayout* UiController::EnsurePlayerHud(CCSPlayerController* player)
{
    if (!player || !g_pSource2ModEntities || !g_pSource2ModEntities->GetGameRules() || !g_pSource2ModTransmit)
        return nullptr;

    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return nullptr;

    auto& hs = m_playerHuds[idx];
    if (auto* existing = hs.layout.Get())
    {
        if (existing->m_vecClassNames().Count() < kHudClassRecycleThreshold)
            return existing;
        // Recycle before hitting Panorama's ~860 interned class cap
        SetHudClass(hs, existing, "studio_root", "show", false);
        existing->SetInputCaptureEnabled(false, player);
        existing->UnhookClicks();
        existing->Remove();
        hs = {};
    }

    const char* layoutName = m_config ? m_config->Config().studio.layoutName.c_str() : "s2m_weaponskins/studio";
    char targetName[64];
    std::snprintf(targetName, sizeof(targetName), "s2m_ws_studio_%d", idx);
    CCSCustomHudLayout* lay = CCSCustomHudLayout::Create(layoutName, targetName);
    if (!lay)
        return nullptr;

    lay->HookClick([this](CCSPlayerController* p, CCSCustomHudLayout*, const char* panelId) {
        HandleHudClick(p, panelId);
    });
    g_pSource2ModTransmit->HookEntity(lay, false);
    g_pSource2ModTransmit->SetVisible(lay, player->GetPlayerSlot(), true);

    hs.layout = lay->GetHandle();
    SetHudClass(hs, lay, "studio_root", "show", false);
    return lay;
}

void UiController::SetHudClass(PlayerHudSlot& hs, CCSCustomHudLayout* lay, const char* panelId, const char* cls, bool hasClass)
{
    if (!lay || !panelId || !cls || !*cls)
        return;

    std::string key;
    key.reserve(std::strlen(panelId) + 1 + std::strlen(cls));
    key.append(panelId);
    key.push_back('|');
    key.append(cls);

    if (auto it = hs.classCache.find(key); it != hs.classCache.end() && it->second == hasClass)
        return;

    lay->SetHasClass(panelId, cls, hasClass, nullptr);
    hs.classCache[std::move(key)] = hasClass;
}

void UiController::SetHudVar(PlayerHudSlot& hs, CCSCustomHudLayout* lay, const char* panelId, const char* varName, const char* value)
{
    if (!lay || !panelId || !varName)
        return;

    const char* safeVal = value ? value : "";
    std::string key;
    key.reserve(std::strlen(panelId) + 1 + std::strlen(varName));
    key.append(panelId);
    key.push_back('|');
    key.append(varName);

    if (auto it = hs.varCache.find(key); it != hs.varCache.end() && it->second == safeVal)
        return;

    lay->SetDialogVariableString(panelId, varName, safeVal, nullptr);
    hs.varCache[std::move(key)] = safeVal;
}

void UiController::ApplyIconClass(PlayerHudSlot& hs,
                                    CCSCustomHudLayout* lay,
                                    const char* panelId,
                                    std::string& lastCls,
                                    const std::string& nextCls)
{
    if (!lay || lastCls == nextCls)
        return;
    if (!lastCls.empty())
        SetHudClass(hs, lay, panelId, lastCls.c_str(), false);
    if (!nextCls.empty())
        SetHudClass(hs, lay, panelId, nextCls.c_str(), true);
    lastCls = nextCls;
}

void UiController::NotifyToast(CCSPlayerController* player, HudToastStyle style, const char* title, const char* text)
{
    if (!player) return;
    if (m_customHudMgr && m_customHudMgr->IsAvailable())
    {
        m_customHudMgr->ShowToast(player->GetPlayerSlot(), style, title, text, 3.0f);
        return;
    }
    char msg[256];
    std::snprintf(msg, sizeof(msg), "[S2M Skins] %s: %s", title ? title : "", text ? text : "");
    player->PrintToChat(msg);
}

bool UiController::OpenStudio(CCSPlayerController* player, SkinCategory cat)
{
    if (!player || player->IsBot() || !m_storage || !m_config)
        return false;

    const uint64_t steamId = player->GetSteamID();
    if (steamId == 0) return false;

    auto& state = m_storage->GetOrCreatePlayerState(steamId, player->GetSlot(), m_config->Config().studio.defaultUiMode);
    if (state.preferredUiMode == UiMode::Html)
    {
        OpenHtmlMenu(player, cat);
        return true;
    }

    CCSCustomHudLayout* lay = EnsurePlayerHud(player);
    if (!lay)
    {
        OpenHtmlMenu(player, cat);
        return true;
    }

    state.ui.open = true;
    state.ui.category = cat;
    state.ui.page = 0;
    state.ui.selectedItemIdx = -1;
    state.ui.uiHidden = false;
    state.ui.orbitMode = false;

    const uint16_t heldDef = GetHeldWeaponDefIndex(player);
    if (cat == SkinCategory::Weapons)
    {
        if (IsCatalogWeaponDef(heldDef))
        {
            state.ui.editingDefIndex = heldDef;
            state.ui.drillLevel = 1;
        }
        else
        {
            state.ui.drillLevel = 0;
        }
    }
    else if (cat == SkinCategory::Knives)
    {
        state.ui.drillLevel = 0;
    }
    else if (cat == SkinCategory::Gloves)
    {
        state.ui.drillLevel = 0;
    }
    else if (cat == SkinCategory::Stickers)
    {
        state.ui.inspectorTab = StudioInspectorTab::Stickers;
        state.ui.drillLevel = 0;
    }
    else if (cat == SkinCategory::Charms)
    {
        state.ui.inspectorTab = StudioInspectorTab::Charm;
        state.ui.drillLevel = 0;
    }
    else
    {
        state.ui.drillLevel = 0;
    }

    LoadDraftFromProfile(player, state);

    if (m_studio)
        m_studio->OpenSession(player, state);

    SyncStudioHud(player, state);
    const int hudSlot = player->GetSlot();
    if (hudSlot >= 0 && hudSlot < 64)
        SetHudClass(m_playerHuds[hudSlot], lay, "studio_root", "show", true);
    lay->SetInputCaptureEnabled(true, player);
    return true;
}

void UiController::ReopenAfterPrompt(CCSPlayerController* player, PlayerSkinState& state)
{
    if (!player) return;
    CCSCustomHudLayout* lay = EnsurePlayerHud(player);
    if (!lay)
    {
        OpenHtmlMenu(player, state.ui.category);
        return;
    }

    state.ui.open = true;
    state.ui.uiHidden = false;
    state.ui.orbitMode = false;

    if (m_studio)
        m_studio->OpenSession(player, state);

    SyncStudioHud(player, state);
    const int hudSlot = player->GetSlot();
    if (hudSlot >= 0 && hudSlot < 64)
        SetHudClass(m_playerHuds[hudSlot], lay, "studio_root", "show", true);
    lay->SetInputCaptureEnabled(true, player);
}

void UiController::CloseStudio(CCSPlayerController* player)
{
    if (!player || !m_storage) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (state)
    {
        state->ui.open = false;
        state->ui.orbitMode = false;
        state->ui.uiHidden = false;
    }

    const int idx = player->GetSlot();
    if (idx >= 0 && idx < 64)
    {
        auto& hs = m_playerHuds[idx];
        if (auto* lay = hs.layout.Get())
        {
            SetHudClass(hs, lay, "studio_root", "show", false);
            SetHudClass(hs, lay, "studio_root", "orbit-active", false);
            SetHudClass(hs, lay, "studio_root", "ui-hidden", false);
            lay->SetInputCaptureEnabled(false, player);
        }
    }
    if (m_studio)
        m_studio->CloseSession(player);
}

void UiController::OnOrbitModeExited(CCSPlayerController* player)
{
    if (!player || !m_storage) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state || !state->ui.open) return;

    state->ui.orbitMode = false;
    if (m_studio)
        m_studio->SetOrbitMode(player, *state, false);

    if (CCSCustomHudLayout* lay = EnsurePlayerHud(player))
    {
        const int idx = player->GetSlot();
        if (idx >= 0 && idx < 64)
            SetHudClass(m_playerHuds[idx], lay, "studio_root", "orbit-active", false);
        lay->SetInputCaptureEnabled(true, player);
    }
    SyncStudioHud(player, *state);
}

void UiController::LoadDraftFromProfile(CCSPlayerController* player, PlayerSkinState& state)
{
    (void)player;
    const int team = (state.ui.editTeam == kTeamCT) ? kTeamCT : kTeamT;
    const auto& prof = state.ActiveProfile();
    state.ui.draftExtras = prof.ExtrasForTeam(team);
    if (state.ui.draftExtras.knifeDef > 0)
        state.ui.editingKnifeDef = state.ui.draftExtras.knifeDef;
    if (state.ui.draftExtras.gloveDef > 0)
        state.ui.editingGloveDef = state.ui.draftExtras.gloveDef;

    const auto& wMap = prof.WeaponsForTeam(team);
    if (auto it = wMap.find(state.ui.editingDefIndex); it != wMap.end())
    {
        state.ui.draftWeapon = it->second;
    }
    else
    {
        state.ui.draftWeapon = {};
        state.ui.draftWeapon.defIndex = state.ui.editingDefIndex;
        state.ui.draftWeapon.wear = 0.042f;
    }
}

void UiController::ApplyDraftToProfile(CCSPlayerController* player, PlayerSkinState& state)
{
    auto& prof = state.ActiveProfile();
    const bool isExtras =
        (state.ui.category == SkinCategory::Knives || state.ui.category == SkinCategory::Gloves ||
         state.ui.category == SkinCategory::Agents || state.ui.category == SkinCategory::MusicKits ||
         state.ui.category == SkinCategory::Pins || state.ui.category == SkinCategory::Patches ||
         state.ui.category == SkinCategory::Graffiti ||
         (state.ui.category == SkinCategory::WorkshopModels && state.ui.draftExtras.customKnifeModelId[0] != '\0'));

    auto applyForTeam = [&](int team) {
        if (isExtras)
        {
            prof.ExtrasForTeam(team) = state.ui.draftExtras;
        }
        else
        {
            state.ui.draftWeapon.defIndex = state.ui.editingDefIndex;
            prof.WeaponsForTeam(team)[state.ui.editingDefIndex] = state.ui.draftWeapon;
        }
    };

    if (state.ui.editTeam == kTeamBoth)
    {
        applyForTeam(kTeamT);
        applyForTeam(kTeamCT);
    }
    else
    {
        applyForTeam(state.ui.editTeam);
    }

    state.dirty = true;

    if (m_applier)
    {
        if (state.ui.category == SkinCategory::Knives ||
            (state.ui.category == SkinCategory::WorkshopModels && state.ui.draftExtras.customKnifeModelId[0] != '\0'))
        {
            m_applier->ApplyKnife(player, false);
        }
        else if (state.ui.category == SkinCategory::Gloves)
        {
            m_applier->ApplyGloves(player, state.ui.draftExtras.gloveDef == 0);
        }
        else if (state.ui.category == SkinCategory::Agents ||
                 (state.ui.category == SkinCategory::MusicKits && state.ui.extrasSubTab == 2))
        {
            m_applier->ApplyAgentAndPatches(player);
        }
        else if (state.ui.category == SkinCategory::MusicKits)
        {
            m_applier->ApplyMusicKitAndPin(player);
        }
        else
        {
            m_applier->RegiveWeapon(player, state.ui.editingDefIndex);
        }
    }

    if (m_studio)
        m_studio->UpdatePreview(player, state, true);
}

std::vector<UiController::DisplayEntry> UiController::BuildCatalogEntries(CCSPlayerController* player, const PlayerSkinState& state) const
{
    std::vector<DisplayEntry> entries;
    if (!m_catalog) return entries;

    const auto& prof = state.ActiveProfile();
    const int team = (state.ui.editTeam == kTeamCT) ? kTeamCT : kTeamT;
    const auto& wMap = prof.WeaponsForTeam(team);
    const auto& ex = prof.ExtrasForTeam(team);
    const std::string qLower = ToLowerAscii(state.ui.searchQuery);

    auto matchesSearch = [&](std::string_view a, std::string_view b, std::string_view c = "") {
        if (qLower.empty()) return true;
        return ContainsCaseInsensitive(a, qLower) || ContainsCaseInsensitive(b, qLower) || ContainsCaseInsensitive(c, qLower);
    };

    if (state.ui.category == SkinCategory::Weapons)
    {
        if (state.ui.drillLevel == 0)
        {
            for (const auto& w : m_catalog->Weapons())
            {
                if (state.ui.weaponGroupFilter == 1 && w.weaponGroup != "pistols") continue;
                if (state.ui.weaponGroupFilter == 2 && w.weaponGroup != "smgs") continue;
                if (state.ui.weaponGroupFilter == 3 && w.weaponGroup != "rifles") continue;
                if (state.ui.weaponGroupFilter == 4 && w.weaponGroup != "snipers" && w.weaponGroup != "heavy") continue;
                if (!matchesSearch(w.displayName, w.designerName)) continue;

                std::string sub = w.weaponGroup;
                bool hasSkin = false;
                if (auto it = wMap.find(w.defIndex); it != wMap.end() && it->second.paintKit > 0)
                {
                    hasSkin = true;
                    if (const auto* pk = m_catalog->FindPaintKit(it->second.paintKit))
                        sub = pk->displayName;
                }
                const int32_t eqPaint = hasSkin ? wMap.at(w.defIndex).paintKit : 0;
                const std::string iconCls = m_catalog->GetWeaponSkinIconClass(w.defIndex, eqPaint);

                entries.push_back({
                    "Silah", w.displayName, hasSkin ? "r-classified" : "r-common", iconCls,
                    w.defIndex, eqPaint, "", 0, "", "weapon", std::to_string(w.defIndex),
                    true, false, hasSkin || state.ui.editingDefIndex == w.defIndex, false
                });
                if (hasSkin)
                    entries.back().title = sub;
            }
            return entries;
        }

        uint16_t defIdx = state.ui.editingDefIndex;
        if (state.ui.filterMode == 2 && player)
        {
            const uint16_t held = GetHeldWeaponDefIndex(player);
            if (IsCatalogWeaponDef(held))
                defIdx = held;
        }

        const auto* wDef = m_catalog->FindWeaponByDefIndex(defIdx);
        const std::string wName = wDef ? wDef->displayName : "Silah";
        int32_t equippedPaint = 0;
        if (auto it = wMap.find(defIdx); it != wMap.end())
            equippedPaint = it->second.paintKit;

        if (qLower.empty() && state.ui.filterMode == 0)
        {
            entries.push_back({
                wName, "Varsayilan (Desensiz)", "r-common", m_catalog->GetBaseWeaponIconClass(defIdx),
                defIdx, 0, "", 0, "", "weapon", std::to_string(defIdx) + ":0",
                false, true, equippedPaint == 0, false
            });
        }

        for (const auto* pk : m_catalog->GetPaintsForWeapon(defIdx))
        {
            const std::string key = std::to_string(defIdx) + ":" + std::to_string(pk->id);
            const bool fav = IsFavorite(state, "weapon", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!matchesSearch(pk->displayName, pk->internalName, wName)) continue;
            entries.push_back({
                wName, pk->displayName, RarityCssClass(pk->rarity),
                m_catalog->GetWeaponSkinIconClass(defIdx, pk->id),
                defIdx, pk->id, "", 0, "", "weapon", key,
                false, false, equippedPaint == pk->id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Knives)
    {
        if (state.ui.drillLevel == 0)
        {
            if (qLower.empty() && state.ui.filterMode == 0)
            {
                entries.push_back({
                    "Bicak", "Varsayilan (Takim)", "r-common", "",
                    0, 0, "", 0, "", "knife", "0",
                    false, true, ex.knifeDef == 0 && ex.customKnifeModelId[0] == '\0', false
                });
            }
            for (const auto& k : m_catalog->Knives())
            {
                const bool fav = IsFavorite(state, "knife", std::to_string(k.defIndex));
                if (state.ui.filterMode == 1 && !fav) continue;
                if (!matchesSearch(k.displayName, k.designerName)) continue;
                const std::string iconCls = (ex.knifeDef == k.defIndex && ex.knifePaint > 0)
                                                ? m_catalog->GetWeaponSkinIconClass(k.defIndex, ex.knifePaint)
                                                : m_catalog->GetBaseWeaponIconClass(k.defIndex);
                entries.push_back({
                    "Bicak Modeli", k.displayName, "r-gold", iconCls,
                    k.defIndex, ex.knifePaint, k.modelPath, 0, "", "knife", std::to_string(k.defIndex),
                    true, false, ex.knifeDef == k.defIndex, fav
                });
            }
            return entries;
        }

        const uint16_t kDefIdx = state.ui.editingKnifeDef > 0 ? state.ui.editingKnifeDef : 507;
        const auto* kDef = m_catalog->FindWeaponByDefIndex(kDefIdx);
        const std::string kName = kDef ? kDef->displayName : "Bicak";

        if (qLower.empty() && state.ui.filterMode == 0)
        {
            entries.push_back({
                kName, "Vanilla (Desensiz)", "r-common", m_catalog->GetBaseWeaponIconClass(kDefIdx),
                kDefIdx, 0, "", 0, "", "knife", std::to_string(kDefIdx) + ":0",
                false, true, ex.knifeDef == kDefIdx && ex.knifePaint == 0, false
            });
        }
        for (const auto* pk : m_catalog->GetPaintsForWeapon(kDefIdx))
        {
            const std::string key = std::to_string(kDefIdx) + ":" + std::to_string(pk->id);
            const bool fav = IsFavorite(state, "knife", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!matchesSearch(pk->displayName, pk->internalName, kName)) continue;
            entries.push_back({
                kName, pk->displayName, RarityCssClass(pk->rarity),
                m_catalog->GetWeaponSkinIconClass(kDefIdx, pk->id),
                kDefIdx, pk->id, "", 0, "", "knife", key,
                false, false, ex.knifeDef == kDefIdx && ex.knifePaint == pk->id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Gloves)
    {
        if (state.ui.drillLevel == 0)
        {
            if (qLower.empty() && state.ui.filterMode == 0)
            {
                entries.push_back({
                    "Eldiven", "Varsayilan (Takim)", "r-common", "",
                    0, 0, "", 0, "", "glove", "0",
                    false, true, ex.gloveDef == 0, false
                });
            }
            for (const auto& g : m_catalog->Gloves())
            {
                const bool fav = IsFavorite(state, "glove", std::to_string(g.defIndex));
                if (state.ui.filterMode == 1 && !fav) continue;
                if (!matchesSearch(g.displayName, g.designerName)) continue;
                std::string iconCls;
                const auto paints = m_catalog->GetPaintsForWeapon(g.defIndex, false);
                if (ex.gloveDef == g.defIndex && ex.glovePaint > 0)
                    iconCls = m_catalog->GetWeaponSkinIconClass(g.defIndex, ex.glovePaint);
                else if (!paints.empty())
                    iconCls = m_catalog->GetWeaponSkinIconClass(g.defIndex, paints[0]->id);
                entries.push_back({
                    "Eldiven Tipi", g.displayName, "r-gold", iconCls,
                    g.defIndex, ex.glovePaint, "", 0, "", "glove", std::to_string(g.defIndex),
                    true, false, ex.gloveDef == g.defIndex, fav
                });
            }
            return entries;
        }

        const uint16_t gDefIdx = state.ui.editingGloveDef > 0 ? state.ui.editingGloveDef : 5030;
        const auto* gDef = m_catalog->FindWeaponByDefIndex(gDefIdx);
        const std::string gName = gDef ? gDef->displayName : "Eldiven";
        for (const auto* pk : m_catalog->GetPaintsForWeapon(gDefIdx))
        {
            const std::string key = std::to_string(gDefIdx) + ":" + std::to_string(pk->id);
            const bool fav = IsFavorite(state, "glove", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!matchesSearch(pk->displayName, pk->internalName, gName)) continue;
            entries.push_back({
                gName, pk->displayName, RarityCssClass(pk->rarity),
                m_catalog->GetWeaponSkinIconClass(gDefIdx, pk->id),
                gDefIdx, pk->id, "", 0, "", "glove", key,
                false, false, ex.gloveDef == gDefIdx && ex.glovePaint == pk->id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Agents)
    {
        if (qLower.empty() && state.ui.agentTeamFilter == 0)
        {
            entries.push_back({
                "Ajan", "Varsayilan Takim Modeli", "r-common", "",
                0, 0, "", 0, "", "agent", "",
                false, true, ex.agentModel[0] == '\0' && ex.customAgentModelId[0] == '\0', false
            });
        }
        for (const auto& a : m_catalog->Agents())
        {
            if (state.ui.agentTeamFilter == 1 && (a.teamMask & 1) == 0) continue;
            if (state.ui.agentTeamFilter == 2 && (a.teamMask & 2) == 0) continue;
            const bool fav = IsFavorite(state, "agent", a.modelPath);
            if (state.ui.agentTeamFilter == 3 && !fav) continue;
            if (!matchesSearch(a.displayName, a.designerName, a.modelPath)) continue;

            const char* sideLbl = ((a.teamMask & 1) && !(a.teamMask & 2)) ? "T Ajan"
                                  : ((a.teamMask & 2) && !(a.teamMask & 1)) ? "CT Ajan"
                                                                             : "Ajan";
            entries.push_back({
                sideLbl, a.displayName, RarityCssClass(a.rarity),
                EconCatalog::ComputeEconCssClass(a.imageKey),
                a.defIndex, 0, a.modelPath, 0, "", "agent", a.modelPath,
                false, false, ex.agentModel == a.modelPath, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Stickers)
    {
        const uint32_t activeStickerId = state.ui.draftWeapon.stickers[state.ui.activeStickerSlot].id;
        for (const auto& st : m_catalog->Stickers())
        {
            const std::string key = std::to_string(st.id);
            const bool fav = IsFavorite(state, "sticker", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!matchesSearch(st.displayName, st.internalName)) continue;
            entries.push_back({
                "Sticker", st.displayName, RarityCssClass(st.rarity),
                EconCatalog::ComputeEconCssClass(st.imageKey),
                0, 0, "", st.id, "", "sticker", key,
                false, false, activeStickerId == st.id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Charms)
    {
        const uint32_t activeCharmId = state.ui.draftWeapon.charm.id;
        for (const auto& ch : m_catalog->Charms())
        {
            const std::string key = std::to_string(ch.id);
            const bool fav = IsFavorite(state, "charm", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!matchesSearch(ch.displayName, ch.internalName)) continue;
            entries.push_back({
                "Charm", ch.displayName, RarityCssClass(ch.rarity),
                EconCatalog::ComputeEconCssClass(ch.imageKey),
                0, 0, "", ch.id, "", "charm", key,
                false, false, activeCharmId == ch.id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::MusicKits || state.ui.category == SkinCategory::Pins ||
             state.ui.category == SkinCategory::Patches || state.ui.category == SkinCategory::Graffiti)
    {
        const int sub = state.ui.extrasSubTab;
        if (sub == 0)
        {
            if (qLower.empty())
            {
                entries.push_back({
                    "Muzik Kiti", "Varsayilan (Kaldir)", "r-common", "",
                    0, 0, "", 0, "", "music", "0",
                    false, true, ex.musicKit == 0, false
                });
            }
            for (const auto& mk : m_catalog->MusicKits())
            {
                if (!matchesSearch(mk.displayName, mk.internalName)) continue;
                entries.push_back({
                    "Muzik Kiti", mk.displayName, "r-milspec",
                    EconCatalog::ComputeEconCssClass(mk.imageKey),
                    0, 0, "", mk.id, "", "music", std::to_string(mk.id),
                    false, false, ex.musicKit == mk.id, IsFavorite(state, "music", std::to_string(mk.id))
                });
            }
        }
        else if (sub == 1)
        {
            if (qLower.empty())
            {
                entries.push_back({
                    "Pin", "Varsayilan (Kaldir)", "r-common", "",
                    0, 0, "", 0, "", "pin", "0",
                    false, true, ex.pinId == 0, false
                });
            }
            for (const auto& p : m_catalog->Pins())
            {
                if (!matchesSearch(p.displayName, p.designerName)) continue;
                entries.push_back({
                    "Pin", p.displayName, RarityCssClass(p.rarity),
                    EconCatalog::ComputeEconCssClass(p.imageKey),
                    p.defIndex, 0, "", p.defIndex, "", "pin", std::to_string(p.defIndex),
                    false, false, ex.pinId == p.defIndex, IsFavorite(state, "pin", std::to_string(p.defIndex))
                });
            }
        }
        else if (sub == 2)
        {
            if (qLower.empty())
            {
                entries.push_back({
                    "Patch", "Tum Yamalari Kaldir", "r-common", "",
                    0, 0, "", 0, "", "patch", "0",
                    false, true, ex.patches[0] == 0, false
                });
            }
            for (const auto& pa : m_catalog->Patches())
            {
                if (!matchesSearch(pa.displayName, pa.internalName)) continue;
                entries.push_back({
                    "Ajan Yamasi", pa.displayName, RarityCssClass(pa.rarity),
                    EconCatalog::ComputeEconCssClass(pa.imageKey),
                    0, 0, "", pa.id, "", "patch", std::to_string(pa.id),
                    false, false, ex.patches[state.ui.activePatchSlot] == pa.id, IsFavorite(state, "patch", std::to_string(pa.id))
                });
            }
        }
        else
        {
            for (const auto& gr : m_catalog->Graffiti())
            {
                if (!matchesSearch(gr.displayName, gr.internalName)) continue;
                entries.push_back({
                    "Grafiti", gr.displayName, RarityCssClass(gr.rarity),
                    EconCatalog::ComputeEconCssClass(gr.imageKey),
                    0, 0, "", gr.id, "", "graffiti", std::to_string(gr.id),
                    false, false, ex.graffitiId == gr.id, IsFavorite(state, "graffiti", std::to_string(gr.id))
                });
            }
        }
    }
    else if (state.ui.category == SkinCategory::WorkshopModels)
    {
        for (const auto& wm : m_catalog->WorkshopModels())
        {
            const bool fav = IsFavorite(state, "workshop", wm.id);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!matchesSearch(wm.displayName, wm.id, wm.modelPath)) continue;
            entries.push_back({
                "Workshop", wm.displayName, "r-gold", "",
                wm.targetDefIndex, 0, wm.modelPath, 0, wm.id, "workshop", wm.id,
                false, false, ex.customKnifeModelId == wm.id || state.ui.draftWeapon.customModelId == wm.id, fav
            });
        }
    }

    return entries;
}

void UiController::SyncStudioHud(CCSPlayerController* player, PlayerSkinState& state)
{
    if (!player) return;
    const int slotIdx = player->GetSlot();
    if (slotIdx < 0 || slotIdx >= 64) return;
    auto& hs = m_playerHuds[slotIdx];
    auto* lay = hs.layout.Get();
    if (!lay) return;

    const bool isDead = m_studio ? m_studio->IsPlayerDeadPreview(player) : true;
    SetHudClass(hs, lay, "studio_root", "is-dead", isDead);
    SetHudClass(hs, lay, "studio_root", "ui-hidden", state.ui.uiHidden);
    SetHudClass(hs, lay, "studio_root", "orbit-active", state.ui.orbitMode);

    // Profile buttons
    for (int i = 0; i < kMaxProfiles; ++i)
    {
        char pid[16];
        std::snprintf(pid, sizeof(pid), "prof_%d", i);
        SetHudClass(hs, lay, pid, "active", (state.activeProfileSlot == i + 1));
    }

    // Team toggle
    SetHudClass(hs, lay, "team_t", "active", state.ui.editTeam == kTeamT);
    SetHudClass(hs, lay, "team_ct", "active", state.ui.editTeam == kTeamCT);
    SetHudClass(hs, lay, "team_both", "active", state.ui.editTeam == kTeamBoth);

    // Categories
    SetHudClass(hs, lay, "cat_weapons", "active", state.ui.category == SkinCategory::Weapons);
    SetHudClass(hs, lay, "cat_knives", "active", state.ui.category == SkinCategory::Knives);
    SetHudClass(hs, lay, "cat_gloves", "active", state.ui.category == SkinCategory::Gloves);
    SetHudClass(hs, lay, "cat_agents", "active", state.ui.category == SkinCategory::Agents);
    SetHudClass(hs, lay, "cat_stickers", "active", state.ui.category == SkinCategory::Stickers);
    SetHudClass(hs, lay, "cat_charms", "active", state.ui.category == SkinCategory::Charms);
    const bool isExtras = (state.ui.category == SkinCategory::MusicKits || state.ui.category == SkinCategory::Pins ||
                           state.ui.category == SkinCategory::Patches || state.ui.category == SkinCategory::Graffiti);
    SetHudClass(hs, lay, "cat_extras", "active", isExtras);
    SetHudClass(hs, lay, "cat_workshop", "active", state.ui.category == SkinCategory::WorkshopModels);

    // Back button & catalog header
    const bool showBack = (state.ui.drillLevel == 1) &&
                          (state.ui.category == SkinCategory::Weapons ||
                           state.ui.category == SkinCategory::Knives ||
                           state.ui.category == SkinCategory::Gloves);
    SetHudClass(hs, lay, "btn_back", "show", showBack);

    std::string headerText = "KATALOG";
    if (state.ui.category == SkinCategory::Weapons)
    {
        if (state.ui.drillLevel == 0) headerText = "SILAH SECIMI";
        else if (m_catalog)
        {
            const auto* wd = m_catalog->FindWeaponByDefIndex(state.ui.editingDefIndex);
            headerText = wd ? (wd->displayName + " // SKINLER") : "SILAH SKINLERI";
        }
    }
    else if (state.ui.category == SkinCategory::Knives)
    {
        if (state.ui.drillLevel == 0) headerText = "BICAK MODELI";
        else if (m_catalog)
        {
            const auto* kd = m_catalog->FindWeaponByDefIndex(state.ui.editingKnifeDef);
            headerText = kd ? (kd->displayName + " // DESENLER") : "BICAK DESENLERI";
        }
    }
    else if (state.ui.category == SkinCategory::Gloves)
    {
        if (state.ui.drillLevel == 0) headerText = "ELDIVEN TIPI";
        else if (m_catalog)
        {
            const auto* gd = m_catalog->FindWeaponByDefIndex(state.ui.editingGloveDef);
            headerText = gd ? (gd->displayName + " // DESENLER") : "ELDIVEN DESENLERI";
        }
    }
    else if (state.ui.category == SkinCategory::Agents) headerText = "AJANLAR (T / CT)";
    else if (state.ui.category == SkinCategory::Stickers) headerText = "STICKER KATALOGU";
    else if (state.ui.category == SkinCategory::Charms) headerText = "CHARM KATALOGU";
    else if (isExtras) headerText = "MUZIK / PIN / PATCH / GRAFITI";
    else if (state.ui.category == SkinCategory::WorkshopModels) headerText = "WORKSHOP MODELLERI";
    SetHudVar(hs, lay, "catalog_header", "text", headerText.c_str());

    // Search chip
    const bool hasSearch = !state.ui.searchQuery.empty();
    SetHudClass(hs, lay, "btn_search_clear", "show", hasSearch);
    if (hasSearch)
    {
        std::string chip = "X: " + state.ui.searchQuery;
        if (chip.size() > 14) chip = chip.substr(0, 13) + "..";
        SetHudVar(hs, lay, "search_query_lbl", "text", chip.c_str());
    }

    // Context-sensitive filter pills (flt_0..flt_4)
    auto setFilterPill = [&](int i, bool show, bool active, const char* lbl) {
        char btnId[16], lblId[20];
        std::snprintf(btnId, sizeof(btnId), "flt_%d", i);
        std::snprintf(lblId, sizeof(lblId), "flt_%d_lbl", i);
        SetHudClass(hs, lay, btnId, "show", show);
        SetHudClass(hs, lay, btnId, "active", active);
        if (show)
            SetHudVar(hs, lay, lblId, "text", lbl);
    };

    if (state.ui.category == SkinCategory::Weapons && state.ui.drillLevel == 0)
    {
        setFilterPill(0, true, state.ui.weaponGroupFilter == 0, "Tumu");
        setFilterPill(1, true, state.ui.weaponGroupFilter == 1, "Tabanca");
        setFilterPill(2, true, state.ui.weaponGroupFilter == 2, "SMG");
        setFilterPill(3, true, state.ui.weaponGroupFilter == 3, "Tufek");
        setFilterPill(4, true, state.ui.weaponGroupFilter == 4, "Sniper/Agir");
    }
    else if (state.ui.category == SkinCategory::Agents)
    {
        setFilterPill(0, true, state.ui.agentTeamFilter == 0, "Tumu");
        setFilterPill(1, true, state.ui.agentTeamFilter == 1, "T");
        setFilterPill(2, true, state.ui.agentTeamFilter == 2, "CT");
        setFilterPill(3, true, state.ui.agentTeamFilter == 3, "Favori");
        setFilterPill(4, false, false, "");
    }
    else if (isExtras)
    {
        setFilterPill(0, true, state.ui.extrasSubTab == 0, "Muzik");
        setFilterPill(1, true, state.ui.extrasSubTab == 1, "Pin");
        setFilterPill(2, true, state.ui.extrasSubTab == 2, "Patch");
        setFilterPill(3, true, state.ui.extrasSubTab == 3, "Grafiti");
        setFilterPill(4, false, false, "");
    }
    else
    {
        setFilterPill(0, true, state.ui.filterMode == 0, "Tumu");
        setFilterPill(1, true, state.ui.filterMode == 1, "Favori");
        setFilterPill(2, state.ui.category == SkinCategory::Weapons, state.ui.filterMode == 2, "Eldeki");
        setFilterPill(3, true, state.shuffleEnabled, "Shuffle");
        setFilterPill(4, false, false, "");
    }

    // Catalog Grid (12 cards per page)
    const auto entries = BuildCatalogEntries(player, state);
    const int totalPages = std::max(1, static_cast<int>((entries.size() + kCardsPerPage - 1) / kCardsPerPage));
    state.ui.page = std::clamp(state.ui.page, 0, totalPages - 1);

    for (int i = 0; i < kCardsPerPage; ++i)
    {
        char cardId[16], iconId[24], wLbl[24], sLbl[24], badgeId[24];
        std::snprintf(cardId, sizeof(cardId), "item_%d", i);
        std::snprintf(iconId, sizeof(iconId), "item_%d_icon", i);
        std::snprintf(wLbl, sizeof(wLbl), "item_%d_weapon", i);
        std::snprintf(sLbl, sizeof(sLbl), "item_%d_name", i);
        std::snprintf(badgeId, sizeof(badgeId), "item_%d_eq", i);

        const size_t idx = static_cast<size_t>(state.ui.page * kCardsPerPage + i);
        if (idx < entries.size())
        {
            const auto& e = entries[idx];
            SetHudClass(hs, lay, cardId, "show", true);
            SetHudClass(hs, lay, cardId, "selected", (static_cast<int>(idx) == state.ui.selectedItemIdx));
            ApplyIconClass(hs, lay, cardId, hs.lastCardRarityClass[i], e.rarityClass);
            SetHudClass(hs, lay, badgeId, "show", e.equipped);
            SetHudVar(hs, lay, wLbl, "text", e.title.c_str());
            SetHudVar(hs, lay, sLbl, "text", e.subtitle.c_str());
            ApplyIconClass(hs, lay, iconId, hs.lastCardIconClass[i], e.iconClass);
        }
        else
        {
            SetHudClass(hs, lay, cardId, "show", false);
            ApplyIconClass(hs, lay, iconId, hs.lastCardIconClass[i], "");
        }
    }

    char pageBuf[32];
    std::snprintf(pageBuf, sizeof(pageBuf), "%d / %d", state.ui.page + 1, totalPages);
    SetHudVar(hs, lay, "page_label", "text", pageBuf);

    // Inspector header & tabs
    std::string inspTitle = "OZELLESTIRME";
    if (m_catalog)
    {
        if (state.ui.category == SkinCategory::Knives)
        {
            const auto* kd = m_catalog->FindWeaponByDefIndex(state.ui.draftExtras.knifeDef > 0 ? state.ui.draftExtras.knifeDef : state.ui.editingKnifeDef);
            const auto* pk = m_catalog->FindPaintKit(state.ui.draftExtras.knifePaint);
            inspTitle = (kd ? kd->displayName : "Bicak") + (pk ? (" | " + pk->displayName) : "");
        }
        else if (state.ui.category == SkinCategory::Gloves)
        {
            const auto* gd = m_catalog->FindWeaponByDefIndex(state.ui.draftExtras.gloveDef > 0 ? state.ui.draftExtras.gloveDef : state.ui.editingGloveDef);
            const auto* pk = m_catalog->FindPaintKit(state.ui.draftExtras.glovePaint);
            inspTitle = (gd ? gd->displayName : "Eldiven") + (pk ? (" | " + pk->displayName) : "");
        }
        else if (state.ui.category == SkinCategory::Agents)
        {
            const auto* ag = m_catalog->FindAgentByModel(state.ui.draftExtras.agentModel);
            inspTitle = ag ? ag->displayName : "Varsayilan Ajan";
        }
        else
        {
            const auto* wd = m_catalog->FindWeaponByDefIndex(state.ui.editingDefIndex);
            const auto* pk = m_catalog->FindPaintKit(state.ui.draftWeapon.paintKit);
            inspTitle = (wd ? wd->displayName : "Silah") + (pk ? (" | " + pk->displayName) : " | Desensiz");
        }
    }
    SetHudVar(hs, lay, "inspector_title", "text", inspTitle.c_str());

    SetHudClass(hs, lay, "tab_general", "active", state.ui.inspectorTab == StudioInspectorTab::General);
    SetHudClass(hs, lay, "tab_stickers", "active", state.ui.inspectorTab == StudioInspectorTab::Stickers);
    SetHudClass(hs, lay, "tab_charm", "active", state.ui.inspectorTab == StudioInspectorTab::Charm);
    SetHudClass(hs, lay, "panel_general", "show", state.ui.inspectorTab == StudioInspectorTab::General);
    SetHudClass(hs, lay, "panel_stickers", "show", state.ui.inspectorTab == StudioInspectorTab::Stickers);
    SetHudClass(hs, lay, "panel_charm", "show", state.ui.inspectorTab == StudioInspectorTab::Charm);

    char buf[64];
    if (state.ui.inspectorTab == StudioInspectorTab::General)
    {
        // Float & Seed (supports Weapons or Knives/Gloves when active!)
        const float activeWear = (state.ui.category == SkinCategory::Knives) ? state.ui.draftExtras.knifeWear
                               : (state.ui.category == SkinCategory::Gloves) ? state.ui.draftExtras.gloveWear
                                                                             : state.ui.draftWeapon.wear;
        const int32_t activeSeed = (state.ui.category == SkinCategory::Knives) ? state.ui.draftExtras.knifeSeed
                                 : (state.ui.category == SkinCategory::Gloves) ? state.ui.draftExtras.gloveSeed
                                                                               : state.ui.draftWeapon.seed;
        const bool activeStatTrak = (state.ui.category == SkinCategory::Knives) ? state.ui.draftExtras.knifeStatTrak
                                                                                : state.ui.draftWeapon.statTrakEnabled;
        const char* activeNameTag = (state.ui.category == SkinCategory::Knives) ? state.ui.draftExtras.knifeNameTag
                                                                                : state.ui.draftWeapon.nameTag;

        std::snprintf(buf, sizeof(buf), "%.4f (%s)", activeWear, WearTierLabel(activeWear));
        SetHudVar(hs, lay, "float_val", "text", buf);
        const int floatFill = std::clamp(static_cast<int>(std::round(activeWear * 20.0f)), 1, 20);
        for (int i = 0; i < 20; ++i)
        {
            char seg[20];
            std::snprintf(seg, sizeof(seg), "float_seg_%d", i);
            SetHudClass(hs, lay, seg, "filled", i < floatFill);
        }

        std::snprintf(buf, sizeof(buf), "%d", activeSeed);
        SetHudVar(hs, lay, "seed_val", "text", buf);
        const int seedFill = std::clamp(static_cast<int>(std::round((static_cast<float>(activeSeed) / 1000.0f) * 19.0f)), 0, 19);
        for (int i = 0; i < 20; ++i)
        {
            char seg[20];
            std::snprintf(seg, sizeof(seg), "seed_seg_%d", i);
            SetHudClass(hs, lay, seg, "filled", i <= seedFill);
        }

        SetHudClass(hs, lay, "btn_stattrak", "active", activeStatTrak);
        SetHudVar(hs, lay, "nametag_val", "text", activeNameTag[0] ? activeNameTag : "NameTag: Yok");
    }
    else if (state.ui.inspectorTab == StudioInspectorTab::Stickers)
    {
        // Sticker slot & preview
        for (int i = 0; i < 5; ++i)
        {
            char sl[12];
            std::snprintf(sl, sizeof(sl), "slot_%d", i);
            SetHudClass(hs, lay, sl, "active", state.ui.activeStickerSlot == i);
        }
        const auto& curSt = state.ui.draftWeapon.stickers[state.ui.activeStickerSlot];
        std::string stName = "Bos Slot";
        std::string stIcon;
        if (curSt.id > 0 && m_catalog)
        {
            if (const auto* stDef = m_catalog->FindSticker(curSt.id))
            {
                stName = stDef->displayName;
                stIcon = EconCatalog::ComputeEconCssClass(stDef->imageKey);
            }
            else
            {
                stName = "Sticker #" + std::to_string(curSt.id);
            }
        }
        SetHudVar(hs, lay, "st_cur_name", "text", stName.c_str());
        ApplyIconClass(hs, lay, "st_cur_icon", hs.lastStickerIconClass, stIcon);

        std::snprintf(buf, sizeof(buf), "%.2f", curSt.offsetX);
        SetHudVar(hs, lay, "st_x_val", "text", buf);
        std::snprintf(buf, sizeof(buf), "%.2f", curSt.offsetY);
        SetHudVar(hs, lay, "st_y_val", "text", buf);
        std::snprintf(buf, sizeof(buf), "%.0f deg", curSt.rotation);
        SetHudVar(hs, lay, "st_rot_val", "text", buf);
        std::snprintf(buf, sizeof(buf), "%.2fx", curSt.scale);
        SetHudVar(hs, lay, "st_scale_val", "text", buf);
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::round(curSt.wear * 100.0f)));
        SetHudVar(hs, lay, "st_wear_val", "text", buf);

        const int stXIdx = std::clamp(static_cast<int>(std::round((curSt.offsetX + 0.5f) * 15.0f)), 0, 15);
        const int stYIdx = std::clamp(static_cast<int>(std::round((curSt.offsetY + 0.5f) * 11.0f)), 0, 11);
        const int stRotIdx = std::clamp(static_cast<int>(curSt.rotation / 15.0f), 0, 23);
        const int stScaleIdx = std::clamp(static_cast<int>(std::round((curSt.scale - 0.6f) / 0.1f)), 0, 9);
        const int stWearIdx = std::clamp(static_cast<int>(std::round(curSt.wear * 9.0f)), 0, 9);

        for (int i = 0; i < 16; ++i) { std::snprintf(buf, sizeof(buf), "st_x_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stXIdx); }
        for (int i = 0; i < 12; ++i) { std::snprintf(buf, sizeof(buf), "st_y_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stYIdx); }
        for (int i = 0; i < 24; ++i) { std::snprintf(buf, sizeof(buf), "st_rot_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stRotIdx); }
        for (int i = 0; i < 10; ++i) { std::snprintf(buf, sizeof(buf), "st_scale_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stScaleIdx); }
        for (int i = 0; i < 10; ++i) { std::snprintf(buf, sizeof(buf), "st_wear_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stWearIdx); }
    }
    else if (state.ui.inspectorTab == StudioInspectorTab::Charm)
    {
        // Charm preview & sliders
        const auto& ch = state.ui.draftWeapon.charm;
        std::string chName = "Charm Yok";
        std::string chIcon;
        if (ch.id > 0 && m_catalog)
        {
            if (const auto* chDef = m_catalog->FindCharm(ch.id))
            {
                chName = chDef->displayName;
                chIcon = EconCatalog::ComputeEconCssClass(chDef->imageKey);
            }
            else
            {
                chName = "Charm #" + std::to_string(ch.id);
            }
        }
        SetHudVar(hs, lay, "ch_cur_name", "text", chName.c_str());
        ApplyIconClass(hs, lay, "ch_cur_icon", hs.lastCharmIconClass, chIcon);

        std::snprintf(buf, sizeof(buf), "%.2f", ch.offsetX);
        SetHudVar(hs, lay, "ch_x_val", "text", buf);
        std::snprintf(buf, sizeof(buf), "%.2f", ch.offsetY);
        SetHudVar(hs, lay, "ch_y_val", "text", buf);
        std::snprintf(buf, sizeof(buf), "%.2f", ch.offsetZ);
        SetHudVar(hs, lay, "ch_z_val", "text", buf);
        std::snprintf(buf, sizeof(buf), "%u", ch.seed);
        SetHudVar(hs, lay, "ch_seed_val", "text", buf);

        const int chXIdx = std::clamp(static_cast<int>(std::round((ch.offsetX + 0.5f) * 15.0f)), 0, 15);
        const int chYIdx = std::clamp(static_cast<int>(std::round((ch.offsetY + 0.5f) * 11.0f)), 0, 11);
        const int chZIdx = std::clamp(static_cast<int>(std::round((ch.offsetZ + 0.5f) * 10.0f)), 0, 10);
        const int chSeedIdx = std::clamp(static_cast<int>(std::round((static_cast<float>(ch.seed) / 99999.0f) * 15.0f)), 0, 15);
        for (int i = 0; i < 16; ++i) { std::snprintf(buf, sizeof(buf), "ch_x_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= chXIdx); }
        for (int i = 0; i < 12; ++i) { std::snprintf(buf, sizeof(buf), "ch_y_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= chYIdx); }
        for (int i = 0; i < 11; ++i) { std::snprintf(buf, sizeof(buf), "ch_z_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= chZIdx); }
        for (int i = 0; i < 16; ++i) { std::snprintf(buf, sizeof(buf), "ch_seed_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= chSeedIdx); }
    }

    SetHudClass(hs, lay, "btn_view_mode", "active", state.ui.firstPersonMode);
    SetHudClass(hs, lay, "btn_orbit", "active", state.ui.orbitMode);
}

void UiController::HandleHudClick(CCSPlayerController* player, const char* panelId)
{
    if (!player || !panelId || !m_storage) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;

    const std::string id(panelId);

    if (id == "btn_close")
    {
        CloseStudio(player);
        return;
    }
    if (id == "btn_hide_ui")
    {
        state->ui.uiHidden = true;
        SyncStudioHud(player, *state);
        return;
    }
    if (id == "btn_show_ui")
    {
        state->ui.uiHidden = false;
        SyncStudioHud(player, *state);
        return;
    }

    auto switchCategory = [&](SkinCategory cat) {
        state->ui.category = cat;
        state->ui.drillLevel = 0;
        state->ui.page = 0;
        state->ui.selectedItemIdx = -1;
        state->ui.searchQuery.clear();
        if (cat == SkinCategory::Stickers) state->ui.inspectorTab = StudioInspectorTab::Stickers;
        else if (cat == SkinCategory::Charms) state->ui.inspectorTab = StudioInspectorTab::Charm;
        else if (cat == SkinCategory::Weapons || cat == SkinCategory::Knives || cat == SkinCategory::Gloves)
            state->ui.inspectorTab = StudioInspectorTab::General;
        if (m_studio)
            m_studio->UpdatePreview(player, *state, true);
    };

    if (id.rfind("prof_", 0) == 0)
    {
        const int idx = std::atoi(id.c_str() + 5);
        if (idx >= 0 && idx < kMaxProfiles)
        {
            state->activeProfileSlot = idx + 1;
            state->dirty = true;
            LoadDraftFromProfile(player, *state);
            if (m_applier) m_applier->ApplySpawnCosmetics(player);
            if (m_studio) m_studio->UpdatePreview(player, *state, true);
            NotifyToast(player, HudToastStyle::Info, "Profil", state->ActiveProfile().name.c_str());
        }
    }
    else if (id == "team_t") { state->ui.editTeam = kTeamT; LoadDraftFromProfile(player, *state); if (m_studio) m_studio->UpdatePreview(player, *state, true); }
    else if (id == "team_ct") { state->ui.editTeam = kTeamCT; LoadDraftFromProfile(player, *state); if (m_studio) m_studio->UpdatePreview(player, *state, true); }
    else if (id == "team_both") { state->ui.editTeam = kTeamBoth; LoadDraftFromProfile(player, *state); if (m_studio) m_studio->UpdatePreview(player, *state, true); }
    else if (id == "cat_weapons") switchCategory(SkinCategory::Weapons);
    else if (id == "cat_knives") switchCategory(SkinCategory::Knives);
    else if (id == "cat_gloves") switchCategory(SkinCategory::Gloves);
    else if (id == "cat_agents") switchCategory(SkinCategory::Agents);
    else if (id == "cat_stickers") switchCategory(SkinCategory::Stickers);
    else if (id == "cat_charms") switchCategory(SkinCategory::Charms);
    else if (id == "cat_extras") switchCategory(SkinCategory::MusicKits);
    else if (id == "cat_workshop") switchCategory(SkinCategory::WorkshopModels);
    else if (id == "btn_back")
    {
        state->ui.drillLevel = 0;
        state->ui.page = 0;
        state->ui.selectedItemIdx = -1;
        state->ui.searchQuery.clear();
    }
    else if (id == "btn_search")
    {
        state->pendingPrompt = PendingChatPrompt::Search;
        const int slotIdx = player->GetSlot();
        if (slotIdx >= 0 && slotIdx < 64)
        {
            auto& hs = m_playerHuds[slotIdx];
            if (auto* lay = hs.layout.Get())
            {
                SetHudClass(hs, lay, "studio_root", "show", false);
                lay->SetInputCaptureEnabled(false, player);
            }
        }
        player->PrintToChat("[S2M Skins] Chate aramak istediginiz kelimeyi yazin (temizlemek icin: temizle, iptal icin: iptal):");
        return;
    }
    else if (id == "btn_search_clear")
    {
        state->ui.searchQuery.clear();
        state->ui.page = 0;
    }
    else if (id.rfind("flt_", 0) == 0)
    {
        const int fIdx = std::atoi(id.c_str() + 4);
        const bool isExtras = (state->ui.category == SkinCategory::MusicKits || state->ui.category == SkinCategory::Pins ||
                               state->ui.category == SkinCategory::Patches || state->ui.category == SkinCategory::Graffiti);
        if (state->ui.category == SkinCategory::Weapons && state->ui.drillLevel == 0)
        {
            state->ui.weaponGroupFilter = std::clamp(fIdx, 0, 4);
            state->ui.page = 0;
        }
        else if (state->ui.category == SkinCategory::Agents)
        {
            state->ui.agentTeamFilter = std::clamp(fIdx, 0, 3);
            state->ui.page = 0;
        }
        else if (isExtras)
        {
            state->ui.extrasSubTab = std::clamp(fIdx, 0, 3);
            state->ui.page = 0;
            if (m_studio) m_studio->UpdatePreview(player, *state, true);
        }
        else
        {
            if (fIdx == 3)
            {
                state->shuffleEnabled = !state->shuffleEnabled;
                state->dirty = true;
                NotifyToast(player, HudToastStyle::Info, "Shuffle", state->shuffleEnabled ? "Round basi rastgele favori aktif." : "Devre disi.");
            }
            else
            {
                state->ui.filterMode = std::clamp(fIdx, 0, 2);
                state->ui.page = 0;
            }
        }
    }
    else if (id == "page_prev") { if (state->ui.page > 0) state->ui.page--; }
    else if (id == "page_next") { state->ui.page++; }
    else if (id.rfind("item_", 0) == 0)
    {
        const int localIdx = std::atoi(id.c_str() + 5);
        const auto entries = BuildCatalogEntries(player, *state);
        const size_t idx = static_cast<size_t>(state->ui.page * kCardsPerPage + localIdx);
        if (idx < entries.size())
        {
            const auto& e = entries[idx];
            state->ui.selectedItemIdx = static_cast<int>(idx);

            if (e.isDrillPicker)
            {
                if (state->ui.category == SkinCategory::Weapons)
                {
                    state->ui.editingDefIndex = e.defIndex;
                    LoadDraftFromProfile(player, *state);
                }
                else if (state->ui.category == SkinCategory::Knives)
                {
                    state->ui.editingKnifeDef = e.defIndex;
                    state->ui.draftExtras.knifeDef = e.defIndex;
                    state->ui.draftExtras.customKnifeModelId[0] = '\0';
                    ApplyDraftToProfile(player, *state);
                }
                else if (state->ui.category == SkinCategory::Gloves)
                {
                    state->ui.editingGloveDef = e.defIndex;
                }
                state->ui.drillLevel = 1;
                state->ui.page = 0;
                state->ui.searchQuery.clear();
                state->ui.selectedItemIdx = -1;
                if (m_studio) m_studio->UpdatePreview(player, *state, true);
                SyncStudioHud(player, *state);
                return;
            }

            if (state->ui.category == SkinCategory::Weapons)
            {
                state->ui.editingDefIndex = e.defIndex;
                state->ui.draftWeapon.defIndex = e.defIndex;
                state->ui.draftWeapon.paintKit = e.paintKit;
                state->ui.draftWeapon.customModelId[0] = '\0';
            }
            else if (state->ui.category == SkinCategory::Knives)
            {
                state->ui.draftExtras.knifeDef = e.defIndex;
                state->ui.draftExtras.knifePaint = e.paintKit;
                state->ui.draftExtras.customKnifeModelId[0] = '\0';
            }
            else if (state->ui.category == SkinCategory::Gloves)
            {
                state->ui.draftExtras.gloveDef = e.defIndex;
                state->ui.draftExtras.glovePaint = e.paintKit;
            }
            else if (state->ui.category == SkinCategory::Agents)
            {
                std::snprintf(state->ui.draftExtras.agentModel, sizeof(state->ui.draftExtras.agentModel), "%s", e.modelPath.c_str());
                state->ui.draftExtras.customAgentModelId[0] = '\0';
            }
            else if (state->ui.category == SkinCategory::Stickers)
            {
                state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].id = e.extraId;
            }
            else if (state->ui.category == SkinCategory::Charms)
            {
                state->ui.draftWeapon.charm.id = e.extraId;
            }
            else if (state->ui.category == SkinCategory::WorkshopModels)
            {
                if (e.defIndex >= 500)
                    std::snprintf(state->ui.draftExtras.customKnifeModelId, sizeof(state->ui.draftExtras.customKnifeModelId), "%s", e.customModelId.c_str());
                else
                    std::snprintf(state->ui.draftWeapon.customModelId, sizeof(state->ui.draftWeapon.customModelId), "%s", e.customModelId.c_str());
            }
            else if (e.favType == "music") state->ui.draftExtras.musicKit = static_cast<uint16_t>(e.extraId);
            else if (e.favType == "pin") state->ui.draftExtras.pinId = e.extraId;
            else if (e.favType == "patch") state->ui.draftExtras.patches[state->ui.activePatchSlot] = e.extraId;
            else if (e.favType == "graffiti") state->ui.draftExtras.graffitiId = e.extraId;

            ApplyDraftToProfile(player, *state);
        }
    }
    else if (id == "tab_general") state->ui.inspectorTab = StudioInspectorTab::General;
    else if (id == "tab_stickers") state->ui.inspectorTab = StudioInspectorTab::Stickers;
    else if (id == "tab_charm") state->ui.inspectorTab = StudioInspectorTab::Charm;
    else if (id == "st_browse") switchCategory(SkinCategory::Stickers);
    else if (id == "ch_browse") switchCategory(SkinCategory::Charms);
    else if (id == "cam_front" && m_studio) m_studio->SetFrontView(player, *state);
    else if (id == "cam_back" && m_studio) m_studio->SetBackView(player, *state);
    else if (id == "cam_reset" && m_studio) m_studio->ResetCamera(player, *state);
    else if (id == "rot_left" && m_studio) m_studio->RotateYaw(player, *state, -15.0f);
    else if (id == "rot_right" && m_studio) m_studio->RotateYaw(player, *state, 15.0f);
    else if (id == "tilt_down" && m_studio) m_studio->TiltPitch(player, *state, -10.0f);
    else if (id == "tilt_up" && m_studio) m_studio->TiltPitch(player, *state, 10.0f);
    else if (id == "zoom_in" && m_studio) m_studio->AdjustZoom(player, *state, -4.0f);
    else if (id == "zoom_out" && m_studio) m_studio->AdjustZoom(player, *state, 4.0f);
    else if (id == "btn_view_mode" && m_studio) m_studio->ToggleViewMode(player, *state);
    else if (id == "btn_orbit" && m_studio)
    {
        if (m_studio->IsPlayerDeadPreview(player))
        {
            NotifyToast(player, HudToastStyle::Info, "3D Orbit", "Canliyken 3D mouse orbit kullanilabilir.");
        }
        else
        {
            m_studio->SetOrbitMode(player, *state, true);
            if (auto* lay = EnsurePlayerHud(player))
            {
                const int slotIdx = player->GetSlot();
                if (slotIdx >= 0 && slotIdx < 64)
                    SetHudClass(m_playerHuds[slotIdx], lay, "studio_root", "orbit-active", true);
                lay->SetInputCaptureEnabled(false, player);
            }
        }
    }
    else if (id.rfind("float_seg_", 0) == 0 || id.rfind("wear_", 0) == 0 || id.rfind("float_nudge_", 0) == 0)
    {
        float& targetWear = (state->ui.category == SkinCategory::Knives) ? state->ui.draftExtras.knifeWear
                          : (state->ui.category == SkinCategory::Gloves) ? state->ui.draftExtras.gloveWear
                                                                         : state->ui.draftWeapon.wear;
        if (id.rfind("float_seg_", 0) == 0)
        {
            const int seg = std::atoi(id.c_str() + 10);
            targetWear = std::clamp((static_cast<float>(seg) + 0.5f) / 20.0f, 0.0001f, 1.0f);
        }
        else if (id == "wear_fn") targetWear = 0.015f;
        else if (id == "wear_mw") targetWear = 0.095f;
        else if (id == "wear_ft") targetWear = 0.220f;
        else if (id == "wear_ww") targetWear = 0.400f;
        else if (id == "wear_bs") targetWear = 0.780f;
        else if (id == "float_nudge_m01") targetWear = std::max(0.0001f, targetWear - 0.01f);
        else if (id == "float_nudge_m001") targetWear = std::max(0.0001f, targetWear - 0.001f);
        else if (id == "float_nudge_p001") targetWear = std::min(1.0f, targetWear + 0.001f);
        else if (id == "float_nudge_p01") targetWear = std::min(1.0f, targetWear + 0.01f);
        ApplyDraftToProfile(player, *state);
    }
    else if (id.rfind("seed_seg_", 0) == 0 || id.rfind("seed_nudge_", 0) == 0 || id == "seed_rand")
    {
        int32_t& targetSeed = (state->ui.category == SkinCategory::Knives) ? state->ui.draftExtras.knifeSeed
                            : (state->ui.category == SkinCategory::Gloves) ? state->ui.draftExtras.gloveSeed
                                                                           : state->ui.draftWeapon.seed;
        if (id.rfind("seed_seg_", 0) == 0)
        {
            const int seg = std::atoi(id.c_str() + 9);
            targetSeed = static_cast<int32_t>(std::round((static_cast<float>(seg) / 19.0f) * 1000.0f));
        }
        else if (id == "seed_nudge_m100") targetSeed = std::max(0, targetSeed - 100);
        else if (id == "seed_nudge_m10") targetSeed = std::max(0, targetSeed - 10);
        else if (id == "seed_nudge_m1") targetSeed = std::max(0, targetSeed - 1);
        else if (id == "seed_nudge_p1") targetSeed = std::min(1000, targetSeed + 1);
        else if (id == "seed_nudge_p10") targetSeed = std::min(1000, targetSeed + 10);
        else if (id == "seed_nudge_p100") targetSeed = std::min(1000, targetSeed + 100);
        else if (id == "seed_rand")
        {
            static std::mt19937 rng{ std::random_device{}() };
            targetSeed = static_cast<int32_t>(rng() % 1001);
        }
        ApplyDraftToProfile(player, *state);
    }
    else if (id == "seed_chat" || id == "ch_seed_chat" || id == "btn_nametag" || id == "btn_inspect")
    {
        if (id == "seed_chat") state->pendingPrompt = PendingChatPrompt::PatternSeed;
        else if (id == "ch_seed_chat") state->pendingPrompt = PendingChatPrompt::CharmSeed;
        else if (id == "btn_nametag") state->pendingPrompt = PendingChatPrompt::NameTag;
        else state->pendingPrompt = PendingChatPrompt::InspectUrl;

        const int slotIdx = player->GetSlot();
        if (slotIdx >= 0 && slotIdx < 64)
        {
            auto& hs = m_playerHuds[slotIdx];
            if (auto* lay = hs.layout.Get())
            {
                SetHudClass(hs, lay, "studio_root", "show", false);
                lay->SetInputCaptureEnabled(false, player);
            }
        }
        if (state->pendingPrompt == PendingChatPrompt::PatternSeed)
            player->PrintToChat("[S2M Skins] Chate 0-1000 arasi Pattern Seed yazin (iptal icin: iptal):");
        else if (state->pendingPrompt == PendingChatPrompt::CharmSeed)
            player->PrintToChat("[S2M Skins] Chate 1-99999 arasi Charm Seed yazin (iptal icin: iptal):");
        else if (state->pendingPrompt == PendingChatPrompt::NameTag)
            player->PrintToChat("[S2M Skins] Chate yeni NameTag yazin (temizlemek icin: temizle, iptal icin: iptal):");
        else
            player->PrintToChat("[S2M Skins] Chate Steam inspect linkini yapistirin (iptal icin: iptal):");
        return;
    }
    else if (id == "btn_stattrak")
    {
        if (state->ui.category == SkinCategory::Knives)
            state->ui.draftExtras.knifeStatTrak = !state->ui.draftExtras.knifeStatTrak;
        else
            state->ui.draftWeapon.statTrakEnabled = !state->ui.draftWeapon.statTrakEnabled;
        ApplyDraftToProfile(player, *state);
    }
    else if (id == "btn_fav_cur")
    {
        const auto entries = BuildCatalogEntries(player, *state);
        if (state->ui.selectedItemIdx >= 0 && state->ui.selectedItemIdx < static_cast<int>(entries.size()))
        {
            const auto& e = entries[state->ui.selectedItemIdx];
            ToggleFavorite(*state, e.favType, e.favKey);
            NotifyToast(player, HudToastStyle::Info, "Favoriler", "Favori durumu guncellendi.");
        }
    }
    else if (id.rfind("slot_", 0) == 0) { state->ui.activeStickerSlot = std::clamp(std::atoi(id.c_str() + 5), 0, 4); }
    else if (id == "st_clear") { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot] = {}; ApplyDraftToProfile(player, *state); }
    else if (id == "st_reset")
    {
        auto& st = state->ui.draftWeapon.stickers[state->ui.activeStickerSlot];
        st.offsetX = 0.0f; st.offsetY = 0.0f; st.rotation = 0.0f; st.scale = 1.0f; st.wear = 0.0f;
        ApplyDraftToProfile(player, *state);
    }
    else if (id.rfind("st_x_seg_", 0) == 0) { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetX = -0.5f + (std::atoi(id.c_str() + 9) / 15.0f); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("st_y_seg_", 0) == 0) { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetY = -0.5f + (std::atoi(id.c_str() + 9) / 11.0f); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("st_rot_seg_", 0) == 0) { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].rotation = static_cast<float>(std::atoi(id.c_str() + 11) * 15); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("st_scale_seg_", 0) == 0) { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].scale = 0.6f + std::atoi(id.c_str() + 13) * 0.1f; ApplyDraftToProfile(player, *state); }
    else if (id.rfind("st_wear_seg_", 0) == 0) { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].wear = std::atoi(id.c_str() + 12) / 9.0f; ApplyDraftToProfile(player, *state); }
    else if (id == "st_x_m") { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetX = std::max(-0.5f, state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetX - 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_x_p") { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetX = std::min(0.5f, state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetX + 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_y_m") { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetY = std::max(-0.5f, state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetY - 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_y_p") { state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetY = std::min(0.5f, state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].offsetY + 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_rot_m15") { auto& r = state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].rotation; r = std::fmod(r - 15.0f + 360.0f, 360.0f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_rot_m5") { auto& r = state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].rotation; r = std::fmod(r - 5.0f + 360.0f, 360.0f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_rot_p5") { auto& r = state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].rotation; r = std::fmod(r + 5.0f, 360.0f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_rot_p15") { auto& r = state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].rotation; r = std::fmod(r + 15.0f, 360.0f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_scale_m") { auto& s = state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].scale; s = std::max(0.6f, s - 0.1f); ApplyDraftToProfile(player, *state); }
    else if (id == "st_scale_p") { auto& s = state->ui.draftWeapon.stickers[state->ui.activeStickerSlot].scale; s = std::min(1.5f, s + 0.1f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_clear") { state->ui.draftWeapon.charm = {}; ApplyDraftToProfile(player, *state); }
    else if (id == "ch_reset") { state->ui.draftWeapon.charm.offsetX = 0; state->ui.draftWeapon.charm.offsetY = 0; state->ui.draftWeapon.charm.offsetZ = 0; state->ui.draftWeapon.charm.seed = 1; ApplyDraftToProfile(player, *state); }
    else if (id.rfind("ch_x_seg_", 0) == 0) { state->ui.draftWeapon.charm.offsetX = -0.5f + (std::atoi(id.c_str() + 9) / 15.0f); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("ch_y_seg_", 0) == 0) { state->ui.draftWeapon.charm.offsetY = -0.5f + (std::atoi(id.c_str() + 9) / 11.0f); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("ch_z_seg_", 0) == 0) { state->ui.draftWeapon.charm.offsetZ = -0.5f + (std::atoi(id.c_str() + 9) / 10.0f); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("ch_seed_seg_", 0) == 0) { state->ui.draftWeapon.charm.seed = std::max(1u, static_cast<uint32_t>(std::round((std::atoi(id.c_str() + 12) / 15.0f) * 99999.0f))); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_x_m") { state->ui.draftWeapon.charm.offsetX = std::max(-0.5f, state->ui.draftWeapon.charm.offsetX - 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_x_p") { state->ui.draftWeapon.charm.offsetX = std::min(0.5f, state->ui.draftWeapon.charm.offsetX + 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_y_m") { state->ui.draftWeapon.charm.offsetY = std::max(-0.5f, state->ui.draftWeapon.charm.offsetY - 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_y_p") { state->ui.draftWeapon.charm.offsetY = std::min(0.5f, state->ui.draftWeapon.charm.offsetY + 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_z_m") { state->ui.draftWeapon.charm.offsetZ = std::max(-0.5f, state->ui.draftWeapon.charm.offsetZ - 0.1f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_z_p") { state->ui.draftWeapon.charm.offsetZ = std::min(0.5f, state->ui.draftWeapon.charm.offsetZ + 0.1f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_seed_m500") { state->ui.draftWeapon.charm.seed = (state->ui.draftWeapon.charm.seed > 500) ? state->ui.draftWeapon.charm.seed - 500 : 1; ApplyDraftToProfile(player, *state); }
    else if (id == "ch_seed_p500") { state->ui.draftWeapon.charm.seed = std::min(99999u, state->ui.draftWeapon.charm.seed + 500); ApplyDraftToProfile(player, *state); }
    else if (id == "btn_share")
    {
        const std::string code = InspectCodec::EncodeShareCode(state->ActiveProfile());
        state->ActiveProfile().shareCode = code;
        state->dirty = true;
        char msg[256];
        std::snprintf(msg, sizeof(msg), "[S2M Skins] Paylasim Kodunuz: %s (!loadout import <kod>)", code.c_str());
        player->PrintToChat(msg);
        NotifyToast(player, HudToastStyle::Success, "Paylasim Kodu", code.c_str());
    }
    else if (id == "btn_apply")
    {
        ApplyDraftToProfile(player, *state);
        NotifyToast(player, HudToastStyle::Success, "Uygulandi", "Kozmetik seciminiz anlik uygulandi.");
    }
    else if (id == "btn_reset_all")
    {
        state->ui.draftWeapon.wear = 0.042f;
        state->ui.draftWeapon.seed = 0;
        state->ui.draftWeapon.nameTag[0] = '\0';
        std::memset(state->ui.draftWeapon.stickers, 0, sizeof(state->ui.draftWeapon.stickers));
        state->ui.draftWeapon.charm = {};
        ApplyDraftToProfile(player, *state);
        NotifyToast(player, HudToastStyle::Neutral, "Sifirlandi", "Silah ozellestirmesi sifirlandi.");
    }

    SyncStudioHud(player, *state);
}

void UiController::OpenHtmlMenu(CCSPlayerController* player, SkinCategory cat)
{
    if (!player || !g_pSource2ModMenus || !m_storage) return;
    auto& state = m_storage->GetOrCreatePlayerState(player->GetSteamID(), player->GetSlot(), UiMode::Html);
    state.ui.category = cat;
    const uint16_t held = GetHeldWeaponDefIndex(player);
    if (IsCatalogWeaponDef(held))
    {
        state.ui.editingDefIndex = held;
        state.ui.drillLevel = 1;
    }
    else
    {
        state.ui.drillLevel = 0;
    }
    LoadDraftFromProfile(player, state);

    auto menu = std::make_unique<CenterHtmlMenu>("S2M WeaponSkins // Hizli Menu");
    const auto entries = BuildCatalogEntries(player, state);

    for (size_t i = 0; i < entries.size() && i < 30; ++i)
    {
        const auto e = entries[i];
        std::string label = e.title + " | " + e.subtitle + (e.equipped ? " [TAKILI]" : "");
        menu->AddMenuOption(label, [this, e](CCSPlayerController* p, ChatMenuOption&) {
            if (!p || !m_storage) return;
            auto* st = m_storage->GetPlayerState(p->GetSteamID());
            if (!st) return;
            if (e.isDrillPicker)
            {
                if (st->ui.category == SkinCategory::Weapons) st->ui.editingDefIndex = e.defIndex;
                else if (st->ui.category == SkinCategory::Knives) st->ui.editingKnifeDef = e.defIndex;
                else if (st->ui.category == SkinCategory::Gloves) st->ui.editingGloveDef = e.defIndex;
                st->ui.drillLevel = 1;
                OpenHtmlMenu(p, st->ui.category);
                return;
            }
            if (st->ui.category == SkinCategory::Weapons)
            {
                st->ui.draftWeapon.defIndex = e.defIndex;
                st->ui.draftWeapon.paintKit = e.paintKit;
            }
            else if (st->ui.category == SkinCategory::Knives)
            {
                st->ui.draftExtras.knifeDef = e.defIndex;
                st->ui.draftExtras.knifePaint = e.paintKit;
            }
            else if (st->ui.category == SkinCategory::Gloves)
            {
                st->ui.draftExtras.gloveDef = e.defIndex;
                st->ui.draftExtras.glovePaint = e.paintKit;
            }
            else if (st->ui.category == SkinCategory::Agents)
            {
                std::snprintf(st->ui.draftExtras.agentModel, sizeof(st->ui.draftExtras.agentModel), "%s", e.modelPath.c_str());
            }
            else if (st->ui.category == SkinCategory::Stickers)
            {
                st->ui.draftWeapon.stickers[st->ui.activeStickerSlot].id = e.extraId;
            }
            else if (st->ui.category == SkinCategory::Charms)
            {
                st->ui.draftWeapon.charm.id = e.extraId;
            }
            ApplyDraftToProfile(p, *st);
            NotifyToast(p, HudToastStyle::Success, "Uygulandi", e.subtitle.c_str());
        });
    }

    CenterHtmlMenu* raw = menu.get();
    m_activeHtmlMenus.push_back(std::move(menu));
    if (m_activeHtmlMenus.size() > 64)
        m_activeHtmlMenus.erase(m_activeHtmlMenus.begin());
    g_pSource2ModMenus->OpenCenterHtmlMenu(player, raw);
}

HookReturn<void> UiController::OnPlayerChat(PlayerChatContext& ctx, bool post)
{
    (void)post;
    if (!ctx.controller || !ctx.message || !m_storage)
        return Action::Ignore;

    auto* state = m_storage->GetPlayerState(ctx.controller->GetSteamID());
    if (!state || state->pendingPrompt == PendingChatPrompt::None)
        return Action::Ignore;

    const PendingChatPrompt mode = state->pendingPrompt;
    state->pendingPrompt = PendingChatPrompt::None;
    const std::string line(ctx.message);
    const std::string lowerLine = ToLowerAscii(line);

    if (lowerLine == "iptal" || lowerLine == "cancel")
    {
        ReopenAfterPrompt(ctx.controller, *state);
        return Action::Supersede;
    }

    if (mode == PendingChatPrompt::Search)
    {
        if (lowerLine == "temizle" || lowerLine == "clear")
            state->ui.searchQuery.clear();
        else
            state->ui.searchQuery = line;
        state->ui.page = 0;
        ReopenAfterPrompt(ctx.controller, *state);
        return Action::Supersede;
    }

    if (mode == PendingChatPrompt::PatternSeed)
    {
        const int32_t seedVal = std::clamp(std::atoi(line.c_str()), 0, 1000);
        if (state->ui.category == SkinCategory::Knives) state->ui.draftExtras.knifeSeed = seedVal;
        else if (state->ui.category == SkinCategory::Gloves) state->ui.draftExtras.gloveSeed = seedVal;
        else state->ui.draftWeapon.seed = seedVal;
        ApplyDraftToProfile(ctx.controller, *state);
        NotifyToast(ctx.controller, HudToastStyle::Success, "Pattern Seed", line.c_str());
    }
    else if (mode == PendingChatPrompt::CharmSeed)
    {
        state->ui.draftWeapon.charm.seed = static_cast<uint32_t>(std::clamp(std::atoi(line.c_str()), 1, 99999));
        ApplyDraftToProfile(ctx.controller, *state);
        NotifyToast(ctx.controller, HudToastStyle::Success, "Charm Seed", line.c_str());
    }
    else if (mode == PendingChatPrompt::NameTag)
    {
        char* targetTag = (state->ui.category == SkinCategory::Knives) ? state->ui.draftExtras.knifeNameTag : state->ui.draftWeapon.nameTag;
        if (lowerLine == "temizle" || lowerLine == "clear")
            targetTag[0] = '\0';
        else
            std::snprintf(targetTag, 32, "%s", line.c_str());
        ApplyDraftToProfile(ctx.controller, *state);
        NotifyToast(ctx.controller, HudToastStyle::Success, "NameTag", targetTag[0] ? targetTag : "Temizlendi");
    }
    else if (mode == PendingChatPrompt::InspectUrl)
    {
        if (auto dec = InspectCodec::DecodeInspectLink(line))
        {
            state->ui.category = IsKnifeDef(dec->defIndex) ? SkinCategory::Knives : SkinCategory::Weapons;
            state->ui.drillLevel = 1;
            if (IsKnifeDef(dec->defIndex))
            {
                state->ui.editingKnifeDef = dec->defIndex;
                state->ui.draftExtras.knifeDef = dec->defIndex;
                state->ui.draftExtras.knifePaint = dec->paintKit;
                state->ui.draftExtras.knifeWear = dec->wear;
                state->ui.draftExtras.knifeSeed = dec->seed;
                state->ui.draftExtras.knifeStatTrak = dec->hasStatTrak;
                state->ui.draftExtras.knifeStatTrakKills = dec->statTrakKills;
                std::snprintf(state->ui.draftExtras.knifeNameTag, sizeof(state->ui.draftExtras.knifeNameTag), "%s", dec->customName.c_str());
            }
            else
            {
                state->ui.editingDefIndex = dec->defIndex;
                state->ui.draftWeapon.defIndex = dec->defIndex;
                state->ui.draftWeapon.paintKit = dec->paintKit;
                state->ui.draftWeapon.wear = dec->wear;
                state->ui.draftWeapon.seed = dec->seed;
                state->ui.draftWeapon.statTrakEnabled = dec->hasStatTrak;
                state->ui.draftWeapon.statTrakKills = dec->statTrakKills;
                std::snprintf(state->ui.draftWeapon.nameTag, sizeof(state->ui.draftWeapon.nameTag), "%s", dec->customName.c_str());
                for (int i = 0; i < 5; ++i) state->ui.draftWeapon.stickers[i] = dec->stickers[i];
                state->ui.draftWeapon.charm = dec->charm;
            }
            ApplyDraftToProfile(ctx.controller, *state);
            NotifyToast(ctx.controller, HudToastStyle::Success, "Inspect", "Skin ve stickerlar iceri aktarildi.");
        }
        else
        {
            NotifyToast(ctx.controller, HudToastStyle::Danger, "Inspect", "Gecersiz veya desteklenmeyen inspect linki.");
        }
    }

    ReopenAfterPrompt(ctx.controller, *state);
    return Action::Supersede;
}

void UiController::RegisterCommands()
{
    if (!g_pSource2ModCommands) return;

    auto bindStudio = [&](const char* cmd, SkinCategory cat) {
        g_pSource2ModCommands->RegisterConCommand(cmd, [this, cat](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
            CmdOpenStudio(ctx, args, cat);
        });
    };

    bindStudio("ws", SkinCategory::Weapons);
    bindStudio("skins", SkinCategory::Weapons);
    bindStudio("knife", SkinCategory::Knives);
    bindStudio("bicak", SkinCategory::Knives);
    bindStudio("gloves", SkinCategory::Gloves);
    bindStudio("eldiven", SkinCategory::Gloves);
    bindStudio("sticker", SkinCategory::Stickers);
    bindStudio("charm", SkinCategory::Charms);
    bindStudio("music", SkinCategory::MusicKits);
    bindStudio("pin", SkinCategory::Pins);
    bindStudio("graffiti", SkinCategory::Graffiti);

    g_pSource2ModCommands->RegisterConCommand("float", [this](const auto& c, const auto& a, bool) { CmdSetFloat(c, a); });
    g_pSource2ModCommands->RegisterConCommand("seed", [this](const auto& c, const auto& a, bool) { CmdSetSeed(c, a); });
    g_pSource2ModCommands->RegisterConCommand("nametag", [this](const auto& c, const auto& a, bool) { CmdSetNameTag(c, a); });
    g_pSource2ModCommands->RegisterConCommand("inspect", [this](const auto& c, const auto& a, bool) { CmdInspectLink(c, a); });
    g_pSource2ModCommands->RegisterConCommand("copy", [this](const auto& c, const auto& a, bool) { CmdCopyPlayer(c, a); });
    g_pSource2ModCommands->RegisterConCommand("loadout", [this](const auto& c, const auto& a, bool) { CmdLoadout(c, a); });
    g_pSource2ModCommands->RegisterConCommand("shuffle", [this](const auto& c, const auto& a, bool) { CmdToggleShuffle(c, a); });
    g_pSource2ModCommands->RegisterConCommand("agents", [this](const auto& c, const auto& a, bool) { CmdAgents(c, a); });
    g_pSource2ModCommands->RegisterConCommand("ajan", [this](const auto& c, const auto& a, bool) { CmdAgents(c, a); });
    g_pSource2ModCommands->RegisterConCommand("wp", [this](const auto& c, const auto& a, bool) { CmdReloadMe(c, a); });
    g_pSource2ModCommands->RegisterConCommand("s2m_skins_reload", [this](const auto& c, const auto& a, bool) { CmdAdminReload(c, a); }, "s2m_skins.admin");
    g_pSource2ModCommands->RegisterConCommand("s2m_skins_catalog_stats", [this](const auto& c, const auto& a, bool) { CmdCatalogStats(c, a); }, "s2m_skins.admin");
}

void UiController::CmdOpenStudio(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, SkinCategory cat)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player) return;

    if (cat == SkinCategory::Graffiti && args.ArgC() >= 2 && std::string(args.Arg(1)) == "spray")
    {
        if (m_applier) m_applier->SpawnGraffiti(player);
        return;
    }

    if (cat == SkinCategory::Charms && args.ArgC() >= 3 && std::string(args.Arg(1)) == "seed" && m_storage)
    {
        auto* state = m_storage->GetPlayerState(player->GetSteamID());
        if (state)
        {
            const uint16_t held = GetHeldWeaponDefIndex(player);
            if (IsCatalogWeaponDef(held))
                state->ui.editingDefIndex = held;
            LoadDraftFromProfile(player, *state);
            state->ui.draftWeapon.charm.seed = static_cast<uint32_t>(std::clamp(std::atoi(args.Arg(2)), 1, 99999));
            ApplyDraftToProfile(player, *state);
            NotifyToast(player, HudToastStyle::Success, "Charm Seed", args.Arg(2));
            return;
        }
    }

    OpenStudio(player, cat);
}

void UiController::CmdSetFloat(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage) return;
    if (args.ArgC() < 2) { OpenStudio(player, SkinCategory::Weapons); return; }

    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;
    const uint16_t held = GetHeldWeaponDefIndex(player);
    if (IsCatalogWeaponDef(held))
        state->ui.editingDefIndex = held;
    LoadDraftFromProfile(player, *state);
    state->ui.draftWeapon.wear = std::clamp(std::strtof(args.Arg(1), nullptr), 0.0001f, 1.0f);
    ApplyDraftToProfile(player, *state);
    NotifyToast(player, HudToastStyle::Success, "Float", args.Arg(1));
}

void UiController::CmdSetSeed(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage) return;
    if (args.ArgC() < 2) { OpenStudio(player, SkinCategory::Weapons); return; }

    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;
    const uint16_t held = GetHeldWeaponDefIndex(player);
    if (IsCatalogWeaponDef(held))
        state->ui.editingDefIndex = held;
    LoadDraftFromProfile(player, *state);
    state->ui.draftWeapon.seed = std::clamp(std::atoi(args.Arg(1)), 0, 1000);
    ApplyDraftToProfile(player, *state);
    NotifyToast(player, HudToastStyle::Success, "Pattern Seed", args.Arg(1));
}

void UiController::CmdSetNameTag(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;

    const uint16_t held = GetHeldWeaponDefIndex(player);
    if (IsCatalogWeaponDef(held))
        state->ui.editingDefIndex = held;
    LoadDraftFromProfile(player, *state);
    std::snprintf(state->ui.draftWeapon.nameTag, sizeof(state->ui.draftWeapon.nameTag), "%s", args.ArgC() >= 2 ? args.ArgS() : "");
    ApplyDraftToProfile(player, *state);
    NotifyToast(player, HudToastStyle::Success, "NameTag", state->ui.draftWeapon.nameTag[0] ? state->ui.draftWeapon.nameTag : "Temizlendi");
}

void UiController::CmdInspectLink(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage || args.ArgC() < 2) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;

    auto dec = InspectCodec::DecodeInspectLink(args.ArgS());
    if (!dec)
    {
        NotifyToast(player, HudToastStyle::Danger, "Inspect", "Gecersiz inspect linki.");
        return;
    }

    state->ui.editingDefIndex = dec->defIndex;
    state->ui.draftWeapon.defIndex = dec->defIndex;
    state->ui.draftWeapon.paintKit = dec->paintKit;
    state->ui.draftWeapon.wear = dec->wear;
    state->ui.draftWeapon.seed = dec->seed;
    state->ui.draftWeapon.statTrakEnabled = dec->hasStatTrak;
    state->ui.draftWeapon.statTrakKills = dec->statTrakKills;
    std::snprintf(state->ui.draftWeapon.nameTag, sizeof(state->ui.draftWeapon.nameTag), "%s", dec->customName.c_str());
    for (int i = 0; i < 5; ++i) state->ui.draftWeapon.stickers[i] = dec->stickers[i];
    state->ui.draftWeapon.charm = dec->charm;
    ApplyDraftToProfile(player, *state);
    NotifyToast(player, HudToastStyle::Success, "Inspect", "Skin ve tum sticker/charm eklendi.");
}

void UiController::CmdCopyPlayer(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage || !g_pSource2ModTargeting || args.ArgC() < 2) return;

    std::vector<CPlayerSlot> targets;
    Source2ModTargetName tName;
    int n = g_pSource2ModTargeting->ProcessTargetString(args.Arg(1), ctx.GetPlayerSlot(), SOURCE2MOD_TARGET_NO_MULTI | SOURCE2MOD_TARGET_NO_IMMUNITY, targets, &tName);
    if (n <= 0 || targets.empty())
    {
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Hedef oyuncu bulunamadi.");
        return;
    }

    auto* targetCtrl = CCSPlayerController::FromSlot(targets[0]);
    if (!targetCtrl) return;

    auto* srcState = m_storage->GetPlayerState(targetCtrl->GetSteamID());
    auto* dstState = m_storage->GetPlayerState(player->GetSteamID());
    if (!srcState || !dstState) return;

    const auto& srcProf = srcState->ActiveProfile();
    auto& dstProf = dstState->ActiveProfile();
    dstProf.weaponsT = srcProf.weaponsT;
    dstProf.weaponsCT = srcProf.weaponsCT;
    dstProf.extrasT = srcProf.extrasT;
    dstProf.extrasCT = srcProf.extrasCT;
    dstState->dirty = true;
    if (m_applier)
    {
        m_applier->ApplySpawnCosmetics(player);
        m_applier->RefreshAllHeldWeapons(player, true);
    }
    NotifyToast(player, HudToastStyle::Success, "Kopyalandi", targetCtrl->GetPlayerName());
}

void UiController::CmdLoadout(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;

    if (args.ArgC() >= 2 && std::string(args.Arg(1)) == "share")
    {
        const std::string code = InspectCodec::EncodeShareCode(state->ActiveProfile());
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Loadout Paylasim Kodu: %s", code.c_str());
        return;
    }

    if (args.ArgC() >= 3 && std::string(args.Arg(1)) == "import")
    {
        if (auto prof = InspectCodec::DecodeShareCode(args.Arg(2)))
        {
            const int64_t keepId = state->ActiveProfile().dbId;
            const int keepSlot = state->ActiveProfile().slotIndex;
            state->ActiveProfile() = *prof;
            state->ActiveProfile().dbId = keepId;
            state->ActiveProfile().slotIndex = keepSlot;
            state->dirty = true;
            if (m_applier)
            {
                m_applier->ApplySpawnCosmetics(player);
                m_applier->RefreshAllHeldWeapons(player, true);
            }
            NotifyToast(player, HudToastStyle::Success, "Loadout", "Paylasim kodu iceri aktarildi.");
        }
        else
        {
            NotifyToast(player, HudToastStyle::Danger, "Loadout", "Gecersiz paylasim kodu.");
        }
        return;
    }

    OpenStudio(player, SkinCategory::Weapons);
}

void UiController::CmdToggleShuffle(const Source2ModCommandContext& ctx, const Source2ModCommandArgs&)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;
    state->shuffleEnabled = !state->shuffleEnabled;
    state->dirty = true;
    NotifyToast(player, HudToastStyle::Info, "Shuffle", state->shuffleEnabled ? "Acik" : "Kapali");
}

void UiController::CmdAgents(const Source2ModCommandContext& ctx, const Source2ModCommandArgs&)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player) return;
    OpenStudio(player, SkinCategory::Agents);
}

void UiController::CmdReloadMe(const Source2ModCommandContext& ctx, const Source2ModCommandArgs&)
{
    auto* player = CCSPlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage) return;
    const uint64_t sid = player->GetSteamID();
    m_storage->LoadPlayerAsync(sid, player->GetSlot(), m_config ? m_config->Config().studio.defaultUiMode : UiMode::Studio,
        [this](uint64_t loadedSid) {
            if (auto* p = CCSPlayerController::FromSteamId(loadedSid))
            {
                if (m_applier)
                {
                    m_applier->ApplySpawnCosmetics(p);
                    m_applier->RefreshAllHeldWeapons(p, true);
                }
                NotifyToast(p, HudToastStyle::Success, "Yenilendi", "Envanter veritabanindan yuklendi.");
            }
        });
}

void UiController::CmdAdminReload(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    if (!m_storage) return;
    if (args.ArgC() < 2)
    {
        REPLY_TO_COMMAND(ctx, "Kullanim: s2m_skins_reload <SteamID64|all>");
        return;
    }
    const std::string arg = args.Arg(1);
    if (arg == "all")
    {
        if (GetGlobalVars())
        {
            for (int i = 0; i < GetGlobalVars()->maxClients; ++i)
            {
                if (auto* p = CCSPlayerController::FromSlot(i); p && !p->IsBot() && p->IsConnected())
                {
                    m_storage->LoadPlayerAsync(p->GetSteamID(), i, UiMode::Studio, [this](uint64_t sid) {
                        if (auto* pc = CCSPlayerController::FromSteamId(sid); pc && m_applier)
                        {
                            m_applier->ApplySpawnCosmetics(pc);
                            m_applier->RefreshAllHeldWeapons(pc, true);
                        }
                    });
                }
            }
        }
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Tum oyuncular yeniden yukleniyor.");
        return;
    }

    const uint64_t sid = std::strtoull(arg.c_str(), nullptr, 10);
    if (auto* p = CCSPlayerController::FromSteamId(sid))
    {
        m_storage->LoadPlayerAsync(sid, p->GetSlot(), UiMode::Studio, [this](uint64_t loadedSid) {
            if (auto* pc = CCSPlayerController::FromSteamId(loadedSid); pc && m_applier)
            {
                m_applier->ApplySpawnCosmetics(pc);
                m_applier->RefreshAllHeldWeapons(pc, true);
            }
        });
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Oyuncu %llu yenileniyor.", static_cast<unsigned long long>(sid));
    }
}

void UiController::CmdCatalogStats(const Source2ModCommandContext& ctx, const Source2ModCommandArgs&)
{
    if (!m_catalog) return;
    REPLY_TO_COMMAND(ctx,
                     "[S2M Skins] Katalog: %zu silah, %zu bicak, %zu eldiven, %zu skin, %zu sticker, %zu charm, %zu patch, %zu grafiti, %zu ajan, %zu muzik, %zu pin, %zu workshop",
                     m_catalog->Weapons().size(), m_catalog->Knives().size(), m_catalog->Gloves().size(),
                     m_catalog->PaintKits().size(), m_catalog->Stickers().size(), m_catalog->Charms().size(),
                     m_catalog->Patches().size(), m_catalog->Graffiti().size(),
                     m_catalog->Agents().size(), m_catalog->MusicKits().size(), m_catalog->Pins().size(),
                     m_catalog->WorkshopModels().size());
}

} // namespace s2m_weaponskins
