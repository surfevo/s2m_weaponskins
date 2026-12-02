#include "inspect_codec.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>

namespace s2m_weaponskins
{

namespace
{

int HexVal(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool DecodeHex(std::string_view hex, std::vector<uint8_t>& out)
{
    if (hex.empty() || (hex.size() % 2) != 0)
        return false;
    out.clear();
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2)
    {
        const int hi = HexVal(hex[i]);
        const int lo = HexVal(hex[i + 1]);
        if (hi < 0 || lo < 0)
            return false;
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return true;
}

bool ReadVarint(const uint8_t* data, size_t size, size_t& pos, uint64_t& out)
{
    out = 0;
    int shift = 0;
    while (pos < size && shift < 64)
    {
        const uint8_t b = data[pos++];
        out |= static_cast<uint64_t>(b & 0x7F) << shift;
        if ((b & 0x80) == 0)
            return true;
        shift += 7;
    }
    return false;
}

bool ReadFixed32(const uint8_t* data, size_t size, size_t& pos, uint32_t& out)
{
    if (pos + 4 > size)
        return false;
    out = static_cast<uint32_t>(data[pos]) |
          (static_cast<uint32_t>(data[pos + 1]) << 8) |
          (static_cast<uint32_t>(data[pos + 2]) << 16) |
          (static_cast<uint32_t>(data[pos + 3]) << 24);
    pos += 4;
    return true;
}

bool SkipField(const uint8_t* data, size_t size, size_t& pos, uint8_t wireType)
{
    uint64_t tmp = 0;
    switch (wireType)
    {
        case 0: return ReadVarint(data, size, pos, tmp);
        case 1:
            if (pos + 8 > size) return false;
            pos += 8;
            return true;
        case 2:
            if (!ReadVarint(data, size, pos, tmp)) return false;
            if (pos + tmp > size) return false;
            pos += static_cast<size_t>(tmp);
            return true;
        case 5:
            if (pos + 4 > size) return false;
            pos += 4;
            return true;
        default:
            return false;
    }
}

float BitsToFloat(uint32_t bits)
{
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(float));
    return f;
}

bool ParseStickerSubmessage(const uint8_t* data, size_t size, SkinStickerSlot& outSlot, int& slotIdx)
{
    size_t pos = 0;
    slotIdx = -1;
    while (pos < size)
    {
        uint64_t tag = 0;
        if (!ReadVarint(data, size, pos, tag)) return false;
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint8_t wire = static_cast<uint8_t>(tag & 0x07);

        if (field == 1 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            slotIdx = static_cast<int>(v);
        }
        else if (field == 2 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            outSlot.id = static_cast<uint32_t>(v);
        }
        else if (field == 3 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            outSlot.wear = BitsToFloat(bits);
        }
        else if (field == 4 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            outSlot.scale = BitsToFloat(bits);
        }
        else if (field == 5 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            outSlot.rotation = BitsToFloat(bits);
        }
        else if (field == 8 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            outSlot.offsetX = BitsToFloat(bits);
        }
        else if (field == 9 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            outSlot.offsetY = BitsToFloat(bits);
        }
        else if (field == 10 && wire == 5)
        {
            // offset_z / keychain z
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
        }
        else
        {
            if (!SkipField(data, size, pos, wire)) return false;
        }
    }
    return true;
}

bool ParseKeychainSubmessage(const uint8_t* data, size_t size, SkinCharmConfig& outCharm)
{
    size_t pos = 0;
    while (pos < size)
    {
        uint64_t tag = 0;
        if (!ReadVarint(data, size, pos, tag)) return false;
        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint8_t wire = static_cast<uint8_t>(tag & 0x07);

        if (field == 2 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            outCharm.id = static_cast<uint32_t>(v);
        }
        else if (field == 7 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            outCharm.seed = static_cast<uint32_t>(v);
        }
        else if (field == 8 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            outCharm.offsetX = BitsToFloat(bits);
        }
        else if (field == 9 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            outCharm.offsetY = BitsToFloat(bits);
        }
        else if (field == 10 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            outCharm.offsetZ = BitsToFloat(bits);
        }
        else
        {
            if (!SkipField(data, size, pos, wire)) return false;
        }
    }
    return outCharm.id != 0;
}

bool ParsePreviewProtobuf(const uint8_t* data, size_t size, DecodedInspectItem& out)
{
    size_t pos = 0;
    int nextStickerSlot = 0;
    bool sawCoreField = false;

    while (pos < size)
    {
        uint64_t tag = 0;
        if (!ReadVarint(data, size, pos, tag) || tag == 0)
            return false;

        const uint32_t field = static_cast<uint32_t>(tag >> 3);
        const uint8_t wire = static_cast<uint8_t>(tag & 0x07);

        if (field == 4 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            out.defIndex = static_cast<uint16_t>(v);
            sawCoreField = true;
        }
        else if (field == 5 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            out.paintKit = static_cast<int32_t>(v);
            sawCoreField = true;
        }
        else if (field == 6 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            out.rarity = static_cast<int32_t>(v);
        }
        else if (field == 7 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            out.quality = static_cast<int32_t>(v);
        }
        else if (field == 8 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            out.wear = BitsToFloat(static_cast<uint32_t>(v));
        }
        else if (field == 8 && wire == 5)
        {
            uint32_t bits = 0;
            if (!ReadFixed32(data, size, pos, bits)) return false;
            out.wear = BitsToFloat(bits);
        }
        else if (field == 9 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            out.seed = static_cast<int32_t>(v);
        }
        else if (field == 11 && wire == 0)
        {
            uint64_t v = 0;
            if (!ReadVarint(data, size, pos, v)) return false;
            out.hasStatTrak = true;
            out.statTrakKills = static_cast<int32_t>(v);
        }
        else if (field == 12 && wire == 2)
        {
            uint64_t len = 0;
            if (!ReadVarint(data, size, pos, len) || pos + len > size) return false;
            out.customName.assign(reinterpret_cast<const char*>(data + pos), static_cast<size_t>(len));
            pos += static_cast<size_t>(len);
        }
        else if (field == 13 && wire == 2)
        {
            uint64_t len = 0;
            if (!ReadVarint(data, size, pos, len) || pos + len > size) return false;
            SkinStickerSlot slotCfg;
            int idx = -1;
            if (!ParseStickerSubmessage(data + pos, static_cast<size_t>(len), slotCfg, idx))
                return false;
            pos += static_cast<size_t>(len);
            if (idx < 0 || idx >= 5) idx = nextStickerSlot;
            if (idx >= 0 && idx < 5)
                out.stickers[idx] = slotCfg;
            ++nextStickerSlot;
        }
        else if (field == 20 && wire == 2)
        {
            uint64_t len = 0;
            if (!ReadVarint(data, size, pos, len) || pos + len > size) return false;
            if (!ParseKeychainSubmessage(data + pos, static_cast<size_t>(len), out.charm))
                return false;
            pos += static_cast<size_t>(len);
        }
        else
        {
            if (!SkipField(data, size, pos, wire)) return false;
        }
    }

    return sawCoreField && out.defIndex != 0;
}

uint16_t Crc16Ccitt(const uint8_t* data, size_t len)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < len; ++i)
    {
        crc ^= static_cast<uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b)
            crc = (crc & 0x8000) ? static_cast<uint16_t>((crc << 1) ^ 0x1021) : static_cast<uint16_t>(crc << 1);
    }
    return crc;
}

