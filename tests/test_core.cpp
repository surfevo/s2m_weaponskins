#include "../src/core/config_manager.h"
#include "../src/econ_catalog/econ_catalog.h"
#include "../src/inspect_codec/inspect_codec.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace s2m_weaponskins;

namespace
{

std::string BytesToHex(const std::vector<uint8_t>& bytes)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (uint8_t b : bytes)
    {
        out.push_back(kHex[(b >> 4) & 0x0F]);
        out.push_back(kHex[b & 0x0F]);
    }
    return out;
}

void AppendVarint(std::vector<uint8_t>& buf, uint64_t val)
{
    while (val >= 0x80)
    {
        buf.push_back(static_cast<uint8_t>((val & 0x7F) | 0x80));
        val >>= 7;
    }
    buf.push_back(static_cast<uint8_t>(val));
}

void AppendTag(std::vector<uint8_t>& buf, uint32_t field, uint8_t wire)
{
    AppendVarint(buf, (static_cast<uint64_t>(field) << 3) | wire);
}

void AppendFloat32(std::vector<uint8_t>& buf, float val)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &val, sizeof(float));
    buf.push_back(static_cast<uint8_t>(bits & 0xFF));
    buf.push_back(static_cast<uint8_t>((bits >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>((bits >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((bits >> 24) & 0xFF));
}

void TestEconCatalogVdfAndLocalization()
{
    EconCatalog catalog;
    catalog.LoadBuiltinDefaults();
    assert(!catalog.Weapons().empty());
    assert(!catalog.Knives().empty());

    const std::string locText =
        "\"lang\"\n"
        "{\n"
        "  \"Language\" \"turkish\"\n"
        "  \"Tokens\"\n"
        "  {\n"
        "    \"SFUI_WPNHUD_AK47\" \"AK-47\"\n"
        "    \"PaintKit_cu_ak47_test_Tag\" \"Kizil Ejder\"\n"
        "    \"StickerKit_test_holo\" \"Test Holo\"\n"
        "    \"Keychain_test\" \"Mini AK Charm\"\n"
        "  }\n"
        "}\n";
    assert(catalog.ParseLocalizationText(locText, "turkish"));

    const std::string itemsGame =
        "\"items_game\"\n"
        "{\n"
        "  \"items\"\n"
        "  {\n"
        "    \"7\" { \"name\" \"weapon_ak47\" \"item_name\" \"#SFUI_WPNHUD_AK47\" }\n"
        "    \"507\" { \"name\" \"weapon_knife_karambit\" \"prefab\" \"melee_unusual\" \"item_name\" \"Karambit\" }\n"
        "  }\n"
        "  \"paint_kits_rarity\"\n"
        "  {\n"
        "    \"cu_ak47_test\" \"ancient\"\n"
        "  }\n"
        "  \"paint_kits\"\n"
        "  {\n"
        "    \"9999\" { \"name\" \"cu_ak47_test\" \"description_tag\" \"#PaintKit_cu_ak47_test_Tag\" \"wear_remap_min\" \"0.02\" \"wear_remap_max\" \"0.85\" }\n"
        "  }\n"
        "  \"sticker_kits\"\n"
        "  {\n"
        "    \"777\" { \"name\" \"test_holo\" \"item_name\" \"#StickerKit_test_holo\" \"item_rarity\" \"immortal\" \"sticker_material\" \"test/test_holo\" }\n"
        "  }\n"
        "  \"keychain_definitions\"\n"
        "  {\n"
        "    \"88\" { \"name\" \"kc_test\" \"loc_name\" \"#Keychain_test\" \"item_rarity\" \"legendary\" }\n"
        "  }\n"
        "  \"alternate_icons2\"\n"
        "  {\n"
        "    \"weapon_icons\"\n"
        "    {\n"
        "      \"0\" { \"icon_path\" \"econ/default_generated/weapon_ak47_cu_ak47_test_light\" }\n"
        "    }\n"
        "  }\n"
        "}\n";

    assert(catalog.ParseItemsGameText(itemsGame));

    const auto* ak = catalog.FindWeaponByDefIndex(7);
    assert(ak != nullptr && ak->displayName == "AK-47");

    const auto* pk = catalog.FindPaintKit(9999);
    assert(pk != nullptr);
    assert(pk->displayName == "Kizil Ejder");
    assert(pk->rarity == EconRarity::Ancient);
    assert(!pk->compatibleWeapons.empty() && pk->compatibleWeapons[0] == 7);

    const auto* st = catalog.FindSticker(777);
    assert(st != nullptr && st->displayName == "Test Holo");

    const auto* ch = catalog.FindCharm(88);
    assert(ch != nullptr && ch->displayName == "Mini AK Charm");

    std::printf("[PASS] TestEconCatalogVdfAndLocalization\n");
}

void TestInspectProtobufDecoder()
{
    // Build a real CEconItemPreviewDataBlock protobuf payload
    std::vector<uint8_t> pb;
    AppendTag(pb, 4, 0); AppendVarint(pb, 7);    // defindex = 7 (AK-47)
    AppendTag(pb, 5, 0); AppendVarint(pb, 44);   // paintindex = 44 (Case Hardened)
    AppendTag(pb, 8, 5); AppendFloat32(pb, 0.0425f); // paintwear
    AppendTag(pb, 9, 0); AppendVarint(pb, 661);  // paintseed = 661
    AppendTag(pb, 11, 0); AppendVarint(pb, 142); // StatTrak = 142
    AppendTag(pb, 12, 2); AppendVarint(pb, 7);   // customname "ONE TAP"
    const char name[] = "ONE TAP";
    pb.insert(pb.end(), name, name + 7);

    // Sticker slot 1 with offset X/Y & rotation
    std::vector<uint8_t> stickerMsg;
    AppendTag(stickerMsg, 1, 0); AppendVarint(stickerMsg, 1);
    AppendTag(stickerMsg, 2, 0); AppendVarint(stickerMsg, 76); // Titan Holo
    AppendTag(stickerMsg, 3, 5); AppendFloat32(stickerMsg, 0.12f);
    AppendTag(stickerMsg, 4, 5); AppendFloat32(stickerMsg, 1.15f);
    AppendTag(stickerMsg, 5, 5); AppendFloat32(stickerMsg, 15.0f);
    AppendTag(stickerMsg, 8, 5); AppendFloat32(stickerMsg, -0.25f);
    AppendTag(stickerMsg, 9, 5); AppendFloat32(stickerMsg, 0.10f);
    AppendTag(pb, 13, 2); AppendVarint(pb, stickerMsg.size());
    pb.insert(pb.end(), stickerMsg.begin(), stickerMsg.end());

    // Keychain / Charm
    std::vector<uint8_t> charmMsg;
    AppendTag(charmMsg, 2, 0); AppendVarint(charmMsg, 3);
    AppendTag(charmMsg, 7, 0); AppendVarint(charmMsg, 42019);
    AppendTag(charmMsg, 8, 5); AppendFloat32(charmMsg, 0.2f);
    AppendTag(charmMsg, 9, 5); AppendFloat32(charmMsg, -0.1f);
    AppendTag(charmMsg, 10, 5); AppendFloat32(charmMsg, 0.3f);
    AppendTag(pb, 20, 2); AppendVarint(pb, charmMsg.size());
    pb.insert(pb.end(), charmMsg.begin(), charmMsg.end());

    // Wrap with XOR mask key 0x5A + 4-byte trailing CRC32 placeholder
    std::vector<uint8_t> masked;
    masked.push_back(0x5A);
    for (uint8_t b : pb) masked.push_back(b ^ 0x5A);
    for (int i = 0; i < 4; ++i) masked.push_back(0xAA);

    const std::string url = "steam://rungame/730/76561202255233023/+csgo_econ_action_preview%20" + BytesToHex(masked);
    const auto decoded = InspectCodec::DecodeInspectLink(url);
    assert(decoded.has_value());
    assert(decoded->defIndex == 7);
    assert(decoded->paintKit == 44);
    assert(std::fabs(decoded->wear - 0.0425f) < 0.0001f);
    assert(decoded->seed == 661);
    assert(decoded->hasStatTrak && decoded->statTrakKills == 142);
    assert(decoded->customName == "ONE TAP");
    assert(decoded->stickers[1].id == 76);
    assert(std::fabs(decoded->stickers[1].rotation - 15.0f) < 0.01f);
    assert(std::fabs(decoded->stickers[1].offsetX - (-0.25f)) < 0.01f);
    assert(decoded->charm.id == 3 && decoded->charm.seed == 42019);
    assert(std::fabs(decoded->charm.offsetZ - 0.3f) < 0.01f);

    std::printf("[PASS] TestInspectProtobufDecoder\n");
}

void TestShareCodeRoundTrip()
{
    LoadoutProfile prof;
    prof.extrasT.knifeDef = 507;
    prof.extrasT.knifePaint = 415;
    prof.extrasT.knifeSeed = 321;
    prof.extrasT.knifeWear = 0.0210f;
    prof.extrasT.gloveDef = 5030;
    prof.extrasT.glovePaint = 10037;
    prof.extrasT.gloveWear = 0.1450f;
    prof.extrasT.musicKit = 42;
    prof.extrasT.pinId = 896;
    prof.extrasT.graffitiId = 1654;

    WeaponSkinConfig ak;
    ak.defIndex = 7;
    ak.paintKit = 44;
    ak.seed = 661;
    ak.wear = 0.0420f;
    prof.weaponsT[7] = ak;

    const std::string code = InspectCodec::EncodeShareCode(prof);
    assert(code.rfind("S2M-", 0) == 0);

    const auto decoded = InspectCodec::DecodeShareCode(code);
    assert(decoded.has_value());
    assert(decoded->extrasT.knifeDef == 507);
    assert(decoded->extrasT.knifePaint == 415);
    assert(decoded->extrasT.knifeSeed == 321);
    assert(std::fabs(decoded->extrasT.knifeWear - 0.0210f) < 0.001f);
    assert(decoded->extrasT.gloveDef == 5030);
    assert(decoded->extrasT.musicKit == 42);
    assert(decoded->weaponsT.at(7).paintKit == 44);
    assert(decoded->weaponsT.at(7).seed == 661);

    // Corrupt code must fail CRC16 check
    std::string badCode = code;
    badCode.back() = (badCode.back() == 'A') ? 'B' : 'A';
    assert(!InspectCodec::DecodeShareCode(badCode).has_value());

    std::printf("[PASS] TestShareCodeRoundTrip\n");
}

void TestMapRulesWildcardMatching()
{
    ConfigManager cfg;
    MapRule jbRule;
    jbRule.pattern = "jb_*";
    jbRule.disabledCategories = { SkinCategory::Agents };
    jbRule.allowCustomModels = false;

    MapRule exactRule;
    exactRule.pattern = "de_mirage";
    exactRule.disabledCategories = { SkinCategory::Graffiti };
    exactRule.allowCustomModels = true;

    cfg.SetRulesForTest({ jbRule, exactRule });

    assert(!cfg.IsCategoryAllowedOnMap("jb_oasis_v3", SkinCategory::Agents));
    assert(!cfg.IsCategoryAllowedOnMap("jb_oasis_v3", SkinCategory::WorkshopModels));
    assert(cfg.IsCategoryAllowedOnMap("jb_oasis_v3", SkinCategory::Knives));

    assert(cfg.IsCategoryAllowedOnMap("de_mirage", SkinCategory::Agents));
    assert(!cfg.IsCategoryAllowedOnMap("de_mirage", SkinCategory::Graffiti));
    assert(cfg.IsCategoryAllowedOnMap("de_dust2", SkinCategory::Graffiti));

    std::printf("[PASS] TestMapRulesWildcardMatching\n");
}

void TestEconSha256HashMatchesVcss()
{
    assert(EconCatalog::ComputeEconCssClass("characters/customplayer_ct_map_based") == "econ-1cee74764436");
    assert(EconCatalog::ComputeEconCssClass("econ/characters/customplayer_ctm_diver_varianta") == "econ-bb3187d9d680");
    assert(EconCatalog::ComputeEconCssClass("weapons/base_weapons/weapon_ak47") == "econ-6d976138908c");
    assert(EconCatalog::ComputeEconCssClass("stickers/alyx/art_vort") == "econ-bb9ea6c41a1d");
    assert(EconCatalog::ComputeEconCssClass("") == "");
    std::printf("[PASS] TestEconSha256HashMatchesVcss\n");
}

void TestAgentNormalizationAndLegacyWeaponMatch()
{
    EconCatalog catalog;
    const std::string itemsGame =
        "\"items_game\"\n"
        "{\n"
        "  \"items\"\n"
        "  {\n"
        "    \"16\" { \"name\" \"weapon_m4a1\" \"item_name\" \"M4A4\" }\n"
        "    \"60\" { \"name\" \"weapon_m4a1_silencer\" \"item_name\" \"M4A1-S\" }\n"
        "    \"4726\"\n"
        "    {\n"
        "      \"name\" \"customplayer_tm_professional_varf\"\n"
        "      \"prefab\" \"customplayertradable\"\n"
        "      \"item_name\" \"Sir Bloody Miami Darryl\"\n"
        "      \"model_player\" \"characters\\\\models\\\\tm_professional\\\\tm_professional_varf\"\n"
        "      \"image_inventory\" \"econ/characters/customplayer_tm_professional_varf\"\n"
        "    }\n"
        "  }\n"
        "  \"paint_kits_rarity\"\n"
        "  {\n"
        "    \"cu_m4a1s_printstream\" \"ancient\"\n"
        "    \"cu_m4a4_asiimov\" \"ancient\"\n"
        "  }\n"
        "  \"paint_kits\"\n"
        "  {\n"
        "    \"984\" { \"name\" \"cu_m4a1s_printstream\" \"description_tag\" \"Printstream\" \"use_legacy_model\" \"0\" }\n"
        "    \"255\" { \"name\" \"cu_m4a4_asiimov\" \"description_tag\" \"Asiimov\" \"use_legacy_model\" \"1\" }\n"
        "  }\n"
        "  \"sticker_kits\"\n"
        "  {\n"
        "    \"76\" { \"name\" \"titan_holo\" \"item_name\" \"Titan Holo\" \"sticker_material\" \"emskatowice2014/titan_holo\" }\n"
        "    \"4601\" { \"name\" \"patch_test\" \"item_name\" \"Test Patch\" \"patch_material\" \"patch_test\" }\n"
        "    \"1654\" { \"name\" \"spray_test\" \"item_name\" \"Test Spray\" \"sticker_material\" \"spray_test\" }\n"
        "  }\n"
        "  \"alternate_icons2\"\n"
        "  {\n"
        "    \"weapon_icons\"\n"
        "    {\n"
        "      \"0\" { \"icon_path\" \"econ/default_generated/weapon_m4a1_silencer_cu_m4a1s_printstream_light\" }\n"
        "      \"1\" { \"icon_path\" \"econ/default_generated/weapon_m4a1_cu_m4a4_asiimov_light\" }\n"
        "    }\n"
        "  }\n"
        "}\n";

    auto reader = [&](std::string_view rel, std::string& out) -> bool {
        if (rel == "scripts/items/items_game.txt") { out = itemsGame; return true; }
        return false;
    };

    assert(catalog.LoadWithReader(reader, "scripts/items/items_game.txt", "resource", { "turkish" }, {}));
    assert(catalog.Agents().size() == 1);
    assert(catalog.Agents()[0].modelPath == "characters/models/tm_professional/tm_professional_varf.vmdl");
    assert((catalog.Agents()[0].teamMask & 1) != 0);

    const auto precache = catalog.GetAllPrecacheModelPaths();
    assert(precache.size() == 1 && precache[0] == "characters/models/tm_professional/tm_professional_varf.vmdl");

    const auto* m4a1s = catalog.FindPaintKit(984);
    const auto* m4a4 = catalog.FindPaintKit(255);
    assert(m4a1s && !m4a1s->useLegacyModel);
    assert(m4a1s->compatibleWeapons.size() == 1 && m4a1s->compatibleWeapons[0] == 60);
    assert(m4a4 && m4a4->useLegacyModel);
    assert(m4a4->compatibleWeapons.size() == 1 && m4a4->compatibleWeapons[0] == 16);

    assert(catalog.Stickers().size() == 1 && catalog.Stickers()[0].imageKey == "stickers/emskatowice2014/titan_holo");
    assert(catalog.Patches().size() == 1 && catalog.Patches()[0].imageKey == "patches/patch_test");
    assert(catalog.Graffiti().size() == 1 && catalog.Graffiti()[0].imageKey == "stickers/spray_test");

    assert(EconCatalog::NormalizeAgentModelPath("agents/models/ctm_swat/ctm_swat_variantk.vmdl") ==
           "agents/models/ctm_swat/ctm_swat_variantk.vmdl");
    assert(EconCatalog::NormalizeAgentModelPath("characters/models/agents/models/ctm_swat/ctm_swat_variantk.vmdl_c") ==
           "agents/models/ctm_swat/ctm_swat_variantk.vmdl");
    assert(EconCatalog::NormalizeAgentModelPath("characters\\models\\tm_professional\\tm_professional_varf") ==
           "characters/models/tm_professional/tm_professional_varf.vmdl");

    EconCatalog agentCatalog;
    const std::string modernAgentItems =
        "\"items_game\"\n"
        "{\n"
        "  \"items\"\n"
        "  {\n"
        "    \"7\" { \"name\" \"weapon_ak47\" \"item_name\" \"AK-47\" }\n"
        "    \"4756\"\n"
        "    {\n"
        "      \"name\" \"customplayer_ctm_swat_variantk\"\n"
        "      \"prefab\" \"customplayertradable\"\n"
        "      \"item_name\" \"Farlow\"\n"
        "      \"model_player\" \"agents/models/ctm_swat/ctm_swat_variantk.vmdl\"\n"
        "    }\n"
        "  }\n"
        "}\n";
    assert(agentCatalog.ParseItemsGameText(modernAgentItems));
    assert(agentCatalog.Agents().size() == 1);
    assert(agentCatalog.Agents()[0].modelPath == "agents/models/ctm_swat/ctm_swat_variantk.vmdl");

    agentCatalog.ResolveModelPathsWithFs([](std::string_view path) {
        return path == "characters/models/ctm_swat/ctm_swat_variantk.vmdl_c";
    });
    assert(agentCatalog.Agents()[0].modelPath == "characters/models/ctm_swat/ctm_swat_variantk.vmdl");

    agentCatalog.ResolveModelPathsWithFs([](std::string_view path) {
        return path == "agents/models/ctm_swat/ctm_swat_variantk.vmdl_c";
    });
    assert(agentCatalog.Agents()[0].modelPath == "agents/models/ctm_swat/ctm_swat_variantk.vmdl");

    std::printf("[PASS] TestAgentNormalizationAndLegacyWeaponMatch\n");
}

void TestArmoryRarityAndMusicInternalName()
{
    EconCatalog catalog;
    const std::string itemsGame =
        "\"items_game\"\n"
        "{\n"
        "  \"items\"\n"
        "  {\n"
        "    \"7\" { \"name\" \"weapon_ak47\" \"item_name\" \"AK-47\" }\n"
        "    \"4726\" { \"name\" \"customplayer_tm_professional_varf\" \"prefab\" \"customplayertradable\" \"item_name\" \"Miami Darryl\" \"item_rarity\" \"ancient\" \"model_player\" \"characters/models/tm_professional/tm_professional_varf.vmdl\" }\n"
        "  }\n"
        "  \"paint_kits_rarity\"\n"
        "  {\n"
        "    \"cu_ak47_classified\" \"legendary\"\n"
        "  }\n"
        "  \"paint_kits\"\n"
        "  {\n"
        "    \"555\" { \"name\" \"cu_ak47_classified\" \"description_tag\" \"Classified Skin\" }\n"
        "  }\n"
        "  \"sticker_kits\"\n"
        "  {\n"
        "    \"888\" { \"name\" \"ems_holo_test\" \"item_name\" \"EMS Holo\" \"item_rarity\" \"mythical\" \"sticker_material\" \"ems/holo_test\" }\n"
        "  }\n"
        "  \"music_definitions\"\n"
        "  {\n"
        "    \"42\" { \"name\" \"theverkkars_01\" \"loc_name\" \"EZ4ENCE\" \"image_inventory\" \"econ/music_kits/theverkkars_01\" }\n"
        "  }\n"
        "}\n";

    assert(catalog.ParseItemsGameText(itemsGame));
    const auto* ag = catalog.FindAgentByDefIndex(4726);
    assert(ag != nullptr && ag->rarity == EconRarity::Ancient);

    const auto* pk = catalog.FindPaintKit(555);
    assert(pk != nullptr && pk->rarity == EconRarity::Legendary);

    const auto* st = catalog.FindSticker(888);
    assert(st != nullptr && st->rarity == EconRarity::Mythical);

    const auto* mk = catalog.FindMusicKit(42);
    assert(mk != nullptr && mk->internalName == "theverkkars_01" && mk->imageKey == "music_kits/theverkkars_01");

    std::printf("[PASS] TestArmoryRarityAndMusicInternalName\n");
}

void TestTwoPassRarityGloveFilteringAndVpkIcons()
{
    EconCatalog catalog;
    // paint_kits intentionally placed BEFORE paint_kits_rarity (matching live CS2 items_game.txt)
    const std::string itemsGame =
        "\"items_game\"\n"
        "{\n"
        "  \"prefabs\"\n"
        "  {\n"
        "    \"hands_base\" { \"prefab\" \"hands\" }\n"
        "    \"hands_paintable_prefab\" { \"prefab\" \"hands_paintable\" }\n"
        "  }\n"
        "  \"items\"\n"
        "  {\n"
        "    \"16\" { \"name\" \"weapon_m4a1\" \"item_name\" \"M4A4\" }\n"
        "    \"60\" { \"name\" \"weapon_m4a1_silencer\" \"item_name\" \"M4A1-S\" }\n"
        "    \"507\" { \"name\" \"weapon_knife_karambit\" \"prefab\" \"melee_unusual\" \"item_name\" \"Karambit\" }\n"
        "    \"5028\" { \"name\" \"t_gloves\" \"prefab\" \"hands\" \"baseitem\" \"1\" \"item_name\" \"Default T Gloves\" }\n"
        "    \"5029\" { \"name\" \"ct_gloves\" \"prefab\" \"hands\" \"baseitem\" \"1\" \"item_name\" \"Default CT Gloves\" }\n"
        "    \"4725\" { \"name\" \"studded_brokenfang_gloves\" \"prefab\" \"hands_paintable\" \"item_name\" \"Broken Fang Gloves\" }\n"
        "    \"5030\" { \"name\" \"sporty_gloves\" \"prefab\" \"hands_paintable\" \"item_name\" \"Sport Gloves\" }\n"
        "    \"896\" { \"name\" \"collectible_pin_inferno2\" \"prefab\" \"attendance_pin\" \"item_name\" \"Inferno 2 Pin\" \"image_inventory\" \"econ/status_icons/collectible_pin_inferno2\" }\n"
        "  }\n"
        "  \"paint_kits\"\n"
        "  {\n"
        "    \"44\" { \"name\" \"aq_oiled\" \"description_tag\" \"Case Hardened\" }\n"
        "    \"9991\" { \"name\" \"internal_unreleased_kit\" \"description_tag\" \"#Unreleased_Tag\" }\n"
        "    \"10037\" { \"name\" \"sporty_light_blue\" \"description_tag\" \"Pandora Box\" }\n"
        "    \"10073\" { \"name\" \"operation10_floral\" \"description_tag\" \"Jade\" }\n"
        "  }\n"
        "  \"paint_kits_rarity\"\n"
        "  {\n"
        "    \"aq_oiled\" \"legendary\"\n"
        "    \"sporty_light_blue\" \"immortal\"\n"
        "    \"operation10_floral\" \"immortal\"\n"
        "  }\n"
        "  \"sticker_kits\"\n"
        "  {\n"
        "    \"1\" { \"name\" \"no_mat_entry\" \"item_name\" \"Broken Sticker\" }\n"
        "    \"2\" { \"name\" \"valid_sticker\" \"item_name\" \"Valid Sticker\" \"sticker_material\" \"ems/valid\" }\n"
        "  }\n"
        "}\n";

    assert(catalog.ParseItemsGameText(itemsGame));

    // Unreleased paint kit without rarity must be filtered out
    assert(catalog.FindPaintKit(9991) == nullptr);
    const auto* ch = catalog.FindPaintKit(44);
    assert(ch != nullptr && ch->rarity == EconRarity::Legendary);

    // Default t_gloves / ct_gloves must be excluded, Broken Fang (4725) must be included
    assert(catalog.FindWeaponByDefIndex(5028) == nullptr);
    assert(catalog.FindWeaponByDefIndex(5029) == nullptr);
    assert(catalog.FindWeaponByDefIndex(4725) != nullptr);
    assert(catalog.FindWeaponByDefIndex(5030) != nullptr);

    // Empty-material stickers must be skipped
    assert(catalog.Stickers().size() == 1 && catalog.Stickers()[0].id == 2);

    // Pin lookup must work via FindPinByDefIndex
    const auto* pin = catalog.FindPinByDefIndex(896);
    assert(pin != nullptr && pin->displayName == "Inferno 2 Pin");

    // VPK default_generated longest-prefix matching + strict compatibility
    catalog.IndexDefaultGeneratedIcons({
        "panorama/images/econ/default_generated/weapon_m4a1_silencer_aq_oiled_light_png.vtex_c",
        "panorama/images/econ/default_generated/sporty_gloves_sporty_light_blue_light_png.vtex_c",
        "panorama/images/econ/default_generated/studded_brokenfang_gloves_operation10_floral_light_png.vtex_c"
    });

    const auto m4a1sPaints = catalog.GetPaintsForWeapon(60, false);
    assert(m4a1sPaints.size() == 1 && m4a1sPaints[0]->id == 44);
    assert(catalog.GetPaintsForWeapon(16, false).empty());
    assert(catalog.GetPaintsForWeapon(5030, false).size() == 1 && catalog.GetPaintsForWeapon(5030, false)[0]->id == 10037);
    assert(catalog.GetPaintsForWeapon(4725, false).size() == 1 && catalog.GetPaintsForWeapon(4725, false)[0]->id == 10073);

    // Even with fallback enabled, glove paintkits (>= 10000) never leak to weapons and weapon kits never leak to gloves
    const auto m4a4Fallback = catalog.GetPaintsForWeapon(16, true);
    for (const auto* pk : m4a4Fallback)
        assert(pk->id < 10000);

    // Glove base preview (paint=0) must never return an empty class
    assert(!catalog.GetWeaponSkinIconClass(5030, 0).empty());

    std::printf("[PASS] TestTwoPassRarityGloveFilteringAndVpkIcons\n");
}

void TestItemSetsClientLootListsAndFullCatalog()
{
    EconCatalog catalog;
    // Simulates modern CS2 dedicated server items_game.txt: NO alternate_icons2, NO VPK icon scan.
    // Includes VDF conditional tags [$WIN32], inherited prefabs, default knives, item_sets & client_loot_lists.
    const std::string itemsGame =
        "\"items_game\"\n"
        "{\n"
        "  \"prefabs\"\n"
        "  {\n"
        "    \"hands_custom_wrap\" { \"prefab\" \"hands_paintable\" }\n"
        "  }\n"
        "  \"items\"\n"
        "  {\n"
        "    \"7\"   { \"name\" \"weapon_ak47\" \"item_name\" \"AK-47\" [$WIN32] }\n"
        "    \"9\"   { \"name\" \"weapon_awp\" \"item_name\" \"AWP\" }\n"
        "    \"42\"  { \"name\" \"weapon_knife\" \"prefab\" \"melee\" \"baseitem\" \"1\" \"item_name\" \"Knife\" }\n"
        "    \"59\"  { \"name\" \"weapon_knife_t\" \"prefab\" \"melee\" \"baseitem\" \"1\" \"item_name\" \"Knife T\" }\n"
        "    \"507\" { \"name\" \"weapon_knife_karambit\" \"prefab\" \"melee_unusual\" \"item_name\" \"Karambit\" }\n"
        "    \"5030\" { \"name\" \"sporty_gloves\" \"prefab\" \"hands_custom_wrap\" \"item_name\" \"Sport Gloves\" }\n"
        "    \"5034\" { \"name\" \"specialist_gloves\" \"prefab\" \"hands_paintable\" \"item_name\" \"Specialist Gloves\" }\n"
        "  }\n"
        "  \"paint_kits\"\n"
        "  {\n"
        "    \"279\"   { \"name\" \"cu_awp_asimov\" \"description_tag\" \"Asiimov\" \"use_legacy_model\" \"1\" }\n"
        "    \"282\"   { \"name\" \"cu_ak47_cobra\" \"description_tag\" \"Redline\" \"use_legacy_model\" \"1\" }\n"
        "    \"415\"   { \"name\" \"am_ruby_marbleized\" \"description_tag\" \"Doppler\" }\n"
        "    \"419\"   { \"name\" \"am_doppler_phase2\" \"description_tag\" \"Doppler\" }\n"
        "    \"10037\" { \"name\" \"sporty_light_blue\" \"description_tag\" \"Pandora's Box\" }\n"
        "    \"10033\" { \"name\" \"specialist_kimono_diamonds_red\" \"description_tag\" \"Crimson Kimono\" }\n"
        "  }\n"
        "  \"paint_kits_rarity\"\n"
        "  {\n"
        "    \"cu_awp_asimov\" \"ancient\"\n"
        "    \"cu_ak47_cobra\" \"legendary\"\n"
        "    \"am_ruby_marbleized\" \"immortal\"\n"
        "    \"am_doppler_phase2\" \"immortal\"\n"
        "    \"sporty_light_blue\" \"immortal\"\n"
        "    \"specialist_kimono_diamonds_red\" \"immortal\"\n"
        "  }\n"
        "  \"item_sets\"\n"
        "  {\n"
        "    \"set_phoenix\"\n"
        "    {\n"
        "      \"items\"\n"
        "      {\n"
        "        \"[cu_awp_asimov]weapon_awp\" \"1\"\n"
        "        \"[cu_ak47_cobra]weapon_ak47\" \"1\"\n"
        "      }\n"
        "    }\n"
        "  }\n"
        "  \"client_loot_lists\"\n"
        "  {\n"
        "    \"crate_chroma_unusual\"\n"
        "    {\n"
        "      \"[am_ruby_marbleized]weapon_knife_karambit\" \"1\"\n"
        "      \"[am_doppler_phase2]weapon_knife_karambit\" \"1\"\n"
        "    }\n"
        "    \"crate_glove_unusual\"\n"
        "    {\n"
        "      \"[sporty_light_blue]sporty_gloves\" \"1\"\n"
        "      \"[specialist_kimono_diamonds_red]specialist_gloves\" \"1\"\n"
        "    }\n"
        "  }\n"
        "}\n";

    assert(catalog.ParseItemsGameText(itemsGame));

    // Default knives must NOT leak into regular weapons list
    assert(catalog.FindWeaponByDefIndex(42) == nullptr);
    assert(catalog.FindWeaponByDefIndex(59) == nullptr);
    assert(catalog.Weapons().size() == 2);

    // Inherited glove prefab must be detected
    assert(catalog.Gloves().size() == 2);
    assert(catalog.HasAnyPaintCompatibility());
    assert(catalog.CountCompatiblePaintLinks() == 6);

    // Doppler phases must be cleanly disambiguated
    const auto* ruby = catalog.FindPaintKit(415);
    const auto* p2 = catalog.FindPaintKit(419);
    assert(ruby && ruby->displayName == "Doppler (Ruby)");
    assert(p2 && p2->displayName == "Doppler (Phase 2)");

    // Standard view: each weapon/knife/glove sees ONLY its official skins
    const auto akStd = catalog.GetPaintsForWeapon(7, false);
    assert(akStd.size() == 1 && akStd[0]->id == 282);
    const auto karambitStd = catalog.GetPaintsForWeapon(507, false);
    assert(karambitStd.size() == 2);
    const auto sportStd = catalog.GetPaintsForWeapon(5030, false);
    assert(sportStd.size() == 1 && sportStd[0]->id == 10037);

    // Full Catalog view ("Tum Katalogu Goster"): unlocks ALL weapon+knife skins on any weapon/knife (e.g. Karambit | Asiimov)
    const auto karambitAll = catalog.GetAllPaintsForWeapon(507);
    assert(karambitAll.size() == 4); // Asiimov, Redline, Doppler Ruby, Doppler Phase 2 (no glove kits!)
    bool foundAsiimovOnKarambit = false;
    for (const auto* pk : karambitAll)
    {
        assert(pk->id < 10000);
        if (pk->id == 279) foundAsiimovOnKarambit = true;
    }
    assert(foundAsiimovOnKarambit);

    const auto akAll = catalog.GetAllPaintsForWeapon(7);
    assert(akAll.size() == 4);
    for (const auto* pk : akAll)
        assert(pk->id < 10000);

    // Gloves Full Catalog unlocks all glove finishes across glove models, never weapon finishes
    const auto sportAll = catalog.GetAllPaintsForWeapon(5030);
    assert(sportAll.size() == 2);
    for (const auto* pk : sportAll)
        assert(pk->id >= 10000);

    // Cross-weapon icon fallback: Karambit | Asiimov reuses official AWP Asiimov econ icon class (exists in econ_thumbs.vcss)
    const std::string awpAsiimovIcon = catalog.GetWeaponSkinIconClass(9, 279, false);
    const std::string karambitAsiimovIcon = catalog.GetWeaponSkinIconClass(507, 279, false);
    assert(!awpAsiimovIcon.empty());
    assert(karambitAsiimovIcon == awpAsiimovIcon);

    // Invalid / negative paintkit IDs safely fall back to base weapon icon
    const std::string baseKarambitIcon = catalog.GetBaseWeaponIconClass(507);
    assert(catalog.GetWeaponSkinIconClass(507, 999999, false) == baseKarambitIcon);
    assert(catalog.GetWeaponSkinIconClass(507, -10, false) == baseKarambitIcon);

    std::printf("[PASS] TestItemSetsClientLootListsAndFullCatalog\n");
}

} // namespace

int main()
{
    TestEconCatalogVdfAndLocalization();
    TestInspectProtobufDecoder();
    TestShareCodeRoundTrip();
    TestMapRulesWildcardMatching();
    TestEconSha256HashMatchesVcss();
    TestAgentNormalizationAndLegacyWeaponMatch();
    TestArmoryRarityAndMusicInternalName();
    TestTwoPassRarityGloveFilteringAndVpkIcons();
    TestItemSetsClientLootListsAndFullCatalog();
    std::printf("All s2m_weaponskins core unit tests passed.\n");
    return 0;
}
