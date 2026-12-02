#include "studio_3d.h"

#include <const.h>
#include <entity2/entitykeyvalues.h>
#include <in_buttons.h>
#include <source2mod/ISource2ModEntities.h>
#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/ISource2ModScheduler.h>
#include <source2mod/ISource2ModTransmit.h>
#include <source2mod/sdk/game/shared/movedata.h>
#include <source2mod/sdk/game/shared/usercmd.h>
#include <source2mod/sdk/schema/classes/CBaseEntity.h>
#include <source2mod/sdk/schema/classes/CBaseModelEntity.h>
#include <source2mod/sdk/schema/classes/CBasePlayerWeapon.h>
#include <source2mod/sdk/schema/classes/CBodyComponent.h>
#include <source2mod/sdk/schema/classes/CCollisionProperty.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>
#include <source2mod/sdk/schema/classes/CCSPlayerPawn.h>
#include <source2mod/sdk/schema/classes/CCSPlayer_MovementServices.h>
#include <source2mod/sdk/schema/classes/CDynamicProp.h>
#include <source2mod/sdk/schema/classes/CEconEntity.h>
#include <source2mod/sdk/schema/classes/CGameSceneNode.h>
#include <source2mod/sdk/schema/classes/CPlayer_CameraServices.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

SOURCE2MOD_GLOBALVARS();

namespace s2m_weaponskins
{

namespace
{

constexpr float kDeg2Rad = 3.1415926535f / 180.0f;
constexpr float kRad2Deg = 180.0f / 3.1415926535f;
constexpr const char* kCameraPropModel = "models/chicken/chicken.vmdl";

float NormalizeAngleDelta(float deg)
{
    return std::remainder(deg, 360.0f);
}

Vector ForwardFromAngles(const QAngle& ang)
{
    const float pitch = ang.x * kDeg2Rad;
    const float yaw = ang.y * kDeg2Rad;
    return Vector(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), -std::sin(pitch));
}

Vector RightFromYaw(float yawDeg)
{
    const float yaw = yawDeg * kDeg2Rad;
    return Vector(std::sin(yaw), -std::cos(yaw), 0.0f);
}

QAngle LookAngles(const Vector& from, const Vector& to)
{
    const Vector dir = to - from;
    const float horiz = std::sqrt(dir.x * dir.x + dir.y * dir.y);
    const float pitch = std::atan2(-dir.z, std::max(0.001f, horiz)) * kRad2Deg;
    const float yaw = std::atan2(dir.y, dir.x) * kRad2Deg;
    return QAngle(pitch, yaw, 0.0f);
}

bool IsKnifeDef(uint16_t defIndex)
{
    return defIndex == 42 || defIndex == 59 || (defIndex >= 500 && defIndex < 5000);
}

} // namespace

void Studio3D::Initialize(ConfigManager* config,
                          EconCatalog* catalog,
                          SkinApplier* applier,
                          StorageManager* storage,
                          DamageCloseCallback onDamageClose,
                          OrbitExitCallback onOrbitExit,
                          ModelAvailableFn isModelAvailable)
{
    m_config = config;
    m_catalog = catalog;
    m_applier = applier;
    m_storage = storage;
    m_onDamageClose = std::move(onDamageClose);
    m_onOrbitExit = std::move(onOrbitExit);
    m_isModelAvailable = std::move(isModelAvailable);

    if (g_pSource2ModHooks)
    {
        m_hSetupMove = g_pSource2ModHooks->Hook(
            HookPoint::SetupMove, HookTarget::All(),
            [this](SetupMoveContext& ctx, bool post) { return OnSetupMove(ctx, post); },
            false);

        m_hWeaponPickup = g_pSource2ModHooks->Hook(
            HookPoint::WeaponPickup, HookTarget::All(),
            [this](WeaponPickupContext& ctx, bool post) { return OnWeaponPickup(ctx, post); },
            false);

        m_hTakeDamage = g_pSource2ModHooks->Hook(
            HookPoint::TakeDamage, HookTarget::Class("CCSPlayerPawn"),
            [this](TakeDamageContext& ctx, bool post) { return OnTakeDamage(ctx, post); },
            false);
    }
}

