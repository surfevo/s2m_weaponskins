#pragma once

#include "../core/config_manager.h"
#include "../econ_catalog/econ_catalog.h"
#include "../skin_applier/skin_applier.h"
#include "../storage/storage_manager.h"
#include "../studio_3d/studio_3d.h"

#include <customhudmanager/ICustomhudManager.h>
#include <ehandle.h>
#include <playerslot.h>
#include <source2mod/ISource2ModCommands.h>
#include <source2mod/ISource2ModHooks.h>
#include <source2mod/ISource2ModMenus.h>
#include <source2mod/sdk/schema/classes/CCSCustomHudLayout.h>

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class CCSPlayerController;

namespace s2m_weaponskins
{

class UiController
{
public:
    void Initialize(ConfigManager* config,
                    EconCatalog* catalog,
                    StorageManager* storage,
                    SkinApplier* applier,
                    Studio3D* studio);
    void Shutdown();
    void OnAllPluginsLoaded();
    void OnPluginUnload(PluginId id);
    void OnLevelInit();
    void OnLevelShutdown();
    void OnClientDisconnect(CPlayerSlot slot);

    bool OpenStudio(CCSPlayerController* player, SkinCategory cat = SkinCategory::Weapons);
    void CloseStudio(CCSPlayerController* player);
    void OnOrbitModeExited(CCSPlayerController* player);
    void OpenHtmlMenu(CCSPlayerController* player, SkinCategory cat = SkinCategory::Weapons);
    void NotifyToast(CCSPlayerController* player, HudToastStyle style, const char* title, const char* text);

private:
    struct DisplayEntry
    {
        std::string title;
        std::string subtitle;
        std::string rarityClass; // "r-covert", "r-classified", "r-restricted", "r-milspec", "r-gold", "r-common"
        std::string iconClass;   // "econ-..."
        uint16_t defIndex = 0;
        int32_t paintKit = 0;
        std::string modelPath;
        uint32_t extraId = 0;
        std::string customModelId;
        std::string favType;
        std::string favKey;
        bool isDrillPicker = false;
        bool isResetEntry = false;
        bool equipped = false;
        bool favorite = false;
    };

    struct PlayerHudSlot
    {
        CHandle<CCSCustomHudLayout> layout;
        std::array<std::string, 12> lastCardIconClass{};
        std::array<std::string, 12> lastCardRarityClass{};
        std::string lastStickerIconClass;
        std::string lastCharmIconClass;
        std::unordered_map<std::string, bool> classCache;
        std::unordered_map<std::string, std::string> varCache;
    };

    bool IsCatalogWeaponDef(uint16_t defIndex) const;
    CCSCustomHudLayout* EnsurePlayerHud(CCSPlayerController* player);
    void DestroyPlayerHud(int slotIdx);
    void SetHudClass(PlayerHudSlot& hs, CCSCustomHudLayout* lay, const char* panelId, const char* cls, bool hasClass);
    void SetHudVar(PlayerHudSlot& hs, CCSCustomHudLayout* lay, const char* panelId, const char* varName, const char* value);
    void ApplyIconClass(PlayerHudSlot& hs,
                        CCSCustomHudLayout* lay,
                        const char* panelId,
                        std::string& lastCls,
                        const std::string& nextCls);

    void SyncStudioHud(CCSPlayerController* player, PlayerSkinState& state);
    void ReopenAfterPrompt(CCSPlayerController* player, PlayerSkinState& state);
    std::vector<DisplayEntry> BuildCatalogEntries(CCSPlayerController* player, const PlayerSkinState& state) const;
    void ApplyDraftToProfile(CCSPlayerController* player, PlayerSkinState& state);
    void LoadDraftFromProfile(CCSPlayerController* player, PlayerSkinState& state);

    void HandleHudClick(CCSPlayerController* player, const char* panelId);
    HookReturn<void> OnPlayerChat(PlayerChatContext& ctx, bool post);
    void RegisterCommands();

    // Command handlers
    void CmdOpenStudio(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args, SkinCategory cat);
    void CmdSetFloat(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdSetSeed(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdSetNameTag(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdInspectLink(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdCopyPlayer(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdLoadout(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdToggleShuffle(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdAgents(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdReloadMe(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdAdminReload(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdCatalogStats(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);

    ConfigManager* m_config = nullptr;
    EconCatalog* m_catalog = nullptr;
    StorageManager* m_storage = nullptr;
    SkinApplier* m_applier = nullptr;
    Studio3D* m_studio = nullptr;

    ICustomhudManager* m_customHudMgr = nullptr;
    PluginId m_customHudMgrPluginId = 0;
    std::array<PlayerHudSlot, 64> m_playerHuds{};
    Source2ModHookId m_hChatHook = 0;
    std::vector<std::unique_ptr<CenterHtmlMenu>> m_activeHtmlMenus;
};

} // namespace s2m_weaponskins
