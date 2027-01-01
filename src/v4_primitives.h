#pragma once
// ============================================================================
// ACR_Erudito.asi (Project Erudito) - Engine Primitives
// Ticket: T-056-parkour
// Scope: Alias classifiers, White Room safety guards, ActionComp safe callers,
//        Havok PhysMover Capsule Tuck (Flips + Option-B Vaults), Roll & Crouch.
// ============================================================================
#include "v4_state.h"

#include "combat_alias_table.inc"
#include "stumble_alias_table.inc"
#include "ledge_alias_table.inc"
#include "nonground_alias_table.inc"

// ---------------------------------------------------------------------------
// 1. Verified Alias Classifiers
// ---------------------------------------------------------------------------
static bool IsLocoSubmitSite(uint32_t rva) {
    return rva == 0x5DE3AFu || rva == 0x5DE549u || rva == 0x5E7760u || rva == 0x5F2E28u || rva == 0x5E6386u ||
           rva == 0x5E68AAu || rva == 0x5E733Eu || rva == 0x5D2433u || rva == 0x5E7052u ||
           rva == 0x5C1201u || rva == 0x5E7574u;
}

static bool IsLocoStartAlias(uint32_t a) {
    return a == 0x082FBC7Cu || a == 0x082FBC87u || a == 0x082FBC88u || a == 0x082FBC89u ||
           a == 0x09A09DF1u || a == 0x09A09DF2u || a == 0x09A0A217u || a == 0x09A0A218u;
}

static bool IsLedgeAlias(uint32_t a) {
    const uint32_t* end = kLedgeAliases + kLedgeAliasCount;
    const uint32_t* it = std::lower_bound(kLedgeAliases, end, a);
    return it != end && *it == a;
}

static bool IsNonGroundAlias(uint32_t a) {
    const uint32_t* end = kNonGroundAliases + kNonGroundAliasCount;
    const uint32_t* it = std::lower_bound(kNonGroundAliases, end, a);
    return it != end && *it == a;
}

static bool IsStumbleAlias(uint32_t a) {
    const uint32_t* end = kStumbleAliases + kStumbleAliasCount;
    const uint32_t* it = std::lower_bound(kStumbleAliases, end, a);
    return it != end && *it == a;
}

static bool IsCombatAlias(uint32_t a) {
    const uint32_t* end = kCombatAliases + kCombatAliasCount;
    const uint32_t* it = std::lower_bound(kCombatAliases, end, a);
    return it != end && *it == a;
}

// Verified 10297_-_HumanWalling upward wall-run aliases (RT-only wall-run speed/height boost)
static bool IsWallRunUpAlias(uint32_t a) {
    switch (a) {
        case 0x00000044u:  // xx_h_wallingfront_entry_footl_a
        case 0x00000045u:  // xx_h_wallingfront_step1_footr
        case 0x01004122u:  // xx_h_wallingfront_entry_footl_b
        case 0x0100759Bu:  // xx_h_wallingfront_entry_footl_tr_hangknee_*
        case 0x0106CFC2u:  // xx_h_wallingfront_step1_footr_tr_hangknee_*
        case 0x0106CFC5u:  // xx_h_wallingfront_step1_footr_tr_hangwall_251cm..430cm_a
        case 0xD65F72F4u:  // xx_h_wallingfront_step1_footr_tr_hangwall_251cm..430cm_b
        case 0x0106F36Fu:  // xx_h_wallingfront_step1_footr_tr_hangwallfree_350cm..400cm_swingstraight
        case 0x0564BB1Du:  // xx_h_wallingfront_entry_footl_tr_hangfree_*
        case 0x0564BB1Eu:  // xx_h_wallingfront_step1_footr_tr_hangfree_*
        case 0xD65F72F0u:  // xx_h_wallingfront_step1_340cm_tr_climb_l_hand_2c
        case 0xD65F72F1u:  // xx_h_wallingfront_step1_340cm_tr_climb_l_hand_3c
        case 0x3BD05B01u:  // xx_walling_hookblade_start_360cm..480cm
            return true;
        default:
            return false;
    }
}

static bool IsWallPreEjectAlias(uint32_t a) {
    switch (a) {
        case 0x011FFC1Au: case 0x011FFC1Bu:
        case 0x00000047u: case 0x00FF7C41u:
        case 0x00FF7C97u: case 0x00FF7C98u:
        case 0x00FF7C9Fu: case 0x00FF7CA0u:
        case 0x01157E35u: case 0x01157E36u:
        case 0x0121847Au:
        case 0x3BD06488u:
        case 0x044933FEu: case 0x044933FFu:
            return true;
        default:
            return false;
    }
}

static bool IsWallReboundArcStage1Alias(uint32_t a) {
    return a == 0x01157C6Bu || a == 0x01157C6Cu;
}

static bool IsPlayerWallHangAlias(uint32_t a) {
    switch (a) {
        case 0x1F0C0C23u: case 0x1F0C0C2Du:
        case 0x8CFB3CBCu: case 0x8E5444EEu: case 0x8E5444F0u:
        case 0x011FF16Au:  // v4.47: dive_arrive_surface (wall catch arrival)
        case 0x01290ECFu: case 0x01290ED0u: case 0x248E9730u:
        case 0x01271631u: case 0x01271639u: case 0x0121A8B1u:
            return true;
        default:
            return false;
    }
}

// v6.16 (Pass 96B) / v6.23 (Pass 96Q): Wall-hang catch/crest/climb settle clips where a flick pressed
// during the initial 85-120ms physical hand-contact window must stay latched until early breakout fires!
static bool IsWallHangUninterruptibleSettleAlias(uint32_t a) {
    if (IsPlayerWallHangAlias(a)) return true;
    switch (a) {
        case 0x035F11AFu:  // wall-hang catch arrival settle (600ms live ACR_AnimTiming)
        case 0x3BD06488u:  // walling_hookblade_cancel_tr_wait (1066ms; uninterruptible after 300ms!)
        case 0x3BD05B01u:  // walling_hookblade_start_*
        case 0x0106D2C5u:  // wall climb-up step (735ms)
        case 0x39193BBAu:  // climb-up onto ledge (734ms)
        case 0x01B7093Cu: case 0x01B7093Du: case 0xA5CCE934u:  // wall reach / step settle
            return true;
        default:
            return false;
    }
}

// v6.23 (Pass 96Q): Pure root-cause breakout predicate for HumanLedge cmd==1 (Wall Eject):
//   - Allows interrupting Uninterruptible wall-catch settle ([0x1064] @ +0x0669FBC) right after physical hand
//     contact (cur_t >= 0.085s, fallback >= 5t), and intermediate climb steps ([0x1076] @ +0x0662D00) right
//     after hand-reach contact (cur_t >= 0.120s, fallback >= 7t), letting Anvil's native 0.20s AROLLBROLL
//     BlendIn into 0x011FFC1A/B produce crisp hand-touch -> weight-shift -> instant eject!
//   - Never breaks launch windups (0x011FFC1A/B), hookblade upward start (0x3BD05B01), already-open hang idle
//     (0x0106F2E8), free-hang bar swings (0x023E0C60..62), combat, or stumbles.
static bool EvaluateWallCatchEarlyEjectBreakout(
    uint32_t alias, float cur_t, float tot_d, uint32_t wall_hang_ticks, bool is_climb_substate
) {
    switch (alias) {
        case 0x011FFC1Au: case 0x011FFC1Bu:  // active wall-eject launch windup
        case 0x3BD05B01u:                     // hookblade upward leap start
        case 0x0106F2E8u:                     // hang idle (already interruptible in vanilla)
        case 0x023E0C60u: case 0x023E0C61u: case 0x023E0C62u:  // free-hang bar swing
            return false;
        default:
            break;
    }
    if (IsCombatAlias(alias) || IsStumbleAlias(alias)) return false;
    // v6.24 (Pass 96R): Crisp 35ms (~2f) catch / 60ms (~3-4f) climb-step physical hand-contact floor
    const float min_contact_t = is_climb_substate ? 0.060f : 0.035f;
    const uint32_t min_fallback_ticks = is_climb_substate ? 4u : 2u;
    if (tot_d > 0.05f && tot_d < 3.0f && cur_t >= 0.0f) {
        return cur_t >= min_contact_t;
    }
    return wall_hang_ticks >= min_fallback_ticks;
}

static bool IsPlayerResetToGroundAlias(uint32_t a) {
    switch (a) {
        case 0x00000030u: case 0x00000031u: case 0x00000032u:
        case 0x00000033u: case 0x00000034u: case 0x00000035u:
        case 0x00000056u: case 0x00000057u: case 0x0000005Eu: case 0x0000005Fu:
        case 0x05923BDBu: case 0x28A3A8E2u: case 0x28A3A8E3u: case 0x28A3A8E4u:
        case 0x5288EF5Cu: case 0x39193BBBu:
        case 0x6D200160u: case 0x6D200161u: case 0x6D200162u: case 0x6D200163u:
        case 0x6E9C702Au: case 0x6E9C702Bu:
        case 0x6E9C754Au: case 0x6E9C754Bu: case 0x6E9C754Cu: case 0x6E9C754Du:
        case 0x6E9C7557u: case 0x6E9C7558u:
            return true;
        default:
            return false;
    }
}

static bool IsGroundTakeoffAlias(uint32_t a) {
    switch (a) {
        case 0x00000059u: case 0x00000058u:
        case 0x01099C96u: case 0x01099C97u:
        case 0x040C793Du: case 0x04A943DEu:
        case 0x010DC967u: case 0x0DF03385u: case 0x0EED41D3u:
        case 0x0000001Eu: case 0x0109B1ACu:
        case 0x516D52E7u: case 0x516D52E8u:
            return true;
        default:
            return false;
    }
}

static bool IsArcStage1FlipCandidateAlias(uint32_t a, bool allow_lof = false) {
    switch (a) {
        case 0x0A4C8C0Eu: case 0x0A4C8C0Fu:  // xx_h_run_front_*_to_air
        case 0x0112B589u: case 0x0112B5ACu:  // xx_h_freestep_front_front_*_to_air
        case 0x118DA41Au: case 0x118DA41Bu:  // xx_h_beam_freestep_front_front_*_to_air
        case 0x0292655Bu:                    // xx_h_swing_cycle_front_*_to_air
        case 0x01157C6Bu: case 0x01157C6Cu:  // xx_h_rebound_frontleft_front_*_to_air
        case 0x0A4C8B06u: case 0x0A4C8B07u:  // xx_h_passover_*_down_*_to_air
            return true;
        case 0x23A949B7u: case 0x23A949B1u:  // v4.47: High Leap-of-Faith 0x0800 Stage 1 (ONLY when Flip armed!)
            return allow_lof;
        default:
            return false;
    }
}

static bool IsArcStage2FlipCandidateAlias(uint32_t a, float ab_horiz, bool allow_lof = false) {
    if (allow_lof && a == 0x23A949B2u) {
        // v4.47: High Leap-of-Faith 0x0800 Stage 2 (strictly Flip-armed)
        return ab_horiz >= 0.35f;
    }
    if (ab_horiz < 0.45f) return false;
    switch (a) {
        case 0x010DDAFAu: case 0x010DF0D8u:  // air_front_*_to_freestep
        case 0x118DA41Cu: case 0x118DA41Du:  // beam_air_front_*_to_freestep
        case 0x011E555Bu: case 0x011E555Cu:  // air_front_*_to_surface
        case 0x09A0A58Du: case 0x09A0A58Eu:  // air_front_*_to_passover
        case 0x0A4C9776u: case 0x0B5640DBu:  // air_front_*_to_passover_tr_passover_hand*
        case 0x0121A149u: case 0x0121A151u: case 0x02926510u:  // air_front_*_to_swing*
            return true;
        case 0x1F0C0C23u: case 0x1F0C0C2Du:
        case 0x1F0C2EB8u: case 0x1F0C2EB9u: case 0x1F0C2EBAu:
        case 0x201372F8u: case 0x201372F9u: case 0x201372FAu: case 0x201372FBu:
            return ab_horiz >= 2.20f;
        default:
            return false;
    }
}

static bool IsArcStage2FlightAlias(uint32_t a) {
    return a == 0x010DDAFAu || a == 0x010DF0D8u || a == 0x118DA41Cu || a == 0x118DA41Du;
}

static bool IsPartialBodyOverlayAlias(uint32_t a) {
    return a == 0x4C237C80u || a == 0xCD6F5E10u || a == 0x1F0C22C2u;
}

static bool IsLeapOfFaithAlias(uint32_t a) {
    return a == 0x23A949B7u || a == 0x23A949B1u || a == 0x23A949B2u || a == 0x23A949B5u || a == 0x23A9666Cu;
}

static bool IsAirLandingOrCatchAlias(uint32_t a) {
    switch (a) {
        case 0x010DE1FEu: case 0x010DF150u:
        case 0x011E555Bu: case 0x011E555Cu:
        case 0x0121A149u: case 0x0121A151u: case 0x0121A152u: case 0x0121A153u: case 0x0121A15Eu:
        case 0x0121A598u: case 0x0121A8B1u: case 0x0121B072u:
        case 0x01271631u: case 0x01271632u: case 0x01271639u: case 0x0127163Au:
        case 0x012723A5u: case 0x01272A69u: case 0x01272A6Au:
        case 0x1F0C05A7u: case 0xB097CE0Bu:
        case 0x516D52DBu: case 0x516D52DCu: case 0x516D52DDu: case 0x516D52DEu: case 0x516D52DFu:
        case 0x010DD707u: case 0x010DD708u: case 0x010DD70Au:
            return true;
        default:
            return false;
    }
}

// v5.33 ([A-22]): Vanilla game-submitted roll aliases (OnLand >3m damage roll 0x010DD70B/0x256801CC & HumanGround EnterRoll 0x010AD729)
static bool IsVanillaRollAlias(uint32_t a) {
    return a == 0x010DD70Bu || a == 0x256801CCu || a == ALIAS_ROLL_HIPM;
}

static bool IsAirborneFlipCandidateAlias(uint32_t a) {
    switch (a) {
        case 0x0000001Fu: case 0x0121A599u:
        case 0x010C485Au:
        case 0x20136CEFu: case 0x20136CF0u: case 0x20136CF1u: case 0x20136CF2u:
        case 0x010DC965u:
        case 0x00000021u:
            return true;
        default:
            return false;
    }
}

static bool IsAnyVaultHostAlias(uint32_t a) {
    return a == ALIAS_HOST_V1_97 || a == ALIAS_HOST_V2_98 || a == ALIAS_HOST_V3_107 ||
           a == 0x01B70FA9u || a == 0x01C3217Du || a == 0x01C3217Bu ||
           a == 0x8E83C41Eu || a == 0x98F78DA5u || a == 0x8B2A017Cu ||
           a == ALIAS_VAULT_MANTLE_149 || a == ALIAS_VAULT_DOWN_5951 ||
           a == ALIAS_VAULT_DASH_M_ENTRY || a == ALIAS_VAULT_DASH_M_OVER || a == ALIAS_VAULT_DASH_M_EXIT ||
           a == ALIAS_VAULT_360_M_ENTRY  || a == ALIAS_VAULT_360_M_OVER  || a == ALIAS_VAULT_360_M_EXIT;
}

// v5.90 (Pass 76): Verified 10295 RunTurn180 + 10376 WaitTurn_090/180 pivot aliases for crisp 1.28x responsiveness!
static bool IsGroundTurnPivotAlias(uint32_t a) {
    switch (a) {
        case 0x0000005Eu: case 0x0000005Fu: case 0x0121B894u:  // 10295 RunTurn180 & RunTurn180_tr_jog
        case 0x082FBC7Cu: case 0x082FBC87u: case 0x082FBC88u: case 0x082FBC89u:
        case 0x082FBC8Au: case 0x082FBC8Bu:
        case 0x09A08345u: case 0x09A08346u: case 0x09A08773u: case 0x09A0905Au:
        case 0x09A0905Bu: case 0x09A09320u:
        case 0x09A09DF1u: case 0x09A09DF2u: case 0x09A09DF5u: case 0x09A09DF6u:
        case 0x09A0A215u: case 0x09A0A216u: case 0x09A0A217u: case 0x09A0A218u:
        case 0xAF7E7F71u: case 0xB0B3FA03u: case 0xB0B3FA04u: case 0xB0B3FA05u:
        case 0x7B3E1E45u: case 0x7B3E1E69u: case 0x7B3E1E7Bu: case 0x7B3E1EBDu:
        case 0x2E9CE2B1u: case 0x2E9CE2B2u: case 0x2E9CE2B3u: case 0x2E9CE2B4u:
        case 0x1866537Fu: case 0x18665380u: case 0x18665383u: case 0x18665385u:
        case 0x1866538Au: case 0x1866538Bu: case 0x1866538Cu: case 0x1866538Du:
            return true;
        default:
            return false;
    }
}

static bool IsSacrificialHostAlias(uint32_t a) {
    if (a == 0u) return false;
    return a == ALIAS_HOST_F1_27 || a == ALIAS_HOST_F2_95 || a == ALIAS_HOST_F3_96 ||
           IsAnyVaultHostAlias(a) ||
           (g_cfg.flip1_alias != 0u && a == g_cfg.flip1_alias) ||
           (g_cfg.flip2_alias != 0u && a == g_cfg.flip2_alias) ||
           (g_cfg.flip3_alias != 0u && a == g_cfg.flip3_alias);
}

static bool IsFlipTrick(uint8_t kind) {
    return kind == TRICK_FLIP1 || kind == TRICK_FLIP2 || kind == TRICK_FLIP3;
}

static uint32_t ResolveTrickHostAlias(uint8_t kind, uint32_t fallback) {
    switch (kind) {
        case TRICK_FLIP1:  return g_cfg.flip1_alias ? g_cfg.flip1_alias : ALIAS_HOST_F3_96;
        case TRICK_FLIP2:  return g_cfg.flip2_alias ? g_cfg.flip2_alias : ALIAS_HOST_F2_95;
        case TRICK_FLIP3:  return g_cfg.flip3_alias ? g_cfg.flip3_alias : ALIAS_HOST_F1_27;
        default:           return fallback;
    }
}

// ---------------------------------------------------------------------------
// 2. Engine Callee Signatures & Unit Test Hooks
// ---------------------------------------------------------------------------
using FnFindActionForTest = void*(__fastcall*)(void* comp_ecx, void* edx, uint32_t alias, int flag0);
using FnGetArcStateForTest = void*(__fastcall*)(void* arc_owner_ecx, void* edx);
using FnSetLayerPlayRate = void(__fastcall*)(void* comp_ecx, void* edx, float rate, int channel);
using FnSetCurrentTime = void(__fastcall*)(void* comp_ecx, void* edx, float sec, int channel);
using FnGetChannelFloat = float(__fastcall*)(void* comp_ecx, void* edx, int channel);
using FnSubmitAction = void(__fastcall*)(void* comp_ecx, void* edx, uint32_t alias, int flags, int trans_zero, int ch_mask);
using FnResetWeights = void(__fastcall*)(void* comp_ecx, void* edx, int channel);
using FnSetWeight = void(__fastcall*)(void* comp_ecx, void* edx, int weight_idx, float weight_val, int channel);
using FnGetPhysMover = void*(__fastcall*)(void* p108_ecx, void* edx);
using FnSetMoverMat = uint8_t(__fastcall*)(void* mover_ecx, void* edx, const void* mat4);
using FnFlushMover = void(__fastcall*)(void* mover_ecx, void* edx, int flag0);
using FnSetCapsuleFloat = void(__fastcall*)(void* mover_ecx, void* edx, float val);
using FnSetCapsuleOffset = void(__fastcall*)(void* mover_ecx, void* edx, const void* vec4_aligned16);
using FnProbeFloorDrop = float(__fastcall*)(void* human_ecx, void* edx, int zero, const Vec4* lip_pos, const Vec4* fwd_dir, float max_down_depth, float fwd_offset, float radius0);
using FnProbeForwardClear = uint8_t(__fastcall*)(void* human_ecx, void* edx, const Vec4* ent_pos, const Vec4* lip_pos, const Vec4* fwd_dir, int zero);
using FnSweepCapsuleClearance = float(__fastcall*)(void* human_ecx, void* edx, const Vec4* origin, const Vec4* dir_unit, const Vec4* axis_z, float radius, float half_len, float dist, uint32_t a7, uint32_t a8, uint32_t a9, uint32_t filter, uint32_t a11);
using FnAbortHumanInAirToFall = void(__fastcall*)(void* human_in_air_ecx, void* edx);
using FnLookAtSetTargetPos = void(__fastcall*)(void* mod_ecx, void* edx, const Vec4* world_pos_aligned16, int channel);
using FnLookAtClearTarget = void(__fastcall*)(void* mod_ecx, void* edx, int smooth_blend, int channel);