void Studio3D::Shutdown()
{
    OnLevelShutdown();
    if (g_pSource2ModHooks)
    {
        if (m_hSetupMove) g_pSource2ModHooks->Unhook(m_hSetupMove);
        if (m_hWeaponPickup) g_pSource2ModHooks->Unhook(m_hWeaponPickup);
        if (m_hTakeDamage) g_pSource2ModHooks->Unhook(m_hTakeDamage);
    }
    m_hSetupMove = 0;
    m_hWeaponPickup = 0;
    m_hTakeDamage = 0;
}

void Studio3D::OnLevelShutdown()
{
    for (int i = 0; i < 64; ++i)
    {
        if (auto* pc = CCSPlayerController::FromSlot(i))
            RestorePlayerCamera(pc);
        DestroyPreviewEntities(i);
        const uint32_t nextGen = m_previews[i].sessionGen + 1;
        m_previews[i] = {};
        m_previews[i].sessionGen = nextGen;
    }
    m_previewEntIndices.clear();
}

void Studio3D::OnClientDisconnect(CPlayerSlot slot)
{
    const int idx = slot.Get();
    if (idx < 0 || idx >= 64) return;
    if (auto* pc = CCSPlayerController::FromSlot(idx))
        RestorePlayerCamera(pc);
    DestroyPreviewEntities(idx);
    const uint32_t nextGen = m_previews[idx].sessionGen + 1;
    m_previews[idx] = {};
    m_previews[idx].sessionGen = nextGen;
}

bool Studio3D::IsPreviewEntity(const CEntityInstance* ent) const
{
    if (m_spawningPreview)
        return true;
    if (!ent || !ent->m_pEntity)
        return false;
    return m_previewEntIndices.count(ent->GetEntityIndex().Get()) > 0;
}

bool Studio3D::IsPlayerDeadPreview(CCSPlayerController* player) const
{
    if (!player) return true;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    return !pawn || !pawn->IsAlive();
}

void Studio3D::DestroyPreviewEntities(int idx)
{
    if (idx < 0 || idx >= 64) return;
    auto& pv = m_previews[idx];
    ++pv.sessionGen;

    if (pv.weaponEntIndex >= 0)
    {
        m_previewEntIndices.erase(pv.weaponEntIndex);
        pv.weaponEntIndex = -1;
    }
    if (auto* w = pv.weaponEntity.Get())
        w->Remove();
    pv.weaponEntity = {};

    if (pv.cameraEntIndex >= 0)
    {
        m_previewEntIndices.erase(pv.cameraEntIndex);
        pv.cameraEntIndex = -1;
    }
    if (auto* c = pv.cameraEntity.Get())
        c->Remove();
    pv.cameraEntity = {};

    pv.lastDefIndex = 0;
    pv.lastCustomModelId.clear();
}

void Studio3D::RestorePlayerCamera(CCSPlayerController* player)
{
    if (!player) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn) return;
    if (auto* cam = pawn->m_pCameraServices())
    {
        if (cam->m_hViewEntity().Get() != nullptr)
        {
            cam->m_hViewEntity = CHandle<CBaseEntity>();
            cam->m_hViewEntity.NetworkStateChanged();
        }
    }
}

StudioPreviewMode Studio3D::ResolveDesiredMode(CCSPlayerController* player, const PlayerSkinState& state) const
{
    if (IsPlayerDeadPreview(player))
        return StudioPreviewMode::None;

    if (m_config && !m_config->Config().studio.enable3dPreview)
        return StudioPreviewMode::FirstPerson;

    if (state.ui.firstPersonMode || state.ui.category == SkinCategory::Gloves)
        return StudioPreviewMode::FirstPerson;

    if (state.ui.category == SkinCategory::Agents ||
        (state.ui.category == SkinCategory::MusicKits && state.ui.extrasSubTab == 2))
        return StudioPreviewMode::AgentOrbit;

    return StudioPreviewMode::WeaponShowcase;
}

