#include "ui_controller.h"

#include "../inspect_codec/inspect_codec.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModTransmit.h>
#include <source2mod/sdk/schema/classes/CAttributeContainer.h>
#include <source2mod/sdk/schema/classes/CBaseEntity.h>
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

constexpr int kVitrinCardsPerPage = 5;
constexpr int kGridCardsPerPage = 15;
constexpr int kMaxCardSlots = 15;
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

const char* RarityLabel(EconRarity r)
{
    switch (r)
    {
        case EconRarity::Ancient: return "COVERT";
        case EconRarity::Legendary: return "CLASSIFIED";
        case EconRarity::Mythical: return "RESTRICTED";
        case EconRarity::Rare: return "MIL-SPEC";
        case EconRarity::Immortal: return "EXTRAORDINARY";
        default: return "STANDART";
    }
}

bool MatchesRarityFilter(EconRarity r, int filter)
{
    if (filter == 0) return true;
    if (filter == 1) return r == EconRarity::Ancient || r == EconRarity::Immortal;
    if (filter == 2) return r == EconRarity::Legendary;
    if (filter == 3) return r == EconRarity::Mythical;
    if (filter == 4) return r == EconRarity::Rare || r == EconRarity::Uncommon || r == EconRarity::Common;
    return true;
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

int ResolveEditTeam(CCSPlayerController* player, const PlayerSkinState& state)
{
    if (state.ui.editTeam == kTeamT) return kTeamT;
    if (state.ui.editTeam == kTeamCT) return kTeamCT;
    if (player && static_cast<int>(player->GetTeam()) == kTeamCT)
        return kTeamCT;
    return kTeamT;
}

std::string MakeFavoriteKey(uint16_t defIndex, int32_t paintKit)
{
    return (paintKit > 0)
               ? (std::to_string(defIndex) + ":" + std::to_string(paintKit))
               : std::to_string(defIndex);
}

bool HasAnyWeaponFavorite(const PlayerSkinState& st, uint16_t defIndex)
{
    const std::string prefix = std::to_string(defIndex) + ":";
    for (const auto& f : st.favorites)
    {
        if (f.itemType == "weapon" && f.itemKey.rfind(prefix, 0) == 0)
            return true;
    }
    return false;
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

bool MatchesKnifeSubFilter(const CatalogWeaponDef& k, int subFilter)
{
    if (subFilter <= 0) return true;
    const std::string low = ToLowerAscii(k.designerName + " " + k.displayName);
    switch (subFilter)
    {
        case 1: return k.defIndex == 507 || low.find("karambit") != std::string::npos;
        case 2: return k.defIndex == 515 || low.find("butterfly") != std::string::npos;
        case 3: return k.defIndex == 508 || low.find("m9") != std::string::npos;
        case 4: return k.defIndex == 523 || low.find("talon") != std::string::npos;
        case 5: return k.defIndex == 525 || low.find("skeleton") != std::string::npos;
        case 6: return k.defIndex == 500 || (low.find("bayonet") != std::string::npos && low.find("m9") == std::string::npos);
        default: return true;
    }
}

bool MatchesGloveSubFilter(const CatalogWeaponDef& g, int subFilter)
{
    if (subFilter <= 0) return true;
    const std::string low = ToLowerAscii(g.designerName + " " + g.displayName);
    switch (subFilter)
    {
        case 1: return g.defIndex == 5030 || low.find("sport") != std::string::npos;
        case 2: return g.defIndex == 5034 || low.find("specialist") != std::string::npos;
        case 3: return g.defIndex == 5031 || low.find("driver") != std::string::npos || low.find("slick") != std::string::npos;
        case 4: return g.defIndex == 5032 || low.find("handwrap") != std::string::npos || low.find("hand wrap") != std::string::npos;
        case 5: return g.defIndex == 5033 || low.find("moto") != std::string::npos;
        case 6: return g.defIndex == 5035 || low.find("hydra") != std::string::npos;
        default: return true;
    }
}

uint16_t KnifeDefForSubFilter(int subFilter)
{
    switch (subFilter)
    {
        case 1: return 507;
        case 2: return 515;
        case 3: return 508;
        case 4: return 523;
        case 5: return 525;
        case 6: return 500;
        default: return 0;
    }
}

uint16_t GloveDefForSubFilter(int subFilter)
{
    switch (subFilter)
    {
        case 1: return 5030;
        case 2: return 5034;
        case 3: return 5031;
        case 4: return 5032;
        case 5: return 5033;
        case 6: return 5035;
        default: return 0;
    }
}

const char* TrackPrefixForIdx(int trackIdx)
{
    switch (trackIdx)
    {
        case 0: return "Music.MVPAnthem.";
        case 1: return "Music.MainMenu.";
        case 2: return "Music.StartRound.";
        case 3: return "Music.BombPlanted.";
        case 4: return "Music.BombTenSecCount.";
        default: return nullptr;
    }
}

// Catalog entries carry a cheap "deferred" icon spec; the SHA-256 econ class is
// computed only for the 5/15 cards actually rendered on the current page.
std::string DeferWeaponIcon(uint16_t defIndex, int32_t paintKit)
{
    return "@w:" + std::to_string(defIndex) + ":" + std::to_string(paintKit);
}

std::string DeferImageIcon(const std::string& imageKey)
{
    return imageKey.empty() ? std::string() : "@k:" + imageKey;
}

std::string ResolveIconClass(const EconCatalog* catalog, const std::string& spec, bool allowSyntheticFallback)
{
    if (spec.size() < 3 || spec[0] != '@')
        return spec;
    if (spec.compare(0, 3, "@k:") == 0)
        return EconCatalog::ComputeEconCssClass(std::string_view(spec).substr(3));
    if (spec.compare(0, 3, "@w:") == 0 && catalog)
    {
        char* end = nullptr;
        const unsigned long def = std::strtoul(spec.c_str() + 3, &end, 10);
        const long paint = (end && *end == ':') ? std::strtol(end + 1, nullptr, 10) : 0;
        return catalog->GetWeaponSkinIconClass(static_cast<uint16_t>(def), static_cast<int32_t>(paint), allowSyntheticFallback);
    }
    return {};
}

constexpr int kHudPrewarmIntervalFrames = 32;

} // namespace

void UiController::Initialize(ConfigManager* config,
                              EconCatalog* catalog,
                              StorageManager* storage,
                              SkinApplier* applier)
{
    m_config = config;
    m_catalog = catalog;
    m_storage = storage;
    m_applier = applier;

    RegisterCommands();

    if (g_pSource2ModHooks)
    {
        m_hChatHook = g_pSource2ModHooks->Hook(
            HookPoint::PlayerChat, HookTarget::All(),
            [this](PlayerChatContext& ctx, bool post) { return OnPlayerChat(ctx, post); },
            false);
        m_hTakeDamageHook = g_pSource2ModHooks->Hook(
            HookPoint::TakeDamage, HookTarget::All(),
            [this](TakeDamageContext& ctx, bool post) { return OnTakeDamage(ctx, post); },
            true);
        m_hGameFrameHook = g_pSource2ModHooks->Hook(
            HookPoint::GameFrame, HookTarget::All(),
            [this](GameFrameContext&, bool) -> HookReturn<void> {
                PrewarmPlayerHuds();
                return Action::Ignore;
            },
            true);
    }
}

void UiController::PrewarmPlayerHuds()
{
    FlushRetiredHtmlMenus();

    if (!g_pSource2ModEntities || !g_pSource2ModEntities->GetGameRules())
    {
        m_mapReadyFrames = 0;
        return;
    }
    if (m_mapReadyFrames < 2)
    {
        ++m_mapReadyFrames;
        return;
    }

    // Spawn each human player's armory layout ahead of time (one per pass), so
    // the client has the panel loaded before the first !ws and the expensive
    // first-use work (entity spawn + CCSCustomHudLayoutState signature lookups)
    // never runs inside the chat command handler.
    if (++m_prewarmFrame < kHudPrewarmIntervalFrames)
        return;
    m_prewarmFrame = 0;

    if (!m_config || m_config->Config().studio.defaultUiMode != UiMode::Panorama)
        return;
    CGlobalVars* gv = g_pSource2ModAPI ? g_pSource2ModAPI->GetGlobalVars() : nullptr;
    const int maxClients = (gv && gv->maxClients > 0) ? std::min<int>(static_cast<int>(gv->maxClients), 64) : 64;
    for (int i = 0; i < maxClients; ++i)
    {
        if (m_playerHuds[i].layout.Get())
            continue;
        auto* p = CBasePlayerController::FromSlot(i);
        if (!p || p->IsBot() || !p->IsConnected() || p->GetSteamID() == 0)
            continue;
        if (m_storage)
        {
            if (auto* st = m_storage->GetPlayerState(p->GetSteamID()); st && st->preferredUiMode == UiMode::Html)
                continue;
        }
        EnsurePlayerHud(p);
        return; // at most one spawn per pass
    }
}

void UiController::Shutdown()
{
    if (g_pSource2ModHooks)
    {
        if (m_hChatHook)
        {
            g_pSource2ModHooks->Unhook(m_hChatHook);
            m_hChatHook = 0;
        }
        if (m_hTakeDamageHook)
        {
            g_pSource2ModHooks->Unhook(m_hTakeDamageHook);
            m_hTakeDamageHook = 0;
        }
        if (m_hGameFrameHook)
        {
            g_pSource2ModHooks->Unhook(m_hGameFrameHook);
            m_hGameFrameHook = 0;
        }
    }
    for (int i = 0; i < 64; ++i)
        DestroyPlayerHud(i);
    if (g_pSource2ModMenus)
    {
        for (auto& m : m_playerHtmlMenus)
        {
            if (m)
                g_pSource2ModMenus->CloseMenu(m.get());
        }
        for (auto& m : m_retiredHtmlMenus)
        {
            if (m)
                g_pSource2ModMenus->CloseMenu(m.get());
        }
    }
    for (auto& m : m_playerHtmlMenus)
        m.reset();
    m_retiredHtmlMenus.clear();
}

void UiController::OnAllPluginsLoaded()
{
    if (!g_pSource2ModAPI) return;
    int ret = SOURCE2MOD_IFACE_FAILED;
    GET_SOURCE2MOD_IFACE(m_customHudMgr, ICustomhudManager, CUSTOMHUD_MANAGER_INTERFACE_VERSION, ret, &m_customHudMgrPluginId);
    if (ret != SOURCE2MOD_IFACE_OK || !m_customHudMgr)
    {
        m_customHudMgr = nullptr;
        m_customHudMgrPluginId = 0;
        SOURCE2MOD_LOG("CustomhudManager_s2m (%s) bulunamadi; bildirimler chat uzerinden gonderilecek (menuler yerel HTML/Armory ile calisir).\n",
                       CUSTOMHUD_MANAGER_INTERFACE_VERSION);
    }
    else
    {
        SOURCE2MOD_LOG("CustomhudManager_s2m (%s) baglandi (pluginId=%d).\n",
                       CUSTOMHUD_MANAGER_INTERFACE_VERSION, m_customHudMgrPluginId);
    }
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
    for (auto& m : m_playerHtmlMenus)
        m.reset();
    m_retiredHtmlMenus.clear();
    m_sentPanoramaHint.fill(false);
    m_prewarmFrame = 0;
    m_mapReadyFrames = 0;
    if (m_storage)
    {
        for (const auto& [_, st] : m_storage->AllStates())
        {
            if (!st) continue;
            st->ui.open = false;
            st->ui.activeMusicTrack = -1;
            st->pendingPrompt = PendingChatPrompt::None;
        }
    }
}

void UiController::OnLevelShutdown()
{
    for (int i = 0; i < 64; ++i)
        DestroyPlayerHud(i);
    if (g_pSource2ModMenus)
    {
        for (auto& m : m_playerHtmlMenus)
        {
            if (m)
                g_pSource2ModMenus->CloseMenu(m.get());
        }
        for (auto& m : m_retiredHtmlMenus)
        {
            if (m)
                g_pSource2ModMenus->CloseMenu(m.get());
        }
    }
    for (auto& m : m_playerHtmlMenus)
        m.reset();
    m_retiredHtmlMenus.clear();
}

void UiController::OnClientDisconnect(CPlayerSlot slot)
{
    const int idx = slot.Get();
    DestroyPlayerHud(idx);
    if (idx >= 0 && idx < 64)
    {
        m_sentPanoramaHint[idx] = false;
        if (m_playerHtmlMenus[idx])
        {
            if (g_pSource2ModMenus)
                g_pSource2ModMenus->CloseMenu(m_playerHtmlMenus[idx].get());
            m_playerHtmlMenus[idx].reset();
        }
    }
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
    if (hs.activeMusicGuid != 0 && g_pSource2ModSounds)
    {
        g_pSource2ModSounds->StopSound(hs.activeMusicGuid);
        hs.activeMusicGuid = 0;
    }
    if (auto* lay = hs.layout.Get())
    {
        auto* p = CBasePlayerController::FromSlot(slotIdx);
        SetHudClass(hs, lay, "armory_root", "show", false, p);
        if (p)
            lay->SetInputCaptureEnabled(false, p);
        if (g_pSource2ModCustomHud)
            lay->UnhookClicks();
        lay->Remove();
    }
    hs = {};
}

CCSCustomHudLayout* UiController::EnsurePlayerHud(CCSPlayerController* player)
{
    if (!player)
        return nullptr;
    if (!g_pSource2ModEntities || !g_pSource2ModEntities->GetGameRules())
    {
        SOURCE2MOD_LOG("UYARI: Armory HUD olusturulamadi (Entities=%p, GameRules=%p, slot=%d); HTML menuye dusuluyor.\n",
                       static_cast<void*>(g_pSource2ModEntities),
                       g_pSource2ModEntities ? static_cast<void*>(g_pSource2ModEntities->GetGameRules()) : nullptr,
                       player->GetSlot());
        return nullptr;
    }

    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return nullptr;

    auto& hs = m_playerHuds[idx];
    if (auto* existing = hs.layout.Get())
    {
        if (existing->m_vecClassNames().Count() < kHudClassRecycleThreshold)
            return existing;

        const SoundGuid keepGuid = hs.activeMusicGuid;
        SetHudClass(hs, existing, "armory_root", "show", false, player);
        existing->SetInputCaptureEnabled(false, player);
        if (g_pSource2ModCustomHud)
            existing->UnhookClicks();
        existing->Remove();
        hs = {};
        hs.activeMusicGuid = keepGuid;
    }

    const char* layoutName = m_config ? m_config->Config().studio.layoutName.c_str() : "s2m_weaponskins/armory";
    char targetName[64];
    std::snprintf(targetName, sizeof(targetName), "s2m_ws_armory_%d", idx);
    CCSCustomHudLayout* lay = CCSCustomHudLayout::Create(layoutName, targetName);
    if (!lay)
    {
        SOURCE2MOD_LOG("custom_hud_layout '%s' olusturulamadi (slot %d); HTML menuye dusuluyor.\n", layoutName, idx);
        return nullptr;
    }

    if (g_pSource2ModCustomHud)
    {
        lay->HookClick([this](CCSPlayerController* p, CCSCustomHudLayout*, const char* panelId) {
            HandleHudClick(p, panelId);
        });
    }
    else if (!m_loggedMissingCustomHud)
    {
        m_loggedMissingCustomHud = true;
        SOURCE2MOD_LOG("UYARI: ISource2ModCustomHud kullanilamiyor; Panorama tiklamalari calismayacak (HTML menu etkilenmez).\n");
    }

    if (g_pSource2ModTransmit)
    {
        if (g_pSource2ModTransmit->HookEntity(lay, false))
        {
            if (!g_pSource2ModTransmit->SetVisible(lay, player->GetPlayerSlot(), true))
            {
                SOURCE2MOD_LOG("UYARI: SetVisible basarisiz (slot %d); transmit hook kaldiriliyor.\n", idx);
                g_pSource2ModTransmit->UnhookEntity(lay);
            }
        }
        else
        {
            SOURCE2MOD_LOG("UYARI: HookEntity basarisiz (slot %d, ent=%d); layout transmit filtresi olmadan kullanilacak.\n",
                           idx, lay->GetIndex());
        }
    }
    else if (!m_loggedMissingTransmit)
    {
        m_loggedMissingTransmit = true;
        SOURCE2MOD_LOG("UYARI: ISource2ModTransmit kullanilamiyor; layout kisiye ozel state ile acilacak.\n");
    }

    hs.layout = lay->GetHandle();
    // Warm the SDK's lazy CCSCustomHudLayoutState signature lookups here (normally
    // from the GameFrame prewarm), never on the first click/command.
    lay->SetHasClass("armory_root", "show", false, player);
    hs.classCache["armory_root|show"] = false;
    lay->SetDialogVariableString("hero_title", "text", "", player);
    hs.varCache["hero_title|text"] = "";
    SOURCE2MOD_LOG("Armory HUD hazir: layout '%s', slot %d.\n", layoutName, idx);
    return lay;
}

void UiController::SetHudClass(PlayerHudSlot& hs, CCSCustomHudLayout* lay, const char* panelId, const char* cls, bool hasClass, CCSPlayerController* player)
{
    if (!lay || !panelId || !cls || !*cls)
        return;

    std::string key;
    key.reserve(std::strlen(panelId) + 1 + std::strlen(cls));
    key.append(panelId);
    key.push_back('|');
    key.append(cls);

    auto it = hs.classCache.find(key);
    if (it != hs.classCache.end() && it->second == hasClass)
        return;

    // A freshly spawned layout has no classes: removing one that was never set
    // would only intern the panel id and dirty the netvars for nothing.
    if (it == hs.classCache.end() && !hasClass)
    {
        hs.classCache.emplace(std::move(key), false);
        return;
    }

    lay->SetHasClass(panelId, cls, hasClass, player);
    hs.classCache[std::move(key)] = hasClass;
}

void UiController::SetHudVar(PlayerHudSlot& hs, CCSCustomHudLayout* lay, const char* panelId, const char* varName, const char* value, CCSPlayerController* player)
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

    lay->SetDialogVariableString(panelId, varName, safeVal, player);
    hs.varCache[std::move(key)] = safeVal;
}

