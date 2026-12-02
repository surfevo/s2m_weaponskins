#include "studio_3d.h"

#include <source2mod/ISource2ModPlugin.h>
#include <source2mod/sdk/schema/classes/CBaseEntity.h>
#include <source2mod/sdk/schema/classes/CBaseModelEntity.h>
#include <source2mod/sdk/schema/classes/CCSPlayerController.h>
#include <source2mod/sdk/schema/classes/CCSPlayerPawn.h>

#include <cmath>

SOURCE2MOD_GLOBALVARS();

namespace s2m_weaponskins
{

namespace
{

constexpr float kDeg2Rad = 3.1415926535f / 180.0f;

} // namespace

void Studio3D::Initialize(ConfigManager* config, EconCatalog* catalog, SkinApplier* applier, DamageCloseCallback onDamageClose)
{
    m_config = config;
    m_catalog = catalog;
    m_applier = applier;
    m_onDamageClose = std::move(onDamageClose);

    if (g_pSource2ModHooks)
    {
        m_hGameFrame = g_pSource2ModHooks->Hook(
            HookPoint::GameFrame, HookTarget::All(),
            [this](GameFrameContext& ctx, bool post) { return OnGameFrame(ctx, post); },
            true);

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
        if (m_hGameFrame) g_pSource2ModHooks->Unhook(m_hGameFrame);
        if (m_hTakeDamage) g_pSource2ModHooks->Unhook(m_hTakeDamage);
    }
    m_hGameFrame = 0;
    m_hTakeDamage = 0;
}

void Studio3D::OnLevelShutdown()
{
    for (auto& pv : m_previews)
    {
        if (auto* ent = pv.entity.Get())
            ent->Remove();
        pv = {};
    }
}

void Studio3D::OnClientDisconnect(CPlayerSlot slot)
{
    const int idx = slot.Get();
    if (idx < 0 || idx >= 64) return;
    if (auto* ent = m_previews[idx].entity.Get())
        ent->Remove();
    m_previews[idx] = {};
}

std::string Studio3D::ResolvePreviewModelPath(const PlayerUiSession& ui) const
{
    if (ui.draftWeapon.customModelId[0] != '\0' && m_catalog)
    {
        if (const auto* cm = m_catalog->FindWorkshopModel(ui.draftWeapon.customModelId))
            return cm->modelPath;
    }

    switch (ui.editingDefIndex)
    {
        case 7:   return "weapons/models/ak47/weapon_rif_ak47.vmdl";
        case 9:   return "weapons/models/awp/weapon_snip_awp.vmdl";
        case 16:  return "weapons/models/m4a4/weapon_rif_m4a4.vmdl";
        case 60:  return "weapons/models/m4a1_silencer/weapon_rif_m4a1_s.vmdl";
        case 1:   return "weapons/models/deagle/weapon_pist_deagle.vmdl";
        case 4:   return "weapons/models/glock18/weapon_pist_glock18.vmdl";
        case 61:  return "weapons/models/usp_silencer/weapon_pist_usp_s.vmdl";
        case 507: return "weapons/models/knife/knife_karambit/weapon_knife_karambit.vmdl";
        case 515: return "weapons/models/knife/knife_butterfly/weapon_knife_butterfly.vmdl";
        case 508: return "weapons/models/knife/knife_m9_bay/weapon_knife_m9_bay.vmdl";
        default:  return "weapons/models/ak47/weapon_rif_ak47.vmdl";
    }
}

void Studio3D::PositionEntityInFrontOfPlayer(CCSPlayerController* player, CBaseEntity* ent, const PlayerUiSession& ui)
{
    if (!player || !ent) return;
    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn) return;

    const Vector eye = pawn->GetEyePosition();
    const QAngle view = pawn->GetEyeAngles();
    const float pitch = view.x * kDeg2Rad;
    const float yaw = view.y * kDeg2Rad;
    const Vector fwd(std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), -std::sin(pitch));

    const float dist = m_config ? m_config->Config().studio.cameraDistance : 42.0f;
    const Vector pos(eye.x + fwd.x * dist, eye.y + fwd.y * dist, eye.z + fwd.z * dist - 4.0f);
    const float flipOffset = ui.previewFlipped ? 180.0f : 0.0f;
    const QAngle modelAng(0.0f, view.y + 90.0f + ui.previewYaw + flipOffset, 0.0f);

    ent->Teleport(&pos, &modelAng, nullptr);
}