WeaponSkinConfig Studio3D::BuildActiveShowcaseConfig(const PlayerSkinState& state, uint16_t& outDefIndex, bool& outIsKnife) const
{
    if (state.ui.category == SkinCategory::Knives)
    {
        outIsKnife = true;
        outDefIndex = state.ui.draftExtras.knifeDef > 0
                          ? state.ui.draftExtras.knifeDef
                          : (state.ui.editingKnifeDef > 0 ? state.ui.editingKnifeDef : 507);
        WeaponSkinConfig cfg;
        cfg.defIndex = outDefIndex;
        cfg.paintKit = state.ui.draftExtras.knifePaint;
        cfg.seed = state.ui.draftExtras.knifeSeed;
        cfg.wear = state.ui.draftExtras.knifeWear;
        cfg.statTrakEnabled = state.ui.draftExtras.knifeStatTrak;
        cfg.statTrakKills = state.ui.draftExtras.knifeStatTrakKills;
        std::snprintf(cfg.nameTag, sizeof(cfg.nameTag), "%s", state.ui.draftExtras.knifeNameTag);
        std::snprintf(cfg.customModelId, sizeof(cfg.customModelId), "%s", state.ui.draftExtras.customKnifeModelId);
        return cfg;
    }

    if (state.ui.category == SkinCategory::WorkshopModels && state.ui.draftExtras.customKnifeModelId[0] != '\0')
    {
        outIsKnife = true;
        outDefIndex = 507;
        WeaponSkinConfig cfg;
        cfg.defIndex = outDefIndex;
        std::snprintf(cfg.customModelId, sizeof(cfg.customModelId), "%s", state.ui.draftExtras.customKnifeModelId);
        return cfg;
    }

    outIsKnife = IsKnifeDef(state.ui.editingDefIndex);
    outDefIndex = state.ui.editingDefIndex > 0 ? state.ui.editingDefIndex : 7;
    WeaponSkinConfig cfg = state.ui.draftWeapon;
    cfg.defIndex = outDefIndex;
    return cfg;
}

bool Studio3D::EnsureCameraEntity(CCSPlayerController* player, int idx)
{
    if (!player || !g_pSource2ModEntities || !g_pSource2ModTransmit) return false;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return false;
    auto* camSvc = pawn->m_pCameraServices();
    if (!camSvc) return false;

    auto& pv = m_previews[idx];
    CBaseEntity* camEnt = pv.cameraEntity.Get();
    if (!camEnt)
    {
        if (m_isModelAvailable && !m_isModelAvailable(kCameraPropModel))
            return false;

        auto spawnCameraProp = [&](const char* classname) -> CBaseEntity* {
            CEntityKeyValues* kv = g_pSource2ModEntities->CreateEntityKeyValues(classname, &pv.anchorEye, &pv.anchorView);
            if (!kv) return nullptr;
            kv->SetString("model", kCameraPropModel);
            kv->SetInt("solid", 0);
            kv->SetBool("disableshadows", true);
            m_spawningPreview = true;
            CBaseEntity* ent = g_pSource2ModEntities->SpawnEntityByClassname(classname, kv);
            m_spawningPreview = false;
            return ent;
        };

        camEnt = spawnCameraProp("prop_dynamic");
        if (!camEnt)
            camEnt = spawnCameraProp("prop_dynamic_override");
        if (!camEnt || !camEnt->m_pEntity)
            return false;

        auto* prop = reinterpret_cast<CDynamicProp*>(camEnt);
        prop->SetMoveType(MOVETYPE_NONE);
        prop->m_bAnimatedEveryTick = true;
        prop->m_bAnimatedEveryTick.NetworkStateChanged();
        prop->m_nRenderMode = kRenderTransAlpha;
        prop->m_nRenderMode.NetworkStateChanged();
        prop->m_clrRender = Color(255, 255, 255, 1);
        prop->m_clrRender.NetworkStateChanged();

        if (auto* body = prop->m_CBodyComponent(); body && body->m_pSceneNode())
        {
            body->m_pSceneNode()->m_flScale = 0.001f;
            body->m_pSceneNode()->m_flScale.NetworkStateChanged();
        }
        if (auto* col = prop->m_pCollision())
        {
            col->m_nSolidType = SOLID_NONE;
            col->m_usSolidFlags = FSOLID_NOT_SOLID;
            prop->CollisionRulesChanged();
        }

        pv.cameraEntity = camEnt->GetHandle();
        pv.cameraEntIndex = camEnt->GetEntityIndex().Get();
        m_previewEntIndices.insert(pv.cameraEntIndex);

        g_pSource2ModTransmit->HookEntity(camEnt, false);
        g_pSource2ModTransmit->SetVisible(camEnt, player->GetPlayerSlot(), true);

        if (g_pSource2ModScheduler)
        {
            const uint32_t gen = pv.sessionGen;
            const CHandle<CCSPlayerController> hPlayer = player->GetHandle();
            const CHandle<CBaseEntity> hCam = pv.cameraEntity;
            g_pSource2ModScheduler->NextFrame([this, idx, gen, hPlayer, hCam]() {
                if (idx < 0 || idx >= 64) return;
                const auto& curPv = m_previews[idx];
                if (!curPv.active || curPv.sessionGen != gen ||
                    curPv.mode == StudioPreviewMode::None || curPv.mode == StudioPreviewMode::FirstPerson)
                    return;

                auto* p = hPlayer.Get();
                auto* pawnNow = p ? p->GetPlayerPawn() : nullptr;
                auto* c = hCam.Get();
                if (!pawnNow || !pawnNow->IsAlive() || !c || curPv.cameraEntity.Get() != c)
                    return;

                if (auto* svc = pawnNow->m_pCameraServices(); svc && svc->m_hViewEntity().Get() != c)
                {
                    svc->m_hViewEntity = hCam;
                    svc->m_hViewEntity.NetworkStateChanged();
                }
            });
        }
        return true;
    }

    if (camSvc->m_hViewEntity().Get() != camEnt)
    {
        camSvc->m_hViewEntity = pv.cameraEntity;
        camSvc->m_hViewEntity.NetworkStateChanged();
    }
    return true;
}