void UiController::ApplyIconClass(PlayerHudSlot& hs,
                                    CCSCustomHudLayout* lay,
                                    const char* panelId,
                                    std::string& lastCls,
                                    const std::string& nextCls,
                                    CCSPlayerController* player)
{
    if (!lay || lastCls == nextCls)
        return;
    if (!lastCls.empty())
        SetHudClass(hs, lay, panelId, lastCls.c_str(), false, player);
    if (!nextCls.empty())
        SetHudClass(hs, lay, panelId, nextCls.c_str(), true, player);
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

void UiController::StopMusicPreview(CCSPlayerController* player)
{
    if (!player) return;
    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return;
    auto& hs = m_playerHuds[idx];
    if (hs.activeMusicGuid != 0 && g_pSource2ModSounds)
    {
        g_pSource2ModSounds->StopSound(hs.activeMusicGuid);
        hs.activeMusicGuid = 0;
    }
    if (m_storage)
    {
        if (auto* st = m_storage->GetPlayerState(player->GetSteamID()))
            st->ui.activeMusicTrack = -1;
    }
}

void UiController::PlayMusicPreview(CCSPlayerController* player, PlayerSkinState& state, int trackIdx)
{
    if (!player || !g_pSource2ModSounds)
    {
        NotifyToast(player, HudToastStyle::Info, "Ses Onizleme", "Ses sistemi su anda kullanilamiyor.");
        return;
    }

    const char* prefix = TrackPrefixForIdx(trackIdx);
    if (!prefix)
    {
        StopMusicPreview(player);
        return;
    }

    StopMusicPreview(player);

    std::string kitInternal = "valve_01";
    if (state.ui.draftExtras.musicKit > 0 && m_catalog)
    {
        if (const auto* mk = m_catalog->FindMusicKit(state.ui.draftExtras.musicKit))
        {
            if (!mk->internalName.empty())
                kitInternal = mk->internalName;
        }
    }

    const std::string eventName = std::string(prefix) + kitInternal;
    const int idx = player->GetSlot();
    if (idx >= 0 && idx < 64)
    {
        m_playerHuds[idx].activeMusicGuid =
            g_pSource2ModSounds->EmitSoundToPlayer(player->GetPlayerSlot(), eventName.c_str(), 0.85f, 1.0f, "music");
        state.ui.activeMusicTrack = trackIdx;
    }
}

void UiController::SyncCurrentItemToBothTeams(CCSPlayerController* player, PlayerSkinState& state)
{
    if (!player) return;
    auto& prof = state.ActiveProfile();
    const int srcTeam = (state.ui.editTeam == kTeamCT) ? kTeamCT : kTeamT;
    const auto cat = state.ui.category;

    if (cat == SkinCategory::Knives)
    {
        prof.extrasT.knifeDef = state.ui.draftExtras.knifeDef;
        prof.extrasT.knifePaint = state.ui.draftExtras.knifePaint;
        prof.extrasT.knifeSeed = state.ui.draftExtras.knifeSeed;
        prof.extrasT.knifeWear = state.ui.draftExtras.knifeWear;
        prof.extrasT.knifeStatTrak = state.ui.draftExtras.knifeStatTrak;
        std::snprintf(prof.extrasT.knifeNameTag, sizeof(prof.extrasT.knifeNameTag), "%s", state.ui.draftExtras.knifeNameTag);
        std::snprintf(prof.extrasT.customKnifeModelId, sizeof(prof.extrasT.customKnifeModelId), "%s", state.ui.draftExtras.customKnifeModelId);

        prof.extrasCT.knifeDef = prof.extrasT.knifeDef;
        prof.extrasCT.knifePaint = prof.extrasT.knifePaint;
        prof.extrasCT.knifeSeed = prof.extrasT.knifeSeed;
        prof.extrasCT.knifeWear = prof.extrasT.knifeWear;
        prof.extrasCT.knifeStatTrak = prof.extrasT.knifeStatTrak;
        std::snprintf(prof.extrasCT.knifeNameTag, sizeof(prof.extrasCT.knifeNameTag), "%s", prof.extrasT.knifeNameTag);
        std::snprintf(prof.extrasCT.customKnifeModelId, sizeof(prof.extrasCT.customKnifeModelId), "%s", prof.extrasT.customKnifeModelId);
        if (m_applier) m_applier->ApplyKnife(player, false);
    }
    else if (cat == SkinCategory::Gloves)
    {
        prof.extrasT.gloveDef = state.ui.draftExtras.gloveDef;
        prof.extrasT.glovePaint = state.ui.draftExtras.glovePaint;
        prof.extrasT.gloveSeed = state.ui.draftExtras.gloveSeed;
        prof.extrasT.gloveWear = state.ui.draftExtras.gloveWear;
        std::snprintf(prof.extrasT.customGloveModelId, sizeof(prof.extrasT.customGloveModelId), "%s", state.ui.draftExtras.customGloveModelId);

        prof.extrasCT.gloveDef = prof.extrasT.gloveDef;
        prof.extrasCT.glovePaint = prof.extrasT.glovePaint;
        prof.extrasCT.gloveSeed = prof.extrasT.gloveSeed;
        prof.extrasCT.gloveWear = prof.extrasT.gloveWear;
        std::snprintf(prof.extrasCT.customGloveModelId, sizeof(prof.extrasCT.customGloveModelId), "%s", prof.extrasT.customGloveModelId);
        if (m_applier) m_applier->ApplyGloves(player, prof.extrasT.gloveDef == 0);
    }
    else if (cat == SkinCategory::Agents || cat == SkinCategory::Patches)
    {
        prof.extrasT.agentModel[0] = '\0';
        std::snprintf(prof.extrasT.agentModel, sizeof(prof.extrasT.agentModel), "%s", state.ui.draftExtras.agentModel);
        std::snprintf(prof.extrasT.customAgentModelId, sizeof(prof.extrasT.customAgentModelId), "%s", state.ui.draftExtras.customAgentModelId);
        for (int i = 0; i < 5; ++i) prof.extrasT.patches[i] = state.ui.draftExtras.patches[i];

        std::snprintf(prof.extrasCT.agentModel, sizeof(prof.extrasCT.agentModel), "%s", prof.extrasT.agentModel);
        std::snprintf(prof.extrasCT.customAgentModelId, sizeof(prof.extrasCT.customAgentModelId), "%s", prof.extrasT.customAgentModelId);
        for (int i = 0; i < 5; ++i) prof.extrasCT.patches[i] = prof.extrasT.patches[i];
        if (m_applier) m_applier->ApplyAgentAndPatches(player);
    }
    else if (cat == SkinCategory::MusicKits || cat == SkinCategory::Pins)
    {
        prof.extrasT.musicKit = state.ui.draftExtras.musicKit;
        prof.extrasT.pinId = state.ui.draftExtras.pinId;
        prof.extrasCT.musicKit = prof.extrasT.musicKit;
        prof.extrasCT.pinId = prof.extrasT.pinId;
        if (m_applier) m_applier->ApplyMusicKitAndPin(player);
    }
    else if (cat == SkinCategory::Graffiti)
    {
        prof.extrasT.graffitiId = state.ui.draftExtras.graffitiId;
        prof.extrasT.graffitiTint = state.ui.draftExtras.graffitiTint;
        prof.extrasCT.graffitiId = prof.extrasT.graffitiId;
        prof.extrasCT.graffitiTint = prof.extrasT.graffitiTint;
    }
    else if (cat == SkinCategory::WorkshopModels)
    {
        prof.ExtrasForTeam(kTeamT) = state.ui.draftExtras;
        prof.ExtrasForTeam(kTeamCT) = state.ui.draftExtras;
        if (state.ui.editingDefIndex > 0)
        {
            prof.WeaponsForTeam(kTeamT)[state.ui.editingDefIndex] = state.ui.draftWeapon;
            prof.WeaponsForTeam(kTeamCT)[state.ui.editingDefIndex] = state.ui.draftWeapon;
        }
        if (m_applier) m_applier->ApplySpawnCosmetics(player);
    }
    else
    {
        (void)srcTeam;
        state.ui.draftWeapon.defIndex = state.ui.editingDefIndex;
        prof.weaponsT[state.ui.editingDefIndex] = state.ui.draftWeapon;
        prof.weaponsCT[state.ui.editingDefIndex] = state.ui.draftWeapon;
        if (m_applier) m_applier->RegiveWeapon(player, state.ui.editingDefIndex);
    }

    state.ui.editTeam = kTeamBoth;
    state.dirty = true;
    NotifyToast(player, HudToastStyle::Success, "T + CT Esitlendi", "Aktif secim iki takima da uygulandi.");
}

void UiController::ResetCurrentCategoryItem(CCSPlayerController* player, PlayerSkinState& state)
{
    const auto cat = state.ui.category;
    if (cat == SkinCategory::Knives)
    {
        state.ui.draftExtras.knifeDef = 0;
        state.ui.draftExtras.knifePaint = 0;
        state.ui.draftExtras.knifeSeed = 0;
        state.ui.draftExtras.knifeWear = 0.001f;
        state.ui.draftExtras.knifeStatTrak = false;
        state.ui.draftExtras.knifeNameTag[0] = '\0';
        state.ui.draftExtras.customKnifeModelId[0] = '\0';
    }
    else if (cat == SkinCategory::Gloves)
    {
        state.ui.draftExtras.gloveDef = 0;
        state.ui.draftExtras.glovePaint = 0;
        state.ui.draftExtras.gloveSeed = 0;
        state.ui.draftExtras.gloveWear = 0.001f;
        state.ui.draftExtras.customGloveModelId[0] = '\0';
    }
    else if (cat == SkinCategory::Agents)
    {
        state.ui.draftExtras.agentModel[0] = '\0';
        state.ui.draftExtras.customAgentModelId[0] = '\0';
    }
    else if (cat == SkinCategory::Patches)
    {
        for (uint32_t& p : state.ui.draftExtras.patches) p = 0;
    }
    else if (cat == SkinCategory::MusicKits)
    {
        state.ui.draftExtras.musicKit = 0;
        StopMusicPreview(player);
    }
    else if (cat == SkinCategory::Pins)
    {
        state.ui.draftExtras.pinId = 0;
    }
    else if (cat == SkinCategory::Graffiti)
    {
        state.ui.draftExtras.graffitiId = 0;
    }
    else
    {
        state.ui.draftWeapon = {};
        state.ui.draftWeapon.defIndex = state.ui.editingDefIndex;
        state.ui.draftWeapon.wear = 0.042f;
    }

    ApplyDraftToProfile(player, state);
    NotifyToast(player, HudToastStyle::Neutral, "Sifirlandi", "Kategori secimi varsayilana dondu.");
}

void UiController::ToggleActiveItemFavorite(CCSPlayerController* player, PlayerSkinState& state)
{
    std::string favType;
    std::string favKey;

    if (state.ui.category == SkinCategory::Knives)
    {
        const uint16_t kDef = state.ui.draftExtras.knifeDef > 0 ? state.ui.draftExtras.knifeDef : state.ui.editingKnifeDef;
        favType = "knife";
        favKey = (state.ui.draftExtras.knifePaint > 0)
                     ? (std::to_string(kDef) + ":" + std::to_string(state.ui.draftExtras.knifePaint))
                     : std::to_string(kDef);
    }
    else if (state.ui.category == SkinCategory::Gloves)
    {
        const uint16_t gDef = state.ui.draftExtras.gloveDef > 0 ? state.ui.draftExtras.gloveDef : state.ui.editingGloveDef;
        favType = "glove";
        favKey = (state.ui.draftExtras.glovePaint > 0)
                     ? (std::to_string(gDef) + ":" + std::to_string(state.ui.draftExtras.glovePaint))
                     : std::to_string(gDef);
    }
    else if (state.ui.category == SkinCategory::Agents && state.ui.draftExtras.agentModel[0] != '\0')
    {
        favType = "agent";
        favKey = state.ui.draftExtras.agentModel;
    }
    else if (state.ui.category == SkinCategory::Stickers && state.ui.draftWeapon.stickers[state.ui.activeStickerSlot].id > 0)
    {
        favType = "sticker";
        favKey = std::to_string(state.ui.draftWeapon.stickers[state.ui.activeStickerSlot].id);
    }
    else if (state.ui.category == SkinCategory::Charms && state.ui.draftWeapon.charm.id > 0)
    {
        favType = "charm";
        favKey = std::to_string(state.ui.draftWeapon.charm.id);
    }
    else if (state.ui.category == SkinCategory::MusicKits && state.ui.draftExtras.musicKit > 0)
    {
        favType = "music";
        favKey = std::to_string(state.ui.draftExtras.musicKit);
    }
    else if (state.ui.category == SkinCategory::Pins && state.ui.draftExtras.pinId > 0)
    {
        favType = "pin";
        favKey = std::to_string(state.ui.draftExtras.pinId);
    }
    else if (state.ui.category == SkinCategory::Patches && state.ui.draftExtras.patches[state.ui.activePatchSlot] > 0)
    {
        favType = "patch";
        favKey = std::to_string(state.ui.draftExtras.patches[state.ui.activePatchSlot]);
    }
    else if (state.ui.category == SkinCategory::Graffiti && state.ui.draftExtras.graffitiId > 0)
    {
        favType = "graffiti";
        favKey = std::to_string(state.ui.draftExtras.graffitiId);
    }
    else if (state.ui.category == SkinCategory::Weapons && state.ui.draftWeapon.paintKit > 0)
    {
        favType = "weapon";
        favKey = std::to_string(state.ui.editingDefIndex) + ":" + std::to_string(state.ui.draftWeapon.paintKit);
    }
    else
    {
        const auto entries = BuildCatalogEntries(player, state);
        if (state.ui.selectedItemIdx >= 0 && state.ui.selectedItemIdx < static_cast<int>(entries.size()))
        {
            favType = entries[state.ui.selectedItemIdx].favType;
            favKey = entries[state.ui.selectedItemIdx].favKey;
        }
    }

    if (favType.empty() || favKey.empty())
    {
        NotifyToast(player, HudToastStyle::Info, "Favoriler", "Once favoriye eklenecek bir oge secin.");
        return;
    }

    const bool wasFav = IsFavorite(state, favType, favKey);
    ToggleFavorite(state, favType, favKey);
    NotifyToast(player, HudToastStyle::Info, "Favoriler", wasFav ? "Favorilerden cikarildi." : "Favorilere eklendi.");
}

bool UiController::OpenStudio(CCSPlayerController* player, SkinCategory cat)
{
    if (!player || player->IsBot())
        return false;
    if (!m_storage || !m_config)
    {
        SOURCE2MOD_LOG("HATA: OpenStudio basarisiz (storage=%p, config=%p, slot=%d).\n",
                       static_cast<void*>(m_storage), static_cast<void*>(m_config), player->GetSlot());
        player->PrintToChat("[S2M Skins] Eklenti hazir degil (storage/config eksik). Sunucu konsolunu kontrol edin.");
        return false;
    }

    const uint64_t steamId = player->GetSteamID();
    if (steamId == 0)
    {
        SOURCE2MOD_LOG("UYARI: OpenStudio engellendi; oyuncunun SteamID degeri 0 (slot=%d, isim=%s).\n",
                       player->GetSlot(), player->GetPlayerName() ? player->GetPlayerName() : "?");
        player->PrintToChat("[S2M Skins] SteamID henuz dogrulanmadi; birkac saniye bekleyip tekrar deneyin.");
        return false;
    }

    auto& state = m_storage->GetOrCreatePlayerState(steamId, player->GetSlot(), m_config->Config().studio.defaultUiMode);
    state.pendingPrompt = PendingChatPrompt::None;

    if (state.preferredUiMode == UiMode::Html)
    {
        return (cat == SkinCategory::Weapons)
                   ? OpenHtmlHub(player)
                   : OpenHtmlCategory(player, cat, false);
    }

    CCSCustomHudLayout* lay = EnsurePlayerHud(player);
    if (!lay)
    {
        SOURCE2MOD_LOG("BILGI: Panorama Armory acilamadi (slot=%d); HTML menuye dusuluyor.\n", player->GetSlot());
        const bool ok = (cat == SkinCategory::Weapons)
                            ? OpenHtmlHub(player)
                            : OpenHtmlCategory(player, cat, false);
        if (ok)
            player->PrintToChat("[S2M Skins] Panorama Armory su anda kullanilamiyor; klasik menu acildi.");
        return ok;
    }

    state.ui.open = true;
    state.ui.category = cat;
    state.ui.page = 0;
    state.ui.selectedItemIdx = -1;
    state.ui.rarityFilter = 0;
    state.ui.subTypeFilter = 0;
    state.ui.fullCatalog = false;
    state.ui.activeMusicTrack = -1;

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
        state.ui.inspectorTab = StudioInspectorTab::General;
    }
    else if (cat == SkinCategory::Stickers)
    {
        if (IsCatalogWeaponDef(heldDef))
            state.ui.editingDefIndex = heldDef;
        state.ui.inspectorTab = StudioInspectorTab::Stickers;
        state.ui.drillLevel = 0;
    }
    else if (cat == SkinCategory::Charms)
    {
        if (IsCatalogWeaponDef(heldDef))
            state.ui.editingDefIndex = heldDef;
        state.ui.inspectorTab = StudioInspectorTab::Charm;
        state.ui.drillLevel = 0;
    }
    else
    {
        state.ui.inspectorTab = StudioInspectorTab::General;
        state.ui.drillLevel = 0;
    }

    LoadDraftFromProfile(player, state);

    SyncStudioHud(player, state);
    const int hudSlot = player->GetSlot();
    if (hudSlot >= 0 && hudSlot < 64)
        SetHudClass(m_playerHuds[hudSlot], lay, "armory_root", "show", true, player);
    lay->SetInputCaptureEnabled(true, player);
    if (hudSlot >= 0 && hudSlot < 64 && !m_sentPanoramaHint[hudSlot])
    {
        m_sentPanoramaHint[hudSlot] = true;
        player->PrintToChat("[S2M Skins] Panorama Armory acildi. Ekranda gorunmuyorsa '!ws html' veya '!ws kapat' yazin.");
    }
    return true;
}

void UiController::ReopenAfterPrompt(CCSPlayerController* player, PlayerSkinState& state)
{
    if (!player) return;
    if (state.preferredUiMode == UiMode::Html)
    {
        OpenHtmlCategory(player, state.ui.category, state.ui.drillLevel != 0);
        return;
    }

    CCSCustomHudLayout* lay = EnsurePlayerHud(player);
    if (!lay)
    {
        OpenHtmlCategory(player, state.ui.category, state.ui.drillLevel != 0);
        return;
    }

    state.ui.open = true;
    SyncStudioHud(player, state);
    const int hudSlot = player->GetSlot();
    if (hudSlot >= 0 && hudSlot < 64)
        SetHudClass(m_playerHuds[hudSlot], lay, "armory_root", "show", true, player);
    lay->SetInputCaptureEnabled(true, player);
}

void UiController::CloseStudio(CCSPlayerController* player)
{
    if (!player || !m_storage) return;
    StopMusicPreview(player);

    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (state)
        state->ui.open = false;

    const int idx = player->GetSlot();
    if (idx >= 0 && idx < 64)
    {
        auto& hs = m_playerHuds[idx];
        if (auto* lay = hs.layout.Get())
        {
            SetHudClass(hs, lay, "armory_root", "show", false, player);
            lay->SetInputCaptureEnabled(false, player);
        }
    }
}

HookReturn<std::int64_t> UiController::OnTakeDamage(TakeDamageContext& ctx, bool post)
{
    (void)post;
    if (!m_config || !m_config->Config().studio.smartCloseOnDamage || !m_storage || !ctx.entity)
        return Action::Ignore;

    CCSPlayerPawn* pawn = ctx.entity->IsPlayerPawn();
    if (!pawn) return Action::Ignore;
    CCSPlayerController* player = pawn->GetController();
    if (!player || player->IsBot()) return Action::Ignore;

    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (state && state->ui.open)
    {
        CloseStudio(player);
        NotifyToast(player, HudToastStyle::Warning, "Hasar Alindi", "Catisma nedeniyle Armory kapatildi.");
    }
    return Action::Ignore;
}

