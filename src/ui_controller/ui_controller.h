#pragma once

#include "../core/config_manager.h"
#include "../econ_catalog/econ_catalog.h"
#include "../skin_applier/skin_applier.h"
#include "../storage/storage_manager.h"

#include <customhudmanager/ICustomhudManager.h>
#include <ehandle.h>
#include <playerslot.h>
#include <source2mod/ISource2ModCommands.h>
#include <source2mod/ISource2ModHooks.h>
#include <source2mod/ISource2ModMenus.h>
#include <source2mod/ISource2ModSounds.h>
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
                    SkinApplier* applier);
    void Shutdown();
    void OnAllPluginsLoaded();
    void OnPluginUnload(PluginId id);
    void OnLevelInit();
    void OnLevelShutdown();
    void OnClientDisconnect(CPlayerSlot slot);

    bool OpenStudio(CCSPlayerController* player, SkinCategory cat = SkinCategory::Weapons);
    void CloseStudio(CCSPlayerController* player);
    void OpenHtmlMenu(CCSPlayerController* player, SkinCategory cat = SkinCategory::Weapons);
    void NotifyToast(CCSPlayerController* player, HudToastStyle style, const char* title, const char* text);

private:
    struct DisplayEntry
    {
        std::string title;
        std::string subtitle;
        std::string tagText;     // e.g. "Covert", "T", "Master", "Foil"
        std::string rarityClass; // "r-covert", "r-classified", "r-restricted", "r-milspec", "r-gold", "r-common"
        std::string iconClass;   // "econ-..."
        EconRarity rarity = EconRarity::Common;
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
        SoundGuid activeMusicGuid = 0;
        std::array<std::string, 15> lastCardIconClass{};
        std::array<std::string, 15> lastCardRarityClass{};
        std::string lastHeroIconClass;
        std::string lastHeroRarityClass;
        std::string lastDotRarityClass;
        std::string lastPillRarityClass;
        std::array<std::string, 5> lastStickerSlotIcons{};
        std::string lastCharmSlotIcon;
        std::array<std::string, 5> lastPatchSlotIcons{};
        std::string lastStickerIconClass;
        std::string lastCharmIconClass;
        std::unordered_map<std::string, bool> classCache;
        std::unordered_map<std::string, std::string> varCache;
    };

    bool IsCatalogWeaponDef(uint16_t defIndex) const;
    CCSCustomHudLayout* EnsurePlayerHud(CCSPlayerController* player);
    void DestroyPlayerHud(int slotIdx);
    void SetHudClass(PlayerHudSlot& hs, CCSCustomHudLayout* lay, const char* panelId, const char* cls, bool hasClass, CCSPlayerController* player = nullptr);
    void SetHudVar(PlayerHudSlot& hs, CCSCustomHudLayout* lay, const char* panelId, const char* varName, const char* value, CCSPlayerController* player = nullptr);
    void ApplyIconClass(PlayerHudSlot& hs,
                        CCSCustomHudLayout* lay,
                        const char* panelId,
                        std::string& lastCls,
                        const std::string& nextCls,
                        CCSPlayerController* player = nullptr);

    void PlayMusicPreview(CCSPlayerController* player, PlayerSkinState& state, int trackIdx);
    void StopMusicPreview(CCSPlayerController* player);
    void SyncCurrentItemToBothTeams(CCSPlayerController* player, PlayerSkinState& state);
    void ResetCurrentCategoryItem(CCSPlayerController* player, PlayerSkinState& state);
    void ToggleActiveItemFavorite(CCSPlayerController* player, PlayerSkinState& state);

    bool OpenHtmlHub(CCSPlayerController* player);
    bool OpenHtmlCategory(CCSPlayerController* player, SkinCategory cat, bool preserveDrill);
    bool OpenHtmlSettings(CCSPlayerController* player);
    CenterHtmlMenu* StoreHtmlMenu(CCSPlayerController* player, std::unique_ptr<CenterHtmlMenu> menu);
    void FlushRetiredHtmlMenus();
    bool ApplyDisplayEntry(CCSPlayerController* player, PlayerSkinState& state, const DisplayEntry& e);

    void SyncStudioHud(CCSPlayerController* player, PlayerSkinState& state);
    void ReopenAfterPrompt(CCSPlayerController* player, PlayerSkinState& state);
    std::vector<DisplayEntry> BuildCatalogEntries(CCSPlayerController* player, const PlayerSkinState& state) const;
    void ApplyDraftToProfile(CCSPlayerController* player, PlayerSkinState& state);
    void LoadDraftFromProfile(CCSPlayerController* player, PlayerSkinState& state);

    void HandleHudClick(CCSPlayerController* player, const char* panelId);
    HookReturn<void> OnPlayerChat(PlayerChatContext& ctx, bool post);
    HookReturn<std::int64_t> OnTakeDamage(TakeDamageContext& ctx, bool post);
    void PrewarmPlayerHuds();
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
    void CmdReloadMe(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdAdminReload(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);
    void CmdCatalogStats(const Source2ModCommandContext& ctx, const Source2ModCommandArgs& args);

    ConfigManager* m_config = nullptr;
    EconCatalog* m_catalog = nullptr;
    StorageManager* m_storage = nullptr;
    SkinApplier* m_applier = nullptr;

    ICustomhudManager* m_customHudMgr = nullptr;
    PluginId m_customHudMgrPluginId = 0;
    std::array<PlayerHudSlot, 64> m_playerHuds{};
    Source2ModHookId m_hChatHook = 0;
    Source2ModHookId m_hTakeDamageHook = 0;
    Source2ModHookId m_hGameFrameHook = 0;
    int m_prewarmFrame = 0;
    int m_mapReadyFrames = 0;
    bool m_loggedMissingTransmit = false;
    bool m_loggedMissingCustomHud = false;
    std::array<bool, 64> m_sentPanoramaHint{};
    std::array<std::unique_ptr<CenterHtmlMenu>, 64> m_playerHtmlMenus{};
    std::vector<std::unique_ptr<CenterHtmlMenu>> m_retiredHtmlMenus;
};

} // namespace s2m_weaponskins