void Studio3D::RespawnShowcaseWeapon(CCSPlayerController* player, int idx, const PlayerSkinState& state)
{
    if (!player || !g_pSource2ModEntities || !g_pSource2ModTransmit)
        return;

    auto& pv = m_previews[idx];
    if (pv.weaponEntIndex >= 0)
    {
        m_previewEntIndices.erase(pv.weaponEntIndex);
        pv.weaponEntIndex = -1;
    }
    if (auto* old = pv.weaponEntity.Get())
        old->Remove();
    pv.weaponEntity = {};

    uint16_t defIndex = 7;
    bool isKnife = false;
    WeaponSkinConfig cfg = BuildActiveShowcaseConfig(state, defIndex, isKnife);

    std::string designerName = "weapon_knife";
    if (!isKnife)
    {
        const auto* wDef = m_catalog ? m_catalog->FindWeaponByDefIndex(defIndex) : nullptr;
        if (wDef && !wDef->designerName.empty())
        {
            designerName = wDef->designerName;
        }
        else
        {
            defIndex = 7;
            cfg.defIndex = 7;
            designerName = "weapon_ak47";
        }
    }

    const Vector fwd = ForwardFromAngles(pv.anchorView);
    const Vector pos = pv.anchorEye + fwd * pv.distance;
    const QAngle ang(0.0f, pv.anchorView.y + 90.0f + pv.yaw, 0.0f);

    CEntityKeyValues* kv = g_pSource2ModEntities->CreateEntityKeyValues(designerName.c_str(), &pos, &ang);
    if (!kv)
        return;
    char targetName[48];
    std::snprintf(targetName, sizeof(targetName), "s2m_ws_preview_%d", idx);
    kv->SetString("targetname", targetName);

    m_spawningPreview = true;
    CBaseEntity* spawned = g_pSource2ModEntities->SpawnEntityByClassname(designerName.c_str(), kv);
    m_spawningPreview = false;
    if (!spawned || !spawned->m_pEntity)
        return;

    auto* ent = reinterpret_cast<CEconEntity*>(spawned);
    pv.weaponEntity = ent->GetHandle();
    pv.weaponEntIndex = ent->GetEntityIndex().Get();
    m_previewEntIndices.insert(pv.weaponEntIndex);

    if (isKnife && defIndex >= 500)
        ent->AcceptInput("ChangeSubclass", nullptr, nullptr, std::to_string(defIndex).c_str());

    ent->SetMoveType(MOVETYPE_NONE);
    if (auto* col = ent->m_pCollision())
    {
        col->m_nSolidType = SOLID_NONE;
        col->m_usSolidFlags = FSOLID_NOT_SOLID;
        ent->CollisionRulesChanged();
    }

    g_pSource2ModTransmit->HookEntity(ent, false);
    g_pSource2ModTransmit->SetVisible(ent, player->GetPlayerSlot(), true);

    bool hasSticker = false;
    for (int i = 0; i < 5; ++i)
    {
        if (cfg.stickers[i].id > 0)
        {
            hasSticker = true;
            break;
        }
    }
    const bool hasCosmetic = (cfg.paintKit > 0 || cfg.statTrakEnabled || cfg.nameTag[0] != '\0' ||
                              cfg.charm.id > 0 || hasSticker || (isKnife && defIndex >= 500));
    if (hasCosmetic)
    {
        const uint64_t steamId = player->GetSteamID();
        const uint32_t accountId = static_cast<uint32_t>(steamId & 0xFFFFFFFFULL);
        bool useLegacy = false;
        if (cfg.paintKit > 0 && m_catalog)
        {
            if (const auto* pk = m_catalog->FindPaintKit(cfg.paintKit))
                useLegacy = pk->useLegacyModel;
        }
        SkinApplier::ApplyAttributesToEconEntity(ent, accountId, steamId, cfg, useLegacy);
    }

    if (cfg.customModelId[0] != '\0' && m_catalog && m_config)
    {
        if (const auto* cm = m_catalog->FindWorkshopModel(cfg.customModelId))
        {
            if (m_config->HasCustomModelPermission(player, *cm) &&
                (!m_isModelAvailable || m_isModelAvailable(cm->modelPath)))
            {
                ent->SetModel(cm->modelPath.c_str());
            }
        }
    }

    pv.lastDefIndex = defIndex;
    pv.lastCustomModelId = cfg.customModelId;
}

