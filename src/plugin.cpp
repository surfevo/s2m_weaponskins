#include "core/config_manager.h"
#include "econ_catalog/econ_catalog.h"
#include "public_api/public_api.h"
#include "skin_applier/skin_applier.h"
#include "storage/storage_manager.h"
#include "studio_3d/studio_3d.h"
#include "ui_controller/ui_controller.h"

#include <filesystem/ifilesystem.h>
#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModGameSystems.h>
#include <source2mod/ISource2ModHooks.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModScheduler.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>
#include <tier0/utlbuffer.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

using namespace s2m_weaponskins;

class S2MWeaponSkinsPlugin final : public ISource2ModPlugin, public ISource2ModListener
{
public:
    bool Load(ISource2ModAPI* api, char* error, size_t maxlen, bool late) override;
    bool Unload(char* error, size_t maxlen) override;

    const char* GetAuthor() override { return "Devrim"; }
    const char* GetName() override { return "S2M WeaponSkins"; }
    const char* GetDescription() override { return "Native C++20 CS2 Weapon Skins, Real 3D Showcase Studio & Cosmetics"; }
    const char* GetVersion() override { return "2.0.0"; }

    void OnAllSource2ModPluginsLoaded() override;
    void OnPluginUnload(PluginId id, const char* pszName) override;
    void OnLevelInit(const char* pszMapName, const char* pszMapEntities, const char* pszOldLevel,
                     const char* pszLandmarkName, bool bLoadGame, bool bBackground) override;
    void OnLevelShutdown() override;
    void OnClientAuthorized(CPlayerSlot slot, uint64 uSteamId) override;
    void* OnSource2ModQuery(const char* pszIface, int* pRet) override;

private:
    HookReturn<void> OnClientDisconnect(ClientDisconnectContext& ctx, bool post);
    void RegisterPrecacheSystem();

    ConfigManager m_config;
    EconCatalog m_catalog;
    StorageManager m_storage;
    SkinApplier m_applier;
    Studio3D m_studio;
    UiController m_ui;
    PublicApiImpl m_publicApi;

    Source2ModGameSystemId m_gameSystemId = 0;
    Source2ModHookId m_hDisconnect = 0;
    Timer* m_autoSaveTimer = nullptr;
};

S2MWeaponSkinsPlugin g_Plugin;
SOURCE2MOD_EXPOSE(g_Plugin);

bool S2MWeaponSkinsPlugin::Load(ISource2ModAPI* api, char* error, size_t maxlen, bool late)
{
    SOURCE2MOD_SAVEVARS();
    api->AddListener(this);

    if (api->FollowsServerGuidelines())
    {
        SOURCE2MOD_LOG("UYARI: core.json icinde FollowCS2ServerGuidelines acik! Silah/bicak skinleri icin kapatilmalidir.\n");
    }

    m_config.LoadAll();
    const char* gameDir = (g_pSource2ModPaths && g_pSource2ModPaths->GameDirectory())
                              ? g_pSource2ModPaths->GameDirectory()
                              : "";

    IFileSystem* vpkFs = api->GetFileSystem();
    const fs::path baseDir = gameDir ? fs::path(gameDir) : fs::path();
    auto vpkAndDiskReader = [vpkFs, baseDir](std::string_view relPath, std::string& outBytes) -> bool {
        std::string rel(relPath);
        if (vpkFs)
        {
            CUtlBuffer buf(0, 0, CUtlBuffer::TEXT_BUFFER);
            if (vpkFs->ReadFile(rel.c_str(), "GAME", buf) && buf.TellPut() > 0)
            {
                const int size = buf.TellPut();
                outBytes.assign(static_cast<const char*>(buf.Base()), static_cast<size_t>(size));
                return true;
            }
        }
        if (!baseDir.empty())
        {
            const fs::path full = baseDir / rel;
            if (fs::exists(full))
            {
                std::ifstream ifs(full, std::ios::binary);
                if (ifs.is_open())
                {
                    std::ostringstream ss;
                    ss << ifs.rdbuf();
                    outBytes = ss.str();
                    return !outBytes.empty();
                }
            }
        }
        return false;
    };

    const bool econLoaded = m_catalog.LoadWithReader(
        vpkAndDiskReader,
        m_config.Config().itemsGamePath,
        m_config.Config().itemsLocalizeDir,
        m_config.Config().econLanguages,
        m_config.CustomModels());

    if (!econLoaded)
    {
        SOURCE2MOD_LOG("UYARI: VPK/diskten items_game.txt okunamadi, dahili varsayilan katalog kullaniliyor.\n");
    }

    m_storage.Initialize(m_config.Config().storage);
    m_applier.Initialize(&m_config, &m_catalog, &m_storage, [this](const CEntityInstance* ent) {
        return m_studio.IsPreviewEntity(ent);
    });
    m_studio.Initialize(
        &m_config,
        &m_catalog,
        &m_applier,
        &m_storage,
        [this](CCSPlayerController* p) { m_ui.CloseStudio(p); },
        [this](CCSPlayerController* p) { m_ui.OnOrbitModeExited(p); });
    m_ui.Initialize(&m_config, &m_catalog, &m_storage, &m_applier, &m_studio);
    m_publicApi.Initialize(&m_storage, &m_applier, &m_ui);

    RegisterPrecacheSystem();

    if (g_pSource2ModHooks)
    {
        m_hDisconnect = g_pSource2ModHooks->Hook(
            HookPoint::ClientDisconnect, HookTarget::All(),
            [this](ClientDisconnectContext& ctx, bool post) { return OnClientDisconnect(ctx, post); },
            false);
    }

    if (g_pSource2ModScheduler && m_config.Config().autoSaveIntervalSec > 1.0f)
    {
        m_autoSaveTimer = g_pSource2ModScheduler->AddTimer(
            m_config.Config().autoSaveIntervalSec,
            [this]() { m_storage.SaveAllDirty(); },
            TIMER_FLAG_REPEAT);
    }

    if (late && GetGlobalVars())
    {
        for (int i = 0; i < GetGlobalVars()->maxClients; ++i)
        {
            if (auto* p = CCSPlayerController::FromSlot(i); p && !p->IsBot() && p->IsConnected())
            {
                const uint64_t sid = p->GetSteamID();
                if (sid > 0)
                {
                    m_storage.LoadPlayerAsync(sid, i, m_config.Config().studio.defaultUiMode, [this](uint64_t loadedSid) {
                        if (auto* pc = CCSPlayerController::FromSteamId(loadedSid))
                            m_applier.ApplySpawnCosmetics(pc);
                    });
                }
            }
        }
    }

    (void)error;
    (void)maxlen;
    SOURCE2MOD_LOG(
        "S2M WeaponSkins v2 yuklendi (%zu silah, %zu bicak, %zu eldiven, %zu ajan, %zu skin, %zu sticker, %zu charm, %zu patch, %zu workshop).\n",
        m_catalog.Weapons().size(),
        m_catalog.Knives().size(),
        m_catalog.Gloves().size(),
        m_catalog.Agents().size(),
        m_catalog.PaintKits().size(),
        m_catalog.Stickers().size(),
        m_catalog.Charms().size(),
        m_catalog.Patches().size(),
        m_catalog.WorkshopModels().size());
    return true;
}