void Studio3D::OpenSession(CCSPlayerController* player, PlayerSkinState& state)
{
    if (!player) return;
    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return;

    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (pawn && m_config && m_config->Config().studio.freezeWhileOpen)
        pawn->AddFlags(FL_FROZEN);

    m_previews[idx].active = true;
    UpdatePreviewEntity(player, state);
}

void Studio3D::CloseSession(CCSPlayerController* player)
{
    if (!player) return;
    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return;

    if (auto* ent = m_previews[idx].entity.Get())
        ent->Remove();
    m_previews[idx] = {};

    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (pawn && m_config && m_config->Config().studio.freezeWhileOpen)
        pawn->ClearFlags(FL_FROZEN);
}

void Studio3D::UpdatePreviewEntity(CCSPlayerController* player, PlayerSkinState& state)
{
    if (!player || !g_pSource2ModEntities || !g_pSource2ModTransmit)
        return;

    const int idx = player->GetSlot();
    if (idx < 0 || idx >= 64) return;

    auto& pv = m_previews[idx];
    if (!pv.active) return;

    // In 1st-Person mode, hide floating 3D entity and inspect held weapon directly
    if (state.ui.firstPersonMode)
    {
        if (auto* old = pv.entity.Get())
        {
            old->Remove();
            pv.entity = {};
        }
        return;
    }

    CCSPlayerPawn* pawn = player->GetPlayerPawn();
    if (!pawn || !pawn->IsAlive())
        return;

    const std::string modelPath = ResolvePreviewModelPath(state.ui);
    CBaseEntity* ent = pv.entity.Get();
    if (!ent || pv.lastDefIndex != state.ui.editingDefIndex)
    {
        if (ent)
        {
            ent->Remove();
            ent = nullptr;
        }

        const Vector eye = pawn->GetEyePosition();
        const QAngle ang(0.0f, 0.0f, 0.0f);
        CEntityKeyValues* kv = g_pSource2ModEntities->CreateEntityKeyValues("prop_dynamic_override", &eye, &ang);
        if (kv)
        {
            kv->SetString("model", modelPath.c_str());
            kv->SetInt("solid", 0);
            // SpawnEntityByClassname takes ownership of kv and releases it inside SpawnEntities.
            ent = g_pSource2ModEntities->SpawnEntityByClassname("prop_dynamic_override", kv);
        }
        if (ent)
        {
            pv.entity = ent->GetHandle();
            pv.lastDefIndex = state.ui.editingDefIndex;
            // Personal transmit isolation: invisible to everyone except the owning player
            g_pSource2ModTransmit->HookEntity(ent, false);
            g_pSource2ModTransmit->SetVisible(ent, player->GetPlayerSlot(), true);
        }
    }

    if (ent)
    {
        PositionEntityInFrontOfPlayer(player, ent, state.ui);
        pv.lastYaw = state.ui.previewYaw;
        pv.lastFlipped = state.ui.previewFlipped;
        pv.lastPaintKit = state.ui.draftWeapon.paintKit;
    }
}

void Studio3D::RotateYaw(CCSPlayerController* player, PlayerSkinState& state, float deltaDeg)
{
    state.ui.previewYaw = std::fmod(state.ui.previewYaw + deltaDeg + 360.0f, 360.0f);
    UpdatePreviewEntity(player, state);
}

void Studio3D::FlipSide(CCSPlayerController* player, PlayerSkinState& state)
{
    state.ui.previewFlipped = !state.ui.previewFlipped;
    UpdatePreviewEntity(player, state);
}

void Studio3D::ToggleViewMode(CCSPlayerController* player, PlayerSkinState& state)
{
    state.ui.firstPersonMode = !state.ui.firstPersonMode;
    UpdatePreviewEntity(player, state);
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

HookReturn<void> Studio3D::OnGameFrame(GameFrameContext& ctx, bool post)
{
    (void)ctx;
    (void)post;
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