void UiController::LoadDraftFromProfile(CCSPlayerController* player, PlayerSkinState& state)
{
    const int team = ResolveEditTeam(player, state);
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
    if (m_config && player)
    {
        const char* mapRaw = g_pSource2ModMaps ? g_pSource2ModMaps->GetCurrentMap() : nullptr;
        const std::string_view mapName = mapRaw ? std::string_view(mapRaw) : std::string_view();
        if (!m_config->IsCategoryAllowedOnMap(mapName, state.ui.category))
        {
            NotifyToast(player, HudToastStyle::Warning, "Harita Kurali", "Bu kategori mevcut haritada kapali.");
            return;
        }
        if (!m_config->HasCategoryPermission(player, state.ui.category))
        {
            NotifyToast(player, HudToastStyle::Warning, "Yetki Gerekli", "Bu kategori icin yetkiniz bulunmuyor.");
            return;
        }
    }

    // Sanitize paintkit / wear / seed bounds before persisting or applying
    if (state.ui.draftWeapon.paintKit < 0) state.ui.draftWeapon.paintKit = 0;
    state.ui.draftWeapon.wear = std::clamp(state.ui.draftWeapon.wear, 0.0001f, 1.0f);
    state.ui.draftWeapon.seed = std::clamp(state.ui.draftWeapon.seed, 0, 1000);
    if (state.ui.draftExtras.knifePaint < 0) state.ui.draftExtras.knifePaint = 0;
    state.ui.draftExtras.knifeWear = std::clamp(state.ui.draftExtras.knifeWear, 0.0001f, 1.0f);
    state.ui.draftExtras.knifeSeed = std::clamp(state.ui.draftExtras.knifeSeed, 0, 1000);
    if (state.ui.draftExtras.glovePaint < 0) state.ui.draftExtras.glovePaint = 0;
    state.ui.draftExtras.gloveWear = std::clamp(state.ui.draftExtras.gloveWear, 0.0001f, 1.0f);
    state.ui.draftExtras.gloveSeed = std::clamp(state.ui.draftExtras.gloveSeed, 0, 1000);

    auto& prof = state.ActiveProfile();
    const bool isWorkshop = (state.ui.category == SkinCategory::WorkshopModels);
    const bool isExtras =
        (state.ui.category == SkinCategory::Knives || state.ui.category == SkinCategory::Gloves ||
         state.ui.category == SkinCategory::Agents || state.ui.category == SkinCategory::MusicKits ||
         state.ui.category == SkinCategory::Pins || state.ui.category == SkinCategory::Patches ||
         state.ui.category == SkinCategory::Graffiti);

    auto applyForTeam = [&](int team) {
        if (isWorkshop)
        {
            prof.ExtrasForTeam(team) = state.ui.draftExtras;
            if (state.ui.editingDefIndex > 0)
            {
                state.ui.draftWeapon.defIndex = state.ui.editingDefIndex;
                prof.WeaponsForTeam(team)[state.ui.editingDefIndex] = state.ui.draftWeapon;
            }
        }
        else if (isExtras)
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
        if (isWorkshop)
        {
            m_applier->ApplySpawnCosmetics(player);
            if (state.ui.editingDefIndex > 0)
                m_applier->RegiveWeapon(player, state.ui.editingDefIndex);
        }
        else if (state.ui.category == SkinCategory::Knives)
        {
            m_applier->ApplyKnife(player, false);
        }
        else if (state.ui.category == SkinCategory::Gloves)
        {
            m_applier->ApplyGloves(player, state.ui.draftExtras.gloveDef == 0);
        }
        else if (state.ui.category == SkinCategory::Agents || state.ui.category == SkinCategory::Patches)
        {
            m_applier->ApplyAgentAndPatches(player);
        }
        else if (state.ui.category == SkinCategory::MusicKits || state.ui.category == SkinCategory::Pins)
        {
            m_applier->ApplyMusicKitAndPin(player);
        }
        else
        {
            m_applier->RegiveWeapon(player, state.ui.editingDefIndex);
        }
    }
}

