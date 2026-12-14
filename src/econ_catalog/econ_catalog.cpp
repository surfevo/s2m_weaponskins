#include "econ_catalog.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_set>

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

std::string NormalizeSlashes(std::string_view s)
{
    std::string out(s);
    std::replace(out.begin(), out.end(), '\\', '/');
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

bool IsIgnoredUtilityWeapon(std::string_view lowerName)
{
    static const std::unordered_set<std::string_view> kIgnored = {
        "weapon_c4", "weapon_hegrenade", "weapon_flashbang", "weapon_smokegrenade",
        "weapon_molotov", "weapon_incgrenade", "weapon_decoy", "weapon_healthshot",
        "weapon_tagrenade", "weapon_snowball", "weapon_bumpmine", "weapon_breachcharge",
        "weapon_zone_repulsor", "weapon_shield", "weapon_tablet", "weapon_fists",
        "weapon_melee", "weapon_axe", "weapon_hammer", "weapon_spanner",
        "weapon_diversion", "weapon_firebomb", "weapon_frag_grenade",
        "weapon_knife", "weapon_knife_t"
    };
    return kIgnored.count(lowerName) > 0;
}

std::string InferRarityFromListName(std::string_view listNameLower)
{
    static constexpr std::array<std::pair<std::string_view, const char*>, 8> kSuffixes = {{
        { "_unusual",   "immortal"  },
        { "_immortal",  "immortal"  },
        { "_ancient",   "ancient"   },
        { "_legendary", "legendary" },
        { "_mythical",  "mythical"  },
        { "_rare",      "rare"      },
        { "_uncommon",  "uncommon"  },
        { "_common",    "common"    },
    }};
    for (const auto& [suf, rar] : kSuffixes)
    {
        if (listNameLower.size() > suf.size() &&
            listNameLower.compare(listNameLower.size() - suf.size(), suf.size(), suf) == 0)
        {
            return rar;
        }
    }
    return {};
}

std::string FormatPaintDisplayName(std::string_view internalName, const std::string& resolvedName)
{
    const std::string lowInt = ToLower(internalName);
    const std::string lowDisp = ToLower(resolvedName);
    auto appendIfMissing = [&](std::string_view needle, const char* suffix) -> std::string {
        if (lowDisp.find(needle) != std::string::npos)
            return resolvedName;
        return resolvedName + suffix;
    };

    if (lowInt.find("ruby_marbleized") != std::string::npos)
        return appendIfMissing("ruby", " (Ruby)");
    if (lowInt.find("sapphire_marbleized") != std::string::npos)
        return appendIfMissing("sapphire", " (Sapphire)");
    if (lowInt.find("blackpearl_marbleized") != std::string::npos)
        return appendIfMissing("black pearl", " (Black Pearl)");
    if (lowInt.find("emerald_marbleized") != std::string::npos)
        return appendIfMissing("emerald", " (Emerald)");
    if (lowInt.find("doppler_phase1") != std::string::npos)
        return appendIfMissing("phase 1", " (Phase 1)");
    if (lowInt.find("doppler_phase2") != std::string::npos)
        return appendIfMissing("phase 2", " (Phase 2)");
    if (lowInt.find("doppler_phase3") != std::string::npos)
        return appendIfMissing("phase 3", " (Phase 3)");
    if (lowInt.find("doppler_phase4") != std::string::npos)
        return appendIfMissing("phase 4", " (Phase 4)");
    return resolvedName;
}

// Self-contained FIPS 180-4 SHA-256 for econ-<12hex> CSS class generation.
std::array<uint8_t, 32> Sha256Bytes(std::string_view input)
{
    static constexpr uint32_t kRound[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };

    auto rotr = [](uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); };

    std::vector<uint8_t> msg(input.begin(), input.end());
    const uint64_t bitLen = static_cast<uint64_t>(msg.size()) * 8ULL;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56)
        msg.push_back(0x00);
    for (int i = 7; i >= 0; --i)
        msg.push_back(static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFF));

    uint32_t h[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
    };

    for (size_t offset = 0; offset < msg.size(); offset += 64)
    {
        uint32_t w[64]{};
        for (int i = 0; i < 16; ++i)
        {
            const size_t j = offset + static_cast<size_t>(i) * 4;
            w[i] = (static_cast<uint32_t>(msg[j]) << 24) |
                   (static_cast<uint32_t>(msg[j + 1]) << 16) |
                   (static_cast<uint32_t>(msg[j + 2]) << 8) |
                   static_cast<uint32_t>(msg[j + 3]);
        }
        for (int i = 16; i < 64; ++i)
        {
            const uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
        uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];

        for (int i = 0; i < 64; ++i)
        {
            const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t temp1 = hh + S1 + ch + kRound[i] + w[i];
            const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t temp2 = S0 + maj;

            hh = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        h[0] += a; h[1] += b; h[2] += c; h[3] += d;
        h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }

    std::array<uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i)
    {
        out[i * 4 + 0] = static_cast<uint8_t>((h[i] >> 24) & 0xFF);
        out[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xFF);
        out[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xFF);
        out[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xFF);
    }
    return out;
}

// Minimal streaming VDF tokenizer supporting quotes, comments, and braces.
class VdfScanner
{
public:
    explicit VdfScanner(std::string_view text) : m_text(text) {}

    bool NextToken(std::string& out, bool& wasQuoted)
    {
        for (;;)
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
            if (out.empty())
                return false;
            // Skip Valve VDF platform conditional tags like [$WIN32], [!$OSX] so they never desync key/value pairs.
            if (out.size() >= 2 && out.front() == '[' && out.back() == ']')
                continue;
            return true;
        }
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

