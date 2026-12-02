#include "config_manager.h"

#include <algorithm>
#include <cctype>

namespace s2m_weaponskins
{

namespace
{

std::string ToLowerAsciiRule(std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

} // namespace

bool ConfigManager::MatchesWildcard(std::string_view pattern, std::string_view value)
{
    if (pattern.empty())
        return false;

    const std::string pat = ToLowerAsciiRule(pattern);
    const std::string val = ToLowerAsciiRule(value);

    if (pat == "*")
        return true;

    if (pat.back() == '*')
    {
        const std::string_view prefix(pat.data(), pat.size() - 1);
        return val.size() >= prefix.size() && val.compare(0, prefix.size(), prefix) == 0;
    }

    return pat == val;
}

SkinCategory ConfigManager::ParseCategoryName(std::string_view name)
{
    const std::string lower = ToLowerAsciiRule(name);
    if (lower == "weapons" || lower == "weapon_skins") return SkinCategory::Weapons;
    if (lower == "knives" || lower == "knife_skins") return SkinCategory::Knives;
    if (lower == "gloves" || lower == "glove_skins") return SkinCategory::Gloves;
    if (lower == "agents") return SkinCategory::Agents;
    if (lower == "patches") return SkinCategory::Patches;
    if (lower == "musickits" || lower == "music_kits") return SkinCategory::MusicKits;
    if (lower == "pins") return SkinCategory::Pins;
    if (lower == "graffiti") return SkinCategory::Graffiti;
    if (lower == "stickers") return SkinCategory::Stickers;
    if (lower == "charms" || lower == "keychains") return SkinCategory::Charms;
    if (lower == "workshop" || lower == "workshop_models") return SkinCategory::WorkshopModels;
    if (lower == "stattrak") return SkinCategory::StatTrak;
    return SkinCategory::Count;
}

const char* ConfigManager::CategoryToString(SkinCategory category)
{
    switch (category)
    {
        case SkinCategory::Weapons: return "weapons";
        case SkinCategory::Knives: return "knives";
        case SkinCategory::Gloves: return "gloves";
        case SkinCategory::Agents: return "agents";
        case SkinCategory::Patches: return "patches";
        case SkinCategory::MusicKits: return "music_kits";
        case SkinCategory::Pins: return "pins";
        case SkinCategory::Graffiti: return "graffiti";
        case SkinCategory::Stickers: return "stickers";
        case SkinCategory::Charms: return "charms";
        case SkinCategory::WorkshopModels: return "workshop_models";
        case SkinCategory::StatTrak: return "stattrak";
        default: return "unknown";
    }
}

bool ConfigManager::IsCategoryAllowedOnMap(std::string_view mapName, SkinCategory category) const
{
    if (mapName.empty())
        return true;

    for (const auto& rule : m_rules)
    {
        if (!MatchesWildcard(rule.pattern, mapName))
            continue;
        if (category == SkinCategory::WorkshopModels && !rule.allowCustomModels)
            return false;
        for (SkinCategory dis : rule.disabledCategories)
        {
            if (dis == category)
                return false;
        }
    }
    return true;
}

} // namespace s2m_weaponskins