[[maybe_unused]] static FnFindActionForTest g_test_find_action = nullptr;
[[maybe_unused]] static FnGetArcStateForTest g_test_get_arc_state = nullptr;
[[maybe_unused]] static FnSetLayerPlayRate g_test_set_play_rate = nullptr;
[[maybe_unused]] static FnSetCurrentTime g_test_set_cur_time = nullptr;
[[maybe_unused]] static FnGetChannelFloat g_test_get_cur_time = nullptr;
[[maybe_unused]] static FnGetChannelFloat g_test_get_total_dur = nullptr;
[[maybe_unused]] static FnSubmitAction g_test_submit_action = nullptr;
[[maybe_unused]] static int g_test_hw_stick = 0;
[[maybe_unused]] static FnResetWeights g_test_reset_weights = nullptr;
[[maybe_unused]] static FnSetWeight g_test_set_weight = nullptr;
[[maybe_unused]] static FnGetPhysMover g_test_get_phys_mover = nullptr;
[[maybe_unused]] static FnSetMoverMat g_test_set_mover_mat = nullptr;
[[maybe_unused]] static FnFlushMover g_test_flush_mover = nullptr;
[[maybe_unused]] static FnSetCapsuleFloat g_test_set_capsule_height = nullptr;
[[maybe_unused]] static FnSetCapsuleFloat g_test_set_capsule_radius = nullptr;
[[maybe_unused]] static FnSetCapsuleOffset g_test_set_capsule_offset = nullptr;
[[maybe_unused]] static FnProbeFloorDrop g_test_probe_floor_drop = nullptr;
[[maybe_unused]] static FnProbeForwardClear g_test_probe_fwd_clear = nullptr;
[[maybe_unused]] static FnSweepCapsuleClearance g_test_sweep_capsule = nullptr;
[[maybe_unused]] static FnAbortHumanInAirToFall g_test_abort_air_to_fall = nullptr;
[[maybe_unused]] static FnLookAtSetTargetPos g_test_lookat_set_target = nullptr;
[[maybe_unused]] static FnLookAtClearTarget g_test_lookat_clear_target = nullptr;
[[maybe_unused]] static bool g_force_live_comp_validation_for_test = false;

// ---------------------------------------------------------------------------
// 3. White Room & Streaming Safety Guards (Zero-Crash Pointer Validation)
// ---------------------------------------------------------------------------
enum class CompReadyState : uint8_t {
    DetachedOrInvalid = 0,
    NotReadyStreaming = 1,
    Ready = 2
};

static bool IsSafeReadablePtr(uint32_t addr, size_t bytes) {
    if (addr < 0x10000u) return false;
    return IsBadReadPtr(reinterpret_cast<const void*>(static_cast<uintptr_t>(addr)), bytes) == 0;
}

static CompReadyState CheckPlayerActionCompReadyState(uint32_t action_comp) {
    if (action_comp == 0 || g_st.pEntity == 0) {
        return CompReadyState::DetachedOrInvalid;
    }
    if (g_base == 0 && !g_force_live_comp_validation_for_test) {
        return CompReadyState::Ready;
    }
    if (!IsSafeReadablePtr(action_comp, 0x60u) || !IsSafeReadablePtr(g_st.pEntity, 0x70u)) {
        return CompReadyState::DetachedOrInvalid;
    }
    const uint8_t* comp_ptr = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(action_comp));
    const uint8_t* ent_ptr = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(g_st.pEntity));
    if (*reinterpret_cast<const uint32_t*>(comp_ptr + 0x08u) != g_st.pEntity) {
        return CompReadyState::DetachedOrInvalid;
    }
    const uint32_t comp_arr = *reinterpret_cast<const uint32_t*>(ent_ptr + 0x60u);
    const uint16_t comp_cnt = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(ent_ptr + 0x66u) & 0x3FFFu);
    if (comp_cnt == 0u || comp_cnt > 128u || !IsSafeReadablePtr(comp_arr, static_cast<size_t>(comp_cnt) * sizeof(uint32_t))) {
        return CompReadyState::DetachedOrInvalid;
    }
    bool found_comp = false;
    const uint32_t* comps = reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(comp_arr));
    for (uint16_t i = 0; i < comp_cnt; ++i) {
        if (comps[i] == action_comp) {
            found_comp = true;
            break;
        }
    }
    if (!found_comp) return CompReadyState::DetachedOrInvalid;

    const uint32_t ch_arr = *reinterpret_cast<const uint32_t*>(comp_ptr + 0x40u);
    if (!IsSafeReadablePtr(ch_arr, 0x10u)) return CompReadyState::NotReadyStreaming;

    uint32_t anim_set = *reinterpret_cast<const uint32_t*>(comp_ptr + 0x50u);
    if (anim_set == 0u) {
        const uint32_t h_anim = *reinterpret_cast<const uint32_t*>(comp_ptr + 0x0Cu);
        if (!IsSafeReadablePtr(h_anim, 0x0Cu)) return CompReadyState::NotReadyStreaming;
        const int32_t h_status = *reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(h_anim) + 0x08u);
        const uint32_t h_obj = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(h_anim));
        if (h_status >= 0 || h_obj == 0u) return CompReadyState::NotReadyStreaming;
        anim_set = h_obj;
    }
    if (!IsSafeReadablePtr(anim_set, 0x38u)) return CompReadyState::NotReadyStreaming;

    const uint32_t ch_def_h = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(anim_set) + 0x1Cu);
    if (!IsSafeReadablePtr(ch_def_h, 0x0Cu)) return CompReadyState::NotReadyStreaming;
    const int32_t ch_def_status = *reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(ch_def_h) + 0x08u);
    const uint32_t ch_def_obj = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ch_def_h));
    if (ch_def_status >= 0 || !IsSafeReadablePtr(ch_def_obj, 0x10u)) return CompReadyState::NotReadyStreaming;

    const uint32_t ch_ptrs = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ch_def_obj) + 0x08u);
    if (!IsSafeReadablePtr(ch_ptrs, sizeof(uint32_t))) return CompReadyState::NotReadyStreaming;
    const uint32_t ch0_def = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ch_ptrs));
    if (!IsSafeReadablePtr(ch0_def, 0x0Cu)) return CompReadyState::NotReadyStreaming;
    const uint32_t ch0_idx = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ch0_def) + 0x08u);
    if (ch0_idx >= 128u || !IsSafeReadablePtr(ch_arr + ch0_idx * 8u, 8u)) return CompReadyState::NotReadyStreaming;
    return CompReadyState::Ready;
}

static bool EnsureActionCompReadyOrEvict(uint32_t action_comp) {
    const CompReadyState st = CheckPlayerActionCompReadyState(action_comp);
    if (st == CompReadyState::DetachedOrInvalid) {
        if (g_st.pPlayerActionComp == action_comp && action_comp != 0) {
            g_st.pPlayerActionComp = 0;
            g_st.flip_playrate_active = 0;
            g_st.wallrun_boost_active = 0;
            g_st.wall_settle_rate_active = 0;
            g_st.gait_rate_active = 0;
            g_st.roll_rate_active = 0;
            g_st.vault_wide_rate_active = 0;
            g_st.vault_wide_finish_phase = 0;
        }
        return false;
    }
    return (st == CompReadyState::Ready);
}

static bool IsLivePlayerHumanValid(uint32_t human_ptr) {
    if (human_ptr == 0 || g_st.pEntity == 0) return false;
    if (g_base != 0 || g_force_live_comp_validation_for_test) {
        if (!IsSafeReadablePtr(human_ptr, 0x110u) || !IsSafeReadablePtr(g_st.pEntity, 0x70u)) return false;
        const uint8_t* ent_ptr = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(g_st.pEntity));
        const uint32_t comp_arr = *reinterpret_cast<const uint32_t*>(ent_ptr + 0x60u);
        const uint16_t comp_cnt = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(ent_ptr + 0x66u) & 0x3FFFu);
        if (comp_arr == 0u || comp_cnt == 0u) return false;
    }
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
    if (p108 == 0) return false;
    if ((g_base != 0 || g_force_live_comp_validation_for_test) && !IsSafeReadablePtr(p108, 0x18u)) return false;
    const uint32_t ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u);
    return (ent == g_st.pEntity);
}

static FnFindActionForTest ResolveFindActionFn() {
    if (g_test_find_action != nullptr) return g_test_find_action;
    if (g_base != 0) return reinterpret_cast<FnFindActionForTest>(g_base + 0x017ECE0u);
    return nullptr;
}

// v6.09 (Pass 94b): Single-owner streaming-safe guard for ACRSP.exe+0x0017ECE0 (ActionComponent::FindAction).
// Prevents 0xC0000005 at +0x0017ED04 when ActionComp is still streaming ([comp+0x50]==0 && [comp+0x0C]==NULL, e.g. White Room).
static bool IsFindActionCompReady(uint32_t action_comp) {
    if (action_comp == 0u) return false;
    if (g_base == 0u && !g_force_live_comp_validation_for_test) return true;
    if (action_comp == g_st.pPlayerActionComp) {
        return EnsureActionCompReadyOrEvict(action_comp);
    }
    if (!IsSafeReadablePtr(action_comp, 0x54u)) return false;
    const uint8_t* comp_ptr = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(action_comp));
    uint32_t anim_set = *reinterpret_cast<const uint32_t*>(comp_ptr + 0x50u);
    if (anim_set == 0u) {
        const uint32_t h_anim = *reinterpret_cast<const uint32_t*>(comp_ptr + 0x0Cu);
        if (!IsSafeReadablePtr(h_anim, 0x0Cu)) return false;
        const int32_t h_status = *reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(h_anim) + 0x08u);
        const uint32_t h_obj = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(h_anim));
        if (h_status >= 0 || h_obj == 0u) return false;
        anim_set = h_obj;
    }
    return IsSafeReadablePtr(anim_set, 0x38u);
}

static inline void* SafeFindAction(uint32_t action_comp, uint32_t alias, FnFindActionForTest override_fn = nullptr) {
    FnFindActionForTest ff = (override_fn != nullptr) ? override_fn : ResolveFindActionFn();
    if (ff == nullptr || !IsFindActionCompReady(action_comp)) return nullptr;
    return ff(reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp)), nullptr, alias, 0);
}

static FnSetLayerPlayRate ResolveSetLayerPlayRateFn() {
    if (g_test_set_play_rate != nullptr) return g_test_set_play_rate;
    if (g_base != 0) return reinterpret_cast<FnSetLayerPlayRate>(g_base + 0x017F810u);
    return nullptr;
}

static FnProbeFloorDrop ResolveProbeFloorDrop() {
    if (g_test_probe_floor_drop != nullptr) return g_test_probe_floor_drop;
    if (g_base != 0) return reinterpret_cast<FnProbeFloorDrop>(g_base + 0x0BAC1D0u);
    return nullptr;
}

static FnProbeForwardClear ResolveProbeForwardClear() {
    if (g_test_probe_fwd_clear != nullptr) return g_test_probe_fwd_clear;
    if (g_base != 0) return reinterpret_cast<FnProbeForwardClear>(g_base + 0x0BC86A0u);
    return nullptr;
}

static FnSweepCapsuleClearance ResolveSweepCapsuleClearance() {
    if (g_test_sweep_capsule != nullptr) return g_test_sweep_capsule;
    if (g_base != 0) return reinterpret_cast<FnSweepCapsuleClearance>(g_base + 0x0BC6370u);
    return nullptr;
}

static FnLookAtSetTargetPos ResolveLookAtSetTargetPos() {
    if (g_test_lookat_set_target != nullptr) return g_test_lookat_set_target;
    if (g_base != 0) return reinterpret_cast<FnLookAtSetTargetPos>(g_base + 0x004BAF10u);
    return nullptr;
}

static FnLookAtClearTarget ResolveLookAtClearTarget() {
    if (g_test_lookat_clear_target != nullptr) return g_test_lookat_clear_target;
    if (g_base != 0) return reinterpret_cast<FnLookAtClearTarget>(g_base + 0x004BAAA0u);
    return nullptr;
}

// v5.04: Shared HumanMovement* validator ([h_ptr+0x108]->[+0x04] == g_st.pEntity), required by +0x0BAC1D0 / +0x0BC86A0!
static bool ValidatePlayerHumanPtr(uint32_t h_ptr) {
    if (h_ptr == 0u || g_st.pEntity == 0u) return false;
    if (g_base != 0 && !IsSafeReadablePtr(h_ptr, 0x10Cu)) return false;
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(h_ptr) + 0x108u);
    if (p108 == 0u) return false;
    if (g_base != 0 && !IsSafeReadablePtr(p108, 0x08u)) return false;
    const uint32_t ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u);
    return (ent != 0u && ent == g_st.pEntity);
}

// v4.55 Pass A: Shared player HumanVault / HumanInAir state validator ([state_esi+0x08]->[+0x108]->[+0x04] == pEntity)
static bool ValidatePlayerHumanState(uint32_t state_esi, uint32_t* out_human_ptr, Vec4* out_ent_pos, size_t min_bytes = 0x10u) {
    if (state_esi == 0u || g_st.pEntity == 0u) return false;
    if (g_base != 0 && !IsSafeReadablePtr(state_esi, min_bytes)) return false;
    const uint32_t h_ptr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(state_esi) + 0x08u);
    if (!ValidatePlayerHumanPtr(h_ptr)) return false;
    if (out_human_ptr) *out_human_ptr = h_ptr;
    if (out_ent_pos) {
        if (g_base != 0 && IsSafeReadablePtr(g_st.pEntity, 0x50u)) {
            *out_ent_pos = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(g_st.pEntity) + 0x40u);
        } else {
            *out_ent_pos = g_st.player_coords;
        }
    }
    return true;
}

// v4.55 Pass A: Exact ACRSP.exe +0x04258D0 smart-handle decoder for [HumanVault + 0x8b0]
// Returns true for thin rails/fences iff sign-bit31 < 0 && obj->field_5C != 0.
static bool IsHumanVaultThinFence(uint32_t hv_esi) {
    if (hv_esi == 0u || !IsSafeReadablePtr(hv_esi + 0x8b0u, 4u)) return false;
    const uint32_t blk = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(hv_esi) + 0x8b0u);
    if (!IsSafeReadablePtr(blk, 0x0Cu)) return false;
    const int32_t flags = *reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(blk) + 0x08u);
    if (flags >= 0) return false;
    const uint32_t obj = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(blk) + 0x00u);
    if (!IsSafeReadablePtr(obj, 0x60u)) return false;
    return *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(obj) + 0x5Cu) != 0u;
}

// v4.55 Pass A: Positive forward 2D direction across the obstacle from +[HumanVault+0x880].xy
static void ExtractVaultForward2D(uint32_t hv_esi, float* out_fx, float* out_fy) {
    float fx = 0.0f;
    float fy = 0.0f;
    float flen = 0.0f;
    if (hv_esi != 0u) {
        const Vec4* norm_ptr = reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(hv_esi) + 0x880u);
        fx = norm_ptr->x;
        fy = norm_ptr->y;
        flen = std::sqrt(fx * fx + fy * fy);
    }
    if (flen < 1e-3f) {
        fx = g_st.direction_input.x;
        fy = g_st.direction_input.y;
        flen = std::sqrt(fx * fx + fy * fy);
    }
    if (flen < 1e-3f) {
        *out_fx = 0.0f;
        *out_fy = 1.0f;
    } else {
        *out_fx = fx / flen;
        *out_fy = fy / flen;
    }
}

// v4.55 Pass A: Elevated downward surface probe (+0x0BAC1D0 from lip.z + 1.60m, max_depth=7.60m)
// Returns signed drop below lip.z (>+0.45m = far-side drop, [-0.45..+0.45m] = flat top at lip.z, <-0.55m = rising wall)
static constexpr float kVaultElevProbeUp = 1.60f;
static float ProbeVaultDropFromLip(FnProbeFloorDrop fn_drop, void* human_void, const Vec4& lip, const Vec4& fwd, float fwd_dist) {
    alignas(16) const Vec4 elev_lip = {lip.x, lip.y, lip.z + kVaultElevProbeUp, 1.0f};
    const float elev_drop = fn_drop(human_void, nullptr, 0, &elev_lip, &fwd, 6.0f + kVaultElevProbeUp, fwd_dist, 0.0f);
    return elev_drop - kVaultElevProbeUp;
}

static void ApplyHostAutoBlendFlag(void* act_ptr, bool disable_auto_blend) {
    if (act_ptr == nullptr) return;
    uint8_t* p_flags24 = static_cast<uint8_t*>(act_ptr) + 0x24u;
    if (disable_auto_blend) {
        *p_flags24 |= 0x04u;
    } else {
        *p_flags24 &= static_cast<uint8_t>(~0x04u);
    }
}

static bool SafeSetLayerPlayRate(uint32_t action_comp, float rate) {
    if (!EnsureActionCompReadyOrEvict(action_comp)) return false;
    FnSetLayerPlayRate fn = ResolveSetLayerPlayRateFn();
    if (fn == nullptr) return false;
    fn(reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp)), nullptr, rate, 0);
    g_st.last_applied_play_rate = rate;
    return true;
}

static bool SafeSetCurrentTime(uint32_t action_comp, float sec) {
    if (!EnsureActionCompReadyOrEvict(action_comp)) return false;
    FnSetCurrentTime fn = g_test_set_cur_time;
    if (fn == nullptr && g_base != 0) fn = reinterpret_cast<FnSetCurrentTime>(g_base + 0x017F160u);
    if (fn == nullptr) return false;
    fn(reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp)), nullptr, sec, 0);
    return true;
}

static float SafeGetCurrentTime(uint32_t action_comp) {
    if (!EnsureActionCompReadyOrEvict(action_comp)) return -1.0f;
    FnGetChannelFloat fn = g_test_get_cur_time;
    if (fn == nullptr && g_base != 0) fn = reinterpret_cast<FnGetChannelFloat>(g_base + 0x0181400u);
    if (fn == nullptr) return -1.0f;
    return fn(reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp)), nullptr, 0);
}

static float SafeGetTotalDuration(uint32_t action_comp) {
    if (!EnsureActionCompReadyOrEvict(action_comp)) return -1.0f;
    FnGetChannelFloat fn = g_test_get_total_dur;
    if (fn == nullptr && g_base != 0) fn = reinterpret_cast<FnGetChannelFloat>(g_base + 0x0181500u);
    if (fn == nullptr) return -1.0f;
    return fn(reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp)), nullptr, 0);
}

static inline float ComputeModePacedRate(float rt_rate, uint8_t rank_mode, bool force_rt = false) {
    // v5.56: Single-owner 3-tier pace scaler across Jumps, Dives, Vaults & WallRun:
    //   - RT / Chase (force_rt || rank_mode == 2): rt_rate (1.12x default)
    //   - LT (rank_mode == 1): 1.0 + 0.35 * (rt_rate - 1.0) when rt_rate > 1.0 (1.042x @ 1.12x)
    //   - ROAM (rank_mode == 0 && !force_rt): pure vanilla 1.00x!
    if (!std::isfinite(rt_rate)) return 1.0f;
    if (force_rt || rank_mode == 2u) return rt_rate;
    if (rank_mode == 1u) {
        return (rt_rate > 1.0f) ? (1.0f + 0.35f * (rt_rate - 1.0f)) : rt_rate;
    }
    return 1.0f;
}

