#pragma once

#include "types.h"

#include <string>
#include <string_view>
#include <vector>

class CCSPlayerController;

namespace s2m_weaponskins
{

class ConfigManager
{
public:
    bool LoadAll();

    const PluginConfig& Config() const { return m_config; }
    const std::vector<MapRule>& Rules() const { return m_rules; }
    const std::vector<CustomWorkshopModel>& CustomModels() const { return m_customModels; }

    bool IsCategoryAllowedOnMap(std::string_view mapName, SkinCategory category) const;
    bool HasCategoryPermission(CCSPlayerController* player, SkinCategory category) const;
    bool HasCustomModelPermission(CCSPlayerController* player, const CustomWorkshopModel& model) const;

    static SkinCategory ParseCategoryName(std::string_view name);
    static const char* CategoryToString(SkinCategory category);
    static bool MatchesWildcard(std::string_view pattern, std::string_view value);

    void SetRulesForTest(std::vector<MapRule> rules) { m_rules = std::move(rules); }

private:
    bool EnsureConfigDir(std::string& outDir) const;
    void LoadMainConfig(const std::string& dir);
    void LoadRules(const std::string& dir);
    void LoadCustomModels(const std::string& dir);

    PluginConfig m_config;
    std::vector<MapRule> m_rules;
    std::vector<CustomWorkshopModel> m_customModels;
};

} // namespace s2m_weaponskins