constexpr char kBase32Alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";

std::string EncodeBase32(const std::vector<uint8_t>& bytes)
{
    std::string out;
    uint32_t buffer = 0;
    int bitsLeft = 0;
    for (uint8_t b : bytes)
    {
        buffer = (buffer << 8) | b;
        bitsLeft += 8;
        while (bitsLeft >= 5)
        {
            bitsLeft -= 5;
            out.push_back(kBase32Alphabet[(buffer >> bitsLeft) & 0x1F]);
        }
    }
    if (bitsLeft > 0)
        out.push_back(kBase32Alphabet[(buffer << (5 - bitsLeft)) & 0x1F]);
    return out;
}

bool DecodeBase32(std::string_view text, std::vector<uint8_t>& out)
{
    out.clear();
    uint32_t buffer = 0;
    int bitsLeft = 0;
    for (char ch : text)
    {
        if (ch == '-' || std::isspace(static_cast<unsigned char>(ch)))
            continue;
        const char upper = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        const char* pos = std::strchr(kBase32Alphabet, upper);
        if (!pos)
            return false;
        const uint32_t val = static_cast<uint32_t>(pos - kBase32Alphabet);
        buffer = (buffer << 5) | val;
        bitsLeft += 5;
        if (bitsLeft >= 8)
        {
            bitsLeft -= 8;
            out.push_back(static_cast<uint8_t>((buffer >> bitsLeft) & 0xFF));
        }
    }
    return !out.empty();
}