static inline float GetVaultTierRate(uint8_t /*rank_mode*/, bool /*force_rt*/ = false) {
    // v6.06 (Pass 92): Unified readable athletic vault pace across RT, LT & Roam (0.95x default; F10-tunable).
    float r = g_cfg.vault_play_rate;
    if (!std::isfinite(r) || r < 0.70f) r = 0.70f;
    if (r > 1.80f) r = 1.80f;
    return r;
}

static inline float GetVaultGaitRate(bool is_sprint) {
    if (is_sprint) return GetVaultTierRate(2u, true);
    const uint8_t mode = (g_st.target_rank_mode == 1u) ? 1u : 0u;
    return GetVaultTierRate(mode, false);
}

static inline float GetVaultPlayRate() {
    const bool is_sprint = (g_st.v4_vault_entry_rt != 0u || g_st.target_rank_mode == 2u ||
                            g_st.active_layer == LAYER_CHASE);
    return GetVaultGaitRate(is_sprint);
}

static inline float GetVaultStage2OverRate(uint8_t /*style*/ = 0u) {
    // v6.06 (Pass 92): Unified readable athletic tempo across ALL vault styles (Kong #148, Dash #151, 360 #150)
    // and identical on RT & LT (removes Pass 91 stacked +10%/+5% Kong snap!).
    return GetVaultPlayRate();
}

// v6.17 (Pass 96C): Single-owner 3-beat explosive & clear vault tempo S-curve (scales proportionally with F10 VaultPlayRate).
//   - Pure 1.00x vanilla override stays untouched (1.00f).
//   - Stage-2 Over / Double-Kong (is_stage3_exit == false):
//       * 0.00..0.28 hand-plant:  1.20x * base (~1.50x @ 1.25x) — snappy punch onto obstacle
//       * 0.28..0.66 apex beat:   0.90x * base (~1.125x @ 1.25x) — clear readable silhouette over top
//       * 0.66..1.00 push-off:    1.24x * base (~1.55x @ 1.25x) — explosive drive off hands
//   - Stage-3 Exit (is_stage3_exit == true):
//       * 0.00..0.52 carry burst: 1.20x * base (~1.50x @ 1.25x) — explosive push-off flight
//       * 0.52..0.82 -> 0.96x * base (~1.20x @ 1.25x) — controlled planted touchdown into upright running
static inline float ComputeVaultDynamicTempoRate(float base_rate, float u, bool is_stage3_exit) {
    if (!std::isfinite(base_rate) || std::fabs(base_rate - 1.0f) <= 0.005f) return 1.0f;
    if (!std::isfinite(u) || u < 0.0f) u = 0.0f;
    if (u > 1.0f) u = 1.0f;
    auto Smooth01 = [](float x, float e0, float e1) -> float {
        if (x <= e0) return 0.0f;
        if (x >= e1) return 1.0f;
        const float t = (x - e0) / (e1 - e0);
        return t * t * (3.0f - 2.0f * t);
    };
    float mult = 1.0f;
    if (is_stage3_exit) {
        const float s_land = Smooth01(u, 0.52f, 0.82f);
        mult = 1.20f + (0.96f - 1.20f) * s_land;
    } else {
        const float s_apex = Smooth01(u, 0.23f, 0.33f);
        const float s_push = Smooth01(u, 0.61f, 0.71f);
        mult = 1.20f + (0.94f - 1.20f) * s_apex + (1.24f - 0.94f) * s_push;
    }
    float r = base_rate * mult;
    if (r < 0.80f) r = 0.80f;
    if (r > 1.85f) r = 1.85f;
    return r;
}

// v5.73 ([B-12]/[B-13]): Single-owner Vault alias, duration, and L/R mirror resolver shared across Targeting/Tricks/Router!
static inline uint32_t GetVaultEntryAlias(uint8_t style, bool mirror) {
    const uint8_t s = (style >= 1u && style <= 3u) ? style : 1u;
    if (mirror) {
        if (s == 2u) return ALIAS_VAULT_DASH_M_ENTRY;
        if (s == 3u) return ALIAS_VAULT_360_M_ENTRY;
    }
    static const uint32_t kStd[3] = { 0x215D640Eu, 0x20136CF9u, 0x20136CFAu };
    return kStd[s - 1u];
}

static inline uint32_t GetVaultOverAlias(uint8_t style, bool mirror) {
    const uint8_t s = (style >= 1u && style <= 3u) ? style : 1u;
    if (mirror) {
        if (s == 2u) return ALIAS_VAULT_DASH_M_OVER;
        if (s == 3u) return ALIAS_VAULT_360_M_OVER;
    }
    static const uint32_t kStd[3] = { 0x01B70FA9u, 0x01C3217Du, 0x01C3217Bu };
    return kStd[s - 1u];
}

static inline uint32_t GetVaultExitAlias(uint8_t style, bool mirror) {
    const uint8_t s = (style >= 1u && style <= 3u) ? style : 1u;
    if (mirror) {
        if (s == 2u) return ALIAS_VAULT_DASH_M_EXIT;
        if (s == 3u) return ALIAS_VAULT_360_M_EXIT;
    }
    static const uint32_t kStd[3] = { 0x8E83C41Eu, 0x98F78DA5u, 0x8B2A017Cu };
    return kStd[s - 1u];
}

static inline float GetVaultEntryDurSec(uint8_t style) {
    static const float kDur[3] = { 0.266667f, 0.300000f, 0.333333f };
    const uint8_t s = (style >= 1u && style <= 3u) ? style : 1u;
    return kDur[s - 1u];
}

static inline float GetVaultOverDurSec(uint8_t style) {
    // v6.08 (Pass 94): Full-first-half Hybrid Kong Over (#148 = #5292 hands-down dive -> #5408 bell-pivot) = 0.433s
    // (347ms @ 1.25x!), Dash #151 = 0.433s, 360 #150 = 0.367s
    static const float kDur[3] = { 0.433333f, 0.433333f, 0.366667f };
    const uint8_t s = (style >= 1u && style <= 3u) ? style : 1u;
    return kDur[s - 1u];
}

static inline float GetVaultExitDurSec(uint8_t style) {
    // [B-12] v5.74: Pure #5292 planted-hands drop Kong Exit (#6610) = 0.300s, Dash #220+#221 = 0.433s, 360 #218 = 0.567s
    static const float kDur[3] = { 0.300000f, 0.433333f, 0.566667f };
    const uint8_t s = (style >= 1u && style <= 3u) ? style : 1u;
    return kDur[s - 1u];
}

static inline uint8_t ResolveVaultMirrorSide(uint8_t style, float obs_fx, float obs_fy, uint32_t hint_alias = 0u) {
    if (style != 2u && style != 3u) return 0u;  // Style 1 (Kong) is symmetric two-hand!
    // 1. Approach angle vs obstacle normal: pick natural hand on angled approaches (|sin(theta)| >= 0.14 ~ 8 deg)
    float ax = g_st.direction_input.x;
    float ay = g_st.direction_input.y;
    float alen = std::sqrt(ax * ax + ay * ay);
    if (alen < 0.25f) {
        ax = g_st.cam_forward.x;
        ay = g_st.cam_forward.y;
        alen = std::sqrt(ax * ax + ay * ay);
    }
    const float olen = std::sqrt(obs_fx * obs_fx + obs_fy * obs_fy);
    if (alen > 1e-4f && olen > 1e-4f) {
        const float cross = (obs_fx / olen) * (ay / alen) - (obs_fy / olen) * (ax / alen);
        if (std::fabs(cross) >= 0.14f) {
            // Standard Dash (#5232) plants Right hand & swings legs Left (cross > 0); Mirrored plants Left (cross < 0).
            // Standard 360 (#7874) plants Left hand (cross < 0); Mirrored plants Right (cross > 0).
            return (style == 2u) ? ((cross < 0.0f) ? 1u : 0u) : ((cross > 0.0f) ? 1u : 0u);
        }
    }
    // 2. Native Anvil hand hint when entering from air passover (0x0B5640DB/0x09A0A7E1 = handl vs 0x0A4C9776/0x09A0A7E2 = handr)
    if (hint_alias == 0x0B5640DBu || hint_alias == 0x09A0A7E1u) {
        return (style == 2u) ? 1u : 0u;  // Left hand -> Mirrored Dash, Standard 360
    }
    if (hint_alias == 0x0A4C9776u || hint_alias == 0x09A0A7E2u) {
        return (style == 2u) ? 0u : 1u;  // Right hand -> Standard Dash, Mirrored 360
    }
    // 3. Dead-straight approach: alternate L <-> R cleanly so consecutive vaults look alive and varied!
    g_st.vault_mirror_alt_toggle ^= 1u;
    return g_st.vault_mirror_alt_toggle;
}

static inline void* FindVaultActionWithMirrorFallback(
    FnFindActionForTest fn_find,
    void* comp_ptr,
    uint32_t std_alias,
    uint32_t mir_alias,
    uint32_t* out_alias,
    uint8_t* io_mirror_f
) {
    const uint32_t comp_u32 = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(comp_ptr));
    const bool want_mir = (io_mirror_f != nullptr && *io_mirror_f != 0u && mir_alias != 0u && mir_alias != std_alias);
    if (want_mir) {
        void* act = (fn_find != nullptr) ? SafeFindAction(comp_u32, mir_alias, fn_find)
                                         : reinterpret_cast<void*>(1);
        if (act != nullptr) {
            if (out_alias != nullptr) *out_alias = mir_alias;
            return act;
        }
        *io_mirror_f = 0u;  // Legacy ActionBlock without mirrored slots -> seamless fallback to standard!
    }
    void* act = (fn_find != nullptr) ? SafeFindAction(comp_u32, std_alias, fn_find)
                                     : reinterpret_cast<void*>(1);
    if (out_alias != nullptr) *out_alias = std_alias;
    return act;
}

static inline uint8_t GetVaultStage2OverMaxTicks(uint8_t style) {
    // v6.11 (Pass 95C): Single-owner Stage-2 Over durations at 1.00x base:
    //   #148 Full-First-Half Hybrid Kong Over = 0.433s (26t), #151 Dash 1st half = 0.433s (26t),
    //   #150 360 1st half = 0.367s (22t), #149 Mantle-Up Kong = 0.567s (34t),
    //   #6610 Kong 2nd half Vault-Down / Roof-Lip = 0.300s (18t).
    static const float kBaseStage2OverTicks[3] = { 26.0f, 26.0f, 22.0f };
    const uint8_t s = (style >= 1u && style <= 3u) ? style : 1u;
    float base_t = kBaseStage2OverTicks[s - 1u];
    if (g_st.vault_context_clip == 1u) base_t = 34.0f;
    else if (g_st.vault_context_clip == 2u && s == 1u) base_t = 18.0f;
    int mt = static_cast<int>(base_t / GetVaultStage2OverRate(s) + 0.5f);
    if (mt < 12) mt = 12;
    if (mt > 38) mt = 38;
    return static_cast<uint8_t>(mt);
}

// v6.17 (Pass 96C): Single-owner restore for accelerated grab-to-grab wall-settle tail play rate.
static void RestoreWallSettlePlayRate(uint32_t action_comp) {
    if (g_st.wall_settle_rate_active == 0u) return;
    const uint32_t comp = (action_comp != 0u) ? action_comp : g_st.pPlayerActionComp;
    g_st.wall_settle_rate_active = 0u;
    if (comp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
        g_st.wallrun_boost_active == 0 && g_st.roll_rate_active == 0 &&
        g_st.vault_wide_rate_active == 0 && g_st.crouch_on == 0) {
        SafeSetLayerPlayRate(comp, 1.0f);
    }
}

// v6.23 (Pass 96Q): Hook #174 (+0x0669FBC Substate [0x1064]) & Hook #175 (+0x0662D00 Substate [0x1076])
// Single-owner root fix for instant hand-touch -> weight-shift -> eject on HumanLedge cmd==1.
static uint32_t __cdecl CanEarlyBreakWallCatchSettleHelper(
    uint32_t human_ledge_ptr, uint32_t is_climb_substate, uint32_t ret_addr
) {
    if (g_st.v4_vanilla_target_f != 0u || g_st.wall_eject_armed_f == 0u) return 0u;
    if (g_st.on_air_f != 0u || g_st.on_hang_free_f != 0u) return 0u;
    if (is_climb_substate != 0u && g_base != 0u) {
        // Strictly whitelist the two cmd==1 (Wall Eject) call sites into +0x0662D00 (NEVER cmd==0x12!).
        const uint32_t ret_rva = ret_addr - static_cast<uint32_t>(g_base);
        if (ret_rva != 0x0678048u && ret_rva != 0x0668A55u) return 0u;
    }
    if (!ValidatePlayerHumanState(human_ledge_ptr, nullptr, nullptr)) return 0u;

    float cur_t = -1.0f;
    float tot_d = 0.0f;
    if (g_st.pPlayerActionComp != 0u) {
        cur_t = SafeGetCurrentTime(g_st.pPlayerActionComp);
        tot_d = SafeGetTotalDuration(g_st.pPlayerActionComp);
    }
    return EvaluateWallCatchEarlyEjectBreakout(
        g_st.last_alias, cur_t, tot_d, g_st.wall_hang_ticks, is_climb_substate != 0u
    ) ? 1u : 0u;
}

static void ResetVaultWideFinishState(uint32_t action_comp) {
    if (g_st.vault_wide_rate_active != 0u) {
        const uint32_t comp = (action_comp != 0u) ? action_comp : g_st.pPlayerActionComp;
        if (comp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
            g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
            g_st.roll_rate_active == 0 && g_st.crouch_on == 0) {
            SafeSetLayerPlayRate(comp, 1.0f);
        }
        g_st.vault_wide_rate_active = 0u;
    }
    g_st.vault_wide_finish_phase = 0u;
    g_st.vault_wide_style = 0u;
    g_st.vault_wide_rt = 0u;
    g_st.vault_wide_is_flat_top = 0u;
    g_st.vault_wide_ji_defer = 0u;
    g_st.vault_wide_exit_ticks = 0u;
    g_st.vault_wide_exit_max_ticks = 0u;
    g_st.vault_wide_last_tick = 0u;
    g_st.vault_wide_retrigger_armed = 0u;
    g_st.vault_wide_retrigger_rt = 0u;
    g_st.vault_wide_retrigger_done = 0u;
    g_st.vault_wide_far_edge_dist = 0.0f;
    g_st.vault_wide_target_from_lip = 0.0f;
    g_st.vault_wide_carry_dist = 0.0f;
    g_st.vault_wide_max_u = 0.0f;
    g_st.vault_wide_hop_h = 0.0f;
    g_st.vault_wide_target_z = 0.0f;
    g_st.vault_wide_slope_dz = 0.0f;
    g_st.vault_wide_fx = 0.0f;
    g_st.vault_wide_fy = 1.0f;
    g_st.vault_wide_lip = {};
    g_st.vault_wide_start_pos = {};
}

static int g_submit_flags_override = -1;
static bool SubmitPlayerAliasNow(uint32_t alias) {
    FnSubmitAction fn = g_test_submit_action;
    if (fn == nullptr && g_base != 0) fn = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
    if (fn == nullptr || g_st.pPlayerActionComp == 0 || !EnsureActionCompReadyOrEvict(g_st.pPlayerActionComp)) return false;
    if (g_st.nonground_ticks > 0 && !IsNonGroundAlias(alias)) {
        if (g_cfg.log_actions != 0) LogLine("[GUARD] alias 0x%08X blocked: non-ground action set active", alias);
        return false;
    }
    if (ResolveFindActionFn() != nullptr) {
        if (SafeFindAction(g_st.pPlayerActionComp, alias) == nullptr) {
            if (g_cfg.log_actions != 0) LogLine("[GUARD] alias 0x%08X missing from active ActionComp", alias);
            return false;
        }
    }
    const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
    const int flags = (g_submit_flags_override >= 0) ? g_submit_flags_override : g_cfg.frame0_flip_cut_flags;
    fn(reinterpret_cast<void*>(static_cast<uintptr_t>(g_st.pPlayerActionComp)), nullptr, alias, flags, 0, ch_mask);
    return true;
}

static bool SubmitFlagged(uint32_t alias, int flags) {
    g_submit_flags_override = flags;
    const bool ok = SubmitPlayerAliasNow(alias);
    g_submit_flags_override = -1;
    return ok;
}

// ---------------------------------------------------------------------------
// 4. Shared Havok PhysMover Capsule Tuck (Flips + Option-B Vaults)
// ---------------------------------------------------------------------------
static float ComputeFlipCapsuleTuckWeight(float tau, float fall_shift = 0.0f) {
    if (!(tau > 0.04f) || tau >= 0.92f - fall_shift) return 0.0f;
    float rise = 1.0f;
    if (tau < 0.22f) {
        const float u = (tau - 0.04f) / 0.18f;
        rise = u * u * (3.0f - 2.0f * u);
    }
    float fall = 1.0f;
    const float te = tau + fall_shift;
    if (te > 0.68f) {
        const float u = (0.92f - te) / 0.24f;
        fall = u * u * (3.0f - 2.0f * u);
    }
    return (rise < fall) ? rise : fall;
}

static bool ApplyPlayerFlipCapsuleState(uint32_t human_ptr, float h, float r, float z_lift) {
    if (!IsLivePlayerHumanValid(human_ptr)) return false;
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);

    FnGetPhysMover fn_get_phys_mover = g_test_get_phys_mover;
    FnSetCapsuleFloat fn_set_h = g_test_set_capsule_height;
    FnSetCapsuleFloat fn_set_r = g_test_set_capsule_radius;
    FnSetCapsuleOffset fn_set_off = g_test_set_capsule_offset;
    if (fn_get_phys_mover == nullptr && g_base != 0) fn_get_phys_mover = reinterpret_cast<FnGetPhysMover>(g_base + 0x01BEDA0u);
    if (fn_set_h == nullptr && g_base != 0) fn_set_h = reinterpret_cast<FnSetCapsuleFloat>(g_base + 0x019B500u);
    if (fn_set_r == nullptr && g_base != 0) fn_set_r = reinterpret_cast<FnSetCapsuleFloat>(g_base + 0x019B520u);
    if (fn_set_off == nullptr && g_base != 0) fn_set_off = reinterpret_cast<FnSetCapsuleOffset>(g_base + 0x019B540u);
    if (!fn_get_phys_mover || !fn_set_h || !fn_set_r || !fn_set_off) return false;

    void* mover = fn_get_phys_mover(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
    if (mover == nullptr) return false;

    uint8_t raw_off[32] = {};
    float* off_vec = reinterpret_cast<float*>((reinterpret_cast<uintptr_t>(raw_off) + 15u) & ~static_cast<uintptr_t>(15u));
    off_vec[0] = 0.0f;
    off_vec[1] = 0.0f;
    off_vec[2] = z_lift;
    off_vec[3] = 0.0f;
    fn_set_off(mover, nullptr, off_vec);
    fn_set_h(mover, nullptr, h);
    fn_set_r(mover, nullptr, r);
    return true;
}

static bool ReadPlayerPhysMoverHorizVel(uint32_t human_ptr, float* out_vx, float* out_vy) {
    if (!out_vx || !out_vy) return false;
    uint32_t hptr = human_ptr;
    if (!IsLivePlayerHumanValid(hptr)) {
        hptr = g_st.pPlayerHuman;
        if (!IsLivePlayerHumanValid(hptr)) return false;
    }
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(hptr) + 0x108u);
    FnGetPhysMover fn_get_phys_mover = g_test_get_phys_mover;
    if (fn_get_phys_mover == nullptr && g_base != 0) fn_get_phys_mover = reinterpret_cast<FnGetPhysMover>(g_base + 0x01BEDA0u);
    if (!fn_get_phys_mover) return false;
    void* mover = fn_get_phys_mover(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
    if (mover == nullptr) return false;
    // Verified in HumanInAir::CanWallReboundA/B (0x00ABF4DB / 0x00ABFA00): world linear velocity at [PhysMover + 0x150]
    const float* vel = reinterpret_cast<const float*>(reinterpret_cast<const uint8_t*>(mover) + 0x150u);
    if (!std::isfinite(vel[0]) || !std::isfinite(vel[1])) return false;
    *out_vx = vel[0];
    *out_vy = vel[1];
    return true;
}