std::vector<UiController::DisplayEntry> UiController::BuildCatalogEntries(CCSPlayerController* player, const PlayerSkinState& state) const
{
    std::vector<DisplayEntry> entries;
    if (!m_catalog) return entries;

    const auto& prof = state.ActiveProfile();
    const int team = ResolveEditTeam(player, state);
    const auto& wMap = prof.WeaponsForTeam(team);
    const auto& ex = prof.ExtrasForTeam(team);
    const std::string qLower = ToLowerAscii(state.ui.searchQuery);

    auto getPaintsFor = [&](uint16_t defIndex) -> std::vector<const CatalogPaintKit*> {
        if (state.ui.fullCatalog)
            return m_catalog->GetAllPaintsForWeapon(defIndex);
        const bool fallback = (m_config && m_config->Config().allowUnmatchedPaints) || !m_catalog->HasAnyPaintCompatibility();
        return m_catalog->GetPaintsForWeapon(defIndex, fallback);
    };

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
                if (state.ui.subTypeFilter == 1 && w.weaponGroup != "pistols") continue;
                if (state.ui.subTypeFilter == 2 && w.weaponGroup != "smgs") continue;
                if (state.ui.subTypeFilter == 3 && w.weaponGroup != "rifles") continue;
                if (state.ui.subTypeFilter == 4 && w.weaponGroup != "snipers") continue;
                if (state.ui.subTypeFilter == 5 && w.weaponGroup != "heavy") continue;

                bool hasSkin = false;
                std::string skinName = w.weaponGroup;
                int32_t eqPaint = 0;
                EconRarity eqRarity = EconRarity::Common;
                if (auto it = wMap.find(w.defIndex); it != wMap.end() && it->second.paintKit > 0)
                {
                    hasSkin = true;
                    eqPaint = it->second.paintKit;
                    if (const auto* pk = m_catalog->FindPaintKit(eqPaint))
                    {
                        skinName = pk->displayName;
                        eqRarity = pk->rarity;
                    }
                }

                if (state.ui.filterMode == 1 && !hasSkin && !HasAnyWeaponFavorite(state, w.defIndex)) continue;
                if (!matchesSearch(w.displayName, w.designerName, skinName)) continue;

                const std::string iconCls = DeferWeaponIcon(w.defIndex, eqPaint);
                entries.push_back({
                    hasSkin ? skinName : "Silah",
                    w.displayName,
                    hasSkin ? WearTierLabel(wMap.at(w.defIndex).wear) : w.weaponGroup,
                    hasSkin ? RarityCssClass(eqRarity) : "r-common",
                    iconCls,
                    eqRarity,
                    w.defIndex, eqPaint, "", 0, "", "weapon", std::to_string(w.defIndex),
                    true, false, hasSkin || state.ui.editingDefIndex == w.defIndex, false
                });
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

        if (qLower.empty() && state.ui.filterMode == 0 && state.ui.rarityFilter == 0)
        {
            entries.push_back({
                wName, "Varsayilan (Desensiz)", "STANDART", "r-common", DeferWeaponIcon(defIdx, 0),
                EconRarity::Common, defIdx, 0, "", 0, "", "weapon", std::to_string(defIdx) + ":0",
                false, true, equippedPaint == 0, false
            });
        }

        for (const auto* pk : getPaintsFor(defIdx))
        {
            const std::string key = std::to_string(defIdx) + ":" + std::to_string(pk->id);
            const bool fav = IsFavorite(state, "weapon", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!MatchesRarityFilter(pk->rarity, state.ui.rarityFilter)) continue;
            if (!matchesSearch(pk->displayName, pk->internalName, wName)) continue;

            entries.push_back({
                wName, pk->displayName, RarityLabel(pk->rarity), RarityCssClass(pk->rarity),
                DeferWeaponIcon(defIdx, pk->id),
                pk->rarity, defIdx, pk->id, "", 0, "", "weapon", key,
                false, false, equippedPaint == pk->id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Knives)
    {
        if (state.ui.drillLevel == 0)
        {
            if (qLower.empty() && state.ui.filterMode == 0 && state.ui.subTypeFilter == 0)
            {
                entries.push_back({
                    "Bicak", "Varsayilan (Takim)", "STANDART", "r-common", "",
                    EconRarity::Common, 0, 0, "", 0, "", "knife", "0",
                    false, true, ex.knifeDef == 0 && ex.customKnifeModelId[0] == '\0', false
                });
            }
            for (const auto& k : m_catalog->Knives())
            {
                if (!MatchesKnifeSubFilter(k, state.ui.subTypeFilter)) continue;
                const bool fav = IsFavorite(state, "knife", std::to_string(k.defIndex));
                if (state.ui.filterMode == 1 && !fav) continue;
                if (!matchesSearch(k.displayName, k.designerName)) continue;
                const std::string iconCls = (ex.knifeDef == k.defIndex && ex.knifePaint > 0)
                                                ? DeferWeaponIcon(k.defIndex, ex.knifePaint)
                                                : DeferWeaponIcon(k.defIndex, 0);
                entries.push_back({
                    "Bicak Modeli", k.displayName, "BICAK", "r-gold", iconCls,
                    EconRarity::Immortal, k.defIndex, ex.knifePaint, k.modelPath, 0, "", "knife", std::to_string(k.defIndex),
                    true, false, ex.knifeDef == k.defIndex, fav
                });
            }
            return entries;
        }

        const uint16_t kDefIdx = state.ui.editingKnifeDef > 0 ? state.ui.editingKnifeDef : 507;
        const auto* kDef = m_catalog->FindWeaponByDefIndex(kDefIdx);
        const std::string kName = kDef ? kDef->displayName : "Bicak";

        if (qLower.empty() && state.ui.filterMode == 0 && state.ui.rarityFilter == 0)
        {
            entries.push_back({
                kName, "Vanilla (Desensiz)", "VANILLA", "r-common", DeferWeaponIcon(kDefIdx, 0),
                EconRarity::Common, kDefIdx, 0, "", 0, "", "knife", std::to_string(kDefIdx) + ":0",
                false, true, ex.knifeDef == kDefIdx && ex.knifePaint == 0, false
            });
        }
        for (const auto* pk : getPaintsFor(kDefIdx))
        {
            const std::string key = std::to_string(kDefIdx) + ":" + std::to_string(pk->id);
            const bool fav = IsFavorite(state, "knife", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!MatchesRarityFilter(pk->rarity, state.ui.rarityFilter)) continue;
            if (!matchesSearch(pk->displayName, pk->internalName, kName)) continue;
            entries.push_back({
                kName, pk->displayName, RarityLabel(pk->rarity), RarityCssClass(pk->rarity),
                DeferWeaponIcon(kDefIdx, pk->id),
                pk->rarity, kDefIdx, pk->id, "", 0, "", "knife", key,
                false, false, ex.knifeDef == kDefIdx && ex.knifePaint == pk->id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Gloves)
    {
        if (state.ui.drillLevel == 0)
        {
            if (qLower.empty() && state.ui.filterMode == 0 && state.ui.subTypeFilter == 0)
            {
                entries.push_back({
                    "Eldiven", "Varsayilan (Takim)", "STANDART", "r-common", "",
                    EconRarity::Common, 0, 0, "", 0, "", "glove", "0",
                    false, true, ex.gloveDef == 0, false
                });
            }
            for (const auto& g : m_catalog->Gloves())
            {
                if (!MatchesGloveSubFilter(g, state.ui.subTypeFilter)) continue;
                const bool fav = IsFavorite(state, "glove", std::to_string(g.defIndex));
                if (state.ui.filterMode == 1 && !fav) continue;
                if (!matchesSearch(g.displayName, g.designerName)) continue;
                std::string iconCls;
                const auto paints = m_catalog->GetPaintsForWeapon(g.defIndex, false);
                if (ex.gloveDef == g.defIndex && ex.glovePaint > 0)
                    iconCls = DeferWeaponIcon(g.defIndex, ex.glovePaint);
                else if (!paints.empty())
                    iconCls = DeferWeaponIcon(g.defIndex, paints[0]->id);
                entries.push_back({
                    "Eldiven Tipi", g.displayName, "ELDIVEN", "r-gold", iconCls,
                    EconRarity::Immortal, g.defIndex, ex.glovePaint, "", 0, "", "glove", std::to_string(g.defIndex),
                    true, false, ex.gloveDef == g.defIndex, fav
                });
            }
            return entries;
        }

        const uint16_t gDefIdx = state.ui.editingGloveDef > 0 ? state.ui.editingGloveDef : 5030;
        const auto* gDef = m_catalog->FindWeaponByDefIndex(gDefIdx);
        const std::string gName = gDef ? gDef->displayName : "Eldiven";
        if (qLower.empty() && state.ui.filterMode == 0 && state.ui.rarityFilter == 0)
        {
            entries.push_back({
                "Eldiven", "Varsayilan (Takim)", "STANDART", "r-common", "",
                EconRarity::Common, 0, 0, "", 0, "", "glove", "0",
                false, true, ex.gloveDef == 0, false
            });
        }
        for (const auto* pk : getPaintsFor(gDefIdx))
        {
            const std::string key = std::to_string(gDefIdx) + ":" + std::to_string(pk->id);
            const bool fav = IsFavorite(state, "glove", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!MatchesRarityFilter(pk->rarity, state.ui.rarityFilter)) continue;
            if (!matchesSearch(pk->displayName, pk->internalName, gName)) continue;
            entries.push_back({
                gName, pk->displayName, RarityLabel(pk->rarity), RarityCssClass(pk->rarity),
                DeferWeaponIcon(gDefIdx, pk->id),
                pk->rarity, gDefIdx, pk->id, "", 0, "", "glove", key,
                false, false, ex.gloveDef == gDefIdx && ex.glovePaint == pk->id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Agents)
    {
        if (qLower.empty() && state.ui.filterMode == 0 && state.ui.subTypeFilter == 0 && state.ui.rarityFilter == 0)
        {
            entries.push_back({
                "Ajan", "Varsayilan Takim Modeli", "STANDART", "r-common", "",
                EconRarity::Common, 0, 0, "", 0, "", "agent", "",
                false, true, ex.agentModel[0] == '\0' && ex.customAgentModelId[0] == '\0', false
            });
        }
        for (const auto& a : m_catalog->Agents())
        {
            if (state.ui.subTypeFilter == 1 && (a.teamMask & 1) == 0) continue;
            if (state.ui.subTypeFilter == 2 && (a.teamMask & 2) == 0) continue;
            const bool fav = IsFavorite(state, "agent", a.modelPath);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!MatchesRarityFilter(a.rarity, state.ui.rarityFilter)) continue;
            if (!matchesSearch(a.displayName, a.designerName, a.modelPath)) continue;

            const char* sideLbl = ((a.teamMask & 1) && !(a.teamMask & 2)) ? "T AJAN"
                                  : ((a.teamMask & 2) && !(a.teamMask & 1)) ? "CT AJAN"
                                                                             : "AJAN";
            entries.push_back({
                sideLbl, a.displayName, RarityLabel(a.rarity), RarityCssClass(a.rarity),
                DeferImageIcon(a.imageKey),
                a.rarity, a.defIndex, 0, a.modelPath, 0, "", "agent", a.modelPath,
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
            if (!MatchesRarityFilter(st.rarity, state.ui.rarityFilter)) continue;

            if (state.ui.subTypeFilter > 0)
            {
                const std::string low = ToLowerAscii(st.internalName + " " + st.displayName);
                if (state.ui.subTypeFilter == 1 && low.find("holo") == std::string::npos) continue;
                if (state.ui.subTypeFilter == 2 && low.find("foil") == std::string::npos) continue;
                if (state.ui.subTypeFilter == 3 && low.find("gold") == std::string::npos) continue;
            }
            if (!matchesSearch(st.displayName, st.internalName)) continue;

            const std::string low = ToLowerAscii(st.internalName + " " + st.displayName);
            const char* finishTag = (low.find("gold") != std::string::npos) ? "GOLD"
                                  : (low.find("foil") != std::string::npos) ? "FOIL"
                                  : (low.find("holo") != std::string::npos) ? "HOLO"
                                                                             : "PAPER";
            entries.push_back({
                "Sticker", st.displayName, finishTag, RarityCssClass(st.rarity),
                DeferImageIcon(st.imageKey),
                st.rarity, 0, 0, "", st.id, "", "sticker", key,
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
            if (!MatchesRarityFilter(ch.rarity, state.ui.rarityFilter)) continue;
            if (!matchesSearch(ch.displayName, ch.internalName)) continue;
            entries.push_back({
                "Charm", ch.displayName, RarityLabel(ch.rarity), RarityCssClass(ch.rarity),
                DeferImageIcon(ch.imageKey),
                ch.rarity, 0, 0, "", ch.id, "", "charm", key,
                false, false, activeCharmId == ch.id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::MusicKits)
    {
        if (qLower.empty() && state.ui.filterMode == 0)
        {
            entries.push_back({
                "Muzik Kiti", "Varsayilan (CS2)", "STANDART", "r-common", "",
                EconRarity::Common, 0, 0, "", 0, "", "music", "0",
                false, true, ex.musicKit == 0, false
            });
        }
        for (const auto& mk : m_catalog->MusicKits())
        {
            const std::string key = std::to_string(mk.id);
            const bool fav = IsFavorite(state, "music", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!matchesSearch(mk.displayName, mk.internalName)) continue;
            const bool isSt = ContainsCaseInsensitive(mk.displayName, "stattrak");
            entries.push_back({
                "Muzik Kiti", mk.displayName, isSt ? "STATTRAK" : "MUZIK", isSt ? "r-gold" : "r-milspec",
                DeferImageIcon(mk.imageKey),
                isSt ? EconRarity::Immortal : EconRarity::Rare, 0, 0, "", mk.id, "", "music", key,
                false, false, ex.musicKit == mk.id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Pins)
    {
        if (qLower.empty() && state.ui.filterMode == 0 && state.ui.rarityFilter == 0)
        {
            entries.push_back({
                "Rozet", "Rozet Kaldir", "STANDART", "r-common", "",
                EconRarity::Common, 0, 0, "", 0, "", "pin", "0",
                false, true, ex.pinId == 0, false
            });
        }
        for (const auto& p : m_catalog->Pins())
        {
            const std::string key = std::to_string(p.defIndex);
            const bool fav = IsFavorite(state, "pin", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!MatchesRarityFilter(p.rarity, state.ui.rarityFilter)) continue;
            if (!matchesSearch(p.displayName, p.designerName)) continue;
            entries.push_back({
                "Rozet", p.displayName, RarityLabel(p.rarity), RarityCssClass(p.rarity),
                DeferImageIcon(p.imageKey),
                p.rarity, p.defIndex, 0, "", p.defIndex, "", "pin", key,
                false, false, ex.pinId == p.defIndex, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Patches)
    {
        if (qLower.empty() && state.ui.filterMode == 0 && state.ui.rarityFilter == 0)
        {
            entries.push_back({
                "Yama", "Tum Yamalari Kaldir", "TEMIZLE", "r-common", "",
                EconRarity::Common, 0, 0, "", 0, "", "patch", "0",
                false, true, ex.patches[0] == 0, false
            });
        }
        for (const auto& pa : m_catalog->Patches())
        {
            const std::string key = std::to_string(pa.id);
            const bool fav = IsFavorite(state, "patch", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!MatchesRarityFilter(pa.rarity, state.ui.rarityFilter)) continue;
            if (!matchesSearch(pa.displayName, pa.internalName)) continue;
            entries.push_back({
                "Ajan Yamasi", pa.displayName, RarityLabel(pa.rarity), RarityCssClass(pa.rarity),
                DeferImageIcon(pa.imageKey),
                pa.rarity, 0, 0, "", pa.id, "", "patch", key,
                false, false, ex.patches[state.ui.activePatchSlot] == pa.id, fav
            });
        }
    }
    else if (state.ui.category == SkinCategory::Graffiti)
    {
        for (const auto& gr : m_catalog->Graffiti())
        {
            const std::string key = std::to_string(gr.id);
            const bool fav = IsFavorite(state, "graffiti", key);
            if (state.ui.filterMode == 1 && !fav) continue;
            if (!MatchesRarityFilter(gr.rarity, state.ui.rarityFilter)) continue;
            if (!matchesSearch(gr.displayName, gr.internalName)) continue;
            entries.push_back({
                "Grafiti", gr.displayName, RarityLabel(gr.rarity), RarityCssClass(gr.rarity),
                DeferImageIcon(gr.imageKey),
                gr.rarity, 0, 0, "", gr.id, "", "graffiti", key,
                false, false, ex.graffitiId == gr.id, fav
            });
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
                "Workshop", wm.displayName, "CUSTOM VMDL", "r-gold", "",
                EconRarity::Immortal, wm.targetDefIndex, 0, wm.modelPath, 0, wm.id, "workshop", wm.id,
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

    // Prevent hitting CS2's networked m_vecClassNames cap while paging through large catalogs
    if (lay->m_vecClassNames().Count() >= kHudClassRecycleThreshold)
    {
        lay = EnsurePlayerHud(player);
        if (!lay) return;
        if (state.ui.open)
        {
            SetHudClass(hs, lay, "armory_root", "show", true, player);
            lay->SetInputCaptureEnabled(true, player);
        }
    }

    const auto cat = state.ui.category;
    SetHudClass(hs, lay, "armory_root", "grid-mode", state.ui.gridExpanded, player);

    // Profiles & Teams
    for (int i = 0; i < kMaxProfiles; ++i)
    {
        char pid[16];
        std::snprintf(pid, sizeof(pid), "prof_%d", i);
        SetHudClass(hs, lay, pid, "active", (state.activeProfileSlot == i + 1), player);
    }
    SetHudClass(hs, lay, "team_t", "active", state.ui.editTeam == kTeamT, player);
    SetHudClass(hs, lay, "team_ct", "active", state.ui.editTeam == kTeamCT, player);
    SetHudClass(hs, lay, "team_both", "active", state.ui.editTeam == kTeamBoth, player);

    // 11 Categories
    SetHudClass(hs, lay, "cat_weapons", "active", cat == SkinCategory::Weapons, player);
    SetHudClass(hs, lay, "cat_knives", "active", cat == SkinCategory::Knives, player);
    SetHudClass(hs, lay, "cat_gloves", "active", cat == SkinCategory::Gloves, player);
    SetHudClass(hs, lay, "cat_agents", "active", cat == SkinCategory::Agents, player);
    SetHudClass(hs, lay, "cat_stickers", "active", cat == SkinCategory::Stickers, player);
    SetHudClass(hs, lay, "cat_charms", "active", cat == SkinCategory::Charms, player);
    SetHudClass(hs, lay, "cat_music", "active", cat == SkinCategory::MusicKits, player);
    SetHudClass(hs, lay, "cat_pins", "active", cat == SkinCategory::Pins, player);
    SetHudClass(hs, lay, "cat_patches", "active", cat == SkinCategory::Patches, player);
    SetHudClass(hs, lay, "cat_graffiti", "active", cat == SkinCategory::Graffiti, player);
    SetHudClass(hs, lay, "cat_workshop", "active", cat == SkinCategory::WorkshopModels, player);
    SetHudClass(hs, lay, "btn_shuffle", "active", state.shuffleEnabled, player);

    // Resolve active hero showcase item metadata & econ icon
    std::string heroTitle = "S2M Armory";
    std::string heroSub = "CS2 Econ Katalog";
    std::string heroIcon;
    EconRarity heroRarity = EconRarity::Common;
    bool heroStatTrak = false;
    std::string heroNameTag;
    std::string heroMetaLine = "SECILI OGE";
    bool isHeroFav = false;

    if (m_catalog)
    {
        if (cat == SkinCategory::Knives)
        {
            const uint16_t kDef = state.ui.draftExtras.knifeDef > 0 ? state.ui.draftExtras.knifeDef : state.ui.editingKnifeDef;
            const auto* kd = m_catalog->FindWeaponByDefIndex(kDef);
            const auto* pk = m_catalog->FindPaintKit(state.ui.draftExtras.knifePaint);
            heroTitle = (kd ? kd->displayName : "Bicak") + (pk ? (" | " + pk->displayName) : " | Vanilla");
            heroSub = "Bicak";
            heroRarity = pk ? pk->rarity : EconRarity::Immortal;
            heroIcon = m_catalog->GetWeaponSkinIconClass(kDef, state.ui.draftExtras.knifePaint, false);
            heroStatTrak = state.ui.draftExtras.knifeStatTrak;
            heroNameTag = state.ui.draftExtras.knifeNameTag;
            char mbuf[64];
            std::snprintf(mbuf, sizeof(mbuf), "FLOAT %.4f (%s)  |  SEED %d", state.ui.draftExtras.knifeWear, WearTierLabel(state.ui.draftExtras.knifeWear), state.ui.draftExtras.knifeSeed);
            heroMetaLine = mbuf;
            isHeroFav = IsFavorite(state, "knife", MakeFavoriteKey(kDef, state.ui.draftExtras.knifePaint));
        }
        else if (cat == SkinCategory::Gloves)
        {
            const uint16_t gDef = state.ui.draftExtras.gloveDef > 0 ? state.ui.draftExtras.gloveDef : state.ui.editingGloveDef;
            const auto* gd = m_catalog->FindWeaponByDefIndex(gDef);
            const auto* pk = m_catalog->FindPaintKit(state.ui.draftExtras.glovePaint);
            heroTitle = (gd ? gd->displayName : "Eldiven") + (pk ? (" | " + pk->displayName) : "");
            heroSub = "Eldiven";
            heroRarity = pk ? pk->rarity : EconRarity::Immortal;
            heroIcon = m_catalog->GetWeaponSkinIconClass(gDef, state.ui.draftExtras.glovePaint, false);
            char mbuf[64];
            std::snprintf(mbuf, sizeof(mbuf), "FLOAT %.4f (%s)  |  SEED %d", state.ui.draftExtras.gloveWear, WearTierLabel(state.ui.draftExtras.gloveWear), state.ui.draftExtras.gloveSeed);
            heroMetaLine = mbuf;
            isHeroFav = IsFavorite(state, "glove", MakeFavoriteKey(gDef, state.ui.draftExtras.glovePaint));
        }
        else if (cat == SkinCategory::Agents)
        {
            const auto* ag = m_catalog->FindAgentByModel(state.ui.draftExtras.agentModel);
            heroTitle = ag ? ag->displayName : "Varsayilan Takim Ajani";
            heroSub = ag ? (((ag->teamMask & 1) && !(ag->teamMask & 2)) ? "T Ajan" : "CT Ajan") : "Ajan";
            heroRarity = ag ? ag->rarity : EconRarity::Common;
            heroIcon = ag ? EconCatalog::ComputeEconCssClass(ag->imageKey) : "";
            heroMetaLine = ag ? ag->modelPath : "Varsayilan model aktif";
            if (ag) isHeroFav = IsFavorite(state, "agent", ag->modelPath);
        }
        else if (cat == SkinCategory::MusicKits)
        {
            const auto* mk = m_catalog->FindMusicKit(state.ui.draftExtras.musicKit);
            heroTitle = mk ? mk->displayName : "Varsayilan CS2 Muzigi";
            heroSub = "Muzik Kiti";
            heroRarity = mk ? EconRarity::Rare : EconRarity::Common;
            heroIcon = mk ? EconCatalog::ComputeEconCssClass(mk->imageKey) : "";
            heroMetaLine = mk ? ("Kit #" + std::to_string(mk->id) + "  |  " + mk->internalName) : "Standart CS2 ses paketi";
            if (mk) isHeroFav = IsFavorite(state, "music", std::to_string(mk->id));
        }
        else if (cat == SkinCategory::Pins)
        {
            const auto* pin = m_catalog->FindPinByDefIndex(static_cast<uint16_t>(state.ui.draftExtras.pinId));
            heroTitle = pin ? pin->displayName : "Rozet Secilmedi";
            heroSub = "Koleksiyon Rozeti";
            heroRarity = pin ? pin->rarity : EconRarity::Common;
            heroIcon = pin ? EconCatalog::ComputeEconCssClass(pin->imageKey) : "";
            heroMetaLine = pin ? ("DefIndex #" + std::to_string(pin->defIndex)) : "Skor tablosunda gorunur";
            if (pin) isHeroFav = IsFavorite(state, "pin", std::to_string(pin->defIndex));
        }
        else if (cat == SkinCategory::Patches)
        {
            const uint32_t pid = state.ui.draftExtras.patches[state.ui.activePatchSlot];
            const auto* pa = m_catalog->FindPatch(pid);
            heroTitle = pa ? pa->displayName : "Bos Yama Yuvasi";
            heroSub = "Yama Yuva " + std::to_string(state.ui.activePatchSlot + 1) + "/5";
            heroRarity = pa ? pa->rarity : EconRarity::Common;
            heroIcon = pa ? EconCatalog::ComputeEconCssClass(pa->imageKey) : "";
            heroMetaLine = pa ? ("Patch #" + std::to_string(pa->id)) : "Ajan uzerindeki yama";
            if (pa) isHeroFav = IsFavorite(state, "patch", std::to_string(pa->id));
        }
        else if (cat == SkinCategory::Graffiti)
        {
            std::string gName = "Grafiti Secilmedi";
            std::string gIcon;
            EconRarity gRar = EconRarity::Common;
            for (const auto& gr : m_catalog->Graffiti())
            {
                if (gr.id == state.ui.draftExtras.graffitiId)
                {
                    gName = gr.displayName;
                    gIcon = EconCatalog::ComputeEconCssClass(gr.imageKey);
                    gRar = gr.rarity;
                    break;
                }
            }
            heroTitle = gName;
            heroSub = "Grafiti Spreyi";
            heroRarity = gRar;
            heroIcon = gIcon;
            heroMetaLine = (state.ui.draftExtras.graffitiId > 0) ? ("Spray #" + std::to_string(state.ui.draftExtras.graffitiId)) : "Duvara sprey sikmak icin secin";
            if (state.ui.draftExtras.graffitiId > 0) isHeroFav = IsFavorite(state, "graffiti", std::to_string(state.ui.draftExtras.graffitiId));
        }
        else if (cat == SkinCategory::WorkshopModels)
        {
            const std::string& wid = !state.ui.draftExtras.customKnifeModelId[0]
                                         ? std::string(state.ui.draftWeapon.customModelId)
                                         : std::string(state.ui.draftExtras.customKnifeModelId);
            const auto* wm = wid.empty() ? nullptr : m_catalog->FindWorkshopModel(wid);
            heroTitle = wm ? wm->displayName : "Workshop Modeli";
            heroSub = "Ozel VMDL";
            heroRarity = EconRarity::Immortal;
            heroMetaLine = wm ? wm->modelPath : "configs/custom_models.json";
            if (wm) isHeroFav = IsFavorite(state, "workshop", wm->id);
        }
        else
        {
            const auto* wd = m_catalog->FindWeaponByDefIndex(state.ui.editingDefIndex);
            const auto* pk = m_catalog->FindPaintKit(state.ui.draftWeapon.paintKit);
            heroTitle = (wd ? wd->displayName : "Silah") + (pk ? (" | " + pk->displayName) : " | Varsayilan");
            heroSub = wd ? wd->weaponGroup : "Silah";
            heroRarity = pk ? pk->rarity : EconRarity::Common;
            heroIcon = m_catalog->GetWeaponSkinIconClass(state.ui.editingDefIndex, state.ui.draftWeapon.paintKit, false);
            heroStatTrak = state.ui.draftWeapon.statTrakEnabled;
            heroNameTag = state.ui.draftWeapon.nameTag;
            char mbuf[64];
            std::snprintf(mbuf, sizeof(mbuf), "FLOAT %.4f (%s)  |  SEED %d", state.ui.draftWeapon.wear, WearTierLabel(state.ui.draftWeapon.wear), state.ui.draftWeapon.seed);
            heroMetaLine = mbuf;
            isHeroFav = (state.ui.draftWeapon.paintKit > 0) &&
                        IsFavorite(state, "weapon", std::to_string(state.ui.editingDefIndex) + ":" + std::to_string(state.ui.draftWeapon.paintKit));
        }
    }

    const std::string heroRarityCls = RarityCssClass(heroRarity);
    SetHudVar(hs, lay, "hero_title", "text", heroTitle.c_str(), player);
    SetHudVar(hs, lay, "hero_sub", "text", heroSub.c_str(), player);
    SetHudVar(hs, lay, "hero_meta_lbl", "text", heroMetaLine.c_str(), player);
    ApplyIconClass(hs, lay, "hero_dot", hs.lastDotRarityClass, heroRarityCls, player);
    ApplyIconClass(hs, lay, "hero_stage", hs.lastHeroRarityClass, heroRarityCls, player);
    ApplyIconClass(hs, lay, "hero_img", hs.lastHeroIconClass, heroIcon, player);

    const bool showRarityPill = (heroRarity != EconRarity::Common);
    SetHudClass(hs, lay, "hero_rarity_pill", "show", showRarityPill, player);
    if (showRarityPill)
    {
        ApplyIconClass(hs, lay, "hero_rarity_pill", hs.lastPillRarityClass, heroRarityCls, player);
        SetHudVar(hs, lay, "hero_rarity_lbl", "text", RarityLabel(heroRarity), player);
    }
    SetHudClass(hs, lay, "hero_st_pill", "show", heroStatTrak, player);
    SetHudClass(hs, lay, "hero_nt_pill", "show", !heroNameTag.empty(), player);
    if (!heroNameTag.empty())
        SetHudVar(hs, lay, "hero_nt_lbl", "text", heroNameTag.c_str(), player);
    SetHudClass(hs, lay, "btn_fav_cur", "active", isHeroFav, player);

    // Inspector mode visibility & flanking cards
    const bool showWeaponTabs = (cat == SkinCategory::Weapons || cat == SkinCategory::Stickers || cat == SkinCategory::Charms);
    SetHudClass(hs, lay, "insp_tabs", "show", showWeaponTabs, player);
    SetHudClass(hs, lay, "tab_general", "active", state.ui.inspectorTab == StudioInspectorTab::General, player);
    SetHudClass(hs, lay, "tab_stickers", "active", state.ui.inspectorTab == StudioInspectorTab::Stickers, player);
    SetHudClass(hs, lay, "tab_charm", "active", state.ui.inspectorTab == StudioInspectorTab::Charm, player);

    SetHudClass(hs, lay, "attach_strip", "show", showWeaponTabs, player);
    if (showWeaponTabs && m_catalog)
    {
        for (int i = 0; i < 5; ++i)
        {
            char btnId[16], icoId[24], emptyId[24];
            std::snprintf(btnId, sizeof(btnId), "st_slot_%d", i);
            std::snprintf(icoId, sizeof(icoId), "st_slot_%d_icon", i);
            std::snprintf(emptyId, sizeof(emptyId), "st_slot_%d_empty", i);
            SetHudClass(hs, lay, btnId, "active", state.ui.inspectorTab == StudioInspectorTab::Stickers && state.ui.activeStickerSlot == i, player);

            const uint32_t sid = state.ui.draftWeapon.stickers[i].id;
            std::string stCls;
            if (sid > 0)
            {
                if (const auto* sdef = m_catalog->FindSticker(sid))
                    stCls = EconCatalog::ComputeEconCssClass(sdef->imageKey);
            }
            ApplyIconClass(hs, lay, icoId, hs.lastStickerSlotIcons[i], stCls, player);
            SetHudClass(hs, lay, emptyId, "show", stCls.empty(), player);
        }

        const uint32_t cid = state.ui.draftWeapon.charm.id;
        std::string chCls;
        if (cid > 0)
        {
            if (const auto* cdef = m_catalog->FindCharm(cid))
                chCls = EconCatalog::ComputeEconCssClass(cdef->imageKey);
        }
        SetHudClass(hs, lay, "ch_slot_0", "active", state.ui.inspectorTab == StudioInspectorTab::Charm, player);
        ApplyIconClass(hs, lay, "ch_slot_0_icon", hs.lastCharmSlotIcon, chCls, player);
        SetHudClass(hs, lay, "ch_slot_0_empty", "show", chCls.empty(), player);
    }

    const bool isWearCategory = (cat == SkinCategory::Weapons || cat == SkinCategory::Knives || cat == SkinCategory::Gloves);
    const bool showGeneralWear = isWearCategory && (state.ui.inspectorTab == StudioInspectorTab::General);
    const bool showStickerEdit = showWeaponTabs && (state.ui.inspectorTab == StudioInspectorTab::Stickers);
    const bool showCharmEdit = showWeaponTabs && (state.ui.inspectorTab == StudioInspectorTab::Charm);
    const bool showPatchCard = (cat == SkinCategory::Agents || cat == SkinCategory::Patches);
    const bool showMusicCard = (cat == SkinCategory::MusicKits);
    const bool showInfoLeft = (cat == SkinCategory::Pins || cat == SkinCategory::Graffiti || cat == SkinCategory::WorkshopModels);
    const bool showMetaRight = (cat == SkinCategory::Weapons || cat == SkinCategory::Knives) && (state.ui.inspectorTab == StudioInspectorTab::General);
    const bool showStatusRight = !showGeneralWear && !showStickerEdit && !showCharmEdit;

    SetHudClass(hs, lay, "card_float", "show", showGeneralWear, player);
    SetHudClass(hs, lay, "card_st_left", "show", showStickerEdit, player);
    SetHudClass(hs, lay, "card_ch_left", "show", showCharmEdit, player);
    SetHudClass(hs, lay, "card_patches", "show", showPatchCard, player);
    SetHudClass(hs, lay, "card_music", "show", showMusicCard, player);
    SetHudClass(hs, lay, "card_info_left", "show", showInfoLeft, player);

    SetHudClass(hs, lay, "card_seed", "show", showGeneralWear, player);
    SetHudClass(hs, lay, "card_meta_right", "show", showMetaRight, player);
    SetHudClass(hs, lay, "card_st_right", "show", showStickerEdit, player);
    SetHudClass(hs, lay, "card_ch_right", "show", showCharmEdit, player);
    SetHudClass(hs, lay, "card_status_right", "show", showStatusRight, player);

    char buf[96];
    if (showGeneralWear)
    {
        const float activeWear = (cat == SkinCategory::Knives) ? state.ui.draftExtras.knifeWear
                               : (cat == SkinCategory::Gloves) ? state.ui.draftExtras.gloveWear
                                                               : state.ui.draftWeapon.wear;
        const int32_t activeSeed = (cat == SkinCategory::Knives) ? state.ui.draftExtras.knifeSeed
                                 : (cat == SkinCategory::Gloves) ? state.ui.draftExtras.gloveSeed
                                                                 : state.ui.draftWeapon.seed;

        std::snprintf(buf, sizeof(buf), "%.4f (%s)", activeWear, WearTierLabel(activeWear));
        SetHudVar(hs, lay, "float_val", "text", buf, player);
        const int floatFill = std::clamp(static_cast<int>(std::round(activeWear * 20.0f)), 1, 20);
        for (int i = 0; i < 20; ++i)
        {
            char seg[20];
            std::snprintf(seg, sizeof(seg), "float_seg_%d", i);
            SetHudClass(hs, lay, seg, "filled", i < floatFill, player);
        }
        SetHudClass(hs, lay, "wear_fn", "active", activeWear < 0.07f, player);
        SetHudClass(hs, lay, "wear_mw", "active", activeWear >= 0.07f && activeWear < 0.15f, player);
        SetHudClass(hs, lay, "wear_ft", "active", activeWear >= 0.15f && activeWear < 0.38f, player);
        SetHudClass(hs, lay, "wear_ww", "active", activeWear >= 0.38f && activeWear < 0.45f, player);
        SetHudClass(hs, lay, "wear_bs", "active", activeWear >= 0.45f, player);

        std::snprintf(buf, sizeof(buf), "%d", activeSeed);
        SetHudVar(hs, lay, "seed_val", "text", buf, player);
        const int seedFill = std::clamp(static_cast<int>(std::round((static_cast<float>(activeSeed) / 1000.0f) * 19.0f)), 0, 19);
        for (int i = 0; i < 20; ++i)
        {
            char seg[20];
            std::snprintf(seg, sizeof(seg), "seed_seg_%d", i);
            SetHudClass(hs, lay, seg, "filled", i <= seedFill, player);
        }

        if (showMetaRight)
        {
            const bool activeSt = (cat == SkinCategory::Knives) ? state.ui.draftExtras.knifeStatTrak : state.ui.draftWeapon.statTrakEnabled;
            const char* activeNt = (cat == SkinCategory::Knives) ? state.ui.draftExtras.knifeNameTag : state.ui.draftWeapon.nameTag;
            SetHudClass(hs, lay, "btn_stattrak", "active", activeSt, player);
            SetHudVar(hs, lay, "stattrak_sub", "text", activeSt ? "Aktif" : "Kapali", player);
            SetHudVar(hs, lay, "nametag_val", "text", activeNt[0] ? activeNt : "Yok (Chat)", player);
        }
    }
    else if (showStickerEdit)
    {
        for (int i = 0; i < 5; ++i)
        {
            char sl[12];
            std::snprintf(sl, sizeof(sl), "slot_%d", i);
            SetHudClass(hs, lay, sl, "active", state.ui.activeStickerSlot == i, player);
        }
        const auto& curSt = state.ui.draftWeapon.stickers[state.ui.activeStickerSlot];
        std::string stName = "Bos Yuva";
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
        SetHudVar(hs, lay, "st_cur_name", "text", stName.c_str(), player);
        ApplyIconClass(hs, lay, "st_cur_icon", hs.lastStickerIconClass, stIcon, player);

        std::snprintf(buf, sizeof(buf), "%.2f", curSt.offsetX);
        SetHudVar(hs, lay, "st_x_val", "text", buf, player);
        std::snprintf(buf, sizeof(buf), "%.2f", curSt.offsetY);
        SetHudVar(hs, lay, "st_y_val", "text", buf, player);
        std::snprintf(buf, sizeof(buf), "%.0f deg", curSt.rotation);
        SetHudVar(hs, lay, "st_rot_val", "text", buf, player);
        std::snprintf(buf, sizeof(buf), "%.2fx", curSt.scale);
        SetHudVar(hs, lay, "st_scale_val", "text", buf, player);
        std::snprintf(buf, sizeof(buf), "%d%%", static_cast<int>(std::round(curSt.wear * 100.0f)));
        SetHudVar(hs, lay, "st_wear_val", "text", buf, player);

        const int stXIdx = std::clamp(static_cast<int>(std::round((curSt.offsetX + 0.5f) * 15.0f)), 0, 15);
        const int stYIdx = std::clamp(static_cast<int>(std::round((curSt.offsetY + 0.5f) * 11.0f)), 0, 11);
        const int stRotIdx = std::clamp(static_cast<int>(curSt.rotation / 15.0f), 0, 23);
        const int stScaleIdx = std::clamp(static_cast<int>(std::round((curSt.scale - 0.6f) / 0.1f)), 0, 9);
        const int stWearIdx = std::clamp(static_cast<int>(std::round(curSt.wear * 9.0f)), 0, 9);

        for (int i = 0; i < 16; ++i) { std::snprintf(buf, sizeof(buf), "st_x_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stXIdx, player); }
        for (int i = 0; i < 12; ++i) { std::snprintf(buf, sizeof(buf), "st_y_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stYIdx, player); }
        for (int i = 0; i < 24; ++i) { std::snprintf(buf, sizeof(buf), "st_rot_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stRotIdx, player); }
        for (int i = 0; i < 10; ++i) { std::snprintf(buf, sizeof(buf), "st_scale_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stScaleIdx, player); }
        for (int i = 0; i < 10; ++i) { std::snprintf(buf, sizeof(buf), "st_wear_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= stWearIdx, player); }
    }
    else if (showCharmEdit)
    {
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
        SetHudVar(hs, lay, "ch_cur_name", "text", chName.c_str(), player);
        ApplyIconClass(hs, lay, "ch_cur_icon", hs.lastCharmIconClass, chIcon, player);

        std::snprintf(buf, sizeof(buf), "%.2f", ch.offsetX);
        SetHudVar(hs, lay, "ch_x_val", "text", buf, player);
        std::snprintf(buf, sizeof(buf), "%.2f", ch.offsetY);
        SetHudVar(hs, lay, "ch_y_val", "text", buf, player);
        std::snprintf(buf, sizeof(buf), "%.2f", ch.offsetZ);
        SetHudVar(hs, lay, "ch_z_val", "text", buf, player);
        std::snprintf(buf, sizeof(buf), "%u", ch.seed);
        SetHudVar(hs, lay, "ch_seed_val", "text", buf, player);

        const int chXIdx = std::clamp(static_cast<int>(std::round((ch.offsetX + 0.5f) * 15.0f)), 0, 15);
        const int chYIdx = std::clamp(static_cast<int>(std::round((ch.offsetY + 0.5f) * 11.0f)), 0, 11);
        const int chZIdx = std::clamp(static_cast<int>(std::round((ch.offsetZ + 0.5f) * 10.0f)), 0, 10);
        const int chSeedIdx = std::clamp(static_cast<int>(std::round((static_cast<float>(ch.seed) / 99999.0f) * 15.0f)), 0, 15);
        for (int i = 0; i < 16; ++i) { std::snprintf(buf, sizeof(buf), "ch_x_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= chXIdx, player); }
        for (int i = 0; i < 12; ++i) { std::snprintf(buf, sizeof(buf), "ch_y_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= chYIdx, player); }
        for (int i = 0; i < 11; ++i) { std::snprintf(buf, sizeof(buf), "ch_z_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= chZIdx, player); }
        for (int i = 0; i < 16; ++i) { std::snprintf(buf, sizeof(buf), "ch_seed_seg_%d", i); SetHudClass(hs, lay, buf, "filled", i <= chSeedIdx, player); }
    }

    if (showPatchCard && m_catalog)
    {
        std::snprintf(buf, sizeof(buf), "Yuva %d", state.ui.activePatchSlot + 1);
        SetHudVar(hs, lay, "pa_slot_lbl", "text", buf, player);
        for (int i = 0; i < 5; ++i)
        {
            char boxId[16], icoId[24], lblId[24];
            std::snprintf(boxId, sizeof(boxId), "pa_slot_%d", i);
            std::snprintf(icoId, sizeof(icoId), "pa_slot_%d_icon", i);
            std::snprintf(lblId, sizeof(lblId), "pa_slot_%d_lbl", i);
            SetHudClass(hs, lay, boxId, "active", state.ui.activePatchSlot == i, player);

            const uint32_t pid = state.ui.draftExtras.patches[i];
            std::string pCls;
            std::string pLbl = "Bos";
            if (pid > 0)
            {
                if (const auto* pa = m_catalog->FindPatch(pid))
                {
                    pCls = EconCatalog::ComputeEconCssClass(pa->imageKey);
                    pLbl = pa->displayName;
                }
                else
                {
                    pLbl = "#" + std::to_string(pid);
                }
            }
            ApplyIconClass(hs, lay, icoId, hs.lastPatchSlotIcons[i], pCls, player);
            SetHudVar(hs, lay, lblId, "text", pLbl.c_str(), player);
        }
    }

    if (showMusicCard)
    {
        SetHudVar(hs, lay, "mus_status_lbl", "text", (state.ui.activeMusicTrack >= 0) ? "CALIYOR" : "HAZIR", player);
        for (int i = 0; i < 5; ++i)
        {
            char tid[16];
            std::snprintf(tid, sizeof(tid), "mus_trk_%d", i);
            SetHudClass(hs, lay, tid, "active", state.ui.activeMusicTrack == i, player);
        }
    }

    if (showInfoLeft)
    {
        const char* title = (cat == SkinCategory::Pins) ? "ROZET DETAYI"
                          : (cat == SkinCategory::Graffiti) ? "GRAFITI DETAYI"
                                                            : "WORKSHOP MODELI";
        SetHudVar(hs, lay, "info_l_title", "text", title, player);
        SetHudVar(hs, lay, "info_l_k1", "text", "Kategori", player);
        SetHudVar(hs, lay, "info_l_v1", "text", heroSub.c_str(), player);
        SetHudVar(hs, lay, "info_l_k2", "text", "Nadirlik", player);
        SetHudVar(hs, lay, "info_l_v2", "text", RarityLabel(heroRarity), player);
        SetHudVar(hs, lay, "info_l_k3", "text", "Secim", player);
        SetHudVar(hs, lay, "info_l_v3", "text", heroTitle.c_str(), player);
        SetHudClass(hs, lay, "btn_spray_test", "show", cat == SkinCategory::Graffiti, player);
    }

    if (showStatusRight)
    {
        SetHudVar(hs, lay, "status_r_title", "text", "AKTIF LOADOUT", player);
        const char* tStr = (state.ui.editTeam == kTeamT) ? "Terorist (T)"
                         : (state.ui.editTeam == kTeamCT) ? "Counter-T (CT)"
                                                          : "Her Ikisi (T+CT)";
        SetHudVar(hs, lay, "status_r_team", "text", tStr, player);
        SetHudVar(hs, lay, "status_r_state", "text", "Anlik Uygulama", player);
        std::snprintf(buf, sizeof(buf), "P%d · %s", state.activeProfileSlot, state.ActiveProfile().name.c_str());
        SetHudVar(hs, lay, "status_r_extra", "text", buf, player);
    }

    // Bottom Dock Header, Sub-filters, Rarity & Cards
    const bool showBack = (state.ui.drillLevel == 1) &&
                          (cat == SkinCategory::Weapons || cat == SkinCategory::Knives || cat == SkinCategory::Gloves);
    SetHudClass(hs, lay, "btn_back", "show", showBack, player);

    std::string headerText = "KATALOG";
    if (cat == SkinCategory::Weapons)
    {
        if (state.ui.drillLevel == 0) headerText = "Silahlar";
        else if (m_catalog)
        {
            const auto* wd = m_catalog->FindWeaponByDefIndex(state.ui.editingDefIndex);
            headerText = wd ? wd->displayName : "Silah Skinleri";
        }
    }
    else if (cat == SkinCategory::Knives)
    {
        if (state.ui.drillLevel == 0) headerText = "Bicaklar";
        else if (m_catalog)
        {
            const auto* kd = m_catalog->FindWeaponByDefIndex(state.ui.editingKnifeDef);
            headerText = kd ? kd->displayName : "Bicak Desenleri";
        }
    }
    else if (cat == SkinCategory::Gloves)
    {
        if (state.ui.drillLevel == 0) headerText = "Eldivenler";
        else if (m_catalog)
        {
            const auto* gd = m_catalog->FindWeaponByDefIndex(state.ui.editingGloveDef);
            headerText = gd ? gd->displayName : "Eldiven Desenleri";
        }
    }
    else if (cat == SkinCategory::Agents) headerText = "Ajanlar";
    else if (cat == SkinCategory::Stickers) headerText = "Stickerlar";
    else if (cat == SkinCategory::Charms) headerText = "Charmlar";
    else if (cat == SkinCategory::MusicKits) headerText = "Muzik Kitleri";
    else if (cat == SkinCategory::Pins) headerText = "Rozetler";
    else if (cat == SkinCategory::Patches) headerText = "Ajan Yamalari";
    else if (cat == SkinCategory::Graffiti) headerText = "Grafitiler";
    else if (cat == SkinCategory::WorkshopModels) headerText = "Workshop Modelleri";
    const bool isPaintDrill =
        (state.ui.drillLevel == 1) &&
        (cat == SkinCategory::Weapons || cat == SkinCategory::Knives || cat == SkinCategory::Gloves);

    if (isPaintDrill && state.ui.fullCatalog)
        headerText += " · Tum Katalog";
    SetHudVar(hs, lay, "catalog_header", "text", headerText.c_str(), player);

    SetHudClass(hs, lay, "flt_all", "active", state.ui.filterMode == 0, player);
    SetHudClass(hs, lay, "flt_fav", "active", state.ui.filterMode == 1, player);
    SetHudClass(hs, lay, "flt_held", "hidden", cat != SkinCategory::Weapons, player);
    SetHudClass(hs, lay, "flt_held", "active", cat == SkinCategory::Weapons && state.ui.filterMode == 2, player);

    const bool hasSearch = !state.ui.searchQuery.empty();
    SetHudClass(hs, lay, "btn_search_clear", "show", hasSearch, player);
    if (hasSearch)
    {
        std::string chip = "X: " + state.ui.searchQuery;
        if (chip.size() > 14) chip = chip.substr(0, 13) + "..";
        SetHudVar(hs, lay, "search_query_lbl", "text", chip.c_str(), player);
    }

    if (isPaintDrill)
    {
        const bool toggleActive = state.ui.fullCatalog || state.ui.gridExpanded;
        const char* toggleLbl = (!state.ui.fullCatalog && !state.ui.gridExpanded) ? "Tum Katalogu Goster"
                              : (state.ui.fullCatalog && state.ui.gridExpanded)   ? "Standart Vitrin (5)"
                              : state.ui.fullCatalog                              ? "Genis Katalog (15)"
                                                                                  : "Vitrin (5)";
        SetHudClass(hs, lay, "btn_toggle_grid", "active", toggleActive, player);
        SetHudVar(hs, lay, "grid_toggle_lbl", "text", toggleLbl, player);
    }
    else
    {
        SetHudClass(hs, lay, "btn_toggle_grid", "active", state.ui.gridExpanded, player);
        SetHudVar(hs, lay, "grid_toggle_lbl", "text", state.ui.gridExpanded ? "Vitrin (5)" : "Genis Katalog (15)", player);
    }

    // Sub-filter pills (sub_0..6) & Rarity pills (rar_0..4)
    auto setSub = [&](int i, bool show, bool active, const char* lbl) {
        char bid[16], lid[20];
        std::snprintf(bid, sizeof(bid), "sub_%d", i);
        std::snprintf(lid, sizeof(lid), "sub_%d_lbl", i);
        SetHudClass(hs, lay, bid, "show", show, player);
        SetHudClass(hs, lay, bid, "active", active, player);
        if (show) SetHudVar(hs, lay, lid, "text", lbl, player);
    };

    bool hasSubPills = true;
    if (cat == SkinCategory::Weapons && state.ui.drillLevel == 0)
    {
        setSub(0, true, state.ui.subTypeFilter == 0, "Tumu");
        setSub(1, true, state.ui.subTypeFilter == 1, "Tabanca");
        setSub(2, true, state.ui.subTypeFilter == 2, "SMG");
        setSub(3, true, state.ui.subTypeFilter == 3, "Tufek");
        setSub(4, true, state.ui.subTypeFilter == 4, "Sniper");
        setSub(5, true, state.ui.subTypeFilter == 5, "Agir");
        setSub(6, false, false, "");
    }
    else if (cat == SkinCategory::Weapons && state.ui.drillLevel == 1)
    {
        setSub(0, true, !state.ui.fullCatalog, "Standart Skinler");
        setSub(1, true, state.ui.fullCatalog, "Tum Katalogu Goster");
        for (int i = 2; i < 7; ++i) setSub(i, false, false, "");
    }
    else if (cat == SkinCategory::Knives)
    {
        const uint16_t activeKnife = (state.ui.drillLevel == 1) ? state.ui.editingKnifeDef : KnifeDefForSubFilter(state.ui.subTypeFilter);
        setSub(0, true, state.ui.drillLevel == 0 && state.ui.subTypeFilter == 0, "Tumu");
        setSub(1, true, activeKnife == 507, "Karambit");
        setSub(2, true, activeKnife == 515, "Butterfly");
        setSub(3, true, activeKnife == 508, "M9");
        setSub(4, true, activeKnife == 523, "Talon");
        setSub(5, true, activeKnife == 525, "Skeleton");
        setSub(6, true, activeKnife == 500, "Bayonet");
    }
    else if (cat == SkinCategory::Gloves)
    {
        const uint16_t activeGlove = (state.ui.drillLevel == 1) ? state.ui.editingGloveDef : GloveDefForSubFilter(state.ui.subTypeFilter);
        setSub(0, true, state.ui.drillLevel == 0 && state.ui.subTypeFilter == 0, "Tumu");
        setSub(1, true, activeGlove == 5030, "Sport");
        setSub(2, true, activeGlove == 5034, "Specialist");
        setSub(3, true, activeGlove == 5031, "Driver");
        setSub(4, true, activeGlove == 5032, "Hand Wraps");
        setSub(5, true, activeGlove == 5033, "Moto");
        setSub(6, true, activeGlove == 5035, "Hydra");
    }
    else if (cat == SkinCategory::Agents)
    {
        setSub(0, true, state.ui.subTypeFilter == 0, "Tumu");
        setSub(1, true, state.ui.subTypeFilter == 1, "T");
        setSub(2, true, state.ui.subTypeFilter == 2, "CT");
        for (int i = 3; i < 7; ++i) setSub(i, false, false, "");
    }
    else if (cat == SkinCategory::Stickers)
    {
        setSub(0, true, state.ui.subTypeFilter == 0, "Tumu");
        setSub(1, true, state.ui.subTypeFilter == 1, "Holo");
        setSub(2, true, state.ui.subTypeFilter == 2, "Foil");
        setSub(3, true, state.ui.subTypeFilter == 3, "Gold");
        for (int i = 4; i < 7; ++i) setSub(i, false, false, "");
    }
    else
    {
        hasSubPills = false;
        for (int i = 0; i < 7; ++i) setSub(i, false, false, "");
    }

    const bool hasRarityPills =
        ((cat == SkinCategory::Weapons || cat == SkinCategory::Knives || cat == SkinCategory::Gloves) && state.ui.drillLevel == 1) ||
        cat == SkinCategory::Agents || cat == SkinCategory::Stickers || cat == SkinCategory::Charms ||
        cat == SkinCategory::Pins || cat == SkinCategory::Patches || cat == SkinCategory::Graffiti;

    auto setRar = [&](int i, bool show, const char* lbl) {
        char bid[16], lid[20];
        std::snprintf(bid, sizeof(bid), "rar_%d", i);
        std::snprintf(lid, sizeof(lid), "rar_%d_lbl", i);
        SetHudClass(hs, lay, bid, "show", show, player);
        SetHudClass(hs, lay, bid, "active", state.ui.rarityFilter == i, player);
        if (show) SetHudVar(hs, lay, lid, "text", lbl, player);
    };
    setRar(0, hasRarityPills, "Tumu");
    setRar(1, hasRarityPills, (cat == SkinCategory::Agents) ? "Master" : "Covert");
    setRar(2, hasRarityPills, (cat == SkinCategory::Agents) ? "Superior" : "Classified");
    setRar(3, hasRarityPills, (cat == SkinCategory::Agents) ? "Exceptional" : "Restricted");
    setRar(4, hasRarityPills, (cat == SkinCategory::Agents) ? "Distinguished" : "Mil-Spec");
    SetHudClass(hs, lay, "sub_bar", "show", hasSubPills || hasRarityPills, player);

    // Build & render catalog cards (5 in Vitrin mode, 15 in Grid mode)
    const auto entries = BuildCatalogEntries(player, state);
    std::snprintf(buf, sizeof(buf), "· %zu Oge", entries.size());
    SetHudVar(hs, lay, "catalog_count", "text", buf, player);

    const int cardsPerPage = state.ui.gridExpanded ? kGridCardsPerPage : kVitrinCardsPerPage;
    const int totalPages = std::max(1, static_cast<int>((entries.size() + cardsPerPage - 1) / cardsPerPage));
    state.ui.page = std::clamp(state.ui.page, 0, totalPages - 1);

    for (int i = 0; i < kMaxCardSlots; ++i)
    {
        char cardId[16], iconId[24], wLbl[24], sLbl[24], tagLbl[24], badgeId[24];
        std::snprintf(cardId, sizeof(cardId), "item_%d", i);
        std::snprintf(iconId, sizeof(iconId), "item_%d_icon", i);
        std::snprintf(wLbl, sizeof(wLbl), "item_%d_weapon", i);
        std::snprintf(sLbl, sizeof(sLbl), "item_%d_name", i);
        std::snprintf(tagLbl, sizeof(tagLbl), "item_%d_tag", i);
        std::snprintf(badgeId, sizeof(badgeId), "item_%d_eq", i);

        const size_t idx = static_cast<size_t>(state.ui.page * cardsPerPage + i);
        if (i < cardsPerPage && idx < entries.size())
        {
            const auto& e = entries[idx];
            const bool isSelected = e.equipped || (static_cast<int>(idx) == state.ui.selectedItemIdx);
            SetHudClass(hs, lay, cardId, "show", true, player);
            SetHudClass(hs, lay, cardId, "selected", isSelected, player);
            ApplyIconClass(hs, lay, cardId, hs.lastCardRarityClass[i], e.rarityClass, player);
            SetHudClass(hs, lay, badgeId, "show", e.equipped, player);
            SetHudVar(hs, lay, wLbl, "text", e.title.c_str(), player);
            SetHudVar(hs, lay, sLbl, "text", e.subtitle.c_str(), player);
            SetHudVar(hs, lay, tagLbl, "text", e.tagText.c_str(), player);
            ApplyIconClass(hs, lay, iconId, hs.lastCardIconClass[i],
                       ResolveIconClass(m_catalog, e.iconClass, false), player);
        }
        else
        {
            SetHudClass(hs, lay, cardId, "show", false, player);
            SetHudClass(hs, lay, cardId, "selected", false, player);
            SetHudClass(hs, lay, badgeId, "show", false, player);
            ApplyIconClass(hs, lay, iconId, hs.lastCardIconClass[i], "", player);
        }
    }

    std::snprintf(buf, sizeof(buf), "%d / %d", state.ui.page + 1, totalPages);
    SetHudVar(hs, lay, "page_label", "text", buf, player);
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

    auto switchCategory = [&](SkinCategory cat) {
        if (cat != SkinCategory::MusicKits)
            StopMusicPreview(player);
        state->ui.category = cat;
        state->ui.drillLevel = 0;
        state->ui.page = 0;
        state->ui.selectedItemIdx = -1;
        state->ui.rarityFilter = 0;
        state->ui.subTypeFilter = 0;
        state->ui.fullCatalog = false;
        state->ui.searchQuery.clear();
        if (cat == SkinCategory::Stickers) state->ui.inspectorTab = StudioInspectorTab::Stickers;
        else if (cat == SkinCategory::Charms) state->ui.inspectorTab = StudioInspectorTab::Charm;
        else state->ui.inspectorTab = StudioInspectorTab::General;
    };

    if (id.rfind("prof_", 0) == 0)
    {
        const int idx = std::atoi(id.c_str() + 5);
        if (idx >= 0 && idx < kMaxProfiles)
        {
            state->activeProfileSlot = idx + 1;
            state->ui.selectedItemIdx = -1;
            state->dirty = true;
            LoadDraftFromProfile(player, *state);
            if (m_applier) m_applier->ApplySpawnCosmetics(player);
            NotifyToast(player, HudToastStyle::Info, "Profil", state->ActiveProfile().name.c_str());
        }
    }
    else if (id == "team_t") { state->ui.editTeam = kTeamT; state->ui.selectedItemIdx = -1; LoadDraftFromProfile(player, *state); }
    else if (id == "team_ct") { state->ui.editTeam = kTeamCT; state->ui.selectedItemIdx = -1; LoadDraftFromProfile(player, *state); }
    else if (id == "team_both") { state->ui.editTeam = kTeamBoth; state->ui.selectedItemIdx = -1; LoadDraftFromProfile(player, *state); }
    else if (id == "btn_sync_teams" || id == "btn_sync_teams_r") { SyncCurrentItemToBothTeams(player, *state); }
    else if (id == "cat_weapons") switchCategory(SkinCategory::Weapons);
    else if (id == "cat_knives") switchCategory(SkinCategory::Knives);
    else if (id == "cat_gloves") switchCategory(SkinCategory::Gloves);
    else if (id == "cat_agents") switchCategory(SkinCategory::Agents);
    else if (id == "cat_stickers") switchCategory(SkinCategory::Stickers);
    else if (id == "cat_charms") switchCategory(SkinCategory::Charms);
    else if (id == "cat_music") switchCategory(SkinCategory::MusicKits);
    else if (id == "cat_pins") switchCategory(SkinCategory::Pins);
    else if (id == "cat_patches") switchCategory(SkinCategory::Patches);
    else if (id == "cat_graffiti") switchCategory(SkinCategory::Graffiti);
    else if (id == "cat_workshop") switchCategory(SkinCategory::WorkshopModels);
    else if (id == "btn_back")
    {
        state->ui.drillLevel = 0;
        state->ui.page = 0;
        state->ui.selectedItemIdx = -1;
        state->ui.rarityFilter = 0;
        state->ui.subTypeFilter = 0;
        state->ui.fullCatalog = false;
        state->ui.searchQuery.clear();
    }
    else if (id == "btn_toggle_grid")
    {
        const bool isPaintDrill =
            (state->ui.drillLevel == 1) &&
            (state->ui.category == SkinCategory::Weapons ||
             state->ui.category == SkinCategory::Knives ||
             state->ui.category == SkinCategory::Gloves);
        if (isPaintDrill)
        {
            if (!state->ui.fullCatalog && !state->ui.gridExpanded)
            {
                state->ui.fullCatalog = true;
                state->ui.gridExpanded = true;
                NotifyToast(player, HudToastStyle::Info, "Tum Katalog", "Tum oyun skinleri bu oge icin acildi.");
            }
            else if (state->ui.fullCatalog && state->ui.gridExpanded)
            {
                state->ui.fullCatalog = false;
                state->ui.gridExpanded = false;
            }
            else
            {
                state->ui.gridExpanded = !state->ui.gridExpanded;
            }
        }
        else
        {
            state->ui.gridExpanded = !state->ui.gridExpanded;
        }
        state->ui.page = 0;
        state->ui.selectedItemIdx = -1;
    }
    else if (id == "btn_shuffle")
    {
        state->shuffleEnabled = !state->shuffleEnabled;
        state->dirty = true;
        NotifyToast(player, HudToastStyle::Info, "Shuffle", state->shuffleEnabled ? "Round basi rastgele favori aktif." : "Devre disi.");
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
                SetHudClass(hs, lay, "armory_root", "show", false, player);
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
        state->ui.selectedItemIdx = -1;
    }
    else if (id == "flt_all") { state->ui.filterMode = 0; state->ui.page = 0; state->ui.selectedItemIdx = -1; }
    else if (id == "flt_fav") { state->ui.filterMode = 1; state->ui.page = 0; state->ui.selectedItemIdx = -1; }
    else if (id == "flt_held")
    {
        const uint16_t held = GetHeldWeaponDefIndex(player);
        if (IsCatalogWeaponDef(held))
        {
            state->ui.category = SkinCategory::Weapons;
            state->ui.editingDefIndex = held;
            state->ui.drillLevel = 1;
            state->ui.filterMode = 2;
            state->ui.page = 0;
            state->ui.selectedItemIdx = -1;
            LoadDraftFromProfile(player, *state);
        }
        else if (IsKnifeDef(held))
        {
            state->ui.category = SkinCategory::Knives;
            state->ui.drillLevel = 1;
            if (held >= 500)
                state->ui.editingKnifeDef = held;
            state->ui.filterMode = 0;
            state->ui.page = 0;
            state->ui.selectedItemIdx = -1;
            LoadDraftFromProfile(player, *state);
            NotifyToast(player, HudToastStyle::Info, "Eldeki Bicak", "Bicak desenlerine gecildi.");
        }
        else
        {
            NotifyToast(player, HudToastStyle::Info, "Eldeki Silah", "Elinizde desenlenebilir bir silah bulunmuyor.");
        }
    }
    else if (id.rfind("sub_", 0) == 0)
    {
        const int sIdx = std::atoi(id.c_str() + 4);
        state->ui.page = 0;
        state->ui.selectedItemIdx = -1;
        if (state->ui.category == SkinCategory::Weapons && state->ui.drillLevel == 1)
        {
            state->ui.fullCatalog = (sIdx == 1);
            if (state->ui.fullCatalog)
                NotifyToast(player, HudToastStyle::Info, "Tum Katalog", "Tum oyun skinleri bu silah icin acildi.");
        }
        else if (state->ui.category == SkinCategory::Knives)
        {
            if (sIdx == 0)
            {
                state->ui.drillLevel = 0;
                state->ui.subTypeFilter = 0;
                state->ui.fullCatalog = false;
            }
            else if (const uint16_t kd = KnifeDefForSubFilter(sIdx); kd > 0)
            {
                state->ui.editingKnifeDef = kd;
                state->ui.draftExtras.knifeDef = kd;
                state->ui.draftExtras.customKnifeModelId[0] = '\0';
                state->ui.subTypeFilter = sIdx;
                state->ui.rarityFilter = 0;
                state->ui.searchQuery.clear();
                state->ui.drillLevel = 1;
                ApplyDraftToProfile(player, *state);
            }
        }
        else if (state->ui.category == SkinCategory::Gloves)
        {
            if (sIdx == 0)
            {
                state->ui.drillLevel = 0;
                state->ui.subTypeFilter = 0;
                state->ui.fullCatalog = false;
            }
            else if (const uint16_t gd = GloveDefForSubFilter(sIdx); gd > 0)
            {
                state->ui.editingGloveDef = gd;
                state->ui.subTypeFilter = sIdx;
                state->ui.rarityFilter = 0;
                state->ui.searchQuery.clear();
                state->ui.drillLevel = 1;
            }
        }
        else
        {
            state->ui.subTypeFilter = std::clamp(sIdx, 0, 6);
        }
    }
    else if (id.rfind("rar_", 0) == 0)
    {
        state->ui.rarityFilter = std::clamp(std::atoi(id.c_str() + 4), 0, 4);
        state->ui.page = 0;
        state->ui.selectedItemIdx = -1;
    }
    else if (id == "page_prev") { if (state->ui.page > 0) state->ui.page--; state->ui.selectedItemIdx = -1; }
    else if (id == "page_next") { state->ui.page++; state->ui.selectedItemIdx = -1; }
    else if (id.rfind("item_", 0) == 0)
    {
        const int localIdx = std::atoi(id.c_str() + 5);
        const int cardsPerPage = state->ui.gridExpanded ? kGridCardsPerPage : kVitrinCardsPerPage;
        const auto entries = BuildCatalogEntries(player, *state);
        const size_t idx = static_cast<size_t>(state->ui.page * cardsPerPage + localIdx);
        if (idx < entries.size())
        {
            const auto& e = entries[idx];
            state->ui.selectedItemIdx = static_cast<int>(idx);

            if (ApplyDisplayEntry(player, *state, e))
            {
                state->ui.drillLevel = 1;
                state->ui.page = 0;
                state->ui.rarityFilter = 0;
                state->ui.fullCatalog = false;
                state->ui.searchQuery.clear();
                state->ui.selectedItemIdx = -1;
                SyncStudioHud(player, *state);
                return;
            }
        }
    }
    else if (id == "tab_general") state->ui.inspectorTab = StudioInspectorTab::General;
    else if (id == "tab_stickers") state->ui.inspectorTab = StudioInspectorTab::Stickers;
    else if (id == "tab_charm") state->ui.inspectorTab = StudioInspectorTab::Charm;
    else if (id.rfind("st_slot_", 0) == 0)
    {
        state->ui.inspectorTab = StudioInspectorTab::Stickers;
        state->ui.activeStickerSlot = std::clamp(std::atoi(id.c_str() + 8), 0, 4);
    }
    else if (id == "ch_slot_0")
    {
        state->ui.inspectorTab = StudioInspectorTab::Charm;
    }
    else if (id == "st_browse") switchCategory(SkinCategory::Stickers);
    else if (id == "ch_browse") switchCategory(SkinCategory::Charms);
    else if (id.rfind("pa_slot_", 0) == 0)
    {
        state->ui.activePatchSlot = std::clamp(std::atoi(id.c_str() + 8), 0, 4);
    }
    else if (id == "pa_browse") switchCategory(SkinCategory::Patches);
    else if (id == "pa_clear")
    {
        state->ui.draftExtras.patches[state->ui.activePatchSlot] = 0;
        ApplyDraftToProfile(player, *state);
        if (m_applier) m_applier->ApplyAgentAndPatches(player);
    }
    else if (id == "pa_clear_all")
    {
        for (uint32_t& p : state->ui.draftExtras.patches) p = 0;
        ApplyDraftToProfile(player, *state);
        if (m_applier) m_applier->ApplyAgentAndPatches(player);
    }
    else if (id.rfind("mus_trk_", 0) == 0)
    {
        PlayMusicPreview(player, *state, std::clamp(std::atoi(id.c_str() + 8), 0, 4));
    }
    else if (id == "mus_stop")
    {
        StopMusicPreview(player);
    }
    else if (id == "btn_spray_test")
    {
        if (m_applier && m_applier->SpawnGraffiti(player))
            NotifyToast(player, HudToastStyle::Success, "Grafiti", "Sprey duvara uygulandi.");
        else
            NotifyToast(player, HudToastStyle::Warning, "Grafiti", "Bir duvara bakarak deneyin veya grafiti secin.");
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
                SetHudClass(hs, lay, "armory_root", "show", false, player);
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
        ToggleActiveItemFavorite(player, *state);
    }
    else if (id.rfind("slot_", 0) == 0)
    {
        state->ui.activeStickerSlot = std::clamp(std::atoi(id.c_str() + 5), 0, 4);
    }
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
    else if (id == "ch_reset")
    {
        state->ui.draftWeapon.charm.offsetX = 0.0f;
        state->ui.draftWeapon.charm.offsetY = 0.0f;
        state->ui.draftWeapon.charm.offsetZ = 0.0f;
        state->ui.draftWeapon.charm.seed = 1;
        ApplyDraftToProfile(player, *state);
    }
    else if (id.rfind("ch_x_seg_", 0) == 0) { state->ui.draftWeapon.charm.offsetX = -0.5f + (std::atoi(id.c_str() + 9) / 15.0f); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("ch_y_seg_", 0) == 0) { state->ui.draftWeapon.charm.offsetY = -0.5f + (std::atoi(id.c_str() + 9) / 11.0f); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("ch_z_seg_", 0) == 0) { state->ui.draftWeapon.charm.offsetZ = -0.5f + (std::atoi(id.c_str() + 9) / 10.0f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_x_m") { state->ui.draftWeapon.charm.offsetX = std::max(-0.5f, state->ui.draftWeapon.charm.offsetX - 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_x_p") { state->ui.draftWeapon.charm.offsetX = std::min(0.5f, state->ui.draftWeapon.charm.offsetX + 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_y_m") { state->ui.draftWeapon.charm.offsetY = std::max(-0.5f, state->ui.draftWeapon.charm.offsetY - 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_y_p") { state->ui.draftWeapon.charm.offsetY = std::min(0.5f, state->ui.draftWeapon.charm.offsetY + 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_z_m") { state->ui.draftWeapon.charm.offsetZ = std::max(-0.5f, state->ui.draftWeapon.charm.offsetZ - 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id == "ch_z_p") { state->ui.draftWeapon.charm.offsetZ = std::min(0.5f, state->ui.draftWeapon.charm.offsetZ + 0.05f); ApplyDraftToProfile(player, *state); }
    else if (id.rfind("ch_seed_seg_", 0) == 0)
    {
        const int seg = std::atoi(id.c_str() + 12);
        state->ui.draftWeapon.charm.seed = static_cast<uint32_t>(std::max(1, static_cast<int>(std::round((static_cast<float>(seg) / 15.0f) * 99999.0f))));
        ApplyDraftToProfile(player, *state);
    }
    else if (id == "ch_seed_m500")
    {
        state->ui.draftWeapon.charm.seed = (state->ui.draftWeapon.charm.seed > 501) ? (state->ui.draftWeapon.charm.seed - 500) : 1;
        ApplyDraftToProfile(player, *state);
    }
    else if (id == "ch_seed_p500")
    {
        state->ui.draftWeapon.charm.seed = std::min<uint32_t>(99999, state->ui.draftWeapon.charm.seed + 500);
        ApplyDraftToProfile(player, *state);
    }
    else if (id == "btn_share")
    {
        const std::string code = InspectCodec::EncodeShareCode(state->ActiveProfile());
        state->ActiveProfile().shareCode = code;
        player->PrintToChat(("[S2M Skins] Loadout Paylasim Kodu: " + code).c_str());
        NotifyToast(player, HudToastStyle::Success, "Paylasim Kodu", code.c_str());
    }
    else if (id == "btn_reset_cur")
    {
        ResetCurrentCategoryItem(player, *state);
    }

    SyncStudioHud(player, *state);
}

void UiController::FlushRetiredHtmlMenus()
{
    if (m_retiredHtmlMenus.empty())
        return;
    // Called from GameFrame (outside any menu option callback), so old menu
    // objects and their OnSelect lambdas are guaranteed to be done executing.
    m_retiredHtmlMenus.clear();
}

CenterHtmlMenu* UiController::StoreHtmlMenu(CCSPlayerController* player, std::unique_ptr<CenterHtmlMenu> menu)
{
    CenterHtmlMenu* raw = menu.get();
    const int slot = player ? player->GetSlot() : -1;
    if (slot >= 0 && slot < 64)
    {
        if (m_playerHtmlMenus[slot])
            m_retiredHtmlMenus.push_back(std::move(m_playerHtmlMenus[slot]));
        m_playerHtmlMenus[slot] = std::move(menu);
    }
    else
    {
        m_retiredHtmlMenus.push_back(std::move(menu));
    }

    // Safety cap if GameFrame hook is unavailable.
    if (!m_hGameFrameHook && m_retiredHtmlMenus.size() > 64)
        m_retiredHtmlMenus.erase(m_retiredHtmlMenus.begin());
    return raw;
}

bool UiController::ApplyDisplayEntry(CCSPlayerController* player, PlayerSkinState& state, const DisplayEntry& e)
{
    if (e.isDrillPicker)
    {
        if (state.ui.category == SkinCategory::Weapons)
        {
            state.ui.editingDefIndex = e.defIndex;
            LoadDraftFromProfile(player, state);
        }
        else if (state.ui.category == SkinCategory::Knives)
        {
            state.ui.editingKnifeDef = e.defIndex;
            state.ui.draftExtras.knifeDef = e.defIndex;
            state.ui.draftExtras.customKnifeModelId[0] = '\0';
            ApplyDraftToProfile(player, state);
        }
        else if (state.ui.category == SkinCategory::Gloves)
        {
            state.ui.editingGloveDef = e.defIndex;
        }
        return true;
    }

    if (state.ui.category == SkinCategory::Weapons)
    {
        state.ui.editingDefIndex = e.defIndex;
        state.ui.draftWeapon.defIndex = e.defIndex;
        state.ui.draftWeapon.paintKit = e.paintKit;
        state.ui.draftWeapon.customModelId[0] = '\0';
    }
    else if (state.ui.category == SkinCategory::Knives)
    {
        state.ui.draftExtras.knifeDef = e.defIndex;
        state.ui.draftExtras.knifePaint = e.paintKit;
        state.ui.draftExtras.customKnifeModelId[0] = '\0';
    }
    else if (state.ui.category == SkinCategory::Gloves)
    {
        state.ui.draftExtras.gloveDef = e.defIndex;
        state.ui.draftExtras.glovePaint = e.paintKit;
    }
    else if (state.ui.category == SkinCategory::Agents)
    {
        std::snprintf(state.ui.draftExtras.agentModel, sizeof(state.ui.draftExtras.agentModel), "%s", e.modelPath.c_str());
        state.ui.draftExtras.customAgentModelId[0] = '\0';
    }
    else if (state.ui.category == SkinCategory::Stickers)
    {
        state.ui.draftWeapon.stickers[state.ui.activeStickerSlot].id = e.extraId;
    }
    else if (state.ui.category == SkinCategory::Charms)
    {
        state.ui.draftWeapon.charm.id = e.extraId;
    }
    else if (state.ui.category == SkinCategory::WorkshopModels)
    {
        const CustomWorkshopModel* wm = m_catalog ? m_catalog->FindWorkshopModel(e.customModelId) : nullptr;
        if (wm && wm->category == SkinCategory::Agents)
        {
            std::snprintf(state.ui.draftExtras.customAgentModelId, sizeof(state.ui.draftExtras.customAgentModelId), "%s", e.customModelId.c_str());
        }
        else if (wm && wm->category == SkinCategory::Gloves)
        {
            std::snprintf(state.ui.draftExtras.customGloveModelId, sizeof(state.ui.draftExtras.customGloveModelId), "%s", e.customModelId.c_str());
        }
        else if ((wm && wm->category == SkinCategory::Knives) || e.defIndex >= 500)
        {
            std::snprintf(state.ui.draftExtras.customKnifeModelId, sizeof(state.ui.draftExtras.customKnifeModelId), "%s", e.customModelId.c_str());
        }
        else
        {
            if (e.defIndex > 0)
                state.ui.editingDefIndex = e.defIndex;
            std::snprintf(state.ui.draftWeapon.customModelId, sizeof(state.ui.draftWeapon.customModelId), "%s", e.customModelId.c_str());
        }
    }
    else if (e.favType == "music")
    {
        state.ui.draftExtras.musicKit = static_cast<uint16_t>(e.extraId);
        StopMusicPreview(player);
    }
    else if (e.favType == "pin")
    {
        state.ui.draftExtras.pinId = e.extraId;
    }
    else if (e.favType == "patch")
    {
        if (e.isResetEntry)
        {
            for (uint32_t& p : state.ui.draftExtras.patches)
                p = 0;
        }
        else
        {
            state.ui.draftExtras.patches[state.ui.activePatchSlot] = e.extraId;
        }
    }
    else if (e.favType == "graffiti")
    {
        state.ui.draftExtras.graffitiId = e.extraId;
    }

    ApplyDraftToProfile(player, state);
    return false;
}

void UiController::OpenHtmlMenu(CCSPlayerController* player, SkinCategory cat)
{
    OpenHtmlCategory(player, cat, false);
}

bool UiController::OpenHtmlHub(CCSPlayerController* player)
{
    if (!player || player->IsBot())
        return false;
    if (!g_pSource2ModMenus || !m_storage)
    {
        SOURCE2MOD_LOG("HATA: OpenHtmlHub basarisiz (Menus=%p, Storage=%p, slot=%d).\n",
                       static_cast<void*>(g_pSource2ModMenus), static_cast<void*>(m_storage), player->GetSlot());
        player->PrintToChat("[S2M Skins] Menu sistemi kullanilamiyor (ISource2ModMenus/Storage eksik).");
        return false;
    }
    if (player->GetSteamID() == 0)
    {
        SOURCE2MOD_LOG("UYARI: OpenHtmlHub engellendi; SteamID 0 (slot=%d).\n", player->GetSlot());
        player->PrintToChat("[S2M Skins] SteamID henuz dogrulanmadi; birkac saniye bekleyip tekrar deneyin.");
        return false;
    }
    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Html;
    auto& state = m_storage->GetOrCreatePlayerState(player->GetSteamID(), player->GetSlot(), defMode);
    state.ui.drillLevel = 0;
    LoadDraftFromProfile(player, state);

    auto menu = std::make_unique<CenterHtmlMenu>("S2M WeaponSkins // Ana Menu");
    menu->SetPostSelectAction(PostSelectAction::Nothing);

    const uint16_t held = GetHeldWeaponDefIndex(player);
    if (IsCatalogWeaponDef(held))
    {
        const auto* wd = m_catalog ? m_catalog->FindWeaponByDefIndex(held) : nullptr;
        const std::string label = std::string("[Aktif Silah] ") + (wd ? wd->displayName : "Silah") + " Skin Sec";
        menu->AddMenuOption(label, [this, held](CCSPlayerController* p, ChatMenuOption&) {
            if (!p || !m_storage) return;
            const UiMode dm = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Panorama;
            auto& st = m_storage->GetOrCreatePlayerState(p->GetSteamID(), p->GetSlot(), dm);
            st.ui.editingDefIndex = held;
            st.ui.drillLevel = 1;
            OpenHtmlCategory(p, SkinCategory::Weapons, true);
        });
    }

    auto addCat = [&](const char* label, SkinCategory cat) {
        menu->AddMenuOption(label, [this, cat](CCSPlayerController* p, ChatMenuOption&) {
            OpenHtmlCategory(p, cat, false);
        });
    };

    addCat("Silahlar (Weapons)", SkinCategory::Weapons);
    addCat("Bicaklar (Knives)", SkinCategory::Knives);
    addCat("Eldivenler (Gloves)", SkinCategory::Gloves);
    addCat("Ajanlar (Agents)", SkinCategory::Agents);
    addCat("Stickerlar (Stickers)", SkinCategory::Stickers);
    addCat("Charm (Keychains)", SkinCategory::Charms);
    addCat("Muzik Kitleri", SkinCategory::MusicKits);
    addCat("Rozetler (Pins)", SkinCategory::Pins);
    addCat("Yamalar (Patches)", SkinCategory::Patches);
    addCat("Grafiti", SkinCategory::Graffiti);
    if (m_catalog && !m_catalog->WorkshopModels().empty())
        addCat("Ozel Modeller (Workshop)", SkinCategory::WorkshopModels);

    menu->AddMenuOption("Ayarlar (Wear / Seed / StatTrak / Takim)", [this](CCSPlayerController* p, ChatMenuOption&) {
        OpenHtmlSettings(p);
    });
    menu->AddMenuOption("Panorama Armory (!ws panorama)", [this](CCSPlayerController* p, ChatMenuOption&) {
        if (!p || !m_storage) return;
        const UiMode dm = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Html;
        auto& st = m_storage->GetOrCreatePlayerState(p->GetSteamID(), p->GetSlot(), dm);
        st.preferredUiMode = UiMode::Panorama;
        st.dirty = true;
        if (g_pSource2ModMenus)
            g_pSource2ModMenus->CloseActiveMenu(p);
        const int slotIdx = p->GetSlot();
        if (slotIdx >= 0 && slotIdx < 64)
            m_sentPanoramaHint[slotIdx] = false;
        if (!OpenStudio(p, SkinCategory::Weapons))
            p->PrintToChat("[S2M Skins] Panorama Armory acilamadi; '!ws html' kullanin.");
    });

    g_pSource2ModMenus->OpenCenterHtmlMenu(player, StoreHtmlMenu(player, std::move(menu)));
    return true;
}

bool UiController::OpenHtmlCategory(CCSPlayerController* player, SkinCategory cat, bool preserveDrill)
{
    if (!player || player->IsBot())
        return false;
    if (!g_pSource2ModMenus || !m_storage)
    {
        SOURCE2MOD_LOG("HATA: OpenHtmlCategory basarisiz (Menus=%p, Storage=%p, slot=%d).\n",
                       static_cast<void*>(g_pSource2ModMenus), static_cast<void*>(m_storage), player->GetSlot());
        player->PrintToChat("[S2M Skins] Menu sistemi kullanilamiyor (ISource2ModMenus/Storage eksik).");
        return false;
    }
    if (player->GetSteamID() == 0)
    {
        SOURCE2MOD_LOG("UYARI: OpenHtmlCategory engellendi; SteamID 0 (slot=%d).\n", player->GetSlot());
        player->PrintToChat("[S2M Skins] SteamID henuz dogrulanmadi; birkac saniye bekleyip tekrar deneyin.");
        return false;
    }
    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Html;
    auto& state = m_storage->GetOrCreatePlayerState(player->GetSteamID(), player->GetSlot(), defMode);
    state.ui.category = cat;
    if (!preserveDrill)
    {
        state.ui.drillLevel = 0;
        state.ui.fullCatalog = false;
    }

    state.ui.searchQuery.clear();
    state.ui.filterMode = 0;
    state.ui.rarityFilter = 0;
    state.ui.subTypeFilter = 0;
    LoadDraftFromProfile(player, state);

    std::string title = "S2M Skins";
    if (cat == SkinCategory::Weapons)
    {
        if (state.ui.drillLevel == 0)
            title = "S2M // Silah Secimi";
        else if (m_catalog)
        {
            const auto* wd = m_catalog->FindWeaponByDefIndex(state.ui.editingDefIndex);
            title = wd ? ("S2M // " + wd->displayName) : "S2M // Silah Skinleri";
        }
    }
    else if (cat == SkinCategory::Knives)
    {
        if (state.ui.drillLevel == 0)
            title = "S2M // Bicaklar";
        else if (m_catalog)
        {
            const auto* kd = m_catalog->FindWeaponByDefIndex(state.ui.editingKnifeDef);
            title = kd ? ("S2M // " + kd->displayName) : "S2M // Bicak Desenleri";
        }
    }
    else if (cat == SkinCategory::Gloves)
    {
        if (state.ui.drillLevel == 0)
            title = "S2M // Eldivenler";
        else if (m_catalog)
        {
            const auto* gd = m_catalog->FindWeaponByDefIndex(state.ui.editingGloveDef);
            title = gd ? ("S2M // " + gd->displayName) : "S2M // Eldiven Desenleri";
        }
    }
    else if (cat == SkinCategory::Agents) title = "S2M // Ajanlar";
    else if (cat == SkinCategory::Stickers) title = "S2M // Stickerlar";
    else if (cat == SkinCategory::Charms) title = "S2M // Charm";
    else if (cat == SkinCategory::MusicKits) title = "S2M // Muzik Kitleri";
    else if (cat == SkinCategory::Pins) title = "S2M // Rozetler";
    else if (cat == SkinCategory::Patches) title = "S2M // Ajan Yamalari";
    else if (cat == SkinCategory::Graffiti) title = "S2M // Grafiti";
    else if (cat == SkinCategory::WorkshopModels) title = "S2M // Ozel Modeller";

    auto menu = std::make_unique<CenterHtmlMenu>(std::move(title));
    menu->SetPostSelectAction(PostSelectAction::Nothing);

    menu->AddMenuOption("< Geri", [this, cat, drill = state.ui.drillLevel](CCSPlayerController* p, ChatMenuOption&) {
        if (!p) return;
        if (drill == 1)
            OpenHtmlCategory(p, cat, false);
        else
            OpenHtmlHub(p);
    });

    if (state.ui.drillLevel == 1 &&
        (cat == SkinCategory::Weapons || cat == SkinCategory::Knives || cat == SkinCategory::Gloves))
    {
        const std::string catToggleLabel = state.ui.fullCatalog
                                               ? "[X] Tum Katalog Acik (Standarta Don)"
                                               : "[+] Tum Katalogu Goster (Tum Skinler)";
        menu->AddMenuOption(catToggleLabel, [this, cat](CCSPlayerController* p, ChatMenuOption&) {
            if (!p || !m_storage) return;
            auto* st = m_storage->GetPlayerState(p->GetSteamID());
            if (!st) return;
            st->ui.fullCatalog = !st->ui.fullCatalog;
            OpenHtmlCategory(p, cat, true);
        });
    }

    const auto entries = BuildCatalogEntries(player, state);
    if (entries.empty())
    {
        menu->AddText("Bu kategoride gosterilecek oge bulunamadi.");
        SOURCE2MOD_LOG("UYARI: OpenHtmlCategory bos liste dondu (cat=%d, drill=%d, fullCatalog=%d, slot=%d).\n",
                       static_cast<int>(cat), state.ui.drillLevel, state.ui.fullCatalog ? 1 : 0, player->GetSlot());
    }
    for (const auto& e : entries)
    {
        std::string label = e.title + " | " + e.subtitle + (e.equipped ? " [TAKILI]" : "");
        auto& opt = menu->AddMenuOption(std::move(label), [this, e](CCSPlayerController* p, ChatMenuOption&) {
            if (!p || !m_storage) return;
            auto* st = m_storage->GetPlayerState(p->GetSteamID());
            if (!st) return;

            if (ApplyDisplayEntry(p, *st, e))
            {
                st->ui.drillLevel = 1;
                OpenHtmlCategory(p, st->ui.category, true);
                return;
            }
            NotifyToast(p, HudToastStyle::Success, "Uygulandi", e.subtitle.c_str());
        });
        if (!e.isDrillPicker)
            opt.StayOnPage = true;
    }

    g_pSource2ModMenus->OpenCenterHtmlMenu(player, StoreHtmlMenu(player, std::move(menu)));
    return true;
}

bool UiController::OpenHtmlSettings(CCSPlayerController* player)
{
    if (!player || player->IsBot())
        return false;
    if (!g_pSource2ModMenus || !m_storage)
    {
        SOURCE2MOD_LOG("HATA: OpenHtmlSettings basarisiz (Menus=%p, Storage=%p, slot=%d).\n",
                       static_cast<void*>(g_pSource2ModMenus), static_cast<void*>(m_storage), player->GetSlot());
        player->PrintToChat("[S2M Skins] Menu sistemi kullanilamiyor (ISource2ModMenus/Storage eksik).");
        return false;
    }
    if (player->GetSteamID() == 0)
        return false;
    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Html;
    auto& state = m_storage->GetOrCreatePlayerState(player->GetSteamID(), player->GetSlot(), defMode);
    LoadDraftFromProfile(player, state);

    auto menu = std::make_unique<CenterHtmlMenu>("S2M // Ayarlar");
    menu->SetPostSelectAction(PostSelectAction::Nothing);

    menu->AddMenuOption("< Ana Menu", [this](CCSPlayerController* p, ChatMenuOption&) {
        OpenHtmlHub(p);
    });

    const char* teamLabel = (state.ui.editTeam == kTeamT) ? "Sadece T"
                          : (state.ui.editTeam == kTeamCT) ? "Sadece CT"
                                                           : "Her Ikisi (T + CT)";
    menu->AddMenuOption(std::string("Takim: ") + teamLabel, [this](CCSPlayerController* p, ChatMenuOption&) {
        if (!p || !m_storage) return;
        auto* st = m_storage->GetPlayerState(p->GetSteamID());
        if (!st) return;
        if (st->ui.editTeam == kTeamBoth) st->ui.editTeam = kTeamT;
        else if (st->ui.editTeam == kTeamT) st->ui.editTeam = kTeamCT;
        else st->ui.editTeam = kTeamBoth;
        LoadDraftFromProfile(p, *st);
        OpenHtmlSettings(p);
    });

    auto applyWearPreset = [&](const char* label, float val) {
        auto& opt = menu->AddMenuOption(label, [this, val](CCSPlayerController* p, ChatMenuOption&) {
            if (!p || !m_storage) return;
            auto* st = m_storage->GetPlayerState(p->GetSteamID());
            if (!st) return;
            if (st->ui.category == SkinCategory::Knives) st->ui.draftExtras.knifeWear = val;
            else if (st->ui.category == SkinCategory::Gloves) st->ui.draftExtras.gloveWear = val;
            else st->ui.draftWeapon.wear = val;
            ApplyDraftToProfile(p, *st);
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.2f", val);
            NotifyToast(p, HudToastStyle::Success, "Wear", buf);
        });
        opt.StayOnPage = true;
    };

    applyWearPreset("Wear: Factory New (0.01)", 0.01f);
    applyWearPreset("Wear: Minimal Wear (0.08)", 0.08f);
    applyWearPreset("Wear: Field-Tested (0.18)", 0.18f);
    applyWearPreset("Wear: Well-Worn (0.40)", 0.40f);
    applyWearPreset("Wear: Battle-Scarred (0.70)", 0.70f);

    const bool stOn = (state.ui.category == SkinCategory::Knives) ? state.ui.draftExtras.knifeStatTrak
                                                                  : state.ui.draftWeapon.statTrakEnabled;
    menu->AddMenuOption(std::string("StatTrak: ") + (stOn ? "ACIK" : "KAPALI"), [this](CCSPlayerController* p, ChatMenuOption&) {
        if (!p || !m_storage) return;
        auto* st = m_storage->GetPlayerState(p->GetSteamID());
        if (!st) return;
        if (st->ui.category == SkinCategory::Knives)
            st->ui.draftExtras.knifeStatTrak = !st->ui.draftExtras.knifeStatTrak;
        else
            st->ui.draftWeapon.statTrakEnabled = !st->ui.draftWeapon.statTrakEnabled;
        ApplyDraftToProfile(p, *st);
        OpenHtmlSettings(p);
    });

    auto& seedOpt = menu->AddMenuOption("Rastgele Pattern Seed", [this](CCSPlayerController* p, ChatMenuOption&) {
        if (!p || !m_storage) return;
        auto* st = m_storage->GetPlayerState(p->GetSteamID());
        if (!st) return;
        static std::mt19937 rng{ std::random_device{}() };
        const int32_t seedVal = static_cast<int32_t>(rng() % 1001);
        if (st->ui.category == SkinCategory::Knives) st->ui.draftExtras.knifeSeed = seedVal;
        else if (st->ui.category == SkinCategory::Gloves) st->ui.draftExtras.gloveSeed = seedVal;
        else st->ui.draftWeapon.seed = seedVal;
        ApplyDraftToProfile(p, *st);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%d", seedVal);
        NotifyToast(p, HudToastStyle::Success, "Pattern Seed", buf);
    });
    seedOpt.StayOnPage = true;

    menu->AddMenuOption("Sticker Slotu: " + std::to_string(state.ui.activeStickerSlot + 1) + "/5",
                        [this](CCSPlayerController* p, ChatMenuOption&) {
                            if (!p || !m_storage) return;
                            auto* st = m_storage->GetPlayerState(p->GetSteamID());
                            if (!st) return;
                            st->ui.activeStickerSlot = (st->ui.activeStickerSlot + 1) % 5;
                            OpenHtmlSettings(p);
                        });

    menu->AddMenuOption("Yama Slotu: " + std::to_string(state.ui.activePatchSlot + 1) + "/5",
                        [this](CCSPlayerController* p, ChatMenuOption&) {
                            if (!p || !m_storage) return;
                            auto* st = m_storage->GetPlayerState(p->GetSteamID());
                            if (!st) return;
                            st->ui.activePatchSlot = (st->ui.activePatchSlot + 1) % 5;
                            OpenHtmlSettings(p);
                        });

    g_pSource2ModMenus->OpenCenterHtmlMenu(player, StoreHtmlMenu(player, std::move(menu)));
    return true;
}

HookReturn<void> UiController::OnPlayerChat(PlayerChatContext& ctx, bool post)
{
    (void)post;
    if (!ctx.controller || !ctx.message || !m_storage)
        return Action::Ignore;

    auto* state = m_storage->GetPlayerState(ctx.controller->GetSteamID());
    if (!state || state->pendingPrompt == PendingChatPrompt::None)
        return Action::Ignore;

    const std::string line(ctx.message);
    if (!line.empty() && (line[0] == '!' || line[0] == '/'))
    {
        state->pendingPrompt = PendingChatPrompt::None;
        return Action::Ignore;
    }

    const PendingChatPrompt mode = state->pendingPrompt;
    state->pendingPrompt = PendingChatPrompt::None;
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
    if (!g_pSource2ModCommands)
    {
        SOURCE2MOD_LOG("HATA: RegisterCommands basarisiz (g_pSource2ModCommands=null)!\n");
        return;
    }

    int count = 0;
    auto bindStudio = [&](const char* cmd, SkinCategory cat) {
        g_pSource2ModCommands->RegisterConCommand(cmd, [this, cat](const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, bool) {
            CmdOpenStudio(ctx, args, cat);
        });
        ++count;
    };

    bindStudio("ws", SkinCategory::Weapons);
    bindStudio("skins", SkinCategory::Weapons);
    bindStudio("knife", SkinCategory::Knives);
    bindStudio("bicak", SkinCategory::Knives);
    bindStudio("gloves", SkinCategory::Gloves);
    bindStudio("eldiven", SkinCategory::Gloves);
    bindStudio("agents", SkinCategory::Agents);
    bindStudio("ajan", SkinCategory::Agents);
    bindStudio("sticker", SkinCategory::Stickers);
    bindStudio("charm", SkinCategory::Charms);
    bindStudio("music", SkinCategory::MusicKits);
    bindStudio("pin", SkinCategory::Pins);
    bindStudio("patch", SkinCategory::Patches);
    bindStudio("graffiti", SkinCategory::Graffiti);

    g_pSource2ModCommands->RegisterConCommand("float", [this](const auto& c, const auto& a, bool) { CmdSetFloat(c, a); });
    g_pSource2ModCommands->RegisterConCommand("seed", [this](const auto& c, const auto& a, bool) { CmdSetSeed(c, a); });
    g_pSource2ModCommands->RegisterConCommand("nametag", [this](const auto& c, const auto& a, bool) { CmdSetNameTag(c, a); });
    g_pSource2ModCommands->RegisterConCommand("inspect", [this](const auto& c, const auto& a, bool) { CmdInspectLink(c, a); });
    g_pSource2ModCommands->RegisterConCommand("copy", [this](const auto& c, const auto& a, bool) { CmdCopyPlayer(c, a); });
    g_pSource2ModCommands->RegisterConCommand("loadout", [this](const auto& c, const auto& a, bool) { CmdLoadout(c, a); });
    g_pSource2ModCommands->RegisterConCommand("shuffle", [this](const auto& c, const auto& a, bool) { CmdToggleShuffle(c, a); });
    g_pSource2ModCommands->RegisterConCommand("wp", [this](const auto& c, const auto& a, bool) { CmdReloadMe(c, a); });
    g_pSource2ModCommands->RegisterConCommand("s2m_skins_reload", [this](const auto& c, const auto& a, bool) { CmdAdminReload(c, a); }, "s2m_skins.admin");
    g_pSource2ModCommands->RegisterConCommand("s2m_skins_catalog_stats", [this](const auto& c, const auto& a, bool) { CmdCatalogStats(c, a); }, "s2m_skins.admin");
    count += 10;

    SOURCE2MOD_LOG("Komutlar kaydedildi: %d adet (!ws, !skins, !knife, !gloves, !agents, !sticker, !charm, !music, !pin, !patch, !graffiti, vb.).\n", count);
}

void UiController::CmdOpenStudio(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, SkinCategory cat)
{
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player)
    {
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Bu komut yalnizca oyun icindeki oyuncular tarafindan kullanilabilir.");
        return;
    }

    if (args.ArgC() >= 2 && m_storage)
    {
        const std::string sub = ToLowerAscii(args.Arg(1));
        if (sub == "html" || sub == "menu")
        {
            const uint64_t sid = player->GetSteamID();
            if (sid == 0)
            {
                player->PrintToChat("[S2M Skins] SteamID henuz dogrulanmadi; birkac saniye bekleyip tekrar deneyin.");
                return;
            }
            const UiMode dm = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Html;
            auto& st = m_storage->GetOrCreatePlayerState(sid, player->GetSlot(), dm);
            st.preferredUiMode = UiMode::Html;
            st.pendingPrompt = PendingChatPrompt::None;
            st.dirty = true;
            CloseStudio(player);
            if (cat == SkinCategory::Weapons)
                OpenHtmlHub(player);
            else
                OpenHtmlCategory(player, cat, false);
            return;
        }
        if (sub == "armory" || sub == "panorama" || sub == "studio" || sub == "hud")
        {
            const uint64_t sid = player->GetSteamID();
            if (sid == 0)
            {
                player->PrintToChat("[S2M Skins] SteamID henuz dogrulanmadi; birkac saniye bekleyip tekrar deneyin.");
                return;
            }
            const UiMode dm = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Html;
            auto& st = m_storage->GetOrCreatePlayerState(sid, player->GetSlot(), dm);
            st.preferredUiMode = UiMode::Panorama;
            st.pendingPrompt = PendingChatPrompt::None;
            st.dirty = true;
            if (g_pSource2ModMenus)
                g_pSource2ModMenus->CloseActiveMenu(player);
            const int slotIdx = player->GetSlot();
            if (slotIdx >= 0 && slotIdx < 64)
                m_sentPanoramaHint[slotIdx] = false;
            if (!OpenStudio(player, cat))
                player->PrintToChat("[S2M Skins] Panorama Armory acilamadi; '!ws html' kullanin.");
            return;
        }
        if (sub == "close" || sub == "kapat")
        {
            CloseStudio(player);
            if (g_pSource2ModMenus)
                g_pSource2ModMenus->CloseActiveMenu(player);
            return;
        }
    }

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
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage || player->GetSteamID() == 0) return;
    if (args.ArgC() < 2) { OpenStudio(player, SkinCategory::Weapons); return; }

    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Panorama;
    auto& state = m_storage->GetOrCreatePlayerState(player->GetSteamID(), player->GetSlot(), defMode);
    const uint16_t held = GetHeldWeaponDefIndex(player);
    const float wearVal = std::clamp(std::strtof(args.Arg(1), nullptr), 0.0001f, 1.0f);
    if (IsKnifeDef(held))
    {
        state.ui.category = SkinCategory::Knives;
        LoadDraftFromProfile(player, state);
        state.ui.draftExtras.knifeWear = wearVal;
    }
    else
    {
        state.ui.category = SkinCategory::Weapons;
        if (IsCatalogWeaponDef(held))
            state.ui.editingDefIndex = held;
        LoadDraftFromProfile(player, state);
        state.ui.draftWeapon.wear = wearVal;
    }
    ApplyDraftToProfile(player, state);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", wearVal);
    NotifyToast(player, HudToastStyle::Success, "Float", buf);
}

void UiController::CmdSetSeed(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage || player->GetSteamID() == 0) return;
    if (args.ArgC() < 2) { OpenStudio(player, SkinCategory::Weapons); return; }

    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Panorama;
    auto& state = m_storage->GetOrCreatePlayerState(player->GetSteamID(), player->GetSlot(), defMode);
    const uint16_t held = GetHeldWeaponDefIndex(player);
    const int32_t seedVal = std::clamp(std::atoi(args.Arg(1)), 0, 1000);
    if (IsKnifeDef(held))
    {
        state.ui.category = SkinCategory::Knives;
        LoadDraftFromProfile(player, state);
        state.ui.draftExtras.knifeSeed = seedVal;
    }
    else
    {
        state.ui.category = SkinCategory::Weapons;
        if (IsCatalogWeaponDef(held))
            state.ui.editingDefIndex = held;
        LoadDraftFromProfile(player, state);
        state.ui.draftWeapon.seed = seedVal;
    }
    ApplyDraftToProfile(player, state);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%d", seedVal);
    NotifyToast(player, HudToastStyle::Success, "Pattern Seed", buf);
}

void UiController::CmdSetNameTag(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage || player->GetSteamID() == 0) return;

    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Panorama;
    auto& state = m_storage->GetOrCreatePlayerState(player->GetSteamID(), player->GetSlot(), defMode);
    const uint16_t held = GetHeldWeaponDefIndex(player);
    const char* tagText = (args.ArgC() >= 2) ? args.ArgS() : "";
    if (IsKnifeDef(held))
    {
        state.ui.category = SkinCategory::Knives;
        LoadDraftFromProfile(player, state);
        std::snprintf(state.ui.draftExtras.knifeNameTag, sizeof(state.ui.draftExtras.knifeNameTag), "%s", tagText);
        ApplyDraftToProfile(player, state);
        NotifyToast(player, HudToastStyle::Success, "NameTag", state.ui.draftExtras.knifeNameTag[0] ? state.ui.draftExtras.knifeNameTag : "Temizlendi");
    }
    else
    {
        state.ui.category = SkinCategory::Weapons;
        if (IsCatalogWeaponDef(held))
            state.ui.editingDefIndex = held;
        LoadDraftFromProfile(player, state);
        std::snprintf(state.ui.draftWeapon.nameTag, sizeof(state.ui.draftWeapon.nameTag), "%s", tagText);
        ApplyDraftToProfile(player, state);
        NotifyToast(player, HudToastStyle::Success, "NameTag", state.ui.draftWeapon.nameTag[0] ? state.ui.draftWeapon.nameTag : "Temizlendi");
    }
}

void UiController::CmdInspectLink(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage || player->GetSteamID() == 0 || args.ArgC() < 2) return;

    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Panorama;
    auto& state = m_storage->GetOrCreatePlayerState(player->GetSteamID(), player->GetSlot(), defMode);

    auto dec = InspectCodec::DecodeInspectLink(args.ArgS());
    if (!dec)
    {
        NotifyToast(player, HudToastStyle::Danger, "Inspect", "Gecersiz inspect linki.");
        return;
    }

    if (IsKnifeDef(dec->defIndex))
    {
        state.ui.category = SkinCategory::Knives;
        state.ui.editingKnifeDef = dec->defIndex;
        LoadDraftFromProfile(player, state);
        state.ui.draftExtras.knifeDef = dec->defIndex;
        state.ui.draftExtras.knifePaint = dec->paintKit;
        state.ui.draftExtras.knifeWear = dec->wear;
        state.ui.draftExtras.knifeSeed = dec->seed;
        state.ui.draftExtras.knifeStatTrak = dec->hasStatTrak;
        state.ui.draftExtras.knifeStatTrakKills = dec->statTrakKills;
        std::snprintf(state.ui.draftExtras.knifeNameTag, sizeof(state.ui.draftExtras.knifeNameTag), "%s", dec->customName.c_str());
    }
    else
    {
        state.ui.category = SkinCategory::Weapons;
        state.ui.editingDefIndex = dec->defIndex;
        LoadDraftFromProfile(player, state);
        state.ui.draftWeapon.defIndex = dec->defIndex;
        state.ui.draftWeapon.paintKit = dec->paintKit;
        state.ui.draftWeapon.wear = dec->wear;
        state.ui.draftWeapon.seed = dec->seed;
        state.ui.draftWeapon.statTrakEnabled = dec->hasStatTrak;
        state.ui.draftWeapon.statTrakKills = dec->statTrakKills;
        std::snprintf(state.ui.draftWeapon.nameTag, sizeof(state.ui.draftWeapon.nameTag), "%s", dec->customName.c_str());
        for (int i = 0; i < 5; ++i) state.ui.draftWeapon.stickers[i] = dec->stickers[i];
        state.ui.draftWeapon.charm = dec->charm;
    }
    ApplyDraftToProfile(player, state);
    NotifyToast(player, HudToastStyle::Success, "Inspect", "Skin ve tum sticker/charm eklendi.");
}

void UiController::CmdCopyPlayer(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args)
{
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage || !g_pSource2ModTargeting || args.ArgC() < 2) return;

    std::vector<CPlayerSlot> targets;
    Source2ModTargetName tName;
    int n = g_pSource2ModTargeting->ProcessTargetString(args.Arg(1), ctx.GetPlayerSlot(), SOURCE2MOD_TARGET_NO_MULTI | SOURCE2MOD_TARGET_NO_IMMUNITY, targets, &tName);
    if (n <= 0 || targets.empty())
    {
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Hedef oyuncu bulunamadi.");
        return;
    }

    auto* targetCtrl = CBasePlayerController::FromSlot(targets[0]);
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
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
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
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage) return;
    auto* state = m_storage->GetPlayerState(player->GetSteamID());
    if (!state) return;
    state->shuffleEnabled = !state->shuffleEnabled;
    state->dirty = true;
    NotifyToast(player, HudToastStyle::Info, "Shuffle", state->shuffleEnabled ? "Acik" : "Kapali");
}

void UiController::CmdReloadMe(const Source2ModCommandContext& ctx, const Source2ModCommandArgs&)
{
    auto* player = CBasePlayerController::FromSlot(ctx.GetPlayerSlot());
    if (!player || !m_storage) return;
    const uint64_t sid = player->GetSteamID();
    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Panorama;
    m_storage->LoadPlayerAsync(sid, player->GetSlot(), defMode,
        [this](uint64_t loadedSid) {
            if (auto* p = CBasePlayerController::FromSteamId(loadedSid))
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
    const UiMode defMode = m_config ? m_config->Config().studio.defaultUiMode : UiMode::Panorama;
    const std::string arg = args.Arg(1);
    if (arg == "all")
    {
        CGlobalVars* gv = g_pSource2ModAPI ? g_pSource2ModAPI->GetGlobalVars() : nullptr;
        const int maxClients = (gv && gv->maxClients > 0) ? std::min<int>(static_cast<int>(gv->maxClients), 64) : 64;
        for (int i = 0; i < maxClients; ++i)
        {
            if (auto* p = CBasePlayerController::FromSlot(i); p && !p->IsBot() && p->IsConnected())
            {
                m_storage->LoadPlayerAsync(p->GetSteamID(), i, defMode, [this](uint64_t sid) {
                    if (auto* pc = CBasePlayerController::FromSteamId(sid); pc && m_applier)
                    {
                        m_applier->ApplySpawnCosmetics(pc);
                        m_applier->RefreshAllHeldWeapons(pc, true);
                    }
                });
            }
        }
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Tum bagli oyuncular yenileniyor.");
        return;
    }

    const uint64_t targetSid = std::strtoull(arg.c_str(), nullptr, 10);
    if (auto* p = CBasePlayerController::FromSteamId(targetSid))
    {
        m_storage->LoadPlayerAsync(targetSid, p->GetSlot(), defMode, [this](uint64_t sid) {
            if (auto* pc = CBasePlayerController::FromSteamId(sid); pc && m_applier)
            {
                m_applier->ApplySpawnCosmetics(pc);
                m_applier->RefreshAllHeldWeapons(pc, true);
            }
        });
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Oyuncu %llu yenileniyor.", static_cast<unsigned long long>(targetSid));
    }
    else
    {
        REPLY_TO_COMMAND(ctx, "[S2M Skins] Oyuncu %llu su anda bagli degil.", static_cast<unsigned long long>(targetSid));
    }
}

void UiController::CmdCatalogStats(const Source2ModCommandContext& ctx, const Source2ModCommandArgs&)
{
    if (!m_catalog) return;
    REPLY_TO_COMMAND(ctx,
                     "[S2M Skins] Katalog: %zu silah, %zu bicak, %zu eldiven, %zu ajan, %zu skin (%zu uyumluluk baglantisi), %zu sticker, %zu charm, %zu muzik, %zu pin, %zu patch, %zu grafiti, %zu workshop.",
                     m_catalog->Weapons().size(),
                     m_catalog->Knives().size(),
                     m_catalog->Gloves().size(),
                     m_catalog->Agents().size(),
                     m_catalog->PaintKits().size(),
                     m_catalog->CountCompatiblePaintLinks(),
                     m_catalog->Stickers().size(),
                     m_catalog->Charms().size(),
                     m_catalog->MusicKits().size(),
                     m_catalog->Pins().size(),
                     m_catalog->Patches().size(),
                     m_catalog->Graffiti().size(),
                     m_catalog->WorkshopModels().size());
}

} // namespace s2m_weaponskins