void WriteU16(std::vector<uint8_t>& buf, uint16_t v)
{
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
}

void WriteU32(std::vector<uint8_t>& buf, uint32_t v)
{
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
}

bool ReadU16(const std::vector<uint8_t>& buf, size_t& pos, uint16_t& v)
{
    if (pos + 2 > buf.size()) return false;
    v = static_cast<uint16_t>(buf[pos]) | (static_cast<uint16_t>(buf[pos + 1]) << 8);
    pos += 2;
    return true;
}

bool ReadU32(const std::vector<uint8_t>& buf, size_t& pos, uint32_t& v)
{
    if (pos + 4 > buf.size()) return false;
    v = static_cast<uint32_t>(buf[pos]) |
        (static_cast<uint32_t>(buf[pos + 1]) << 8) |
        (static_cast<uint32_t>(buf[pos + 2]) << 16) |
        (static_cast<uint32_t>(buf[pos + 3]) << 24);
    pos += 4;
    return true;
}

} // namespace

std::optional<DecodedInspectItem> InspectCodec::DecodeInspectLink(std::string_view input)
{
    if (input.empty())
        return std::nullopt;

    std::string_view payload = input;
    if (auto pos = payload.find("csgo_econ_action_preview"); pos != std::string_view::npos)
    {
        payload = payload.substr(pos + 24);
        if (payload.rfind("%20", 0) == 0) payload.remove_prefix(3);
        while (!payload.empty() && (payload.front() == ' ' || payload.front() == '+'))
            payload.remove_prefix(1);
    }

    // Legacy S...A...D... inspect links have no embedded paint/wear/seed without GC lookup.
    if (!payload.empty() && (payload.front() == 'S' || payload.front() == 'M' || payload.front() == 's' || payload.front() == 'm'))
    {
        if (payload.find('A') != std::string_view::npos && payload.find('D') != std::string_view::npos)
            return std::nullopt;
    }

    // Strip whitespace
    std::string cleanHex;
    cleanHex.reserve(payload.size());
    for (char c : payload)
    {
        if (HexVal(c) >= 0) cleanHex.push_back(c);
        else if (!std::isspace(static_cast<unsigned char>(c))) break;
    }

    std::vector<uint8_t> raw;
    if (!DecodeHex(cleanHex, raw) || raw.size() < 4)
        return std::nullopt;

    // Case 1: Masked Valve payload (byte 0 = XOR mask, last 4 bytes = CRC32)
    if (raw.size() >= 7 && raw[0] != 0)
    {
        std::vector<uint8_t> unmasked(raw.size() - 5);
        const uint8_t key = raw[0];
        for (size_t i = 1; i < raw.size() - 4; ++i)
            unmasked[i - 1] = raw[i] ^ key;

        DecodedInspectItem item;
        if (ParsePreviewProtobuf(unmasked.data(), unmasked.size(), item))
            return item;
    }

    // Case 2: Leading 0x00 + protobuf + 4-byte CRC32
    if (raw[0] == 0x00 && raw.size() >= 7)
    {
        DecodedInspectItem item;
        if (ParsePreviewProtobuf(raw.data() + 1, raw.size() - 5, item))
            return item;
    }

    // Case 3: Raw unmasked protobuf bytes
    {
        DecodedInspectItem item;
        if (ParsePreviewProtobuf(raw.data(), raw.size(), item))
            return item;
    }

    return std::nullopt;
}