static void RestorePlayerFlipCapsule() {
    if (g_st.flip_capsule_active != 0 && IsLivePlayerHumanValid(g_st.pPlayerHuman)) {
        ApplyPlayerFlipCapsuleState(g_st.pPlayerHuman, 1.80f, 0.40f, 0.0f);
    } else if (g_st.pPlayerHuman != 0 && !IsLivePlayerHumanValid(g_st.pPlayerHuman)) {
        g_st.pPlayerHuman = 0;
    }
    g_st.flip_capsule_active = 0;
    g_st.flip_capsule_last_w = 0.0f;
}

static void UpdatePlayerFlipCapsule(uint32_t human_ptr, float tau) {
    if (g_cfg.enable_tuck_capsule == 0) {
        if (g_st.flip_capsule_active != 0) RestorePlayerFlipCapsule();
        return;
    }
    if (!IsLivePlayerHumanValid(human_ptr)) return;
    g_st.pPlayerHuman = human_ptr;

    const float shift = (g_st.arc_open_flat != 0) ? g_cfg.tuck_open_release_shift : 0.0f;
    const float w = ComputeFlipCapsuleTuckWeight(tau, shift);
    if (w > 0.001f) {
        if (g_st.flip_capsule_active != 1u || std::fabs(w - g_st.flip_capsule_last_w) >= 0.04f) {
            float target_h = g_cfg.tuck_capsule_height;
            if (target_h < 0.80f) target_h = 0.80f;
            if (target_h > 1.80f) target_h = 1.80f;
            float target_r = g_cfg.tuck_capsule_radius;
            if (target_r < 0.20f) target_r = 0.20f;
            if (target_r > 0.40f) target_r = 0.40f;
            float target_lift = g_cfg.tuck_bottom_lift;
            if (target_lift < 0.0f) target_lift = 0.0f;
            if (target_lift > 0.85f) target_lift = 0.85f;
            const float h = 1.80f - w * (1.80f - target_h);
            const float r = 0.40f - w * (0.40f - target_r);
            const float z = w * target_lift;
            if (ApplyPlayerFlipCapsuleState(human_ptr, h, r, z)) {
                g_st.flip_capsule_active = 1;
                g_st.flip_capsule_last_w = w;
            }
        }
    } else if (g_st.flip_capsule_active != 0) {
        RestorePlayerFlipCapsule();
    }
}

// v5.56: Gentle mid-air Havok capsule tuck for non-trick LT/RT/Chase jumps & swing releases (eliminates
// 1.79m ceiling/beam c=0x8 hits on swing releases & rail/trim c=0x4 clips on normal jumps; ROAM stays vanilla!).
// Reuses flip_capsule_active (2 = gentle jump/swing tuck, 1 = full flip tuck) -> zero new RuntimeState fields.
static void UpdatePlayerJumpSwingCapsule(uint32_t human_ptr, float tau, bool is_swing_release) {
    if (g_cfg.enable_tuck_capsule == 0) {
        if (g_st.flip_capsule_active == 2u) RestorePlayerFlipCapsule();
        return;
    }
    if (!IsLivePlayerHumanValid(human_ptr)) return;
    g_st.pPlayerHuman = human_ptr;

    const float w = ComputeFlipCapsuleTuckWeight(tau, 0.12f);
    if (w > 0.001f) {
        if (g_st.flip_capsule_active != 2u || std::fabs(w - g_st.flip_capsule_last_w) >= 0.04f) {
            const float target_h = is_swing_release ? 1.24f : 1.30f;
            const float target_r = 0.34f;
            const float target_lift = is_swing_release ? 0.12f : 0.22f;
            const float h = 1.80f - w * (1.80f - target_h);
            const float r = 0.40f - w * (0.40f - target_r);
            const float z = w * target_lift;
            if (ApplyPlayerFlipCapsuleState(human_ptr, h, r, z)) {
                g_st.flip_capsule_active = 2u;
                g_st.flip_capsule_last_w = w;
            }
        }
    } else if (g_st.flip_capsule_active == 2u) {
        RestorePlayerFlipCapsule();
    }
}

static void ResetPlayerFlipPlayRateAndArcState(uint32_t action_comp, bool clear_arc_state) {
    if ((g_st.flip_playrate_active != 0 || g_st.live_arc_rate_active != 0 || g_st.wallrun_boost_active != 0) &&
        action_comp != 0 && g_st.wall_settle_rate_active == 0) {
        SafeSetLayerPlayRate(action_comp, 1.0f);
    }
    g_st.flip_playrate_active = 0;
    g_st.live_arc_rate_active = 0;
    g_st.live_arc_play_rate = 1.0f;
    g_st.wallrun_boost_active = 0;
    g_st.wallrun_rate_pending = 0;
    if (clear_arc_state) {
        RestorePlayerFlipCapsule();
        g_st.arc_spline_bit4_seen = 0;
        g_st.arc_orig_s1_alias = 0;
        g_st.arc_orig_s1_act = 0;
        g_st.arc_orig_s2_act = 0;
        g_st.arc_flip_host_alias = 0;
        g_st.arc_is_vault_f = 0;
        g_st.arc_vault_style = 0;
        g_st.arc_vault_orig_s2_alias = 0;
        g_st.arc_vault_grab_handoff_f = 0;
        g_st.arc_is_lof_flip_f = 0;
        g_st.arc_lof_handoff_done_f = 0;
        g_st.arc_lof_flip_dur = 0.0f;
        g_st.arc_lof_flip_start_w = 0.0f;
        g_st.arc_orig_d_s1 = 0.0f;
        g_st.arc_orig_d_s2 = 0.0f;
        g_st.arc_total_dur = 0.0f;
        g_st.arc_tau_split = 0.5f;
        g_st.arc_pushoff_dur = 0.0f;
        g_st.arc_target_vis_dur = 0.0f;
        g_st.arc_wall_elapsed = 0.0f;
        g_st.arc_s2_overflow_dt = 0.0f;
        g_st.arc_orig_res_z = 0.0f;
        g_st.arc_pop_height = 0.0f;
        g_st.lt_drop_pop_active = 0;
        g_st.lt_drop_s1_alias = 0;
        g_st.lt_drop_s2_alias = 0;
        g_st.lt_drop_orig_res_z = 0.0f;
        g_st.lt_drop_pop_h = 0.0f;
        g_st.lt_drop_total_dur = 0.0f;
        g_st.lt_drop_elapsed = 0.0f;
        g_st.arc_open_flat = 0;
        g_st.arc_cur_sample_u = 0.0f;
        g_st.arc_cur_sample_stage = 0;
        g_st.pending_frame0_flip_launch = 0;
        g_st.arc_state_cached = 0;
        g_st.arc_wall_rebound_align = 0;
        g_st.arc_orig_s1_weights_view = {nullptr, 0, 0};
        g_st.arc_orig_s2_weights_view = {nullptr, 0, 0};
        std::memset(g_st.arc_orig_s1_end_mat, 0, sizeof(g_st.arc_orig_s1_end_mat));
        std::memset(g_st.arc_wall_facing_mat, 0, sizeof(g_st.arc_wall_facing_mat));
        g_st.live_arc_active = 0;
        g_st.live_arc_launch_grace_ticks = 0;
        g_st.live_arc_state = 0;
        g_st.live_arc_s1_alias = 0;
        g_st.live_arc_s2_alias = 0;
        g_st.live_arc_s1_act = 0;
        g_st.live_arc_s2_act = 0;
        g_st.live_arc_elapsed = 0.0f;
        g_st.midair_dive_active = 0;
        g_st.rt_vault_air_blend_armed = 0;
        g_st.rt_vault_air_blend_alias = 0;
        g_st.midair_flip_req_ticks = 0;
        g_st.midair_flip_kind = TRICK_NONE;
        g_st.flip_clip_raw_dur = 0.0f;
        g_st.flip_clip_start_t = 0.0f;
        g_st.flip_clip_rate = 1.0f;
    }
}

extern "C" void __cdecl OnPlayerEntityCapturedHelper(uint32_t new_ent) {
    if (new_ent == 0 || new_ent == g_st.pEntity) return;
    const uint32_t prev_ent = g_st.pEntity;
    g_st.pEntity = new_ent;
    g_st.pPlayerActionComp = 0;
    g_st.pPlayerHuman = 0;
    g_st.flip_capsule_active = 0;
    g_st.flip_capsule_last_w = 0.0f;
    ResetPlayerFlipPlayRateAndArcState(0, true);
    g_st.entity_ms = GetTickCount();

    g_st.on_air_f = 0;
    g_st.on_ground_f = 1;
    g_st.on_nso_f = 0;
    g_st.on_hang_f = 0;
    g_st.on_hang_free_f = 0;
    g_st.on_hang_wall_f = 0;
    g_st.on_vault_f = 0;
    g_st.nonground_ticks = 0;
    g_st.nonground_ground_ticks = 0;
    g_st.combat_ticks = 0;
    g_st.block_passive_breakfall_f = 0;
    g_st.l3_landing_roll_ticks = 0;
    g_st.vanilla_roll_guard_ticks = 0;
    g_st.roll_active = 0;
    g_st.roll_stage2 = 0;
    g_st.roll_rate_pending = 0;
    g_st.roll_rate_active = 0;
    g_st.roll_gait_hold = 0;
    g_st.roll_stick_gap = 0;
    g_st.human_in_movecycle_f = 0;
    g_st.active_layer = LAYER_ROAM;
    g_st.freeform_enable = 0;
    g_st.forced_step_enable = 0;
    g_st.v4_vanilla_target_f = 0;
    g_st.v4_selected_trick = TRICK_NONE;
    g_st.last_trig_mode = 0;
    g_st.last_trig_grace_ticks = 0;
    g_st.bar_pending_eject_a_ff = 0;
    g_st.swing_charge_kind = SWING_NONE;
    g_st.swing_hold_ticks = 0;
    g_st.swing_launch_latch = 0;
    g_st.swing_vault_latch = 0;
    g_st.vault_enable = 0;
    g_st.vault_inner_ledge_enable = 0;
    g_st.vault_inner_ledge_f = 0;
    g_st.vault_wide_blocked_f = 0;
    g_st.vault_landing_far_enable = 0;
    g_st.vault_landing_far_f = 0;
    g_st.vault_landing_low_enable = 0;
    g_st.vault_landing_low_f = 0;
    g_st.vault_to_fall_f = 0;
    g_st.vault_land_smooth_f = 0;
    g_st.vault_from_roof_lip_f = 0;
    g_st.vault_direct_valid_f = 0;
    g_st.vault_direct_enter_tick = 0;
    g_st.vault_direct_lip = {};
    g_st.vault_direct_fx = 0.0f;
    g_st.vault_direct_fy = 1.0f;
    g_st.vault_phase0_glide_active = 0;
    g_st.vault_phase0_ticks = 0;
    g_st.vault_phase0_max_ticks = 0;
    g_st.vault_phase0_last_tick = 0;
    g_st.vault_phase0_start = {};
    g_st.vault_phase0_lip = {};
    g_st.lb_entered_face_mask = 0;
    g_st.rb_entered_face_mask = 0;
    g_st.lb_x_down_ticks = 0;
    g_st.lb_y_down_ticks = 0;
    g_st.lb_b_down_ticks = 0;
    g_st.v4_native_vault_armed_ticks = 0;
    g_st.v4_native_vault_active_ticks = 0;
    g_st.v4_air_vault_timing_ticks = 0;
    g_st.air_rb_fresh_f = 0;
    g_st.v4_air_vault_touchdown_f = 0;
    g_st.v4_vault_variant = 0;
    g_st.v4_vault_entry_rt = 0;
    g_st.vault_approach_ticks = 0;
    g_st.vault_touch_ticks = 0;
    g_st.vault_ji_breakout_fired_f = 0;
    g_st.vault_ji_commit_pending_f = 0;
    g_st.vault_rt_carry_f = 0;
    g_st.vault_rt_carry_style = 0;
    g_st.vault_rt_dive_entry_f = 0;
    g_st.vault_rt_dive_ticks = 0;
    g_st.vault_anim_hold_ticks = 0;
    g_st.vault_tr_over_alias = 0;
    g_st.vault_tr_over_tick = 0;
    g_st.vault_entry_anim_tick = 0;
    g_st.vault_entry_anim_var = 0;
    g_st.vault_mirror_f = 0;
    g_st.vault_mirror_locked_f = 0;
    g_st.vault_jump_interrupt_f = 0;
    g_st.vault_hang_180_latch_f = 0;
    g_st.vault_stick_was_pushed = 0;
    g_st.vault_release_zone = 0;
    g_st.vault_stick_rel_ticks = 0;
    g_st.vault_b_entered_held = 0;
    g_st.vault_180_far_dist = 0.0f;
    g_st.vault_chain_pending_ticks = 0;
    ResetVaultWideFinishState(0u);
    g_st.roam_bar_vault_latch = 0;
    g_st.roam_hang_vault_latch = 0;
    g_st.rb_hang_vault_swap_ticks = 0;
    g_st.swing_b_vault_f = 0;
    g_st.rb_x_down_ticks = 0;
    g_st.rb_b_down_ticks = 0;
    g_st.rb_y_down_ticks = 0;
    g_st.drop_height = 0.0f;
    g_st.rt_vault_convert_f = 0;
    g_st.force_outer_hang_180_f = 0;
    g_st.free_hang_swing_armed = 0;
    g_st.swing_diag_ticks = 0;
    g_st.swing_diag_f = 0;
    g_st.swing_launch_dir_x = 0.0f;
    g_st.swing_launch_dir_y = 0.0f;
    g_st.swing_launch_dir_valid = 0u;
    g_st.swing_saved_right = {};
    g_st.swing_saved_fwd = {};
    g_st.swing_temp_aim_x = 0.0f;
    g_st.swing_temp_aim_y = 0.0f;
    g_st.swing_mat_temp_rotated_f = 0u;
    g_st.swing_self_flip_f = 0;
    g_st.swing_block_180_f = 0;
    g_st.force_swing_f = 0;
    g_st.swing_allow_release_f = 0;

    g_st.trick_intent_ticks = 0;
    g_st.trick_takeoff_ticks = 0;
    g_st.trick_used_this_air = 0;
    g_st.trick_cooldown_ticks = 0;
    g_st.trick_air_lock_ticks = 0;
    g_st.trick_jump_started = 0;
    g_st.trick_launch_tier = 0;
    g_st.player_wall_hang_latch = 0;
    g_st.wall_flick_eject_ticks = 0;
    g_st.wall_flick_settle_hold_ticks = 0;
    g_st.wall_settle_rate_active = 0;
    g_st.wall_trick_pending = 0;
    g_st.wall_eject_hold_ticks = 0;
    g_st.has_locked_target = 0;
    g_st.presolve_valid = 0;
    g_st.presolve_vault_mode = 0;
    g_st.presolve_vault_style = 0;
    g_st.lock_pulse = 0;
    g_st.r3_down_ticks = 0;
    g_st.r3_prev_down = 0;
    g_st.r3_cam_active = 0;
    g_st.manual_jump_pulse_ticks = 0;
    g_st.auto_freerun_gate_ticks = 0;
    g_st.auto_freerun_idle_ticks = 0;
    g_st.auto_freerun_unlocked = 0;
    g_st.rt_block1_expand_f = 0;
    g_st.b_drop_pulse_ticks = 0;
    g_st.b_grasp_pulse_ticks = 0;
    g_st.b_air_tap_grab_f = 0;
    g_st.b_parkour_release_guard = 0;
    g_st.y_breakfall_armed = 0;
    g_st.roll_active = 0;
    g_st.roll_stage2 = 0;
    g_st.roll_gait_hold = 0;
    g_st.human_in_movecycle_f = 0;
    g_st.roll_rate_active = 0;
    g_st.roll_rate_pending = 0;
    g_st.crouch_on = 0;
    g_st.crouch_walking = 0;
    g_st.crouch_steer_active = 0;
    g_st.ground_smooth_steer_f = 0;
    g_st.crouch_recover_armed = 0;
    g_st.crouch_rate_val = 1.0f;
    g_st.gait_rate_active = 0;
    g_st.gait_rate_val = 1.0f;
    g_st.last_win_is_grab_f = 0;
    g_st.last_win_valid = 0;
    g_st.last_win_pos = {};
    g_st.last_win_tick = 0;
    g_st.b_recent_ticks = 0;
    g_st.a_recent_ticks = 0;
    g_st.b_to_a_skip_ticks = 0;
    g_st.b_to_a_skip_pos = {};
    g_st.a_to_b_same_obj_ticks = 0;
    g_st.a_to_b_obj_pos = {};
    for (int i = 0; i < 4; ++i) {
        g_st.wall_stick_hx[i] = 0.0f;
        g_st.wall_stick_hy[i] = 0.0f;
    }
    g_st.wall_stick_hpos = 0;
    g_st.wall_stick_hcnt = 0;
    g_st.last_stick_cal_log_tick = 0;
    g_st.dive_beam_f = 0;
    g_st.dive_beam_air_ticks = 0;
    g_st.dive_beam_ground_ticks = 0;
    g_st.prev_on_air_f = 0;
    g_st.ground_smooth_steer_f = 0;
    g_st.ground_suppress_runstop_f = 0;
    g_st.ground_stick_idle_ticks = 0;
    g_st.hg_turn_rate_overridden_f = 0;
    g_st.hg_turn_rate_hg_ptr = 0;
    g_st.hg_turn_applied_a30 = 0.0f;
    g_st.hg_turn_applied_a34 = 0.0f;
    g_st.hg_turn_raw_abs_ang = 0.0f;
    g_st.flip_unfinished_roll_ticks = 0u;
    g_st.flip_clip_raw_dur = 0.0f;
    g_st.flip_clip_start_t = 0.0f;
    g_st.flip_clip_rate = 1.0f;
    g_st.last_breakfall_log_tick = ~0u;
    g_st.last_wallrun_log_tick = ~0u;

    if (prev_ent != 0 && g_cfg.log_actions != 0) {
        LogLine("[ENTITY] Player Entity changed 0x%08X -> 0x%08X (v4.0 state cleared)", prev_ent, new_ent);
    }
}

// ---------------------------------------------------------------------------
// 5. Direct XInput Stick Read & Delta-Time Helpers (Crouch Stability)
// ---------------------------------------------------------------------------
typedef DWORD (WINAPI *FnXInputGetState)(DWORD, void*);
struct HwPadState { DWORD packet; WORD buttons; BYTE lt, rt; SHORT lx, ly, rx, ry; };

static bool HwStickVec(float* ox, float* oy) {
    static FnXInputGetState fn = nullptr;
    static bool tried = false;
    static int pad = 0;
    if (!tried) {
        tried = true;
        HMODULE m = LoadLibraryA("xinput1_4.dll");
        if (m == nullptr) m = LoadLibraryA("xinput1_3.dll");
        if (m == nullptr) m = LoadLibraryA("xinput9_1_0.dll");
        if (m != nullptr) fn = reinterpret_cast<FnXInputGetState>(GetProcAddress(m, "XInputGetState"));
    }
    if (fn == nullptr) return false;
    HwPadState ps{};
    for (int k = 0; k < 4; ++k) {
        const int idx = (pad + k) & 3;
        if (fn(static_cast<DWORD>(idx), &ps) == 0) {
            pad = idx;
            *ox = static_cast<float>(ps.lx) / 32767.0f;
            *oy = static_cast<float>(ps.ly) / 32767.0f;
            return true;
        }
    }
    return false;
}

static bool HwStickPushed() {
    if (g_test_hw_stick != 0) return g_test_hw_stick > 0;
    float x = 0.0f, y = 0.0f;
    if (!HwStickVec(&x, &y)) return false;
    return std::sqrt(x * x + y * y) >= 0.30f;
}

