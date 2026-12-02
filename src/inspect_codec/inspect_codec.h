#pragma once

#include "../core/types.h"

#include <optional>
#include <string>
#include <string_view>

namespace s2m_weaponskins
{

struct DecodedInspectItem
{
    uint16_t defIndex = 0;
    int32_t paintKit = 0;
    int32_t rarity = 0;
    int32_t quality = 0;
    float wear = 0.001f;
    int32_t seed = 0;
    bool hasStatTrak = false;
    int32_t statTrakKills = 0;
    std::string customName;
    SkinStickerSlot stickers[5] = {};
    SkinCharmConfig charm = {};
};

class InspectCodec
{
public:
    /// Parses a Steam inspect URL or raw hex CEconItemPreviewDataBlock payload.
    static std::optional<DecodedInspectItem> DecodeInspectLink(std::string_view input);

    /// Encodes a loadout profile into a compact CRC16-protected "S2M-..." share code.
    static std::string EncodeShareCode(const LoadoutProfile& profile);

    /// Decodes a "S2M-..." share code back into a LoadoutProfile.
    static std::optional<LoadoutProfile> DecodeShareCode(std::string_view code);
};

} // namespace s2m_weaponskins
