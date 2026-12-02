#include "econ_catalog.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace s2m_weaponskins
{

namespace
{

std::string ToLower(std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

bool TryParseInt(std::string_view s, int64_t& out)
{
    if (s.empty()) return false;
    auto res = std::from_chars(s.data(), s.data() + s.size(), out);
    return res.ec == std::errc{} && res.ptr == s.data() + s.size();
}

bool TryParseFloat(std::string_view s, float& out)
{
    if (s.empty()) return false;
    std::string tmp(s);
    char* end = nullptr;
    out = std::strtof(tmp.c_str(), &end);
    return end != tmp.c_str();
}

std::string ReadDiskFile(const fs::path& path)
{
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs.is_open())
        return {};
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return ss.str();
}

// Minimal streaming VDF tokenizer supporting quotes, comments, and braces.
class VdfScanner
{
public:
    explicit VdfScanner(std::string_view text) : m_text(text) {}

    bool NextToken(std::string& out, bool& wasQuoted)
    {
        SkipWhitespaceAndComments();
        if (m_pos >= m_text.size())
            return false;

        const char c = m_text[m_pos];
        if (c == '{' || c == '}')
        {
            out.assign(1, c);
            wasQuoted = false;
            ++m_pos;
            return true;
        }

        if (c == '"')
        {
            wasQuoted = true;
            ++m_pos;
            out.clear();
            while (m_pos < m_text.size())
            {
                const char ch = m_text[m_pos++];
                if (ch == '\\' && m_pos < m_text.size())
                {
                    const char esc = m_text[m_pos++];
                    if (esc == 'n') out.push_back('\n');
                    else if (esc == 't') out.push_back('\t');
                    else out.push_back(esc);
                }
                else if (ch == '"')
                {
                    return true;
                }
                else
                {
                    out.push_back(ch);
                }
            }
            return true;
        }

        wasQuoted = false;
        out.clear();
        while (m_pos < m_text.size())
        {
            const char ch = m_text[m_pos];
            if (std::isspace(static_cast<unsigned char>(ch)) || ch == '{' || ch == '}' || ch == '"')
                break;
            if (ch == '/' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '/')
                break;
            out.push_back(ch);
            ++m_pos;
        }
        return !out.empty();
    }

private:
    void SkipWhitespaceAndComments()
    {
        while (m_pos < m_text.size())
        {
            const char c = m_text[m_pos];
            if (std::isspace(static_cast<unsigned char>(c)))
            {
                ++m_pos;
                continue;
            }
            if (c == '/' && m_pos + 1 < m_text.size() && m_text[m_pos + 1] == '/')
            {
                m_pos += 2;
                while (m_pos < m_text.size() && m_text[m_pos] != '\n')
                    ++m_pos;
                continue;
            }
            break;
        }
    }

    std::string_view m_text;
    size_t m_pos = 0;
};

} // namespace

std::string EconCatalog::DecodeFileBytesToUtf8(const std::string& rawBytes)
{
    if (rawBytes.size() >= 3 &&
        static_cast<unsigned char>(rawBytes[0]) == 0xEF &&
        static_cast<unsigned char>(rawBytes[1]) == 0xBB &&
        static_cast<unsigned char>(rawBytes[2]) == 0xBF)
    {
        return rawBytes.substr(3);
    }

    // UTF-16LE BOM -> UTF-8
    if (rawBytes.size() >= 2 &&
        static_cast<unsigned char>(rawBytes[0]) == 0xFF &&
        static_cast<unsigned char>(rawBytes[1]) == 0xFE)
    {
        std::string utf8;
        utf8.reserve(rawBytes.size());
        for (size_t i = 2; i + 1 < rawBytes.size(); i += 2)
        {
            uint32_t cp = static_cast<unsigned char>(rawBytes[i]) |
                          (static_cast<unsigned char>(rawBytes[i + 1]) << 8);
            if (cp >= 0xD800 && cp <= 0xDBFF && i + 3 < rawBytes.size())
            {
                uint32_t low = static_cast<unsigned char>(rawBytes[i + 2]) |
                               (static_cast<unsigned char>(rawBytes[i + 3]) << 8);
                if (low >= 0xDC00 && low <= 0xDFFF)
                {
                    cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                    i += 2;
                }
            }

            if (cp <= 0x7F)
            {
                utf8.push_back(static_cast<char>(cp));
            }
            else if (cp <= 0x7FF)
            {
                utf8.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
                utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else if (cp <= 0xFFFF)
            {
                utf8.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
                utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            else
            {
                utf8.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
                utf8.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                utf8.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }
        return utf8;
    }

    return rawBytes;
}

EconRarity EconCatalog::ParseRarity(std::string_view str)
{
    const std::string l = ToLower(str);
    if (l == "common" || l == "default") return EconRarity::Common;
    if (l == "uncommon") return EconRarity::Uncommon;
    if (l == "rare") return EconRarity::Rare;
    if (l == "mythical") return EconRarity::Mythical;
    if (l == "legendary") return EconRarity::Legendary;
    if (l == "ancient") return EconRarity::Ancient;
    if (l == "immortal" || l == "unusual") return EconRarity::Immortal;
    return EconRarity::Rare;
}

void EconCatalog::LoadBuiltinDefaults()
{
    m_weapons = {
        { 7,  "weapon_ak47",          "AK-47",          false, false, false, false, "", 0 },
        { 16, "weapon_m4a1",          "M4A4",           false, false, false, false, "", 0 },
        { 60, "weapon_m4a1_silencer", "M4A1-S",         false, false, false, false, "", 0 },
        { 9,  "weapon_awp",           "AWP",            false, false, false, false, "", 0 },
        { 1,  "weapon_deagle",        "Desert Eagle",   false, false, false, false, "", 0 },
        { 4,  "weapon_glock",         "Glock-18",       false, false, false, false, "", 0 },
        { 61, "weapon_usp_silencer",  "USP-S",          false, false, false, false, "", 0 },
        { 40, "weapon_ssg08",         "SSG 08",         false, false, false, false, "", 0 },
        { 10, "weapon_famas",         "FAMAS",          false, false, false, false, "", 0 },
        { 13, "weapon_galilar",       "Galil AR",       false, false, false, false, "", 0 },
        { 34, "weapon_mp9",           "MP9",            false, false, false, false, "", 0 },
        { 17, "weapon_mac10",         "MAC-10",         false, false, false, false, "", 0 },
    };

    m_knives = {
        { 507, "weapon_knife_karambit",         "Karambit",         true, false, false, false, "", 0 },
        { 515, "weapon_knife_butterfly",        "Butterfly Knife",  true, false, false, false, "", 0 },
        { 508, "weapon_knife_m9_bayonet",       "M9 Bayonet",       true, false, false, false, "", 0 },
        { 500, "weapon_bayonet",                "Bayonet",          true, false, false, false, "", 0 },
        { 525, "weapon_knife_skeleton",         "Skeleton Knife",   true, false, false, false, "", 0 },
        { 522, "weapon_knife_stiletto",         "Stiletto Knife",   true, false, false, false, "", 0 },
        { 514, "weapon_knife_survival_bowie",   "Bowie Knife",      true, false, false, false, "", 0 },
        { 512, "weapon_knife_falchion",         "Falchion Knife",   true, false, false, false, "", 0 },
        { 505, "weapon_knife_flip",             "Flip Knife",       true, false, false, false, "", 0 },
        { 506, "weapon_knife_gut",              "Gut Knife",        true, false, false, false, "", 0 },
    };

    m_gloves = {
        { 5030, "studded_sport_gloves",         "Sport Gloves",       false, true, false, false, "", 0 },
        { 5033, "studded_specialist_gloves",    "Specialist Gloves",  false, true, false, false, "", 0 },
        { 5031, "slick_gloves",                 "Driver Gloves",      false, true, false, false, "", 0 },
        { 5032, "leather_handwraps",            "Hand Wraps",         false, true, false, false, "", 0 },
        { 5034, "studded_motor_gloves",         "Moto Gloves",        false, true, false, false, "", 0 },
    };

    m_agents = {
        { 4726, "customplayer_tm_professional_varf", "Sir Bloody Miami Darryl", false, false, true, false, "characters/models/tm_professional/tm_professional_varf.vmdl", 1 },
        { 4619, "customplayer_ctm_st6_variantj",     "Cmdr. Mae 'Dead Cold' Jamison", false, false, true, false, "characters/models/ctm_st6/ctm_st6_variantj.vmdl", 2 },
    };

    m_pins = {
        { 896, "collectible_pin_inferno2", "Genuine Inferno 2 Pin", false, false, false, true, "", 0 },
        { 902, "collectible_pin_dust2",    "Dust II Pin",           false, false, false, true, "", 0 },
    };

    m_paintKits = {
        { 44,   "aq_oiled",             "Case Hardened",    EconRarity::Legendary, 0.0f, 1.0f, { 7, 507, 515, 508 } },
        { 279,  "cu_awp_asimov",        "Asiimov",          EconRarity::Ancient,   0.18f, 1.0f, { 9, 7, 16 } },
        { 282,  "cu_ak47_cobra",        "Redline",          EconRarity::Legendary, 0.10f, 0.70f, { 7, 9 } },
        { 344,  "cu_awp_dragon_lore",   "Dragon Lore",      EconRarity::Ancient,   0.0f, 0.70f, { 9 } },
        { 984,  "cu_m4a1s_printstream", "Printstream",      EconRarity::Ancient,   0.0f, 0.80f, { 60, 1, 61 } },
        { 37,   "so_blaze",             "Blaze",            EconRarity::Mythical,  0.0f, 0.08f, { 1 } },
        { 415,  "am_ruby_marbleized",   "Doppler Ruby",     EconRarity::Immortal,  0.0f, 0.08f, { 507, 515, 508, 500 } },
        { 38,   "aa_fade",              "Fade",             EconRarity::Immortal,  0.0f, 0.08f, { 507, 515, 508, 4 } },
        { 12,   "hy_webs",              "Crimson Web",      EconRarity::Immortal,  0.06f, 0.80f, { 507, 515, 508, 5033 } },
        { 10037,"glove_pandora",        "Pandora's Box",    EconRarity::Immortal,  0.06f, 0.80f, { 5030 } },
        { 10033,"glove_crimson_kimono", "Crimson Kimono",   EconRarity::Immortal,  0.06f, 0.80f, { 5033 } },
        { 10038,"glove_hedge_maze",     "Hedge Maze",       EconRarity::Immortal,  0.06f, 0.80f, { 5030 } },
    };

    m_stickers = {
        { 76,   "titan_holo_katowice2014", "Titan (Holo) | Katowice 2014",     EconRarity::Immortal },
        { 60,   "ibuypower_holo_katowice2014", "iBUYPOWER (Holo) | Katowice 2014", EconRarity::Immortal },
        { 144,  "crown_foil",              "Crown (Foil)",                     EconRarity::Legendary },
        { 5012, "navi_gold_stockholm2021", "Natus Vincere (Gold)",             EconRarity::Ancient },
    };

    m_charms = {
        { 1, "kc_lil_sas",      "Lil' SAS",     EconRarity::Mythical },
        { 2, "kc_hot_howl",     "Hot Howl",     EconRarity::Ancient },
        { 3, "kc_die_cast_ak",  "Die-Cast AK",  EconRarity::Legendary },
        { 4, "kc_baby_karat_t", "Baby Karat T", EconRarity::Immortal },
    };

    m_patches = {
        { 4601, "patch_veteran_5yr", "5-Year Veteran Patch" },
        { 4602, "patch_howl",        "Howl Patch" },
    };

    m_musicKits = {
        { 42, "theverkkars_01", "The Verkkars - EZ4ENCE" },
        { 3,  "feedme_01",      "Feed Me - High Noon" },
        { 10, "hotlinemiami_01","Various Artists - Hotline Miami" },
    };

    m_graffiti = {
        { 1654, "spray_crown", "Crown" },
        { 1656, "spray_ggwp",  "GGWP" },
    };

    RebuildLookups();
}

bool EconCatalog::ParseLocalizationText(std::string_view text, std::string_view langKey)
{
    const std::string lang = ToLower(langKey);
    auto& dict = m_locByLang[lang];

    VdfScanner scanner(text);
    std::string tok;
    bool quoted = false;
    std::vector<std::string> stack;
    std::string pendingKey;
    bool hasPendingKey = false;
    bool inTokens = false;

    while (scanner.NextToken(tok, quoted))
    {
        if (!quoted && tok == "{")
        {
            if (hasPendingKey)
            {
                stack.push_back(ToLower(pendingKey));
                hasPendingKey = false;
            }
            else
            {
                stack.emplace_back();
            }
            inTokens = (!stack.empty() && stack.back() == "tokens");
            continue;
        }
        if (!quoted && tok == "}")
        {
            if (!stack.empty())
                stack.pop_back();
            hasPendingKey = false;
            inTokens = (!stack.empty() && stack.back() == "tokens");
            continue;
        }

        if (!hasPendingKey)
        {
            pendingKey = std::move(tok);
            hasPendingKey = true;
        }
        else
        {
            if (inTokens)
                dict[ToLower(pendingKey)] = std::move(tok);
            hasPendingKey = false;
        }
    }

    return !dict.empty();
}

std::string EconCatalog::ResolveToken(std::string_view token, std::string_view preferredLang) const
{
    if (token.empty()) return {};
    std::string key = ToLower(token);
    if (!key.empty() && key.front() == '#')
        key.erase(key.begin());

    if (auto itLang = m_locByLang.find(ToLower(preferredLang)); itLang != m_locByLang.end())
    {
        if (auto it = itLang->second.find(key); it != itLang->second.end())
            return it->second;
    }
    if (auto itEn = m_locByLang.find("english"); itEn != m_locByLang.end())
    {
        if (auto it = itEn->second.find(key); it != itEn->second.end())
            return it->second;
    }
    for (const auto& [_, dict] : m_locByLang)
    {
        if (auto it = dict.find(key); it != dict.end())
            return it->second;
    }
    return std::string(token);
}

bool EconCatalog::ParseItemsGameText(std::string_view text)
{
    VdfScanner scanner(text);
    std::string tok;
    bool quoted = false;

    std::vector<std::string> stack;
    std::string pendingKey;
    bool hasPendingKey = false;

    struct ItemParseState
    {
        uint16_t defIndex = 0;
        std::string name;
        std::string itemName;
        std::string prefab;
        std::string modelPlayer;
        std::string itemTypeName;
        std::string subPos;
        bool hasT = false;
        bool hasCT = false;
    } curItem;

    struct PaintParseState
    {
        int32_t id = 0;
        std::string name;
        std::string tag;
        std::string rarity;
        float wearMin = 0.0f;
        float wearMax = 1.0f;
    } curPaint;

    struct StickerParseState
    {
        uint32_t id = 0;
        std::string name;
        std::string tag;
        std::string rarity;
        std::string patchMaterial;
    } curSticker;

    struct CharmParseState
    {
        uint32_t id = 0;
        std::string name;
        std::string locName;
        std::string rarity;
    } curCharm;

    struct MusicParseState
    {
        uint16_t id = 0;
        std::string name;
        std::string locName;
    } curMusic;

    std::unordered_map<std::string, std::string> paintRarities;
    std::vector<std::pair<std::string, std::string>> iconCombos; // icon_path / composite name

    std::vector<CatalogWeaponDef> parsedWeapons;
    std::vector<CatalogWeaponDef> parsedKnives;
    std::vector<CatalogWeaponDef> parsedGloves;
    std::vector<CatalogWeaponDef> parsedAgents;
    std::vector<CatalogWeaponDef> parsedPins;
    std::vector<CatalogPaintKit> parsedPaints;
    std::vector<CatalogSticker> parsedStickers;
    std::vector<CatalogPatch> parsedPatches;
    std::vector<CatalogCharm> parsedCharms;
    std::vector<CatalogMusicKit> parsedMusic;
    std::vector<CatalogGraffiti> parsedGraffiti;

    auto commitItem = [&]() {
        if (curItem.defIndex == 0 || curItem.name.empty())
            return;

        const std::string lowerName = ToLower(curItem.name);
        const std::string lowerPrefab = ToLower(curItem.prefab);
        const std::string lowerType = ToLower(curItem.itemTypeName);
        const std::string display = ResolveToken(curItem.itemName.empty() ? curItem.name : curItem.itemName);

        int teamMask = 0;
        if (curItem.hasT) teamMask |= 1;
        if (curItem.hasCT) teamMask |= 2;

        if (lowerPrefab.find("melee") != std::string::npos || lowerName.find("weapon_knife") != std::string::npos || lowerName == "weapon_bayonet")
        {
            if (curItem.defIndex >= 500)
                parsedKnives.push_back({ curItem.defIndex, curItem.name, display, true, false, false, false, curItem.modelPlayer, teamMask });
        }
        else if (lowerPrefab.find("hands") != std::string::npos || lowerName.find("gloves") != std::string::npos || lowerName.find("handwraps") != std::string::npos)
        {
            if (curItem.defIndex >= 5000)
                parsedGloves.push_back({ curItem.defIndex, curItem.name, display, false, true, false, false, curItem.modelPlayer, teamMask });
        }
        else if (lowerPrefab.find("customplayer") != std::string::npos || lowerName.find("customplayer_") != std::string::npos)
        {
            if (!curItem.modelPlayer.empty())
                parsedAgents.push_back({ curItem.defIndex, curItem.name, display, false, false, true, false, curItem.modelPlayer, teamMask });
        }
        else if (lowerType.find("collectible") != std::string::npos || lowerPrefab.find("collectible") != std::string::npos)
        {
            parsedPins.push_back({ curItem.defIndex, curItem.name, display, false, false, false, true, curItem.modelPlayer, 0 });
        }
        else if (lowerName.rfind("weapon_", 0) == 0 && lowerName.find("knife") == std::string::npos)
        {
            parsedWeapons.push_back({ curItem.defIndex, curItem.name, display, false, false, false, false, curItem.modelPlayer, teamMask });
        }
    };

    while (scanner.NextToken(tok, quoted))
    {
        if (!quoted && tok == "{")
        {
            const std::string secName = hasPendingKey ? ToLower(pendingKey) : "";
            hasPendingKey = false;
            stack.push_back(secName);

            if (stack.size() == 3 && stack[1] == "items")
            {
                curItem = {};
                int64_t id = 0;
                if (TryParseInt(secName, id) && id > 0 && id < 65535)
                    curItem.defIndex = static_cast<uint16_t>(id);
            }
            else if (stack.size() == 3 && stack[1] == "paint_kits")
            {
                curPaint = {};
                int64_t id = 0;
                if (TryParseInt(secName, id) && id > 0)
                    curPaint.id = static_cast<int32_t>(id);
            }
            else if (stack.size() == 3 && stack[1] == "sticker_kits")
            {
                curSticker = {};
                int64_t id = 0;
                if (TryParseInt(secName, id) && id > 0)
                    curSticker.id = static_cast<uint32_t>(id);
            }
            else if (stack.size() == 3 && stack[1] == "keychain_definitions")
            {
                curCharm = {};
                int64_t id = 0;
                if (TryParseInt(secName, id) && id > 0)
                    curCharm.id = static_cast<uint32_t>(id);
            }
            else if (stack.size() == 3 && stack[1] == "music_definitions")
            {
                curMusic = {};
                int64_t id = 0;
                if (TryParseInt(secName, id) && id > 0)
                    curMusic.id = static_cast<uint16_t>(id);
            }
            continue;
        }

        if (!quoted && tok == "}")
        {
            if (stack.size() == 3 && stack[1] == "items")
            {
                commitItem();
            }
            else if (stack.size() == 3 && stack[1] == "paint_kits")
            {
                if (curPaint.id > 0 && !curPaint.name.empty() && ToLower(curPaint.name) != "default")
                {
                    const std::string rStr = !curPaint.rarity.empty() ? curPaint.rarity : paintRarities[ToLower(curPaint.name)];
                    const std::string disp = ResolveToken(curPaint.tag.empty() ? curPaint.name : curPaint.tag);
                    parsedPaints.push_back({ curPaint.id, curPaint.name, disp, ParseRarity(rStr), curPaint.wearMin, curPaint.wearMax, {} });
                }
            }
            else if (stack.size() == 3 && stack[1] == "sticker_kits")
            {
                if (curSticker.id > 0 && !curSticker.name.empty() && ToLower(curSticker.name) != "default")
                {
                    const std::string disp = ResolveToken(curSticker.tag.empty() ? curSticker.name : curSticker.tag);
                    if (!curSticker.patchMaterial.empty() || ToLower(curSticker.name).find("patch_") == 0)
                        parsedPatches.push_back({ curSticker.id, curSticker.name, disp });
                    else if (ToLower(curSticker.name).find("spray_") == 0)
                        parsedGraffiti.push_back({ curSticker.id, curSticker.name, disp });
                    else
                        parsedStickers.push_back({ curSticker.id, curSticker.name, disp, ParseRarity(curSticker.rarity) });
                }
            }
            else if (stack.size() == 3 && stack[1] == "keychain_definitions")
            {
                if (curCharm.id > 0 && !curCharm.name.empty())
                {
                    const std::string disp = ResolveToken(curCharm.locName.empty() ? curCharm.name : curCharm.locName);
                    parsedCharms.push_back({ curCharm.id, curCharm.name, disp, ParseRarity(curCharm.rarity) });
                }
            }
            else if (stack.size() == 3 && stack[1] == "music_definitions")
            {
                if (curMusic.id > 0 && !curMusic.name.empty())
                {
                    const std::string disp = ResolveToken(curMusic.locName.empty() ? curMusic.name : curMusic.locName);
                    parsedMusic.push_back({ curMusic.id, curMusic.name, disp });
                }
            }

            if (!stack.empty())
                stack.pop_back();
            hasPendingKey = false;
            continue;
        }

        if (!hasPendingKey)
        {
            pendingKey = std::move(tok);
            hasPendingKey = true;
        }
        else
        {
            const std::string k = ToLower(pendingKey);
            hasPendingKey = false;

            if (stack.size() == 3 && stack[1] == "items")
            {
                if (k == "name") curItem.name = tok;
                else if (k == "item_name") curItem.itemName = tok;
                else if (k == "prefab") curItem.prefab = tok;
                else if (k == "model_player") curItem.modelPlayer = tok;
                else if (k == "item_type_name") curItem.itemTypeName = tok;
                else if (k == "item_sub_position") curItem.subPos = tok;
            }
            else if (stack.size() == 4 && stack[1] == "items" && stack[3] == "used_by_classes")
            {
                if (k == "terrorists") curItem.hasT = true;
                else if (k == "counter-terrorists") curItem.hasCT = true;
            }
            else if (stack.size() == 3 && stack[1] == "paint_kits")
            {
                if (k == "name") curPaint.name = tok;
                else if (k == "description_tag") curPaint.tag = tok;
                else if (k == "rarity") curPaint.rarity = tok;
                else if (k == "wear_remap_min") TryParseFloat(tok, curPaint.wearMin);
                else if (k == "wear_remap_max") TryParseFloat(tok, curPaint.wearMax);
            }
            else if (stack.size() == 2 && stack[1] == "paint_kits_rarity")
            {
                paintRarities[k] = tok;
            }
            else if (stack.size() == 3 && stack[1] == "sticker_kits")
            {
                if (k == "name") curSticker.name = tok;
                else if (k == "item_name") curSticker.tag = tok;
                else if (k == "item_rarity") curSticker.rarity = tok;
                else if (k == "patch_material") curSticker.patchMaterial = tok;
            }
            else if (stack.size() == 3 && stack[1] == "keychain_definitions")
            {
                if (k == "name") curCharm.name = tok;
                else if (k == "loc_name") curCharm.locName = tok;
                else if (k == "item_rarity") curCharm.rarity = tok;
            }
            else if (stack.size() == 3 && stack[1] == "music_definitions")
            {
                if (k == "name") curMusic.name = tok;
                else if (k == "loc_name") curMusic.locName = tok;
            }
            else if (stack.size() == 4 && stack[1] == "alternate_icons2" && stack[2] == "weapon_icons")
            {
                if (k == "icon_path")
                    iconCombos.emplace_back(tok, "");
            }
        }
    }

    if (parsedWeapons.empty() && parsedPaints.empty())
        return false;

    if (!parsedWeapons.empty()) m_weapons = std::move(parsedWeapons);
    if (!parsedKnives.empty()) m_knives = std::move(parsedKnives);
    if (!parsedGloves.empty()) m_gloves = std::move(parsedGloves);
    if (!parsedAgents.empty()) m_agents = std::move(parsedAgents);
    if (!parsedPins.empty()) m_pins = std::move(parsedPins);
    if (!parsedPaints.empty()) m_paintKits = std::move(parsedPaints);
    if (!parsedStickers.empty()) m_stickers = std::move(parsedStickers);
    if (!parsedCharms.empty()) m_charms = std::move(parsedCharms);
    if (!parsedPatches.empty()) m_patches = std::move(parsedPatches);
    if (!parsedMusic.empty()) m_musicKits = std::move(parsedMusic);
    if (!parsedGraffiti.empty()) m_graffiti = std::move(parsedGraffiti);

    RebuildLookups();

    // Link paintkits to weapons/knives/gloves from alternate_icons2 paths
    if (!iconCombos.empty())
    {
        std::unordered_map<std::string, size_t> paintByInternal;
        for (size_t i = 0; i < m_paintKits.size(); ++i)
            paintByInternal[ToLower(m_paintKits[i].internalName)] = i;

        for (const auto& [iconPath, _] : iconCombos)
        {
            const std::string low = ToLower(iconPath);
            // Format usually: econ/default_generated/weapon_ak47_cu_ak47_asiimov_light
            const auto slashPos = low.find_last_of('/');
            const std::string base = (slashPos == std::string::npos) ? low : low.substr(slashPos + 1);
            for (const auto& [wName, defIdx] : m_defByDesignerName)
            {
                if (base.size() > wName.size() + 1 && base.compare(0, wName.size(), wName) == 0 && base[wName.size()] == '_')
                {
                    std::string rest = base.substr(wName.size() + 1);
                    for (const char* suffix : { "_light", "_medium", "_heavy" })
                    {
                        const std::string_view suf(suffix);
                        if (rest.size() > suf.size() && rest.compare(rest.size() - suf.size(), suf.size(), suf) == 0)
                        {
                            rest.resize(rest.size() - suf.size());
                            break;
                        }
                    }
                    if (auto itP = paintByInternal.find(rest); itP != paintByInternal.end())
                    {
                        auto& vec = m_paintKits[itP->second].compatibleWeapons;
                        if (std::find(vec.begin(), vec.end(), defIdx) == vec.end())
                            vec.push_back(defIdx);
                    }
                    break;
                }
            }
        }
    }

    return true;
}

bool EconCatalog::LoadFromDisk(std::string_view gameDir,
                               std::string_view itemsGameRelPath,
                               std::string_view localizeDirRelPath,
                               const std::vector<std::string>& languages,
                               const std::vector<CustomWorkshopModel>& workshopModels)
{
    LoadBuiltinDefaults();
    SetWorkshopModels(workshopModels);

    if (gameDir.empty())
        return false;

    const fs::path base(gameDir);
    for (const auto& lang : languages)
    {
        const fs::path locPath = base / std::string(localizeDirRelPath) / ("csgo_" + ToLower(lang) + ".txt");
        if (fs::exists(locPath))
        {
            const std::string bytes = ReadDiskFile(locPath);
            if (!bytes.empty())
                ParseLocalizationText(DecodeFileBytesToUtf8(bytes), lang);
        }
    }

    const fs::path itemsPath = base / std::string(itemsGameRelPath);
    if (fs::exists(itemsPath))
    {
        const std::string bytes = ReadDiskFile(itemsPath);
        if (!bytes.empty())
            return ParseItemsGameText(DecodeFileBytesToUtf8(bytes));
    }

    return false;
}

void EconCatalog::SetWorkshopModels(std::vector<CustomWorkshopModel> models)
{
    m_workshopModels = std::move(models);
    RebuildLookups();
}

void EconCatalog::RebuildLookups()
{
    m_weaponByDef.clear();
    m_defByDesignerName.clear();
    m_paintById.clear();
    m_stickerById.clear();
    m_charmById.clear();
    m_musicById.clear();
    m_workshopById.clear();

    for (size_t i = 0; i < m_weapons.size(); ++i)
    {
        m_weaponByDef[m_weapons[i].defIndex] = i;
        m_defByDesignerName[ToLower(m_weapons[i].designerName)] = m_weapons[i].defIndex;
    }
    for (size_t i = 0; i < m_knives.size(); ++i)
    {
        m_defByDesignerName[ToLower(m_knives[i].designerName)] = m_knives[i].defIndex;
    }
    for (size_t i = 0; i < m_gloves.size(); ++i)
    {
        m_defByDesignerName[ToLower(m_gloves[i].designerName)] = m_gloves[i].defIndex;
    }
    for (size_t i = 0; i < m_paintKits.size(); ++i)
        m_paintById[m_paintKits[i].id] = i;
    for (size_t i = 0; i < m_stickers.size(); ++i)
        m_stickerById[m_stickers[i].id] = i;
    for (size_t i = 0; i < m_charms.size(); ++i)
        m_charmById[m_charms[i].id] = i;
    for (size_t i = 0; i < m_musicKits.size(); ++i)
        m_musicById[m_musicKits[i].id] = i;
    for (size_t i = 0; i < m_workshopModels.size(); ++i)
        m_workshopById[ToLower(m_workshopModels[i].id)] = i;
}

const CatalogWeaponDef* EconCatalog::FindWeaponByDefIndex(uint16_t defIndex) const
{
    if (auto it = m_weaponByDef.find(defIndex); it != m_weaponByDef.end())
        return &m_weapons[it->second];
    for (const auto& k : m_knives)
        if (k.defIndex == defIndex) return &k;
    for (const auto& g : m_gloves)
        if (g.defIndex == defIndex) return &g;
    return nullptr;
}

const CatalogWeaponDef* EconCatalog::FindWeaponByDesignerName(std::string_view name) const
{
    auto it = m_defByDesignerName.find(ToLower(name));
    if (it == m_defByDesignerName.end())
        return nullptr;
    return FindWeaponByDefIndex(it->second);
}

const CatalogPaintKit* EconCatalog::FindPaintKit(int32_t id) const
{
    auto it = m_paintById.find(id);
    return it != m_paintById.end() ? &m_paintKits[it->second] : nullptr;
}

const CatalogSticker* EconCatalog::FindSticker(uint32_t id) const
{
    auto it = m_stickerById.find(id);
    return it != m_stickerById.end() ? &m_stickers[it->second] : nullptr;
}

const CatalogCharm* EconCatalog::FindCharm(uint32_t id) const
{
    auto it = m_charmById.find(id);
    return it != m_charmById.end() ? &m_charms[it->second] : nullptr;
}

const CatalogMusicKit* EconCatalog::FindMusicKit(uint16_t id) const
{
    auto it = m_musicById.find(id);
    return it != m_musicById.end() ? &m_musicKits[it->second] : nullptr;
}

const CustomWorkshopModel* EconCatalog::FindWorkshopModel(std::string_view id) const
{
    auto it = m_workshopById.find(ToLower(id));
    return it != m_workshopById.end() ? &m_workshopModels[it->second] : nullptr;
}

std::vector<const CatalogPaintKit*> EconCatalog::GetPaintsForWeapon(uint16_t defIndex) const
{
    std::vector<const CatalogPaintKit*> exact;
    for (const auto& pk : m_paintKits)
    {
        if (std::find(pk.compatibleWeapons.begin(), pk.compatibleWeapons.end(), defIndex) != pk.compatibleWeapons.end())
            exact.push_back(&pk);
    }
    if (!exact.empty())
        return exact;

    // Fallback: return all weapon/knife paintkits (useful for custom servers / !ws)
    std::vector<const CatalogPaintKit*> all;
    all.reserve(m_paintKits.size());
    for (const auto& pk : m_paintKits)
        all.push_back(&pk);
    return all;
}

std::vector<std::string> EconCatalog::GetAllWorkshopModelPaths() const
{
    std::vector<std::string> paths;
    paths.reserve(m_workshopModels.size());
    for (const auto& m : m_workshopModels)
    {
        if (!m.modelPath.empty())
            paths.push_back(m.modelPath);
    }
    return paths;
}

} // namespace s2m_weaponskins