static void ResetCrouchClock() {
    g_st.crouch_last_t = 0.0;
}

static float CrouchDt() {
    if (g_st.pause_f != 0) {
        g_st.crouch_last_t = 0.0;
        return 0.0f;
    }
    if (g_test_dt > 0.0f) return g_test_dt;
    LARGE_INTEGER f{}, c{};
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    const double now = static_cast<double>(c.QuadPart) / static_cast<double>(f.QuadPart);
    float dt = (g_st.crouch_last_t > 0.0) ? static_cast<float>(now - g_st.crouch_last_t) : 0.0f;
    g_st.crouch_last_t = now;
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.10f) dt = 0.10f;
    return dt;
}

// ---------------------------------------------------------------------------
// 6. Clean v4.46 Speed-Gated Roll (L3 Tap on LT Jog / RT Sprint) and Crouch (L3 Tap Roam)
// ---------------------------------------------------------------------------
static bool IsOurRollAlias(uint32_t a) {
    if (a == 0u) return false;
    return a == ALIAS_ROLL_HIPM || a == g_cfg.roll_alias ||
           a == g_cfg.roll_alias_lt || a == g_cfg.roll_alias_rt;
}

// v5.57: Single-owner ground locomotion exit for Roll & Crouch.
// ALIAS_LOCO_FAN (0x05923BDB) is a 3.133s blend fan whose weights are ONLY driven while HumanGround is inside
// MoveCycle (human_in_movecycle_f != 0). Submitting it while HumanGround is in Hurt (0x31663E94), Landing
// (0x6D200160), or Idle traps Ezio in slot[0] (0.09 m/s slow walk for 3.133s). When not in MoveCycle, submit
// short ALIAS_GROUND_IDLE (0x00000057, 0.20s) and seek near its end (0.16s -> ~40ms) when stick is pushed so
// HumanGround sees completion immediately and enters native MoveCycle (rva=0x5F2E28) at full sprint speed.
static uint32_t SubmitGroundLocomotionExit(bool stick_pushed, bool prefer_fan = true, bool allow_walk_alias = false, bool is_roll_exit = false) {
    if (!stick_pushed) {
        SubmitFlagged(ALIAS_GROUND_IDLE, 0);
        return ALIAS_GROUND_IDLE;
    }
    if (is_roll_exit) {
        // v5.94 (Pass 80): Strip stale 0x082FB27C (GF#6279 0.27m kneeling roll-recovery) on moving L3 roll -> MoveCycle
        // so standing out of a moving roll NEVER dips back down to a 2.78 m/s kneel (especially right after a vault)!
        if (g_st.vault_strip_roll_tr_ticks < 30u) g_st.vault_strip_roll_tr_ticks = 30u;
    }
    if (prefer_fan && g_st.human_in_movecycle_f != 0u) {
        SubmitFlagged(ALIAS_LOCO_FAN, 0);
        return ALIAS_LOCO_FAN;
    }
    if (allow_walk_alias && g_cfg.roll_alias_walk != 0u) {
        SubmitFlagged(g_cfg.roll_alias_walk, 0);
        return g_cfg.roll_alias_walk;
    }
    const bool sent = SubmitFlagged(ALIAS_GROUND_IDLE, 0);
    if (sent && prefer_fan && g_st.pPlayerActionComp != 0u) {
        // v6.10 (Pass 95A): Restore 0.16s (~40ms = 2 frames) fast exit seek on moving Roll & Crouch stand-up
        // exits (Pass 93's 0.06s/0.04s held static 0x00000057 for 140..219ms while hspd crashed 4.1 -> 0.35 m/s!).
        // Staged rolls already finish upright at t=0.91..0.93s, so 2 frames hands cleanly into MoveCycle with zero freeze.
        SafeSetCurrentTime(g_st.pPlayerActionComp, 0.16f);
    }
    return ALIAS_GROUND_IDLE;
}

static void CancelRollNow(uint32_t action_comp) {
    g_st.roll_active = 0;
    g_st.roll_age = 0;
    g_st.roll_stage2 = 0;
    g_st.roll_gait_hold = 0;
    g_st.roll_stick_gap = 0;
    g_st.roll_rate_pending = 0;
    if (g_st.roll_rate_active != 0) {
        g_st.roll_rate_active = 0;
        const uint32_t comp = (action_comp != 0u) ? action_comp : g_st.pPlayerActionComp;
        if (comp != 0u) SafeSetLayerPlayRate(comp, 1.0f);
    }
}

static bool FireRollNow(bool is_rt, bool stick_pushed, bool mini_roll = false) {
    if (g_st.pPlayerActionComp == 0 || g_st.nonground_ticks > 0 || g_st.vanilla_roll_guard_ticks > 0) return false;
    if (g_st.on_ground_f == 0 || g_st.on_air_f != 0 || g_st.on_hang_f != 0 ||
        g_st.on_nso_f != 0 || g_st.on_vault_f != 0) {
        return false;
    }
    if (g_st.wallrun_boost_active != 0 || IsWallRunUpAlias(g_st.last_alias)) return false;
    if (g_base != 0 && (GetTickCount() - g_st.entity_ms) <= 2500u) return false;
    g_st.l3_landing_roll_ticks = 0;
    g_st.y_breakfall_armed = 0;

    // v6.07 (Pass 93): Both moving AND stationary manual rolls use the full 1.000s upright-finishing
    // ACU #5851 clips (#4749 LT/stationary/mini-roll, #4 RT moving sprint-roll) so roll-to-stand NEVER
    // falls back to crouched 0.667s #3 (0x010AD729) unless staged aliases are absent.
    uint32_t alias = (mini_roll || !is_rt || !stick_pushed)
                         ? (g_cfg.roll_alias_lt ? g_cfg.roll_alias_lt : g_cfg.roll_alias)
                         : (g_cfg.roll_alias_rt ? g_cfg.roll_alias_rt : g_cfg.roll_alias);
    if (alias == 0u) alias = g_cfg.roll_alias ? g_cfg.roll_alias : ALIAS_ROLL_HIPM;
    // Fallback gracefully to LT roll or vanilla roll (0x010AD729) if missing in active ActionComp
    if (ResolveFindActionFn() != nullptr) {
        if (!IsFindActionCompReady(g_st.pPlayerActionComp)) return false;
        if (SafeFindAction(g_st.pPlayerActionComp, alias) == nullptr) {
            alias = g_cfg.roll_alias_lt ? g_cfg.roll_alias_lt : ALIAS_ROLL_HIPM;
            if (SafeFindAction(g_st.pPlayerActionComp, alias) == nullptr) {
                alias = g_cfg.roll_alias ? g_cfg.roll_alias : ALIAS_ROLL_HIPM;
            }
        }
    }
    const bool is_staged_alias = (alias == g_cfg.roll_alias_lt || alias == g_cfg.roll_alias_rt);
    const float rate = mini_roll
                           ? g_cfg.roll_lt_play_rate
                           : (is_staged_alias ? (is_rt ? g_cfg.roll_rt_play_rate : g_cfg.roll_lt_play_rate) : 1.0f);
    const float safe_rate = (rate > 0.25f && rate < 3.5f) ? rate : 1.0f;
    float seek_sec = 0.0f;
    int body_ticks = 24;
    if (mini_roll) {
        // v6.17 (Pass 96H-3): End-phase roll-out recovery on 1.000s ACU #5851 (#4749) for cut-short flips (<68%):
        // seek=0.42s skips the 0.13..0.27s leg-kicked-up entry pose completely (HipsZ=0.19m -> 0.88m smooth stand-up
        // roll-out into sprint, 22t @ 1.35x = 367ms — zero leg-out flash pose!).
        seek_sec = 0.42f;
        body_ticks = static_cast<int>((0.91f - seek_sec) * 60.0f / safe_rate + 0.5f);
        if (body_ticks < 18) body_ticks = 18;
    } else {
        const int base_ticks = is_staged_alias ? (is_rt ? g_cfg.roll_rt_body_ticks : g_cfg.roll_lt_body_ticks) : 42;
        seek_sec = (is_staged_alias && std::isfinite(g_cfg.roll_entry_seek_sec) && g_cfg.roll_entry_seek_sec > 0.005f)
                       ? g_cfg.roll_entry_seek_sec
                       : 0.0f;
        if (seek_sec > 0.30f) seek_sec = 0.30f;
        const int raw_body_ticks = static_cast<int>(static_cast<float>(base_ticks > 10 ? base_ticks : 56) / safe_rate);
        const int trim_ticks = (seek_sec > 0.005f) ? static_cast<int>(seek_sec * 60.0f / safe_rate + 0.5f) : 0;
        body_ticks = (raw_body_ticks - trim_ticks >= 18) ? (raw_body_ticks - trim_ticks) : 18;
    }

    g_st.roll_body_ticks = static_cast<uint16_t>(body_ticks > 10 ? body_ticks : 16);
    g_st.roll_stage2 = g_st.roll_body_ticks;
    // v4.46 Bug Fix: crisp +6 tick (~0.10s) exit tail instead of +45/+30 (0.75s post-roll parkour lockout!)
    g_st.roll_active = static_cast<uint16_t>(g_st.roll_body_ticks + 6);
    g_st.roll_age = 0;
    g_st.roll_gait = is_rt ? 2 : 1;
    g_st.roll_ledge_seen = 0;
    g_st.roll_bump_seen = 0;
    g_st.roll_nofollow = is_staged_alias ? 1 : 0;
    g_st.roll_rate_val = safe_rate;

    // v5.78: Explicit flags=0 on Roll entry (keeps smooth skeletal cross-fade down while Flips use Frame0FlipCutFlags=2!)
    const bool sent = SubmitFlagged(alias, 0);
    if (!sent) {
        CancelRollNow(g_st.pPlayerActionComp);
        return false;
    }
    g_st.last_alias = alias;
    if (seek_sec > 0.005f) {
        // v5.35 ([A-24]): Trim the dive-in lead-in straight into the tucked shoulder roll!
        SafeSetCurrentTime(g_st.pPlayerActionComp, seek_sec);
    }
    if (std::fabs(safe_rate - 1.0f) > 0.01f) {
        // Apply immediately and re-stamp at tick 2 so gait/layer submit never overrides roll tempo
        if (SafeSetLayerPlayRate(g_st.pPlayerActionComp, safe_rate)) {
            g_st.roll_rate_active = 1;
        }
        g_st.roll_rate_pending = 2;
    }
    if (g_cfg.log_actions != 0) {
        LogLine("[ROLL] fired mode=%s stick=%d alias=0x%08X body=%u rate=%.2fx seek=%.2fs",
                mini_roll ? "MINI" : (is_rt ? "RT" : "LT"), stick_pushed ? 1 : 0, alias,
                static_cast<unsigned>(g_st.roll_body_ticks), static_cast<double>(safe_rate),
                static_cast<double>(seek_sec));
    }
    return true;
}

static void RollTick(bool stick_pushed) {
    // v4.46 Bug Fix: Clear stale 900-tick nonground_ticks after 6 consecutive clean grounded ticks
    // so L3 Roll & Crouch NEVER silently fail for 15s after landing on a roof!
    if (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 && g_st.on_nso_f == 0) {
        if (g_st.nonground_ticks > 0) {
            if (++g_st.nonground_ground_ticks >= 6u) {
                g_st.nonground_ticks = 0;
                g_st.nonground_ground_ticks = 0;
            } else {
                --g_st.nonground_ticks;
            }
        } else {
            g_st.nonground_ground_ticks = 0;
        }
    } else {
        g_st.nonground_ground_ticks = 0;
        if (g_st.nonground_ticks > 0) --g_st.nonground_ticks;
    }
    if (g_st.roll_gait_hold > 0) --g_st.roll_gait_hold;
    if (g_st.roll_stick_gap > 0) --g_st.roll_stick_gap;

    // v5.57: Abort roll cleanly on real non-ground/ledge interrupts.
    // Do NOT kill roll on the stale 3s combat_ticks timer — RT-escape rolls fire intentionally while combat_ticks > 0
    // (real mid-roll combat submits already cancel roll synchronously inside RouteSubmittedAliasHelper), and silently
    // zeroing roll_stage2 while 0x010ADBF9 was still playing froze Ezio on the last frame of the roll rotating in place!
    // Also, if on_nso_f flips mid-roll while 0x010ADBF9 is still playing, exit cleanly instead of orphaning the clip.
    if (g_st.roll_active > 0) {
        if (g_st.roll_ledge_seen != 0 || g_st.on_air_f != 0 || g_st.on_hang_f != 0) {
            CancelRollNow(g_st.pPlayerActionComp);
            return;
        }
        if (g_st.on_nso_f != 0) {
            const bool still_on_roll = IsOurRollAlias(g_st.last_alias);
            CancelRollNow(g_st.pPlayerActionComp);
            if (still_on_roll && g_st.pPlayerActionComp != 0u) {
                g_st.nonground_ticks = 0;
                SubmitGroundLocomotionExit(stick_pushed, g_st.roll_bump_seen == 0, g_st.roll_nofollow == 0, true);
            }
            return;
        }
    }

    if (g_st.roll_rate_pending > 0 && --g_st.roll_rate_pending == 0 && g_st.pPlayerActionComp != 0) {
        if (SafeSetLayerPlayRate(g_st.pPlayerActionComp, g_st.roll_rate_val)) {
            g_st.roll_rate_active = 1;
        }
    }
    if (g_st.roll_stage2 > 0) {
        if (--g_st.roll_stage2 == 0) {
            if (g_st.roll_rate_active != 0) {
                g_st.roll_rate_active = 0;
                if (g_st.pPlayerActionComp != 0) SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
            }
            // v6.13 (Pass 95C-3): CRITICAL soft-lock guard! NEVER submit 0x00000057 ground exit over an already-active
            // jump takeoff (0x0112B589 / live_arc / flip / vault)! Require IsOurRollAlias(g_st.last_alias) so RollTick
            // ONLY exits when our roll clip is actually still on Layer 0 (fixes floating stuck-in-air 10.5s soft-lock!).
            if (g_st.roll_ledge_seen == 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 && g_st.on_nso_f == 0 &&
                g_st.on_vault_f == 0 && g_st.live_arc_active == 0 && g_st.arc_flip_host_alias == 0 &&
                IsOurRollAlias(g_st.last_alias)) {
                g_st.nonground_ticks = 0;
                // v5.57: Single-owner MoveCycle-aware ground exit (never traps Ezio in 0.09 m/s slow walk!)
                SubmitGroundLocomotionExit(stick_pushed, g_st.roll_bump_seen == 0, g_st.roll_nofollow == 0, true);
                if (stick_pushed && g_st.roll_bump_seen != 0) {
                    g_st.roll_stick_gap = 4;
                }
                g_st.roll_gait_hold = (stick_pushed && g_cfg.roll_gait_hold_ticks > 0)
                    ? static_cast<uint16_t>(g_cfg.roll_gait_hold_ticks) : 0;
            }
        }
    }
    if (g_st.roll_active > 0) {
        --g_st.roll_active;
        if (g_st.roll_age < 0xFFFFu) ++g_st.roll_age;
    } else if (g_st.roll_rate_active != 0) {
        g_st.roll_rate_active = 0;
        if (g_st.pPlayerActionComp != 0) SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
    }
}

static inline bool IsOurCrouchAlias(uint32_t a) {
    if (a == 0u) return false;
    return a == g_cfg.crouch_alias_idle ||
           a == g_cfg.crouch_alias_walk ||
           a == g_cfg.crouch_alias_turn_l90 ||
           a == g_cfg.crouch_alias_turn_r90 ||
           a == g_cfg.crouch_alias_turn_l180 ||
           a == g_cfg.crouch_alias_turn_r180 ||
           a == 0x28A3A8E2u;
}

static inline uint32_t ResolveCrouchAlias(uint32_t primary, uint32_t fallback) {
    if (primary == 0u) return fallback;
    if (ResolveFindActionFn() != nullptr) {
        if (g_st.pPlayerActionComp != 0u) {
            if (SafeFindAction(g_st.pPlayerActionComp, primary) != nullptr) return primary;
            return fallback;
        }
    }
    return primary;
}

static inline void ResetCrouchRuntimeState(uint32_t comp = 0u) {
    g_st.crouch_on = 0;
    g_st.crouch_walking = 0;
    g_st.crouch_steer_active = 0;
    g_st.crouch_cancel_ticks = 0;
    g_st.crouch_rel_ticks = 0;
    g_st.crouch_walk_retry_ticks = 0;
    g_st.crouch_turn_ticks = 0;
    g_st.crouch_turn_cd_ticks = 0;
    g_st.crouch_active_alias = 0;
    ResetCrouchClock();
    if (g_st.crouch_rate_val != 1.0f) {
        const uint32_t ac = (comp != 0u) ? comp : g_st.pPlayerActionComp;
        if (ac != 0u) SafeSetLayerPlayRate(ac, 1.0f);
        g_st.crouch_rate_val = 1.0f;
    }
}

static void CrouchExitNow(bool stick_hold) {
    if (g_st.crouch_on == 0) return;
    [[maybe_unused]] const uint32_t prev_al = g_st.crouch_active_alias;
    g_st.nonground_ticks = 0;
    g_st.crouch_recover_armed = 0;
    ResetCrouchRuntimeState(g_st.pPlayerActionComp);
    // Clear crouch state & restore 1.00x BEFORE exit submit so custom rate never leaks, and route through
    // MoveCycle-aware SubmitGroundLocomotionExit so uncrouching smoothly cross-fades into stand or sprint!
    [[maybe_unused]] const uint32_t exit_a = SubmitGroundLocomotionExit(stick_hold, true, false);
    if (g_cfg.log_actions != 0) LogLine("[CROUCH] OFF prev=0x%08X exit=0x%08X", prev_al, exit_a);
}