bool S2MWeaponSkinsPlugin::Unload(char* error, size_t maxlen)
{
    (void)error;
    (void)maxlen;
    if (g_pSource2ModScheduler && m_autoSaveTimer)
    {
        g_pSource2ModScheduler->KillTimer(m_autoSaveTimer);
        m_autoSaveTimer = nullptr;
    }
    if (g_pSource2ModHooks && m_hDisconnect)
    {
        g_pSource2ModHooks->Unhook(m_hDisconnect);
        m_hDisconnect = 0;
    }
    if (g_pSource2ModGameSystems && m_gameSystemId != 0)
    {
        g_pSource2ModGameSystems->Destroy(m_gameSystemId);
        m_gameSystemId = 0;
    }
    m_ui.Shutdown();
    m_studio.Shutdown();
    m_applier.Shutdown();
    m_storage.Shutdown();
    return true;
}

void S2MWeaponSkinsPlugin::RegisterPrecacheSystem()
{
    if (!g_pSource2ModGameSystems || !g_pSource2ModGameSystems->IsAvailable())
        return;

    m_gameSystemId = g_pSource2ModGameSystems->Create("s2m_weaponskins");
    if (m_gameSystemId == 0)
        return;

    g_pSource2ModGameSystems->Hook<EventBuildGameSessionManifest_t>(
        m_gameSystemId,
        [this](const EventBuildGameSessionManifest_t* msg) {
            if (!msg || !msg->m_pResourceManifest) return;
            for (const auto& path : m_catalog.GetAllPrecacheModelPaths())
                msg->m_pResourceManifest->AddResource(path.c_str());
        });
    g_pSource2ModGameSystems->Register(m_gameSystemId);
}

void S2MWeaponSkinsPlugin::OnAllSource2ModPluginsLoaded()
{
    m_ui.OnAllPluginsLoaded();
}

void S2MWeaponSkinsPlugin::OnPluginUnload(PluginId id, const char*)
{
    m_ui.OnPluginUnload(id);
}

void S2MWeaponSkinsPlugin::OnLevelInit(const char*, const char*, const char*, const char*, bool, bool)
{
    m_ui.OnLevelInit();
}

void S2MWeaponSkinsPlugin::OnLevelShutdown()
{
    m_storage.SaveAllDirty();
    m_studio.OnLevelShutdown();
    m_ui.OnLevelShutdown();
}

void S2MWeaponSkinsPlugin::OnClientAuthorized(CPlayerSlot slot, uint64 uSteamId)
{
    if (uSteamId == 0) return;
    m_storage.LoadPlayerAsync(uSteamId, slot.Get(), m_config.Config().studio.defaultUiMode, [this](uint64_t loadedSid) {
        if (auto* p = CCSPlayerController::FromSteamId(loadedSid))
            m_applier.ApplySpawnCosmetics(p);
    });
}

HookReturn<void> S2MWeaponSkinsPlugin::OnClientDisconnect(ClientDisconnectContext& ctx, bool)
{
    m_ui.OnClientDisconnect(ctx.slot);
    m_studio.OnClientDisconnect(ctx.slot);
    if (ctx.xuid > 0)
    {
        if (auto* st = m_storage.GetPlayerState(ctx.xuid))
        {
            if (st->dirty)
                m_storage.SavePlayerAsync(ctx.xuid);
        }
        m_storage.RemovePlayerState(ctx.xuid);
    }
    return Action::Ignore;
}

void* S2MWeaponSkinsPlugin::OnSource2ModQuery(const char* pszIface, int* pRet)
{
    if (pszIface && std::strcmp(pszIface, S2M_WEAPONSKINS_INTERFACE_VERSION) == 0)
    {
        if (pRet) *pRet = SOURCE2MOD_IFACE_OK;
        return static_cast<IWeaponSkinsAPI*>(&m_publicApi);
    }
    if (pRet) *pRet = SOURCE2MOD_IFACE_FAILED;
    return nullptr;
}
