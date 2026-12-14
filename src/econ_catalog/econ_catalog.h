#pragma once

#include "../core/types.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace s2m_weaponskins
{

enum class EconRarity : uint8_t
{
    Common = 0,
    Uncommon,
    Rare,      // Mil-Spec (#4B69FF)
    Mythical,  // Restricted (#8847FF)
    Legendary, // Classified (#D32CE6)
    Ancient,   // Covert (#EB4B4B)
    Immortal   // Gold/Knife (#E4AE39)
};

struct CatalogWeaponDef
{
    uint16_t defIndex = 0;
    std::string designerName;
    std::string displayName;
    bool isKnife = false;
    bool isGlove = false;
    bool isAgent = false;
    bool isPin = false;
    std::string modelPath;
    std::string imageKey;    // panorama/images/econ-relative key (without _png.vtex)
    std::string weaponGroup; // "pistols", "smgs", "rifles", "snipers", "heavy"
    EconRarity rarity = EconRarity::Common;
    int teamMask = 0;        // bit 1 = T, bit 2 = CT, 0 = both
};

struct CatalogPaintKit
{
    int32_t id = 0;
    std::string internalName;
    std::string displayName;
    EconRarity rarity = EconRarity::Rare;
    float wearMin = 0.0f;
    float wearMax = 1.0f;
    bool useLegacyModel = false;
    std::vector<uint16_t> compatibleWeapons;
    std::unordered_map<uint16_t, std::string> iconKeyByWeapon; // defIndex -> "default_generated/..._light"
};

struct CatalogSticker
{
    uint32_t id = 0;
    std::string internalName;
    std::string displayName;
    EconRarity rarity = EconRarity::Rare;
    std::string imageKey; // "stickers/..."
};

struct CatalogCharm
{
    uint32_t id = 0;
    std::string internalName;
    std::string displayName;
    EconRarity rarity = EconRarity::Mythical;
    std::string imageKey; // "keychains/..."
};

struct CatalogPatch
{
    uint32_t id = 0;
    std::string internalName;
    std::string displayName;
    EconRarity rarity = EconRarity::Rare;
    std::string imageKey; // "patches/..."
};

struct CatalogMusicKit
{
    uint16_t id = 0;
    std::string internalName;
    std::string displayName;
    std::string imageKey; // "music_kits/..."
};

struct CatalogGraffiti
{
    uint32_t id = 0;
    std::string internalName;
    std::string displayName;
    EconRarity rarity = EconRarity::Rare;
    std::string imageKey; // "stickers/..."
};

class EconCatalog
{
public:
    using FileReaderFn = std::function<bool(std::string_view relPath, std::string& outBytes)>;

    void LoadBuiltinDefaults();

    bool LoadWithReader(const FileReaderFn& reader,
                        std::string_view itemsGameRelPath,
                        std::string_view localizeDirRelPath,
                        const std::vector<std::string>& languages,
                        const std::vector<CustomWorkshopModel>& workshopModels);

    bool LoadFromDisk(std::string_view gameDir,
                      std::string_view itemsGameRelPath,
                      std::string_view localizeDirRelPath,
                      const std::vector<std::string>& languages,
                      const std::vector<CustomWorkshopModel>& workshopModels);

    bool ParseLocalizationText(std::string_view text, std::string_view langKey);
    bool ParseItemsGameText(std::string_view text);
    void SetWorkshopModels(std::vector<CustomWorkshopModel> models);

    const std::vector<CatalogWeaponDef>& Weapons() const { return m_weapons; }
    const std::vector<CatalogWeaponDef>& Knives() const { return m_knives; }
    const std::vector<CatalogWeaponDef>& Gloves() const { return m_gloves; }
    const std::vector<CatalogWeaponDef>& Agents() const { return m_agents; }
    const std::vector<CatalogWeaponDef>& Pins() const { return m_pins; }
    const std::vector<CatalogPaintKit>& PaintKits() const { return m_paintKits; }
    const std::vector<CatalogSticker>& Stickers() const { return m_stickers; }
    const std::vector<CatalogCharm>& Charms() const { return m_charms; }
    const std::vector<CatalogPatch>& Patches() const { return m_patches; }
    const std::vector<CatalogMusicKit>& MusicKits() const { return m_musicKits; }
    const std::vector<CatalogGraffiti>& Graffiti() const { return m_graffiti; }
    const std::vector<CustomWorkshopModel>& WorkshopModels() const { return m_workshopModels; }

    const CatalogWeaponDef* FindWeaponByDefIndex(uint16_t defIndex) const;
    const CatalogWeaponDef* FindWeaponByDesignerName(std::string_view name) const;
    const CatalogWeaponDef* FindAgentByModel(std::string_view modelPath) const;
    const CatalogWeaponDef* FindAgentByDefIndex(uint16_t defIndex) const;
    const CatalogWeaponDef* FindPinByDefIndex(uint16_t defIndex) const;
    const CatalogPaintKit* FindPaintKit(int32_t id) const;
    const CatalogSticker* FindSticker(uint32_t id) const;
    const CatalogCharm* FindCharm(uint32_t id) const;
    const CatalogPatch* FindPatch(uint32_t id) const;
    const CatalogMusicKit* FindMusicKit(uint16_t id) const;
    const CustomWorkshopModel* FindWorkshopModel(std::string_view id) const;

    std::vector<const CatalogPaintKit*> GetPaintsForWeapon(uint16_t defIndex, bool includeAllFallback = false) const;
    std::vector<const CatalogPaintKit*> GetAllPaintsForWeapon(uint16_t defIndex) const;
    bool IsPaintCompatibleWithWeapon(uint16_t defIndex, int32_t paintKit) const;
    bool HasAnyPaintCompatibility() const;
    size_t CountCompatiblePaintLinks() const;
    void IndexDefaultGeneratedIcons(const std::vector<std::string>& relPaths);
    std::vector<std::string> GetAllWorkshopModelPaths() const;
    std::vector<std::string> GetAllPrecacheModelPaths() const;

    std::string GetBaseWeaponIconClass(uint16_t defIndex) const;
    std::string GetWeaponSkinIconClass(uint16_t defIndex, int32_t paintKit, bool allowSyntheticFallback = false) const;
    std::string ResolveToken(std::string_view token, std::string_view preferredLang = "turkish") const;

    static std::string DecodeFileBytesToUtf8(const std::string& rawBytes);
    static std::string ComputeEconCssClass(std::string_view econKey);
    static std::string NormalizeEconImageKey(std::string_view rawKey);
    static std::string NormalizeAgentModelPath(std::string_view raw);

    void ResolveModelPathsWithFs(const std::function<bool(std::string_view)>& fileExists);

private:
    void RebuildLookups();
    static EconRarity ParseRarity(std::string_view str);
    static std::string ClassifyWeaponGroup(std::string_view designerName);

    std::vector<CatalogWeaponDef> m_weapons;
    std::vector<CatalogWeaponDef> m_knives;
    std::vector<CatalogWeaponDef> m_gloves;
    std::vector<CatalogWeaponDef> m_agents;
    std::vector<CatalogWeaponDef> m_pins;
    std::vector<CatalogPaintKit> m_paintKits;
    std::vector<CatalogSticker> m_stickers;
    std::vector<CatalogCharm> m_charms;
    std::vector<CatalogPatch> m_patches;
    std::vector<CatalogMusicKit> m_musicKits;
    std::vector<CatalogGraffiti> m_graffiti;
    std::vector<CustomWorkshopModel> m_workshopModels;

    std::unordered_map<std::string, std::unordered_map<std::string, std::string>> m_locByLang;
    std::unordered_map<uint16_t, size_t> m_weaponByDef;
    std::unordered_map<uint16_t, size_t> m_agentByDef;
    std::unordered_map<std::string, size_t> m_agentByModel;
    std::unordered_map<std::string, uint16_t> m_defByDesignerName;
    std::unordered_map<int32_t, size_t> m_paintById;
    std::unordered_map<uint32_t, size_t> m_stickerById;
    std::unordered_map<uint32_t, size_t> m_charmById;
    std::unordered_map<uint32_t, size_t> m_patchById;
    std::unordered_map<uint16_t, size_t> m_musicById;
    std::unordered_map<std::string, size_t> m_workshopById;
};

} // namespace s2m_weaponskins