static void CrouchTick(bool toggle_edge, bool stick_pushed, bool lt_held, bool rt_held,
                       bool fast_walk_held = false, float stick_mag = 0.0f) {
    if (g_st.crouch_walk_retry_ticks > 0) --g_st.crouch_walk_retry_ticks;
    if (g_st.crouch_turn_cd_ticks > 0) --g_st.crouch_turn_cd_ticks;
    const bool stick_hold = stick_pushed || (g_st.crouch_on != 0 && HwStickPushed());
    const bool ground_ok = g_st.on_ground_f != 0 && g_st.on_nso_f == 0 && g_st.on_air_f == 0 &&
                           g_st.on_hang_f == 0 && g_st.on_hide_f == 0 && g_st.roll_active == 0 &&
                           g_st.combat_ticks == 0 && g_st.pPlayerActionComp != 0;

    if (g_st.on_hide_f != 0) {
        if (g_st.crouch_on != 0) {
            g_st.crouch_recover_armed = 0;
            ResetCrouchRuntimeState(g_st.pPlayerActionComp);
        }
        return;
    }

    if (g_st.crouch_on == 0 && g_st.crouch_rate_val != 1.0f) {
        g_st.crouch_rate_val = 1.0f;
        if (g_st.pPlayerActionComp != 0) SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
    }

    bool air_cond = !ground_ok && (g_st.on_air_f != 0 || g_st.on_hang_f != 0 || g_st.on_nso_f != 0 || g_st.roll_active > 0 || g_st.combat_ticks > 0);
    if (air_cond && g_st.crouch_on != 0 && g_st.on_ground_f != 0 && g_st.on_nso_f == 0 && g_st.on_hang_f == 0 &&
        g_st.roll_active == 0 && g_st.combat_ticks == 0) {
        if (g_st.crouch_air_on == 0) {
            g_st.crouch_air_on = 1;
            g_st.crouch_air_ticks = 0;
            g_st.crouch_air_z0 = g_st.player_coords.z;
        }
        if (g_st.crouch_air_ticks < 90 && std::fabs(g_st.player_coords.z - g_st.crouch_air_z0) < 0.25f) {
            ++g_st.crouch_air_ticks;
            air_cond = false;
        }
    } else {
        g_st.crouch_air_on = 0;
    }

    // Any parkour trigger cancels crouch cleanly so free-run starts immediately
    if (g_st.crouch_on != 0 && (lt_held || rt_held)) {
        CrouchExitNow(stick_hold);
        return;
    }

    if (g_st.crouch_on != 0 && air_cond) {
        const uint16_t lim = static_cast<uint16_t>(g_cfg.crouch_cancel_delay_sec * 60.0f + 1.0f);
        if (++g_st.crouch_cancel_ticks >= lim) {
            ResetCrouchRuntimeState(g_st.pPlayerActionComp);
            g_st.crouch_recover_armed = (g_st.roll_active == 0 && g_st.combat_ticks == 0) ? 1 : 0;
            g_st.crouch_recover_ticks = 0;
            if (g_cfg.log_actions != 0) LogLine("[CROUCH] cancelled (air/hang/combat)");
        }
    } else {
        g_st.crouch_cancel_ticks = 0;
    }

    if (g_st.crouch_recover_armed != 0 && g_st.crouch_on == 0) {
        if (++g_st.crouch_recover_ticks > 120) {
            g_st.crouch_recover_armed = 0;
        } else if (ground_ok && stick_hold && g_st.crouch_recover_ticks >= 4) {
            g_st.nonground_ticks = 0;
            SubmitGroundLocomotionExit(true, true, false);
            g_st.crouch_recover_armed = 0;
        }
    }

    if (!toggle_edge && g_st.crouch_on == 0) return;

    const uint32_t idle_al = ResolveCrouchAlias(g_cfg.crouch_alias_idle, 0x28A3A8E2u);
    const uint32_t walk_al = ResolveCrouchAlias(g_cfg.crouch_alias_walk, 0x06E89D6Au);

    bool started_walk_this_tick = false;
    bool started_turn_this_tick = false;
    if (toggle_edge) {
        if (g_st.crouch_on == 0 && ground_ok && g_st.nonground_ticks == 0) {
            const uint32_t al = stick_hold ? walk_al : idle_al;
            g_st.nonground_ticks = 0;
            if (SubmitFlagged(al, 0)) {
                g_st.crouch_on = 1;
                g_st.crouch_walking = stick_hold ? 1 : 0;
                g_st.crouch_active_alias = al;
                started_walk_this_tick = stick_hold;
                g_st.crouch_steer_active = 0;
                g_st.crouch_turn_ticks = 0;
                g_st.crouch_turn_cd_ticks = 0;
                g_st.crouch_walk_retry_ticks = 0;
                g_st.crouch_rate_val = 1.0f;
                ResetCrouchClock();
                if (g_cfg.log_actions != 0) LogLine("[CROUCH] ON alias=0x%08X moving=%d", al, stick_hold ? 1 : 0);
            }
        } else if (g_st.crouch_on != 0) {
            CrouchExitNow(stick_hold);
        }
    }

    if (g_st.crouch_on != 0 && !air_cond) {
        if (stick_hold) g_st.crouch_rel_ticks = 0;

        // Analog Arno crouch cadence calibrated to ACU #7092 WalkCr (2.05 m/s native @ 1.00x):
        //   - Light stick tilt -> CrouchRateWalk   (0.90x ~1.85 m/s brisk stealth walk)
        //   - Full left-stick  -> CrouchRateJog    (1.30x ~2.67 m/s agile Unity crouch jog)
        //   - Roam A held      -> CrouchRateSprint (1.55x ~3.18 m/s fast crouch hustle)
        auto ClampRate = [](float r) -> float {
            if (r < 0.45f) return 0.45f;
            if (r > 2.40f) return 2.40f;
            return r;
        };
        auto ComputeWantRate = [&]() -> float {
            const float r_walk = ClampRate(g_cfg.crouch_rate_walk);
            float r_jog = ClampRate(g_cfg.crouch_rate_jog);
            if (r_jog < r_walk) r_jog = r_walk;
            float r_spr = ClampRate(g_cfg.crouch_rate_sprint);
            if (r_spr < r_jog) r_spr = r_jog;
            const float dz = (g_cfg.stick_deadzone > 0.05f && g_cfg.stick_deadzone < 0.80f)
                ? g_cfg.stick_deadzone : 0.12f;
            const float eff_mag = (stick_mag > 0.0f) ? stick_mag : (stick_hold ? 1.0f : 0.0f);
            float u = (eff_mag - dz) / (1.0f - dz);
            if (u < 0.0f) u = 0.0f;
            if (u > 1.0f) u = 1.0f;
            if (fast_walk_held) {
                const float lo = (r_walk + 0.25f < r_spr) ? (r_walk + 0.25f) : r_spr;
                return ClampRate(lo + u * (r_spr - lo));
            }
            return ClampRate(r_walk + u * (r_jog - r_walk));
        };

        // 1. Compute live camera-relative stick heading vs current crouch facing
        bool has_dir = false;
        float tx = 0.0f, ty = 1.0f, err = 0.0f, abs_err = 0.0f;
        if (stick_hold) {
            const float dx = g_st.direction_input.x;
            const float dy = g_st.direction_input.y;
            const float d2 = dx * dx + dy * dy;
            if (d2 > 1e-4f && std::isfinite(d2)) {
                const float dinv = 1.0f / std::sqrt(d2);
                tx = dx * dinv;
                ty = dy * dinv;
                if (g_st.crouch_steer_active == 0) {
                    const float rx = g_st.player_rotation.x;
                    const float ry = g_st.player_rotation.y;
                    const float r2 = rx * rx + ry * ry;
                    if (r2 > 1e-4f && std::isfinite(r2)) {
                        const float rinv = 1.0f / std::sqrt(r2);
                        g_st.crouch_steer_fx = rx * rinv;
                        g_st.crouch_steer_fy = ry * rinv;
                    } else {
                        g_st.crouch_steer_fx = tx;
                        g_st.crouch_steer_fy = ty;
                    }
                    g_st.crouch_steer_active = 1;
                }
                const float ox = g_st.crouch_steer_fx;
                const float oy = g_st.crouch_steer_fy;
                err = std::atan2(ox * ty - oy * tx, ox * tx + oy * ty);
                abs_err = std::fabs(err);
                has_dir = true;
            }
        }

        // 2. Pass 94 Synced Real-Time Arno Plant-and-Step Turn Pivot (65..135 deg -> #17/#18 90-deg 0.667s;
        //    >=135 deg -> #2924/#16 180-deg #4710 0.667s) at true 1.00x play rate (ZERO 2.6x spazzing legs!).
        //    Works identically from BOTH Crouch Idle and Crouch Walk with ZERO giant semicircle arc!
        if (stick_hold && has_dir && g_st.crouch_turn_ticks == 0 && g_st.crouch_turn_cd_ticks == 0 && abs_err >= 1.134f) {
            const bool is_180 = (abs_err >= 2.356f);
            const uint32_t raw_turn = is_180
                ? ((err >= 0.0f) ? g_cfg.crouch_alias_turn_l180 : g_cfg.crouch_alias_turn_r180)
                : ((err >= 0.0f) ? g_cfg.crouch_alias_turn_l90  : g_cfg.crouch_alias_turn_r90);
            const uint32_t turn_al = ResolveCrouchAlias(raw_turn, 0u);
            if (turn_al != 0u) {
                g_st.nonground_ticks = 0;
                if (SubmitFlagged(turn_al, 0)) {
                    g_st.crouch_walking = 1;
                    g_st.crouch_active_alias = turn_al;
                    g_st.crouch_turn_ticks = is_180 ? 39u : 37u;
                    g_st.crouch_rate_val = 1.00f;
                    started_turn_this_tick = true;
                    started_walk_this_tick = false;
                    ResetCrouchClock();
                    if (g_st.pPlayerActionComp != 0) SafeSetLayerPlayRate(g_st.pPlayerActionComp, g_st.crouch_rate_val);
                    if (g_cfg.log_actions != 0) {
                        LogLine("[CROUCH_TURN] alias=0x%08X ang=%.0fdeg %s", turn_al,
                                static_cast<double>(err * 57.29578f), is_180 ? "180" : "90");
                    }
                }
            }
        }

        // 3. State Transitions: Active Step-Turn completion / Idle -> Walk / Walk -> Idle
        if (g_st.crouch_turn_ticks > 0 && !started_turn_this_tick) {
            if (--g_st.crouch_turn_ticks == 0) {
                g_st.crouch_turn_cd_ticks = 8u;
                if (stick_hold) {
                    g_st.nonground_ticks = 0;
                    SubmitFlagged(walk_al, 0);
                    g_st.crouch_walking = 1;
                    g_st.crouch_active_alias = walk_al;
                    started_walk_this_tick = true;
                } else {
                    SubmitFlagged(idle_al, g_cfg.crouch_stop_flags);
                    g_st.crouch_walking = 0;
                    g_st.crouch_active_alias = idle_al;
                    g_st.crouch_steer_active = 0;
                    if (g_st.pPlayerActionComp != 0) SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
                    g_st.crouch_rate_val = 1.0f;
                }
            } else if (g_st.pPlayerActionComp != 0) {
                SafeSetLayerPlayRate(g_st.pPlayerActionComp, g_st.crouch_rate_val);
            }
        } else if (g_st.crouch_turn_ticks == 0) {
            if (stick_hold && g_st.crouch_walking == 0 && g_st.crouch_walk_retry_ticks == 0) {
                g_st.nonground_ticks = 0;
                if (SubmitFlagged(walk_al, 0)) {
                    g_st.crouch_walking = 1;
                    g_st.crouch_active_alias = walk_al;
                    started_walk_this_tick = true;
                    ResetCrouchClock();
                } else {
                    g_st.crouch_walk_retry_ticks = 6;
                }
            } else if (!stick_hold && g_st.crouch_walking != 0 && ++g_st.crouch_rel_ticks >= 10) {
                SubmitFlagged(idle_al, g_cfg.crouch_stop_flags);
                g_st.crouch_walking = 0;
                g_st.crouch_active_alias = idle_al;
                g_st.crouch_steer_active = 0;
                ResetCrouchClock();
            }
        }

        // 4. Native Infinite-Loop WalkCr (#14, 10295 Loop=0) Play-Rate Control (ZERO Edward step-toggle hacks!)
        float step_dt = 0.0f;
        if (g_st.crouch_walking != 0) {
            step_dt = CrouchDt();
            const float eff_dt = (step_dt > 1e-4f) ? step_dt : (1.0f / 60.0f);
            if (g_st.crouch_turn_ticks == 0) {
                const float want = ComputeWantRate();
                if (started_walk_this_tick) {
                    g_st.crouch_rate_val = want;
                } else {
                    const float max_delta = 9.0f * eff_dt;
                    float diff = want - g_st.crouch_rate_val;
                    if (diff > max_delta) diff = max_delta;
                    if (diff < -max_delta) diff = -max_delta;
                    g_st.crouch_rate_val = ClampRate(g_st.crouch_rate_val + diff);
                }
                if (g_st.pPlayerActionComp != 0) {
                    SafeSetLayerPlayRate(g_st.pPlayerActionComp, g_st.crouch_rate_val);
                }
            }
        } else {
            if (std::fabs(g_st.crouch_rate_val - 1.0f) > 0.01f) {
                if (g_st.pPlayerActionComp != 0) SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
                g_st.crouch_rate_val = 1.0f;
            }
        }

        // 5. v6.08 (Pass 94) 1:1 Foot-Synced Crouch Yaw Steering (ZERO giant arc & ZERO foot/yaw desync!):
        //    - Active 90/180 step-turn pivot: lock angular velocity 1:1 to remaining clip duration (abs_err / rem_sec,
        //      clamped 1.8..7.5 rad/s -> ~2.5 rad/s for 90 deg, ~4.8 rad/s for 180 deg) so world facing completes
        //      exact 0% -> 100% on the exact final step of Arno's 0.667s foot-plant clip (removes 14.5 rad/s snap!).
        //    - Sub-65 deg smooth steering: gentle 3.60 rad/s (<=14 deg) ramping cleanly to 10.50 rad/s.
        if (g_st.crouch_walking != 0 && stick_hold && has_dir) {
            const float ox = g_st.crouch_steer_fx;
            const float oy = g_st.crouch_steer_fy;
            const float eff_dt = (step_dt > 1e-4f) ? step_dt : (1.0f / 60.0f);
            float turn_rate = 5.00f;
            if (g_st.crouch_turn_ticks > 0) {
                const float rem_sec = (g_st.crouch_turn_ticks > 3u)
                    ? (static_cast<float>(g_st.crouch_turn_ticks) / 60.0f) : 0.05f;
                turn_rate = std::clamp(abs_err / rem_sec, 1.80f, 7.50f);
            } else {
                const float u_c = std::clamp((abs_err - 0.25f) / 0.65f, 0.0f, 1.0f);
                const float s_c = u_c * u_c * (3.0f - 2.0f * u_c);
                turn_rate = 3.60f + (10.50f - 3.60f) * s_c;
            }
            const float max_step = turn_rate * eff_dt;
            const float step = std::clamp(err, -max_step, max_step);
            const float cs = std::cos(step);
            const float sn = std::sin(step);
            const float nx = ox * cs - oy * sn;
            const float ny = ox * sn + oy * cs;
            const float nlen = std::sqrt(nx * nx + ny * ny);
            if (nlen > 1e-4f && std::isfinite(nlen)) {
                g_st.crouch_steer_fx = nx / nlen;
                g_st.crouch_steer_fy = ny / nlen;
            }
        } else {
            g_st.crouch_steer_active = 0;
        }
    }
}

// ---------------------------------------------------------------------------
// 7. v5.54 Unified Sequence, Collision & Animation-Timing Telemetry Helpers
// ---------------------------------------------------------------------------
static inline bool IsIgnoreGravityFlipHost(uint32_t alias) {
    return alias == ALIAS_HOST_F2_95 || alias == ALIAS_HOST_F3_96;
}

// v5.63: Single-Owner Ballistic Control Parabola shared across Targeting (v4_targeting.h) & Open Arcs (v4_tricks.h)!
//   One real projectile trajectory: z(x) = tan(pitch) * x + 4 * peak * (x/dist) * (1 - x/dist)
//   - Starts at (0, 0), arches smoothly to peak at x = dist/2 (catching overhead bars & ledges along the arc),
//     lands at (dist, tan(pitch)*dist), and drops naturally under gravity for x > dist.
//   - Driven strictly by 4 F10-tunable INI keys: LTJumpDist/LTJumpPeak & RTJumpDist/RTJumpPeak + continuous camera pitch!
struct ControlParabola {
    float dist = 5.20f;       // Level horizontal span D (m)
    float peak = 1.15f;       // Ballistic apex height h_peak above chord (m)
    float aim_slope = 0.0f;   // Exact tan(cam_eff_deg) pitch tilt
    float k_drop = 0.0f;      // Downward gravity droop when looking DOWN
    float pitch_norm = 0.0f;  // Smooth pitch tilt [-1.0 DOWN .. 0.0 LEVEL .. +1.0 UP]

    // Camera-pitch aim curve for landings (0 at LEVEL, rises on UP, curves down under gravity on DOWN):
    float EvalAimRayZ(float x) const {
        if (!(x > 0.0f)) return 0.0f;
        return aim_slope * x - k_drop * x * x;
    }

    // True ballistic flight arch passing through (0, 0), apex peak at x = dist/2, and landing at (dist, EvalAimRayZ(dist)):
    float EvalFlightArcZ(float x) const {
        if (!(x > 0.0f) || !(dist > 0.25f)) return 0.0f;
        const float u = x / dist;
        return EvalAimRayZ(x) + 4.0f * peak * u * (1.0f - u);
    }
};

static inline ControlParabola EvalControlParabola(bool is_rt, float cam_eff_deg) {
    const float base_d = is_rt
        ? std::clamp(g_cfg.rt_jump_dist, 2.50f, 7.20f)
        : std::clamp(g_cfg.lt_jump_dist, 1.80f, 5.50f);
    const float base_p = is_rt
        ? std::clamp(g_cfg.rt_jump_peak, 0.35f, 2.50f)
        : std::clamp(g_cfg.lt_jump_peak, 0.25f, 1.80f);
    const float p = std::clamp(cam_eff_deg / 28.0f, -1.0f, 1.0f);
    const float eff_clamped = std::clamp(cam_eff_deg, -45.0f, 45.0f);
    ControlParabola out{};
    out.pitch_norm = p;
    out.aim_slope = std::tan(eff_clamped * 0.0174532925f);
    if (p >= 0.0f) {
        out.peak = base_p * (1.0f + 0.45f * p);
        out.dist = base_d * (1.0f + 0.08f * p);
        out.aim_slope *= 1.25f;
        out.k_drop = 0.0f;
    } else {
        const float dn = -p;
        out.peak = base_p * (1.0f - 0.65f * dn);
        out.dist = base_d * (1.0f - 0.14f * dn);
        out.k_drop = (0.35f * base_p / (base_d * base_d)) * dn;
    }
    return out;
}

struct PhysMoverTelemetry {
    float vx = 0.0f;
    float vy = 0.0f;
    float vz = 0.0f;
    float hspd = 0.0f;
    float cap_h = 1.80f;
    float cap_r = 0.40f;
    float cap_z = 0.0f;
    uint32_t contacts = 0u;
    bool valid = false;
};

static bool ReadPlayerPhysMoverTelemetry(uint32_t human_ptr, PhysMoverTelemetry* out) {
    if (!out) return false;
    *out = PhysMoverTelemetry{};
    uint32_t hptr = human_ptr;
    if (!IsLivePlayerHumanValid(hptr)) {
        hptr = g_st.pPlayerHuman;
        if (!IsLivePlayerHumanValid(hptr)) return false;
    }
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(hptr) + 0x108u);
    FnGetPhysMover fn_get_phys_mover = g_test_get_phys_mover;
    if (fn_get_phys_mover == nullptr && g_base != 0) fn_get_phys_mover = reinterpret_cast<FnGetPhysMover>(g_base + 0x01BEDA0u);
    if (!fn_get_phys_mover) return false;
    void* mover = fn_get_phys_mover(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
    if (mover == nullptr) return false;
    const uintptr_t m_addr = reinterpret_cast<uintptr_t>(mover);
    if (g_base != 0u && !IsSafeReadablePtr(m_addr, 0x160u)) return false;
    const uint8_t* mb = reinterpret_cast<const uint8_t*>(mover);
    const float* vel = reinterpret_cast<const float*>(mb + 0x150u);
    if (std::isfinite(vel[0]) && std::isfinite(vel[1]) && std::isfinite(vel[2])) {
        out->vx = vel[0];
        out->vy = vel[1];
        out->vz = vel[2];
        out->hspd = std::sqrt(vel[0] * vel[0] + vel[1] * vel[1]);
    }
    const float ch = *reinterpret_cast<const float*>(mb + 0x7Cu);
    const float cr = *reinterpret_cast<const float*>(mb + 0x78u);
    const float cz = *reinterpret_cast<const float*>(mb + 0x58u);
    if (std::isfinite(ch) && ch > 0.05f && ch < 4.0f) out->cap_h = ch;
    if (std::isfinite(cr) && cr > 0.05f && cr < 2.0f) out->cap_r = cr;
    if (std::isfinite(cz) && cz > -2.0f && cz < 2.0f) out->cap_z = cz;
    // Verified in PhysMover::HasContact (+0x018BB80): array ptr at [mover+0x10], count=(*(u16*)(mover+0x16)&0x3FFF), stride 0x40, flags at +0x28
    const uint32_t c_ptr = *reinterpret_cast<const uint32_t*>(mb + 0x10u);
    const uint16_t c_cnt_raw = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(mb + 0x16u) & 0x3FFFu);
    const size_t c_cnt = (c_cnt_raw > 32u) ? 32u : static_cast<size_t>(c_cnt_raw);
    if (c_ptr != 0u && c_cnt > 0u && (g_base == 0u || IsSafeReadablePtr(c_ptr, c_cnt * 0x40u))) {
        const uint8_t* cb = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(c_ptr));
        uint32_t mask = 0u;
        for (size_t i = 0; i < c_cnt; ++i) {
            mask |= *reinterpret_cast<const uint32_t*>(cb + i * 0x40u + 0x28u);
        }
        out->contacts = mask;
    }
    out->valid = true;
    return true;
}