std::string InspectCodec::EncodeShareCode(const LoadoutProfile& profile)
{
    std::vector<uint8_t> buf;
    buf.reserve(128);
    buf.push_back(1); // format version 1

    // Extras summary (T + CT knives, gloves, music, pin, graffiti)
    WriteU16(buf, profile.extrasT.knifeDef);
    WriteU32(buf, static_cast<uint32_t>(profile.extrasT.knifePaint));
    WriteU16(buf, static_cast<uint16_t>(profile.extrasT.knifeSeed));
    WriteU16(buf, static_cast<uint16_t>(std::clamp(profile.extrasT.knifeWear, 0.0f, 1.0f) * 10000.0f));

    WriteU16(buf, profile.extrasT.gloveDef);
    WriteU32(buf, static_cast<uint32_t>(profile.extrasT.glovePaint));
    WriteU16(buf, static_cast<uint16_t>(std::clamp(profile.extrasT.gloveWear, 0.0f, 1.0f) * 10000.0f));

    WriteU16(buf, profile.extrasT.musicKit);
    WriteU32(buf, profile.extrasT.pinId);
    WriteU32(buf, profile.extrasT.graffitiId);

    // Weapons (cap at 16 for compact shareable chat codes)
    const uint8_t count = static_cast<uint8_t>(std::min<size_t>(16, profile.weaponsT.size()));
    buf.push_back(count);
    uint8_t written = 0;
    for (const auto& [def, cfg] : profile.weaponsT)
    {
        if (written >= count) break;
        WriteU16(buf, def);
        WriteU32(buf, static_cast<uint32_t>(cfg.paintKit));
        WriteU16(buf, static_cast<uint16_t>(cfg.seed));
        WriteU16(buf, static_cast<uint16_t>(std::clamp(cfg.wear, 0.0f, 1.0f) * 10000.0f));
        ++written;
    }

    const uint16_t crc = Crc16Ccitt(buf.data(), buf.size());
    WriteU16(buf, crc);

    const std::string b32 = EncodeBase32(buf);
    std::string formatted = "S2M-";
    for (size_t i = 0; i < b32.size(); ++i)
    {
        if (i > 0 && (i % 5) == 0)
            formatted.push_back('-');
        formatted.push_back(b32[i]);
    }
    return formatted;
}

std::optional<LoadoutProfile> InspectCodec::DecodeShareCode(std::string_view code)
{
    if (code.rfind("S2M-", 0) == 0 || code.rfind("s2m-", 0) == 0)
        code.remove_prefix(4);

    std::vector<uint8_t> buf;
    if (!DecodeBase32(code, buf) || buf.size() < 27)
        return std::nullopt;

    const uint16_t expectedCrc = static_cast<uint16_t>(buf[buf.size() - 2]) |
                                 (static_cast<uint16_t>(buf[buf.size() - 1]) << 8);
    const uint16_t actualCrc = Crc16Ccitt(buf.data(), buf.size() - 2);
    if (expectedCrc != actualCrc)
        return std::nullopt;

    size_t pos = 0;
    const uint8_t version = buf[pos++];
    if (version != 1)
        return std::nullopt;

    LoadoutProfile prof;
    uint16_t u16 = 0;
    uint32_t u32 = 0;

    if (!ReadU16(buf, pos, prof.extrasT.knifeDef)) return std::nullopt;
    if (!ReadU32(buf, pos, u32)) return std::nullopt;
    prof.extrasT.knifePaint = static_cast<int32_t>(u32);
    if (!ReadU16(buf, pos, u16)) return std::nullopt;
    prof.extrasT.knifeSeed = u16;
    if (!ReadU16(buf, pos, u16)) return std::nullopt;
    prof.extrasT.knifeWear = static_cast<float>(u16) / 10000.0f;

    if (!ReadU16(buf, pos, prof.extrasT.gloveDef)) return std::nullopt;
    if (!ReadU32(buf, pos, u32)) return std::nullopt;
    prof.extrasT.glovePaint = static_cast<int32_t>(u32);
    if (!ReadU16(buf, pos, u16)) return std::nullopt;
    prof.extrasT.gloveWear = static_cast<float>(u16) / 10000.0f;

    if (!ReadU16(buf, pos, prof.extrasT.musicKit)) return std::nullopt;
    if (!ReadU32(buf, pos, prof.extrasT.pinId)) return std::nullopt;
    if (!ReadU32(buf, pos, prof.extrasT.graffitiId)) return std::nullopt;
    prof.extrasCT = prof.extrasT;

    if (pos >= buf.size() - 2) return std::nullopt;
    const uint8_t count = buf[pos++];
    for (uint8_t i = 0; i < count; ++i)
    {
        WeaponSkinConfig cfg;
        if (!ReadU16(buf, pos, cfg.defIndex)) return std::nullopt;
        if (!ReadU32(buf, pos, u32)) return std::nullopt;
        cfg.paintKit = static_cast<int32_t>(u32);
        if (!ReadU16(buf, pos, u16)) return std::nullopt;
        cfg.seed = u16;
        if (!ReadU16(buf, pos, u16)) return std::nullopt;
        cfg.wear = static_cast<float>(u16) / 10000.0f;
        prof.weaponsT[cfg.defIndex] = cfg;
        prof.weaponsCT[cfg.defIndex] = cfg;
    }

    return prof;
}

} // namespace s2m_weaponskins
