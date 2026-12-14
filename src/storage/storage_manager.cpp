#include "storage_manager.h"

#include <source2mod/ISource2ModApi.h>
#include <source2mod/ISource2ModPlugin.h>

#include <cstdio>
#include <ctime>

SOURCE2MOD_GLOBALVARS();

namespace s2m_weaponskins
{

bool StorageManager::Initialize(const StorageConfig& cfg)
{
    if (!g_pSource2ModSQL)
        return false;

    Source2ModSQLConnectionInfo info{};
    if (!cfg.namedConnection.empty() && g_pSource2ModSQL->GetNamedConnection(cfg.namedConnection.c_str(), info))
    {
        m_driver = info.driver;
    }
    else
    {
        m_driver = (cfg.driver == "mysql" || cfg.driver == "MySQL")
                       ? SOURCE2MOD_SQL_DRIVER_MYSQL
                       : SOURCE2MOD_SQL_DRIVER_SQLITE;
        info.driver = m_driver;
        info.host = cfg.host.c_str();
        info.user = cfg.user.c_str();
        info.pass = cfg.password.c_str();
        info.database = cfg.database.c_str();
        info.port = cfg.port;
        info.timeout = cfg.timeout;
    }

    m_conn = g_pSource2ModSQL->CreateConnection(info);
    if (!m_conn)
        return false;

    m_conn->Connect([this](bool ok) {
        m_connected = ok;
        if (!ok)
        {
            SOURCE2MOD_LOG("Veritabani baglantisi basarisiz!\n");
            return;
        }
        SOURCE2MOD_LOG("Veritabani baglantisi kuruldu (%s).\n", IsMySQL() ? "MySQL" : "SQLite");
        CreateSchema();
    });

    return true;
}

void StorageManager::Shutdown()
{
    SaveAllDirty();
    if (m_conn)
    {
        m_conn->Destroy();
        m_conn = nullptr;
    }
    m_connected = false;
    m_states.clear();
}

void StorageManager::ExecRaw(const std::string& sql, Source2ModSQLQueryCallbackFunc cb)
{
    if (!m_conn || !m_connected)
        return;
    m_conn->Query(const_cast<char*>(sql.c_str()), std::move(cb));
}

std::string StorageManager::EscapeStr(const std::string& s)
{
    if (!m_conn)
        return s;
    return m_conn->Escape(s.c_str());
}

void StorageManager::CreateSchema()
{
    Source2ModSQLTransaction txn;
    const char* autoInc = IsMySQL() ? "BIGINT AUTO_INCREMENT" : "INTEGER PRIMARY KEY AUTOINCREMENT";
    const char* profilePk = IsMySQL() ? ", PRIMARY KEY (id)" : "";

    txn.queries.push_back(
        "CREATE TABLE IF NOT EXISTS s2m_skins_players ("
        "steamid64 BIGINT PRIMARY KEY, "
        "active_profile_slot INT NOT NULL DEFAULT 1, "
        "hide_other_agents INT NOT NULL DEFAULT 0, "
        "shuffle_enabled INT NOT NULL DEFAULT 0, "
        "ui_mode VARCHAR(16) NOT NULL DEFAULT 'panorama', "
        "updated_at BIGINT NOT NULL DEFAULT 0);"
    );

    txn.queries.push_back(
        std::string("CREATE TABLE IF NOT EXISTS s2m_skins_profiles ("
        "id ") + autoInc + ", "
        "steamid64 BIGINT NOT NULL, "
        "slot_index INT NOT NULL, "
        "name VARCHAR(64) NOT NULL, "
        "share_code VARCHAR(128) NOT NULL DEFAULT '', "
        "created_at BIGINT NOT NULL DEFAULT 0" + profilePk + ", "
        "UNIQUE (steamid64, slot_index));"
    );

    txn.queries.push_back(
        "CREATE TABLE IF NOT EXISTS s2m_skins_weapons ("
        "profile_id BIGINT NOT NULL, "
        "team INT NOT NULL, "
        "def_index INT NOT NULL, "
        "paint_kit INT NOT NULL DEFAULT 0, "
        "seed INT NOT NULL DEFAULT 0, "
        "wear DOUBLE NOT NULL DEFAULT 0.001, "
        "stattrak_enabled INT NOT NULL DEFAULT 0, "
        "stattrak_kills INT NOT NULL DEFAULT 0, "
        "nametag VARCHAR(64) NOT NULL DEFAULT '', "
        "stickers_json TEXT NOT NULL, "
        "charm_json TEXT NOT NULL, "
        "custom_model_id VARCHAR(64) NOT NULL DEFAULT '', "
        "PRIMARY KEY (profile_id, team, def_index));"
    );

    txn.queries.push_back(
        "CREATE TABLE IF NOT EXISTS s2m_skins_loadout_extras ("
        "profile_id BIGINT NOT NULL, "
        "team INT NOT NULL, "
        "knife_def INT NOT NULL DEFAULT 0, "
        "knife_paint INT NOT NULL DEFAULT 0, "
        "knife_seed INT NOT NULL DEFAULT 0, "
        "knife_wear DOUBLE NOT NULL DEFAULT 0.001, "
        "knife_stattrak INT NOT NULL DEFAULT 0, "
        "knife_stattrak_kills INT NOT NULL DEFAULT 0, "
        "knife_nametag VARCHAR(64) NOT NULL DEFAULT '', "
        "glove_def INT NOT NULL DEFAULT 0, "
        "glove_paint INT NOT NULL DEFAULT 0, "
        "glove_seed INT NOT NULL DEFAULT 0, "
        "glove_wear DOUBLE NOT NULL DEFAULT 0.001, "
        "agent_model VARCHAR(192) NOT NULL DEFAULT '', "
        "patches_json TEXT NOT NULL, "
        "music_kit INT NOT NULL DEFAULT 0, "
        "pin_id INT NOT NULL DEFAULT 0, "
        "graffiti_id INT NOT NULL DEFAULT 0, "
        "graffiti_tint INT NOT NULL DEFAULT 0, "
        "custom_knife_id VARCHAR(64) NOT NULL DEFAULT '', "
        "custom_glove_id VARCHAR(64) NOT NULL DEFAULT '', "
        "custom_agent_id VARCHAR(64) NOT NULL DEFAULT '', "
        "PRIMARY KEY (profile_id, team));"
    );

    txn.queries.push_back(
        "CREATE TABLE IF NOT EXISTS s2m_skins_favorites ("
        "steamid64 BIGINT NOT NULL, "
        "item_type VARCHAR(32) NOT NULL, "
        "item_key VARCHAR(128) NOT NULL, "
        "created_at BIGINT NOT NULL DEFAULT 0, "
        "PRIMARY KEY (steamid64, item_type, item_key));"
    );

    m_conn->ExecuteTransaction(
        std::move(txn),
        [](std::vector<ISource2ModSQLQuery*>) {
            SOURCE2MOD_LOG("s2m_skins_* veritabani tablolari hazir.\n");
        },
        [](std::string err, int idx) {
            SOURCE2MOD_LOG("Veritabani sema hatasi (sorgu %d): %s\n", idx, err.c_str());
        });
}

PlayerSkinState* StorageManager::GetPlayerState(uint64_t steamId64)
{
    auto it = m_states.find(steamId64);
    return (it != m_states.end()) ? it->second.get() : nullptr;
}

const PlayerSkinState* StorageManager::GetPlayerState(uint64_t steamId64) const
{
    auto it = m_states.find(steamId64);
    return (it != m_states.end()) ? it->second.get() : nullptr;
}

PlayerSkinState& StorageManager::GetOrCreatePlayerState(uint64_t steamId64, int slotIndex, UiMode defaultUiMode)
{
    auto& ptr = m_states[steamId64];
    if (!ptr)
    {
        ptr = std::make_unique<PlayerSkinState>();
        ptr->steamId64 = steamId64;
        ptr->preferredUiMode = defaultUiMode;
        const char* defaultNames[kMaxProfiles] = {
            "Profil 1", "Profil 2", "Profil 3", "Profil 4", "Profil 5"
        };
        for (int i = 0; i < kMaxProfiles; ++i)
        {
            ptr->profiles[i].slotIndex = i + 1;
            ptr->profiles[i].name = defaultNames[i];
        }
    }
    if (slotIndex >= 0)
        ptr->slotIndex = slotIndex;
    return *ptr;
}

void StorageManager::RemovePlayerState(uint64_t steamId64)
{
    m_states.erase(steamId64);
}

void StorageManager::LoadPlayerAsync(uint64_t steamId64, int slotIndex, UiMode defaultUiMode, PlayerLoadedCallback onLoaded)
{
    if (steamId64 == 0)
        return;

    GetOrCreatePlayerState(steamId64, slotIndex, defaultUiMode);
    if (!m_conn || !m_connected)
    {
        if (onLoaded) onLoaded(steamId64);
        return;
    }

    char sql[256];
    snprintf(sql, sizeof(sql),
             "SELECT active_profile_slot, hide_other_agents, shuffle_enabled, ui_mode "
             "FROM s2m_skins_players WHERE steamid64 = %llu;",
             static_cast<unsigned long long>(steamId64));

    ExecRaw(sql, [this, steamId64, defaultUiMode, onLoaded](ISource2ModSQLQuery* q) {
        auto* state = GetPlayerState(steamId64);
        if (!state) return;

        bool found = false;
        if (q && q->GetResultSet())
        {
            auto* rs = q->GetResultSet();
            if (rs->MoreRows() && rs->FetchRow())
            {
                found = true;
                state->activeProfileSlot = rs->GetInt(0);
                if (state->activeProfileSlot < 1 || state->activeProfileSlot > kMaxProfiles)
                    state->activeProfileSlot = 1;
                (void)rs->GetInt(1); // legacy hide_other_agents column kept for DB compatibility
                state->shuffleEnabled = (rs->GetInt(2) != 0);
                const char* mode = rs->GetString(3);
                if (mode && std::string(mode) == "html")
                    state->preferredUiMode = UiMode::Html;
                else
                    state->preferredUiMode = UiMode::Panorama;
            }
        }

        if (!found)
        {
            const char* defaultModeStr = (defaultUiMode == UiMode::Html) ? "html" : "panorama";
            char ins[320];
            const long long now = static_cast<long long>(std::time(nullptr));
            snprintf(ins, sizeof(ins),
                     "INSERT INTO s2m_skins_players "
                     "(steamid64, active_profile_slot, hide_other_agents, shuffle_enabled, ui_mode, updated_at) "
                     "VALUES (%llu, 1, 0, 0, '%s', %lld);",
                     static_cast<unsigned long long>(steamId64), defaultModeStr, now);
            ExecRaw(ins);
        }

        EnsureProfilesAndLoadRest(steamId64, onLoaded);
    });
}

void StorageManager::EnsureProfilesAndLoadRest(uint64_t steamId64, PlayerLoadedCallback onLoaded)
{
    char sql[256];
    snprintf(sql, sizeof(sql),
             "SELECT id, slot_index, name, share_code FROM s2m_skins_profiles "
             "WHERE steamid64 = %llu ORDER BY slot_index ASC;",
             static_cast<unsigned long long>(steamId64));

    ExecRaw(sql, [this, steamId64, onLoaded](ISource2ModSQLQuery* q) {
        auto* state = GetPlayerState(steamId64);
        if (!state) return;

        bool hasAny[kMaxProfiles] = {};
        if (q && q->GetResultSet())
        {
            auto* rs = q->GetResultSet();
            while (rs->MoreRows() && rs->FetchRow())
            {
                const int64_t id = rs->GetInt64(0);
                const int slot = rs->GetInt(1);
                if (slot >= 1 && slot <= kMaxProfiles)
                {
                    auto& p = state->profiles[slot - 1];
                    p.dbId = id;
                    p.slotIndex = slot;
                    if (const char* nm = rs->GetString(2); nm && *nm) p.name = nm;
                    if (const char* sc = rs->GetString(3); sc) p.shareCode = sc;
                    hasAny[slot - 1] = true;
                }
            }
        }

        bool missing = false;
        Source2ModSQLTransaction txn;
        const long long now = static_cast<long long>(std::time(nullptr));
        for (int i = 0; i < kMaxProfiles; ++i)
        {
            if (!hasAny[i])
            {
                missing = true;
                char buf[320];
                const std::string escName = EscapeStr(state->profiles[i].name);
                snprintf(buf, sizeof(buf),
                         "INSERT INTO s2m_skins_profiles (steamid64, slot_index, name, share_code, created_at) "
                         "VALUES (%llu, %d, '%s', '', %lld);",
                         static_cast<unsigned long long>(steamId64), i + 1, escName.c_str(), now);
                txn.queries.emplace_back(buf);
            }
        }

        if (missing)
        {
            m_conn->ExecuteTransaction(
                std::move(txn),
                [this, steamId64, onLoaded](std::vector<ISource2ModSQLQuery*>) {
                    EnsureProfilesAndLoadRest(steamId64, onLoaded);
                },
                [this, steamId64, onLoaded](std::string err, int) {
                    SOURCE2MOD_LOG("Profil olusturma hatasi: %s\n", err.c_str());
                    if (onLoaded) onLoaded(steamId64);
                });
            return;
        }

        LoadWeaponsAndExtras(steamId64, onLoaded);
    });
}

void StorageManager::LoadWeaponsAndExtras(uint64_t steamId64, PlayerLoadedCallback onLoaded)
{
    auto* state = GetPlayerState(steamId64);
    if (!state) return;

    std::string idList;
    for (int i = 0; i < kMaxProfiles; ++i)
    {
        if (state->profiles[i].dbId <= 0) continue;
        if (!idList.empty()) idList += ",";
        idList += std::to_string(state->profiles[i].dbId);
    }

    if (idList.empty())
    {
        state->loadedFromDb = true;
        if (onLoaded) onLoaded(steamId64);
        return;
    }

    const std::string wSql =
        "SELECT profile_id, team, def_index, paint_kit, seed, wear, "
        "stattrak_enabled, stattrak_kills, nametag, stickers_json, charm_json, custom_model_id "
        "FROM s2m_skins_weapons WHERE profile_id IN (" + idList + ");";

    ExecRaw(wSql, [this, steamId64, idList, onLoaded](ISource2ModSQLQuery* q) {
        auto* st = GetPlayerState(steamId64);
        if (!st) return;

        for (auto& p : st->profiles)
        {
            p.weaponsT.clear();
            p.weaponsCT.clear();
        }

        if (q && q->GetResultSet())
        {
            auto* rs = q->GetResultSet();
            while (rs->MoreRows() && rs->FetchRow())
            {
                const int64_t profId = rs->GetInt64(0);
                const int team = rs->GetInt(1);
                WeaponSkinConfig cfg;
                cfg.defIndex = static_cast<uint16_t>(rs->GetInt(2));
                cfg.paintKit = rs->GetInt(3);
                cfg.seed = rs->GetInt(4);
                cfg.wear = rs->GetFloat(5);
                cfg.statTrakEnabled = (rs->GetInt(6) != 0);
                cfg.statTrakKills = rs->GetInt(7);
                if (const char* nt = rs->GetString(8); nt)
                    snprintf(cfg.nameTag, sizeof(cfg.nameTag), "%s", nt);
                ParseStickersJson(rs->GetString(9), cfg.stickers);
                ParseCharmJson(rs->GetString(10), cfg.charm);
                if (const char* cm = rs->GetString(11); cm)
                    snprintf(cfg.customModelId, sizeof(cfg.customModelId), "%s", cm);

                for (auto& p : st->profiles)
                {
                    if (p.dbId == profId)
                    {
                        p.WeaponsForTeam(team)[cfg.defIndex] = cfg;
                        break;
                    }
                }
            }
        }

        const std::string eSql =
            "SELECT profile_id, team, knife_def, knife_paint, knife_seed, knife_wear, "
            "knife_stattrak, knife_stattrak_kills, knife_nametag, "
            "glove_def, glove_paint, glove_seed, glove_wear, "
            "agent_model, patches_json, music_kit, pin_id, graffiti_id, graffiti_tint, "
            "custom_knife_id, custom_glove_id, custom_agent_id "
            "FROM s2m_skins_loadout_extras WHERE profile_id IN (" + idList + ");";

        ExecRaw(eSql, [this, steamId64, onLoaded](ISource2ModSQLQuery* q2) {
            auto* st2 = GetPlayerState(steamId64);
            if (!st2) return;

            for (auto& p : st2->profiles)
            {
                p.extrasT = {};
                p.extrasCT = {};
            }

            if (q2 && q2->GetResultSet())
            {
                auto* rs2 = q2->GetResultSet();
                while (rs2->MoreRows() && rs2->FetchRow())
                {
                    const int64_t profId = rs2->GetInt64(0);
                    const int team = rs2->GetInt(1);
                    LoadoutExtrasConfig ex;
                    ex.knifeDef = static_cast<uint16_t>(rs2->GetInt(2));
                    ex.knifePaint = rs2->GetInt(3);
                    ex.knifeSeed = rs2->GetInt(4);
                    ex.knifeWear = rs2->GetFloat(5);
                    ex.knifeStatTrak = (rs2->GetInt(6) != 0);
                    ex.knifeStatTrakKills = rs2->GetInt(7);
                    if (const char* knt = rs2->GetString(8); knt)
                        snprintf(ex.knifeNameTag, sizeof(ex.knifeNameTag), "%s", knt);

                    ex.gloveDef = static_cast<uint16_t>(rs2->GetInt(9));
                    ex.glovePaint = rs2->GetInt(10);
                    ex.gloveSeed = rs2->GetInt(11);
                    ex.gloveWear = rs2->GetFloat(12);

                    if (const char* ag = rs2->GetString(13); ag)
                        snprintf(ex.agentModel, sizeof(ex.agentModel), "%s", ag);
                    ParsePatchesJson(rs2->GetString(14), ex.patches);
                    ex.musicKit = static_cast<uint16_t>(rs2->GetInt(15));
                    ex.pinId = static_cast<uint32_t>(rs2->GetInt(16));
                    ex.graffitiId = static_cast<uint32_t>(rs2->GetInt(17));
                    ex.graffitiTint = static_cast<uint32_t>(rs2->GetInt(18));
                    if (const char* ck = rs2->GetString(19); ck)
                        snprintf(ex.customKnifeModelId, sizeof(ex.customKnifeModelId), "%s", ck);
                    if (const char* cg = rs2->GetString(20); cg)
                        snprintf(ex.customGloveModelId, sizeof(ex.customGloveModelId), "%s", cg);
                    if (const char* ca = rs2->GetString(21); ca)
                        snprintf(ex.customAgentModelId, sizeof(ex.customAgentModelId), "%s", ca);

                    for (auto& p : st2->profiles)
                    {
                        if (p.dbId == profId)
                        {
                            p.ExtrasForTeam(team) = ex;
                            break;
                        }
                    }
                }
            }

            char favSql[256];
            snprintf(favSql, sizeof(favSql),
                     "SELECT item_type, item_key FROM s2m_skins_favorites WHERE steamid64 = %llu;",
                     static_cast<unsigned long long>(steamId64));

            ExecRaw(favSql, [this, steamId64, onLoaded](ISource2ModSQLQuery* q3) {
                auto* st3 = GetPlayerState(steamId64);
                if (!st3) return;
                st3->favorites.clear();
                if (q3 && q3->GetResultSet())
                {
                    auto* rs3 = q3->GetResultSet();
                    while (rs3->MoreRows() && rs3->FetchRow())
                    {
                        FavoriteEntry fav;
                        if (const char* t = rs3->GetString(0); t) fav.itemType = t;
                        if (const char* k = rs3->GetString(1); k) fav.itemKey = k;
                        if (!fav.itemType.empty() && !fav.itemKey.empty())
                            st3->favorites.push_back(std::move(fav));
                    }
                }
                st3->loadedFromDb = true;
                st3->dirty = false;
                if (onLoaded) onLoaded(steamId64);
            });
        });
    });
}

void StorageManager::SavePlayerAsync(uint64_t steamId64)
{
    if (!m_conn || !m_connected)
        return;

    auto* state = GetPlayerState(steamId64);
    if (!state)
        return;

    state->dirty = false;
    Source2ModSQLTransaction txn;
    const long long now = static_cast<long long>(std::time(nullptr));
    const char* uiModeStr = (state->preferredUiMode == UiMode::Html) ? "html" : "panorama";

    char playerSql[512];
    if (IsMySQL())
    {
        snprintf(playerSql, sizeof(playerSql),
                 "INSERT INTO s2m_skins_players (steamid64, active_profile_slot, hide_other_agents, shuffle_enabled, ui_mode, updated_at) "
                 "VALUES (%llu, %d, %d, %d, '%s', %lld) "
                 "ON DUPLICATE KEY UPDATE active_profile_slot=VALUES(active_profile_slot), "
                 "hide_other_agents=VALUES(hide_other_agents), shuffle_enabled=VALUES(shuffle_enabled), "
                 "ui_mode=VALUES(ui_mode), updated_at=VALUES(updated_at);",
                 static_cast<unsigned long long>(steamId64), state->activeProfileSlot,
                 0, state->shuffleEnabled ? 1 : 0, uiModeStr, now);
    }
    else
    {
        snprintf(playerSql, sizeof(playerSql),
                 "INSERT OR REPLACE INTO s2m_skins_players "
                 "(steamid64, active_profile_slot, hide_other_agents, shuffle_enabled, ui_mode, updated_at) "
                 "VALUES (%llu, %d, %d, %d, '%s', %lld);",
                 static_cast<unsigned long long>(steamId64), state->activeProfileSlot,
                 0, state->shuffleEnabled ? 1 : 0, uiModeStr, now);
    }
    txn.queries.emplace_back(playerSql);

    for (const auto& prof : state->profiles)
    {
        if (prof.dbId <= 0) continue;

        char profSql[512];
        snprintf(profSql, sizeof(profSql),
                 "UPDATE s2m_skins_profiles SET name='%s', share_code='%s' WHERE id=%lld;",
                 EscapeStr(prof.name).c_str(), EscapeStr(prof.shareCode).c_str(),
                 static_cast<long long>(prof.dbId));
        txn.queries.emplace_back(profSql);

        for (int team : { kTeamT, kTeamCT })
        {
            const auto& weapons = prof.WeaponsForTeam(team);
            for (const auto& [defIdx, cfg] : weapons)
            {
                const std::string stJson = EscapeStr(SerializeStickersJson(cfg.stickers));
                const std::string chJson = EscapeStr(SerializeCharmJson(cfg.charm));
                const std::string ntEsc = EscapeStr(cfg.nameTag);
                const std::string cmEsc = EscapeStr(cfg.customModelId);

                char wSql[2048];
                if (IsMySQL())
                {
                    snprintf(wSql, sizeof(wSql),
                             "INSERT INTO s2m_skins_weapons "
                             "(profile_id, team, def_index, paint_kit, seed, wear, stattrak_enabled, stattrak_kills, nametag, stickers_json, charm_json, custom_model_id) "
                             "VALUES (%lld, %d, %u, %d, %d, %.6f, %d, %d, '%s', '%s', '%s', '%s') "
                             "ON DUPLICATE KEY UPDATE paint_kit=VALUES(paint_kit), seed=VALUES(seed), wear=VALUES(wear), "
                             "stattrak_enabled=VALUES(stattrak_enabled), stattrak_kills=VALUES(stattrak_kills), nametag=VALUES(nametag), "
                             "stickers_json=VALUES(stickers_json), charm_json=VALUES(charm_json), custom_model_id=VALUES(custom_model_id);",
                             static_cast<long long>(prof.dbId), team, static_cast<unsigned>(defIdx),
                             cfg.paintKit, cfg.seed, cfg.wear,
                             cfg.statTrakEnabled ? 1 : 0, cfg.statTrakKills,
                             ntEsc.c_str(), stJson.c_str(), chJson.c_str(), cmEsc.c_str());
                }
                else
                {
                    snprintf(wSql, sizeof(wSql),
                             "INSERT OR REPLACE INTO s2m_skins_weapons "
                             "(profile_id, team, def_index, paint_kit, seed, wear, stattrak_enabled, stattrak_kills, nametag, stickers_json, charm_json, custom_model_id) "
                             "VALUES (%lld, %d, %u, %d, %d, %.6f, %d, %d, '%s', '%s', '%s', '%s');",
                             static_cast<long long>(prof.dbId), team, static_cast<unsigned>(defIdx),
                             cfg.paintKit, cfg.seed, cfg.wear,
                             cfg.statTrakEnabled ? 1 : 0, cfg.statTrakKills,
                             ntEsc.c_str(), stJson.c_str(), chJson.c_str(), cmEsc.c_str());
                }
                txn.queries.emplace_back(wSql);
            }

            const auto& ex = prof.ExtrasForTeam(team);
            const std::string pJson = EscapeStr(SerializePatchesJson(ex.patches));
            char eSql[2048];
            if (IsMySQL())
            {
                snprintf(eSql, sizeof(eSql),
                         "INSERT INTO s2m_skins_loadout_extras "
                         "(profile_id, team, knife_def, knife_paint, knife_seed, knife_wear, knife_stattrak, knife_stattrak_kills, knife_nametag, "
                         "glove_def, glove_paint, glove_seed, glove_wear, agent_model, patches_json, music_kit, pin_id, graffiti_id, graffiti_tint, "
                         "custom_knife_id, custom_glove_id, custom_agent_id) "
                         "VALUES (%lld, %d, %u, %d, %d, %.6f, %d, %d, '%s', %u, %d, %d, %.6f, '%s', '%s', %u, %u, %u, %u, '%s', '%s', '%s') "
                         "ON DUPLICATE KEY UPDATE knife_def=VALUES(knife_def), knife_paint=VALUES(knife_paint), knife_seed=VALUES(knife_seed), "
                         "knife_wear=VALUES(knife_wear), knife_stattrak=VALUES(knife_stattrak), knife_stattrak_kills=VALUES(knife_stattrak_kills), "
                         "knife_nametag=VALUES(knife_nametag), glove_def=VALUES(glove_def), glove_paint=VALUES(glove_paint), glove_seed=VALUES(glove_seed), "
                         "glove_wear=VALUES(glove_wear), agent_model=VALUES(agent_model), patches_json=VALUES(patches_json), music_kit=VALUES(music_kit), "
                         "pin_id=VALUES(pin_id), graffiti_id=VALUES(graffiti_id), graffiti_tint=VALUES(graffiti_tint), "
                         "custom_knife_id=VALUES(custom_knife_id), custom_glove_id=VALUES(custom_glove_id), custom_agent_id=VALUES(custom_agent_id);",
                         static_cast<long long>(prof.dbId), team,
                         static_cast<unsigned>(ex.knifeDef), ex.knifePaint, ex.knifeSeed, ex.knifeWear,
                         ex.knifeStatTrak ? 1 : 0, ex.knifeStatTrakKills, EscapeStr(ex.knifeNameTag).c_str(),
                         static_cast<unsigned>(ex.gloveDef), ex.glovePaint, ex.gloveSeed, ex.gloveWear,
                         EscapeStr(ex.agentModel).c_str(), pJson.c_str(),
                         static_cast<unsigned>(ex.musicKit), ex.pinId, ex.graffitiId, ex.graffitiTint,
                         EscapeStr(ex.customKnifeModelId).c_str(), EscapeStr(ex.customGloveModelId).c_str(), EscapeStr(ex.customAgentModelId).c_str());
            }
            else
            {
                snprintf(eSql, sizeof(eSql),
                         "INSERT OR REPLACE INTO s2m_skins_loadout_extras "
                         "(profile_id, team, knife_def, knife_paint, knife_seed, knife_wear, knife_stattrak, knife_stattrak_kills, knife_nametag, "
                         "glove_def, glove_paint, glove_seed, glove_wear, agent_model, patches_json, music_kit, pin_id, graffiti_id, graffiti_tint, "
                         "custom_knife_id, custom_glove_id, custom_agent_id) "
                         "VALUES (%lld, %d, %u, %d, %d, %.6f, %d, %d, '%s', %u, %d, %d, %.6f, '%s', '%s', %u, %u, %u, %u, '%s', '%s', '%s');",
                         static_cast<long long>(prof.dbId), team,
                         static_cast<unsigned>(ex.knifeDef), ex.knifePaint, ex.knifeSeed, ex.knifeWear,
                         ex.knifeStatTrak ? 1 : 0, ex.knifeStatTrakKills, EscapeStr(ex.knifeNameTag).c_str(),
                         static_cast<unsigned>(ex.gloveDef), ex.glovePaint, ex.gloveSeed, ex.gloveWear,
                         EscapeStr(ex.agentModel).c_str(), pJson.c_str(),
                         static_cast<unsigned>(ex.musicKit), ex.pinId, ex.graffitiId, ex.graffitiTint,
                         EscapeStr(ex.customKnifeModelId).c_str(), EscapeStr(ex.customGloveModelId).c_str(), EscapeStr(ex.customAgentModelId).c_str());
            }
            txn.queries.emplace_back(eSql);
        }
    }

    char delFav[128];
    snprintf(delFav, sizeof(delFav), "DELETE FROM s2m_skins_favorites WHERE steamid64=%llu;",
             static_cast<unsigned long long>(steamId64));
    txn.queries.emplace_back(delFav);

    for (const auto& fav : state->favorites)
    {
        char fSql[512];
        snprintf(fSql, sizeof(fSql),
                 "INSERT INTO s2m_skins_favorites (steamid64, item_type, item_key, created_at) "
                 "VALUES (%llu, '%s', '%s', %lld);",
                 static_cast<unsigned long long>(steamId64),
                 EscapeStr(fav.itemType).c_str(), EscapeStr(fav.itemKey).c_str(), now);
        txn.queries.emplace_back(fSql);
    }

    m_conn->ExecuteTransaction(
        std::move(txn),
        nullptr,
        [](std::string err, int idx) {
            SOURCE2MOD_LOG("Kaydetme hatasi (sorgu %d): %s\n", idx, err.c_str());
        });
}

void StorageManager::SaveAllDirty()
{
    for (const auto& [steamId, st] : m_states)
    {
        if (st && st->dirty)
            SavePlayerAsync(steamId);
    }
}

std::string StorageManager::SerializeStickersJson(const SkinStickerSlot stickers[5])
{
    std::string out = "[";
    for (int i = 0; i < 5; ++i)
    {
        if (i > 0) out += ",";
        char buf[192];
        snprintf(buf, sizeof(buf),
                 "{\"id\":%u,\"w\":%.3f,\"s\":%.2f,\"r\":%.1f,\"x\":%.3f,\"y\":%.3f}",
                 stickers[i].id, stickers[i].wear, stickers[i].scale,
                 stickers[i].rotation, stickers[i].offsetX, stickers[i].offsetY);
        out += buf;
    }
    out += "]";
    return out;
}

void StorageManager::ParseStickersJson(const char* jsonText, SkinStickerSlot out[5])
{
    if (!jsonText || !*jsonText || !g_pSource2ModJSON) return;
    ISource2ModJSONDocument* doc = g_pSource2ModJSON->Parse(jsonText, -1);
    if (!doc) return;
    if (doc->IsValid() && doc->Root() && doc->Root()->IsArray())
    {
        const int n = doc->Root()->Count();
        for (int i = 0; i < n && i < 5; ++i)
        {
            const auto* el = doc->Root()->At(i);
            if (!el || !el->IsObject()) continue;
            out[i].id = static_cast<uint32_t>(el->GetInt64("id", 0));
            out[i].wear = el->GetFloat("w", 0.0f);
            out[i].scale = el->GetFloat("s", 1.0f);
            out[i].rotation = el->GetFloat("r", 0.0f);
            out[i].offsetX = el->GetFloat("x", 0.0f);
            out[i].offsetY = el->GetFloat("y", 0.0f);
        }
    }
    doc->Release();
}

std::string StorageManager::SerializeCharmJson(const SkinCharmConfig& charm)
{
    char buf[192];
    snprintf(buf, sizeof(buf),
             "{\"id\":%u,\"seed\":%u,\"x\":%.3f,\"y\":%.3f,\"z\":%.3f}",
             charm.id, charm.seed, charm.offsetX, charm.offsetY, charm.offsetZ);
    return std::string(buf);
}

void StorageManager::ParseCharmJson(const char* jsonText, SkinCharmConfig& out)
{
    if (!jsonText || !*jsonText || !g_pSource2ModJSON) return;
    ISource2ModJSONDocument* doc = g_pSource2ModJSON->Parse(jsonText, -1);
    if (!doc) return;
    if (doc->IsValid() && doc->Root() && doc->Root()->IsObject())
    {
        const auto* r = doc->Root();
        out.id = static_cast<uint32_t>(r->GetInt64("id", 0));
        out.seed = static_cast<uint32_t>(r->GetInt64("seed", 1));
        out.offsetX = r->GetFloat("x", 0.0f);
        out.offsetY = r->GetFloat("y", 0.0f);
        out.offsetZ = r->GetFloat("z", 0.0f);
    }
    doc->Release();
}

std::string StorageManager::SerializePatchesJson(const uint32_t patches[5])
{
    char buf[96];
    snprintf(buf, sizeof(buf), "[%u,%u,%u,%u,%u]",
             patches[0], patches[1], patches[2], patches[3], patches[4]);
    return std::string(buf);
}

void StorageManager::ParsePatchesJson(const char* jsonText, uint32_t out[5])
{
    if (!jsonText || !*jsonText || !g_pSource2ModJSON) return;
    ISource2ModJSONDocument* doc = g_pSource2ModJSON->Parse(jsonText, -1);
    if (!doc) return;
    if (doc->IsValid() && doc->Root() && doc->Root()->IsArray())
    {
        const int n = doc->Root()->Count();
        for (int i = 0; i < n && i < 5; ++i)
            out[i] = static_cast<uint32_t>(doc->Root()->At(i)->AsInt64(0));
    }
    doc->Release();
}

} // namespace s2m_weaponskins