void Studio3D::PositionShowcaseAndCamera(CCSPlayerController* player, int idx, const PlayerSkinState& state)
{
    (void)state;
    if (!player) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive()) return;

    auto& pv = m_previews[idx];
    if (pv.mode == StudioPreviewMode::WeaponShowcase)
    {
        if (auto* cam = pv.cameraEntity.Get())
            cam->Teleport(&pv.anchorEye, &pv.anchorView, nullptr);

        if (auto* w = pv.weaponEntity.Get())
        {
            const Vector fwd = ForwardFromAngles(pv.anchorView);
            const Vector right = RightFromYaw(pv.anchorView.y);
            const float dist = std::clamp(pv.distance, 18.0f, 72.0f);
            const Vector pos = pv.anchorEye + fwd * dist + right * pv.shiftX + Vector(0.0f, 0.0f, -2.5f);
            const float flipOffset = pv.flipped ? 180.0f : 0.0f;
            const QAngle ang(pv.pitch, pv.anchorView.y + 90.0f + pv.yaw + flipOffset, 0.0f);
            w->Teleport(&pos, &ang, nullptr);
        }
    }
    else if (pv.mode == StudioPreviewMode::AgentOrbit)
    {
        if (auto* cam = pv.cameraEntity.Get())
        {
            const Vector pivot = pawn->GetAbsOrigin() + Vector(0.0f, 0.0f, 46.0f);
            const float dist = std::clamp(pv.distance, 52.0f, 140.0f);
            const float yaw = (pv.anchorView.y + 180.0f + pv.yaw) * kDeg2Rad;
            const float pitch = std::clamp(pv.pitch, -35.0f, 55.0f) * kDeg2Rad;

            const Vector offset(
                std::cos(pitch) * std::cos(yaw) * dist,
                std::cos(pitch) * std::sin(yaw) * dist,
                std::sin(pitch) * dist);
            const Vector camPos = pivot + offset;
            const QAngle camAng = LookAngles(camPos, pivot);
            cam->Teleport(&camPos, &camAng, nullptr);
        }
    }
}

void Studio3D::OpenSession(CCSPlayerController* player, PlayerSkinState& state)
{
    if (!player) return;
    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return;

    auto& pv = m_previews[idx];
    pv.active = true;
    ++pv.sessionGen;
    pv.orbitMode = false;
    pv.hasLastCmdAngles = false;
    pv.yaw = state.ui.previewYaw;
    pv.pitch = state.ui.previewPitch;
    pv.distance = state.ui.previewDistance;
    pv.shiftX = state.ui.previewShiftX;
    pv.flipped = state.ui.previewFlipped;
    state.ui.orbitMode = false;

    if (CCSPlayerPawn* pawn = player->GetPlayerPawn(); pawn && pawn->IsAlive())
    {
        pv.anchorEye = pawn->GetEyePosition();
        pv.anchorView = pawn->GetEyeAngles();
        if (m_config && m_config->Config().studio.freezeWhileOpen)
            pawn->AddFlags(FL_FROZEN);
    }

    UpdatePreview(player, state, true);
}

void Studio3D::CloseSession(CCSPlayerController* player)
{
    if (!player) return;
    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return;

    RestorePlayerCamera(player);
    DestroyPreviewEntities(idx);
    const uint32_t nextGen = m_previews[idx].sessionGen + 1;
    m_previews[idx] = {};
    m_previews[idx].sessionGen = nextGen;

    if (CCSPlayerPawn* pawn = player->GetPlayerPawn())
        pawn->ClearFlags(FL_FROZEN);
}