static uint8_t GetCurrentParkourStateCode() {
    if (g_st.on_vault_f != 0) return 3u;
    if (g_st.on_hang_free_f != 0) return 5u;
    if (g_st.on_hang_wall_f != 0 || g_st.on_hang_f != 0) return 4u;
    if (g_st.wallrun_boost_active != 0 || (g_st.on_ground_f == 0 && IsWallRunUpAlias(g_st.last_alias))) return 6u;
    if (g_st.on_air_f != 0) return 2u;
    if (g_st.on_nso_f != 0) return 1u;
    return 0u;
}

static const char* ParkourStateName(uint8_t s) {
    static const char* const kNames[7] = {"GND", "NSO", "AIR", "VAULT", "HANG_W", "HANG_F", "WALLRUN"};
    return (s < 7u) ? kNames[s] : "GND";
}

static uint8_t GetCurrentParkourModeCode() {
    if (g_st.combat_ticks > 0) return 4u;
    if (g_st.active_layer == LAYER_CHASE) return 3u;
    if (g_st.target_rank_mode == 2u) return 2u;
    if (g_st.target_rank_mode == 1u) return 1u;
    return 0u;
}

static const char* ParkourModeName(uint8_t m) {
    static const char* const kNames[5] = {"ROAM", "LT", "RT", "CHASE", "COMBAT"};
    return (m < 5u) ? kNames[m] : "ROAM";
}

static void FormatActiveMods(char buf[64]) {
    buf[0] = '\0';
    auto add = [&](const char* tok) {
        if (buf[0] != '\0') std::strncat(buf, "+", 63 - std::strlen(buf));
        std::strncat(buf, tok, 63 - std::strlen(buf));
    };
    if (g_st.forced_hang_enable != 0) add("FG");
    if (g_st.forced_step_enable != 0) add("FF");
    if (g_st.freeform_enable != 0) add("XF");
    if (g_st.vault_enable != 0 || g_st.on_vault_f != 0 || g_st.v4_air_vault_timing_ticks > 0u) add("VLT");
    if (g_st.arc_flip_host_alias != 0u && g_st.arc_is_vault_f == 0u) add("FLP");
    if (g_st.swing_launch_latch > 0 || g_st.swing_charge_kind != SWING_NONE) add("SWG");
    if (g_st.dive_beam_f != 0 || g_st.midair_dive_active != 0u) add("DIV");
    if (g_st.roll_active > 0) add("ROL");
    if (g_st.crouch_on != 0) add("CRH");
    if (buf[0] == '\0') std::strcpy(buf, "NONE");
}

static uint8_t ClassifyAnimMechanic(uint32_t a, uint8_t state) {
    if (a == 0x20136CF7u || a == 0x20136CF8u || a == 0x010DC966u) return 5u;  // FLIP
    if (a == 0x01B70FA9u || a == 0x01C3217Du || a == 0x01C3217Bu ||
        a == ALIAS_VAULT_DASH_M_OVER || a == ALIAS_VAULT_360_M_OVER ||
        a == ALIAS_VAULT_MANTLE_149 || a == ALIAS_VAULT_DOWN_5951 ||
        a == 0x09A0A7E1u || a == 0x09A0A7E2u || a == 0x0A4C9776u || a == 0x0B5640DBu) return 8u;  // VAULT_O
    if (a == 0x8E83C41Eu || a == 0x98F78DA5u || a == 0x8B2A017Cu ||
        a == ALIAS_VAULT_DASH_M_EXIT || a == ALIAS_VAULT_360_M_EXIT ||
        a == 0x0A4C8B06u || a == 0x0A4C8B07u) return 9u;  // VAULT_X
    if (a == 0x215D640Eu || a == 0x20136CF9u || a == 0x20136CFAu ||
        a == ALIAS_VAULT_DASH_M_ENTRY || a == ALIAS_VAULT_360_M_ENTRY ||
        a == 0x09A0A58Du || a == 0x09A0A58Eu) return 7u;  // VAULT_E
    if (a == 0x0121A149u || a == 0x0121A151u || a == 0x011E555Bu || a == 0x011E555Cu) return 6u;  // DIVE
    if (a == 0x02926510u || a == 0x023E0C60u || a == 0x012719F1u || a == 0x0292655Bu || a == 0xC0001097u) return 10u;  // SWING
    if (a == 0x6D200160u || a == 0x6D200161u || a == 0x6D200162u || a == 0x6D200163u) return 15u;  // SHUFFLE
    if (a == g_cfg.roll_alias || a == g_cfg.roll_alias_lt || a == g_cfg.roll_alias_rt ||
        a == g_cfg.roll_alias_walk || IsVanillaRollAlias(a)) return 14u;  // ROLL
    if (IsOurCrouchAlias(a)) return 18u;  // CROUCH
    if (IsWallRunUpAlias(a)) return 12u;  // WALLRUN
    if (IsWallPreEjectAlias(a) || IsWallReboundArcStage1Alias(a)) return 13u;  // WALL_EJ
    if (IsArcStage1FlipCandidateAlias(a, true) || IsGroundTakeoffAlias(a)) return 3u;  // JUMP_S1
    if (a == 0x010DDAFAu || a == 0x010DF0D8u || a == 0x118DA41Cu || a == 0x118DA41Du || a == 0x23A949B2u) return 4u;  // JUMP_S2
    if (a == 0x00000021u || a == 0x4C237C80u || a == 0x1F0C22C2u || a == 0xCD6F5E10u) return 17u;  // FALL
    if (IsPlayerWallHangAlias(a) || a == 0x09A0B647u || a == 0x09A0B649u || a == 0x0127199Eu || state == 4u) return 11u;  // HANG
    if (IsPlayerResetToGroundAlias(a) || a == 0x0A4CAAC5u || a == 0x0A4CAAC6u ||
        a == 0x0D9971FBu || a == 0x0D9971FCu || a == 0x0D9971F9u) return 16u;  // LAND
    if (IsLocoStartAlias(a)) return 2u;  // START
    if (a == ALIAS_LOCO_FAN || a == ALIAS_GROUND_IDLE) return 1u;  // LOCO
    return 0u;
}

static const char* AnimMechName(uint8_t m) {
    static const char* const kNames[19] = {
        "OTHER", "LOCO", "START", "JUMP_S1", "JUMP_S2", "FLIP", "DIVE",
        "VAULT_E", "VAULT_O", "VAULT_X", "SWING", "HANG", "WALLRUN",
        "WALL_EJ", "ROLL", "SHUFFLE", "LAND", "FALL", "CROUCH"
    };
    return (m < 19u) ? kNames[m] : "OTHER";
}

static uint8_t GetActivePlayRateOwnerCode() {
    if (g_st.flip_playrate_active != 0) return (g_st.arc_is_vault_f != 0u) ? 2u : 1u;
    if (g_st.vault_wide_rate_active != 0u || g_st.on_vault_f != 0) return 2u;
    if (g_st.midair_dive_active != 0u) return 3u;
    if (g_st.live_arc_rate_active != 0) return (g_st.live_arc_is_open != 0) ? 5u : 4u;
    if (g_st.wallrun_boost_active != 0) return 6u;
    if (g_st.wall_settle_rate_active != 0u) return 11u;
    if (g_st.roll_rate_active != 0) return 7u;
    if (g_st.vault_crouch_shuffle_style >= 13u || g_st.shuffle_runout_phase != 0u) return 8u;
    if (g_st.crouch_on != 0 && std::fabs(g_st.crouch_rate_val - 1.0f) > 0.01f) return 9u;
    if (g_st.gait_rate_active != 0) return 10u;
    return 0u;
}

static const char* PlayRateOwnerName(uint8_t o) {
    static const char* const kNames[12] = {
        "VANILLA", "FLIP", "VAULT", "DIVE", "JUMP_ARC", "OPEN_IMP",
        "WALLRUN", "ROLL", "SHUFFLE", "CROUCH", "GAIT", "WALL_ST"
    };
    return (o < 12u) ? kNames[o] : "VANILLA";
}

static void EmitSequenceTraceEvent(
    const char* ev,
    uint32_t alias,
    uint32_t rva,
    uint32_t solve_id,
    int spline4,
    const char* detail
) {
    if (g_cfg.log_sequence_trace == 0 || !ev) return;
    if (g_st.seq_id == 0u) g_st.seq_id = 1u;
    PhysMoverTelemetry tel{};
    ReadPlayerPhysMoverTelemetry(g_st.pPlayerHuman, &tel);
    const uint8_t cur_st = GetCurrentParkourStateCode();
    const uint8_t cur_mode = GetCurrentParkourModeCode();
    char mods[64];
    FormatActiveMods(mods);
    const uint32_t now_ms = static_cast<uint32_t>(GetTickCount());
    char line[384];
    std::snprintf(line, sizeof(line),
                  "%u,%u,%u,%s,%s,%s,%s,%s,0x%08X,0x%X,%u,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,0x%X,%d,%s",
                  g_st.seq_id, g_st.tick_counter, now_ms, ev,
                  ParkourStateName(cur_st), ParkourStateName(g_st.seq_prev_state),
                  ParkourModeName(cur_mode), mods, alias, rva, solve_id,
                  static_cast<double>(g_st.player_coords.x), static_cast<double>(g_st.player_coords.y),
                  static_cast<double>(g_st.player_coords.z),
                  static_cast<double>(tel.hspd), static_cast<double>(tel.vz),
                  static_cast<double>(tel.cap_h), static_cast<double>(tel.cap_r), static_cast<double>(tel.cap_z),
                  tel.contacts, spline4, detail ? detail : "");
    AppendSequenceTraceLine(line);
}

// ---------------------------------------------------------------------------
// 7B. v5.92 (Pass 78) Live Active .Animation Record-ID & Multi-Channel X-Ray
// ---------------------------------------------------------------------------
// Verified directly in ACRSP.exe machine code:
//   - ActionComp + 0x58 (+0x188820 GetChannelPlayer): DynamicMap<uint32_t ch_id, ChannelPlayer*> (stride 8, cnt = *(u16*)(+0x5E) & 0x3FFF)
//   - ChannelPlayer + 0x20: top AnimActionPlayer* (vtable = g_base + 0x1F50828u, verified in ctor +0x4DEEB2)
//   - ChannelPlayer + 0x3C / +0x42: blend stack node ptrs (direct AnimActionPlayer* OR wrapped node +0xD4==4, (+0x1DC&7)==6 -> +0x1F4)
//   - AnimActionPlayer: +0x234=tot_dur, +0x248=active_item_idx, +0x250=cur_time, +0x2A8=Action* (+0x1C=ActionOID, +0x20=AB_OID),
//                       +0x2B0/+0x2B6=AnimBlendSlot[] (stride 0x290)
//   - AnimBlendSlot: +0x254/+0x25A=AnimClipPlayer[] (stride 0x54), +0x274/+0x27A=float weights[]
//   - AnimClipPlayer: +0x00=Animation*, +0x04=Handle* (+0x0C = exact 32-bit Forge .Animation ObjectID / Record ID!), +0x40=dur
[[maybe_unused]] static uint32_t g_test_anim_ap_vtable = 0u;

struct LiveAnimNodeRec {
    uint32_t act_oid = 0u;
    uint32_t ab_oid = 0u;
    uint32_t anim_oid0 = 0u;
    uint32_t anim_oid1 = 0u;
    uint8_t slot0 = 0u;
    uint8_t clip_cnt = 0u;
    float weight0 = 0.0f;
    float weight1 = 0.0f;
    float cur_t = 0.0f;
    float tot_d = 0.0f;
    bool valid = false;
};

struct LiveAnimExtraRec {
    uint32_t ch_id = 0u;
    uint32_t act_oid = 0u;
    uint32_t anim_oid = 0u;
    float weight = 0.0f;
};

struct LiveAnimSnapshot {
    LiveAnimNodeRec ch0{};
    uint8_t total_channels = 0u;
    uint8_t ch0_stack_cnt = 0u;
    uint8_t stack_extra_cnt = 0u;
    LiveAnimExtraRec stack_extra[2] = {};
    uint8_t sec_ch_cnt = 0u;
    LiveAnimExtraRec sec_ch[3] = {};
    bool valid = false;
};

static inline bool SafeReadOk(uint32_t addr, size_t sz) {
    if (addr == 0u) return false;
    if (g_base == 0u) return true;
    return IsSafeReadablePtr(addr, sz);
}

static bool ExtractAnimPlayerRec(uint32_t ap_addr, uint32_t expected_vt, LiveAnimNodeRec* out) {
    if (!out) return false;
    *out = LiveAnimNodeRec{};
    if (!SafeReadOk(ap_addr, 0x2D0u)) return false;
    const uint8_t* ap = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(ap_addr));
    const uint32_t vt = *reinterpret_cast<const uint32_t*>(ap);
    if (expected_vt != 0u && vt != expected_vt) return false;

    const float cur_t = *reinterpret_cast<const float*>(ap + 0x250u);
    const float tot_d = *reinterpret_cast<const float*>(ap + 0x234u);
    out->cur_t = (std::isfinite(cur_t) && cur_t >= 0.0f && cur_t < 120.0f) ? cur_t : 0.0f;
    out->tot_d = (std::isfinite(tot_d) && tot_d >= 0.0f && tot_d < 120.0f) ? tot_d : 0.0f;

    const uint32_t act_ptr = *reinterpret_cast<const uint32_t*>(ap + 0x2A8u);
    if (SafeReadOk(act_ptr, 0x28u)) {
        const uint8_t* act = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(act_ptr));
        out->act_oid = *reinterpret_cast<const uint32_t*>(act + 0x1Cu);
        out->ab_oid  = *reinterpret_cast<const uint32_t*>(act + 0x20u);
    }
    if (out->act_oid == 0u) {
        const uint32_t act_h = *reinterpret_cast<const uint32_t*>(ap + 0x2C4u);
        if (SafeReadOk(act_h, 0x10u)) {
            out->act_oid = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(act_h) + 0x0Cu);
        }
    }

    const uint32_t item_idx = *reinterpret_cast<const uint32_t*>(ap + 0x248u);
    const uint32_t slots_ptr = *reinterpret_cast<const uint32_t*>(ap + 0x2B0u);
    const uint16_t slot_cnt = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(ap + 0x2B6u) & 0x3FFFu);
    if (slots_ptr != 0u && slot_cnt > 0u && slot_cnt <= 32u && item_idx < slot_cnt) {
        const uint32_t slot_addr = slots_ptr + item_idx * 0x290u;
        if (SafeReadOk(slot_addr, 0x290u)) {
            const uint8_t* slot = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(slot_addr));
            const uint32_t clips_ptr = *reinterpret_cast<const uint32_t*>(slot + 0x254u);
            const uint16_t clip_cnt_raw = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(slot + 0x25Au) & 0x3FFFu);
            const uint32_t w_ptr = *reinterpret_cast<const uint32_t*>(slot + 0x274u);
            const uint16_t w_cnt = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(slot + 0x27Au) & 0x3FFFu);
            const uint16_t clip_cnt = (clip_cnt_raw > 48u) ? 48u : clip_cnt_raw;
            out->clip_cnt = static_cast<uint8_t>(clip_cnt);
            if (clips_ptr != 0u && clip_cnt > 0u) {
                uint32_t best0_oid = 0u, best1_oid = 0u;
                float best0_w = -1.0f, best1_w = -1.0f;
                uint8_t best0_idx = 0u;
                uint32_t first_oid = 0u;
                for (uint16_t i = 0u; i < clip_cnt; ++i) {
                    const uint32_t cp_addr = clips_ptr + static_cast<uint32_t>(i) * 0x54u;
                    if (!SafeReadOk(cp_addr, 0x54u)) break;
                    const uint32_t h_ptr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(cp_addr) + 0x04u);
                    uint32_t oid = 0u;
                    if (SafeReadOk(h_ptr, 0x10u)) {
                        oid = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(h_ptr) + 0x0Cu);
                    }
                    if (i == 0u) first_oid = oid;
                    float w = (clip_cnt == 1u) ? 1.0f : 0.0f;
                    if (w_ptr != 0u && i < w_cnt && SafeReadOk(w_ptr + static_cast<uint32_t>(i) * 4u, 4u)) {
                        const float rw = *reinterpret_cast<const float*>(static_cast<uintptr_t>(w_ptr) + static_cast<uintptr_t>(i) * 4u);
                        if (std::isfinite(rw) && rw >= 0.0f && rw <= 10.0f) w = rw;
                    }
                    if (oid != 0u && w > best0_w) {
                        best1_oid = best0_oid;
                        best1_w = best0_w;
                        best0_oid = oid;
                        best0_w = w;
                        best0_idx = static_cast<uint8_t>(i);
                    } else if (oid != 0u && w > best1_w) {
                        best1_oid = oid;
                        best1_w = w;
                    }
                }
                if (best0_oid != 0u) {
                    out->anim_oid0 = best0_oid;
                    out->weight0 = (best0_w > 0.0f) ? best0_w : 0.0f;
                    out->slot0 = best0_idx;
                    if (best1_oid != 0u && best1_w > 0.01f) {
                        out->anim_oid1 = best1_oid;
                        out->weight1 = best1_w;
                    }
                } else if (first_oid != 0u) {
                    out->anim_oid0 = first_oid;
                    out->weight0 = 0.0f;
                    out->slot0 = 0u;
                }
            }
        }
    }
    out->valid = (out->act_oid != 0u || out->anim_oid0 != 0u);
    return out->valid;
}

static uint32_t UnwrapAnimActionPlayerNode(uint32_t node_addr, uint32_t expected_vt) {
    if (!SafeReadOk(node_addr, 0x200u)) return 0u;
    const uint8_t* nd = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(node_addr));
    const uint32_t vt = *reinterpret_cast<const uint32_t*>(nd);
    if (expected_vt == 0u || vt == expected_vt) {
        if (SafeReadOk(node_addr, 0x2D0u)) return node_addr;
    }
    if (nd[0xD4u] == 4u && ((nd[0x1DCu] & 7u) == 6u)) {
        const uint32_t inner = *reinterpret_cast<const uint32_t*>(nd + 0x1F4u);
        if (SafeReadOk(inner, 0x2D0u)) {
            const uint32_t ivt = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(inner));
            if (expected_vt == 0u || ivt == expected_vt) return inner;
        }
    }
    return 0u;
}

