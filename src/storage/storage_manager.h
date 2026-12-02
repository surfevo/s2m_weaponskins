#pragma once

#include "../core/types.h"

#include <source2mod/ISource2ModSQL.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

namespace s2m_weaponskins
{

class StorageManager
{
public:
    using PlayerLoadedCallback = std::function<void(uint64_t steamId64)>;

    bool Initialize(const StorageConfig& cfg);
    void Shutdown();

    bool IsConnected() const { return m_connected; }

    PlayerSkinState* GetPlayerState(uint64_t steamId64);
    const PlayerSkinState* GetPlayerState(uint64_t steamId64) const;
    PlayerSkinState& GetOrCreatePlayerState(uint64_t steamId64, int slotIndex, UiMode defaultUiMode);
    void RemovePlayerState(uint64_t steamId64);

    void LoadPlayerAsync(uint64_t steamId64, int slotIndex, UiMode defaultUiMode, PlayerLoadedCallback onLoaded = nullptr);
    void SavePlayerAsync(uint64_t steamId64);
    void SaveAllDirty();

    const std::unordered_map<uint64_t, std::unique_ptr<PlayerSkinState>>& AllStates() const { return m_states; }

private:
    void CreateSchema();
    void EnsureProfilesAndLoadRest(uint64_t steamId64, PlayerLoadedCallback onLoaded);
    void LoadWeaponsAndExtras(uint64_t steamId64, PlayerLoadedCallback onLoaded);
    void ExecRaw(const std::string& sql, Source2ModSQLQueryCallbackFunc cb = nullptr);
    std::string EscapeStr(const std::string& s);
    bool IsMySQL() const { return m_driver == SOURCE2MOD_SQL_DRIVER_MYSQL; }

    static std::string SerializeStickersJson(const SkinStickerSlot stickers[5]);
    static void ParseStickersJson(const char* jsonText, SkinStickerSlot out[5]);
    static std::string SerializeCharmJson(const SkinCharmConfig& charm);
    static void ParseCharmJson(const char* jsonText, SkinCharmConfig& out);
    static std::string SerializePatchesJson(const uint32_t patches[5]);
    static void ParsePatchesJson(const char* jsonText, uint32_t out[5]);

    ISource2ModSQLConnection* m_conn = nullptr;
    ESource2ModSQLDriver m_driver = SOURCE2MOD_SQL_DRIVER_SQLITE;
    bool m_connected = false;
    std::unordered_map<uint64_t, std::unique_ptr<PlayerSkinState>> m_states;
};

} // namespace s2m_weaponskins