void Studio3D::UpdatePreview(CCSPlayerController* player, PlayerSkinState& state, bool respawnWeapon)
{
    if (!player) return;
    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return;

    auto& pv = m_previews[idx];
    if (!pv.active) return;

    const StudioPreviewMode desired = ResolveDesiredMode(player, state);
    if (desired != pv.mode)
    {
        if (desired == StudioPreviewMode::None || desired == StudioPreviewMode::FirstPerson)
        {
            RestorePlayerCamera(player);
            DestroyPreviewEntities(idx);
        }
        else if (desired == StudioPreviewMode::AgentOrbit)
        {
            if (pv.weaponEntIndex >= 0)
            {
                m_previewEntIndices.erase(pv.weaponEntIndex);
                pv.weaponEntIndex = -1;
            }
            if (auto* w = pv.weaponEntity.Get())
                w->Remove();
            pv.weaponEntity = {};
            pv.lastDefIndex = 0;

            if (state.ui.previewDistance < 52.0f)
                state.ui.previewDistance = 88.0f;
        }
        else if (desired == StudioPreviewMode::WeaponShowcase)
        {
            if (state.ui.previewDistance > 72.0f || state.ui.previewDistance < 18.0f)
                state.ui.previewDistance = 36.0f;
        }
        pv.mode = desired;
        respawnWeapon = true;
    }

    pv.yaw = state.ui.previewYaw;
    pv.pitch = state.ui.previewPitch;
    pv.distance = state.ui.previewDistance;
    pv.shiftX = state.ui.previewShiftX;
    pv.flipped = state.ui.previewFlipped;

    if (pv.mode == StudioPreviewMode::None || pv.mode == StudioPreviewMode::FirstPerson)
        return;

    if (!EnsureCameraEntity(player, idx))
    {
        RestorePlayerCamera(player);
        DestroyPreviewEntities(idx);
        pv.mode = StudioPreviewMode::FirstPerson;
        return;
    }

    if (pv.mode == StudioPreviewMode::WeaponShowcase)
    {
        uint16_t defIndex = 7;
        bool isKnife = false;
        const WeaponSkinConfig cfg = BuildActiveShowcaseConfig(state, defIndex, isKnife);
        if (respawnWeapon || !pv.weaponEntity.Get() ||
            pv.lastDefIndex != defIndex || pv.lastCustomModelId != cfg.customModelId)
        {
            RespawnShowcaseWeapon(player, idx, state);
        }
    }

    PositionShowcaseAndCamera(player, idx, state);
}

void Studio3D::SetOrbitMode(CCSPlayerController* player, PlayerSkinState& state, bool enable)
{
    if (!player) return;
    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return;

    auto& pv = m_previews[idx];
    if (!pv.active || pv.mode == StudioPreviewMode::None || pv.mode == StudioPreviewMode::FirstPerson)
    {
        state.ui.orbitMode = false;
        pv.orbitMode = false;
        return;
    }

    state.ui.orbitMode = enable;
    pv.orbitMode = enable;
    pv.hasLastCmdAngles = false;
    if (enable)
    {
        const double now = GetGlobalVars() ? GetGlobalVars()->curtime : 0.0;
        pv.orbitGraceEndTime = now + 0.18;
        if (CCSPlayerPawn* pawn = player->GetPlayerPawn())
            pawn->AddFlags(FL_FROZEN);
    }
    else if (m_config && !m_config->Config().studio.freezeWhileOpen)
    {
        if (CCSPlayerPawn* pawn = player->GetPlayerPawn())
            pawn->ClearFlags(FL_FROZEN);
    }
}

void Studio3D::RotateYaw(CCSPlayerController* player, PlayerSkinState& state, float deltaDeg)
{
    state.ui.previewYaw = std::fmod(state.ui.previewYaw + deltaDeg + 360.0f, 360.0f);
    UpdatePreview(player, state, false);
}

void Studio3D::TiltPitch(CCSPlayerController* player, PlayerSkinState& state, float deltaDeg)
{
    state.ui.previewPitch = std::clamp(state.ui.previewPitch + deltaDeg, -75.0f, 75.0f);
    UpdatePreview(player, state, false);
}