static bool ReadActionCompLiveAnimSnapshot(uint32_t action_comp, LiveAnimSnapshot* out) {
    if (!out) return false;
    *out = LiveAnimSnapshot{};
    if (action_comp == 0u) return false;
    if (g_base != 0u && !EnsureActionCompReadyOrEvict(action_comp)) return false;
    if (!SafeReadOk(action_comp, 0x64u)) return false;

    const uint32_t expected_vt = (g_test_anim_ap_vtable != 0u)
                                     ? g_test_anim_ap_vtable
                                     : ((g_base != 0u) ? static_cast<uint32_t>(g_base + 0x1F50828u) : 0u);
    const uint8_t* ac = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(action_comp));
    const uint32_t ch_arr = *reinterpret_cast<const uint32_t*>(ac + 0x58u);
    const uint16_t ch_cnt_raw = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(ac + 0x5Eu) & 0x3FFFu);
    const uint16_t ch_cnt = (ch_cnt_raw > 16u) ? 16u : ch_cnt_raw;
    if (ch_arr == 0u || ch_cnt == 0u || !SafeReadOk(ch_arr, static_cast<size_t>(ch_cnt) * 8u)) return false;
    out->total_channels = static_cast<uint8_t>(ch_cnt);

    for (uint16_t k = 0u; k < ch_cnt; ++k) {
        const uint32_t ch_id = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ch_arr) + static_cast<uintptr_t>(k) * 8u);
        const uint32_t ch_ptr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ch_arr) + static_cast<uintptr_t>(k) * 8u + 4u);
        if (!SafeReadOk(ch_ptr, 0x48u)) continue;
        const uint8_t* ch = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(ch_ptr));
        const uint32_t top_raw = *reinterpret_cast<const uint32_t*>(ch + 0x20u);
        const uint32_t top_ap = UnwrapAnimActionPlayerNode(top_raw, expected_vt);
        LiveAnimNodeRec top_rec{};
        const bool have_top = (top_ap != 0u) && ExtractAnimPlayerRec(top_ap, expected_vt, &top_rec);

        if (ch_id == 0u) {
            if (have_top) out->ch0 = top_rec;
            const uint32_t st_arr = *reinterpret_cast<const uint32_t*>(ch + 0x3Cu);
            const uint16_t st_cnt_raw = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(ch + 0x42u) & 0x3FFFu);
            const uint16_t st_cnt = (st_cnt_raw > 8u) ? 8u : st_cnt_raw;
            out->ch0_stack_cnt = static_cast<uint8_t>(st_cnt);
            if (st_arr != 0u && st_cnt > 0u && SafeReadOk(st_arr, static_cast<size_t>(st_cnt) * 4u)) {
                for (uint16_t j = 0u; j < st_cnt; ++j) {
                    const uint32_t nd_addr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(st_arr) + static_cast<uintptr_t>(j) * 4u);
                    const uint32_t ap_addr = UnwrapAnimActionPlayerNode(nd_addr, expected_vt);
                    if (ap_addr == 0u || ap_addr == top_ap) continue;
                    LiveAnimNodeRec srec{};
                    if (ExtractAnimPlayerRec(ap_addr, expected_vt, &srec)) {
                        if (!out->ch0.valid) {
                            out->ch0 = srec;
                        } else if (out->stack_extra_cnt < 2u &&
                                   (srec.anim_oid0 != out->ch0.anim_oid0 || srec.act_oid != out->ch0.act_oid)) {
                            LiveAnimExtraRec& ex = out->stack_extra[out->stack_extra_cnt++];
                            ex.ch_id = j;
                            ex.act_oid = srec.act_oid;
                            ex.anim_oid = srec.anim_oid0;
                            ex.weight = srec.weight0;
                        }
                    }
                }
            }
        } else if (have_top && out->sec_ch_cnt < 3u) {
            LiveAnimExtraRec& ex = out->sec_ch[out->sec_ch_cnt++];
            ex.ch_id = ch_id;
            ex.act_oid = top_rec.act_oid;
            ex.anim_oid = top_rec.anim_oid0;
            ex.weight = top_rec.weight0;
        }
    }
    out->valid = (out->ch0.valid || out->sec_ch_cnt > 0u);
    return out->valid;
}

static void FormatExtraChannelsField(const LiveAnimSnapshot& snap, char out_buf[64]) {
    out_buf[0] = '\0';
    size_t pos = 0u;
    for (uint8_t i = 0u; i < snap.stack_extra_cnt && pos + 20u < 64u; ++i) {
        const int n = std::snprintf(out_buf + pos, 64u - pos, "%sS%u:0x%08X",
                                    (pos > 0u) ? "|" : "",
                                    static_cast<unsigned>(snap.stack_extra[i].ch_id),
                                    snap.stack_extra[i].anim_oid);
        if (n > 0) pos += static_cast<size_t>(n);
    }
    for (uint8_t i = 0u; i < snap.sec_ch_cnt && pos + 20u < 64u; ++i) {
        const int n = std::snprintf(out_buf + pos, 64u - pos, "%sC%u:0x%08X",
                                    (pos > 0u) ? "|" : "",
                                    static_cast<unsigned>(snap.sec_ch[i].ch_id),
                                    snap.sec_ch[i].anim_oid);
        if (n > 0) pos += static_cast<size_t>(n);
    }
    if (out_buf[0] == '\0') {
        std::snprintf(out_buf, 64u, "NONE");
    }
}

static void CaptureLiveAnimRecordToTrack(uint32_t action_comp) {
    LiveAnimSnapshot snap{};
    if (!ReadActionCompLiveAnimSnapshot(action_comp, &snap)) return;
    if (snap.ch0.valid) {
        g_st.anim_track_act_oid = snap.ch0.act_oid;
        g_st.anim_track_anim_oid = snap.ch0.anim_oid0;
        g_st.anim_track_anim_slot = snap.ch0.slot0;
        g_st.anim_track_anim_cnt = snap.ch0.clip_cnt;
        g_st.anim_track_anim_w = snap.ch0.weight0;
        g_st.anim_track_anim_oid2 = snap.ch0.anim_oid1;
        g_st.anim_track_anim_w2 = snap.ch0.weight1;
    }
    FormatExtraChannelsField(snap, g_st.anim_track_extra_ch);
}

static void FlushOpenAnimTimingClip(uint32_t action_comp, uint32_t next_alias, uint32_t now_ms) {
    if (g_st.anim_track_active == 0u) return;
    if (g_cfg.log_anim_timing != 0) {
        if (g_st.anim_track_anim_oid == 0u && action_comp != 0u) {
            CaptureLiveAnimRecordToTrack(action_comp);
        }
        const float cur_t_sec = (action_comp != 0u) ? SafeGetCurrentTime(action_comp) : -1.0f;
        const float end_t_ms = (cur_t_sec >= 0.0f && cur_t_sec < 30.0f) ? (cur_t_sec * 1000.0f) : -1.0f;
        float raw_ms = g_st.anim_track_raw_dur_ms;
        if (raw_ms <= 0.0f && action_comp != 0u) {
            const float tot_sec = SafeGetTotalDuration(action_comp);
            if (tot_sec > 0.0f && tot_sec < 30.0f) raw_ms = tot_sec * 1000.0f;
        }
        const uint32_t wall_ms = (now_ms >= g_st.anim_track_start_ms) ? (now_ms - g_st.anim_track_start_ms) : 0u;
        const float pct = (raw_ms > 1.0f && end_t_ms >= 0.0f) ? std::clamp((end_t_ms / raw_ms) * 100.0f, 0.0f, 200.0f) : -1.0f;
        PhysMoverTelemetry tel{};
        ReadPlayerPhysMoverTelemetry(g_st.pPlayerHuman, &tel);
        const float dx = g_st.player_coords.x - g_st.anim_track_x0;
        const float dy = g_st.player_coords.y - g_st.anim_track_y0;
        const float dz = g_st.player_coords.z - g_st.anim_track_z0;
        const float disp_h = std::sqrt(dx * dx + dy * dy);
        const float avg_hspd = (wall_ms >= 8u) ? (disp_h / (static_cast<float>(wall_ms) * 0.001f)) : tel.hspd;
        const float hspd_peak = (tel.hspd > g_st.anim_track_hspd_peak) ? tel.hspd : g_st.anim_track_hspd_peak;
        const char* extra_s = (g_st.anim_track_extra_ch[0] != '\0') ? g_st.anim_track_extra_ch : "NONE";
        char line[512];
        std::snprintf(line, sizeof(line),
                      "%u,%u,%u,%u,%u,%u,%s,%s,%s,%s,0x%08X,0x%08X,0x%X,%.1f,%.1f,%.1f,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,0x%08X,0x%08X,%u/%u@%.2f,0x%08X@%.2f,%s",
                      g_st.anim_track_seq_id, static_cast<unsigned>(g_st.anim_track_step),
                      g_st.anim_track_start_tick, g_st.tick_counter, wall_ms, g_st.anim_track_gap_ms,
                      ParkourStateName(g_st.anim_track_state), ParkourModeName(g_st.anim_track_mode),
                      AnimMechName(g_st.anim_track_mech), PlayRateOwnerName(g_st.anim_track_rate_owner),
                      g_st.anim_track_alias, next_alias, g_st.anim_track_rva,
                      static_cast<double>(raw_ms), static_cast<double>(g_st.anim_track_start_t_ms),
                      static_cast<double>(end_t_ms), static_cast<double>(pct),
                      static_cast<double>(g_st.anim_track_rate_start), static_cast<double>(g_st.anim_track_rate_end),
                      static_cast<double>(disp_h), static_cast<double>(dz), static_cast<double>(avg_hspd),
                      static_cast<double>(g_st.anim_track_hspd0), static_cast<double>(hspd_peak),
                      static_cast<double>(tel.hspd),
                      g_st.anim_track_act_oid, g_st.anim_track_anim_oid,
                      static_cast<unsigned>(g_st.anim_track_anim_slot), static_cast<unsigned>(g_st.anim_track_anim_cnt),
                      static_cast<double>(g_st.anim_track_anim_w),
                      g_st.anim_track_anim_oid2, static_cast<double>(g_st.anim_track_anim_w2),
                      extra_s);
        AppendAnimTimingLine(line);
    }
    g_st.anim_track_prev_end_ms = now_ms;
    g_st.anim_track_active = 0u;
    g_st.anim_track_sample_pending = 0u;
}

static void OnPlayerActionSubmittedTelemetry(uint32_t action_comp, uint32_t in_alias, uint32_t out_alias, uint32_t ret_addr) {
    if (g_cfg.log_sequence_trace == 0 && g_cfg.log_anim_timing == 0) return;
    if (IsPartialBodyOverlayAlias(out_alias)) return;
    const uint32_t rva = (g_base != 0 && ret_addr >= g_base) ? static_cast<uint32_t>(ret_addr - g_base) : ret_addr;
    const uint32_t now_ms = static_cast<uint32_t>(GetTickCount());
    if (g_st.seq_id == 0u) g_st.seq_id = 1u;
    if (g_st.seq_step < 65000u) ++g_st.seq_step;
    const uint8_t cur_st = GetCurrentParkourStateCode();
    const uint8_t cur_mode = GetCurrentParkourModeCode();
    const uint8_t mech = ClassifyAnimMechanic(out_alias, cur_st);

    if (g_cfg.log_anim_timing != 0) {
        FlushOpenAnimTimingClip(action_comp, out_alias, now_ms);
        PhysMoverTelemetry tel{};
        ReadPlayerPhysMoverTelemetry(g_st.pPlayerHuman, &tel);
        g_st.anim_track_active = 1u;
        g_st.anim_track_sample_pending = 1u;
        g_st.anim_track_seq_id = g_st.seq_id;
        g_st.anim_track_step = g_st.seq_step;
        g_st.anim_track_state = cur_st;
        g_st.anim_track_mode = cur_mode;
        g_st.anim_track_mech = mech;
        g_st.anim_track_rate_owner = GetActivePlayRateOwnerCode();
        g_st.anim_track_alias = out_alias;
        g_st.anim_track_rva = rva;
        g_st.anim_track_start_tick = g_st.tick_counter;
        g_st.anim_track_start_ms = now_ms;
        g_st.anim_track_gap_ms = (g_st.anim_track_prev_end_ms != 0u && now_ms >= g_st.anim_track_prev_end_ms)
                                     ? (now_ms - g_st.anim_track_prev_end_ms)
                                     : 0u;
        g_st.anim_track_raw_dur_ms = 0.0f;
        g_st.anim_track_start_t_ms = 0.0f;
        const float cur_rate = (std::fabs(g_st.last_applied_play_rate - 1.0f) > 0.005f &&
                                g_st.anim_track_rate_owner != 0u)
                                   ? g_st.last_applied_play_rate
                                   : 1.0f;
        g_st.anim_track_rate_start = cur_rate;
        g_st.anim_track_rate_end = cur_rate;
        g_st.anim_track_x0 = g_st.player_coords.x;
        g_st.anim_track_y0 = g_st.player_coords.y;
        g_st.anim_track_z0 = g_st.player_coords.z;
        g_st.anim_track_hspd0 = tel.hspd;
        g_st.anim_track_hspd_peak = tel.hspd;
        g_st.anim_track_act_oid = 0u;
        g_st.anim_track_anim_oid = 0u;
        g_st.anim_track_anim_oid2 = 0u;
        g_st.anim_track_anim_slot = 0u;
        g_st.anim_track_anim_cnt = 0u;
        g_st.anim_track_anim_w = 0.0f;
        g_st.anim_track_anim_w2 = 0.0f;
        g_st.anim_track_extra_ch[0] = '\0';
        std::snprintf(g_st.anim_track_extra_ch, sizeof(g_st.anim_track_extra_ch), "NONE");
    }

    if (g_cfg.log_sequence_trace != 0) {
        char det[96];
        if (in_alias != out_alias) {
            std::snprintf(det, sizeof(det), "mech=%s remap_from=0x%08X", AnimMechName(mech), in_alias);
        } else {
            std::snprintf(det, sizeof(det), "mech=%s", AnimMechName(mech));
        }
        EmitSequenceTraceEvent("ANIM_HANDOFF", out_alias, rva, g_st.census_solve_seq, -1, det);
    }
}

static void TickParkourTelemetry() {
    if (g_cfg.log_sequence_trace == 0 && g_cfg.log_anim_timing == 0) return;
    if (g_st.seq_id == 0u) g_st.seq_id = 1u;

    const uint8_t cur_st = GetCurrentParkourStateCode();
    // v5.55: Split a new seq_id after 45 ticks (0.75s) of continuous plain GND running/standing (not only zero-stick idle)
    // so every rooftop parkour chain gets its own crisp seq_id in analyze_parkour_session.py!
    const bool plain_gnd = (cur_st == 0u && g_st.roll_active == 0 && g_st.crouch_on == 0 &&
                            g_st.vault_enable == 0 && g_st.trick_intent_ticks == 0 &&
                            g_st.forced_hang_enable == 0 && g_st.forced_step_enable == 0 &&
                            g_st.live_arc_active == 0 && g_st.arc_flip_host_alias == 0u);
    if (plain_gnd) {
        if (g_st.seq_idle_gnd_ticks < 200u) ++g_st.seq_idle_gnd_ticks;
        if (g_st.seq_idle_gnd_ticks == 45u && g_st.seq_step > 0u) {
            ++g_st.seq_id;
            g_st.seq_step = 0u;
        }
    } else {
        g_st.seq_idle_gnd_ticks = 0u;
    }

    if (cur_st != g_st.seq_prev_state) {
        if (g_cfg.log_sequence_trace != 0) {
            EmitSequenceTraceEvent("STATE_CHG", g_st.last_alias, 0u, g_st.census_solve_seq, -1, "");
        }
        g_st.seq_prev_state = cur_st;
    }

    PhysMoverTelemetry tel{};
    const bool have_tel = ReadPlayerPhysMoverTelemetry(g_st.pPlayerHuman, &tel);
    if (g_cfg.log_sequence_trace != 0) {
        const uint8_t wall_c = (have_tel && (cur_st == 2u || cur_st == 3u) && ((tel.contacts & 0x0Cu) != 0u)) ? 1u : 0u;
        if (wall_c != 0u && g_st.seq_prev_wall_contact == 0u) {
            EmitSequenceTraceEvent("CONTACT_HIT", g_st.last_alias, 0u, g_st.census_solve_seq, -1, "air_or_vault_geom_0x0C");
        }
        g_st.seq_prev_wall_contact = wall_c;
    }

    if (g_cfg.log_anim_timing != 0 && g_st.anim_track_active != 0u) {
        if (g_st.anim_track_sample_pending != 0u && g_st.pPlayerActionComp != 0u) {
            const float tot_sec = SafeGetTotalDuration(g_st.pPlayerActionComp);
            const float cur_sec = SafeGetCurrentTime(g_st.pPlayerActionComp);
            if (tot_sec > 0.0f && tot_sec < 30.0f) g_st.anim_track_raw_dur_ms = tot_sec * 1000.0f;
            if (cur_sec >= 0.0f && cur_sec < 30.0f) g_st.anim_track_start_t_ms = cur_sec * 1000.0f;
            const uint8_t owner = GetActivePlayRateOwnerCode();
            g_st.anim_track_rate_owner = owner;
            const float cur_r = (owner != 0u) ? g_st.last_applied_play_rate : 1.0f;
            g_st.anim_track_rate_start = cur_r;
            g_st.anim_track_rate_end = cur_r;
            CaptureLiveAnimRecordToTrack(g_st.pPlayerActionComp);
            g_st.anim_track_sample_pending = 0u;
        }
        if (have_tel && tel.hspd > g_st.anim_track_hspd_peak) {
            g_st.anim_track_hspd_peak = tel.hspd;
        }
        const uint8_t cur_owner = GetActivePlayRateOwnerCode();
        if (cur_owner != 0u) {
            g_st.anim_track_rate_owner = cur_owner;
            g_st.anim_track_rate_end = g_st.last_applied_play_rate;
        }
        if ((g_st.tick_counter - g_st.anim_track_start_tick) >= 240u) {
            FlushOpenAnimTimingClip(g_st.pPlayerActionComp, 0xFFFFFFFFu, static_cast<uint32_t>(GetTickCount()));
        }
    }

    // v5.92 (Pass 78): 3.0s (180t) post-vault 60Hz [ANIM_REC] X-Ray in ACR_Erudito.log!
    // Catches EVERY live .Animation Record ID, blend slot, blend-stack ActionTransition, and secondary/overlay channel
    // change (even a 1-frame 16ms flash!) across vault -> landing -> 3 seconds of running forward.
    if (cur_st == 3u || g_st.vault_wide_finish_phase != 0u || g_st.vault_crouch_shuffle_style != 0u) {
        g_st.anim_rec_watch_ticks = 180u;
    } else if (g_st.anim_rec_watch_ticks > 0u) {
        --g_st.anim_rec_watch_ticks;
        if (g_st.anim_rec_watch_ticks == 0u) g_st.anim_rec_last_hash = 0u;
    }
    if (g_cfg.log_actions != 0 && g_cfg.log_anim_rec_xray != 0 && g_st.anim_rec_watch_ticks > 0u && g_st.pPlayerActionComp != 0u) {
        LiveAnimSnapshot snap{};
        if (ReadActionCompLiveAnimSnapshot(g_st.pPlayerActionComp, &snap)) {
            uint32_t h = 2166136261u;
            auto mix = [&](uint32_t v) { h ^= v; h *= 16777619u; };
            mix(snap.ch0.act_oid);
            mix(snap.ch0.anim_oid0);
            mix(snap.ch0.slot0);
            mix(snap.ch0.anim_oid1);
            mix(snap.ch0_stack_cnt);
            mix(snap.stack_extra_cnt);
            if (snap.stack_extra_cnt > 0u) mix(snap.stack_extra[0].anim_oid);
            mix(snap.sec_ch_cnt);
            for (uint8_t i = 0u; i < snap.sec_ch_cnt; ++i) {
                mix(snap.sec_ch[i].ch_id);
                mix(snap.sec_ch[i].anim_oid);
            }
            if (h != g_st.anim_rec_last_hash) {
                g_st.anim_rec_last_hash = h;
                char xbuf[64];
                FormatExtraChannelsField(snap, xbuf);
                LogLine("[ANIM_REC] t=%u st=%s alias=0x%08X act=0x%08X anim=0x%08X[%u/%u@%.2f] +0x%08X@%.2f tm=%.2f/%.2fs stk=%u chs=%u x=%s v=%.2f vz=%.2f cap=%.2f/%.2f",
                        g_st.tick_counter, ParkourStateName(cur_st), g_st.last_alias,
                        snap.ch0.act_oid, snap.ch0.anim_oid0,
                        static_cast<unsigned>(snap.ch0.slot0), static_cast<unsigned>(snap.ch0.clip_cnt),
                        static_cast<double>(snap.ch0.weight0),
                        snap.ch0.anim_oid1, static_cast<double>(snap.ch0.weight1),
                        static_cast<double>(snap.ch0.cur_t), static_cast<double>(snap.ch0.tot_d),
                        static_cast<unsigned>(snap.ch0_stack_cnt), static_cast<unsigned>(snap.total_channels),
                        xbuf, static_cast<double>(tel.hspd), static_cast<double>(tel.vz),
                        static_cast<double>(tel.cap_h), static_cast<double>(tel.cap_z));
            }
        }
    }
}
