#include "config_manager.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>

#include <algorithm>
#include <cctype>
#include <filesystem>

SOURCE2MOD_GLOBALVARS();

namespace fs = std::filesystem;

namespace s2m_weaponskins
{

namespace
{

std::string ToLowerAscii(std::string_view s)
{
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return out;
}

std::string NormalizeLayoutName(std::string raw)
{
    std::replace(raw.begin(), raw.end(), '\\', '/');
    while (!raw.empty() && raw.front() == '/')
        raw.erase(raw.begin());

    const std::string lower = ToLowerAscii(raw);
    if (lower.rfind("panorama/layout/custom_game/", 0) == 0)
        raw.erase(0, 28);
    else if (lower.rfind("custom_game/", 0) == 0)
        raw.erase(0, 12);

    const std::string lowerAfterPrefix = ToLowerAscii(raw);
    if (lowerAfterPrefix.size() > 7 && lowerAfterPrefix.compare(lowerAfterPrefix.size() - 7, 7, ".vxml_c") == 0)
        raw.resize(raw.size() - 7);
    else if (lowerAfterPrefix.size() > 5 && lowerAfterPrefix.compare(lowerAfterPrefix.size() - 5, 5, ".vxml") == 0)
        raw.resize(raw.size() - 5);

    while (!raw.empty() && raw.back() == '/')
        raw.pop_back();
    return raw;
}

} // namespace

bool ConfigManager::EnsureConfigDir(std::string& outDir) const
{
    if (!g_pSource2ModPaths)
        return false;

    const char* pCfg = PLUGIN_CONFIG_DIR();
    if (!pCfg || !*pCfg)
    {
        const char* pRoot = SOURCE2MOD_CONFIGS_DIR();
        if (!pRoot) return false;
        outDir = (fs::path(pRoot) / "s2m_weaponskins").string();
    }
    else
    {
        outDir = pCfg;
    }

    std::error_code ec;
    fs::create_directories(outDir, ec);
    return !ec;
}

bool ConfigManager::LoadAll()
{
    std::string dir;
    if (!EnsureConfigDir(dir))
    {
        SOURCE2MOD_LOG("HATA: Config dizini olusturulamadi (g_pSource2ModPaths=%p); varsayilan ayarlar kullaniliyor.\n",
                       static_cast<void*>(g_pSource2ModPaths));
        return false;
    }

    LoadMainConfig(dir);
    LoadRules(dir);
    LoadCustomModels(dir);
    SOURCE2MOD_LOG("Config yuklendi (%s): default_ui_mode=%s, layout='%s', rules=%zu, custom_models=%zu.\n",
                   dir.c_str(),
                   (m_config.studio.defaultUiMode == UiMode::Html) ? "html" : "panorama",
                   m_config.studio.layoutName.c_str(),
                   m_rules.size(),
                   m_customModels.size());
    return true;
}

void ConfigManager::LoadMainConfig(const std::string& dir)
{
    if (!g_pSource2ModFiles || !g_pSource2ModJSON)
    {
        SOURCE2MOD_LOG("UYARI: config.json okunamadi (Files=%p, JSON=%p); varsayilan ayarlar kullaniliyor.\n",
                       static_cast<void*>(g_pSource2ModFiles), static_cast<void*>(g_pSource2ModJSON));
        return;
    }

    const std::string path = (fs::path(dir) / "config.json").string();
    std::string contents;
    if (!g_pSource2ModFiles->ReadFile(path.c_str(), contents))
    {
        SOURCE2MOD_LOG("UYARI: '%s' bulunamadi/okunamadi; varsayilan ayarlar kullaniliyor (default_ui_mode=%s).\n",
                       path.c_str(), (m_config.studio.defaultUiMode == UiMode::Html) ? "html" : "panorama");
        return;
    }

    ISource2ModJSONDocument* doc = g_pSource2ModJSON->Parse(contents.c_str(), static_cast<int>(contents.size()));
    if (!doc)
    {
        SOURCE2MOD_LOG("HATA: '%s' JSON ayristirilamadi (doc=null); varsayilan ayarlar kullaniliyor.\n", path.c_str());
        return;
    }

    if (!doc->IsValid() || !doc->Root() || !doc->Root()->IsObject())
    {
        SOURCE2MOD_LOG("HATA: '%s' gecersiz JSON kok nesnesi; varsayilan ayarlar kullaniliyor.\n", path.c_str());
        doc->Release();
        return;
    }

    if (doc->IsValid() && doc->Root() && doc->Root()->IsObject())
    {
        const auto* root = doc->Root();

        if (const auto* st = root->Get("storage"); st && st->IsObject())
        {
            m_config.storage.driver = st->GetString("driver", m_config.storage.driver.c_str());
            m_config.storage.namedConnection = st->GetString("named_connection", "");
            m_config.storage.host = st->GetString("host", m_config.storage.host.c_str());
            m_config.storage.user = st->GetString("user", m_config.storage.user.c_str());
            m_config.storage.password = st->GetString("password", "");
            if (m_config.storage.password.empty())
                m_config.storage.password = st->GetString("pass", "");
            m_config.storage.database = st->GetString("database", m_config.storage.database.c_str());
            m_config.storage.port = st->GetInt("port", m_config.storage.port);
            m_config.storage.timeout = st->GetInt("timeout", m_config.storage.timeout);
        }

        const auto* armoryObj = root->Get("armory");
        const auto* studio = (armoryObj && armoryObj->IsObject()) ? armoryObj : root->Get("studio");
        if (studio && studio->IsObject())
        {
            const std::string rawLayout = studio->GetString("layout", m_config.studio.layoutName.c_str());
            m_config.studio.layoutName = NormalizeLayoutName(rawLayout);
            if (rawLayout != m_config.studio.layoutName)
            {
                SOURCE2MOD_LOG("config.json: layout yolu normalize edildi: '%s' -> '%s'.\n",
                               rawLayout.c_str(), m_config.studio.layoutName.c_str());
            }
            // v2 configs still point at the removed 3D studio layout; the new
            // C++ drives armory_root, so the old layout would stay invisible.
            if (m_config.studio.layoutName.empty() || m_config.studio.layoutName == "s2m_weaponskins/studio")
            {
                SOURCE2MOD_LOG("config.json: eski layout '%s' -> 's2m_weaponskins/armory' olarak guncellendi.\n",
                               m_config.studio.layoutName.c_str());
                m_config.studio.layoutName = "s2m_weaponskins/armory";
            }
            m_config.studio.smartCloseOnDamage = studio->GetBool("smart_close_on_damage", m_config.studio.smartCloseOnDamage);
            m_config.studio.freezeWhileOpen = studio->GetBool("freeze_while_open", m_config.studio.freezeWhileOpen);
            const std::string uiStr = ToLowerAscii(studio->GetString("default_ui_mode", "panorama"));
            m_config.studio.defaultUiMode = (uiStr == "html") ? UiMode::Html : UiMode::Panorama;
        }

        if (const auto* langs = root->Get("econ_languages"); langs && langs->IsArray() && langs->Count() > 0)
        {
            m_config.econLanguages.clear();
            for (int i = 0; i < langs->Count(); ++i)
            {
                const char* s = langs->At(i)->AsString("");
                if (s && *s) m_config.econLanguages.emplace_back(ToLowerAscii(s));
            }
        }

        if (const char* ig = root->GetString("items_game_path", ""); ig && *ig)
            m_config.itemsGamePath = ig;
        if (const char* loc = root->GetString("items_localize_dir", ""); loc && *loc)
            m_config.itemsLocalizeDir = loc;
        m_config.allowUnmatchedPaints = root->GetBool("allow_unmatched_paints", m_config.allowUnmatchedPaints);
        m_config.autoSaveIntervalSec = root->GetFloat("auto_save_interval_sec", m_config.autoSaveIntervalSec);

        if (const auto* perms = root->Get("permissions"); perms && perms->IsObject())
        {
            for (int i = 0; i < perms->Count(); ++i)
            {
                const char* key = perms->KeyAt(i);
                if (!key) continue;
                const SkinCategory cat = ParseCategoryName(key);
                if (cat != SkinCategory::Count)
                    m_config.categoryPermissions[static_cast<size_t>(cat)] = perms->GetString(key, "");
            }
        }
    }

    doc->Release();
}

void ConfigManager::LoadRules(const std::string& dir)
{
    if (!g_pSource2ModFiles || !g_pSource2ModJSON)
        return;

    m_rules.clear();
    const std::string path = (fs::path(dir) / "rules.json").string();
    std::string contents;
    if (!g_pSource2ModFiles->ReadFile(path.c_str(), contents))
        return;

    ISource2ModJSONDocument* doc = g_pSource2ModJSON->Parse(contents.c_str(), static_cast<int>(contents.size()));
    if (!doc)
    {
        SOURCE2MOD_LOG("UYARI: '%s' JSON ayristirilamadi.\n", path.c_str());
        return;
    }
    if (!doc->IsValid() || !doc->Root())
    {
        SOURCE2MOD_LOG("UYARI: '%s' gecersiz JSON icerigi.\n", path.c_str());
        doc->Release();
        return;
    }

    if (doc->IsValid() && doc->Root())
    {
        const auto* arr = doc->Root()->IsObject() ? doc->Root()->Get("rules") : doc->Root();
        if (arr && arr->IsArray())
        {
            for (int i = 0; i < arr->Count(); ++i)
            {
                const auto* node = arr->At(i);
                if (!node || !node->IsObject()) continue;
                MapRule rule;
                rule.pattern = node->GetString("map", "");
                if (rule.pattern.empty()) continue;
                rule.allowCustomModels = node->GetBool("allow_custom_models", true);

                if (const auto* dis = node->Get("disabled_categories"); dis && dis->IsArray())
                {
                    for (int j = 0; j < dis->Count(); ++j)
                    {
                        const SkinCategory cat = ParseCategoryName(dis->At(j)->AsString(""));
                        if (cat != SkinCategory::Count)
                            rule.disabledCategories.push_back(cat);
                    }
                }
                m_rules.push_back(std::move(rule));
            }
        }
    }

    doc->Release();
}

void ConfigManager::LoadCustomModels(const std::string& dir)
{
    if (!g_pSource2ModFiles || !g_pSource2ModJSON)
        return;

    m_customModels.clear();
    const std::string path = (fs::path(dir) / "custom_models.json").string();
    std::string contents;
    if (!g_pSource2ModFiles->ReadFile(path.c_str(), contents))
        return;

    ISource2ModJSONDocument* doc = g_pSource2ModJSON->Parse(contents.c_str(), static_cast<int>(contents.size()));
    if (!doc)
    {
        SOURCE2MOD_LOG("UYARI: '%s' JSON ayristirilamadi.\n", path.c_str());
        return;
    }
    if (!doc->IsValid() || !doc->Root())
    {
        SOURCE2MOD_LOG("UYARI: '%s' gecersiz JSON icerigi.\n", path.c_str());
        doc->Release();
        return;
    }

    if (doc->IsValid() && doc->Root())
    {
        const auto* arr = doc->Root()->IsObject() ? doc->Root()->Get("models") : doc->Root();
        if (arr && arr->IsArray())
        {
            for (int i = 0; i < arr->Count(); ++i)
            {
                const auto* node = arr->At(i);
                if (!node || !node->IsObject()) continue;
                CustomWorkshopModel m;
                m.id = node->GetString("id", "");
                m.displayName = node->GetString("name", m.id.c_str());
                m.modelPath = node->GetString("model", "");
                if (m.id.empty() || m.modelPath.empty()) continue;
                m.category = ParseCategoryName(node->GetString("category", "knives"));
                if (m.category == SkinCategory::Count) m.category = SkinCategory::Knives;
                m.targetDefIndex = static_cast<uint16_t>(node->GetInt("def_index", 0));
                const std::string teamStr = ToLowerAscii(node->GetString("team", "both"));
                m.team = (teamStr == "t") ? kTeamT : (teamStr == "ct" ? kTeamCT : kTeamBoth);
                m.permission = node->GetString("permission", "");
                m_customModels.push_back(std::move(m));
            }
        }
    }

    doc->Release();
}

bool ConfigManager::HasCategoryPermission(CCSPlayerController* player, SkinCategory category) const
{
    if (!player || !g_pSource2ModPermissions)
        return true;

    const auto& perm = m_config.categoryPermissions[static_cast<size_t>(category)];
    if (perm.empty())
        return true;

    return g_pSource2ModPermissions->CheckAccess(player->GetPlayerSlot(), CategoryToString(category), perm.c_str());
}

bool ConfigManager::HasCustomModelPermission(CCSPlayerController* player, const CustomWorkshopModel& model) const
{
    if (!HasCategoryPermission(player, SkinCategory::WorkshopModels))
        return false;
    if (!player || !g_pSource2ModPermissions || model.permission.empty())
        return true;
    return g_pSource2ModPermissions->PlayerHasPermission(player->GetPlayerSlot(), model.permission.c_str());
}

std::string NormalizeLayoutName(std::string raw)
{
    std::replace(raw.begin(), raw.end(), '\\', '/');
    while (!raw.empty() && raw.front() == '/')
        raw.erase(raw.begin());

    const std::string lower = ToLowerAscii(raw);
    if (lower.rfind("panorama/layout/custom_game/", 0) == 0)
        raw.erase(0, 28);
    else if (lower.rfind("custom_game/", 0) == 0)
        raw.erase(0, 12);

    const std::string lowerAfterPrefix = ToLowerAscii(raw);
    if (lowerAfterPrefix.size() > 7 && lowerAfterPrefix.compare(lowerAfterPrefix.size() - 7, 7, ".vxml_c") == 0)
        raw.resize(raw.size() - 7);
    else if (lowerAfterPrefix.size() > 5 && lowerAfterPrefix.compare(lowerAfterPrefix.size() - 5, 5, ".vxml") == 0)
        raw.resize(raw.size() - 5);

    while (!raw.empty() && raw.back() == '/')
        raw.pop_back();
    return raw;
}

} // namespace s2m_weaponskins