void Studio3D::AdjustZoom(CCSPlayerController* player, PlayerSkinState& state, float deltaDist)
{
    const bool agent = (state.ui.category == SkinCategory::Agents);
    state.ui.previewDistance = std::clamp(
        state.ui.previewDistance + deltaDist,
        agent ? 52.0f : 18.0f,
        agent ? 140.0f : 72.0f);
    UpdatePreview(player, state, false);
}

void Studio3D::SetFrontView(CCSPlayerController* player, PlayerSkinState& state)
{
    state.ui.previewYaw = 0.0f;
    state.ui.previewPitch = 0.0f;
    state.ui.previewShiftX = 0.0f;
    state.ui.previewFlipped = false;
    UpdatePreview(player, state, false);
}

void Studio3D::SetBackView(CCSPlayerController* player, PlayerSkinState& state)
{
    state.ui.previewYaw = 180.0f;
    state.ui.previewPitch = 0.0f;
    state.ui.previewShiftX = 0.0f;
    state.ui.previewFlipped = false;
    UpdatePreview(player, state, false);
}

void Studio3D::ResetCamera(CCSPlayerController* player, PlayerSkinState& state)
{
    state.ui.previewYaw = 0.0f;
    state.ui.previewPitch = 0.0f;
    state.ui.previewShiftX = 0.0f;
    state.ui.previewFlipped = false;
    state.ui.previewDistance = (state.ui.category == SkinCategory::Agents) ? 88.0f : 36.0f;
    UpdatePreview(player, state, false);
}

void Studio3D::FlipSide(CCSPlayerController* player, PlayerSkinState& state)
{
    state.ui.previewFlipped = !state.ui.previewFlipped;
    UpdatePreview(player, state, false);
}

void Studio3D::ToggleViewMode(CCSPlayerController* player, PlayerSkinState& state)
{
    state.ui.firstPersonMode = !state.ui.firstPersonMode;
    if (state.ui.firstPersonMode)
        SetOrbitMode(player, state, false);
    UpdatePreview(player, state, false);
    if (state.ui.firstPersonMode && m_applier)
        m_applier->TriggerHeldInspect(player);
}

void Studio3D::TriggerInspect(CCSPlayerController* player, PlayerSkinState& state)
{
    if (state.ui.firstPersonMode && m_applier)
    {
        m_applier->TriggerHeldInspect(player);
        return;
    }
    RotateYaw(player, state, 25.0f);
}