    // UTF-16LE / UTF-16BE BOM -> UTF-8
    const bool isUtf16Le = rawBytes.size() >= 2 &&
                           static_cast<unsigned char>(rawBytes[0]) == 0xFF &&
                           static_cast<unsigned char>(rawBytes[1]) == 0xFE;
    const bool isUtf16Be = rawBytes.size() >= 2 &&
                           static_cast<unsigned char>(rawBytes[0]) == 0xFE &&
                           static_cast<unsigned char>(rawBytes[1]) == 0xFF;
    if (isUtf16Le || isUtf16Be)
    {
        auto readUnit = [&](size_t idx) -> uint32_t {
            const uint32_t b0 = static_cast<unsigned char>(rawBytes[idx]);
            const uint32_t b1 = static_cast<unsigned char>(rawBytes[idx + 1]);
            return isUtf16Le ? (b0 | (b1 << 8)) : ((b0 << 8) | b1);
        };
        std::string utf8;
        utf8.reserve(rawBytes.size());
        for (size_t i = 2; i + 1 < rawBytes.size(); i += 2)
        {
            uint32_t cp = readUnit(i);
            if (cp >= 0xD800 && cp <= 0xDBFF && i + 3 < rawBytes.size())
            {
                const uint32_t low = readUnit(i + 2);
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

std::string EconCatalog::NormalizeEconImageKey(std::string_view rawKey)
{
    if (rawKey.empty())
        return {};
    std::string k = ToLower(NormalizeSlashes(rawKey));
    if (k.rfind("panorama/images/econ/", 0) == 0)
        k.erase(0, 21);
    else if (k.rfind("econ/", 0) == 0)
        k.erase(0, 5);

    for (const char* suf : { "_png.vtex_c", "_png.vtex" })
    {
        const std::string_view sv(suf);
        if (k.size() > sv.size() && k.compare(k.size() - sv.size(), sv.size(), sv) == 0)
        {
            k.resize(k.size() - sv.size());
            break;
        }
    }
    return k;
}

std::string EconCatalog::NormalizeAgentModelPath(std::string_view raw)
{
    if (raw.empty())
        return {};
    std::string p = ToLower(NormalizeSlashes(raw));

    if (p.size() > 7 && p.compare(p.size() - 7, 7, ".vmdl_c") == 0)
        p.resize(p.size() - 2);

    if (const auto pos = p.find("agents/models/"); pos != std::string::npos)
    {
        p = p.substr(pos);
    }
    else if (const auto pos2 = p.find("characters/models/"); pos2 != std::string::npos)
    {
        p = p.substr(pos2);
    }
    else if (p.rfind("models/", 0) == 0)
    {
        // keep custom/models/... paths as-is
    }
    else if (p.rfind("tm_", 0) == 0 || p.rfind("ctm_", 0) == 0 ||
             p.find("/tm_") != std::string::npos || p.find("/ctm_") != std::string::npos)
    {
        p = "characters/models/" + p;
    }
    else
    {
        return {};
    }

    if (p.size() < 5 || p.compare(p.size() - 5, 5, ".vmdl") != 0)
        p += ".vmdl";
    return p;
}

std::string EconCatalog::ComputeEconCssClass(std::string_view econKey)
{
    const std::string normalized = NormalizeEconImageKey(econKey);
    if (normalized.empty())
        return {};

    const auto digest = Sha256Bytes(normalized);
    static constexpr char kHex[] = "0123456789abcdef";
    std::string cls = "econ-";
    cls.reserve(17);
    // First 6 bytes = 12 hex characters, matching scripts/generate-econ-thumbs.ps1
    for (int i = 0; i < 6; ++i)
    {
        cls.push_back(kHex[(digest[i] >> 4) & 0x0F]);
        cls.push_back(kHex[digest[i] & 0x0F]);
    }
    return cls;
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

std::string EconCatalog::ClassifyWeaponGroup(std::string_view designerName)
{
    const std::string w = ToLower(designerName);
    if (w == "weapon_deagle" || w == "weapon_elite" || w == "weapon_fiveseven" || w == "weapon_glock" ||
        w == "weapon_hkp2000" || w == "weapon_p250" || w == "weapon_tec9" || w == "weapon_usp_silencer" ||
        w == "weapon_cz75a" || w == "weapon_revolver" || w == "weapon_taser")
        return "pistols";
    if (w == "weapon_mac10" || w == "weapon_mp9" || w == "weapon_mp7" || w == "weapon_mp5sd" ||
        w == "weapon_ump45" || w == "weapon_p90" || w == "weapon_bizon")
        return "smgs";
    if (w == "weapon_awp" || w == "weapon_ssg08" || w == "weapon_scar20" || w == "weapon_g3sg1")
        return "snipers";
    if (w == "weapon_nova" || w == "weapon_xm1014" || w == "weapon_sawedoff" || w == "weapon_mag7" ||
        w == "weapon_m249" || w == "weapon_negev")
        return "heavy";
    return "rifles";
}

void EconCatalog::LoadBuiltinDefaults()
{
    m_weapons = {
        { 7,  "weapon_ak47",          "AK-47",          false, false, false, false, "", "weapons/base_weapons/weapon_ak47",          "rifles",  EconRarity::Common, 0 },
        { 16, "weapon_m4a1",          "M4A4",           false, false, false, false, "", "weapons/base_weapons/weapon_m4a1",          "rifles",  EconRarity::Common, 0 },
        { 60, "weapon_m4a1_silencer", "M4A1-S",         false, false, false, false, "", "weapons/base_weapons/weapon_m4a1_silencer", "rifles",  EconRarity::Common, 0 },
        { 9,  "weapon_awp",           "AWP",            false, false, false, false, "", "weapons/base_weapons/weapon_awp",           "snipers", EconRarity::Common, 0 },
        { 1,  "weapon_deagle",        "Desert Eagle",   false, false, false, false, "", "weapons/base_weapons/weapon_deagle",        "pistols", EconRarity::Common, 0 },
        { 4,  "weapon_glock",         "Glock-18",       false, false, false, false, "", "weapons/base_weapons/weapon_glock",         "pistols", EconRarity::Common, 0 },
        { 61, "weapon_usp_silencer",  "USP-S",          false, false, false, false, "", "weapons/base_weapons/weapon_usp_silencer",  "pistols", EconRarity::Common, 0 },
        { 40, "weapon_ssg08",         "SSG 08",         false, false, false, false, "", "weapons/base_weapons/weapon_ssg08",         "snipers", EconRarity::Common, 0 },
        { 10, "weapon_famas",         "FAMAS",          false, false, false, false, "", "weapons/base_weapons/weapon_famas",         "rifles",  EconRarity::Common, 0 },
        { 13, "weapon_galilar",       "Galil AR",       false, false, false, false, "", "weapons/base_weapons/weapon_galilar",       "rifles",  EconRarity::Common, 0 },
        { 34, "weapon_mp9",           "MP9",            false, false, false, false, "", "weapons/base_weapons/weapon_mp9",           "smgs",    EconRarity::Common, 0 },
        { 17, "weapon_mac10",         "MAC-10",         false, false, false, false, "", "weapons/base_weapons/weapon_mac10",         "smgs",    EconRarity::Common, 0 },
    };

    m_knives = {
        { 507, "weapon_knife_karambit",       "Karambit",        true, false, false, false, "", "weapons/base_weapons/weapon_knife_karambit",       "knives", EconRarity::Immortal, 0 },
        { 515, "weapon_knife_butterfly",      "Butterfly Knife", true, false, false, false, "", "weapons/base_weapons/weapon_knife_butterfly",      "knives", EconRarity::Immortal, 0 },
        { 508, "weapon_knife_m9_bayonet",     "M9 Bayonet",      true, false, false, false, "", "weapons/base_weapons/weapon_knife_m9_bayonet",     "knives", EconRarity::Immortal, 0 },
        { 500, "weapon_bayonet",              "Bayonet",         true, false, false, false, "", "weapons/base_weapons/weapon_bayonet",              "knives", EconRarity::Immortal, 0 },
        { 525, "weapon_knife_skeleton",       "Skeleton Knife",  true, false, false, false, "", "weapons/base_weapons/weapon_knife_skeleton",       "knives", EconRarity::Immortal, 0 },
        { 522, "weapon_knife_stiletto",       "Stiletto Knife",  true, false, false, false, "", "weapons/base_weapons/weapon_knife_stiletto",       "knives", EconRarity::Immortal, 0 },
        { 514, "weapon_knife_survival_bowie", "Bowie Knife",     true, false, false, false, "", "weapons/base_weapons/weapon_knife_survival_bowie", "knives", EconRarity::Immortal, 0 },
        { 512, "weapon_knife_falchion",       "Falchion Knife",  true, false, false, false, "", "weapons/base_weapons/weapon_knife_falchion",       "knives", EconRarity::Immortal, 0 },
        { 505, "weapon_knife_flip",           "Flip Knife",      true, false, false, false, "", "weapons/base_weapons/weapon_knife_flip",           "knives", EconRarity::Immortal, 0 },
        { 506, "weapon_knife_gut",            "Gut Knife",       true, false, false, false, "", "weapons/base_weapons/weapon_knife_gut",            "knives", EconRarity::Immortal, 0 },
    };

    m_gloves = {
        { 5030, "sporty_gloves",             "Sport Gloves",       false, true, false, false, "", "", "gloves", EconRarity::Immortal, 0 },
        { 5034, "specialist_gloves",         "Specialist Gloves",  false, true, false, false, "", "", "gloves", EconRarity::Immortal, 0 },
        { 5031, "slick_gloves",              "Driver Gloves",      false, true, false, false, "", "", "gloves", EconRarity::Immortal, 0 },
        { 5032, "leather_handwraps",         "Hand Wraps",         false, true, false, false, "", "", "gloves", EconRarity::Immortal, 0 },
        { 5033, "motorcycle_gloves",         "Moto Gloves",        false, true, false, false, "", "", "gloves", EconRarity::Immortal, 0 },
        { 5027, "studded_bloodhound_gloves", "Bloodhound Gloves",  false, true, false, false, "", "", "gloves", EconRarity::Immortal, 0 },
    };

    m_agents = {
        { 4726, "customplayer_tm_professional_varf", "Sir Bloody Miami Darryl", false, false, true, false, "characters/models/tm_professional/tm_professional_varf.vmdl", "characters/customplayer_tm_professional_varf", "agents", EconRarity::Ancient, 1 },
        { 4619, "customplayer_ctm_st6_variantj",     "Cmdr. Mae 'Dead Cold' Jamison", false, false, true, false, "characters/models/ctm_st6/ctm_st6_variantj.vmdl", "characters/customplayer_ctm_st6_variantj", "agents", EconRarity::Ancient, 2 },
    };

    m_pins = {
        { 896, "collectible_pin_inferno2", "Genuine Inferno 2 Pin", false, false, false, true, "", "status_icons/collectible_pin_inferno2", "pins", EconRarity::Mythical, 0 },
        { 902, "collectible_pin_dust2",    "Dust II Pin",           false, false, false, true, "", "status_icons/collectible_pin_dust2", "pins", EconRarity::Mythical, 0 },
    };

    m_paintKits = {
        { 44,   "aq_oiled",             "Case Hardened",    EconRarity::Legendary, 0.0f, 1.0f, false, { 7, 507, 515, 508 }, {} },
        { 279,  "cu_awp_asimov",        "Asiimov",          EconRarity::Ancient,   0.18f, 1.0f, true,  { 9, 7, 16 }, {} },
        { 282,  "cu_ak47_cobra",        "Redline",          EconRarity::Legendary, 0.10f, 0.70f, true, { 7, 9 }, {} },
        { 344,  "cu_awp_dragon_lore",   "Dragon Lore",      EconRarity::Ancient,   0.0f, 0.70f, true,  { 9 }, {} },
        { 984,  "cu_m4a1s_printstream", "Printstream",      EconRarity::Ancient,   0.0f, 0.80f, false, { 60, 1, 61 }, {} },
        { 37,   "so_blaze",             "Blaze",            EconRarity::Mythical,  0.0f, 0.08f, true,  { 1 }, {} },
        { 415,  "am_ruby_marbleized",   "Doppler Ruby",     EconRarity::Immortal,  0.0f, 0.08f, false, { 507, 515, 508, 500 }, {} },
        { 38,   "aa_fade",              "Fade",             EconRarity::Immortal,  0.0f, 0.08f, false, { 507, 515, 508, 4 }, {} },
        { 12,   "hy_webs",              "Crimson Web",      EconRarity::Immortal,  0.06f, 0.80f, false, { 507, 515, 508, 5034 }, {} },
        { 10037,"sporty_light_blue",    "Pandora's Box",    EconRarity::Immortal,  0.06f, 0.80f, false, { 5030 }, {} },
        { 10033,"specialist_kimono_diamonds_red", "Crimson Kimono", EconRarity::Immortal, 0.06f, 0.80f, false, { 5034 }, {} },
    };

    m_stickers = {
        { 76,   "titan_holo_katowice2014",      "Titan (Holo) | Katowice 2014",     EconRarity::Immortal, "stickers/emskatowice2014/titan_holo" },
        { 60,   "ibuypower_holo_katowice2014",  "iBUYPOWER (Holo) | Katowice 2014", EconRarity::Immortal, "stickers/emskatowice2014/ibuypower_holo" },
        { 144,  "crown_foil",                   "Crown (Foil)",                     EconRarity::Legendary, "stickers/community02/crown_foil" },
        { 5012, "navi_gold_stockholm2021",      "Natus Vincere (Gold)",             EconRarity::Ancient, "stickers/stockholm2021/navi_gold" },
    };

    m_charms = {
        { 1, "kc_lil_sas",      "Lil' SAS",     EconRarity::Mythical, "keychains/kc_lil_sas" },
        { 2, "kc_hot_howl",     "Hot Howl",     EconRarity::Ancient,  "keychains/kc_hot_howl" },
        { 3, "kc_die_cast_ak",  "Die-Cast AK",  EconRarity::Legendary,"keychains/kc_die_cast_ak" },
        { 4, "kc_baby_karat_t", "Baby Karat T", EconRarity::Immortal, "keychains/kc_baby_karat_t" },
    };

    m_patches = {
        { 4601, "patch_veteran_5yr", "5-Year Veteran Patch", EconRarity::Mythical, "patches/patch_veteran_5yr" },
        { 4602, "patch_howl",        "Howl Patch",           EconRarity::Ancient,  "patches/patch_howl" },
    };

    m_musicKits = {
        { 42, "theverkkars_01", "The Verkkars - EZ4ENCE", "music_kits/theverkkars_01" },
        { 3,  "feedme_01",      "Feed Me - High Noon",    "music_kits/feedme_01" },
        { 10, "hotlinemiami_01","Various Artists - Hotline Miami", "music_kits/hotlinemiami_01" },
    };

    m_graffiti = {
        { 1654, "spray_crown", "Crown", EconRarity::Rare, "stickers/spray_crown" },
        { 1656, "spray_ggwp",  "GGWP",  EconRarity::Rare, "stickers/spray_ggwp" },
    };

    RebuildLookups();

    for (auto& pk : m_paintKits)
    {
        for (uint16_t defIdx : pk.compatibleWeapons)
        {
            if (const auto* w = FindWeaponByDefIndex(defIdx); w && !w->designerName.empty())
                pk.iconKeyByWeapon[defIdx] = "default_generated/" + ToLower(w->designerName) + "_" + ToLower(pk.internalName) + "_light";
        }
    }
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

    struct PrefabInfo
    {
        std::string itemName;
        std::string prefab;
        std::string modelPlayer;
        std::string imageInventory;
        std::string rarity;
    };
    std::unordered_map<std::string, PrefabInfo> prefabs;
    std::string curPrefabName;
    PrefabInfo curPrefab;

    struct ItemParseState
    {
        uint16_t defIndex = 0;
        std::string name;
        std::string itemName;
        std::string prefab;
        std::string modelPlayer;
        std::string nestedAgentModel;
        std::string itemTypeName;
        std::string imageInventory;
        std::string rarity;
        bool baseItem = false;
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
        bool useLegacyModel = false;
    } curPaint;

    struct StickerParseState
    {
        uint32_t id = 0;
        std::string name;
        std::string tag;
        std::string rarity;
        std::string stickerMaterial;
        std::string patchMaterial;
    } curSticker;

    struct CharmParseState
    {
        uint32_t id = 0;
        std::string name;
        std::string locName;
        std::string rarity;
        std::string imageInventory;
        std::string baseName;
    } curCharm;

    struct MusicParseState
    {
        uint16_t id = 0;
        std::string name;
        std::string locName;
        std::string imageInventory;
    } curMusic;

    std::unordered_map<std::string, std::string> paintRarities;
    std::unordered_map<std::string, std::string> lootListRarityHints;
    std::unordered_set<std::string> referencedPaintNames;
    std::vector<std::pair<std::string, std::string>> itemPaintPairs;
    std::vector<std::string> iconPaths;
    std::unordered_map<std::string, std::string> charmBaseByIdName;

    std::vector<CatalogWeaponDef> parsedWeapons;
    std::vector<CatalogWeaponDef> parsedKnives;
    std::vector<CatalogWeaponDef> parsedGloves;
    std::vector<CatalogWeaponDef> parsedAgents;
    std::vector<CatalogWeaponDef> parsedPins;
    std::unordered_map<std::string, size_t> pinDedupeByName;
    struct PendingPaintKit
    {
        int32_t id = 0;
        std::string name;
        std::string tag;
        std::string inlineRarity;
        float wearMin = 0.0f;
        float wearMax = 1.0f;
        bool useLegacyModel = false;
    };
    std::vector<PendingPaintKit> pendingPaints;
    std::vector<CatalogPaintKit> parsedPaints;
    std::vector<CatalogSticker> parsedStickers;
    std::vector<CatalogPatch> parsedPatches;
    std::vector<CatalogCharm> parsedCharms;
    std::vector<CatalogMusicKit> parsedMusic;
    std::vector<CatalogGraffiti> parsedGraffiti;

    auto resolveFromPrefabs = [&](const std::string& prefabField, auto&& fieldGetter) -> std::string {
        std::vector<std::string> queue;
        auto pushTokens = [&](const std::string& raw) {
            size_t i = 0;
            while (i < raw.size())
            {
                while (i < raw.size() && std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
                size_t j = i;
                while (j < raw.size() && !std::isspace(static_cast<unsigned char>(raw[j]))) ++j;
                if (j > i) queue.push_back(ToLower(raw.substr(i, j - i)));
                i = j;
            }
        };
        pushTokens(prefabField);
        std::unordered_set<std::string> visited;
        for (size_t idx = 0; idx < queue.size() && idx < 24; ++idx)
        {
            const std::string cur = queue[idx];
            if (!visited.insert(cur).second) continue;
            auto it = prefabs.find(cur);
            if (it == prefabs.end()) continue;
            std::string val = fieldGetter(it->second);
            if (!val.empty()) return val;
            if (!it->second.prefab.empty()) pushTokens(it->second.prefab);
        }
        return {};
    };

    auto hasPrefabToken = [&](const std::string& prefabField, std::string_view targetToken) -> bool {
        std::vector<std::string> queue;
        auto pushTokens = [&](const std::string& raw) {
            size_t i = 0;
            while (i < raw.size())
            {
                while (i < raw.size() && std::isspace(static_cast<unsigned char>(raw[i]))) ++i;
                size_t j = i;
                while (j < raw.size() && !std::isspace(static_cast<unsigned char>(raw[j]))) ++j;
                if (j > i) queue.push_back(ToLower(raw.substr(i, j - i)));
                i = j;
            }
        };
        pushTokens(prefabField);
        std::unordered_set<std::string> visited;
        for (size_t idx = 0; idx < queue.size() && idx < 24; ++idx)
        {
            const std::string cur = queue[idx];
            if (cur == targetToken)
                return true;
            if (!visited.insert(cur).second) continue;
            auto it = prefabs.find(cur);
            if (it != prefabs.end() && !it->second.prefab.empty())
                pushTokens(it->second.prefab);
        }
        return false;
    };

    auto commitItem = [&]() {
        if (curItem.defIndex == 0 || curItem.name.empty())
            return;

        const std::string lowerName = ToLower(curItem.name);
        const std::string lowerPrefab = ToLower(curItem.prefab);
        const std::string lowerType = ToLower(curItem.itemTypeName);

        std::string rawItemName = curItem.itemName;
        if (rawItemName.empty() && !curItem.prefab.empty())
            rawItemName = resolveFromPrefabs(curItem.prefab, [](const PrefabInfo& p) { return p.itemName; });

        std::string rawImg = curItem.imageInventory;
        if (rawImg.empty() && !curItem.prefab.empty())
            rawImg = resolveFromPrefabs(curItem.prefab, [](const PrefabInfo& p) { return p.imageInventory; });

        std::string rawRarity = curItem.rarity;
        if (rawRarity.empty() && !curItem.prefab.empty())
            rawRarity = resolveFromPrefabs(curItem.prefab, [](const PrefabInfo& p) { return p.rarity; });

        const std::string display = ResolveToken(rawItemName.empty() ? curItem.name : rawItemName);
        std::string imgKey = NormalizeEconImageKey(rawImg);

        int teamMask = 0;
        if (curItem.hasT) teamMask |= 1;
        if (curItem.hasCT) teamMask |= 2;

        const bool isAgent = (lowerPrefab == "customplayertradable") ||
                             ((lowerPrefab.find("customplayer") != std::string::npos || lowerName.rfind("customplayer_", 0) == 0) &&
                              (!curItem.modelPlayer.empty() || !curItem.nestedAgentModel.empty()));

        if (isAgent)
        {
            if (lowerName == "customplayer_ct_map_based" || lowerName == "customplayer_t_map_based")
                return;
            std::string model = NormalizeAgentModelPath(!curItem.modelPlayer.empty() ? curItem.modelPlayer : curItem.nestedAgentModel);
            if (model.empty())
            {
                const std::string pfModel = resolveFromPrefabs(curItem.prefab, [](const PrefabInfo& p) { return p.modelPlayer; });
                model = NormalizeAgentModelPath(pfModel);
            }
            if (model.empty())
                return;

            if (teamMask == 0)
            {
                if (model.find("/tm_") != std::string::npos) teamMask |= 1;
                if (model.find("/ctm_") != std::string::npos) teamMask |= 2;
            }
            if (imgKey.empty())
                imgKey = "characters/" + lowerName;

            parsedAgents.push_back({
                curItem.defIndex, curItem.name, display,
                false, false, true, false,
                model, imgKey, "agents", ParseRarity(rawRarity), teamMask
            });
            return;
        }

        if (hasPrefabToken(lowerPrefab, "melee_unusual") ||
            (lowerPrefab.find("melee") != std::string::npos && !curItem.baseItem &&
             lowerName != "weapon_knife" && lowerName != "weapon_knife_t"))
        {
            if (curItem.defIndex >= 500 && curItem.defIndex < 5000)
            {
                if (imgKey.empty())
                    imgKey = "weapons/base_weapons/" + lowerName;
                parsedKnives.push_back({
                    curItem.defIndex, curItem.name, display,
                    true, false, false, false,
                    curItem.modelPlayer, imgKey, "knives", EconRarity::Immortal, teamMask
                });
            }
            return;
        }

        if (hasPrefabToken(lowerPrefab, "hands_paintable"))
        {
            parsedGloves.push_back({
                curItem.defIndex, curItem.name, display,
                false, true, false, false,
                curItem.modelPlayer, imgKey, "gloves", EconRarity::Immortal, teamMask
            });
            return;
        }

        if (lowerPrefab == "attendance_pin" || lowerPrefab == "commodity_pin" || lowerPrefab == "flair_pin" ||
            lowerType.find("collectible") != std::string::npos || lowerPrefab.find("collectible") != std::string::npos)
        {
            const bool isAttendance = (lowerPrefab == "attendance_pin");
            const std::string dedupeKey = ToLower(display);
            if (auto itPin = pinDedupeByName.find(dedupeKey); itPin != pinDedupeByName.end())
            {
                if (isAttendance)
                {
                    parsedPins[itPin->second] = {
                        curItem.defIndex, curItem.name, display,
                        false, false, false, true,
                        curItem.modelPlayer, imgKey, "pins", ParseRarity(rawRarity), 0
                    };
                }
            }
            else
            {
                pinDedupeByName[dedupeKey] = parsedPins.size();
                parsedPins.push_back({
                    curItem.defIndex, curItem.name, display,
                    false, false, false, true,
                    curItem.modelPlayer, imgKey, "pins", ParseRarity(rawRarity), 0
                });
            }
            return;
        }

        if (lowerName.rfind("weapon_", 0) == 0 && !IsIgnoredUtilityWeapon(lowerName) && curItem.defIndex < 500)
        {
            if (imgKey.empty())
                imgKey = "weapons/base_weapons/" + lowerName;
            parsedWeapons.push_back({
                curItem.defIndex, curItem.name, display,
                false, false, false, false,
                curItem.modelPlayer, imgKey, ClassifyWeaponGroup(lowerName), EconRarity::Common, teamMask
            });
        }
    };

    while (scanner.NextToken(tok, quoted))
    {
        if (!quoted && tok == "{")
        {
            const std::string secName = hasPendingKey ? ToLower(pendingKey) : "";
            hasPendingKey = false;
            stack.push_back(secName);

            if (stack.size() == 3 && stack[1] == "prefabs")
            {
                curPrefabName = secName;
                curPrefab = {};
            }
            else if (stack.size() == 3 && stack[1] == "items")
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
            if (stack.size() == 3 && stack[1] == "prefabs")
            {
                if (!curPrefabName.empty())
                    prefabs[curPrefabName] = curPrefab;
            }
            else if (stack.size() == 3 && stack[1] == "items")
            {
                commitItem();
            }
            else if (stack.size() == 3 && stack[1] == "paint_kits")
            {
                const std::string lowName = ToLower(curPaint.name);
                if (curPaint.id > 0 && !curPaint.name.empty() && lowName != "default" && lowName != "workshop_default")
                {
                    pendingPaints.push_back({
                        curPaint.id, curPaint.name, curPaint.tag, curPaint.rarity,
                        curPaint.wearMin, curPaint.wearMax, curPaint.useLegacyModel
                    });
                }
            }
            else if (stack.size() == 3 && stack[1] == "sticker_kits")
            {
                const std::string lowName = ToLower(curSticker.name);
                const std::string lowTag = ToLower(curSticker.tag);
                const std::string lowStickerMat = ToLower(NormalizeSlashes(curSticker.stickerMaterial));
                const std::string lowPatchMat = ToLower(NormalizeSlashes(curSticker.patchMaterial));
                if (curSticker.id > 0 && !curSticker.name.empty() && lowName != "default")
                {
                    const std::string disp = ResolveToken(curSticker.tag.empty() ? curSticker.name : curSticker.tag);
                    if (!lowPatchMat.empty() || lowName.rfind("patch_", 0) == 0)
                    {
                        parsedPatches.push_back({
                            curSticker.id, curSticker.name, disp,
                            ParseRarity(curSticker.rarity),
                            lowPatchMat.empty() ? ("patches/" + lowName) : ("patches/" + lowPatchMat)
                        });
                    }
                    else if (lowName.rfind("spray_", 0) == 0 ||
                             lowTag.find("spraykit") != std::string::npos ||
                             lowStickerMat.find("_graffiti") != std::string::npos)
                    {
                        if (!lowStickerMat.empty())
                        {
                            parsedGraffiti.push_back({
                                curSticker.id, curSticker.name, disp,
                                ParseRarity(curSticker.rarity),
                                "stickers/" + lowStickerMat
                            });
                        }
                    }
                    else if (!lowStickerMat.empty())
                    {
                        // Skip tournament-default "_1355_37" duplicate entries if any, keep real stickers
                        if (lowStickerMat.size() <= 8 || lowStickerMat.compare(lowStickerMat.size() - 8, 8, "_1355_37") != 0)
                        {
                            parsedStickers.push_back({
                                curSticker.id, curSticker.name, disp,
                                ParseRarity(curSticker.rarity),
                                "stickers/" + lowStickerMat
                            });
                        }
                    }
                }
            }
            else if (stack.size() == 3 && stack[1] == "keychain_definitions")
            {
                if (curCharm.id > 0 && !curCharm.name.empty())
                {
                    const std::string disp = ResolveToken(curCharm.locName.empty() ? curCharm.name : curCharm.locName);
                    const std::string img = NormalizeEconImageKey(curCharm.imageInventory);
                    if (!curCharm.baseName.empty())
                        charmBaseByIdName[ToLower(curCharm.name)] = ToLower(curCharm.baseName);
                    parsedCharms.push_back({
                        curCharm.id, curCharm.name, disp, ParseRarity(curCharm.rarity), img
                    });
                }
            }
            else if (stack.size() == 3 && stack[1] == "music_definitions")
            {
                if (curMusic.id > 0 && !curMusic.name.empty())
                {
                    const std::string disp = ResolveToken(curMusic.locName.empty() ? curMusic.name : curMusic.locName);
                    parsedMusic.push_back({
                        curMusic.id, curMusic.name, disp, NormalizeEconImageKey(curMusic.imageInventory)
                    });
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

            if (stack.size() == 3 && stack[1] == "prefabs")
            {
                if (k == "item_name") curPrefab.itemName = tok;
                else if (k == "prefab") curPrefab.prefab = tok;
                else if (k == "model_player") curPrefab.modelPlayer = tok;
                else if (k == "image_inventory") curPrefab.imageInventory = tok;
                else if (k == "item_rarity") curPrefab.rarity = tok;
            }
            else if (stack.size() == 3 && stack[1] == "items")
            {
                if (k == "name") curItem.name = tok;
                else if (k == "item_name") curItem.itemName = tok;
                else if (k == "prefab") curItem.prefab = tok;
                else if (k == "model_player") curItem.modelPlayer = tok;
                else if (k == "item_type_name") curItem.itemTypeName = tok;
                else if (k == "image_inventory") curItem.imageInventory = tok;
                else if (k == "item_rarity") curItem.rarity = tok;
                else if (k == "baseitem") curItem.baseItem = (tok == "1");
            }
            else if (stack.size() >= 4 && stack[1] == "items")
            {
                if (stack[3] == "used_by_classes")
                {
                    if (k == "terrorists") curItem.hasT = true;
                    else if (k == "counter-terrorists") curItem.hasCT = true;
                }
                else
                {
                    const std::string vNorm = ToLower(NormalizeSlashes(tok));
                    if (curItem.nestedAgentModel.empty() &&
                        vNorm.find(".vcd") == std::string::npos &&
                        vNorm.find(".png") == std::string::npos &&
                        vNorm.find(".vtex") == std::string::npos &&
                        vNorm.find(".vsnd") == std::string::npos &&
                        vNorm.find("econ/") == std::string::npos &&
                        vNorm.find("panorama/") == std::string::npos &&
                        (vNorm.find("agents/models/") != std::string::npos ||
                         vNorm.find("/tm_") != std::string::npos ||
                         vNorm.find("/ctm_") != std::string::npos ||
                         vNorm.rfind("tm_", 0) == 0 ||
                         vNorm.rfind("ctm_", 0) == 0 ||
                         vNorm.find("characters/models/") != std::string::npos))
                    {
                        curItem.nestedAgentModel = tok;
                    }
                }
            }
            else if (stack.size() == 3 && stack[1] == "paint_kits")
            {
                if (k == "name") curPaint.name = tok;
                else if (k == "description_tag") curPaint.tag = tok;
                else if (k == "rarity") curPaint.rarity = tok;
                else if (k == "wear_remap_min") TryParseFloat(tok, curPaint.wearMin);
                else if (k == "wear_remap_max") TryParseFloat(tok, curPaint.wearMax);
                else if (k == "use_legacy_model") curPaint.useLegacyModel = (tok == "1");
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
                else if (k == "sticker_material") curSticker.stickerMaterial = tok;
                else if (k == "patch_material") curSticker.patchMaterial = tok;
            }
            else if (stack.size() == 3 && stack[1] == "keychain_definitions")
            {
                if (k == "name") curCharm.name = tok;
                else if (k == "loc_name") curCharm.locName = tok;
                else if (k == "item_rarity") curCharm.rarity = tok;
                else if (k == "image_inventory") curCharm.imageInventory = tok;
                else if (k == "base") curCharm.baseName = tok;
            }
            else if (stack.size() == 3 && stack[1] == "music_definitions")
            {
                if (k == "name") curMusic.name = tok;
                else if (k == "loc_name") curMusic.locName = tok;
                else if (k == "image_inventory") curMusic.imageInventory = tok;
            }
            else if (stack.size() == 4 && stack[1] == "alternate_icons2" && stack[2] == "weapon_icons")
            {
                if (k == "icon_path")
                    iconPaths.push_back(tok);
            }
            else if ((stack.size() == 4 && stack[1] == "item_sets" && stack[3] == "items") ||
                     (stack.size() == 3 && (stack[1] == "client_loot_lists" || stack[1] == "loot_lists")))
            {
                if (!k.empty() && k.front() == '[')
                {
                    const auto rb = k.find(']');
                    if (rb != std::string::npos && rb > 1 && rb + 1 < k.size())
                    {
                        const std::string paintName = k.substr(1, rb - 1);
                        const std::string weaponName = k.substr(rb + 1);
                        itemPaintPairs.emplace_back(weaponName, paintName);
                        referencedPaintNames.insert(paintName);
                        if (stack.size() >= 3 && lootListRarityHints.find(paintName) == lootListRarityHints.end())
                        {
                            const std::string hint = InferRarityFromListName(stack[2]);
                            if (!hint.empty())
                                lootListRarityHints[paintName] = hint;
                        }
                    }
                }
            }
        }
    }

    // Two-pass paint_kits resolution: paint_kits_rarity appears AFTER paint_kits in items_game.txt.
    // Keep paintkits that have an explicit rarity (inline or paint_kits_rarity) OR are referenced
    // in item_sets / client_loot_lists. Skip unreleased/internal paintkits with neither.
    for (const auto& pp : pendingPaints)
    {
        const std::string lowName = ToLower(pp.name);
        auto itR = paintRarities.find(lowName);
        std::string rStr = !pp.inlineRarity.empty() ? pp.inlineRarity : (itR != paintRarities.end() ? itR->second : "");
        if (rStr.empty() && referencedPaintNames.count(lowName) > 0)
        {
            if (auto itH = lootListRarityHints.find(lowName); itH != lootListRarityHints.end())
                rStr = itH->second;
            else
                rStr = (pp.id >= 10000) ? "immortal" : "rare";
        }
        if (rStr.empty())
            continue;
        const std::string disp = FormatPaintDisplayName(pp.name, ResolveToken(pp.tag.empty() ? pp.name : pp.tag));
        parsedPaints.push_back({
            pp.id, pp.name, disp,
            ParseRarity(rStr), pp.wearMin, pp.wearMax, pp.useLegacyModel,
            {}, {}
        });
    }

    // Safety fallback if a minimal/custom items_game.txt omitted paint_kits_rarity altogether
    if (parsedPaints.empty() && !pendingPaints.empty())
    {
        for (const auto& pp : pendingPaints)
        {
            const std::string disp = FormatPaintDisplayName(pp.name, ResolveToken(pp.tag.empty() ? pp.name : pp.tag));
            parsedPaints.push_back({
                pp.id, pp.name, disp,
                pp.id >= 10000 ? EconRarity::Immortal : EconRarity::Rare,
                pp.wearMin, pp.wearMax, pp.useLegacyModel,
                {}, {}
            });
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

    // Resolve highlight charm artwork from base charm if missing
    if (!charmBaseByIdName.empty())
    {
        std::unordered_map<std::string, std::string> charmImgByName;
        for (const auto& c : m_charms)
        {
            if (!c.imageKey.empty())
                charmImgByName[ToLower(c.internalName)] = c.imageKey;
        }
        for (auto& c : m_charms)
        {
            if (c.imageKey.empty())
            {
                if (auto itB = charmBaseByIdName.find(ToLower(c.internalName)); itB != charmBaseByIdName.end())
                {
                    if (auto itImg = charmImgByName.find(itB->second); itImg != charmImgByName.end())
                        c.imageKey = itImg->second;
                }
            }
        }
    }

    // Sort catalogs nicely (rarity desc, then name asc)
    auto sortWeaponsByName = [](std::vector<CatalogWeaponDef>& list) {
        std::sort(list.begin(), list.end(), [](const CatalogWeaponDef& a, const CatalogWeaponDef& b) {
            return a.displayName < b.displayName;
        });
    };
    sortWeaponsByName(m_weapons);
    sortWeaponsByName(m_knives);
    sortWeaponsByName(m_gloves);

    std::sort(m_agents.begin(), m_agents.end(), [](const CatalogWeaponDef& a, const CatalogWeaponDef& b) {
        if (a.rarity != b.rarity) return static_cast<int>(a.rarity) > static_cast<int>(b.rarity);
        return a.displayName < b.displayName;
    });
    std::sort(m_paintKits.begin(), m_paintKits.end(), [](const CatalogPaintKit& a, const CatalogPaintKit& b) {
        if (a.rarity != b.rarity) return static_cast<int>(a.rarity) > static_cast<int>(b.rarity);
        return a.displayName < b.displayName;
    });
    std::sort(m_stickers.begin(), m_stickers.end(), [](const CatalogSticker& a, const CatalogSticker& b) {
        if (a.rarity != b.rarity) return static_cast<int>(a.rarity) > static_cast<int>(b.rarity);
        return a.displayName < b.displayName;
    });
    std::sort(m_charms.begin(), m_charms.end(), [](const CatalogCharm& a, const CatalogCharm& b) {
        if (a.rarity != b.rarity) return static_cast<int>(a.rarity) > static_cast<int>(b.rarity);
        return a.displayName < b.displayName;
    });

    RebuildLookups();

    // 1. Link weapon/knife/glove <-> paintkit compatibility from item_sets, client_loot_lists & loot_lists.
    //    This is the authoritative source in CS2 items_game.txt (works even on dedicated servers
    //    that do not ship client panorama/images/econ/default_generated VPK textures).
    if (!itemPaintPairs.empty() && !m_paintKits.empty() && !m_defByDesignerName.empty())
    {
        std::unordered_map<std::string, std::vector<size_t>> paintsByInternal;
        paintsByInternal.reserve(m_paintKits.size());
        for (size_t i = 0; i < m_paintKits.size(); ++i)
            paintsByInternal[ToLower(m_paintKits[i].internalName)].push_back(i);

        for (const auto& [wName, pName] : itemPaintPairs)
        {
            auto itW = m_defByDesignerName.find(wName);
            if (itW == m_defByDesignerName.end())
                continue;
            auto itP = paintsByInternal.find(pName);
            if (itP == paintsByInternal.end())
                continue;

            const uint16_t defIdx = itW->second;
            const auto* wDef = FindWeaponByDefIndex(defIdx);
            const bool isGlove = wDef && wDef->isGlove;
            const std::string iconKey = "default_generated/" + wName + "_" + pName + "_light";

            for (size_t idx : itP->second)
            {
                auto& pk = m_paintKits[idx];
                if (isGlove && pk.id < 10000)
                    continue;
                if (!isGlove && pk.id >= 10000)
                    continue;
                if (std::find(pk.compatibleWeapons.begin(), pk.compatibleWeapons.end(), defIdx) == pk.compatibleWeapons.end())
                    pk.compatibleWeapons.push_back(defIdx);
                if (pk.iconKeyByWeapon.find(defIdx) == pk.iconKeyByWeapon.end())
                    pk.iconKeyByWeapon[defIdx] = iconKey;
            }
        }
    }

    // 2. Also link paintkits & icon keys from alternate_icons2 (longest designer name first!)
    if (!iconPaths.empty())
    {
        IndexDefaultGeneratedIcons(iconPaths);
    }

    return true;
}

void EconCatalog::IndexDefaultGeneratedIcons(const std::vector<std::string>& relPaths)
{
    if (relPaths.empty() || m_paintKits.empty() || m_defByDesignerName.empty())
        return;

    std::vector<std::pair<std::string, uint16_t>> sortedDesigners(m_defByDesignerName.begin(), m_defByDesignerName.end());
    std::sort(sortedDesigners.begin(), sortedDesigners.end(), [](const auto& a, const auto& b) {
        return a.first.size() > b.first.size();
    });

    std::unordered_map<std::string, std::vector<size_t>> paintsByInternal;
    for (size_t i = 0; i < m_paintKits.size(); ++i)
        paintsByInternal[ToLower(m_paintKits[i].internalName)].push_back(i);

    for (const auto& iconPath : relPaths)
    {
        const std::string low = ToLower(NormalizeSlashes(iconPath));
        const auto slashPos = low.find_last_of('/');
        std::string base = (slashPos == std::string::npos) ? low : low.substr(slashPos + 1);

        // Strip compiled or source image extensions if present from VPK scan
        for (const char* ext : { "_png.vtex_c", "_png.vtex", ".vtex_c", ".vtex", ".png" })
        {
            const std::string_view sv(ext);
            if (base.size() > sv.size() && base.compare(base.size() - sv.size(), sv.size(), sv) == 0)
            {
                base.resize(base.size() - sv.size());
                break;
            }
        }

        for (const char* suffix : { "_light", "_medium", "_heavy" })
        {
            const std::string_view suf(suffix);
            if (base.size() > suf.size() && base.compare(base.size() - suf.size(), suf.size(), suf) == 0)
            {
                base.resize(base.size() - suf.size());
                break;
            }
        }

        for (const auto& [wName, defIdx] : sortedDesigners)
        {
            if (base.size() > wName.size() + 1 && base.compare(0, wName.size(), wName) == 0 && base[wName.size()] == '_')
            {
                const std::string rest = base.substr(wName.size() + 1);
                if (auto itP = paintsByInternal.find(rest); itP != paintsByInternal.end())
                {
                    const auto* wDef = FindWeaponByDefIndex(defIdx);
                    const bool isGlove = wDef && wDef->isGlove;
                    for (size_t idx : itP->second)
                    {
                        auto& pk = m_paintKits[idx];
                        if (isGlove && pk.id < 10000)
                            continue;
                        if (!isGlove && pk.id >= 10000)
                            continue;
                        if (std::find(pk.compatibleWeapons.begin(), pk.compatibleWeapons.end(), defIdx) == pk.compatibleWeapons.end())
                            pk.compatibleWeapons.push_back(defIdx);
                        if (pk.iconKeyByWeapon.find(defIdx) == pk.iconKeyByWeapon.end())
                            pk.iconKeyByWeapon[defIdx] = "default_generated/" + wName + "_" + rest + "_light";
                    }
                }
                break;
            }
        }
    }
}

bool EconCatalog::LoadWithReader(const FileReaderFn& reader,
                                 std::string_view itemsGameRelPath,
                                 std::string_view localizeDirRelPath,
                                 const std::vector<std::string>& languages,
                                 const std::vector<CustomWorkshopModel>& workshopModels)
{
    LoadBuiltinDefaults();
    SetWorkshopModels(workshopModels);

    if (!reader)
        return false;

    for (const auto& lang : languages)
    {
        std::string locRel = std::string(localizeDirRelPath);
        if (!locRel.empty() && locRel.back() != '/' && locRel.back() != '\\')
            locRel.push_back('/');
        locRel += "csgo_" + ToLower(lang) + ".txt";

        std::string bytes;
        if (reader(locRel, bytes) && !bytes.empty())
            ParseLocalizationText(DecodeFileBytesToUtf8(bytes), lang);
    }

    std::string itemsBytes;
    if (reader(itemsGameRelPath, itemsBytes) && !itemsBytes.empty())
        return ParseItemsGameText(DecodeFileBytesToUtf8(itemsBytes));

    return false;
}

bool EconCatalog::LoadFromDisk(std::string_view gameDir,
                               std::string_view itemsGameRelPath,
                               std::string_view localizeDirRelPath,
                               const std::vector<std::string>& languages,
                               const std::vector<CustomWorkshopModel>& workshopModels)
{
    if (gameDir.empty())
    {
        LoadBuiltinDefaults();
        SetWorkshopModels(workshopModels);
        return false;
    }

    const fs::path base(gameDir);
    auto diskReader = [&base](std::string_view relPath, std::string& outBytes) -> bool {
        const fs::path full = base / std::string(relPath);
        if (!fs::exists(full))
            return false;
        outBytes = ReadDiskFile(full);
        return !outBytes.empty();
    };

    return LoadWithReader(diskReader, itemsGameRelPath, localizeDirRelPath, languages, workshopModels);
}

void EconCatalog::SetWorkshopModels(std::vector<CustomWorkshopModel> models)
{
    m_workshopModels = std::move(models);
    RebuildLookups();
}

void EconCatalog::ResolveModelPathsWithFs(const std::function<bool(std::string_view)>& fileExists)
{
    if (!fileExists)
        return;

    auto existsModel = [&](const std::string& path) {
        return fileExists(path + "_c") || fileExists(path);
    };

    for (auto& a : m_agents)
    {
        if (a.modelPath.empty() || existsModel(a.modelPath))
            continue;

        std::string alt;
        if (a.modelPath.rfind("agents/models/", 0) == 0)
            alt = "characters/models/" + a.modelPath.substr(14);
        else if (a.modelPath.rfind("characters/models/", 0) == 0)
            alt = "agents/models/" + a.modelPath.substr(18);

        if (!alt.empty() && existsModel(alt))
            a.modelPath = std::move(alt);
    }

    RebuildLookups();
}

void EconCatalog::RebuildLookups()
{
    m_weaponByDef.clear();
    m_agentByDef.clear();
    m_agentByModel.clear();
    m_defByDesignerName.clear();
    m_paintById.clear();
    m_stickerById.clear();
    m_charmById.clear();
    m_patchById.clear();
    m_musicById.clear();
    m_workshopById.clear();

    for (size_t i = 0; i < m_weapons.size(); ++i)
    {
        m_weaponByDef[m_weapons[i].defIndex] = i;
        m_defByDesignerName[ToLower(m_weapons[i].designerName)] = m_weapons[i].defIndex;
    }
    for (size_t i = 0; i < m_knives.size(); ++i)
        m_defByDesignerName[ToLower(m_knives[i].designerName)] = m_knives[i].defIndex;
    for (size_t i = 0; i < m_gloves.size(); ++i)
        m_defByDesignerName[ToLower(m_gloves[i].designerName)] = m_gloves[i].defIndex;
    for (size_t i = 0; i < m_agents.size(); ++i)
    {
        m_agentByDef[m_agents[i].defIndex] = i;
        if (!m_agents[i].modelPath.empty())
            m_agentByModel[ToLower(m_agents[i].modelPath)] = i;
    }
    for (size_t i = 0; i < m_paintKits.size(); ++i)
        m_paintById[m_paintKits[i].id] = i;
    for (size_t i = 0; i < m_stickers.size(); ++i)
        m_stickerById[m_stickers[i].id] = i;
    for (size_t i = 0; i < m_charms.size(); ++i)
        m_charmById[m_charms[i].id] = i;
    for (size_t i = 0; i < m_patches.size(); ++i)
        m_patchById[m_patches[i].id] = i;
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

const CatalogWeaponDef* EconCatalog::FindAgentByModel(std::string_view modelPath) const
{
    auto it = m_agentByModel.find(ToLower(NormalizeSlashes(modelPath)));
    return it != m_agentByModel.end() ? &m_agents[it->second] : nullptr;
}

const CatalogWeaponDef* EconCatalog::FindAgentByDefIndex(uint16_t defIndex) const
{
    auto it = m_agentByDef.find(defIndex);
    return it != m_agentByDef.end() ? &m_agents[it->second] : nullptr;
}

const CatalogWeaponDef* EconCatalog::FindPinByDefIndex(uint16_t defIndex) const
{
    for (const auto& p : m_pins)
    {
        if (p.defIndex == defIndex)
            return &p;
    }
    return nullptr;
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

const CatalogPatch* EconCatalog::FindPatch(uint32_t id) const
{
    auto it = m_patchById.find(id);
    return it != m_patchById.end() ? &m_patches[it->second] : nullptr;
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

std::vector<const CatalogPaintKit*> EconCatalog::GetPaintsForWeapon(uint16_t defIndex, bool includeAllFallback) const
{
    std::vector<const CatalogPaintKit*> exact;
    for (const auto& pk : m_paintKits)
    {
        if (std::find(pk.compatibleWeapons.begin(), pk.compatibleWeapons.end(), defIndex) != pk.compatibleWeapons.end())
            exact.push_back(&pk);
    }
    if (!exact.empty() || !includeAllFallback)
        return exact;

    return GetAllPaintsForWeapon(defIndex);
}

std::vector<const CatalogPaintKit*> EconCatalog::GetAllPaintsForWeapon(uint16_t defIndex) const
{
    const auto* w = FindWeaponByDefIndex(defIndex);
    const bool isGlove = w && w->isGlove;

    std::vector<const CatalogPaintKit*> all;
    all.reserve(m_paintKits.size());
    for (const auto& pk : m_paintKits)
    {
        if (isGlove && pk.id < 10000)
            continue;
        if (!isGlove && pk.id >= 10000)
            continue;
        all.push_back(&pk);
    }
    return all;
}

bool EconCatalog::IsPaintCompatibleWithWeapon(uint16_t defIndex, int32_t paintKit) const
{
    if (paintKit <= 0)
        return true;
    const auto* pk = FindPaintKit(paintKit);
    if (!pk)
        return false;
    return std::find(pk->compatibleWeapons.begin(), pk->compatibleWeapons.end(), defIndex) != pk->compatibleWeapons.end();
}

bool EconCatalog::HasAnyPaintCompatibility() const
{
    for (const auto& pk : m_paintKits)
    {
        if (!pk.compatibleWeapons.empty())
            return true;
    }
    return false;
}

size_t EconCatalog::CountCompatiblePaintLinks() const
{
    size_t total = 0;
    for (const auto& pk : m_paintKits)
        total += pk.compatibleWeapons.size();
    return total;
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

std::vector<std::string> EconCatalog::GetAllPrecacheModelPaths() const
{
    std::vector<std::string> paths;
    std::unordered_set<std::string> seen;
    paths.reserve(m_agents.size() + m_workshopModels.size());

    auto pushUnique = [&](const std::string& p) {
        if (p.empty()) return;
        const std::string low = ToLower(NormalizeSlashes(p));
        if (seen.insert(low).second)
            paths.push_back(low);
    };

    for (const auto& a : m_agents)
        pushUnique(a.modelPath);
    for (const auto& m : m_workshopModels)
        pushUnique(m.modelPath);

    return paths;
}

std::string EconCatalog::GetBaseWeaponIconClass(uint16_t defIndex) const
{
    const auto* w = FindWeaponByDefIndex(defIndex);
    if (!w) return {};
    if (!w->imageKey.empty())
        return ComputeEconCssClass(w->imageKey);
    if (w->isGlove)
    {
        const auto paints = GetPaintsForWeapon(defIndex, false);
        for (const auto* pk : paints)
        {
            if (auto it = pk->iconKeyByWeapon.find(defIndex); it != pk->iconKeyByWeapon.end())
                return ComputeEconCssClass(it->second);
        }
        return ComputeEconCssClass("weapons/base_weapons/ct_gloves");
    }
    if (!w->designerName.empty())
        return ComputeEconCssClass("weapons/base_weapons/" + ToLower(w->designerName));
    return {};
}

std::string EconCatalog::GetWeaponSkinIconClass(uint16_t defIndex, int32_t paintKit, bool allowSyntheticFallback) const
{
    if (paintKit <= 0)
        return GetBaseWeaponIconClass(defIndex);
    const auto* pk = FindPaintKit(paintKit);
    if (pk)
    {
        if (auto it = pk->iconKeyByWeapon.find(defIndex); it != pk->iconKeyByWeapon.end())
            return ComputeEconCssClass(it->second);

        // For cross-weapon/unmatched combinations (e.g. Karambit | Asiimov in Full Catalog mode),
        // prefer an existing official CS2 render for that paintkit so the card displays the skin's
        // real artwork from econ_thumbs.vcss_c rather than a blank missing-class image.
        for (uint16_t compatDef : pk->compatibleWeapons)
        {
            if (auto it = pk->iconKeyByWeapon.find(compatDef); it != pk->iconKeyByWeapon.end())
                return ComputeEconCssClass(it->second);
        }
        if (!pk->iconKeyByWeapon.empty())
        {
            uint16_t bestDef = 0xFFFF;
            const std::string* bestKey = nullptr;
            for (const auto& [d, k] : pk->iconKeyByWeapon)
            {
                if (!bestKey || d < bestDef)
                {
                    bestDef = d;
                    bestKey = &k;
                }
            }
            if (bestKey)
                return ComputeEconCssClass(*bestKey);
        }

        if (allowSyntheticFallback)
        {
            if (const auto* w = FindWeaponByDefIndex(defIndex); w && !w->designerName.empty())
                return ComputeEconCssClass("default_generated/" + ToLower(w->designerName) + "_" + ToLower(pk->internalName) + "_light");
        }
    }
    return GetBaseWeaponIconClass(defIndex);
}

} // namespace s2m_weaponskins