HookReturn<void> Studio3D::OnSetupMove(SetupMoveContext& ctx, bool post)
{
    (void)post;
    if (!ctx.services) return Action::Ignore;

    CCSPlayerPawn* pawn = ctx.services->GetPlayerPawn();
    if (!pawn) return Action::Ignore;

    CCSPlayerController* controller = pawn->GetController();
    if (!controller || controller->IsBot()) return Action::Ignore;

    const int idx = controller->GetSlot();
    if (idx < 0 || idx >= 64) return Action::Ignore;

    auto& pv = m_previews[idx];
    if (!pv.active)
        return Action::Ignore;

    const bool freeze = pv.orbitMode || (m_config && m_config->Config().studio.freezeWhileOpen);
    if (freeze && ctx.moveData)
    {
        ctx.moveData->m_flForwardMove = 0.0f;
        ctx.moveData->m_flSideMove = 0.0f;
        ctx.moveData->m_flUpMove = 0.0f;
        ctx.moveData->m_SubtickMoves.RemoveAll();
        ctx.moveData->m_AttackSubtickMoves.RemoveAll();
    }

    if (!pv.orbitMode || !ctx.cmd || !ctx.cmd->has_base())
        return Action::Ignore;

    CBaseUserCmdPB* base = ctx.cmd->mutable_base();
    if (!base)
        return Action::Ignore;

    float dYaw = 0.0f;
    float dPitch = 0.0f;
    if (base->has_viewangles())
    {
        const QAngle curAng(base->viewangles().x(), base->viewangles().y(), base->viewangles().z());
        if (pv.hasLastCmdAngles)
        {
            dYaw = NormalizeAngleDelta(curAng.y - pv.lastCmdAngles.y);
            dPitch = NormalizeAngleDelta(curAng.x - pv.lastCmdAngles.x);
        }
        pv.lastCmdAngles = curAng;
        pv.hasLastCmdAngles = true;
    }
    if (std::fabs(dYaw) < 0.0001f && std::fabs(dPitch) < 0.0001f)
    {
        if (base->has_mousedx()) dYaw = -static_cast<float>(base->mousedx()) * 0.12f;
        if (base->has_mousedy()) dPitch = static_cast<float>(base->mousedy()) * 0.12f;
    }

    const float fwdMove = base->has_forwardmove() ? base->forwardmove() : 0.0f;
    const float sideMove = base->has_leftmove() ? base->leftmove() : 0.0f;

    uint64_t btns = 0;
    if (base->has_buttons_pb())
    {
        btns = base->buttons_pb().buttonstate1();
        const uint64_t mask = ~(static_cast<uint64_t>(IN_ATTACK | IN_ATTACK2 | IN_USE | IN_JUMP | IN_DUCK));
        base->mutable_buttons_pb()->set_buttonstate1(btns & mask);
    }
    base->set_forwardmove(0.0f);
    base->set_leftmove(0.0f);

    const double now = GetGlobalVars() ? GetGlobalVars()->curtime : 0.0;
    if (now >= pv.orbitGraceEndTime && (btns & (IN_ATTACK | IN_USE)))
    {
        pv.orbitMode = false;
        if (m_storage)
        {
            if (auto* st = m_storage->GetPlayerState(controller->GetSteamID()))
            {
                st->ui.orbitMode = false;
                st->ui.previewYaw = pv.yaw;
                st->ui.previewPitch = pv.pitch;
                st->ui.previewDistance = pv.distance;
                st->ui.previewShiftX = pv.shiftX;
            }
        }
        const CHandle<CCSPlayerController> hCtrl = controller->GetHandle();
        if (g_pSource2ModScheduler)
        {
            g_pSource2ModScheduler->NextFrame([this, hCtrl]() {
                if (auto* p = hCtrl.Get(); p && m_onOrbitExit)
                    m_onOrbitExit(p);
            });
        }
        return Action::Ignore;
    }

    const bool isAgent = (pv.mode == StudioPreviewMode::AgentOrbit);
    pv.yaw = std::fmod(pv.yaw - dYaw * 0.85f + 360.0f, 360.0f);
    pv.pitch = std::clamp(pv.pitch + dPitch * 0.65f, isAgent ? -35.0f : -75.0f, isAgent ? 55.0f : 75.0f);
    if (std::fabs(fwdMove) > 0.05f)
    {
        const float step = (fwdMove > 0.0f ? -0.65f : 0.65f);
        pv.distance = std::clamp(pv.distance + step, isAgent ? 52.0f : 18.0f, isAgent ? 140.0f : 72.0f);
    }
    if (!isAgent && std::fabs(sideMove) > 0.05f)
    {
        const float shiftStep = (sideMove > 0.0f ? -0.35f : 0.35f);
        pv.shiftX = std::clamp(pv.shiftX + shiftStep, -18.0f, 18.0f);
    }

    if (m_storage)
    {
        if (auto* st = m_storage->GetPlayerState(controller->GetSteamID()))
        {
            st->ui.previewYaw = pv.yaw;
            st->ui.previewPitch = pv.pitch;
            st->ui.previewDistance = pv.distance;
            st->ui.previewShiftX = pv.shiftX;
            PositionShowcaseAndCamera(controller, idx, *st);
        }
    }

    return Action::Ignore;
}

HookReturn<std::int32_t> Studio3D::OnWeaponPickup(WeaponPickupContext& ctx, bool post)
{
    (void)post;
    if (ctx.weapon && IsPreviewEntity(ctx.weapon))
        return { Action::Supersede, 0 };
    return Action::Ignore;
}

HookReturn<std::int64_t> Studio3D::OnTakeDamage(TakeDamageContext& ctx, bool post)
{
    (void)post;
    if (!m_config || !m_config->Config().studio.smartCloseOnDamage || !ctx.entity)
        return Action::Ignore;

    CCSPlayerPawn* pawn = ctx.entity->IsPlayerPawn();
    if (!pawn) return Action::Ignore;

    CCSPlayerController* controller = pawn->GetController();
    if (!controller || controller->IsBot()) return Action::Ignore;

    const int idx = controller->GetSlot();
    if (idx >= 0 && idx < 64 && m_previews[idx].active)
    {
        CloseSession(controller);
        if (m_onDamageClose)
            m_onDamageClose(controller);
    }

    return Action::Ignore;
}

} // namespace s2m_weaponskins
