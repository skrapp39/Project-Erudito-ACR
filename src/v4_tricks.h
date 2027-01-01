#pragma once
// ============================================================================
// ACR_Erudito.asi (Project Erudito) - Unified Trick & Alias Engine
// Ticket: T-056-parkour
// Scope: Shared Frame-0 Arc + Havok Capsule-Tuck pipeline for Layer 4 Flips
//        (LB+X/Y/B) and v4.70+ 3-Part Native Vaults (Entry/Over/Exit), RT-only
//        upward wallingfront ClimbPlayRate boost, and clean SubmitAction alias router.
// ============================================================================
#include "v4_targeting.h"

// ---------------------------------------------------------------------------
// 1. Arc Kinematics Helpers (Flips + Anti-Float Option-B Vaults)
// ---------------------------------------------------------------------------
static float ComputeFlipShortArcPopHeight(
    float ab_horiz,
    float ab_dz,
    bool is_open_untargeted,
    uint8_t open_tier
) {
    if (is_open_untargeted) {
        if (open_tier == 1u) return g_cfg.standing_flip_pop_height;
        if (open_tier == 2u) return 0.65f;
        return 0.72f;
    }
    float base_pop = 0.0f;
    if (g_cfg.short_arc_pop_max_height > 0.0f && ab_horiz < g_cfg.short_arc_pop_zero_horiz) {
        const float span = (g_cfg.short_arc_pop_zero_horiz > 1.25f) ? (g_cfg.short_arc_pop_zero_horiz - 1.20f) : 1.0f;
        float u = (g_cfg.short_arc_pop_zero_horiz - ab_horiz) / span;
        if (u < 0.0f) u = 0.0f;
        if (u > 1.0f) u = 1.0f;
        float dz_atten = 1.0f;
        if (ab_dz > 1.0f) {
            dz_atten = 1.0f - (ab_dz - 1.0f) * 0.35f;
            if (dz_atten < 0.35f) dz_atten = 0.35f;
            if (dz_atten > 1.0f) dz_atten = 1.0f;
        }
        base_pop = g_cfg.short_arc_pop_max_height * u * dz_atten;
    }
    return base_pop;
}

static float ComputeFlipScaledDuration(
    float t_orig,
    float h_pop,
    bool is_open_untargeted,
    uint8_t open_tier
) {
    if (is_open_untargeted) {
        float min_open = 0.85f;
        if (open_tier == 1u) min_open = g_cfg.standing_flip_vis_sec;
        else if (open_tier == 2u) min_open = g_cfg.small_open_flip_vis_sec;
        else min_open = g_cfg.far_open_flip_vis_sec;
        return (t_orig > min_open) ? t_orig : min_open;
    }
    float t_out = t_orig;
    if (h_pop > 0.01f) {
        const float t_bal = std::sqrt(t_orig * t_orig + 0.38f * h_pop);
        if (t_bal > t_out) t_out = t_bal;
    }
    if (t_out < g_cfg.short_arc_min_air_sec) {
        t_out = g_cfg.short_arc_min_air_sec;
    }
    return t_out;
}

static bool BuildWorldFacingMatrixFromDeltaXY(float dx, float dy, Vec4 out_mat[4]) {
    const float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 0.10f) || !std::isfinite(len)) return false;
    const float fx = dx / len;
    const float fy = dy / len;
    out_mat[0] = {  fy, -fx, 0.0f, 0.0f };
    out_mat[1] = {  fx,  fy, 0.0f, 0.0f };
    out_mat[2] = { 0.0f, 0.0f, 1.0f, 0.0f };
    out_mat[3] = { 0.0f, 0.0f, 0.0f, 1.0f };
    return true;
}

static void SetArcEndMatrixMode(uint8_t* arc_state, float tau) {
    if (tau < g_st.arc_tau_split) {
        static const float kIdentityMat4[16] = {
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        std::memcpy(arc_state + 0xA0u, kIdentityMat4, 64);
        g_st.arc_cur_sample_stage = 1;
        float u1 = (g_st.arc_tau_split > 1e-4f) ? (tau / g_st.arc_tau_split) : 1.0f;
        if (u1 < 0.0f) u1 = 0.0f;
        if (u1 > 1.0f) u1 = 1.0f;
        g_st.arc_cur_sample_u = u1;
    } else {
        std::memcpy(arc_state + 0xA0u, g_st.arc_orig_s1_end_mat, 64);
        g_st.arc_cur_sample_stage = 2;
        const float denom = 1.0f - g_st.arc_tau_split;
        float u2 = (denom > 1e-4f) ? ((tau - g_st.arc_tau_split) / denom) : 1.0f;
        if (u2 < 0.0f) u2 = 0.0f;
        if (u2 > 1.0f) u2 = 1.0f;
        g_st.arc_cur_sample_u = u2;
    }
}

// ---------------------------------------------------------------------------
// 2. Unified Frame-0 Arc Pipeline (+0x0BBCF69 / +0x0BBDD63 / +0x0BBDE9A / +0x06D7DCF)
//    v4.41 ONE Unified Bidirectional Parabola & Impulse Engine (non-trick arcs):
//      - Targeted A->B: 0.000m endpoint lock + parabolic clearance pop ([OBS_CLEAR_ARC] / [LT_DROP_ARC])
//      - Untargeted & Freeform (X):
//          * LT = To or Just Over (~4.2-5.0m ground/wall; ~4.0-4.6m swing + lip clear)
//          * RT = Past the Obstacle (~6.4-7.5m ground/wall; BOOSTS weak 3.99m 0x0292655B swing
//                 releases -> ~5.0/6.0/6.6m horiz + UP/FWD endpoint Z-lift so Ezio clears walls!)
// ---------------------------------------------------------------------------
struct UnifiedArcPlan {
    float horiz_scale = 1.0f;  // <1.0 shrinks (LT compact), >1.0 boosts (RT athletic / 3.99m swings!)
    float dz_lift     = 0.0f;  // constant endpoint Z offset (m) for untargeted UP/FWD swing boost
    float pop_h       = 0.0f;  // symmetric parabolic mid-arc clearance bow (0.000m at tau=0 and tau=1)
    uint8_t is_open   = 0;
    uint8_t is_ff     = 0;
    uint8_t band      = 1;     // CamBand (0=DOWN, 1=FWD, 2=UP)
};

static UnifiedArcPlan ComputeUnifiedImpulseArc(
    uint32_t s1_alias,
    uint32_t s2_alias,
    float ab_horiz,
    float ab_dz
) {
    UnifiedArcPlan plan{};
    const bool is_wall_rebound_s1 = IsWallReboundArcStage1Alias(s1_alias);
    const bool is_swing_release_s1 = (s1_alias == 0x0292655Bu);
    const bool is_grab_or_open_s2 = (s2_alias == 0x0121A149u || s2_alias == 0x0121A151u ||
                                     s2_alias == 0x011E555Bu || s2_alias == 0x118DA41Cu ||
                                     s2_alias == 0x118DA41Du);
    const bool target_fresh = (g_st.tick_counter >= g_st.last_target_tick) &&
                              ((g_st.tick_counter - g_st.last_target_tick) <= 24u);
    const bool has_real_lock = target_fresh && (g_st.has_locked_target != 0);
    const bool is_locked_grab = target_fresh && (g_st.last_win_is_grab_f != 0);

    const float open_min_h = is_wall_rebound_s1 ? g_cfg.wall_open_min_horiz : 5.50f;
    // Live v4.40 proof (L635/642/654): Anvil's untargeted 0x0292655B swing release is only 3.99m, dz=-2.29m!
    const bool is_open_swing = !has_real_lock && is_swing_release_s1 &&
                               (ab_horiz >= 2.20f && ab_horiz < 5.50f) &&
                               (ab_dz <= -0.80f && ab_dz >= -12.0f);
    // v5.53 ([A-27]): Flat-ground untargeted LT/RT open jumps flagged by #132 SelectGroundOpenJumpTypeHelper
    // always enter the open shaper (even when Anvil clips flat floor at ab_dz ~= 0.0m or ab_horiz < 5.50m!)
    // so flat-ground jumps receive crisp athletic lift instead of no-air micro-hops!
    const bool is_flat_open = (g_st.flat_ground_open_jump_f != 0u) && !has_real_lock && !is_open_swing;
    // v5.15: Widen is_open_ground_wall dz ceiling (-2.50 -> -0.80m, matching is_open_swing) so flat/shallow
    // 7.50m untargeted open leaps (live v5.14 L212 dz=-1.71m) never slip through as fake targeted [DIVE_ARC]!
    const bool is_open_ground_wall = !has_real_lock && !is_open_swing &&
                                     (is_flat_open || ((ab_horiz >= open_min_h) &&
                                      (ab_dz <= -0.80f && ab_dz >= -12.0f)));
    const bool is_open_untargeted = is_open_ground_wall || is_open_swing;

    const bool vault_blocks_shaper = (g_st.on_vault_f != 0 && g_st.vault_ji_breakout_fired_f == 0u);
    const bool ff_fresh = (g_st.freeform_clear_tick != 0u) &&
                          (g_st.tick_counter >= g_st.freeform_clear_tick) &&
                          ((g_st.tick_counter - g_st.freeform_clear_tick) <= 24u);
    const bool ff_active = !has_real_lock && (!vault_blocks_shaper && g_st.roll_active == 0) &&
                           (g_st.freeform_enable != 0 || g_st.swing_freeform_latch != 0 ||
                            (ff_fresh && g_st.freeform_clear_pop_h > 0.01f));
    const bool meta_fresh = !is_open_untargeted &&
                            (g_st.tick_counter >= g_st.last_win_clear_tick) &&
                            ((g_st.tick_counter - g_st.last_win_clear_tick) <= 24u);
    const uint8_t band = (ff_active && ff_fresh) ? g_st.freeform_clear_band
                       : ((has_real_lock && meta_fresh) ? g_st.last_win_cam_band : g_st.live_cam_band);
    const bool arc_is_rt = (has_real_lock && meta_fresh && !ff_active)
        ? (g_st.last_win_is_rt != 0u) : (g_st.target_rank_mode == 2u);
    const bool arc_is_lt = (has_real_lock && meta_fresh && !ff_active)
        ? (g_st.last_win_is_rt == 0u) : (g_st.target_rank_mode == 1u);

    plan.is_open = is_open_untargeted ? 1u : 0u;
    plan.is_ff = ff_active ? 1u : 0u;
    plan.band = band;

    if (is_open_untargeted && !vault_blocks_shaper && g_st.roll_active == 0) {
        // v5.63: Drive ALL manual open jumps (ground/wall/swing) from the EXACT same EvalControlParabola
        // as target selection (LT=3.20m/0.75m, RT=5.20m/1.15m tilted by camera pitch — ZERO blind 7.50m yeets!).
        const float eff_pitch = (band == 2u) ? 20.0f : ((band == 0u) ? -22.0f : 0.0f);
        const ControlParabola cp = EvalControlParabola(arc_is_rt, eff_pitch);
        const float raw_long = (ab_horiz > 0.25f) ? ab_horiz : 7.50f;
        const float ji_pop_scale = (g_st.vault_ji_breakout_fired_f != 0u &&
                                    g_cfg.vault_jump_interrupt_pop >= 0.40f && g_cfg.vault_jump_interrupt_pop <= 2.20f)
            ? (g_cfg.vault_jump_interrupt_pop / 1.15f) : 1.0f;
        if (is_open_swing) {
            // v5.64: Cap open swing-release horizontal stretch at 1.12x (prevents 0x0292655B 13 m/s bursts!)
            const float target_d = std::clamp(cp.dist, 2.20f, 5.20f);
            plan.horiz_scale = std::clamp(target_d / raw_long, 0.70f, 1.12f);
            plan.dz_lift = (band == 2u) ? (arc_is_rt ? 0.55f : 0.25f) : ((band == 1u && arc_is_rt) ? 0.20f : 0.0f);
            plan.pop_h = (band == 2u && arc_is_rt) ? 0.20f : 0.0f;
        } else if (arc_is_rt) {
            const float rt_mult = (g_cfg.open_rt_impulse_scale >= 0.45f && g_cfg.open_rt_impulse_scale <= 1.35f)
                ? (g_cfg.open_rt_impulse_scale / 0.92f) : 1.0f;
            const float target_d = std::clamp(cp.dist * rt_mult, 2.60f, 6.20f);
            const bool raw_long_ray = (ab_horiz >= open_min_h);
            plan.horiz_scale = raw_long_ray ? std::clamp(target_d / raw_long, 0.40f, 1.05f) : 1.00f;
            plan.dz_lift = 0.0f;
            if (is_flat_open) {
                // v6.18 (Pass 96L): Clean grounded Two-Foot arc clearance (zero floor sink, zero floaty hover!)
                plan.pop_h = (band == 2u) ? 0.22f : ((band == 1u) ? 0.16f : 0.10f);
            } else if (band == 2u) {
                plan.pop_h = std::min(0.60f, 0.14f * ji_pop_scale);
            } else if (band == 1u && g_st.vault_ji_breakout_fired_f != 0u) {
                plan.pop_h = std::min(0.45f, 0.08f * ji_pop_scale);
            } else {
                plan.pop_h = 0.0f;
            }
        } else if (arc_is_lt) {
            const float lt_mult = (g_cfg.open_lt_impulse_scale >= 0.35f && g_cfg.open_lt_impulse_scale <= 1.05f)
                ? (g_cfg.open_lt_impulse_scale / 0.58f) : 1.0f;
            const float target_d = std::clamp(cp.dist * lt_mult, 1.80f, 4.40f);
            const bool raw_long_ray = (ab_horiz >= open_min_h);
            const float s = raw_long_ray ? std::clamp(target_d / raw_long, 0.35f, 0.95f) : 0.85f;
            plan.horiz_scale = is_wall_rebound_s1 ? std::max(s, 0.65f) : s;
            plan.dz_lift = 0.0f;
            if (is_flat_open) {
                // v6.18 (Pass 96L): Clean grounded Two-Foot LT arc clearance (zero floor sink!)
                plan.pop_h = (band == 2u) ? 0.16f : ((band == 1u) ? 0.12f : 0.08f);
            } else if (band == 2u) {
                plan.pop_h = std::min(0.45f, 0.08f * ji_pop_scale);
            } else {
                plan.pop_h = 0.0f;
            }
        }
    }

    const bool is_dive_to_hang = !is_open_untargeted &&
                                 (s2_alias == 0x0121A149u || s2_alias == 0x0121A151u ||
                                  is_locked_grab || g_st.forced_hang_enable != 0 || g_st.dive_beam_enable != 0);
    const bool clear_fresh = meta_fresh && (g_st.last_win_clear_pop_h >= 0.05f);
    if (ff_active && ff_fresh && g_st.freeform_clear_pop_h > 0.01f) {
        plan.pop_h = std::max(plan.pop_h, std::min(0.95f, g_st.freeform_clear_pop_h));
    } else if (clear_fresh && g_st.roll_active == 0) {
        // v5.15/v5.19/v5.49: Keep visual obstacle-clearance pop natural (<= 0.50m normal, <= 0.15m Force-Dive, zero camel-hump!)
        const float clear_cap = is_dive_to_hang ? 0.15f : 0.50f;
        plan.pop_h = std::max(plan.pop_h, std::min(clear_cap, g_st.last_win_clear_pop_h));
    }

    const bool want_lt_drop_pop = !ff_active && !is_wall_rebound_s1 && !is_swing_release_s1 && !is_grab_or_open_s2 &&
                                  !is_open_untargeted && !is_locked_grab &&
                                  (g_st.forced_hang_enable == 0 && g_st.dive_beam_enable == 0 && g_st.on_hang_f == 0) &&
                                  (g_cfg.lt_drop_arc_pop_height > 0.01f) &&
                                  arc_is_lt &&
                                  (!vault_blocks_shaper && g_st.roll_active == 0) &&
                                  (ab_dz <= -0.90f && ab_dz >= -12.0f);
    if (want_lt_drop_pop) {
        float lt_pop = std::min(1.10f, g_cfg.lt_drop_arc_pop_height);
        const float depth_scale = std::min(1.0f, 0.70f + 0.30f * ((-ab_dz - 0.90f) / 1.10f));
        lt_pop *= std::max(0.70f, depth_scale);
        if (lt_pop > plan.pop_h) plan.pop_h = lt_pop;
    }
    // v4.64 B2: Auto-tuck Z-pop underneath low overhead beams/balconies!
    if (meta_fresh && g_st.last_win_max_pop_h < 8.0f && plan.pop_h > g_st.last_win_max_pop_h) {
        plan.pop_h = std::max(0.0f, g_st.last_win_max_pop_h);
    }
    return plan;
}

// v5.56 (Stage 1C-2): Single-owner 3-tier Layer-0 play rate across ALL non-trick HumanInAir arcs (targeted + open + dives):
//   ROAM = 1.00x (vanilla), LT = 1.042x (@ 1.12x RT), RT/Chase = 1.12x (JumpArcPlayRate / DiveArcPlayRate).
//   v5.84 (Pass 70D): Shrunk open leaps (is_open && horiz_scale in (0.25..0.90)) apply pow(scale,-0.35) gravity
//   compensation (clamped 1.00..1.40x) so shortened hops never moon-float, keeping 9.00 m/s cap & >=0.24s floor!
static float ComputeNonTrickJumpArcRate(
    float t_orig,
    float eff_horiz,
    float eff_dz,
    bool is_open,
    float horiz_scale,
    bool is_dive_to_hang = false,
    uint8_t rank_mode = 2u
) {
    (void)eff_dz;
    if (!(t_orig > 0.05f) || !std::isfinite(t_orig)) return 1.0f;
    if (is_dive_to_hang) {
        float dr = g_cfg.dive_arc_play_rate;
        if (!std::isfinite(dr)) return 1.0f;
        if (dr < 0.75f) dr = 0.75f;
        if (dr > 1.50f) dr = 1.50f;
        dr = ComputeModePacedRate(dr, rank_mode);
        if (dr > 1.005f) {
            if (eff_horiz > 0.50f && std::isfinite(eff_horiz)) {
                const float max_vh = 9.00f;
                const float r_vh_cap = (max_vh * t_orig) / eff_horiz;
                if (r_vh_cap < dr) dr = std::max(1.0f, r_vh_cap);
            }
            if (t_orig > 0.24f && (t_orig / dr) < 0.24f) {
                dr = std::max(1.0f, t_orig / 0.24f);
            }
        }
        return (std::fabs(dr - 1.0f) > 0.005f) ? dr : 1.0f;
    }
    float base = g_cfg.jump_arc_play_rate;
    if (!std::isfinite(base)) return 1.0f;
    if (base < 0.75f) base = 0.75f;
    if (base > 1.75f) base = 1.75f;
    // v5.84 (Pass 70D): Restore crisp gravity pacing for shrunk open leaps (e.g. LT 7.50m->3.20m scale=0.42x -> ~1.35x,
    // RT 7.50m->5.19m scale=0.69x -> ~1.14x) AFTER ComputeModePacedRate so LT shrunk open hops NEVER moon-float
    // across a full 1.13s hang-time! Real targeted jumps stay untouched at 1.00x.
    base = ComputeModePacedRate(base, rank_mode);
    if (is_open && std::isfinite(horiz_scale) && horiz_scale > 0.25f && horiz_scale < 0.90f) {
        const float grav_comp = std::clamp(std::pow(horiz_scale, -0.35f), 1.00f, 1.40f);
        base *= grav_comp;
    }
    if (is_open && g_st.flat_ground_open_jump_f != 0u && base < 1.18f) base = 1.18f;
    if (std::fabs(base - 1.0f) <= 0.005f) return 1.0f;

    float rate = base;
    if (base > 1.005f) {
        if (!is_open && t_orig < 0.40f) {
            float u = (t_orig - 0.22f) / 0.18f;
            if (u < 0.0f) u = 0.0f;
            if (u > 1.0f) u = 1.0f;
            rate = 1.0f + (base - 1.0f) * u;
        }

        if (eff_horiz > 0.50f && std::isfinite(eff_horiz)) {
            const float max_vh = 9.00f;
            const float r_vh_cap = (max_vh * t_orig) / eff_horiz;
            if (r_vh_cap < rate) rate = std::max(1.0f, r_vh_cap);
        }
        if (t_orig > 0.24f && (t_orig / rate) < 0.24f) {
            rate = std::max(1.0f, t_orig / 0.24f);
        }
    }
    return (std::fabs(rate - 1.0f) > 0.005f) ? rate : 1.0f;
}

// v5.24: FootL / FootR parity helpers for 0x0121A149 (FootL) and 0x0121A151 (FootR)
// Both 9-corner actions share the exact same constant-Hips baked skeleton & phase-locked polarity.
static inline bool IsMidAirDiveAlias(uint32_t alias) {
    return alias == 0x0121A149u || alias == 0x0121A151u;
}

static inline uint32_t SelectMidAirDiveAlias(uint32_t old_s2_alias) {
    if (old_s2_alias == 0x010DF0D8u || old_s2_alias == 0x118DA41Du || old_s2_alias == 0x011E555Cu) {
        return 0x0121A151u;  // Right-foot leading Stage-2 -> to_swing FootR
    }
    return 0x0121A149u;      // Left-foot leading Stage-2 -> to_swing FootL
}

static inline bool IsMidAirDiveSpreadCorner(int corner_idx) {
    return corner_idx == 2 || corner_idx == 4 || corner_idx == 5 || corner_idx == 6;
}

// v5.21: Exact 0x0121A149 / 0x0121A151 (xx_h_inair_to_swing_dive) 9-corner child weight index selector
// (verified against 10296_-_HumanInAir.xml ObjectPtr ID=18981193 & 18981201):
//   0=front_050(#7634), 1=front_300(#7634), 2=front_650(#7699 Eagle-Spread),
//   3=down_050(#7634),  4=down_300(#7699),  5=down_550(#7699), 6=down_900(#7698),
//   7=up_050(#7634),    8=up_300(#7634)
static inline int SelectMidAirDiveWeightIndex(float horiz, float dz) {
    if (dz <= -4.50f) return 6;  // dive_down_900 (#7698 steep Eagle-Spread)
    if (dz <= -1.20f) return (horiz >= 3.50f) ? 5 : 4;  // dive_down_550 / dive_down_300 (#7699)
    if (dz >= 0.85f)  return (horiz >= 1.80f) ? 8 : 7;  // dive_up_300 / dive_up_050 (#7634 calm reach)
    if (horiz >= 3.40f) return 2;  // dive_front_650 (#7699 full Eagle-Spread!)
    return (horiz >= 1.50f) ? 1 : 0;  // dive_front_300 / dive_front_050 (#7634 calm reach)
}

// v5.25: Unified Havok Below-Hands Body Clearance Guard for BOTH Swing-Idle (#12 +0x0663DE8)
// and Bar 180-deg Flip (H4 +0x06781A9 / H5 +0x067820F).
// Differentiates overhanging beams & awnings (solid at hand height z~+1.70m, OPEN AIR below!)
// from solid building walls (wall directly ahead of torso/legs at z+0.05..z+1.05m):
// sweeps a single body-height capsule strictly below hand/awning level (z+0.55m, r=0.25m, hl=0.25m, dist=0.95m).
static void CheckSafeHangBodyClearanceByHumanHelper(uint32_t human_ptr, uint32_t is_180_flip) {
    g_st.swing_180_safe_ok = 0u;
    if (g_cfg.enabled == 0 || !ValidatePlayerHumanPtr(human_ptr)) return;

    Vec4 pos = g_st.player_coords;
    Vec4 raw_fwd = g_st.player_rotation;
    if (g_base != 0u && IsSafeReadablePtr(g_st.pEntity, 0x50u)) {
        raw_fwd = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(g_st.pEntity) + 0x20u);
        pos = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(g_st.pEntity) + 0x40u);
    }
    const float flen = std::sqrt(raw_fwd.x * raw_fwd.x + raw_fwd.y * raw_fwd.y);
    if (!(flen > 0.05f) || !std::isfinite(flen)) {
        if (is_180_flip != 0u) g_st.swing_self_flip_f = 0u;
        return;
    }

    alignas(16) const Vec4 fwd = {raw_fwd.x / flen, raw_fwd.y / flen, 0.0f, 0.0f};
    alignas(16) const Vec4 axis_z = {0.0f, 0.0f, 1.0f, 0.0f};
    // Strictly below hand/awning level: [z+0.05m .. z+1.05m] (stays >= 0.65m under awning roofs & beam undersides!),
    // spanning +0.15m .. +1.10m ahead of Ezio's hanging torso/legs.
    alignas(16) const Vec4 org_body = {pos.x + 0.15f * fwd.x, pos.y + 0.15f * fwd.y, pos.z + 0.55f, 1.0f};

    float frac_body = 1.0f;
    float frac_slab = 1.0f;
    const float probe_dist = (is_180_flip != 0u) ? 0.95f : 0.60f;
    const float min_clear = (is_180_flip != 0u) ? 0.85f : 0.35f;
    FnSweepCapsuleClearance fn_sweep = ResolveSweepCapsuleClearance();
    if (fn_sweep != nullptr) {
        void* h_ecx = reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr));
        const uint32_t col_filter = (g_base != 0u) ? *reinterpret_cast<const uint32_t*>(g_base + 0x235F1B0u) : 0u;
        frac_body = fn_sweep(h_ecx, nullptr, &org_body, &fwd, &axis_z, 0.25f, 0.25f, probe_dist, 0u, 0u, 1u, col_filter, 0u);
        if (is_180_flip != 0u && std::isfinite(frac_body) && frac_body >= min_clear) {
            // v5.79 (Pass 69E): Reject overhanging roofs, awnings & wide stone ledges on 180-deg bar turns!
            // Starts +0.50m ahead (r=0.15m -> nearest face +0.35m, safely clear of <=0.30m bars/narrow beams)
            // across hand/roof-slab height [z+1.50m .. z+2.25m], sweeping +0.50m..+1.10m forward.
            alignas(16) const Vec4 org_slab = {pos.x + 0.50f * fwd.x, pos.y + 0.50f * fwd.y, pos.z + 1.88f, 1.0f};
            frac_slab = fn_sweep(h_ecx, nullptr, &org_slab, &fwd, &axis_z, 0.15f, 0.22f, 0.60f, 0u, 0u, 1u, col_filter, 0u);
        }
    }

    const bool body_ok = std::isfinite(frac_body) && frac_body >= min_clear;
    const bool slab_ok = (is_180_flip == 0u) || (std::isfinite(frac_slab) && frac_slab >= 0.75f);
    if (body_ok && slab_ok) {
        g_st.swing_180_safe_ok = 1u;
        return;
    }

    if (is_180_flip != 0u) g_st.swing_self_flip_f = 0u;
    if (g_cfg.log_actions != 0 &&
        (g_st.last_swing_180_block_tick == ~0u ||
         (g_st.tick_counter >= g_st.last_swing_180_block_tick &&
          (g_st.tick_counter - g_st.last_swing_180_block_tick) >= 20u))) {
        g_st.last_swing_180_block_tick = g_st.tick_counter;
        LogLine("%s BLOCK body_clear=%.2f slab_clear=%.2f",
                (is_180_flip != 0u) ? "[SWING_180]" : "[SWING_WALL_GUARD]",
                static_cast<double>(frac_body), static_cast<double>(frac_slab));
    }
}

extern "C" void __cdecl CheckSafeSwingBodyClearanceHelper(uint32_t human_esi) {
    CheckSafeHangBodyClearanceByHumanHelper(human_esi, 0u);
}

extern "C" void __cdecl CheckSafeBar180FlipHelper(uint32_t human_hang_esi) {
    g_st.swing_180_safe_ok = 0u;
    if (g_cfg.enabled == 0) return;
    // v5.79 (Pass 69E): Strictly gate 180-deg hang turns to FREE-HANG bars/beams only!
    // Never allow wall-hangs (on_hang_free_f==0 or on_hang_wall_f!=0) to spin 180 deg!
    if (g_st.on_hang_free_f == 0u || g_st.on_hang_wall_f != 0u) {
        g_st.swing_self_flip_f = 0u;
        return;
    }
    uint32_t h_ptr = 0u;
    if (!ValidatePlayerHumanState(human_hang_esi, &h_ptr, nullptr, 0x10u)) return;
    CheckSafeHangBodyClearanceByHumanHelper(h_ptr, 1u);
}

extern "C" void __cdecl PrepareArcFlipStage1Helper(uint8_t* frame_ebp) {
    g_st.presolve_valid = 0;
    g_st.presolve_s1_act = 0;
    g_st.presolve_s2_act = 0;
    g_st.presolve_clear_pop_h = 0.0f;
    g_st.presolve_max_pop_h = 9.0f;
    g_st.presolve_out_bow_x = 0.0f;
    g_st.presolve_out_bow_y = 0.0f;
    g_st.presolve_dz_lift = 0.0f;
    g_st.presolve_open_scale = 1.0f;
    g_st.presolve_open_untargeted = 0;
    g_st.presolve_freeform_arc = 0;
    g_st.presolve_freeform_band = 1;
    if (g_cfg.enabled == 0 || frame_ebp == nullptr || g_st.pEntity == 0) return;
    const uint32_t action_comp = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x24);
    if (action_comp == 0) return;
    const uint32_t owner_ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(action_comp) + 0x08u);
    if (owner_ent != g_st.pEntity) return;
    g_st.pPlayerActionComp = action_comp;

    uint32_t orig_s1_act = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x2C);
    const uint32_t orig_s2_act = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x34);
    if (orig_s1_act == 0 || orig_s2_act == 0) return;

    const Vec4* start_pos = reinterpret_cast<const Vec4*>(frame_ebp - 0x140);
    const Vec4* target_pos = reinterpret_cast<const Vec4*>(frame_ebp - 0x240);
    const float dx = target_pos->x - start_pos->x;
    const float dy = target_pos->y - start_pos->y;
    const float ab_horiz = std::sqrt(dx * dx + dy * dy);
    const float ab_dz = target_pos->z - start_pos->z;

    const bool trick_armed = (g_st.trick_intent_ticks > 0 && g_st.trick_used_this_air == 0 &&
                              g_st.trick_cooldown_ticks == 0 && IsFlipTrick(g_st.v4_selected_trick));

    const bool win_corridor_fresh = (g_st.tick_counter >= g_st.last_win_clear_tick) &&
                                    ((g_st.tick_counter - g_st.last_win_clear_tick) <= 24u);
    const float latched_clear_pop = win_corridor_fresh ? g_st.last_win_clear_pop_h : 0.0f;
    const float latched_max_pop = win_corridor_fresh ? g_st.last_win_max_pop_h : 9.0f;
    const float latched_bow_x = win_corridor_fresh ? g_st.last_win_out_bow_x : 0.0f;
    const float latched_bow_y = win_corridor_fresh ? g_st.last_win_out_bow_y : 0.0f;
    const float latched_bow_mag = std::sqrt(latched_bow_x * latched_bow_x + latched_bow_y * latched_bow_y);

    if (!trick_armed) {
        const uint32_t s1_alias = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(orig_s1_act) + 0x08u);
        const uint32_t s2_alias = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(orig_s2_act) + 0x08u);
        const bool is_lof_pair = IsLeapOfFaithAlias(s1_alias) || IsLeapOfFaithAlias(s2_alias);

        // v5.47/v5.48: Retire A->B Mode-1 VAULT_DIVE_ARC (distant/upward/downward RT vaults fly on native JUMP_ARC
        // 1.08x into #179 + #177 [VAULT_AIR_ARRIVE]). Keep vault_rt_dive_entry_f/ticks intact here so UnityRouterTick
        // preserves v4_air_vault_timing_ticks across Ground s1 takeoff frames until on_air_f==1 (1st-press vault!).
        // Keep presolve_valid=5u strictly for Mode-2 B->C Landing Carry (#6610/#220+#221/#218) — NEVER hijack grab s2!
        const bool s2_is_grab = IsMidAirDiveAlias(s2_alias) || s2_alias == 0x011E555Bu || s2_alias == 0x011E555Cu;
        if (s2_is_grab && g_st.vault_rt_carry_f != 0u) {
            g_st.vault_rt_carry_f = 0u;
            g_st.vault_rt_carry_style = 0u;
        }
        const bool want_carry_mode2 = (!is_lof_pair && !s2_is_grab && g_st.vault_rt_carry_f != 0u);
        if (want_carry_mode2) {
            const uint8_t v_mode = 2u;
            uint8_t v_style = (g_st.vault_rt_carry_style >= 1u && g_st.vault_rt_carry_style <= 3u)
                                  ? g_st.vault_rt_carry_style
                                  : ((g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                         ? g_st.vault_entry_anim_var : 1u);
            g_st.vault_rt_carry_f = 0u;
            g_st.vault_rt_carry_style = 0u;
            const bool is_open_carry = (g_st.dive_open_untargeted_f != 0u) && (g_st.has_locked_target == 0u);
            g_st.presolve_clear_pop_h = is_open_carry ? 0.0f : latched_clear_pop;
            g_st.presolve_max_pop_h = latched_max_pop;
            g_st.presolve_out_bow_x = is_open_carry ? 0.0f : latched_bow_x;
            g_st.presolve_out_bow_y = is_open_carry ? 0.0f : latched_bow_y;
            g_st.last_win_clear_pop_h = 0.0f;
            g_st.last_win_max_pop_h = 9.0f;
            g_st.last_win_out_bow_x = 0.0f;
            g_st.last_win_out_bow_y = 0.0f;
            g_st.freeform_clear_pop_h = 0.0f;
            g_st.presolve_s1_act = orig_s1_act;
            g_st.presolve_s2_act = orig_s2_act;
            g_st.presolve_ab_horiz = ab_horiz;
            g_st.presolve_ab_dz = ab_dz;
            g_st.presolve_ab_dx = dx;
            g_st.presolve_ab_dy = dy;
            g_st.presolve_open_untargeted = is_open_carry ? 1u : 0u;
            g_st.presolve_vault_mode = v_mode;
            g_st.presolve_vault_style = v_style;
            g_st.last_jump_was_flat_open_f = 0u;
            g_st.presolve_valid = 5u;
            return;
        }
        if (is_lof_pair) {
            g_st.vault_rt_carry_f = 0u;
            g_st.vault_rt_carry_style = 0u;
        }
        const UnifiedArcPlan plan = ComputeUnifiedImpulseArc(s1_alias, s2_alias, ab_horiz, ab_dz);
        g_st.last_jump_was_flat_open_f = (g_st.flat_ground_open_jump_f != 0u && plan.is_open != 0u) ? 1u : 0u;
        g_st.flat_ground_open_jump_f = 0u;
        g_st.last_win_clear_pop_h = 0.0f;
        g_st.last_win_max_pop_h = 9.0f;
        g_st.last_win_out_bow_x = 0.0f;
        g_st.last_win_out_bow_y = 0.0f;
        g_st.freeform_clear_pop_h = 0.0f;

        g_st.presolve_s1_act = orig_s1_act;
        g_st.presolve_s2_act = orig_s2_act;
        g_st.presolve_ab_horiz = ab_horiz;
        g_st.presolve_ab_dz = ab_dz;
        g_st.presolve_ab_dx = dx;
        g_st.presolve_ab_dy = dy;
        // v4.79: Untargeted open jumps ([OPEN_IMPULSE] off swing bar/roof/wall) have NO prescriptive dive arrival,
        // so clear dive_beam_f & remember dive_open_untargeted_f=1 so +0x06D113F wall/ledge catch stays active!
        g_st.dive_open_untargeted_f = plan.is_open;
        if (plan.is_open != 0) {
            g_st.dive_beam_f = 0;
            g_st.dive_beam_air_ticks = 0;
            g_st.dive_beam_ground_ticks = 0;
        }
        const bool apply_bow = (!plan.is_open) && (latched_bow_mag > 0.01f);
        if (plan.pop_h > 0.01f || apply_bow || std::fabs(plan.horiz_scale - 1.0f) > 0.005f || std::fabs(plan.dz_lift) > 0.01f) {
            g_st.presolve_clear_pop_h = plan.pop_h;
            g_st.presolve_max_pop_h = latched_max_pop;
            g_st.presolve_out_bow_x = apply_bow ? latched_bow_x : 0.0f;
            g_st.presolve_out_bow_y = apply_bow ? latched_bow_y : 0.0f;
            g_st.presolve_dz_lift = plan.dz_lift;
            g_st.presolve_open_scale = plan.horiz_scale;
            g_st.presolve_open_untargeted = plan.is_open;
            g_st.presolve_freeform_arc = plan.is_ff;
            g_st.presolve_freeform_band = plan.band;
            g_st.presolve_valid = 3u;  // 3 = ONE Unified 3-Axis Non-Trick Arc & Impulse Shaper + passive live-arc capture
        } else {
            g_st.presolve_valid = 4u;  // 4 = v4.47 passive live-arc capture only (enables Free-Jump -> Mid-Air Flip!)
        }
        return;
    }

    g_st.presolve_clear_pop_h = latched_clear_pop;
    g_st.presolve_max_pop_h = latched_max_pop;
    g_st.presolve_out_bow_x = latched_bow_x;
    g_st.presolve_out_bow_y = latched_bow_y;
    g_st.last_win_clear_pop_h = 0.0f;
    g_st.last_win_max_pop_h = 9.0f;
    g_st.last_win_out_bow_x = 0.0f;
    g_st.last_win_out_bow_y = 0.0f;
    g_st.presolve_s1_act = orig_s1_act;
    g_st.presolve_s2_act = orig_s2_act;
    g_st.presolve_ab_horiz = ab_horiz;
    g_st.presolve_ab_dz = ab_dz;
    g_st.presolve_ab_dx = dx;
    g_st.presolve_ab_dy = dy;
    g_st.last_jump_was_flat_open_f = 0u;
    g_st.presolve_valid = 1u;  // 1=Flip
}

// v6.17 (Pass 96H): Physical Havok Upward Overhead Ceiling Sweep for Flips (verified RO callee +0x0BC6370, 0 new hooks!).
// Sweeps a horizontal capsule straight UP from Ezio's head (z+1.68m..z+3.55m) at d=0.0m (directly overhead) and d=0.85m
// (ahead into the flip apex) to find the exact underside of arches/balconies/beams/overhangs so Ezio drives OUT flat
// instead of popping +0.72m UP into the ceiling and stalling on Havok 0x0C contact!
static float ProbeFlipOverheadCeilingCap(FnSweepCapsuleClearance fn_sweep, void* human_void,
                                         const Vec4& pos, float fx, float fy,
                                         float* out_hit_z = nullptr) {
    if (out_hit_z) *out_hit_z = 99.0f;
    if (fn_sweep == nullptr) return 9.0f;
    if (g_base != 0 && human_void == nullptr) return 9.0f;
    float ufx = fx, ufy = fy;
    const float fl = std::sqrt(ufx * ufx + ufy * ufy);
    if (fl > 1e-4f) { ufx /= fl; ufy /= fl; }
    else { ufx = 0.0f; ufy = 1.0f; }
    alignas(16) const Vec4 dir_up = {0.0f, 0.0f, 1.0f, 0.0f};
    alignas(16) const Vec4 axis_h = {ufx, ufy, 0.0f, 0.0f};
    const uint32_t col_filter = (g_base != 0u) ? *reinterpret_cast<const uint32_t*>(g_base + 0x235F1B0u) : 0u;
    constexpr float kStartZOff = 1.68f;
    constexpr float kCapRad    = 0.22f;
    constexpr float kCapHalfL  = 0.12f;
    constexpr float kSweepDist = 1.65f;
    float best_cap = 9.0f;
    float lowest_hit_z = 99.0f;
    const float dists[2] = {0.0f, 0.85f};
    for (int di = 0; di < 2; ++di) {
        const float d = dists[di];
        alignas(16) const Vec4 org = {pos.x + d * ufx, pos.y + d * ufy, pos.z + kStartZOff, 1.0f};
        const float frac = fn_sweep(human_void, nullptr, &org, &dir_up, &axis_h,
                                    kCapRad, kCapHalfL, kSweepDist, 0u, 0u, 1u, col_filter, 0u);
        if (!std::isfinite(frac) || frac < 0.0f || frac >= 0.995f) continue;
        // At d=0.85m ahead, frac<=0.01 means the capsule started inside a vertical front wall/crate (NOT a ceiling!).
        if (di > 0 && frac <= 0.01f) continue;
        const float hz = (pos.z + kStartZOff + kCapRad) + frac * kSweepDist;
        if (hz < lowest_hit_z) lowest_hit_z = hz;
        const float cap = std::max(0.0f, frac * kSweepDist - 0.25f);
        if (cap < best_cap) best_cap = cap;
    }
    if (out_hit_z) *out_hit_z = lowest_hit_z;
    return best_cap;
}

extern "C" void __cdecl SyncArcFlipDurationHelper(uint32_t /*human_edi*/, uint8_t* frame_ebp) {
    const uint8_t was_valid = g_st.presolve_valid;
    g_st.presolve_valid = 0;
    if (g_cfg.enabled == 0 || frame_ebp == nullptr || g_st.pEntity == 0 || was_valid == 0) return;

    const uint32_t action_comp = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x24);
    if (action_comp == 0) return;
    const uint32_t owner_ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(action_comp) + 0x08u);
    if (owner_ent != g_st.pEntity) return;

    // v4.41 ONE Unified Bidirectional Non-Trick Arc & Impulse Engine (was_valid==3u) +
    // v4.47 Passive Live-Arc Capture (was_valid==3u || 4u: zero clip swap, enables safe Free-Jump -> Mid-Air Flip!)
    if (was_valid == 3u || was_valid == 4u) {
        g_st.lt_drop_pop_active = 0;
        g_st.live_arc_active = 0;
        g_st.live_arc_is_open = 0;
        g_st.live_arc_launch_grace_ticks = 0;
        g_st.live_arc_rate_active = 0;
        g_st.live_arc_play_rate = 1.0f;
        g_st.midair_dive_active = 0;
        g_st.rt_vault_air_blend_armed = 0;
        g_st.rt_vault_air_blend_alias = 0;
        g_st.midair_dive_s2_u = 0.0f;
        g_st.midair_dive_s2_orig_rate = 1.0f;
        const bool apply_shaper = (was_valid == 3u);
        const float h_pop = apply_shaper ? g_st.presolve_clear_pop_h : 0.0f;
        const float out_bow_x = apply_shaper ? g_st.presolve_out_bow_x : 0.0f;
        const float out_bow_y = apply_shaper ? g_st.presolve_out_bow_y : 0.0f;
        const float out_bow_mag = std::sqrt(out_bow_x * out_bow_x + out_bow_y * out_bow_y);
        const float dz_lift = apply_shaper ? g_st.presolve_dz_lift : 0.0f;
        const float open_scale = apply_shaper ? g_st.presolve_open_scale : 1.0f;
        const bool is_open = apply_shaper && (g_st.presolve_open_untargeted != 0);
        const bool is_ff_arc = apply_shaper && (g_st.presolve_freeform_arc != 0);
        const uint8_t ff_band = g_st.presolve_freeform_band;
        g_st.presolve_clear_pop_h = 0.0f;
        g_st.presolve_max_pop_h = 9.0f;
        g_st.presolve_out_bow_x = 0.0f;
        g_st.presolve_out_bow_y = 0.0f;
        g_st.presolve_dz_lift = 0.0f;
        g_st.presolve_open_scale = 1.0f;
        g_st.presolve_open_untargeted = 0;
        g_st.presolve_freeform_arc = 0;
        g_st.presolve_freeform_band = 1;

        FnGetArcStateForTest fn_get_arc = g_test_get_arc_state;
        if (fn_get_arc == nullptr) {
            if (g_base == 0) return;
            fn_get_arc = reinterpret_cast<FnGetArcStateForTest>(g_base + 0x08380D0u);
        }
        const uint32_t human_base = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x1C);
        if (human_base == 0) return;
        g_st.pPlayerHuman = human_base;
        void* arc_state_ptr = fn_get_arc(reinterpret_cast<void*>(static_cast<uintptr_t>(human_base) + 0x110u), nullptr);
        if (arc_state_ptr == nullptr) return;
        uint8_t* arc_state = static_cast<uint8_t*>(arc_state_ptr);
        const uint32_t orig_s1_alias = *reinterpret_cast<const uint32_t*>(arc_state + 0x1E8u);
        const uint32_t orig_s2_alias = *reinterpret_cast<const uint32_t*>(arc_state + 0x1ECu);
        if (orig_s1_alias == 0u || orig_s2_alias == 0u) return;
        const float d_s1 = *reinterpret_cast<const float*>(arc_state + 0x1D4u);
        const float d_s2 = *reinterpret_cast<const float*>(arc_state + 0x1D8u);
        if (!(d_s1 > 0.04f && d_s1 < 5.0f && d_s2 > 0.05f && d_s2 < 5.0f)) return;
        const float t_total = d_s1 + d_s2;

        float dt0_live = *reinterpret_cast<const float*>(frame_ebp - 0x14u);
        if (!std::isfinite(dt0_live) || dt0_live < 0.0f) dt0_live = 0.0f;
        if (dt0_live > 0.05f) dt0_live = 0.05f;

        // Snapshot passive live-arc metadata for zero-drift mid-air Flip hot-swap!
        if (g_st.presolve_s1_act != 0 && g_st.presolve_s2_act != 0) {
            const uint32_t ps1 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(g_st.presolve_s1_act) + 0x08u);
            const uint32_t ps2 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(g_st.presolve_s2_act) + 0x08u);
            const float* s1_w_ptr = *reinterpret_cast<const float* const*>(frame_ebp - 0xB8u);
            const uint16_t s1_w_cnt = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(frame_ebp - 0xB2u) & 0x3FFFu);
            const float* s2_w_ptr = *reinterpret_cast<const float* const*>(arc_state + 0x1ACu);
            const uint16_t s2_w_cnt = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(arc_state + 0x1B2u) & 0x3FFFu);
            const bool w_ok = (s1_w_cnt <= kMaxArcBlendWeights && (s1_w_cnt == 0u || s1_w_ptr != nullptr) &&
                               s2_w_ptr != nullptr && s2_w_cnt >= 1u && s2_w_cnt <= kMaxArcBlendWeights);
            if (ps1 == orig_s1_alias && ps2 == orig_s2_alias && w_ok) {
                if (s1_w_cnt == 0u) {
                    g_st.live_arc_s1_weights_view = {nullptr, 0x8000u, 0u};
                } else {
                    std::memcpy(g_st.live_arc_s1_weights_buf, s1_w_ptr, static_cast<size_t>(s1_w_cnt) * sizeof(float));
                    g_st.live_arc_s1_weights_view.ptr = g_st.live_arc_s1_weights_buf;
                    g_st.live_arc_s1_weights_view.cap_flags = static_cast<uint16_t>(0x8000u | s1_w_cnt);
                    g_st.live_arc_s1_weights_view.count_flags = s1_w_cnt;
                }
                std::memcpy(g_st.live_arc_s2_weights_buf, s2_w_ptr, static_cast<size_t>(s2_w_cnt) * sizeof(float));
                g_st.live_arc_s2_weights_view.ptr = g_st.live_arc_s2_weights_buf;
                g_st.live_arc_s2_weights_view.cap_flags = static_cast<uint16_t>(0x8000u | s2_w_cnt);
                g_st.live_arc_s2_weights_view.count_flags = s2_w_cnt;
                std::memcpy(g_st.live_arc_s1_end_mat, arc_state + 0xA0u, 64);
                g_st.live_arc_state = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arc_state));
                g_st.live_arc_s1_alias = orig_s1_alias;
                g_st.live_arc_s2_alias = orig_s2_alias;
                g_st.live_arc_s1_act = g_st.presolve_s1_act;
                g_st.live_arc_s2_act = g_st.presolve_s2_act;
                g_st.live_arc_d_s1 = d_s1;
                g_st.live_arc_d_s2 = d_s2;
                g_st.live_arc_elapsed = dt0_live;
                g_st.live_arc_ab_horiz = g_st.presolve_ab_horiz;
                g_st.live_arc_ab_dz = g_st.presolve_ab_dz;
                g_st.live_arc_orig_res_z = *reinterpret_cast<const float*>(arc_state + 0xE8u);
                g_st.live_arc_active = 1;
                g_st.live_arc_is_open = is_open ? 1u : 0u;
                g_st.live_arc_launch_grace_ticks = 12;  // v4.48: survives Frame-0 UnityRouterTick until HumanInAir sets on_air_f=1!
            }
        }

        const bool is_lof_or_hay = IsLeapOfFaithAlias(orig_s1_alias) || IsLeapOfFaithAlias(orig_s2_alias) ||
                                   (g_st.haybale_arc_latch_ticks > 0);

        // v5.02/v5.19 ([A-09]/[A-19]): Single-owner Layer-0 play rate across ALL non-trick jumps & dives!
        // Dive-to-Hang (0x0121A149/51) runs on 100% NATIVE Anvil s1->s2 physics + native skeletal cross-fade
        // (ZERO Flip-pipeline hijack, ZERO Stage-1 cut, ZERO root teleport, ZERO slow-mo or end freeze!).
        const bool is_dive_s2 = !is_open && (orig_s2_alias == 0x0121A149u || orig_s2_alias == 0x0121A151u);
        // v5.55: Keep ROAM (vanilla, neither LT nor RT nor Chase nor post-vault breakout) pure 1.00x!
        const bool is_vanilla_roam_jump = (g_st.target_rank_mode == 0u && g_st.active_layer != LAYER_CHASE &&
                                           g_st.vault_ji_breakout_fired_f == 0u);
        float applied_jump_rate = 1.0f;
        if (!is_lof_or_hay && !is_vanilla_roam_jump) {
            const float eff_h = is_open ? (g_st.presolve_ab_horiz * open_scale) : g_st.presolve_ab_horiz;
            const float eff_dz = is_open ? (g_st.presolve_ab_dz + dz_lift) : g_st.presolve_ab_dz;
            const uint8_t arc_mode = (g_st.active_layer == LAYER_CHASE || g_st.target_rank_mode == 2u ||
                                      (g_st.vault_ji_breakout_fired_f != 0u && g_st.v4_vault_entry_rt != 0u))
                                         ? 2u
                                         : g_st.target_rank_mode;
            float want_rate = ComputeNonTrickJumpArcRate(t_total, eff_h, eff_dz, is_open, is_open ? open_scale : 1.0f, is_dive_s2, arc_mode);
            // v5.71: Crisp natural 1.00x jumps (reverted v5.70's 6.00 m/s / 0.62x slow-mo jump damper!).
            // Keep only a light anti-rocket safety ceiling (>8.50 m/s 3D -> min 0.85x; open boost >1.02x -> min 0.88x).
            if (is_open && open_scale > 1.02f) {
                const float swing_hang_rate = std::max(0.88f, 1.0f / std::sqrt(open_scale));
                if (swing_hang_rate < want_rate) want_rate = swing_hang_rate;
            } else if (!is_open && t_total > 0.12f) {
                const float dist3d = std::sqrt(eff_h * eff_h + eff_dz * eff_dz);
                if (dist3d > 1.50f && std::isfinite(dist3d) && (dist3d / t_total) > 8.50f) {
                    const float spd_damp_rate = std::max(0.85f, (8.50f * t_total) / dist3d);
                    if (spd_damp_rate < want_rate) want_rate = spd_damp_rate;
                }
            }
            // v5.52/v5.71: Uphill post-vault jumps carry user-boosted VaultPlayRate (>1.00x) momentum only,
            // capped cleanly at 8.50 m/s & >=0.24s so default VaultPlayRate=1.00 stays pure 1.00x.
            if (g_st.vault_ji_breakout_fired_f != 0u && !is_open && !is_dive_s2 && eff_dz > 0.35f) {
                float v_rate = GetVaultPlayRate();
                if (v_rate > 1.005f && v_rate > want_rate) {
                    if (eff_h > 0.50f && std::isfinite(eff_h)) {
                        const float r_vh_cap = (8.50f * t_total) / eff_h;
                        if (r_vh_cap < v_rate) v_rate = std::max(want_rate, r_vh_cap);
                    }
                    if (t_total > 0.24f && (t_total / v_rate) < 0.24f) {
                        v_rate = std::max(want_rate, t_total / 0.24f);
                    }
                    want_rate = v_rate;
                }
            }
            if (std::fabs(want_rate - 1.0f) > 0.005f && SafeSetLayerPlayRate(action_comp, want_rate)) {
                applied_jump_rate = want_rate;
                g_st.live_arc_play_rate = want_rate;
                g_st.live_arc_rate_active = 1u;
                *reinterpret_cast<float*>(frame_ebp - 0x14u) = dt0_live * want_rate;
                if (g_st.live_arc_active != 0) {
                    g_st.live_arc_elapsed = dt0_live * want_rate;
                }
            }
        }
        const float dt0_anim = dt0_live * applied_jump_rate;
        // v5.47: Auto-extend an armed air-vault window on long native JUMP_ARC leaps (>0.70s, e.g. 5.5m/-4.2m)
        // so #179 + #177 [VAULT_AIR_ARRIVE] stays armed through exact arrival with zero slow-mo Mode-1 stretching!
        if (!is_lof_or_hay && g_st.v4_air_vault_timing_ticks > 0u) {
            const float t_eff_air = (applied_jump_rate > 0.10f) ? (t_total / applied_jump_rate) : t_total;
            int need_ticks = static_cast<int>(t_eff_air * 60.0f) + 12;
            if (need_ticks > 96) need_ticks = 96;
            if (need_ticks > static_cast<int>(g_st.v4_air_vault_timing_ticks)) {
                g_st.v4_air_vault_timing_ticks = static_cast<uint8_t>(need_ticks);
            }
            // v6.12/v6.16 (Pass 95C-6): Arm Stage-2 Jump-to-Vault-Entry cross-fade for targeted RT vault approaches
            // (live_arc_ab_horiz is ~0.50m shorter than SolvePolicy win_horiz -> 1.05m covers h=1.61..2.11m vaults too;
            //  exclude wall-grab s2 0x011E555B/C so bar-swing wall-grabs never blend into a Kong dive!).
            const bool s2_is_grab_blend = is_dive_s2 || orig_s2_alias == 0x011E555Bu || orig_s2_alias == 0x011E555Cu;
            if (g_st.live_arc_active != 0u && !is_open && !s2_is_grab_blend &&
                (g_st.vault_rt_dive_entry_f != 0u || g_st.v4_vault_entry_rt != 0u) &&
                g_st.live_arc_ab_horiz >= 1.05f) {
                g_st.rt_vault_air_blend_armed = 1u;
            }
        }

        bool logged_arc_line = false;
        if (apply_shaper && !IsLeapOfFaithAlias(orig_s1_alias) && !IsLeapOfFaithAlias(orig_s2_alias)) {
            // Bidirectional horizontal impulse scaling (< 1.0 shrinks LT, > 1.0 boosts RT & weak 3.99m swing releases!)
            if (is_open && open_scale >= 0.35f && open_scale <= 2.00f && std::fabs(open_scale - 1.0f) > 0.005f) {
                const float k = open_scale - 1.0f;
                *reinterpret_cast<float*>(arc_state + 0xE0u) += k * g_st.presolve_ab_dx;
                *reinterpret_cast<float*>(arc_state + 0xE4u) += k * g_st.presolve_ab_dy;
                *reinterpret_cast<float*>(frame_ebp - 0x1D0u) += k * g_st.presolve_ab_dx;
                *reinterpret_cast<float*>(frame_ebp - 0x1CCu) += k * g_st.presolve_ab_dy;
            }

            // v4.64: Endpoint Z lift + 3-Axis Parabolic Bow (Line 1 +Z on 0xE8, Lines 2 & 3 +n_wall on 0xE0/0xE4; 0.000m at tau=1!)
            if (h_pop > 0.01f || out_bow_mag > 0.01f || std::fabs(dz_lift) > 0.01f) {
                const float base_res_x = *reinterpret_cast<const float*>(arc_state + 0xE0u);
                const float base_res_y = *reinterpret_cast<const float*>(arc_state + 0xE4u);
                const float base_res_z = *reinterpret_cast<const float*>(arc_state + 0xE8u) + dz_lift;
                g_st.live_arc_orig_res_z = base_res_z;
                if (h_pop > 0.01f || out_bow_mag > 0.01f) {
                    float tau_0 = dt0_anim / t_total;
                    if (tau_0 < 0.0f) tau_0 = 0.0f;
                    if (tau_0 > 1.0f) tau_0 = 1.0f;
                    const float f0 = 4.0f * (1.0f - tau_0);

                    if (out_bow_mag > 0.01f) {
                        const float res_x0 = base_res_x + f0 * out_bow_x;
                        const float res_y0 = base_res_y + f0 * out_bow_y;
                        *reinterpret_cast<float*>(arc_state + 0xE0u) = res_x0;
                        *reinterpret_cast<float*>(arc_state + 0xE4u) = res_y0;
                        *reinterpret_cast<float*>(frame_ebp - 0x1D0u) = res_x0;
                        *reinterpret_cast<float*>(frame_ebp - 0x1CCu) = res_y0;
                    }
                    if (h_pop > 0.01f) {
                        const float res_z0 = base_res_z + f0 * h_pop;
                        *reinterpret_cast<float*>(arc_state + 0xE8u) = res_z0;
                        *reinterpret_cast<float*>(frame_ebp - 0x1C8u) = res_z0;
                    } else {
                        *reinterpret_cast<float*>(arc_state + 0xE8u) = base_res_z;
                        *reinterpret_cast<float*>(frame_ebp - 0x1C8u) = base_res_z;
                    }

                    g_st.lt_drop_s1_alias = orig_s1_alias;
                    g_st.lt_drop_s2_alias = orig_s2_alias;
                    g_st.lt_drop_orig_res_x = base_res_x;
                    g_st.lt_drop_orig_res_y = base_res_y;
                    g_st.lt_drop_orig_res_z = base_res_z;
                    g_st.lt_drop_out_bow_x = out_bow_x;
                    g_st.lt_drop_out_bow_y = out_bow_y;
                    g_st.lt_drop_pop_h = h_pop;
                    g_st.lt_drop_total_dur = t_total;
                    g_st.lt_drop_elapsed = dt0_anim;
                    g_st.lt_drop_pop_active = 1;
                } else {
                    *reinterpret_cast<float*>(arc_state + 0xE8u) = base_res_z;
                    *reinterpret_cast<float*>(frame_ebp - 0x1C8u) = base_res_z;
                }
            }

            if (g_cfg.log_actions != 0) {
                [[maybe_unused]] const char* bstr = (ff_band == 2u) ? "UP" : ((ff_band == 0u) ? "DOWN" : "FWD");
                [[maybe_unused]] const float t_eff = t_total / applied_jump_rate;
                if (out_bow_mag > 0.01f) {
                    LogLine("[WALL_OUT_ARC] bow=%.2fm dir=(%.2f,%.2f) pop=+%.2fm horiz=%.2fm dz=%+.2fm T=%.2fs->%.2fs rate=%.2fx s1=0x%08X",
                            static_cast<double>(out_bow_mag),
                            static_cast<double>(out_bow_x / out_bow_mag), static_cast<double>(out_bow_y / out_bow_mag),
                            static_cast<double>(h_pop), static_cast<double>(g_st.presolve_ab_horiz),
                            static_cast<double>(g_st.presolve_ab_dz), static_cast<double>(t_total),
                            static_cast<double>(t_eff), static_cast<double>(applied_jump_rate), orig_s1_alias);
                    logged_arc_line = true;
                } else if (is_ff_arc) {
                    LogLine("[FREEFORM_ARC] mode=%s band=%s pop=+%.2fm scale=%.2fx horiz=%.2fm->%.2fm dz=%.2fm->%.2fm T=%.2fs->%.2fs rate=%.2fx s1=0x%08X",
                            (g_st.target_rank_mode == 1u) ? "LT" : "RT", bstr,
                            static_cast<double>(h_pop), static_cast<double>(open_scale),
                            static_cast<double>(g_st.presolve_ab_horiz),
                            static_cast<double>(g_st.presolve_ab_horiz * open_scale),
                            static_cast<double>(g_st.presolve_ab_dz),
                            static_cast<double>(g_st.presolve_ab_dz + dz_lift),
                            static_cast<double>(t_total), static_cast<double>(t_eff),
                            static_cast<double>(applied_jump_rate), orig_s1_alias);
                    logged_arc_line = true;
                } else if (is_open && (std::fabs(open_scale - 1.0f) > 0.005f || std::fabs(dz_lift) > 0.01f || h_pop > 0.01f)) {
                    LogLine("[OPEN_IMPULSE] mode=%s band=%s scale=%.2fx horiz=%.2fm->%.2fm dz=%.2fm->%.2fm pop=+%.2fm T=%.2fs->%.2fs rate=%.2fx s1=0x%08X",
                            (g_st.target_rank_mode == 1u) ? "LT" : "RT", bstr,
                            static_cast<double>(open_scale), static_cast<double>(g_st.presolve_ab_horiz),
                            static_cast<double>(g_st.presolve_ab_horiz * open_scale),
                            static_cast<double>(g_st.presolve_ab_dz),
                            static_cast<double>(g_st.presolve_ab_dz + dz_lift),
                            static_cast<double>(h_pop), static_cast<double>(t_total),
                            static_cast<double>(t_eff), static_cast<double>(applied_jump_rate), orig_s1_alias);
                    logged_arc_line = true;
                } else if (h_pop > 0.01f) {
                    LogLine("[%s] pop=+%.2fm horiz=%.2fm dz=%.2fm T=%.2fs->%.2fs rate=%.2fx s1=0x%08X s2=0x%08X",
                            (g_st.target_rank_mode == 1u && g_st.presolve_ab_dz <= -0.90f) ? "LT_DROP_ARC" : "OBS_CLEAR_ARC",
                            static_cast<double>(h_pop), static_cast<double>(g_st.presolve_ab_horiz),
                            static_cast<double>(g_st.presolve_ab_dz), static_cast<double>(t_total),
                            static_cast<double>(t_eff), static_cast<double>(applied_jump_rate),
                            orig_s1_alias, orig_s2_alias);
                    logged_arc_line = true;
                }
            }
        }

        if (!logged_arc_line && g_cfg.log_actions != 0 && !is_lof_or_hay) {
            if (is_dive_s2) {
                LogLine("[DIVE_ARC] mode=%s horiz=%.2fm dz=%+.2fm d1=%.2fs d2=%.2fs T=%.2fs->%.2fs rate=%.2fx s1=0x%08X s2=0x%08X",
                        (g_st.target_rank_mode == 1u) ? "LT" : "RT",
                        static_cast<double>(g_st.presolve_ab_horiz),
                        static_cast<double>(g_st.presolve_ab_dz),
                        static_cast<double>(d_s1), static_cast<double>(d_s2),
                        static_cast<double>(t_total),
                        static_cast<double>(t_total / applied_jump_rate),
                        static_cast<double>(applied_jump_rate),
                        orig_s1_alias, orig_s2_alias);
            } else if (std::fabs(applied_jump_rate - 1.0f) > 0.005f) {
                LogLine("[JUMP_ARC] mode=%s horiz=%.2fm dz=%+.2fm T=%.2fs->%.2fs rate=%.2fx s1=0x%08X s2=0x%08X",
                        (g_st.target_rank_mode == 1u) ? "LT" : "RT",
                        static_cast<double>(g_st.presolve_ab_horiz),
                        static_cast<double>(g_st.presolve_ab_dz),
                        static_cast<double>(t_total),
                        static_cast<double>(t_total / applied_jump_rate),
                        static_cast<double>(applied_jump_rate),
                        orig_s1_alias, orig_s2_alias);
            }
        }
        return;
    }

    // v5.29 VAULT_STRETCH_ARC (was_valid == 5u):
    //   - Mode 1 (A -> B Dive-to-Vault): stretches #107/#97/#98 (flags=0) across 100% of T_AB -> #177 Stage-2 Over!
    //   - Mode 2 (B -> C Push-Off Carry): stretches #6610/#220+#221/#218 (flags=0) across 100% of T_BC with native
    //     SampleActionRoot spline lock (0.000m error, ZERO 0x010DDAFA jump pose, ZERO Havok tuck, silky grab handoff!).
    if (was_valid == 5u) {
        const uint8_t v_mode = g_st.presolve_vault_mode;
        const uint8_t v_style = (g_st.presolve_vault_style >= 1u && g_st.presolve_vault_style <= 3u)
                                    ? g_st.presolve_vault_style : 1u;
        const bool is_open_carry = (v_mode == 2u) && (g_st.presolve_open_untargeted != 0u);
        const float v_clear_pop = is_open_carry ? 0.0f : g_st.presolve_clear_pop_h;
        const float v_max_pop = g_st.presolve_max_pop_h;
        float v_bow_x = is_open_carry ? 0.0f : g_st.presolve_out_bow_x;
        float v_bow_y = is_open_carry ? 0.0f : g_st.presolve_out_bow_y;
        float v_bow_mag = std::sqrt(v_bow_x * v_bow_x + v_bow_y * v_bow_y);
        g_st.presolve_vault_mode = 0u;
        g_st.presolve_vault_style = 0u;
        g_st.presolve_clear_pop_h = 0.0f;
        g_st.presolve_max_pop_h = 9.0f;
        g_st.presolve_out_bow_x = 0.0f;
        g_st.presolve_out_bow_y = 0.0f;
        g_st.presolve_open_untargeted = 0u;
        if (v_mode != 1u && v_mode != 2u) return;

        FnGetArcStateForTest fn_get_arc_state = g_test_get_arc_state;
        FnFindActionForTest fn_find_action = ResolveFindActionFn();
        if (fn_get_arc_state == nullptr || fn_find_action == nullptr) {
            if (g_base == 0) return;
            if (fn_get_arc_state == nullptr) fn_get_arc_state = reinterpret_cast<FnGetArcStateForTest>(g_base + 0x08380D0u);
        }

        const uint32_t human_base = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x1C);
        if (human_base == 0) return;
        g_st.pPlayerHuman = human_base;
        void* arc_state_ptr = fn_get_arc_state(reinterpret_cast<void*>(static_cast<uintptr_t>(human_base) + 0x110u), nullptr);
        if (arc_state_ptr == nullptr) return;
        uint8_t* arc_state = static_cast<uint8_t*>(arc_state_ptr);

        const uint32_t orig_s1_alias = *reinterpret_cast<const uint32_t*>(arc_state + 0x1E8u);
        const uint32_t orig_s2_alias = *reinterpret_cast<const uint32_t*>(arc_state + 0x1ECu);
        const float d_s1 = *reinterpret_cast<const float*>(arc_state + 0x1D4u);
        const float d_s2 = *reinterpret_cast<const float*>(arc_state + 0x1D8u);
        if (orig_s1_alias == 0u || orig_s2_alias == 0u || g_st.presolve_s1_act == 0u || g_st.presolve_s2_act == 0u) return;
        const uint32_t ps1 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(g_st.presolve_s1_act) + 0x08u);
        const uint32_t ps2 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(g_st.presolve_s2_act) + 0x08u);
        if (ps1 != orig_s1_alias || ps2 != orig_s2_alias) return;
        if (!(d_s1 > 0.03f && d_s1 < 5.0f && d_s2 > 0.03f && d_s2 < 5.0f)) return;

        const float* s1_w_ptr = *reinterpret_cast<const float* const*>(frame_ebp - 0xB8u);
        const uint16_t s1_w_cnt = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(frame_ebp - 0xB2u) & 0x3FFFu);
        if (s1_w_cnt > kMaxArcBlendWeights || (s1_w_cnt > 0u && s1_w_ptr == nullptr)) return;

        float* w_ptr = *reinterpret_cast<float**>(arc_state + 0x1ACu);
        uint16_t* w_cnt_hdr = reinterpret_cast<uint16_t*>(arc_state + 0x1B2u);
        const uint16_t w_cnt = static_cast<uint16_t>(*w_cnt_hdr & 0x3FFFu);
        if (w_ptr == nullptr || w_cnt < 1u || w_cnt > kMaxArcBlendWeights) return;

        if (v_mode == 1u && g_st.vault_mirror_locked_f == 0u) {
            g_st.vault_mirror_f = (v_style == 2u || v_style == 3u)
                ? ResolveVaultMirrorSide(v_style, g_st.player_rotation.x, g_st.player_rotation.y, 0u)
                : 0u;
            g_st.vault_mirror_locked_f = (v_style == 2u || v_style == 3u) ? 1u : 0u;
        }
        const bool use_mir = (g_st.vault_mirror_f != 0u);
        uint32_t out_alias = (v_mode == 1u) ? GetVaultEntryAlias(v_style, false) : GetVaultExitAlias(v_style, false);
        void* host_act_ptr = FindVaultActionWithMirrorFallback(
            fn_find_action, reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp)),
            out_alias,
            (v_mode == 1u) ? GetVaultEntryAlias(v_style, use_mir) : GetVaultExitAlias(v_style, use_mir),
            &out_alias, &g_st.vault_mirror_f);
        if (host_act_ptr == nullptr) return;

        // Silky native cross-fade (flags=0, NeverUseAutomaticBlendIn=0) so foot/perch -> Dive & Over -> Carry never snap!
        ApplyHostAutoBlendFlag(host_act_ptr, false);

        const float t_orig = d_s1 + d_s2;
        const float tau_split = d_s1 / t_orig;
        // v5.56: ONE unified 3-tier air travel speed across JUMP_ARC & VAULT_CARRY_ARC (ROAM=1.00x, LT=1.04x, RT=1.12x).
        const uint8_t carry_mode = (g_st.v4_vault_entry_rt != 0u || g_st.target_rank_mode == 2u || g_st.active_layer == LAYER_CHASE)
                                       ? 2u
                                       : g_st.target_rank_mode;
        const float want_rate = ComputeNonTrickJumpArcRate(t_orig, g_st.presolve_ab_horiz, g_st.presolve_ab_dz, is_open_carry, 1.0f, false, carry_mode);
        float t_arc = (want_rate > 0.10f) ? (t_orig / want_rate) : t_orig;
        if (t_arc > t_orig) t_arc = t_orig;
        // v5.70 (Pass B): Relax compressed VAULT_CARRY_ARC exits (e.g. 3.34m in 0.371s = 9.15 m/s clipping
        // 567ms 0x8B2A017C at 63%!) cleanly down to ~6.00 m/s horizontal/upward travel speed (<= 1.05s)!
        const float v_up_dz = (g_st.presolve_ab_dz > 0.0f) ? g_st.presolve_ab_dz : 0.0f;
        const float v_mdist = std::sqrt(g_st.presolve_ab_horiz * g_st.presolve_ab_horiz + v_up_dz * v_up_dz);
        if (v_mdist > 1.50f && std::isfinite(v_mdist)) {
            const float t_spd_floor = std::min(1.05f, v_mdist / 6.00f);
            if (t_spd_floor > t_arc) t_arc = t_spd_floor;
        }
        if (t_arc < 0.22f) t_arc = std::min(t_orig, 0.22f);
        if (t_arc > 1.55f) t_arc = 1.55f;
        const float t_pushoff = 0.0f;
        float t_vis = t_arc * 0.95f;
        if (t_vis < 0.20f) t_vis = 0.20f;
        if (t_vis > 1.50f) t_vis = 1.50f;

        float h_pop = 0.0f;
        if (!is_open_carry && v_clear_pop > 0.01f) {
            h_pop = std::min(0.45f, v_clear_pop);
        }
        if (v_mode == 2u) {
            // Subtle far-lip shin/foot clearance on flat/downhill B->C Vault Carry only (exact 0.000m at launch & landing;
            // mild uphill steps dz > +0.05m already clear the lip -> 0.0f avoids floaty extra apex pop!).
            const float min_carry_pop = (g_st.presolve_ab_dz > 0.05f) ? 0.0f : (is_open_carry ? 0.12f : 0.15f);
            if (h_pop < min_carry_pop) h_pop = min_carry_pop;
        }
        if (v_max_pop < 8.0f && h_pop > v_max_pop) {
            h_pop = std::max(0.0f, v_max_pop);
        }

        if (s1_w_cnt == 0u) {
            g_st.arc_orig_s1_weights_view = {nullptr, 0x8000u, 0u};
        } else {
            std::memcpy(g_st.arc_orig_s1_weights_buf, s1_w_ptr, static_cast<size_t>(s1_w_cnt) * sizeof(float));
            g_st.arc_orig_s1_weights_view.ptr = g_st.arc_orig_s1_weights_buf;
            g_st.arc_orig_s1_weights_view.cap_flags = static_cast<uint16_t>(0x8000u | s1_w_cnt);
            g_st.arc_orig_s1_weights_view.count_flags = s1_w_cnt;
        }
        std::memcpy(g_st.arc_orig_s2_weights_buf, w_ptr, static_cast<size_t>(w_cnt) * sizeof(float));
        g_st.arc_orig_s2_weights_view.ptr = g_st.arc_orig_s2_weights_buf;
        g_st.arc_orig_s2_weights_view.cap_flags = static_cast<uint16_t>(0x8000u | w_cnt);
        g_st.arc_orig_s2_weights_view.count_flags = w_cnt;
        std::memcpy(g_st.arc_orig_s1_end_mat, arc_state + 0xA0u, 64);

        float dt0 = *reinterpret_cast<const float*>(frame_ebp - 0x14u);
        if (!std::isfinite(dt0) || dt0 < 0.0f) dt0 = 0.0f;
        if (dt0 > 0.05f) dt0 = 0.05f;
        *reinterpret_cast<float*>(frame_ebp - 0x14u) = dt0 * (t_orig / t_arc);

        float tau_0 = dt0 / t_arc;
        if (tau_0 < 0.0f) tau_0 = 0.0f;
        if (tau_0 > 1.0f) tau_0 = 1.0f;
        float u0 = (tau_split > 1e-4f) ? (tau_0 / tau_split) : 1.0f;
        if (u0 < 0.0f) u0 = 0.0f;
        if (u0 > 1.0f) u0 = 1.0f;

        g_st.arc_orig_res_x = *reinterpret_cast<const float*>(arc_state + 0xE0u);
        g_st.arc_orig_res_y = *reinterpret_cast<const float*>(arc_state + 0xE4u);
        g_st.arc_orig_res_z = *reinterpret_cast<const float*>(arc_state + 0xE8u);
        g_st.arc_out_bow_x = v_bow_x;
        g_st.arc_out_bow_y = v_bow_y;
        g_st.arc_pop_height = h_pop;
        const float f0_v = 4.0f * (1.0f - tau_0);
        if (v_bow_mag > 0.01f) {
            const float res_x0 = g_st.arc_orig_res_x + f0_v * v_bow_x;
            const float res_y0 = g_st.arc_orig_res_y + f0_v * v_bow_y;
            *reinterpret_cast<float*>(arc_state + 0xE0u) = res_x0;
            *reinterpret_cast<float*>(arc_state + 0xE4u) = res_y0;
            *reinterpret_cast<float*>(frame_ebp - 0x1D0u) = res_x0;
            *reinterpret_cast<float*>(frame_ebp - 0x1CCu) = res_y0;
        }
        if (h_pop > 0.01f) {
            const float res_z0 = g_st.arc_orig_res_z + f0_v * h_pop;
            *reinterpret_cast<float*>(arc_state + 0xE8u) = res_z0;
            *reinterpret_cast<float*>(frame_ebp - 0x1C8u) = res_z0;
        }

        g_st.arc_orig_s1_alias = orig_s1_alias;
        g_st.arc_orig_s1_act = g_st.presolve_s1_act;
        g_st.arc_orig_s2_act = g_st.presolve_s2_act;
        g_st.arc_flip_host_alias = out_alias;
        g_st.arc_is_vault_f = v_mode;
        g_st.arc_vault_style = v_style;
        g_st.arc_vault_orig_s2_alias = orig_s2_alias;
        g_st.arc_vault_grab_handoff_f = 0u;
        g_st.arc_open_flat = is_open_carry ? 1u : 0u;
        g_st.arc_orig_d_s1 = d_s1;
        g_st.arc_orig_d_s2 = d_s2;
        g_st.arc_total_dur = t_arc;
        g_st.arc_tau_split = tau_split;
        g_st.arc_pushoff_dur = t_pushoff;
        g_st.arc_target_vis_dur = t_vis;
        g_st.arc_wall_elapsed = dt0;
        // v6.17 (Pass 96A): When roof_lip Kong (ctx=2) already started 0x8E83C41E during Phase 1 (~94ms),
        // continue from elapsed progress instead of restarting 0x8E83C41E back to t=0.0s (fixes seq=66 double-play)!
        float carry_resume_t = 0.0f;
        if (v_mode == 2u && g_st.vault_from_roof_lip_f != 0u && g_st.vault_context_clip == 2u &&
            v_style == 1u && g_st.last_alias == out_alias) {
            const float cur_t = (action_comp != 0u) ? SafeGetCurrentTime(action_comp) : 0.0f;
            if (std::isfinite(cur_t) && cur_t > 0.005f) {
                carry_resume_t = std::min(0.14f, cur_t);
            } else if (g_st.vault_over_ticks > 0u) {
                carry_resume_t = std::min(0.14f, static_cast<float>(g_st.vault_over_ticks) * (1.0f / 60.0f));
            }
        }
        g_st.arc_s2_overflow_dt = carry_resume_t;
        g_st.arc_cur_sample_stage = 1;
        g_st.arc_cur_sample_u = u0;
        g_st.arc_state_cached = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arc_state));
        g_st.pending_frame0_flip_launch = 1;
        g_st.arc_wall_rebound_align = 0u;
        std::memset(g_st.arc_wall_facing_mat, 0, sizeof(g_st.arc_wall_facing_mat));

        *reinterpret_cast<uint32_t*>(arc_state + 0x1ECu) = out_alias;
        *reinterpret_cast<uint32_t*>(arc_state + 0x380u) = 0x80000000u;
        w_ptr[0] = 1.0f;
        *w_cnt_hdr = static_cast<uint16_t>((*w_cnt_hdr & ~0x3FFFu) | 1u);

        g_st.live_arc_active = 0;
        g_st.live_arc_launch_grace_ticks = 0;
        g_st.lt_drop_pop_active = 0;
        g_st.midair_dive_active = 0;
        if (v_mode == 1u) {
            g_st.vault_entry_anim_var = v_style;
            g_st.vault_entry_anim_tick = g_st.tick_counter;
            g_st.v4_vault_variant = v_style;
            g_st.v4_vault_entry_rt = 1u;
        } else {
            g_st.vault_entry_anim_var = 0u;
            g_st.vault_mirror_locked_f = 0u;
            g_st.on_vault_f = 0u;
        }
        g_st.on_ground_f = 0;
        g_st.on_nso_f = 0;
        g_st.on_air_f = 1;
        g_st.on_hang_f = 0;
        g_st.on_hang_wall_f = 0;
        g_st.on_hang_free_f = 0;
        g_st.player_wall_hang_latch = 0;
#ifndef ACR_TESTER_BUILD
        if (g_cfg.log_actions != 0) {
            if (v_mode == 1u) {
                LogLine("[VAULT_DIVE_ARC] style=%u s1=0x%08X orig_s2=0x%08X -> host=0x%08X | T=%.3fs->%.3fs t_vis=%.3fs horiz=%.2fm dz=%+.2fm",
                        static_cast<unsigned>(v_style), orig_s1_alias, orig_s2_alias, out_alias,
                        static_cast<double>(t_orig), static_cast<double>(t_arc), static_cast<double>(t_vis),
                        static_cast<double>(g_st.presolve_ab_horiz), static_cast<double>(g_st.presolve_ab_dz));
            } else {
                LogLine("[VAULT_CARRY_ARC] style=%u s1=0x%08X orig_s2=0x%08X -> host=0x%08X | T=%.3fs->%.3fs t_vis=%.3fs open=%u horiz=%.2fm dz=%+.2fm",
                        static_cast<unsigned>(v_style), orig_s1_alias, orig_s2_alias, out_alias,
                        static_cast<double>(t_orig), static_cast<double>(t_arc), static_cast<double>(t_vis),
                        is_open_carry ? 1u : 0u,
                        static_cast<double>(g_st.presolve_ab_horiz), static_cast<double>(g_st.presolve_ab_dz));
            }
        }
#endif
        return;
    }

    if (g_st.trick_intent_ticks == 0 || g_st.trick_used_this_air != 0 || g_st.trick_cooldown_ticks != 0) return;
    // v5.49 (Stage 1B-2): Clear any stale pre-flip air-vault timing window when a Layer-4 Flip owns this launch
    // (fresh mid-air RB taps pressed AFTER the flip launches still chain cleanly into Vaults!).
    g_st.v4_air_vault_timing_ticks = 0u;

    FnGetArcStateForTest fn_get_arc_state = g_test_get_arc_state;
    FnFindActionForTest fn_find_action = ResolveFindActionFn();
    if (fn_get_arc_state == nullptr || fn_find_action == nullptr) {
        if (g_base == 0) return;
        if (fn_get_arc_state == nullptr) fn_get_arc_state = reinterpret_cast<FnGetArcStateForTest>(g_base + 0x08380D0u);
    }

    const uint32_t human_base = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x1C);
    if (human_base == 0) return;
    g_st.pPlayerHuman = human_base;
    void* arc_state_ptr = fn_get_arc_state(reinterpret_cast<void*>(static_cast<uintptr_t>(human_base) + 0x110u), nullptr);
    if (arc_state_ptr == nullptr) return;
    uint8_t* arc_state = static_cast<uint8_t*>(arc_state_ptr);

    const bool allow_lof = true;  // v4.47: Unlock High LOF 0x0800 Stage 1/2 when Flip armed!
    const uint32_t orig_s1_alias = *reinterpret_cast<const uint32_t*>(arc_state + 0x1E8u);
    const uint32_t orig_s2_alias = *reinterpret_cast<const uint32_t*>(arc_state + 0x1ECu);
    const float d_s1 = *reinterpret_cast<const float*>(arc_state + 0x1D4u);
    const float d_s2 = *reinterpret_cast<const float*>(arc_state + 0x1D8u);

    auto LogFlipSkip = [&](const char* reason) {
        (void)reason;
        if (g_cfg.log_actions != 0) {
            LogLine("[FLIP_SKIP] trick=%u s1=0x%08X s2=0x%08X h=%.2fm dz=%.2fm d1=%.2f d2=%.2f reason=%s",
                    static_cast<unsigned>(g_st.v4_selected_trick), orig_s1_alias, orig_s2_alias,
                    static_cast<double>(g_st.presolve_ab_horiz), static_cast<double>(g_st.presolve_ab_dz),
                    static_cast<double>(d_s1), static_cast<double>(d_s2), reason);
        }
    };
    if (!IsArcStage1FlipCandidateAlias(orig_s1_alias, allow_lof)) { LogFlipSkip("s1_alias"); return; }
    if (!IsArcStage2FlipCandidateAlias(orig_s2_alias, g_st.presolve_ab_horiz, allow_lof)) { LogFlipSkip("s2_alias_or_minh"); return; }
    if (g_st.presolve_s1_act == 0 || g_st.presolve_s2_act == 0) { LogFlipSkip("presolve_null"); return; }
    const uint32_t presolve_s1_alias = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(g_st.presolve_s1_act) + 0x08u);
    const uint32_t presolve_s2_alias = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(g_st.presolve_s2_act) + 0x08u);
    if (presolve_s1_alias != orig_s1_alias || presolve_s2_alias != orig_s2_alias) { LogFlipSkip("presolve_mismatch"); return; }
    if (!(d_s1 > 0.04f && d_s1 < 5.0f && d_s2 > 0.05f && d_s2 < 5.0f)) { LogFlipSkip("dur_bounds"); return; }

    const float* s1_w_ptr = *reinterpret_cast<const float* const*>(frame_ebp - 0xB8u);
    const uint16_t s1_w_cnt = static_cast<uint16_t>(*reinterpret_cast<const uint16_t*>(frame_ebp - 0xB2u) & 0x3FFFu);
    if (s1_w_cnt > kMaxArcBlendWeights || (s1_w_cnt > 0u && s1_w_ptr == nullptr)) return;

    float* w_ptr = *reinterpret_cast<float**>(arc_state + 0x1ACu);
    uint16_t* w_cnt_hdr = reinterpret_cast<uint16_t*>(arc_state + 0x1B2u);
    const uint16_t w_cnt = static_cast<uint16_t>(*w_cnt_hdr & 0x3FFFu);
    if (w_ptr == nullptr || w_cnt < 1u || w_cnt > kMaxArcBlendWeights) return;

    const bool is_wall_rebound_s1 = IsWallReboundArcStage1Alias(orig_s1_alias);
    const bool is_lof_arc = (orig_s1_alias == 0x23A949B7u || orig_s1_alias == 0x23A949B1u || orig_s2_alias == 0x23A949B2u);
    const bool is_haybale_arc = is_lof_arc || (g_st.haybale_arc_latch_ticks > 0);
    if (is_haybale_arc) g_st.haybale_arc_latch_ticks = 0;

    const bool target_fresh = (g_st.tick_counter >= g_st.last_target_tick) &&
                              ((g_st.tick_counter - g_st.last_target_tick) <= 24u);
    const bool has_real_lock = target_fresh && (g_st.has_locked_target != 0);
    const float open_min_horiz = is_wall_rebound_s1 ? g_cfg.wall_open_min_horiz : 6.80f;
    // v4.47: NEVER treat a committed 0x0800 Haybale / LOF arc as open_untargeted (zero horiz shrink -> dead-center haycart entry!)
    const bool is_open_untargeted = !is_haybale_arc && !has_real_lock &&
                                    (g_st.presolve_ab_horiz >= open_min_horiz) &&
                                    (g_st.presolve_ab_dz <= -2.70f && g_st.presolve_ab_dz >= -12.0f);
    uint8_t open_tier = (g_st.trick_launch_tier != 0u) ? g_st.trick_launch_tier : 2u;
    if (is_wall_rebound_s1 && open_tier < 2u) open_tier = 2u;

    const uint32_t out_alias = ResolveTrickHostAlias(g_st.v4_selected_trick, orig_s2_alias);
    if (out_alias == orig_s2_alias) return;

    void* host_act_ptr = SafeFindAction(action_comp, out_alias, fn_find_action);
    if (host_act_ptr == nullptr) {
        if (g_cfg.log_actions != 0) LogLine("[TRICK] host alias 0x%08X not in ActionComp (skip)", out_alias);
        return;
    }
    // v6.18 (Pass 96L): Unlock smooth 0.15s eased AROLLBROLL cross-fade on ALL Naoe Flips
    // (upright Frame-0 poses 13363/13370/294 blend cleanly from Vault/Swing/Jump/Wall/Eagle with zero squash!)
    ApplyHostAutoBlendFlag(host_act_ptr, false);

    const float t_orig = d_s1 + d_s2;
    const float tau_split = d_s1 / t_orig;
    float h_pop = 0.0f;
    float t_arc = t_orig;
    float t_pushoff = 0.0f;  // 0.0f for normal flips (blended Frame-0); >0 on LOF for native Eagle/Hang/Bar spring-off!
    float t_vis = t_orig;
    float horiz_scale = 1.0f;

    // Layer 4 Flips (LB+X/Y/B or Quick-Flip LB tap)
    const bool is_high_lof_pose_arc = (orig_s2_alias == 0x23A949B2u);
    uint8_t lof_flip_mode = 0u;
    if (is_lof_arc || is_haybale_arc) {
        // v6.18 (Pass 96L): 3-Beat Height-Tiered Leap of Faith Flow (exact 0x0800 trajectory: h_pop=0, t_arc=t_orig):
        //   Beat 1 (t_pushoff): Native Eagle Takeoff (0x23A949B7/B1 ~0.24s) or Hang/Bar spring-off (~0.16s) before Flip!
        //   Beat 2 & 3:
        //     - Tier 2 Big Heights (|dz| >= 10m & t_arc >= 1.50s): Flip spans first ~half of drop, then smoothly
        //       unfolds over 0.35s eased AROLLBROLL into 0x23A949B2 open-arms eagle dive -> 0x23A949B5 deep swan-dive!
        //     - Tier 1 Medium Haycarts (|dz| < 10m or t_arc < 1.50s): Smooth Flip straight into crouch/tuck hay entry!
        h_pop = 0.0f;
        t_arc = t_orig;
        const float drop_abs = std::fabs(g_st.presolve_ab_dz);
        if (orig_s1_alias == 0x23A949B7u || orig_s1_alias == 0x23A949B1u) {
            if (t_arc >= 1.15f) t_pushoff = std::clamp(d_s1 * 0.85f, 0.14f, 0.26f);
        }
        const float rem_after_push = std::max(0.50f, t_arc - t_pushoff);
        if (is_high_lof_pose_arc && drop_abs >= 10.0f && t_arc >= 1.50f) {
            t_vis = std::clamp(rem_after_push * 0.50f, 0.82f, 1.12f);
            lof_flip_mode = 1u;
        } else {
            t_vis = std::clamp(rem_after_push * 0.92f, 0.68f, 1.45f);
        }
    } else {
        h_pop = ComputeFlipShortArcPopHeight(g_st.presolve_ab_horiz, g_st.presolve_ab_dz, is_open_untargeted, open_tier);
        t_arc = ComputeFlipScaledDuration(t_orig, h_pop, is_open_untargeted, open_tier);
        if (is_open_untargeted) {
            // v5.64: Route Open Flips through EvalControlParabola (kills legacy 7.50m / 1.133s slow-mo & tail freeze!)
            if (open_tier == 1u) {
                horiz_scale = g_cfg.standing_flip_horiz_scale;
                t_arc = std::min(t_orig, std::max(0.76f, g_cfg.standing_flip_vis_sec));
                t_vis = std::min(t_arc * 0.94f, g_cfg.standing_flip_vis_sec);
            } else {
                const uint8_t flip_band = g_st.live_cam_band;
                const float flip_pitch = (flip_band == 2u) ? 20.0f : ((flip_band == 0u) ? -22.0f : 0.0f);
                const ControlParabola cp_flip = EvalControlParabola(open_tier >= 3u, flip_pitch);
                const float raw_h = (g_st.presolve_ab_horiz > 0.50f) ? g_st.presolve_ab_horiz : 7.50f;
                const float target_d = std::clamp(cp_flip.dist, 2.40f, 5.40f);
                horiz_scale = std::clamp(target_d / raw_h, 0.38f, 0.95f);
                t_arc = std::clamp(t_orig * std::sqrt(horiz_scale), 0.76f, 0.92f);
                t_vis = std::min(t_arc * 0.95f, 0.85f);
            }
        } else {
            // v5.64: Keep targeted flips athletic (<= 0.65m pop, <= 1.35x air-time stretch — zero floaty 2.36x pogo!)
            if (h_pop > 0.65f) h_pop = 0.65f;
            const float max_t_targeted = std::max(t_orig * 1.35f, 0.66f);
            if (t_arc > max_t_targeted) t_arc = max_t_targeted;
            t_vis = t_arc * 0.95f;
            if (t_vis < 0.64f) t_vis = 0.64f;
            if (t_vis > 2.40f) t_vis = 2.40f;
        }
    }

    // v4.64 B2 + v6.17 (Pass 96H): Pre-launch ceiling/beam headroom auto-tuck & physical Havok ceiling probe!
    const float trick_clear_pop = g_st.presolve_clear_pop_h;
    const float trick_max_pop = g_st.presolve_max_pop_h;
    const float trick_bow_x = is_open_untargeted ? 0.0f : g_st.presolve_out_bow_x;
    const float trick_bow_y = is_open_untargeted ? 0.0f : g_st.presolve_out_bow_y;
    const float trick_bow_mag = std::sqrt(trick_bow_x * trick_bow_x + trick_bow_y * trick_bow_y);
    g_st.presolve_clear_pop_h = 0.0f;
    g_st.presolve_max_pop_h = 9.0f;
    g_st.presolve_out_bow_x = 0.0f;
    g_st.presolve_out_bow_y = 0.0f;

    if (!is_lof_arc && !is_haybale_arc && !is_open_untargeted && trick_clear_pop > h_pop + 0.01f) {
        h_pop = std::min(0.75f, trick_clear_pop);
        t_arc = ComputeFlipScaledDuration(t_orig, h_pop, false, open_tier);
    }
    if (trick_max_pop < 8.0f && h_pop > trick_max_pop) {
        [[maybe_unused]] const float orig_pop = h_pop;
        h_pop = std::max(0.0f, trick_max_pop);
        if (!is_lof_arc && !is_haybale_arc) {
            t_arc = ComputeFlipScaledDuration(t_orig, h_pop, is_open_untargeted, open_tier);
        }
        if (g_cfg.log_actions != 0) {
            LogLine("[B2_HEADROOM_TUCK] FLIP pop=%.2fm->%.2fm cap=%.2fm",
                    static_cast<double>(orig_pop), static_cast<double>(h_pop), static_cast<double>(trick_max_pop));
        }
    }
    if (!is_lof_arc && !is_haybale_arc) {
        FnSweepCapsuleClearance fn_ceil = ResolveSweepCapsuleClearance();
        if (fn_ceil != nullptr) {
            void* ceil_human = (g_base != 0)
                ? (ValidatePlayerHumanPtr(human_base) ? reinterpret_cast<void*>(static_cast<uintptr_t>(human_base)) : nullptr)
                : reinterpret_cast<void*>(static_cast<uintptr_t>(human_base));
            Vec4 ceil_pos = g_st.player_coords;
            if (g_base != 0 && IsSafeReadablePtr(g_st.pEntity, 0x50u)) {
                ceil_pos = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(g_st.pEntity) + 0x40u);
            }
            float cfx = g_st.direction_input.x, cfy = g_st.direction_input.y;
            if (cfx * cfx + cfy * cfy <= 1e-4f) { cfx = g_st.cam_forward.x; cfy = g_st.cam_forward.y; }
            if (cfx * cfx + cfy * cfy <= 1e-4f) { cfx = g_st.player_rotation.x; cfy = g_st.player_rotation.y; }
            float hit_z = 99.0f;
            const float ceil_cap = ProbeFlipOverheadCeilingCap(fn_ceil, ceil_human, ceil_pos, cfx, cfy, &hit_z);
            if (ceil_cap < h_pop - 0.01f) {
                [[maybe_unused]] const float orig_pop = h_pop;
                h_pop = std::max(0.0f, ceil_cap);
                if (is_open_untargeted && ceil_cap < 0.25f) {
                    horiz_scale = std::min(1.05f, horiz_scale * 1.18f);  // Go OUT under ceiling, not UP into it!
                }
                t_arc = ComputeFlipScaledDuration(t_orig, h_pop, is_open_untargeted, open_tier);
                if (is_open_untargeted) {
                    t_arc = std::clamp(t_arc, 0.72f, 0.90f);
                    t_vis = std::min(t_arc * 0.95f, 0.85f);
                } else {
                    t_vis = std::clamp(t_arc * 0.95f, 0.60f, 2.40f);
                }
                if (g_cfg.log_actions != 0) {
                    LogLine("[FLIP_CEIL_OUT] hit_z=%+.2fm pop=%.2fm->%.2fm hscale=%.2f",
                            static_cast<double>(hit_z - ceil_pos.z),
                            static_cast<double>(orig_pop), static_cast<double>(h_pop), static_cast<double>(horiz_scale));
                }
            }
        }
    }

    // v6.22 (Pass 96P): Normal Bar-Swing -> Flip -> Landing Release Blend (0 new hooks!).
    // Reuses Pass 96M's 0.000m Beat-1 -> Beat-2 direct hot-swap so Bar-Swing flips (0x0292655B) play a crisp
    // 90..130ms bar-release window first, then cross-fade smoothly (0.15s eased AROLLBROLL) into the Flip over the arc!
    if (!is_lof_arc && !is_haybale_arc && orig_s1_alias == 0x0292655Bu && t_arc >= 0.68f) {
        t_pushoff = std::clamp(d_s1 * 0.48f, 0.09f, 0.13f);
        const float swing_rem = std::max(0.50f, t_arc - t_pushoff);
        t_vis = is_open_untargeted ? std::clamp(swing_rem * 0.94f, 0.54f, 0.80f)
                                   : std::clamp(swing_rem * 0.94f, 0.54f, 1.80f);
    }

    // Save vanilla Stage 1 & Stage 2 trajectory weights & end matrix for exact root sampling
    if (s1_w_cnt == 0u) {
        g_st.arc_orig_s1_weights_view = {nullptr, 0x8000u, 0u};
    } else {
        std::memcpy(g_st.arc_orig_s1_weights_buf, s1_w_ptr, static_cast<size_t>(s1_w_cnt) * sizeof(float));
        g_st.arc_orig_s1_weights_view.ptr = g_st.arc_orig_s1_weights_buf;
        g_st.arc_orig_s1_weights_view.cap_flags = static_cast<uint16_t>(0x8000u | s1_w_cnt);
        g_st.arc_orig_s1_weights_view.count_flags = s1_w_cnt;
    }
    std::memcpy(g_st.arc_orig_s2_weights_buf, w_ptr, static_cast<size_t>(w_cnt) * sizeof(float));
    g_st.arc_orig_s2_weights_view.ptr = g_st.arc_orig_s2_weights_buf;
    g_st.arc_orig_s2_weights_view.cap_flags = static_cast<uint16_t>(0x8000u | w_cnt);
    g_st.arc_orig_s2_weights_view.count_flags = w_cnt;
    std::memcpy(g_st.arc_orig_s1_end_mat, arc_state + 0xA0u, 64);

    float dt0 = *reinterpret_cast<const float*>(frame_ebp - 0x14u);
    if (!std::isfinite(dt0) || dt0 < 0.0f) dt0 = 0.0f;
    if (dt0 > 0.05f) dt0 = 0.05f;
    *reinterpret_cast<float*>(frame_ebp - 0x14u) = dt0 * (t_orig / t_arc);

    float tau_0 = dt0 / t_arc;
    if (tau_0 < 0.0f) tau_0 = 0.0f;
    if (tau_0 > 1.0f) tau_0 = 1.0f;
    float u0 = (tau_split > 1e-4f) ? (tau_0 / tau_split) : 1.0f;
    if (u0 < 0.0f) u0 = 0.0f;
    if (u0 > 1.0f) u0 = 1.0f;

    if (is_open_untargeted && horiz_scale >= 0.0f && horiz_scale < 0.999f) {
        const float k = horiz_scale - 1.0f;
        *reinterpret_cast<float*>(arc_state + 0xE0u) += k * g_st.presolve_ab_dx;
        *reinterpret_cast<float*>(arc_state + 0xE4u) += k * g_st.presolve_ab_dy;
        *reinterpret_cast<float*>(frame_ebp - 0x1D0u) += k * g_st.presolve_ab_dx;
        *reinterpret_cast<float*>(frame_ebp - 0x1CCu) += k * g_st.presolve_ab_dy;
    }
    g_st.arc_orig_res_x = *reinterpret_cast<const float*>(arc_state + 0xE0u);
    g_st.arc_orig_res_y = *reinterpret_cast<const float*>(arc_state + 0xE4u);
    g_st.arc_orig_res_z = *reinterpret_cast<const float*>(arc_state + 0xE8u);
    g_st.arc_out_bow_x = trick_bow_x;
    g_st.arc_out_bow_y = trick_bow_y;
    g_st.arc_pop_height = h_pop;
    const float f0_trick = 4.0f * (1.0f - tau_0);
    if (trick_bow_mag > 0.01f) {
        const float res_x0 = g_st.arc_orig_res_x + f0_trick * trick_bow_x;
        const float res_y0 = g_st.arc_orig_res_y + f0_trick * trick_bow_y;
        *reinterpret_cast<float*>(arc_state + 0xE0u) = res_x0;
        *reinterpret_cast<float*>(arc_state + 0xE4u) = res_y0;
        *reinterpret_cast<float*>(frame_ebp - 0x1D0u) = res_x0;
        *reinterpret_cast<float*>(frame_ebp - 0x1CCu) = res_y0;
    }
    const float res_z0 = g_st.arc_orig_res_z + f0_trick * h_pop;
    *reinterpret_cast<float*>(arc_state + 0xE8u) = res_z0;
    *reinterpret_cast<float*>(frame_ebp - 0x1C8u) = res_z0;

    g_st.arc_orig_s1_alias = orig_s1_alias;
    g_st.arc_orig_s1_act = g_st.presolve_s1_act;
    g_st.arc_orig_s2_act = g_st.presolve_s2_act;
    g_st.arc_flip_host_alias = out_alias;
    g_st.arc_is_lof_flip_f = lof_flip_mode;
    g_st.arc_lof_handoff_done_f = 0u;
    g_st.arc_lof_flip_dur = t_vis;
    g_st.arc_lof_flip_start_w = t_pushoff;
    g_st.arc_open_flat = is_open_untargeted ? 1u : 0u;
    g_st.arc_orig_d_s1 = d_s1;
    g_st.arc_orig_d_s2 = d_s2;
    g_st.arc_total_dur = t_arc;
    g_st.arc_tau_split = tau_split;
    g_st.arc_pushoff_dur = t_pushoff;
    g_st.arc_target_vis_dur = t_vis;
    g_st.arc_wall_elapsed = dt0;
    g_st.arc_s2_overflow_dt = 0.0f;
    g_st.arc_cur_sample_stage = 1;
    g_st.arc_cur_sample_u = u0;
    g_st.arc_state_cached = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arc_state));
    g_st.arc_spline_bit4_seen = 0;
    g_st.pending_frame0_flip_launch = (t_pushoff > 0.01f) ? 0u : 1u;

    g_st.arc_wall_rebound_align = 0u;
    std::memset(g_st.arc_wall_facing_mat, 0, sizeof(g_st.arc_wall_facing_mat));
    // v4.47 Flip-to-Wall 180 Snap-Off Fix:
    //   - Require presolve_ab_horiz >= 1.40m so tight/vertical wall climbs never rotate Ezio 180 deg away from the wall!
    //   - Never overwrite mover facing on targeted wall/surface catches (0x011E555B/C) so chest-to-wall arrival stays native!
    const bool s2_is_wall_surface_catch = (orig_s2_alias == 0x011E555Bu || orig_s2_alias == 0x011E555Cu);
    if (is_wall_rebound_s1 && g_cfg.align_wall_rebound_facing != 0 && g_st.presolve_ab_horiz >= 1.40f) {
        bool has_target_plat = false;
        const uint32_t* p_plat = *reinterpret_cast<const uint32_t* const*>(frame_ebp - 0x1E4u);
        if (p_plat != nullptr) {
            const int32_t h_sign = *reinterpret_cast<const int32_t*>(p_plat + 2);
            const uint32_t plat_ent = p_plat[0] & static_cast<uint32_t>(h_sign >> 31);
            has_target_plat = (plat_ent != 0u);
        }
        const bool is_moving_plat = (arc_state[0x21Cu] != 0u);
        if (!has_target_plat && BuildWorldFacingMatrixFromDeltaXY(g_st.presolve_ab_dx, g_st.presolve_ab_dy, g_st.arc_wall_facing_mat)) {
            std::memcpy(arc_state + 0x60u, g_st.arc_wall_facing_mat, 48);
            std::memcpy(arc_state + 0x100u, g_st.arc_wall_facing_mat, 64);
            arc_state[0x21Bu] = 1u;
            arc_state[0x21Cu] = 0u;
            g_st.arc_wall_rebound_align = 1u;
        } else if (has_target_plat && !is_moving_plat && !s2_is_wall_surface_catch &&
                   BuildWorldFacingMatrixFromDeltaXY(g_st.presolve_ab_dx, g_st.presolve_ab_dy, g_st.arc_wall_facing_mat)) {
            std::memcpy(arc_state + 0x60u, g_st.arc_wall_facing_mat, 48);
            g_st.arc_wall_rebound_align = 2u;
        }
    }

    *reinterpret_cast<uint32_t*>(arc_state + 0x1ECu) = out_alias;
    *reinterpret_cast<uint32_t*>(arc_state + 0x380u) = 0x80000000u;
    w_ptr[0] = 1.0f;
    *w_cnt_hdr = static_cast<uint16_t>((*w_cnt_hdr & ~0x3FFFu) | 1u);

    g_st.live_arc_active = 0;
    g_st.live_arc_launch_grace_ticks = 0;
    g_st.midair_flip_req_ticks = 0;
    g_st.midair_flip_kind = TRICK_NONE;
    g_st.trick_intent_ticks = 0;
    g_st.trick_takeoff_ticks = 0;
    g_st.trick_jump_started = 0;
    g_st.trick_rt_primed = 0;
    g_st.trick_launch_tier = 0;
    g_st.force_untargeted_flat_flip_f = 0;
    g_st.wall_trick_pending = 0;
    g_st.wall_eject_hold_ticks = 0;
    g_st.trick_used_this_air = 1;
    g_st.trick_air_lock_ticks = 90;
    g_st.trick_cooldown_ticks = 6;  // v4.47: tightened 18 -> 6 for snappy consecutive chains
    g_st.on_ground_f = 0;
    g_st.on_nso_f = 0;
    g_st.on_air_f = 1;
    g_st.on_hang_f = 0;
    g_st.on_hang_wall_f = 0;
    g_st.on_hang_free_f = 0;
    g_st.player_wall_hang_latch = 0;

    if (g_cfg.log_actions != 0) {
        LogLine("[FLIP_ARC] trick=%u s2:0x%08X->0x%08X | T=%.3fs->%.3fs t_vis=%.3fs pop=+%.2fm open=%u hay=%u horiz=%.2fm dz=%.2fm",
                static_cast<unsigned>(g_st.v4_selected_trick), orig_s2_alias, out_alias,
                static_cast<double>(t_orig), static_cast<double>(t_arc), static_cast<double>(t_vis),
                static_cast<double>(h_pop), is_open_untargeted ? 1u : 0u, is_haybale_arc ? 1u : 0u,
                static_cast<double>(g_st.presolve_ab_horiz), static_cast<double>(g_st.presolve_ab_dz));
    }
    if (g_cfg.log_sequence_trace != 0) {
        char det[128];
        std::snprintf(det, sizeof(det), "flip=%u T=%.2f->%.2f vis=%.2f pop=%.2f open=%u h=%.2f dz=%.2f",
                      static_cast<unsigned>(g_st.v4_selected_trick),
                      static_cast<double>(t_orig), static_cast<double>(t_arc), static_cast<double>(t_vis),
                      static_cast<double>(h_pop), is_open_untargeted ? 1u : 0u,
                      static_cast<double>(g_st.presolve_ab_horiz), static_cast<double>(g_st.presolve_ab_dz));
        EmitSequenceTraceEvent("FLIP_ARC", out_alias, 0x0BBD81Bu, g_st.census_solve_seq, 1, det);
    }
}

static void ApplyFlipPlayRateAndSeek(
    uint32_t action_comp,
    uint32_t host_alias,
    float overflow_dt,
    float* out_raw_dur,
    float* out_seek_raw,
    float* out_rate
) {
    FnGetChannelFloat fn_get_total_dur = g_test_get_total_dur;
    if (fn_get_total_dur == nullptr && g_base != 0) {
        fn_get_total_dur = reinterpret_cast<FnGetChannelFloat>(g_base + 0x0181500u);
    }
    if (!EnsureActionCompReadyOrEvict(action_comp) || ResolveSetLayerPlayRateFn() == nullptr) {
        if (out_raw_dur) *out_raw_dur = 0.0f;
        if (out_seek_raw) *out_seek_raw = 0.0f;
        if (out_rate) *out_rate = 1.0f;
        return;
    }

    void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
    float raw_dur = 0.0f;
    float seek_raw = 0.0f;
    float rate = 1.0f;
    if (g_st.arc_is_vault_f != 0u) {
        // v5.73/v6.06: Single-owner vault clip durations & unified 0.95x athletic tempo (RT == LT!)
        const uint8_t vs = (g_st.arc_vault_style >= 1u && g_st.arc_vault_style <= 3u) ? g_st.arc_vault_style : 1u;
        raw_dur = (g_st.arc_is_vault_f == 1u) ? GetVaultEntryDurSec(vs) : GetVaultExitDurSec(vs);
        seek_raw = 0.0f;
        const float v_cap = GetVaultPlayRate();
        const float v_floor = std::min(v_cap, 0.85f);
        rate = (g_st.arc_target_vis_dur > 0.05f) ? (raw_dur / g_st.arc_target_vis_dur) : v_cap;
        if (rate > v_cap) rate = v_cap;
        if (rate < v_floor) rate = v_floor;
    } else {
        raw_dur = (fn_get_total_dur != nullptr) ? fn_get_total_dur(comp_ptr, nullptr, 0) : 0.0f;
        if (!(raw_dur > 0.05f && raw_dur < 10.0f)) {
            raw_dur = (host_alias == ALIAS_HOST_F1_27) ? 0.833333f : 0.866667f;
        }
        if (g_cfg.flip_entry_seek_sec > 0.0f) {
            seek_raw = g_cfg.flip_entry_seek_sec * (raw_dur / 0.866667f);
            if (seek_raw < 0.0f) seek_raw = 0.0f;
            if (seek_raw > 0.25f * raw_dur) seek_raw = 0.25f * raw_dur;
        }
        const float rem_raw = (raw_dur - seek_raw > 0.05f) ? (raw_dur - seek_raw) : 0.05f;
        rate = rem_raw / g_st.arc_target_vis_dur;
        // v6.17 (Pass 96H-3): Unified readable athletic pace across all 3 Naoe flips (#96 0.867s, #95 0.867s, #27 0.833s):
        // FlipMaxPlayRate = 1.15x cap, 0.95x normal floor (0.55x long drop floor) — crisp without fast-forward blur!
        const float max_flip_rate = (g_cfg.flip_max_play_rate >= 0.70f && g_cfg.flip_max_play_rate <= 2.60f)
                                        ? g_cfg.flip_max_play_rate
                                        : 1.15f;
        const float min_flip_rate = (g_st.arc_is_lof_flip_f != 0u) ? 0.72f
                                  : ((g_st.arc_target_vis_dur > 1.35f) ? 0.55f : std::min(max_flip_rate, 0.95f));
        if (rate < min_flip_rate) rate = min_flip_rate;
        if (rate > max_flip_rate) rate = max_flip_rate;
    }

    if (SafeSetLayerPlayRate(action_comp, rate)) {
        g_st.flip_playrate_active = 1;
        float start_t = seek_raw + overflow_dt * rate;
        if (start_t < 0.0f) start_t = 0.0f;
        if (raw_dur > 0.04f && start_t > raw_dur - 0.02f) start_t = raw_dur - 0.02f;
        SafeSetCurrentTime(action_comp, start_t);
        if (g_st.arc_is_vault_f == 0u) {
            g_st.flip_clip_raw_dur = raw_dur;
            g_st.flip_clip_start_t = start_t;
            g_st.flip_clip_rate = rate;
            g_st.arc_lof_flip_dur = (rate > 0.05f) ? ((raw_dur - seek_raw) / rate) : 0.80f;
        }
    }
    if (out_raw_dur) *out_raw_dur = raw_dur;
    if (out_seek_raw) *out_seek_raw = seek_raw;
    if (out_rate) *out_rate = rate;
}

extern "C" void __cdecl LaunchArcFlipFrame0Helper(uint32_t human_edi, uint32_t action_comp_esi, uint8_t* frame_ebp) {
    const uint8_t was_pending = g_st.pending_frame0_flip_launch;
    g_st.pending_frame0_flip_launch = 0;
    if (was_pending == 0 || g_cfg.enabled == 0 || action_comp_esi == 0 || g_st.pEntity == 0) return;
    const uint32_t owner_ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(action_comp_esi) + 0x08u);
    if (owner_ent != g_st.pEntity || g_st.arc_flip_host_alias == 0 || g_st.arc_state_cached == 0 ||
        !(g_st.arc_target_vis_dur > 0.05f)) {
        return;
    }

    if (g_st.arc_wall_rebound_align != 0 && frame_ebp != nullptr && IsLivePlayerHumanValid(human_edi)) {
        std::memcpy(frame_ebp - 0x380u, g_st.arc_wall_facing_mat, 48);
        FnGetPhysMover fn_get_phys_mover = g_test_get_phys_mover;
        FnSetMoverMat fn_set_mover_mat = g_test_set_mover_mat;
        FnFlushMover fn_flush_mover = g_test_flush_mover;
        if (fn_get_phys_mover == nullptr && g_base != 0) fn_get_phys_mover = reinterpret_cast<FnGetPhysMover>(g_base + 0x01BEDA0u);
        if (fn_set_mover_mat == nullptr && g_base != 0) fn_set_mover_mat = reinterpret_cast<FnSetMoverMat>(g_base + 0x019C040u);
        if (fn_flush_mover == nullptr && g_base != 0) fn_flush_mover = reinterpret_cast<FnFlushMover>(g_base + 0x019C0C0u);
        const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_edi) + 0x108u);
        if (p108 != 0 && fn_get_phys_mover && fn_set_mover_mat && fn_flush_mover) {
            void* mover = fn_get_phys_mover(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
            if (mover != nullptr) {
                fn_set_mover_mat(mover, nullptr, frame_ebp - 0x380u);
                fn_flush_mover(mover, nullptr, 0);
            }
        }
    }

    float tau_0 = (g_st.arc_total_dur > 1e-4f) ? (g_st.arc_wall_elapsed / g_st.arc_total_dur) : 0.0f;
    if (tau_0 < 0.0f) tau_0 = 0.0f;
    if (tau_0 > 1.0f) tau_0 = 1.0f;
    SetArcEndMatrixMode(reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(g_st.arc_state_cached)), tau_0);

    FnSubmitAction fn_submit_action = g_test_submit_action;
    FnResetWeights fn_reset_weights = g_test_reset_weights;
    FnSetWeight fn_set_weight = g_test_set_weight;
    if (fn_submit_action == nullptr && g_base != 0) fn_submit_action = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
    if (fn_reset_weights == nullptr && g_base != 0) fn_reset_weights = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
    if (fn_set_weight == nullptr && g_base != 0) fn_set_weight = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
    if (fn_submit_action == nullptr) return;

    void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp_esi));
    const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
    const int submit_flags = (g_st.arc_is_vault_f != 0u) ? 0 : g_cfg.frame0_flip_cut_flags;
    fn_submit_action(comp_ptr, nullptr, g_st.arc_flip_host_alias, submit_flags, 0, ch_mask);
    if (EnsureActionCompReadyOrEvict(action_comp_esi)) {
        if (fn_reset_weights != nullptr) fn_reset_weights(comp_ptr, nullptr, 0);
        if (fn_set_weight != nullptr) fn_set_weight(comp_ptr, nullptr, 0, 1.0f, 0);
    }

    float raw_dur = 0.0f, seek_raw = 0.0f, rate = 1.0f;
    const float init_elapsed = (g_st.arc_is_vault_f == 2u && g_st.arc_s2_overflow_dt > 0.005f)
                                   ? g_st.arc_s2_overflow_dt : 0.0f;
    ApplyFlipPlayRateAndSeek(action_comp_esi, g_st.arc_flip_host_alias, init_elapsed, &raw_dur, &seek_raw, &rate);
}

extern "C" void __cdecl ApplyArcFlipStage2DurationHelper(uint32_t human_in_air_esi, uint8_t* frame_ebp) {
    if (g_cfg.enabled == 0 || human_in_air_esi == 0 || frame_ebp == nullptr || g_st.pEntity == 0) return;
    const uint32_t action_comp = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x24);
    if (action_comp == 0) return;
    const uint32_t owner_ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(action_comp) + 0x08u);
    if (owner_ent != g_st.pEntity) return;
    const uint32_t arc_state = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x10u);
    if (arc_state == 0) return;
    const uint32_t s2_alias = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(arc_state) + 0x1ECu);

    // v5.02 ([A-09]): Non-trick jump arc Stage-1 -> Stage-2 handoff: re-apply active JumpArcPlayRate after SubmitAction(s2_alias)!
    if (g_st.arc_flip_host_alias == 0) {
        if (g_st.live_arc_active != 0 && g_st.live_arc_rate_active != 0 &&
            std::fabs(g_st.live_arc_play_rate - 1.0f) > 0.005f && s2_alias == g_st.live_arc_s2_alias) {
            SafeSetLayerPlayRate(action_comp, g_st.live_arc_play_rate);
        }
        return;
    }

    if (!(g_st.arc_target_vis_dur > 0.05f)) return;
    if (s2_alias != g_st.arc_flip_host_alias) return;

    float raw_dur = 0.0f, seek_raw = 0.0f, rate = 1.0f;
    ApplyFlipPlayRateAndSeek(action_comp, s2_alias, g_st.arc_s2_overflow_dt, &raw_dur, &seek_raw, &rate);
}

extern "C" void __cdecl CheckBypassGroundImpulsionHelper(const uint8_t* human_ground_ecx) {
    g_st.impulsion_bypass_now_f = 0;
    if (g_cfg.enabled == 0 || human_ground_ecx == nullptr || g_st.pEntity == 0) return;
    // Bypass native ground jump impulsion (+0x5CD9A0 -> 0x040C793D/0x04A943DE) for:
    //   1) Active Layer-4 Flip arcs (v5.47: RT vaults keep native JUMP_ARC), AND
    //   2) Active Crouch-Shuffle run-out (v5.74: eliminates live 31ms 6.90->0.00 m/s crouch-prep pose flash on Shuffle->Jump!).
    const bool trick_bypass = (g_st.trick_intent_ticks != 0 && g_st.trick_used_this_air == 0 &&
                               g_st.trick_cooldown_ticks == 0 && IsFlipTrick(g_st.v4_selected_trick));
    const bool shuffle_jump_bypass = (g_st.shuffle_runout_ticks > 0u && g_st.stick_pushed_f != 0u &&
                                      g_st.target_rank_mode != 0u);
    if (!trick_bypass && !shuffle_jump_bypass) return;
    const uint32_t human_ptr = *reinterpret_cast<const uint32_t*>(human_ground_ecx + 0x08u);
    const uint32_t p108 = (human_ptr != 0) ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u) : 0u;
    const uint32_t ent = (p108 != 0) ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u) : 0u;
    if (ent != g_st.pEntity) return;
    g_st.impulsion_bypass_now_f = 1;
}

extern "C" void __cdecl RouteSampleActionRootHelper(uint32_t* p_ecx_action, uint32_t* entry_esp) {
    if (g_cfg.enabled == 0 || !p_ecx_action || !entry_esp) return;
    const bool from_human_in_air = (g_base == 0u) ||
                                   (entry_esp[0] == (g_base + 0x06D7061u)) ||
                                   (entry_esp[0] == (g_base + 0x06D726Bu)) ||
                                   (entry_esp[0] == (g_base + 0x06D7409u));
    // v5.24 / v6.12: Mid-air A->B Dive-to-Hang (0x0121A149/51) AND RT Stage-2 Vault-Entry Blend (#107/#97/#98)
    // preserve 0.000m original Stage-2 spline root sampling across ALL 3 HumanInAir::Tick SampleActionRoot sites!
    if ((g_st.midair_dive_active != 0u || g_st.rt_vault_air_blend_alias != 0u) &&
        g_st.live_arc_active != 0u && g_st.pPlayerActionComp != 0u &&
        g_st.live_arc_s2_act != 0u && g_st.live_arc_s2_weights_view.ptr != nullptr &&
        entry_esp[3] == g_st.pPlayerActionComp + 0x38u && from_human_in_air) {
        const uint32_t cur_act = *p_ecx_action;
        if (cur_act != 0u) {
            const uint32_t cur_alias = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(cur_act) + 0x08u);
            const bool match_dive = (g_st.midair_dive_active != 0u && IsMidAirDiveAlias(cur_alias));
            const bool match_vblend = (g_st.rt_vault_air_blend_alias != 0u && cur_alias == g_st.rt_vault_air_blend_alias);
            if (match_dive || match_vblend) {
                *p_ecx_action = g_st.live_arc_s2_act;
                entry_esp[5] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g_st.live_arc_s2_weights_view));
                std::memcpy(&entry_esp[7], &g_st.midair_dive_s2_u, sizeof(float));
                return;
            }
        }
    }
    if (g_st.pPlayerActionComp == 0 || g_st.arc_orig_s1_act == 0 || g_st.arc_orig_s2_act == 0 || g_st.arc_flip_host_alias == 0) return;
    if (entry_esp[3] != g_st.pPlayerActionComp + 0x38u) return;
    if (!from_human_in_air) return;
    const uint32_t cur_act = *p_ecx_action;
    if (cur_act == 0) return;
    const uint32_t cur_alias = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(cur_act) + 0x08u);
    if (cur_alias != g_st.arc_flip_host_alias) return;

    if (g_st.arc_cur_sample_stage == 1) {
        *p_ecx_action = g_st.arc_orig_s1_act;
        entry_esp[5] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g_st.arc_orig_s1_weights_view));
        std::memcpy(&entry_esp[7], &g_st.arc_cur_sample_u, sizeof(float));
    } else if (g_st.arc_orig_s2_weights_view.ptr != nullptr) {
        *p_ecx_action = g_st.arc_orig_s2_act;
        entry_esp[5] = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g_st.arc_orig_s2_weights_view));
        std::memcpy(&entry_esp[7], &g_st.arc_cur_sample_u, sizeof(float));
    }
}

extern "C" void __cdecl SyncArcStage2TickHelper(uint32_t human_in_air_esi, uint8_t* frame_ebp) {
    if (g_cfg.enabled == 0 || human_in_air_esi == 0 || frame_ebp == nullptr || g_st.pEntity == 0) return;

    auto ReadHumanAirDt = [&]() -> float {
        float dt = 0.0f;
        const uint32_t h_ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x08u);
        if (h_ent == 0) {
            dt = 1.0f / 60.0f;
        } else {
            const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(h_ent) + 0x108u);
            const uint32_t p04 = (p108 != 0) ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u) : 0u;
            const uint32_t p5c = (p04 != 0) ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p04) + 0x5Cu) : 0u;
            if (p5c != 0) dt = *reinterpret_cast<const float*>(static_cast<uintptr_t>(p5c) + 0x638u);
        }
        if (!std::isfinite(dt) || dt < 0.0f) dt = 0.0f;
        if (dt > 0.10f) dt = 0.10f;
        return dt;
    };

    // v4.47 Free-Jump -> Mid-Air Flip Hot-Swap (ONLY inside an actively ticking Point A -> Point B HumanInAir spline!
    // Never submits FROMAI+IgnoreGravity in freefall; scales flip playback cleanly to remaining spline time t_rem!)
    if (g_st.live_arc_active != 0 && g_st.arc_flip_host_alias == 0) {
        const uint32_t ac_live = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x24);
        const uint32_t own_live = (ac_live != 0) ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ac_live) + 0x08u) : 0u;
        const uint32_t arc_u32_live = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x10u);
        if (ac_live != 0 && own_live == g_st.pEntity && arc_u32_live != 0 && arc_u32_live == g_st.live_arc_state) {
            uint8_t* arc_st_live = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(arc_u32_live));
            const uint32_t cur_a_live = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x64);
            const bool on_live_spline =
                (*reinterpret_cast<const uint32_t*>(arc_st_live + 0x1E8u) == g_st.live_arc_s1_alias) &&
                (*reinterpret_cast<const uint32_t*>(arc_st_live + 0x1ECu) == g_st.live_arc_s2_alias) &&
                (cur_a_live == g_st.live_arc_s1_alias || cur_a_live == g_st.live_arc_s2_alias);
            if (!on_live_spline) {
                if (g_st.live_arc_rate_active != 0) {
                    if (g_st.flip_playrate_active == 0 && g_st.wallrun_boost_active == 0 &&
                        g_st.wall_settle_rate_active == 0 &&
                        g_st.roll_rate_active == 0 && g_st.vault_wide_rate_active == 0 && g_st.crouch_on == 0) {
                        SafeSetLayerPlayRate(ac_live, 1.0f);
                    }
                    g_st.live_arc_rate_active = 0;
                    g_st.live_arc_play_rate = 1.0f;
                }
                if (g_st.flip_capsule_active == 2u) {
                    RestorePlayerFlipCapsule();
                }
                g_st.live_arc_active = 0;
                g_st.live_arc_is_open = 0;
                g_st.live_arc_launch_grace_ticks = 0;
                g_st.midair_dive_active = 0;
                g_st.rt_vault_air_blend_armed = 0;
                g_st.rt_vault_air_blend_alias = 0;
                g_st.arc_spline_bit4_seen = 0;
                g_st.midair_dive_s2_u = 0.0f;
                g_st.midair_dive_s2_orig_rate = 1.0f;
            } else {
                const float dt_live = ReadHumanAirDt();
                const float live_rate = (g_st.live_arc_rate_active != 0 && std::fabs(g_st.live_arc_play_rate - 1.0f) > 0.005f)
                    ? g_st.live_arc_play_rate : 1.0f;
                const float dt_anim = dt_live * live_rate;
                g_st.live_arc_elapsed += dt_anim;
                if ((g_st.midair_dive_active != 0u || g_st.rt_vault_air_blend_alias != 0u) && g_st.live_arc_d_s2 > 0.05f) {
                    // v5.25: Keep HumanInAir::Tick's +0x06D6BAA ([esi+0x1D2] & 0x10) per-frame directional weight
                    // overwrite OFF while Stage-2 dive transfer is active (zero twitch!).
                    if (g_base == 0u || IsSafeReadablePtr(human_in_air_esi, 0x1E0u)) {
                        *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x1D2u) &= static_cast<uint8_t>(~0x10u);
                    }
                    const float u_prev = g_st.midair_dive_s2_u;
                    float u_next = u_prev + (dt_live * g_st.midair_dive_s2_orig_rate) / g_st.live_arc_d_s2;
                    if (u_next > 1.0f) u_next = 1.0f;
                    g_st.midair_dive_s2_u = u_next;
                    if (cur_a_live == g_st.live_arc_s2_alias) {
                        // v5.23: Override ALL 5 HumanInAir::Tick Stage-2 progress slots ([ebp-0x38/-0x3C/-0x30/-0x40/-0xB4])
                        // with continuous original-spline progress (0.000m spline lock, zero halt, zero early drop!).
                        const float d_s2 = g_st.live_arc_d_s2;
                        const float rem_s2 = (u_prev < 1.0f) ? ((1.0f - u_prev) * d_s2) : 0.0f;
                        *reinterpret_cast<float*>(frame_ebp - 0x38) = d_s2;
                        *reinterpret_cast<float*>(frame_ebp - 0x3C) = rem_s2;
                        *reinterpret_cast<float*>(frame_ebp - 0x30) = u_next * d_s2;
                        *reinterpret_cast<float*>(frame_ebp - 0x40) = u_next;
                        *reinterpret_cast<float*>(frame_ebp - 0xB4) = u_next;
                    }
                }
                const float t_total_live = g_st.live_arc_d_s1 + g_st.live_arc_d_s2;
                const float t_rem = (t_total_live - g_st.live_arc_elapsed) / live_rate;
                // v5.95 (Pass 81): Retired [MIDAIR_RETARGET] per-frame [arc_st+0xE0/0xE4/0xE8] mutation
                // (additive residual drift mid-spline overshot targeted A/B arcs into 26..39 m/s wall slams -> FALL!).
                // v5.56 / v6.18 (Pass 96L): Gentle mid-air Havok capsule tuck on non-trick LT/RT/Chase jumps & swings,
                // EXCEPT flat-ground open jumps (last_jump_was_flat_open_f==1) where lifting capsule bottom +0.22m sank feet into floor!
                const bool is_flat_open_arc = (g_st.last_jump_was_flat_open_f != 0u) ||
                                              (g_st.flat_ground_open_jump_f != 0u && g_st.has_locked_target == 0u);
                const bool allow_jump_tuck =
                    (g_cfg.enable_tuck_capsule != 0) &&
                    (g_st.target_rank_mode != 0u || g_st.active_layer == LAYER_CHASE) &&
                    !is_flat_open_arc &&
                    (g_st.live_arc_s1_alias != 0x01157C6Bu) &&
                    !IsLeapOfFaithAlias(g_st.live_arc_s1_alias) &&
                    !IsLeapOfFaithAlias(g_st.live_arc_s2_alias) &&
                    (g_st.haybale_arc_latch_ticks == 0u);
                if (allow_jump_tuck && t_total_live > 0.25f) {
                    const uint32_t human_live_raw = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x08u);
                    const uint32_t human_live = (human_live_raw != 0u) ? human_live_raw : g_st.pPlayerHuman;
                    const float tau_live = std::clamp(g_st.live_arc_elapsed / t_total_live, 0.0f, 1.0f);
                    const bool is_swing_rel = (g_st.live_arc_s1_alias == 0x0292655Bu || g_st.live_arc_s1_alias == 0x0292655Cu);
                    UpdatePlayerJumpSwingCapsule(human_live, tau_live, is_swing_rel);
                } else if (g_st.flip_capsule_active == 2u) {
                    RestorePlayerFlipCapsule();
                }
                if (g_st.midair_flip_req_ticks > 0 && g_st.trick_used_this_air == 0 &&
                    g_st.trick_cooldown_ticks == 0 && IsFlipTrick(g_st.midair_flip_kind)) {
                    const float min_rem = (g_cfg.midair_flip_min_rem_sec >= 0.15f && g_cfg.midair_flip_min_rem_sec <= 0.80f)
                                              ? g_cfg.midair_flip_min_rem_sec
                                              : 0.28f;
                    const bool s1_ok = IsArcStage1FlipCandidateAlias(g_st.live_arc_s1_alias, true);
                    const bool s2_ok = IsArcStage2FlipCandidateAlias(g_st.live_arc_s2_alias, g_st.live_arc_ab_horiz, true);
                    // v5.64: Require real gap (>=1.50m) or real drop (<=-1.80m) so mid-air flip never snaps on 0.68m micro-hops!
                    const bool gap_ok = (g_st.live_arc_ab_horiz >= 1.50f) || (g_st.live_arc_ab_dz <= -1.80f);
                    float* w_ptr_live = *reinterpret_cast<float**>(arc_st_live + 0x1ACu);
                    uint16_t* w_cnt_hdr_live = reinterpret_cast<uint16_t*>(arc_st_live + 0x1B2u);
                    const uint16_t w_cnt_live = static_cast<uint16_t>(*w_cnt_hdr_live & 0x3FFFu);
                    if (t_rem >= min_rem && gap_ok && s1_ok && s2_ok && w_ptr_live != nullptr &&
                        w_cnt_live >= 1u && w_cnt_live <= kMaxArcBlendWeights && EnsureActionCompReadyOrEvict(ac_live)) {
                        const uint32_t out_alias = ResolveTrickHostAlias(g_st.midair_flip_kind, g_st.live_arc_s2_alias);
                        FnFindActionForTest fn_find = ResolveFindActionFn();
                        FnSubmitAction fn_sub = g_test_submit_action;
                        FnResetWeights fn_rst_w = g_test_reset_weights;
                        FnSetWeight fn_set_w = g_test_set_weight;
                        if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
                        if (fn_rst_w == nullptr && g_base != 0) fn_rst_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
                        if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
                        void* host_act_ptr = (out_alias != g_st.live_arc_s2_alias)
                                                 ? SafeFindAction(ac_live, out_alias, fn_find)
                                                 : nullptr;
                        if (host_act_ptr != nullptr && fn_sub != nullptr) {
                            ApplyHostAutoBlendFlag(host_act_ptr, false);  // v6.18 (Pass 96L): Smooth 0.15s eased AROLLBROLL mid-air Flip blend!
                            // Transfer saved vanilla Stage 1/2 root-sample state so SampleActionRoot has 0.000m jump!
                            const uint16_t s1c = static_cast<uint16_t>(g_st.live_arc_s1_weights_view.count_flags & 0x3FFFu);
                            if (s1c == 0u) {
                                g_st.arc_orig_s1_weights_view = {nullptr, 0x8000u, 0u};
                            } else {
                                std::memcpy(g_st.arc_orig_s1_weights_buf, g_st.live_arc_s1_weights_buf, static_cast<size_t>(s1c) * sizeof(float));
                                g_st.arc_orig_s1_weights_view = {g_st.arc_orig_s1_weights_buf, static_cast<uint16_t>(0x8000u | s1c), s1c};
                            }
                            const uint16_t s2c = static_cast<uint16_t>(g_st.live_arc_s2_weights_view.count_flags & 0x3FFFu);
                            std::memcpy(g_st.arc_orig_s2_weights_buf, g_st.live_arc_s2_weights_buf, static_cast<size_t>(s2c) * sizeof(float));
                            g_st.arc_orig_s2_weights_view = {g_st.arc_orig_s2_weights_buf, static_cast<uint16_t>(0x8000u | s2c), s2c};
                            std::memcpy(g_st.arc_orig_s1_end_mat, g_st.live_arc_s1_end_mat, 64);

                            const uint8_t req_kind = g_st.midair_flip_kind;
                            const uint32_t old_s2_alias = g_st.live_arc_s2_alias;
                            const bool is_midair_lof = (old_s2_alias == 0x23A949B2u) &&
                                                       (std::fabs(g_st.live_arc_ab_dz) >= 10.0f) && (t_rem >= 1.25f);
                            float t_vis_mid = is_midair_lof ? std::clamp(t_rem * 0.50f, 0.80f, 1.05f) : (t_rem * 0.95f);
                            if (t_vis_mid < 0.52f) t_vis_mid = 0.52f;
                            if (t_vis_mid > 2.60f) t_vis_mid = 2.60f;

                            g_st.v4_selected_trick = req_kind;
                            g_st.arc_orig_s1_alias = g_st.live_arc_s1_alias;
                            g_st.arc_orig_s1_act = g_st.live_arc_s1_act;
                            g_st.arc_orig_s2_act = g_st.live_arc_s2_act;
                            g_st.arc_flip_host_alias = out_alias;
                            g_st.arc_is_lof_flip_f = is_midair_lof ? 1u : 0u;
                            g_st.arc_lof_handoff_done_f = 0u;
                            g_st.arc_lof_flip_dur = 0.78f;
                            g_st.arc_open_flat = 0;
                            g_st.arc_orig_d_s1 = g_st.live_arc_d_s1;
                            g_st.arc_orig_d_s2 = g_st.live_arc_d_s2;
                            g_st.arc_total_dur = t_total_live / live_rate;
                            g_st.arc_tau_split = g_st.live_arc_d_s1 / t_total_live;
                            g_st.arc_pushoff_dur = 0.0f;
                            g_st.arc_target_vis_dur = t_vis_mid;
                            g_st.arc_wall_elapsed = (g_st.live_arc_elapsed > dt_anim) ? ((g_st.live_arc_elapsed - dt_anim) / live_rate) : 0.0f;
                            g_st.arc_lof_flip_start_w = g_st.arc_wall_elapsed;
                            g_st.live_arc_rate_active = 0;
                            g_st.live_arc_play_rate = 1.0f;
                            g_st.arc_s2_overflow_dt = 0.0f;
                            g_st.arc_orig_res_z = g_st.live_arc_orig_res_z;
                            g_st.arc_pop_height = (g_st.lt_drop_pop_active != 0) ? g_st.lt_drop_pop_h : 0.0f;
                            g_st.lt_drop_pop_active = 0;
                            g_st.arc_wall_rebound_align = 0;
                            g_st.arc_state_cached = arc_u32_live;
                            g_st.arc_spline_bit4_seen = 0;
                            g_st.pending_frame0_flip_launch = 0;

                            *reinterpret_cast<uint32_t*>(arc_st_live + 0x1ECu) = out_alias;
                            *reinterpret_cast<uint32_t*>(arc_st_live + 0x380u) = 0x80000000u;
                            w_ptr_live[0] = 1.0f;
                            *w_cnt_hdr_live = static_cast<uint16_t>((*w_cnt_hdr_live & ~0x3FFFu) | 1u);

                            // Update BOTH cached HumanInAir stack slots ([ebp-0x64] alias & [ebp-0xD8] Action*)
                            // so SampleActionRoot (+0x06D7056) and Stage2 finish (+0x06D7D29) stay 100% in sync!
                            *reinterpret_cast<uint32_t*>(frame_ebp - 0x64) = out_alias;
                            *reinterpret_cast<uint32_t*>(frame_ebp - 0xD8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(host_act_ptr));

                            void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(ac_live));
                            const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                            fn_sub(comp_ptr, nullptr, out_alias, g_cfg.frame0_flip_cut_flags, 0, ch_mask);
                            if (EnsureActionCompReadyOrEvict(ac_live)) {
                                if (fn_rst_w != nullptr) fn_rst_w(comp_ptr, nullptr, 0);
                                if (fn_set_w != nullptr) fn_set_w(comp_ptr, nullptr, 0, 1.0f, 0);
                            }
                            float raw_dur = 0.0f, seek_raw = 0.0f, rate = 1.0f;
                            ApplyFlipPlayRateAndSeek(ac_live, out_alias, 0.0f, &raw_dur, &seek_raw, &rate);

                            g_st.live_arc_active = 0;
                            g_st.live_arc_launch_grace_ticks = 0;
                            g_st.rt_vault_air_blend_armed = 0;
                            g_st.rt_vault_air_blend_alias = 0;
                            g_st.midair_flip_req_ticks = 0;
                            g_st.midair_flip_kind = TRICK_NONE;
                            g_st.trick_intent_ticks = 0;
                            g_st.trick_takeoff_ticks = 0;
                            g_st.trick_jump_started = 0;
                            g_st.trick_rt_primed = 0;
                            g_st.trick_launch_tier = 0;
                            g_st.trick_used_this_air = 1;
                            g_st.trick_air_lock_ticks = 90;
                            g_st.trick_cooldown_ticks = 6;
                            if (g_cfg.log_actions != 0) {
                                LogLine("[MIDAIR_FLIP] trick=%u s2:0x%08X->0x%08X | t_rem=%.3fs/%.3fs t_vis=%.3fs horiz=%.2fm dz=%.2fm",
                                        static_cast<unsigned>(req_kind), old_s2_alias, out_alias,
                                        static_cast<double>(t_rem), static_cast<double>(t_total_live),
                                        static_cast<double>(t_vis_mid),
                                        static_cast<double>(g_st.live_arc_ab_horiz),
                                        static_cast<double>(g_st.live_arc_ab_dz));
                            }
                            if (g_cfg.log_sequence_trace != 0) {
                                char det[128];
                                std::snprintf(det, sizeof(det), "midair_flip=%u rem=%.2f/%.2f vis=%.2f h=%.2f dz=%.2f",
                                              static_cast<unsigned>(req_kind),
                                              static_cast<double>(t_rem), static_cast<double>(t_total_live),
                                              static_cast<double>(t_vis_mid),
                                              static_cast<double>(g_st.live_arc_ab_horiz),
                                              static_cast<double>(g_st.live_arc_ab_dz));
                                EmitSequenceTraceEvent("MIDAIR_FLIP", out_alias, 0x06D68FBu, g_st.census_solve_seq, 1, det);
                            }
                            // Fall through directly into the active-flip tick sync block below on THIS frame!
                        }
                    } else {
                        if (g_cfg.log_actions != 0) {
                            LogLine("[MIDAIR_FLIP_SKIP] trick=%u s1=0x%08X s2=0x%08X h=%.2fm t_rem=%.3fs/%.3fs s1_ok=%d s2_ok=%d",
                                    static_cast<unsigned>(g_st.midair_flip_kind),
                                    g_st.live_arc_s1_alias, g_st.live_arc_s2_alias,
                                    static_cast<double>(g_st.live_arc_ab_horiz),
                                    static_cast<double>(t_rem), static_cast<double>(t_total_live),
                                    s1_ok ? 1 : 0, s2_ok ? 1 : 0);
                        }
                        g_st.midair_flip_req_ticks = 0;
                        g_st.midair_flip_kind = TRICK_NONE;
                    }
                } else if (g_st.midair_dive_req_ticks > 0 && g_st.midair_dive_used_this_air == 0 &&
                           g_st.arc_flip_host_alias == 0 &&
                           g_st.live_arc_s2_alias != 0x0121A149u && g_st.live_arc_s2_alias != 0x0121A151u) {
                    // v5.22: Manual A Jump -> Mid-Air B Hold Dive-to-Hang Momentum Transfer!
                    // 1) Never fire on micro-hops (<1.80m horiz & > -1.20m dz).
                    // 2) Never hijack Stage 1 (wait cleanly for natural Stage 1 -> Stage 2 handoff so zero snap!).
                    // 3) Snapshot exact Stage-2 normalized time u into midair_dive_s2_u so RouteSampleActionRootHelper
                    //    preserves 0.000m continuous spline root interpolation while 0x0121A149 blends smoothly on ch0
                    //    with play rate matched to t_rem (zero early finish freeze or twitch!).
                    const bool real_dive_gap = (g_st.live_arc_ab_horiz >= 1.25f || g_st.live_arc_ab_dz <= -0.90f);
                    if (!real_dive_gap) {
                        g_st.midair_dive_req_ticks = 0u;
                    } else if (cur_a_live == g_st.live_arc_s1_alias) {
                        if (g_st.midair_dive_req_ticks < 6u) g_st.midair_dive_req_ticks = 6u;
                    } else if (cur_a_live == g_st.live_arc_s2_alias) {
                        const bool s2_valid = (t_rem >= 0.18f && g_st.live_arc_s2_act != 0u &&
                                               g_st.live_arc_s2_weights_view.ptr != nullptr &&
                                               EnsureActionCompReadyOrEvict(ac_live));
                        if (s2_valid) {
                            FnFindActionForTest fn_find = ResolveFindActionFn();
                            FnSubmitAction fn_sub = g_test_submit_action;
                            FnResetWeights fn_rst_w = g_test_reset_weights;
                            FnSetWeight fn_set_w = g_test_set_weight;
                            if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
                            if (fn_rst_w == nullptr && g_base != 0) fn_rst_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
                            if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
                            [[maybe_unused]] const uint32_t old_s2_alias = g_st.live_arc_s2_alias;
                            uint32_t dive_alias = SelectMidAirDiveAlias(old_s2_alias);
                            void* dive_act_ptr = SafeFindAction(ac_live, dive_alias, fn_find);
                            if (dive_act_ptr == nullptr && dive_alias != 0x0121A149u) {
                                dive_alias = 0x0121A149u;
                                dive_act_ptr = SafeFindAction(ac_live, dive_alias, fn_find);
                            }
                            if (dive_act_ptr != nullptr && fn_sub != nullptr) {
                                ApplyHostAutoBlendFlag(dive_act_ptr, false);  // Silky native skeletal cross-fade!
                                // v5.23/v5.24: Read exact Stage-2 progress directly from HumanInAir [ebp-0x40] when available,
                                // preserve live_arc_play_rate (original spline speed!), match FootL/FootR parity,
                                // keep lt_drop_pop_active synced, and smoothly blend calm reach (#7634) -> spread (#7699)!
                                const float u_slot = *reinterpret_cast<const float*>(frame_ebp - 0x40);
                                float u_now = (std::isfinite(u_slot) && u_slot > 0.001f && u_slot <= 0.96f)
                                                  ? u_slot
                                                  : ((g_st.live_arc_d_s2 > 0.05f)
                                                         ? ((g_st.live_arc_elapsed - g_st.live_arc_d_s1) / g_st.live_arc_d_s2)
                                                         : 0.0f);
                                if (u_now < 0.0f) u_now = 0.0f;
                                if (u_now > 0.96f) u_now = 0.96f;
                                g_st.midair_dive_s2_u = u_now;
                                g_st.midair_dive_s2_orig_rate = live_rate;
                                g_st.live_arc_elapsed = g_st.live_arc_d_s1 + u_now * g_st.live_arc_d_s2;
                                const float t_rem_true = ((1.0f - u_now) * g_st.live_arc_d_s2) / live_rate;

                                const int calm_idx = (g_st.live_arc_ab_dz >= 0.85f) ? 8 : 1;
                                const int raw_idx = SelectMidAirDiveWeightIndex(g_st.live_arc_ab_horiz, g_st.live_arc_ab_dz);
                                const bool late_arc = (t_rem_true < 0.34f || u_now > 0.55f);
                                const int w_idx = late_arc ? calm_idx : raw_idx;

                                // v5.25: Disable HumanInAir::Tick +0x06D6BAA ([esi+0x1D2] & 0x10) old-jump weight
                                // writer AND clear [arc_st+0x380]=0x80000000 so nothing fights 0x0121A149/51's pose!
                                if (g_base == 0u || IsSafeReadablePtr(human_in_air_esi, 0x1E0u)) {
                                    *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x1D2u) &= static_cast<uint8_t>(~0x10u);
                                }
                                *reinterpret_cast<uint32_t*>(arc_st_live + 0x1ECu) = dive_alias;
                                *reinterpret_cast<uint32_t*>(arc_st_live + 0x380u) = 0x80000000u;
                                *reinterpret_cast<uint32_t*>(frame_ebp - 0x64) = dive_alias;
                                *reinterpret_cast<uint32_t*>(frame_ebp - 0xD8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(dive_act_ptr));
                                g_st.live_arc_s2_alias = dive_alias;
                                if (g_st.lt_drop_pop_active != 0) {
                                    g_st.lt_drop_s2_alias = dive_alias;
                                }
                                g_st.midair_dive_active = 1u;
                                g_st.midair_dive_used_this_air = 1u;
                                g_st.midair_dive_req_ticks = 0u;
                                g_st.rt_vault_air_blend_armed = 0u;
                                g_st.rt_vault_air_blend_alias = 0u;

                                const float d_s2 = g_st.live_arc_d_s2;
                                if (d_s2 > 0.05f) {
                                    *reinterpret_cast<float*>(frame_ebp - 0x38) = d_s2;
                                    *reinterpret_cast<float*>(frame_ebp - 0x3C) = (1.0f - u_now) * d_s2;
                                    *reinterpret_cast<float*>(frame_ebp - 0x30) = u_now * d_s2;
                                    *reinterpret_cast<float*>(frame_ebp - 0x40) = u_now;
                                    *reinterpret_cast<float*>(frame_ebp - 0xB4) = u_now;
                                }

                                void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(ac_live));
                                const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                                fn_sub(comp_ptr, nullptr, dive_alias, 0, 0, ch_mask);
                                // v5.25: Set the target dive corner weight ONCE cleanly on Frame 0 and let Anvil's
                                // native flags=0 skeletal cross-fade blend smoothly with ZERO per-frame ResetWeights fight!
                                if (EnsureActionCompReadyOrEvict(ac_live)) {
                                    if (fn_rst_w != nullptr) fn_rst_w(comp_ptr, nullptr, 0);
                                    if (fn_set_w != nullptr) fn_set_w(comp_ptr, nullptr, w_idx, 1.0f, 0);
                                }
                                float raw_dur = SafeGetTotalDuration(ac_live);
                                if (!(raw_dur > 0.10f && raw_dur < 3.0f)) raw_dur = 0.40f;
                                float dive_ceil = g_cfg.dive_arc_play_rate;
                                if (!std::isfinite(dive_ceil) || dive_ceil < 0.75f) dive_ceil = 0.75f;
                                if (dive_ceil > 1.50f) dive_ceil = 1.50f;
                                const uint8_t d_mode = (g_st.active_layer == LAYER_CHASE || g_st.target_rank_mode == 2u) ? 2u : g_st.target_rank_mode;
                                dive_ceil = ComputeModePacedRate(dive_ceil, d_mode);
                                if (dive_ceil < 1.00f) dive_ceil = 1.00f;
                                float dive_rate = raw_dur / (t_rem_true > 0.20f ? t_rem_true : 0.20f);
                                // v5.76: Pace 0.40s dive clip smoothly down to 0.45x across remaining air time (fixes last-frame freeze!)
                                if (dive_rate < 0.45f) dive_rate = 0.45f;
                                if (dive_rate > dive_ceil) dive_rate = dive_ceil;
                                if (SafeSetLayerPlayRate(ac_live, dive_rate) && std::fabs(dive_rate - 1.0f) > 0.005f) {
                                    g_st.live_arc_rate_active = 1u;  // Keeps 1.00x exit restore WITHOUT overwriting live_arc_play_rate!
                                }
                                if (g_cfg.log_actions != 0) {
                                    LogLine("[MIDAIR_DIVE] s2:0x%08X->0x%08X corner=%d%s u=%.2f | t_rem=%.3fs/%.3fs rate=%.2fx horiz=%.2fm dz=%.2fm",
                                            old_s2_alias, dive_alias, w_idx,
                                            late_arc ? "(calm)" : "",
                                            static_cast<double>(u_now),
                                            static_cast<double>(t_rem_true), static_cast<double>(t_total_live),
                                            static_cast<double>(dive_rate),
                                            static_cast<double>(g_st.live_arc_ab_horiz),
                                            static_cast<double>(g_st.live_arc_ab_dz));
                                }
                            }
                        } else {
                            g_st.midair_dive_req_ticks = 0u;
                        }
                    }
                } else if (((g_st.rt_vault_air_blend_armed != 0u) ||
                            (g_st.v4_air_vault_timing_ticks > 0u && g_st.v4_vault_entry_rt != 0u &&
                             g_st.live_arc_is_open == 0u && g_st.live_arc_ab_horiz >= 1.05f &&
                             !IsLeapOfFaithAlias(cur_a_live) &&
                             cur_a_live != 0x0121A149u && cur_a_live != 0x0121A151u &&
                             cur_a_live != 0x011E555Bu && cur_a_live != 0x011E555Cu)) &&
                           g_st.rt_vault_air_blend_alias == 0u &&
                           g_st.midair_dive_active == 0u && g_st.arc_flip_host_alias == 0u &&
                           cur_a_live == g_st.live_arc_s2_alias) {
                    // v6.12/v6.17 (Pass 96A): Blend Stage-2 airborne jump pose smoothly into Vault Entry (#107/#97/#98)
                    // over the final approach (~0.36s or u>=0.35) BEFORE obstacle contact — now also fires dynamically
                    // on mid-air RB taps & Vault #1 -> Jump -> Vault #2 chains, locking L/R mirror into VAULT_TR_ANIM!
                    if (g_st.v4_air_vault_timing_ticks == 0u || t_rem < 0.12f ||
                        g_st.live_arc_s2_act == 0u || g_st.live_arc_s2_weights_view.ptr == nullptr ||
                        !EnsureActionCompReadyOrEvict(ac_live)) {
                        g_st.rt_vault_air_blend_armed = 0u;
                    } else {
                        const float u_slot = *reinterpret_cast<const float*>(frame_ebp - 0x40);
                        float u_now = (std::isfinite(u_slot) && u_slot > 0.001f && u_slot <= 0.96f)
                                          ? u_slot
                                          : ((g_st.live_arc_d_s2 > 0.05f)
                                                 ? ((g_st.live_arc_elapsed - g_st.live_arc_d_s1) / g_st.live_arc_d_s2)
                                                 : 0.0f);
                        if (u_now < 0.0f) u_now = 0.0f;
                        if (u_now > 0.96f) u_now = 0.96f;
                        const float t_rem_true = ((1.0f - u_now) * g_st.live_arc_d_s2) / live_rate;
                        if (t_rem_true <= 0.36f || u_now >= 0.35f) {
                            uint8_t v_style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                                  ? g_st.vault_entry_anim_var
                                                  : ((g_st.v4_vault_variant >= 1u && g_st.v4_vault_variant <= 3u)
                                                         ? g_st.v4_vault_variant : 0u);
                            if (v_style < 1u || v_style > 3u) {
                                g_st.v4_vault_rng_idx = static_cast<uint8_t>((g_st.v4_vault_rng_idx + 1u) % 3u);
                                v_style = static_cast<uint8_t>(g_st.v4_vault_rng_idx + 1u);
                                g_st.v4_vault_variant = v_style;
                            }
                            FnFindActionForTest fn_find = ResolveFindActionFn();
                            FnSubmitAction fn_sub = g_test_submit_action;
                            FnResetWeights fn_rst_w = g_test_reset_weights;
                            FnSetWeight fn_set_w = g_test_set_weight;
                            if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
                            if (fn_rst_w == nullptr && g_base != 0) fn_rst_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
                            if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
                            if (v_style == 2u || v_style == 3u) {
                                if (g_st.vault_mirror_locked_f == 0u) {
                                    g_st.vault_mirror_f = ResolveVaultMirrorSide(v_style, g_st.player_rotation.x, g_st.player_rotation.y, 0u);
                                }
                                g_st.vault_mirror_locked_f = 1u;
                            } else {
                                g_st.vault_mirror_f = 0u;
                                g_st.vault_mirror_locked_f = 0u;
                            }
                            const bool use_mir = (g_st.vault_mirror_f != 0u);
                            uint32_t entry_alias = GetVaultEntryAlias(v_style, false);
                            void* entry_act_ptr = FindVaultActionWithMirrorFallback(
                                fn_find, reinterpret_cast<void*>(static_cast<uintptr_t>(ac_live)),
                                entry_alias, GetVaultEntryAlias(v_style, use_mir),
                                &entry_alias, &g_st.vault_mirror_f);
                            if (entry_act_ptr != nullptr && fn_sub != nullptr) {
                                ApplyHostAutoBlendFlag(entry_act_ptr, false);  // Silky flags=0 skeletal cross-fade!
                                if (g_base == 0u || IsSafeReadablePtr(human_in_air_esi, 0x1E0u)) {
                                    *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x1D2u) &= static_cast<uint8_t>(~0x10u);
                                }
                                [[maybe_unused]] const uint32_t old_s2_alias = g_st.live_arc_s2_alias;
                                *reinterpret_cast<uint32_t*>(arc_st_live + 0x1ECu) = entry_alias;
                                *reinterpret_cast<uint32_t*>(arc_st_live + 0x380u) = 0x80000000u;
                                *reinterpret_cast<uint32_t*>(frame_ebp - 0x64) = entry_alias;
                                *reinterpret_cast<uint32_t*>(frame_ebp - 0xD8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(entry_act_ptr));
                                g_st.live_arc_s2_alias = entry_alias;
                                if (g_st.lt_drop_pop_active != 0) {
                                    g_st.lt_drop_s2_alias = entry_alias;
                                }
                                g_st.midair_dive_s2_u = u_now;
                                g_st.midair_dive_s2_orig_rate = live_rate;
                                g_st.live_arc_elapsed = g_st.live_arc_d_s1 + u_now * g_st.live_arc_d_s2;
                                g_st.rt_vault_air_blend_alias = entry_alias;
                                g_st.rt_vault_air_blend_armed = 0u;
                                g_st.vault_entry_anim_var = v_style;
                                g_st.vault_entry_anim_tick = g_st.tick_counter;

                                const float d_s2 = g_st.live_arc_d_s2;
                                if (d_s2 > 0.05f) {
                                    *reinterpret_cast<float*>(frame_ebp - 0x38) = d_s2;
                                    *reinterpret_cast<float*>(frame_ebp - 0x3C) = (1.0f - u_now) * d_s2;
                                    *reinterpret_cast<float*>(frame_ebp - 0x30) = u_now * d_s2;
                                    *reinterpret_cast<float*>(frame_ebp - 0x40) = u_now;
                                    *reinterpret_cast<float*>(frame_ebp - 0xB4) = u_now;
                                }

                                void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(ac_live));
                                const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                                fn_sub(comp_ptr, nullptr, entry_alias, 0, 0, ch_mask);
                                if (EnsureActionCompReadyOrEvict(ac_live)) {
                                    if (fn_rst_w != nullptr) fn_rst_w(comp_ptr, nullptr, 0);
                                    if (fn_set_w != nullptr) fn_set_w(comp_ptr, nullptr, 0, 1.0f, 0);
                                }
                                const float raw_dur = GetVaultEntryDurSec(v_style);
                                float blend_rate = raw_dur / ((t_rem_true > 0.16f) ? t_rem_true : 0.16f);
                                if (blend_rate < 0.75f) blend_rate = 0.75f;
                                if (blend_rate > 1.35f) blend_rate = 1.35f;
                                if (SafeSetLayerPlayRate(ac_live, blend_rate) && std::fabs(blend_rate - 1.0f) > 0.005f) {
                                    g_st.live_arc_rate_active = 1u;
                                }
                                if (g_cfg.log_actions != 0) {
                                    LogLine("[VAULT_AIR_BLEND] style=%u s2:0x%08X->0x%08X u=%.2f t_rem=%.3fs rate=%.2fx h=%.2fm dz=%+.2fm",
                                            static_cast<unsigned>(v_style), old_s2_alias, entry_alias,
                                            static_cast<double>(u_now), static_cast<double>(t_rem_true),
                                            static_cast<double>(blend_rate),
                                            static_cast<double>(g_st.live_arc_ab_horiz),
                                            static_cast<double>(g_st.live_arc_ab_dz));
                                }
                            } else {
                                g_st.rt_vault_air_blend_armed = 0u;
                            }
                        }
                    }
                }
            }
        }
    }

    // v4.35 LT High-to-Low parabolic Z-pop update (native clips untouched; tapers cleanly to 0 at landing tau=1!)
    if (g_st.lt_drop_pop_active != 0 && g_st.arc_orig_s1_act == 0) {
        const uint32_t ac = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x24);
        if (ac == 0) return;
        const uint32_t own = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ac) + 0x08u);
        if (own != g_st.pEntity) return;
        const uint32_t arc_u32 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x10u);
        if (arc_u32 == 0) { g_st.lt_drop_pop_active = 0; return; }
        uint8_t* arc_st = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(arc_u32));
        if (*reinterpret_cast<const uint32_t*>(arc_st + 0x1E8u) != g_st.lt_drop_s1_alias ||
            *reinterpret_cast<const uint32_t*>(arc_st + 0x1ECu) != g_st.lt_drop_s2_alias ||
            g_st.lt_drop_total_dur <= 0.05f) {
            g_st.lt_drop_pop_active = 0;
            return;
        }
        const float dt = ReadHumanAirDt();
        const float bow_rate = (g_st.live_arc_rate_active != 0 && std::fabs(g_st.live_arc_play_rate - 1.0f) > 0.005f)
            ? g_st.live_arc_play_rate : 1.0f;
        g_st.lt_drop_elapsed += dt * bow_rate;
        float tau = g_st.lt_drop_elapsed / g_st.lt_drop_total_dur;
        if (tau < 0.0f) tau = 0.0f;
        if (tau > 1.0f) tau = 1.0f;
        const float f_bow = 4.0f * (1.0f - tau);
        if (std::fabs(g_st.lt_drop_out_bow_x) > 1e-4f || std::fabs(g_st.lt_drop_out_bow_y) > 1e-4f) {
            *reinterpret_cast<float*>(arc_st + 0xE0u) = g_st.lt_drop_orig_res_x + f_bow * g_st.lt_drop_out_bow_x;
            *reinterpret_cast<float*>(arc_st + 0xE4u) = g_st.lt_drop_orig_res_y + f_bow * g_st.lt_drop_out_bow_y;
        }
        if (g_st.lt_drop_pop_h > 0.01f) {
            *reinterpret_cast<float*>(arc_st + 0xE8u) = g_st.lt_drop_orig_res_z + f_bow * g_st.lt_drop_pop_h;
        }
        if (tau >= 1.0f) g_st.lt_drop_pop_active = 0;
        return;
    }

    if (g_st.arc_orig_s1_act == 0 || g_st.arc_orig_s2_act == 0 || g_st.arc_flip_host_alias == 0) return;
    const uint32_t action_comp = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x24);
    if (action_comp == 0) return;
    const uint32_t owner_ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(action_comp) + 0x08u);
    if (owner_ent != g_st.pEntity) return;

    const uint32_t cur_alias = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x64);
    bool in_stage1 = (cur_alias == g_st.arc_orig_s1_alias);
    const bool in_stage2 = (cur_alias == g_st.arc_flip_host_alias);
    if (!in_stage1 && !in_stage2) return;

    const uint32_t arc_state_u32 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x10u);
    if (arc_state_u32 == 0) return;
    uint8_t* arc_state = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(arc_state_u32));
    if (*reinterpret_cast<const uint32_t*>(arc_state + 0x1E8u) != g_st.arc_orig_s1_alias ||
        *reinterpret_cast<const uint32_t*>(arc_state + 0x1ECu) != g_st.arc_flip_host_alias) {
        return;
    }

    const float d_s1 = g_st.arc_orig_d_s1;
    const float d_s2 = g_st.arc_orig_d_s2;
    const float t_orig = d_s1 + d_s2;
    const float t_arc = g_st.arc_total_dur;
    const float t_pushoff = g_st.arc_pushoff_dur;
    if (!(d_s1 > 0.04f && d_s2 > 0.05f && t_arc > 0.05f)) return;

    // v5.54 / v6.19 (Pass 96M): Flip Mid-Air Geometry Freeze Root Fix (never false-abort during native Beat-1 Stage 1!).
    if (!in_stage1 && g_st.arc_is_vault_f == 0u && g_st.arc_lof_handoff_done_f == 0u &&
        (g_base == 0u || IsSafeReadablePtr(human_in_air_esi, 0x1E0u))) {
        const uint8_t f1d3 = *reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x1D3u);
        const bool is_any_flip_host = IsIgnoreGravityFlipHost(g_st.arc_flip_host_alias) ||
                                      (g_st.arc_flip_host_alias == ALIAS_HOST_F1_27) ||
                                      (g_cfg.flip3_alias != 0u && g_st.arc_flip_host_alias == g_cfg.flip3_alias);
        if ((f1d3 & 0x04u) != 0u) {
            g_st.arc_spline_bit4_seen = 1u;
        } else if (g_st.arc_spline_bit4_seen != 0u && is_any_flip_host) {
            const float tau_ab = std::clamp(g_st.arc_wall_elapsed / t_arc, 0.0f, 1.0f);
            const uint32_t ab_host = g_st.arc_flip_host_alias;
            const uint8_t ab_open = g_st.arc_open_flat;
            if (g_cfg.log_actions != 0) {
                LogLine("[FLIP_ABORT] reason=geom_contact_bit4 host=0x%08X tau=%.2f open=%u",
                        ab_host, static_cast<double>(tau_ab), static_cast<unsigned>(ab_open));
            }
            if (g_cfg.log_sequence_trace != 0) {
                char det[96];
                std::snprintf(det, sizeof(det), "geom_contact_bit4 tau=%.2f open=%u",
                              static_cast<double>(tau_ab), static_cast<unsigned>(ab_open));
                EmitSequenceTraceEvent("FLIP_ABORT", ab_host, 0x006D79A0u, g_st.census_solve_seq, 0, det);
            }
            // v5.55: Call vanilla HumanInAir::AbortToFall (+0x006D3130 -> ClearArc +0x006CF250) so [arc_state+0x219/0x21A]
            // are cleared cleanly (skipping +0x006D6CE5 SampleActionRoot forever on the 0x21 fall — fixes +0x001B47F6 crash!),
            // PhysMover flags +0x523..0x528 are zeroed, vz is clamped <= 0, and 0x21 Fall blends natively!
            ResetPlayerFlipPlayRateAndArcState(action_comp, true);
            FnAbortHumanInAirToFall fn_abort = g_test_abort_air_to_fall;
            if (fn_abort == nullptr && g_base != 0) {
                fn_abort = reinterpret_cast<FnAbortHumanInAirToFall>(g_base + 0x006D3130u);
            }
            if (fn_abort != nullptr) {
                fn_abort(reinterpret_cast<void*>(static_cast<uintptr_t>(human_in_air_esi)), nullptr);
            }
            *reinterpret_cast<uint8_t*>(arc_state + 0x219u) = 0u;
            *reinterpret_cast<uint8_t*>(arc_state + 0x21Au) = 0u;
            *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x1D2u) &= static_cast<uint8_t>(~0x10u);
            *reinterpret_cast<uint32_t*>(arc_state + 0x1E8u) = 0xFFFFFFFFu;
            *reinterpret_cast<uint32_t*>(arc_state + 0x1ECu) = 0xFFFFFFFFu;
            *reinterpret_cast<uint32_t*>(arc_state + 0x1A0u) = 0xFFFFFFFFu;
            return;
        }
    }

    float dt = 0.0f;
    const uint32_t human_ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x08u);
    if (human_ent == 0) {
        dt = 1.0f / 60.0f;
    } else {
        const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ent) + 0x108u);
        const uint32_t p04 = (p108 != 0) ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u) : 0u;
        const uint32_t p5c = (p04 != 0) ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p04) + 0x5Cu) : 0u;
        if (p5c != 0) dt = *reinterpret_cast<const float*>(static_cast<uintptr_t>(p5c) + 0x638u);
    }
    if (!std::isfinite(dt) || dt < 0.0f) dt = 0.0f;
    if (dt > 0.10f) dt = 0.10f;

    const float prev_w = g_st.arc_wall_elapsed;
    const float next_w_raw = prev_w + dt;
    g_st.arc_wall_elapsed = next_w_raw;
    float next_w = (next_w_raw < t_arc) ? next_w_raw : t_arc;
    if (next_w < 0.0f) next_w = 0.0f;
    float tau = next_w / t_arc;
    if (tau < 0.0f) tau = 0.0f;
    if (tau > 1.0f) tau = 1.0f;

    // Havok Capsule Tuck strictly for active Layer-4 Flips (ZERO capsule shrink on VAULT_CARRY_ARC or post-handoff LOF!)
    if (g_st.arc_is_vault_f == 0u && g_st.arc_lof_handoff_done_f == 0u) {
        UpdatePlayerFlipCapsule(human_ent, tau);
    }

    // v6.18 (Pass 96L): Tall-Drop Flip -> Leap of Faith Eagle Pose Cross-Fade (Option A: real >=10m 0x23A949B2 LOF only!).
    // Triggers at ~68% of the Flip (right before standing upright, matching open-arms eagle orientation!) with >=0.35s
    // remaining, using 10296's eased 0.35s AROLLBROLL blend into 0x23A949B2 at ~48% (hdz=-0.15->+0.27m, 1.26m eagle span,
    // ZERO 180-deg upside-down whip-back!) -> ACR natively flows into 0x23A949B5 deep swan-dive with 0.000m haycart lock!
    if (!in_stage1 && g_st.arc_is_vault_f == 0u &&
        g_st.arc_is_lof_flip_f != 0u && g_st.arc_lof_handoff_done_f == 0u) {
        const float flip_el = next_w - g_st.arc_lof_flip_start_w;
        const float flip_dur = (g_st.arc_lof_flip_dur > 0.30f && g_st.arc_lof_flip_dur < 1.60f)
                                   ? g_st.arc_lof_flip_dur : 0.90f;
        const float t_rem_lof = t_arc - next_w;
        if (flip_el >= (flip_dur * 0.68f) && t_rem_lof >= 0.35f) {
            FnFindActionForTest fn_find = ResolveFindActionFn();
            FnSubmitAction fn_sub = g_test_submit_action;
            FnResetWeights fn_rst_w = g_test_reset_weights;
            FnSetWeight fn_set_w = g_test_set_weight;
            if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
            if (fn_rst_w == nullptr && g_base != 0) fn_rst_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
            if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
            constexpr uint32_t kLofStage2Alias = 0x23A949B2u;
            void* lof_act_ptr = SafeFindAction(action_comp, kLofStage2Alias, fn_find);
            if (lof_act_ptr != nullptr && fn_sub != nullptr) {
                RestorePlayerFlipCapsule();
                ApplyHostAutoBlendFlag(lof_act_ptr, false);
                if (g_base == 0u || IsSafeReadablePtr(human_in_air_esi, 0x1E0u)) {
                    *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x1D2u) &= static_cast<uint8_t>(~0x10u);
                }
                [[maybe_unused]] const uint32_t prev_host = g_st.arc_flip_host_alias;
                *reinterpret_cast<uint32_t*>(arc_state + 0x1ECu) = kLofStage2Alias;
                *reinterpret_cast<uint32_t*>(arc_state + 0x380u) = 0x80000000u;
                *reinterpret_cast<uint32_t*>(frame_ebp - 0x64) = kLofStage2Alias;
                *reinterpret_cast<uint32_t*>(frame_ebp - 0xD8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(lof_act_ptr));
                g_st.arc_flip_host_alias = kLofStage2Alias;
                g_st.arc_lof_handoff_done_f = 1u;

                void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
                const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                fn_sub(comp_ptr, nullptr, kLofStage2Alias, 0, 0, ch_mask);
                const uint16_t w_cnt_orig = static_cast<uint16_t>(g_st.arc_orig_s2_weights_view.count_flags & 0x3FFFu);
                if (EnsureActionCompReadyOrEvict(action_comp) && w_cnt_orig > 0u && w_cnt_orig <= kMaxArcBlendWeights) {
                    if (fn_rst_w != nullptr) fn_rst_w(comp_ptr, nullptr, 0);
                    if (fn_set_w != nullptr) {
                        for (uint16_t wi = 0; wi < w_cnt_orig; ++wi) {
                            if (g_st.arc_orig_s2_weights_buf[wi] > 0.001f) {
                                fn_set_w(comp_ptr, nullptr, wi, g_st.arc_orig_s2_weights_buf[wi], 0);
                            }
                        }
                    }
                }
                SafeSetLayerPlayRate(action_comp, 1.0f);
                const float raw_lof_dur = SafeGetTotalDuration(action_comp);
                // Seek to ~48% of 0x23A949B2 (exact open-arms eagle wingspan onset, skipping head-first 0..33%!)
                const float seek_lof = (raw_lof_dur > 0.30f && raw_lof_dur < 10.0f)
                                           ? (raw_lof_dur * 0.48f) : 0.45f;
                SafeSetCurrentTime(action_comp, seek_lof);
                if (g_cfg.log_actions != 0) {
                    LogLine("[FLIP_TO_LOF] host:0x%08X->0x23A949B2 tau=%.2f el=%.2f/%.2fs t_rem=%.2fs seek=%.2fs",
                            prev_host, static_cast<double>(tau),
                            static_cast<double>(flip_el), static_cast<double>(flip_dur),
                            static_cast<double>(t_rem_lof), static_cast<double>(seek_lof));
                }
            }
        }
    }

    // v5.29: Smooth Point-C Overhead Grab Handoff during B -> C Vault Carry (arc_is_vault_f == 2u):
    //   - Native dive-to-hang target (orig_s2 == 0x0121A149/51): cross-fades at tau >= 0.62 once Vault push-off finishes.
    //   - Player holds B mid-carry (midair_dive_req_ticks > 0 or forced_hang_enable != 0): pivots at tau >= 0.35.
    //   Keeps arc_flip_host_alias synced to dive_alias so RouteSampleActionRootHelper preserves 0.000m spline lock!
    if (!in_stage1 && g_st.arc_is_vault_f == 2u && g_st.arc_vault_grab_handoff_f == 0u) {
        const bool target_is_grab = IsMidAirDiveAlias(g_st.arc_vault_orig_s2_alias);
        const bool user_wants_grab = (g_st.midair_dive_req_ticks > 0u || g_st.forced_hang_enable != 0u);
        const bool do_grab_blend = (target_is_grab && tau >= 0.62f) || (user_wants_grab && tau >= 0.35f);
        if (do_grab_blend) {
            const uint32_t dive_alias = SelectMidAirDiveAlias(g_st.arc_vault_orig_s2_alias);
            FnFindActionForTest fn_find = ResolveFindActionFn();
            FnSubmitAction fn_sub = g_test_submit_action;
            FnResetWeights fn_rst_w = g_test_reset_weights;
            FnSetWeight fn_set_w = g_test_set_weight;
            if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
            if (fn_rst_w == nullptr && g_base != 0) fn_rst_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
            if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
            void* dive_act_ptr = SafeFindAction(action_comp, dive_alias, fn_find);
            if (dive_act_ptr != nullptr && fn_sub != nullptr) {
                ApplyHostAutoBlendFlag(dive_act_ptr, false);
                if (g_base == 0u || IsSafeReadablePtr(human_in_air_esi, 0x1E0u)) {
                    *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x1D2u) &= static_cast<uint8_t>(~0x10u);
                }
                const uint32_t prev_host = g_st.arc_flip_host_alias;
                *reinterpret_cast<uint32_t*>(arc_state + 0x1ECu) = dive_alias;
                *reinterpret_cast<uint32_t*>(arc_state + 0x380u) = 0x80000000u;
                *reinterpret_cast<uint32_t*>(frame_ebp - 0x64) = dive_alias;
                *reinterpret_cast<uint32_t*>(frame_ebp - 0xD8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(dive_act_ptr));
                g_st.arc_flip_host_alias = dive_alias;
                g_st.arc_vault_grab_handoff_f = 1u;
                g_st.midair_dive_active = 1u;
                g_st.midair_dive_req_ticks = 0u;

                void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
                const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                fn_sub(comp_ptr, nullptr, dive_alias, 0, 0, ch_mask);
                const int calm_idx = (g_st.presolve_ab_dz >= 0.85f) ? 8 : 1;
                const int raw_idx = SelectMidAirDiveWeightIndex(g_st.presolve_ab_horiz, g_st.presolve_ab_dz);
                const int w_idx = (tau >= 0.58f) ? calm_idx : raw_idx;
                if (EnsureActionCompReadyOrEvict(action_comp)) {
                    if (fn_rst_w != nullptr) fn_rst_w(comp_ptr, nullptr, 0);
                    if (fn_set_w != nullptr) fn_set_w(comp_ptr, nullptr, w_idx, 1.0f, 0);
                }
                float t_rem = (t_arc > next_w) ? (t_arc - next_w) : 0.20f;
                if (t_rem < 0.20f) t_rem = 0.20f;
                float raw_dur = SafeGetTotalDuration(action_comp);
                if (!(raw_dur > 0.10f && raw_dur < 3.0f)) raw_dur = 0.40f;
                float dive_rate = raw_dur / t_rem;
                if (dive_rate < 0.70f) dive_rate = 0.70f;
                if (dive_rate > 1.00f) dive_rate = 1.00f;
                SafeSetLayerPlayRate(action_comp, dive_rate);
#ifndef ACR_TESTER_BUILD
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_CARRY_GRAB] host:0x%08X->0x%08X corner=%d tau=%.2f t_rem=%.2fs rate=%.2fx",
                            prev_host, dive_alias, w_idx, static_cast<double>(tau),
                            static_cast<double>(t_rem), static_cast<double>(dive_rate));
                }
#else
                (void)prev_host;
#endif
            }
        } else {
            // v5.73: Single-owner vault exit duration (Kong #6610 = 0.400s, Dash = 0.433s, 360 = 0.567s)
            // Once the vault exit clip reaches its natural end with >=60ms of flight left, cross-fade cleanly (flags=0,
            // 1.00x) into the saved original airborne landing clip (arc_vault_orig_s2_alias) while keeping 0.000m spline lock!
            const uint8_t vs_c = (g_st.arc_vault_style >= 1u && g_st.arc_vault_style <= 3u) ? g_st.arc_vault_style : 1u;
            const float exit_dur = GetVaultExitDurSec(vs_c);
            const uint32_t orig_s2 = g_st.arc_vault_orig_s2_alias;
            if (next_w >= (exit_dur - 0.025f) && (t_arc - next_w) >= 0.06f &&
                orig_s2 != 0u && orig_s2 != g_st.arc_flip_host_alias) {
                FnFindActionForTest fn_find = ResolveFindActionFn();
                FnSubmitAction fn_sub = g_test_submit_action;
                FnResetWeights fn_rst_w = g_test_reset_weights;
                FnSetWeight fn_set_w = g_test_set_weight;
                if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
                if (fn_rst_w == nullptr && g_base != 0) fn_rst_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
                if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
                void* orig_act_ptr = SafeFindAction(action_comp, orig_s2, fn_find);
                if (orig_act_ptr != nullptr && fn_sub != nullptr) {
                    ApplyHostAutoBlendFlag(orig_act_ptr, false);
                    *reinterpret_cast<uint32_t*>(arc_state + 0x1ECu) = orig_s2;
                    *reinterpret_cast<uint32_t*>(arc_state + 0x380u) = 0x80000000u;
                    *reinterpret_cast<uint32_t*>(frame_ebp - 0x64) = orig_s2;
                    *reinterpret_cast<uint32_t*>(frame_ebp - 0xD8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(orig_act_ptr));
                    g_st.arc_flip_host_alias = orig_s2;
                    g_st.arc_vault_grab_handoff_f = 2u;
                    void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
                    const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                    fn_sub(comp_ptr, nullptr, orig_s2, 0, 0, ch_mask);
                    const uint16_t w_cnt_orig = static_cast<uint16_t>(g_st.arc_orig_s2_weights_view.count_flags & 0x3FFFu);
                    if (EnsureActionCompReadyOrEvict(action_comp) && w_cnt_orig > 0u && w_cnt_orig <= kMaxArcBlendWeights) {
                        if (fn_rst_w != nullptr) fn_rst_w(comp_ptr, nullptr, 0);
                        if (fn_set_w != nullptr) {
                            for (uint16_t wi = 0; wi < w_cnt_orig; ++wi) {
                                if (g_st.arc_orig_s2_weights_buf[wi] > 0.001f) {
                                    fn_set_w(comp_ptr, nullptr, wi, g_st.arc_orig_s2_weights_buf[wi], 0);
                                }
                            }
                        }
                    }
                    SafeSetLayerPlayRate(action_comp, 1.0f);
                }
            }
        }
    }
    const float f_bow = 4.0f * (1.0f - tau);
    if (std::fabs(g_st.arc_out_bow_x) > 1e-4f || std::fabs(g_st.arc_out_bow_y) > 1e-4f) {
        *reinterpret_cast<float*>(arc_state + 0xE0u) = g_st.arc_orig_res_x + f_bow * g_st.arc_out_bow_x;
        *reinterpret_cast<float*>(arc_state + 0xE4u) = g_st.arc_orig_res_y + f_bow * g_st.arc_out_bow_y;
    }
    *reinterpret_cast<float*>(arc_state + 0xE8u) = g_st.arc_orig_res_z + f_bow * g_st.arc_pop_height;
    const bool lock_world_yaw = (g_st.arc_wall_rebound_align == 1u);

    // v6.19 (Pass 96M): Direct 0.000m Beat-1 -> Beat-2 Stage-1 -> Flip Hot-Swap!
    // On tall 30m LOF arcs, Stage 1 (0x23A949B7 #6043) is 1.67s long while t_pushoff is 0.26s.
    // Faking [ebp-0x40]=1.0 & [ebp-0x30]=d_s1 jumped t_norm from 0.09 -> 0.61 (+15m 1-frame teleport -> stutter + FLIP_ABORT!).
    // Instead, submit the Flip directly with smooth 0.15s eased AROLLBROLL cross-fade, update [ebp-0x64]/[ebp-0xD8],
    // and fall straight into continuous Stage-2 math (t_norm = tau, exact 0.000m continuity across Beat 1 -> Beat 2!).
    if (in_stage1 && next_w_raw >= t_pushoff) {
        FnFindActionForTest fn_find = ResolveFindActionFn();
        FnSubmitAction fn_sub = g_test_submit_action;
        FnResetWeights fn_rst_w = g_test_reset_weights;
        FnSetWeight fn_set_w = g_test_set_weight;
        if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
        if (fn_rst_w == nullptr && g_base != 0) fn_rst_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
        if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
        void* flip_act_ptr = SafeFindAction(action_comp, g_st.arc_flip_host_alias, fn_find);
        if (flip_act_ptr != nullptr && fn_sub != nullptr) {
            float ov = next_w_raw - t_pushoff;
            if (ov < 0.0f) ov = 0.0f;
            if (ov > dt) ov = dt;
            g_st.arc_s2_overflow_dt = ov;
            ApplyHostAutoBlendFlag(flip_act_ptr, false);
            if (g_base == 0u || IsSafeReadablePtr(human_in_air_esi, 0x1E0u)) {
                *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(human_in_air_esi) + 0x1D2u) &= static_cast<uint8_t>(~0x10u);
            }
            void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
            const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
            fn_sub(comp_ptr, nullptr, g_st.arc_flip_host_alias, 0, 0, ch_mask);
            if (EnsureActionCompReadyOrEvict(action_comp)) {
                if (fn_rst_w != nullptr) fn_rst_w(comp_ptr, nullptr, 0);
                if (fn_set_w != nullptr) fn_set_w(comp_ptr, nullptr, 0, 1.0f, 0);
            }
            float raw_dur_b2 = 0.0f, seek_b2 = 0.0f, rate_b2 = 1.0f;
            ApplyFlipPlayRateAndSeek(action_comp, g_st.arc_flip_host_alias, ov, &raw_dur_b2, &seek_b2, &rate_b2);
            g_st.arc_lof_flip_start_w = next_w;
            *reinterpret_cast<uint32_t*>(frame_ebp - 0x64) = g_st.arc_flip_host_alias;
            *reinterpret_cast<uint32_t*>(frame_ebp - 0xD8) = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(flip_act_ptr));
            in_stage1 = false;
            if (g_cfg.log_actions != 0) {
                LogLine("[%s] s1=0x%08X->host=0x%08X t=%.2fs/%.2fs rate=%.2fx dur=%.2fs",
                        (g_st.arc_is_lof_flip_f != 0u) ? "LOF_BEAT2_FLIP" : "SWING_BEAT2_FLIP",
                        g_st.arc_orig_s1_alias, g_st.arc_flip_host_alias,
                        static_cast<double>(next_w), static_cast<double>(t_arc),
                        static_cast<double>(rate_b2), static_cast<double>(g_st.arc_target_vis_dur));
            }
        }
    }

    if (in_stage1 && next_w_raw < t_pushoff) {
        float u_s1 = (g_st.arc_tau_split > 1e-4f) ? (tau / g_st.arc_tau_split) : 0.995f;
        if (u_s1 < 0.0f) u_s1 = 0.0f;
        if (u_s1 > 0.995f) u_s1 = 0.995f;
        *reinterpret_cast<float*>(frame_ebp - 0x38) = d_s1;
        *reinterpret_cast<float*>(frame_ebp - 0x3C) = (t_pushoff > prev_w) ? (t_pushoff - prev_w) : 0.0f;
        *reinterpret_cast<float*>(frame_ebp - 0x30) = tau * t_orig;
        *reinterpret_cast<float*>(frame_ebp - 0x40) = u_s1;
        *reinterpret_cast<float*>(frame_ebp - 0xB4) = lock_world_yaw ? 1.0f : u_s1;
    } else if (in_stage1) {
        float ov = next_w_raw - t_pushoff;
        if (ov < 0.0f) ov = 0.0f;
        if (ov > dt) ov = dt;
        g_st.arc_s2_overflow_dt = ov;
        SetArcEndMatrixMode(arc_state, tau);
        *reinterpret_cast<float*>(frame_ebp - 0x38) = d_s1;
        *reinterpret_cast<float*>(frame_ebp - 0x3C) = d_s1 + dt - tau * t_orig;
        *reinterpret_cast<float*>(frame_ebp - 0x30) = tau * t_orig;
        *reinterpret_cast<float*>(frame_ebp - 0x40) = 1.0f;
        *reinterpret_cast<float*>(frame_ebp - 0xB4) = 1.0f;
    } else {
        SetArcEndMatrixMode(arc_state, tau);
        float u_done = (next_w_raw >= t_arc) ? 1.0f : tau;
        if (u_done < 0.0f) u_done = 0.0f;
        if (next_w_raw < t_arc && u_done > 0.999f) u_done = 0.999f;
        const float rem_w = (t_arc > prev_w) ? (t_arc - prev_w) : 0.0f;
        *reinterpret_cast<float*>(frame_ebp - 0x38) = t_arc;
        *reinterpret_cast<float*>(frame_ebp - 0x3C) = rem_w;
        *reinterpret_cast<float*>(frame_ebp - 0x30) = tau * t_orig - d_s1;
        *reinterpret_cast<float*>(frame_ebp - 0x40) = u_done;
        *reinterpret_cast<float*>(frame_ebp - 0xB4) = lock_world_yaw ? 1.0f : u_done;
    }
}

extern "C" int __cdecl ShouldSkipFlipMidAirGrazeHelper(const uint8_t* human_in_air_esi) {
    if (g_cfg.enabled == 0 || g_cfg.suppress_midair_graze == 0 || human_in_air_esi == nullptr || g_st.pEntity == 0) {
        return 0;
    }
    if (g_st.arc_flip_host_alias == 0 || g_st.arc_is_vault_f != 0u || !(g_st.arc_total_dur > 0.05f)) return 0;
    const uint32_t human_ent = *reinterpret_cast<const uint32_t*>(human_in_air_esi + 0x08u);
    if (human_ent == 0) return 0;
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ent) + 0x108u);
    if (p108 == 0) return 0;
    const uint32_t ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u);
    if (ent != g_st.pEntity) return 0;
    const float tau = g_st.arc_wall_elapsed / g_st.arc_total_dur;
    return (tau < g_cfg.graze_resume_tau) ? 1 : 0;
}

// v5.58/v5.59 (Stage 1C-3): Single-Owner Stride (0) vs Two-Foot (1) Jump Takeoff Selector at existing hook +0x0BBCD3E.
//   - Preserves ROAM vanilla, Wall/Vault/Swing (kind 2/4/5), LOF (0x800), and Haybale arcs untouched.
//   - Verified via 0x0BB3A70 (+0x0BB3A8F..+0x0BB3AED): [ebp-0x170] is a 4x4 start matrix (translation at +0x30 = ebp-0x140),
//     and target_obj ([ebx+0x08]) holds static world pos at +0x00 when [target_obj+0x5C] is null/non-negative (else last_win_pos).
//   - Selects Stride (0 -> 0x0A4C8C0E/0F) for flowing flat/moderate jumps without obstacle clearance,
//     and Two-Foot (1 -> 0x0112B589/AC) for standing/perch, obstacle pops, steep climbs (dz >= 0.85m),
//     high grabs (dz >= 0.65m), and long/deep chasm leaps!
extern "C" uint32_t __cdecl SelectJumpTakeoffKindHelper(uint32_t cur_kind, uint32_t target_type,
                                                        const uint8_t* frame_ebp, const uint8_t* target_obj = nullptr) {
    if (g_cfg.enabled == 0 || g_cfg.jump_takeoff_selector == 0 || cur_kind > 1u ||
        target_type == 0x800u || g_st.haybale_arc_latch_ticks > 0u ||
        (g_st.target_rank_mode == 0u && g_st.active_layer != LAYER_CHASE)) {
        return cur_kind;
    }

    Vec4 start_pos = g_st.player_coords;
    bool have_start = std::isfinite(start_pos.x) && std::isfinite(start_pos.y) && std::isfinite(start_pos.z);
    if (frame_ebp != nullptr && (g_base == 0u || IsSafeReadablePtr(reinterpret_cast<uintptr_t>(frame_ebp - 0x140u), sizeof(Vec4)))) {
        const Vec4* p_start = reinterpret_cast<const Vec4*>(frame_ebp - 0x140u);
        if (std::isfinite(p_start->x) && std::isfinite(p_start->y) && std::isfinite(p_start->z)) {
            start_pos = *p_start;
            have_start = true;
        }
    }

    Vec4 end_pos = {};
    bool have_end = false;
    if (target_obj != nullptr && (g_base == 0u || IsSafeReadablePtr(reinterpret_cast<uintptr_t>(target_obj), 0x60u))) {
        const uint32_t ent_ref = *reinterpret_cast<const uint32_t*>(target_obj + 0x5Cu);
        bool is_static = (ent_ref == 0u);
        if (!is_static && (g_base == 0u || IsSafeReadablePtr(static_cast<uintptr_t>(ent_ref), 0x0Cu))) {
            const int32_t ref_flag = *reinterpret_cast<const int32_t*>(static_cast<uintptr_t>(ent_ref) + 8u);
            is_static = (ref_flag >= 0);
        }
        if (is_static) {
            const Vec4* p_end = reinterpret_cast<const Vec4*>(target_obj);
            if (std::isfinite(p_end->x) && std::isfinite(p_end->y) && std::isfinite(p_end->z)) {
                end_pos = *p_end;
                have_end = true;
            }
        }
    }
    if (!have_end && g_st.last_win_valid != 0u &&
        g_st.tick_counter >= g_st.last_win_tick && (g_st.tick_counter - g_st.last_win_tick) <= 12u &&
        std::isfinite(g_st.last_win_pos.x) && std::isfinite(g_st.last_win_pos.y) && std::isfinite(g_st.last_win_pos.z)) {
        end_pos = g_st.last_win_pos;
        have_end = true;
    }

    float horiz = 0.0f;
    float dz = 0.0f;
    if (have_start && have_end) {
        const float dx = end_pos.x - start_pos.x;
        const float dy = end_pos.y - start_pos.y;
        const float raw_h = std::sqrt(dx * dx + dy * dy);
        const float raw_dz = end_pos.z - start_pos.z;
        if (std::isfinite(raw_h) && raw_h < 30.0f && std::isfinite(raw_dz) && std::fabs(raw_dz) < 30.0f) {
            horiz = raw_h;
            dz = raw_dz;
        }
    }

    PhysMoverTelemetry tel{};
    ReadPlayerPhysMoverTelemetry(g_st.pPlayerHuman, &tel);
    const float flow_min = (g_st.on_nso_f != 0u) ? 3.20f : 2.60f;
    float hspd = (tel.valid && std::isfinite(tel.hspd)) ? tel.hspd : 0.0f;
    // On ground->air transition ticks, PhysMover vel can briefly read 0.00 even while ACR's native solver already
    // classified a running takeoff (cur_kind==0); fall back to tracked peak speed or flow_min so running strides aren't vetoed!
    if (hspd < 0.05f && cur_kind == 0u && g_st.stick_pushed_f != 0u) {
        hspd = (std::isfinite(g_st.anim_track_hspd_peak) && g_st.anim_track_hspd_peak >= flow_min)
                   ? g_st.anim_track_hspd_peak : flow_min;
    }

    // v6.00 / v6.18 (Pass 96L): Keep smooth running Stride (kind=0 -> 0x0A4C8C0E/0F) for targeted moving jumps,
    // crate climbs (dz <= +1.50m), and medium gaps (horiz <= 4.00m); use TWO_FOOT (kind=1 -> 0x0112B589/AC) for
    // standing/slow takeoffs, perched low-speed hops, steep drops (dz < -1.10m), tall climbs (dz > +1.50m),
    // big chasm leaps (horiz > 4.00m), AND untargeted flat-ground manual jumps (flat_ground_open_jump_f != 0)!
    const bool is_flat_manual_open = (g_st.flat_ground_open_jump_f != 0u) ||
                                     (!have_end && g_st.has_locked_target == 0u &&
                                      (g_st.manual_jump_pulse_ticks > 0u || g_st.a_press_jump_f != 0u ||
                                       g_st.freeform_enable != 0u));
    const bool is_high_to_low_drop = have_start && have_end && (dz < -1.10f);
    const bool is_big_gap_or_climb = have_start && have_end && (horiz > 4.00f || dz > 1.50f);
    const bool is_moving_freerun = (g_st.stick_pushed_f != 0u) && (hspd >= 1.20f);
    const bool is_standing_or_slow_perch = !is_moving_freerun || (g_st.on_nso_f != 0u && hspd < 2.20f);
    const bool want_two_foot = is_standing_or_slow_perch || is_high_to_low_drop ||
                               is_big_gap_or_climb || is_flat_manual_open;

    const uint32_t chosen = want_two_foot ? 1u : 0u;
    if (g_cfg.log_actions != 0 && chosen != cur_kind) {
        LogLine("[TAKEOFF_SEL] kind=%u->%u (%s) h=%.2fm dz=%+.2fm spd=%.2f flat=%u drop=%u ttype=0x%X",
                cur_kind, chosen, chosen ? "TWO_FOOT" : "STRIDE",
                static_cast<double>(horiz), static_cast<double>(dz), static_cast<double>(hspd),
                is_flat_manual_open ? 1u : 0u, is_high_to_low_drop ? 1u : 0u, target_type);
    }
    return chosen;
}

// v5.58/v5.59 ([A-23]): Single-owner context gate for Arno crouch-shuffle landing.
// Only triggers when physically earned: Vaults, High Drops (>= ShuffleMinDropHeight), High Flips, or High Jumps.
// Routine low drops, curbs, step-offs, and flat running hops bypass into clean upright locomotion!
static bool ShouldPlayCrouchShuffleLanding(bool was_flip_air, float* out_drop, const char** out_reason) {
    float eff_drop = (std::isfinite(g_st.drop_height) && g_st.drop_height > 0.0f) ? g_st.drop_height : 0.0f;
    if (g_st.air_z_tracked_f != 0u && std::isfinite(g_st.air_peak_z) && std::isfinite(g_st.player_coords.z)) {
        const float z_drop = g_st.air_peak_z - g_st.player_coords.z;
        if (z_drop > eff_drop) eff_drop = z_drop;
    }
    float air_rise = 0.0f;
    if (g_st.air_z_tracked_f != 0u && std::isfinite(g_st.air_peak_z) && std::isfinite(g_st.air_entry_z)) {
        air_rise = std::max(0.0f, g_st.air_peak_z - g_st.air_entry_z);
    }
    if (out_drop) *out_drop = eff_drop;

    const float min_drop = (g_cfg.shuffle_min_drop_height >= 0.40f && g_cfg.shuffle_min_drop_height <= 6.00f)
                               ? g_cfg.shuffle_min_drop_height : 3.00f;
    const bool from_vault = (g_st.vault_land_smooth_f != 0u) || (g_st.vault_to_fall_f != 0u) ||
                            (g_st.vault_crouch_shuffle_handoff_ticks > 0u &&
                             g_st.vault_crouch_shuffle_style >= 1u && g_st.vault_crouch_shuffle_style <= 3u);
    if (g_st.vault_land_smooth_f == 2u) g_st.vault_land_smooth_f = 0u;  // v5.91: Consume #170 handoff token once at OnLand (+0x06C3B8C)
    // v6.13 (Pass 95C-3): Only genuinely high drops (>= min_drop 3.00m, tall vaults >= 3.00m, or tall flips >= 2.40m)
    // earn the heavy crouch-impact landing (0x6D200160/61). Eliminates routine 1.5..2.5m jump ground-shake & speed drop!
    if (from_vault) {
        if (eff_drop >= min_drop) {
            if (out_reason) *out_reason = "vault";
            return true;
        }
        if (out_reason) *out_reason = "vault_low_upright";
        return false;
    }
    if (eff_drop >= min_drop) {
        if (out_reason) *out_reason = "high_drop";
        return true;
    }
    if ((was_flip_air || g_st.trick_used_this_air != 0u) &&
        (eff_drop >= 2.40f || air_rise >= 2.40f)) {
        if (out_reason) *out_reason = "high_flip";
        return true;
    }
    if (out_reason) *out_reason = "low_routine";
    return false;
}

static void ClearShuffleRunOutState(uint32_t action_comp, bool arm_blend_grace) {
    g_st.shuffle_runout_phase = 0u;
    g_st.shuffle_runout_ticks = 0u;
    g_st.shuffle_runout_drop = 0.0f;
    if (g_st.vault_crouch_shuffle_style >= 13u) {
        g_st.vault_crouch_shuffle_style = 0u;
        g_st.vault_crouch_shuffle_handoff_ticks = 0u;
    }
    if (arm_blend_grace && g_st.shuffle_bypass_blend_ticks < 6u) {
        g_st.shuffle_bypass_blend_ticks = 6u;
    }
    if (action_comp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
        g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
        g_st.roll_rate_active == 0 && g_st.vault_wide_rate_active == 0 &&
        g_st.crouch_on == 0) {
        SafeSetLayerPlayRate(action_comp, 1.0f);
    }
}

// v5.58/v5.59 ([A-23]): Single-owner earned shuffle run-out driver (called once per tick from UnityRouterTick).
//   Phase 1 (OnLand grace <= 6t while HumanGround::OnEnter clears on_air_f): Rebalances 0x6D200160/61 weights so
//            moderate high drops don't slam into #5802's 0.16 m/s brake, then enters Phase 2 once grounded.
//   Phase 2 (10t = ~165ms): Authentic crouch-absorb, then smoothly hands off to 0x6D200162/63 (ExtraFields=Null, AutoBlend ON)
//                           BEFORE 0x6D200160's dead-stop tail & broken ACTBLENDTYPE_NONE ActionTransition!
//   Phase 3 (7t = ~117ms, <=44% of 267ms clip): Smooth stand-up stride-out, then AutoBlend directly into upright running!
static void StepEarnedShuffleRunOut(uint32_t action_comp) {
    if (g_st.shuffle_runout_phase == 0u) return;
    const bool reorient_cancel = IsLandingStickReorienting();
    const bool hard_interrupted = (g_st.on_hang_f != 0u || g_st.on_vault_f != 0u ||
                                   g_st.on_nso_f != 0u || g_st.on_hide_f != 0u || g_st.roll_active != 0u ||
                                   g_st.combat_ticks > 0 || g_st.crouch_on != 0u || g_st.stick_pushed_f == 0u ||
                                   reorient_cancel);
    if (hard_interrupted) {
        if (reorient_cancel && g_cfg.log_actions != 0) {
            LogLine("[SHUFFLE_RUNOUT] cancel_reorient phase=%u dot=%.2f",
                    static_cast<unsigned>(g_st.shuffle_runout_phase), static_cast<double>(g_st.stick_fwd_dot));
        }
        ClearShuffleRunOutState(action_comp, reorient_cancel);
        return;
    }
    if (g_st.shuffle_runout_phase == 1u) {
        // HumanInAir::OnLand (+0x06C3B8C) submits 0x6D200160/61 while on_air_f is still 1 for 1-2 ticks until
        // HumanGround::OnEnter clears it; wait up to 6 ticks before applying Phase-1 rebalance instead of cancelling!
        if (g_st.on_air_f != 0u) {
            if (++g_st.shuffle_runout_ticks > 6u) {
                ClearShuffleRunOutState(action_comp, false);
            }
            return;
        }
    } else if (g_st.on_air_f != 0u) {
        ClearShuffleRunOutState(action_comp, false);
        return;
    }

    const bool is_sprint = (g_st.target_rank_mode == 2u || g_st.active_layer == LAYER_CHASE);
    const bool is_jog = (!is_sprint && g_st.target_rank_mode == 1u);
    const int gait_slot = is_sprint ? 2 : (is_jog ? 1 : 0);

    FnSubmitAction fn_sub = g_test_submit_action;
    FnResetWeights fn_rst = g_test_reset_weights;
    FnSetWeight    fn_set = g_test_set_weight;
    if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
    if (fn_rst == nullptr && g_base != 0) fn_rst = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
    if (fn_set == nullptr && g_base != 0) fn_set = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);

    if (g_st.shuffle_runout_phase == 1u) {
        // Phase 1: Rebalance 0x6D200160/61 soft[0..2] vs hard[3..5] on first grounded tick after HumanInAir::OnLand
        if (action_comp != 0u && EnsureActionCompReadyOrEvict(action_comp) && fn_rst != nullptr && fn_set != nullptr) {
            const float min_d = (g_cfg.shuffle_min_drop_height >= 0.40f && g_cfg.shuffle_min_drop_height <= 6.00f)
                                    ? g_cfg.shuffle_min_drop_height : 2.20f;
            const float d = g_st.shuffle_runout_drop;
            const float t = std::clamp((d - min_d) / 2.00f, 0.0f, 1.0f);
            const float hard_w = 0.25f + 0.50f * t;  // 0.25 @ min_d -> 0.50 @ min_d+1.0m -> 0.75 @ >=min_d+2.0m
            void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
            fn_rst(comp_ptr, nullptr, 0);
            fn_set(comp_ptr, nullptr, gait_slot, 1.0f - hard_w, 0);
            fn_set(comp_ptr, nullptr, gait_slot + 3, hard_w, 0);
        }
        g_st.shuffle_runout_phase = 2u;
        g_st.shuffle_runout_ticks = 0u;
        return;
    }

    if (g_st.shuffle_runout_phase == 2u) {
        if (++g_st.shuffle_runout_ticks < 6u) return;
        const uint32_t out_b = (g_st.shuffle_runout_foot_r != 0u) ? 0x6D200163u : 0x6D200162u;
        FnFindActionForTest ff = ResolveFindActionFn();
        void* act_b = (ff != nullptr)
                          ? SafeFindAction(action_comp, out_b, ff)
                          : reinterpret_cast<void*>(1);
        if (act_b == nullptr || fn_sub == nullptr || action_comp == 0u || !EnsureActionCompReadyOrEvict(action_comp)) {
            ClearShuffleRunOutState(action_comp, true);
            return;
        }
        if (ff != nullptr) ApplyHostAutoBlendFlag(act_b, false);
        void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
        const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
        // Set phase=3 BEFORE re-entrant SubmitAction(out_b) so inner hook passes straight through cleanly!
        g_st.shuffle_runout_phase = 3u;
        g_st.shuffle_runout_ticks = 7u;
        fn_sub(comp_ptr, nullptr, out_b, 0, 0, ch_mask);
        if (EnsureActionCompReadyOrEvict(action_comp)) {
            if (fn_rst != nullptr) fn_rst(comp_ptr, nullptr, 0);
            if (fn_set != nullptr) {
                fn_set(comp_ptr, nullptr, gait_slot, 1.0f, 0);
            }
            // v5.71: Track B 0x6D200162/63 clips are now true 1.00x speed -> play at pure 1.00x across all gaits!
            const float run_rate = 1.00f;
            if (std::fabs(run_rate - 1.0f) > 0.01f) {
                SafeSetLayerPlayRate(action_comp, run_rate);
            }
        }
        if (g_cfg.log_actions != 0) {
            LogLine("[SHUFFLE_RUNOUT] handoff -> 0x%08X gait=%d drop=%.2fm",
                    out_b, gait_slot, static_cast<double>(g_st.shuffle_runout_drop));
        }
        return;
    }

    if (g_st.shuffle_runout_phase == 3u) {
        if (g_st.shuffle_runout_ticks > 0u) --g_st.shuffle_runout_ticks;
        if (g_st.shuffle_runout_ticks == 0u) {
            ClearShuffleRunOutState(action_comp, true);
        }
    }
}

// ---------------------------------------------------------------------------
// 3. Clean v4.0 SubmitAction Alias Router (+0x0180D30)
// ---------------------------------------------------------------------------
extern "C" uint32_t __cdecl RouteSubmittedAliasHelper(
    uint32_t ecx_comp,
    uint32_t owner_entity,
    uint32_t in_alias,
    uint32_t ret_addr
) {
    if (g_cfg.enabled == 0) return in_alias;
    if (g_st.pEntity == 0 || owner_entity == 0 || owner_entity != g_st.pEntity) return in_alias;

    if (g_st.pPlayerActionComp != ecx_comp) {
        g_st.pPlayerHuman = 0;
        g_st.flip_capsule_active = 0;
        g_st.flip_capsule_last_w = 0.0f;
        ResetPlayerFlipPlayRateAndArcState(0, true);
        g_st.pPlayerActionComp = ecx_comp;
        if (g_cfg.log_actions != 0) {
            LogLine("[ENTITY] Matched Player Entity=0x%08X ActionComp=0x%08X", owner_entity, ecx_comp);
        }
    }

    const uint32_t rva = (g_base != 0 && ret_addr >= g_base) ? static_cast<uint32_t>(ret_addr - g_base) : ret_addr;
    const uint32_t prev_alias = g_st.last_alias;
    g_st.last_alias = in_alias;

    if (IsNonGroundAlias(in_alias)) {
        g_st.nonground_ticks = 900;
    } else if (in_alias == ALIAS_LOCO_FAN) {
        g_st.nonground_ticks = 0;
    }

    // Combat Layer Detection (Layer 1)
    if (IsCombatAlias(in_alias) || rva == 0x14CE611u || rva == 0x150F484u || rva == 0x14F9108u) {
        if (g_st.combat_ticks == 0 && g_cfg.log_actions != 0) {
            LogLine("[COMBAT] ON alias=0x%08X ret=+0x%X", in_alias, rva);
        }
        g_st.combat_ticks = static_cast<uint16_t>(g_cfg.combat_hold_ticks);
    }

    if (g_cfg.log_all_aliases != 0) {
        static uint32_t last_logged = 0;
        if (in_alias != last_logged) {
            last_logged = in_alias;
            LogLine("[ALIAS] 0x%08X ret=+0x%X", in_alias, rva);
        }
    }

    // Crouch safety (v4.42 Pass 7 Bugs 4 & 5):
    //   - Proper ASLR-safe EXE caller check (prevents ASI self-submits from misclassifying as EXE!)
    //   - Partial-body overlays never cancel crouch_on or leak crouch play rate
    //   - Genuine non-loco EXE interrupts ALWAYS restore layer play rate to 1.0f cleanly!
    const bool from_game_exe = (g_base != 0) ? (ret_addr >= g_base && rva < 0x2A00000u)
                                             : (rva != 0u && rva < 0x2A00000u);
    // v6.15 (Pass 95C-5): HumanLedge / HumanHangFree Vault-Host Floor-Fall Shield (ALL layers incl. ROAM!):
    // Repurposed 10298 vault host slots (#6610 0x8E83C41E, #218 0x8B2A017C, #220/#221 0x98F78DA5, #148 0x01B70FA9,
    // #149/#150/#5951/#151 0x01C3217A..D) have ACTDISPMODE_FROMAI + IgnoreGravity=True. If Anvil's HumanLedge
    // natively submits one outside HumanVault (e.g. live v6.14 r313 rva=0x67CFEB ROAM HANG_F -> 0x8E83C41E -> vz=-106 m/s
    // straight through the floor!), remap it immediately to its 100% untouched vanilla sibling (or clean skip for fall)!
    if (from_game_exe && g_st.on_vault_f == 0u && g_st.vault_wide_finish_phase == 0u &&
        g_st.presolve_vault_mode == 0u && g_st.on_air_f == 0u &&
        (g_st.on_hang_f != 0u || g_st.on_hang_free_f != 0u || g_st.on_hang_wall_f != 0u)) {
        uint32_t safe_hang_alias = 0u;
        bool skip_hang_vault_host = false;
        if (in_alias == 0x8E83C41Eu) {
            safe_hang_alias = 0x8E83C41Du;  // Untouched vanilla #219 (hangfree_impact_00cm_elbow_tr_climb_hangfree_1lu)
        } else if (in_alias == 0x01B70FA9u || in_alias == 0x01C3217Au || in_alias == 0x01C3217Cu) {
            safe_hang_alias = 0x01C314BDu;  // Untouched vanilla #5721 (hangwall_tr_hangfree_left)
        } else if (in_alias == 0x01C3217Bu || in_alias == 0x01C3217Du) {
            safe_hang_alias = 0x01C314BEu;  // Untouched vanilla #5870 (hangwall_tr_hangfree_right)
        } else if (in_alias == 0x8B2A017Cu || in_alias == 0x98F78DA5u) {
            skip_hang_vault_host = true;    // Vanilla hangfree->fall: skip FROMAI vault clip so gravity fall runs natively
        }
        if (safe_hang_alias != 0u || skip_hang_vault_host) {
            if (g_cfg.log_actions != 0) {
                LogLine("[HANG_VAULT_HOST_SHIELD] in=0x%08X -> %s(0x%08X) ret=+0x%X",
                        in_alias, skip_hang_vault_host ? "skip" : "remap", safe_hang_alias, rva);
            }
            if (skip_hang_vault_host) {
                g_st.skip_submit = 1;
                return in_alias;
            }
            g_st.last_alias = safe_hang_alias;
            return safe_hang_alias;
        }
    }
    // v5.57: Track whether HumanGround's native state machine is currently inside MoveCycle (0x05923BDB).
    // Recorded BEFORE skip_submit returns because HumanGround still transitions its internal state machine
    // (e.g., entering HumanGround_Hurt 0x31663E94 or MoveCycle 0x05923BDB) even when a visual submit is filtered.
    if (from_game_exe) {
        if (in_alias == ALIAS_LOCO_FAN) {
            g_st.human_in_movecycle_f = 1u;
        } else if (!IsPartialBodyOverlayAlias(in_alias) && !IsOurCrouchAlias(in_alias)) {
            g_st.human_in_movecycle_f = 0u;
        }
    }
    if (IsOurCrouchAlias(in_alias) && in_alias != 0x28A3A8E2u && from_game_exe) {
        g_st.skip_submit = 1;
        return in_alias;
    }
    if (g_st.crouch_on != 0) {
        // v5.44: Shield L3 crouch from wall/pedestrian stumble bumps (same as Roll!) so bumping anything
        // NEVER kicks Ezio out of crouch into a slow walk or stalls the crouch walk loop!
        if (from_game_exe && IsStumbleAlias(in_alias)) {
            g_st.skip_submit = 1;
            return in_alias;
        }
        if (from_game_exe && !IsLocoSubmitSite(rva) && !IsPartialBodyOverlayAlias(in_alias) && in_alias >= 0x10000u &&
            in_alias != ALIAS_LOCO_FAN && in_alias != ALIAS_GROUND_IDLE && !IsLocoStartAlias(in_alias) &&
            !IsOurCrouchAlias(in_alias)) {
            const bool arm_rec = (g_st.on_ground_f != 0 && g_st.roll_active == 0 && g_st.combat_ticks == 0 && !IsNonGroundAlias(in_alias));
            ResetCrouchRuntimeState(ecx_comp);
            g_st.crouch_recover_armed = arm_rec ? 1 : 0;
            g_st.crouch_recover_ticks = 0;
            if (g_cfg.log_actions != 0) LogLine("[CROUCH] interrupted by 0x%08X (ret=+0x%X)", in_alias, rva);
        } else if (g_st.roll_active == 0 && from_game_exe && IsLocoSubmitSite(rva)) {
            // v6.10 (Pass 95A): CrouchTick is the single owner of Arno crouch clip submits (IdleCr/WalkCr/Turn90/180).
            // Never remap HumanGround MoveCycle/LocoStart back to cur_al: re-submitting cur_al resets active WalkCr or
            // mid-turn 90/180 clips back to t=0 and stomps crouch play rate to 1.0x! (human_in_movecycle_f tracked above.)
            g_st.skip_submit = 1;
            return in_alias;
        }
    }

    // v5.33 ([A-22]): Single Roll Owner — NEVER let vanilla landing/ground rolls (0x010DD70B / 0x256801CC / 0x010AD729)
    // or steep-land rolls (0x6E9C702A/B) cancel or stack onto the custom roll (or L3-armed breakfall), and guard
    // FireRollNow while a genuine tall-fall vanilla roll plays so custom + vanilla NEVER double-roll!
    if (from_game_exe && IsVanillaRollAlias(in_alias)) {
        if (g_st.roll_active > 0 || g_st.l3_landing_roll_ticks > 0 || g_st.y_breakfall_armed != 0) {
            g_st.skip_submit = 1;
            if (g_cfg.log_actions != 0) {
                LogLine("[ROLL_SUPPRESS] skipped vanilla roll 0x%08X (ret=+0x%X roll_active=%u l3_buf=%u)",
                        in_alias, rva, static_cast<unsigned>(g_st.roll_active),
                        static_cast<unsigned>(g_st.l3_landing_roll_ticks));
            }
            return in_alias;
        }
        g_st.vanilla_roll_guard_ticks = 42u;
    } else if (from_game_exe && (in_alias == 0x6E9C702Au || in_alias == 0x6E9C702Bu)) {
        if (g_st.roll_active > 0 || g_st.l3_landing_roll_ticks > 0 || g_st.y_breakfall_armed != 0) {
            g_st.skip_submit = 1;
            return in_alias;
        }
        g_st.vanilla_roll_guard_ticks = 30u;
    }

    // v5.44/v5.58 ([A-23]): Clean Earned Crouch-Shuffle Gate & Smooth AutoBlend Locomotion Exit:
    //   - Routine low drops / curbs / flat running hops bypass 0x6D200160/61 into interruptible 0x6D200162/63 (AutoBlend ON).
    //   - Earned high drops / high jumps / flips / vaults stand out smoothly via 0x6D200162/63 (7t = 117ms <= 44% of clip),
    //     deferring ONLY MoveCycle::Tick (0x5F2E28) while moving on ground, and cancelling immediately on any interrupt!
    if (from_game_exe) {
        const bool is_shuffle_alias = (in_alias == 0x6D200160u || in_alias == 0x6D200161u ||
                                       in_alias == 0x6D200162u || in_alias == 0x6D200163u);
        if (g_st.shuffle_runout_phase == 3u && g_st.shuffle_runout_ticks > 0u &&
            in_alias == ALIAS_LOCO_FAN && rva == 0x005F2E28u &&
            g_st.stick_pushed_f != 0u && g_st.on_ground_f != 0u && g_st.on_air_f == 0u &&
            g_st.on_hang_f == 0u && g_st.on_vault_f == 0u && g_st.on_nso_f == 0u &&
            g_st.roll_active == 0u && g_st.combat_ticks == 0 && g_st.crouch_on == 0u) {
            g_st.skip_submit = 1;
            return in_alias;
        }
        if ((g_st.vault_crouch_shuffle_style >= 13u || g_st.shuffle_runout_phase != 0u) &&
            !IsPartialBodyOverlayAlias(in_alias) && !is_shuffle_alias) {
            if (in_alias == ALIAS_LOCO_FAN || IsLocoStartAlias(in_alias)) {
                void* loco_act = SafeFindAction(ecx_comp, in_alias);
                if (loco_act != nullptr) ApplyHostAutoBlendFlag(loco_act, false);
            }
            ClearShuffleRunOutState(ecx_comp, false);
        } else if (g_st.shuffle_bypass_blend_ticks > 0u &&
                   (in_alias == ALIAS_LOCO_FAN || IsLocoStartAlias(in_alias))) {
            void* loco_act = SafeFindAction(ecx_comp, in_alias);
            if (loco_act != nullptr) ApplyHostAutoBlendFlag(loco_act, false);
            g_st.shuffle_bypass_blend_ticks = 0u;
        }
    }

    // v5.38/v5.44/v5.58 ([A-23]): Earned Crouch-Shuffle Gate & Vault/Landing Handoff:
    //   - Vault moving exits ALREADY end in fse_canon crouch -> hand off directly into 0x6D200162 (_b, ExtraFields=Null,
    //     AutoBlend ON, soft+rise blend) & unified 7t stand-up run-out (zero double-crouch, zero 0.16 m/s stall!).
    //   - Stationary vault exit keeps calm 0x6D200160 slot [3] @ 1.00x.
    //   - Ground HumanInAir::OnLand (+0x06C3B8C) 0x6D200160/61 & wait-stop landings gate via ShouldPlayCrouchShuffleLanding():
    //     low drops / curbs / flat hops -> 0x6D200162/63 (interruptible upright AutoBlend!);
    //     high drops / high jumps / high flips / vaults -> 0x6D200160/61 + unified Phase 1->2->3 smooth run-out!
    if (from_game_exe) {
        const bool was_flip_air_pre = (g_st.arc_flip_host_alias != 0 && g_st.arc_is_vault_f == 0u) ||
                                      (g_st.trick_used_this_air != 0 && IsFlipTrick(g_st.v4_selected_trick));

        // v6.06 (Pass 92): Unfinished Flip -> Compact Mini-Roll Recovery Blend!
        // Strict feet-on-ground landing whitelist ONLY (excludes wall-hang, bar/swing catch, perch/pilotis,
        // haybale/LOF, water/fall, vault, combat, and existing rolls!). If an active spline Flip lands on feet
        // before completing (20% <= flip_pct < 85%), arm flip_unfinished_roll_ticks so UnityRouterTick smoothly
        // blends into a compact 0.98m Arno #5849 mini-roll instead of snapping upright!
        auto IsFlipFeetLandingAlias = [](uint32_t a) -> bool {
            if (a == 0u || IsPlayerWallHangAlias(a) || IsLeapOfFaithAlias(a) ||
                IsVanillaRollAlias(a) || IsOurRollAlias(a) || IsAnyVaultHostAlias(a) ||
                IsCombatAlias(a) || IsPartialBodyOverlayAlias(a)) {
                return false;
            }
            switch (a) {
                case 0x6D200160u: case 0x6D200161u: case 0x6D200162u: case 0x6D200163u:
                case 0x6E9C754Au: case 0x6E9C754Bu: case 0x6E9C754Cu: case 0x6E9C754Du:
                case 0x6E9C7557u: case 0x6E9C7558u:
                case 0x6E9C702Au: case 0x6E9C702Bu:
                case 0x0D9971F9u: case 0x0D9971FBu: case 0x0D9971FCu:
                case 0x010DE1FEu: case 0x010DF150u:
                case 0x010DD707u: case 0x010DD708u: case 0x010DD70Au:
                case 0x00000057u: case 0x05923BDBu:
                    return true;
                default:
                    return false;
            }
        };
        auto IsPureGroundTouchdownAlias = [](uint32_t a) -> bool {
            switch (a) {
                case 0x6D200160u: case 0x6D200161u: case 0x6D200162u: case 0x6D200163u:
                case 0x6E9C754Au: case 0x6E9C754Bu: case 0x6E9C754Cu: case 0x6E9C754Du:
                case 0x6E9C7557u: case 0x6E9C7558u:
                case 0x6E9C702Au: case 0x6E9C702Bu:
                    return true;
                default:
                    return false;
            }
        };
        if (g_st.arc_flip_host_alias != 0u && g_st.arc_is_vault_f == 0u &&
            g_st.arc_lof_handoff_done_f == 0u && g_st.arc_is_lof_flip_f == 0u &&
            in_alias != g_st.arc_flip_host_alias && IsFlipFeetLandingAlias(in_alias) &&
            g_st.on_hang_f == 0u && g_st.on_nso_f == 0u && g_st.on_vault_f == 0u &&
            g_st.on_hide_f == 0u && g_st.combat_ticks == 0u &&
            g_st.roll_active == 0u && g_st.l3_landing_roll_ticks == 0u &&
            g_st.y_breakfall_armed == 0u && g_st.vanilla_roll_guard_ticks == 0u) {
            float raw_d = (g_st.flip_clip_raw_dur > 0.05f) ? g_st.flip_clip_raw_dur : SafeGetTotalDuration(ecx_comp);
            if (!(raw_d > 0.05f && raw_d < 10.0f)) {
                raw_d = (g_st.arc_flip_host_alias == ALIAS_HOST_F3_96) ? 0.533333f : 0.866667f;
            }
            float cur_t = SafeGetCurrentTime(ecx_comp);
            if (!(cur_t > 0.001f && cur_t <= raw_d + 0.05f)) {
                cur_t = g_st.flip_clip_start_t + g_st.arc_wall_elapsed * g_st.flip_clip_rate;
            }
            const float flip_pct = (raw_d > 0.05f) ? (cur_t / raw_d) : 1.0f;
            if (flip_pct >= 0.20f && flip_pct < 0.68f) {
                g_st.flip_unfinished_roll_ticks = 14u;
                if (g_cfg.log_actions != 0) {
                    LogLine("[FLIP_MINI_ROLL_ARM] host=0x%08X land=0x%08X pct=%.0f%% (t=%.2f/%.2fs)",
                            g_st.arc_flip_host_alias, in_alias, static_cast<double>(flip_pct * 100.0f),
                            static_cast<double>(cur_t), static_cast<double>(raw_d));
                }
                // v6.10 (Pass 95A): Suppress the 31ms (1..2 tick) pure ground landing flash (0x6D200160..63) so
                // the tucked mid-air flip pose blends directly into UnityRouterTick's mini-roll with zero pop!
                if (IsPureGroundTouchdownAlias(in_alias)) {
                    ResetPlayerFlipPlayRateAndArcState(ecx_comp, true);
                    ClearShuffleRunOutState(ecx_comp, false);
                    g_st.skip_submit = 1;
                    return in_alias;
                }
            }
        }
        // v6.10 (Pass 95A): Same zero-flash suppression for armed mid-air L3/Y breakfall rolls on pure ground touchdown!
        if ((g_st.l3_landing_roll_ticks > 0u || g_st.y_breakfall_armed != 0u) &&
            g_st.roll_active == 0u && g_st.on_hang_f == 0u && g_st.on_nso_f == 0u &&
            g_st.on_vault_f == 0u && g_st.on_hide_f == 0u && g_st.combat_ticks == 0 &&
            IsPureGroundTouchdownAlias(in_alias)) {
            ClearShuffleRunOutState(ecx_comp, false);
            g_st.skip_submit = 1;
            return in_alias;
        }

        // v5.88 (Pass 74): Single-owner gait-weighted submit for BOTH upright 0x0D9971FB/FC stride-outs
        // (10296 slot[0]=Walk 0.933s, slot[1]=Jog 0.800s, slot[2]=Sprint 0.533s — prevents 933ms 2.0m/s Walk crawl!)
        // and stationary 0x6D200162/63 soft landings. Optional seek_sec skips initial crouch dip straight into running!
        auto SubmitWeightedSoftRunout = [&](uint32_t out_alias, float seek_sec = 0.0f) -> uint32_t {
            FnFindActionForTest ff = ResolveFindActionFn();
            void* out_act = (ff != nullptr)
                                ? SafeFindAction(ecx_comp, out_alias, ff)
                                : reinterpret_cast<void*>(1);
            if (out_act == nullptr) return 0u;
            if (ff != nullptr) ApplyHostAutoBlendFlag(out_act, false);
            FnSubmitAction fn_sub = g_test_submit_action;
            FnResetWeights fn_rst = g_test_reset_weights;
            FnSetWeight    fn_set = g_test_set_weight;
            if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
            if (fn_rst == nullptr && g_base != 0) fn_rst = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
            if (fn_set == nullptr && g_base != 0) fn_set = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
            if (fn_sub != nullptr && ecx_comp != 0u && EnsureActionCompReadyOrEvict(ecx_comp)) {
                void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(ecx_comp));
                const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                const int gait_slot = (g_st.target_rank_mode == 2u || g_st.active_layer == LAYER_CHASE) ? 2
                                    : ((g_st.target_rank_mode == 1u) ? 1 : 0);
                fn_sub(comp_ptr, nullptr, out_alias, 0, 0, ch_mask);
                if (EnsureActionCompReadyOrEvict(ecx_comp)) {
                    if (fn_rst != nullptr) fn_rst(comp_ptr, nullptr, 0);
                    if (fn_set != nullptr) fn_set(comp_ptr, nullptr, gait_slot, 1.0f, 0);
                    if (seek_sec > 0.005f) {
                        SafeSetCurrentTime(ecx_comp, seek_sec);
                    }
                }
                g_st.skip_submit = 1;
            }
            return out_alias;
        };

        auto FireDirectVaultLocoExit = [&](uint32_t src_alias, [[maybe_unused]] const char* tag) -> uint32_t {
            [[maybe_unused]] const uint8_t st_log = g_st.vault_crouch_shuffle_style;
            if (g_st.vault_chain_pending_ticks > 0u) {
                g_st.vault_crouch_shuffle_handoff_ticks = 0u;
                g_st.vault_crouch_shuffle_style = 0u;
                return src_alias;
            }
            // v6.17 (Pass 96A): Unify BOTH running & standstill vault mounts onto smooth upright ALIAS_GROUND_IDLE
            // (0x00000057, 200ms, AutoBlend=ON, flags=0) — matching Roll->Running & Vault->Standstill!
            // Previously stick=1 in LT/RT diverted to 0x6D200162/63 seeked to 0.14s/0.18s (jumping straight into a
            // 7.06 m/s crouched landing-burst!). Upright 0x00000057 @ 0.15s (~50ms / 3f) cross-fades cleanly into
            // live MoveCycle (0x05923BDB) with zero crouch dip, zero speed snap, and zero deadstop!
            const bool is_moving = (g_st.stick_pushed_f != 0u);
            uint32_t sub_ret = 0u;
            {
                const uint32_t out_alias = ALIAS_GROUND_IDLE;
                FnFindActionForTest ff = ResolveFindActionFn();
                void* out_act = (ff != nullptr) ? SafeFindAction(ecx_comp, out_alias, ff) : reinterpret_cast<void*>(1);
                if (out_act != nullptr) {
                    if (ff != nullptr) ApplyHostAutoBlendFlag(out_act, false);
                    FnSubmitAction fn_sub = g_test_submit_action;
                    if (fn_sub == nullptr && g_base != 0) fn_sub = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
                    if (fn_sub != nullptr && ecx_comp != 0u && EnsureActionCompReadyOrEvict(ecx_comp)) {
                        void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(ecx_comp));
                        const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                        fn_sub(comp_ptr, nullptr, out_alias, 0, 0, ch_mask);
                        if (EnsureActionCompReadyOrEvict(ecx_comp)) {
                            SafeSetCurrentTime(ecx_comp, is_moving ? 0.15f : 0.10f);
                        }
                        g_st.skip_submit = 1;
                    }
                    sub_ret = out_alias;
                }
            }
            if (sub_ret == 0u) {
                g_st.vault_crouch_shuffle_handoff_ticks = 0u;
                g_st.vault_crouch_shuffle_style = 0u;
                return src_alias;
            }
            g_st.ezio_fse_entry_seen_ticks = 0u;
            g_st.vanilla_roll_guard_ticks = 24u;
            g_st.block_edge_prime_loop_f = 1;
            if (g_st.landing_open_leap_guard_ticks < 12u) g_st.landing_open_leap_guard_ticks = 12u;
            g_st.vault_crouch_shuffle_handoff_ticks = 0u;
            g_st.vault_crouch_shuffle_style = 0u;
            g_st.vault_strip_roll_tr_ticks = 45u;  // Strip stale 0x082FB27C (GF#6279) PassoverToRoll transition on MoveCycle/Stop!
            g_st.shuffle_runout_phase = 0u;
            g_st.shuffle_runout_ticks = 0u;
            g_st.shuffle_bypass_blend_ticks = 6u;
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_LOCO_HANDOFF] %s=0x%08X -> live=0x%08X stick=%u mode=%u style=%u",
                        tag, src_alias, sub_ret,
                        static_cast<unsigned>(g_st.stick_pushed_f),
                        static_cast<unsigned>(g_st.target_rank_mode), static_cast<unsigned>(st_log));
            }
            return sub_ret;
        };

        const bool shuffle_armed = (g_st.vault_crouch_shuffle_handoff_ticks > 0u &&
                                    g_st.vault_crouch_shuffle_style >= 1u && g_st.vault_crouch_shuffle_style <= 3u);
        const bool is_ezio_fse_entry =
            (in_alias == 0x248E9730u || in_alias == 0x248E9731u || in_alias == 0x39193BBBu ||
             in_alias == 0x7B1C6014u || in_alias == 0x7B1C6015u || in_alias == 0x479293F3u);
        if (is_ezio_fse_entry) {
            if (shuffle_armed) {
                return FireDirectVaultLocoExit(in_alias, "ezio_slip");
            } else {
                g_st.ezio_fse_entry_seen_ticks = 45u;
            }
        } else if (in_alias == 0x0A4CAAC5u || in_alias == 0x0A4CAAC6u ||
                   in_alias == 0x0D9971FBu || in_alias == 0x0D9971FCu) {
            const bool is_clean_mount_vault = (in_alias == 0x0A4CAAC5u || in_alias == 0x0A4CAAC6u);
            if (shuffle_armed) {
                return FireDirectVaultLocoExit(in_alias, "in");
            } else if (is_clean_mount_vault && g_st.vault_wide_last_tick != 0u &&
                       (g_st.tick_counter - g_st.vault_wide_last_tick) <= 20u) {
                return FireDirectVaultLocoExit(in_alias, "mount_fb");
            } else if (!is_clean_mount_vault && g_st.ezio_fse_entry_seen_ticks > 0u) {
                g_st.ezio_fse_entry_seen_ticks = 0u;
                const uint32_t out_u = (g_st.stick_pushed_f != 0)
                                           ? ((in_alias == 0x0D9971FCu) ? 0x6D200163u : 0x6D200162u)
                                           : ALIAS_GROUND_IDLE;
                const uint32_t sub_ret = (g_st.stick_pushed_f != 0)
                                             ? SubmitWeightedSoftRunout(out_u, 0.08f)
                                             : [&]() -> uint32_t {
                                                   FnFindActionForTest ff = ResolveFindActionFn();
                                                   void* out_act = (ff != nullptr)
                                                                       ? SafeFindAction(ecx_comp, out_u, ff)
                                                                       : reinterpret_cast<void*>(1);
                                                   if (out_act == nullptr) return 0u;
                                                   if (ff != nullptr) ApplyHostAutoBlendFlag(out_act, false);
                                                   return out_u;
                                               }();
                if (sub_ret != 0u) {
                    if (g_cfg.log_actions != 0) {
                        LogLine("[SHUFFLE_DEDUPE] in=0x%08X -> upright_w=0x%08X stick=%u",
                                in_alias, sub_ret, static_cast<unsigned>(g_st.stick_pushed_f));
                    }
                    return sub_ret;
                }
            }
        } else if (rva == 0x006C3B8Cu && (in_alias == 0x6D200160u || in_alias == 0x6D200161u) &&
                   g_st.roll_active == 0 && g_st.l3_landing_roll_ticks == 0 && g_st.y_breakfall_armed == 0 &&
                   g_st.flip_unfinished_roll_ticks == 0u) {
            if (g_st.flip_playrate_active != 0) {
                ResetPlayerFlipPlayRateAndArcState(ecx_comp, true);
            }
            float eff_drop = 0.0f;
            const char* reason = "low_routine";
            const bool earned = ShouldPlayCrouchShuffleLanding(was_flip_air_pre, &eff_drop, &reason);
            FnFindActionForTest ff = ResolveFindActionFn();
            // v6.04 / v6.13: Only brake to in-place absorb (0x0D9971F9) when actively pulling back (>=120 deg)
            // OR after a genuine high drop (>=2.20m) with a sheer cliff right at +1.10m ahead!
            const bool reorienting = IsLandingStickReorienting();
            const bool edge_cliff = !reorienting && (eff_drop >= 2.20f) && IsLandingNearRoofEdgeDrop();
            if (reorienting || edge_cliff) {
                const uint32_t stop_alias = 0x0D9971F9u;
                void* stop_act = (ff != nullptr)
                                     ? SafeFindAction(ecx_comp, stop_alias, ff)
                                     : reinterpret_cast<void*>(1);
                if (stop_act != nullptr) {
                    if (ff != nullptr) ApplyHostAutoBlendFlag(stop_act, false);
                    g_st.shuffle_runout_phase = 0u;
                    g_st.shuffle_runout_ticks = 0u;
                    g_st.shuffle_bypass_blend_ticks = 6u;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[LAND_BRAKE] in=0x%08X -> 0x%08X drop=%.2fm reason=%s dot=%.2f",
                                in_alias, stop_alias, static_cast<double>(eff_drop),
                                reorienting ? "reorient" : "roof_edge", static_cast<double>(g_st.stick_fwd_dot));
                    }
                    return stop_alias;
                }
            }
            if (!earned) {
                // v6.13 (Pass 95C-3): Route routine moving landings (<3.00m) to light upright 0x6D200162/63
                // (267ms RT @ 6.86 m/s, 333ms LT @ 3.97 m/s, seek=0.08s -> ~190..250ms, ZERO ground shake,
                // ZERO 800ms LT 0x0D9971FB 0.34 m/s drag!)
                const uint32_t out_b = (in_alias == 0x6D200161u) ? 0x6D200163u : 0x6D200162u;
                const uint32_t sub_ret = SubmitWeightedSoftRunout(out_b, (g_st.stick_pushed_f != 0u) ? 0.08f : 0.09f);
                if (sub_ret != 0u) {
                    g_st.shuffle_runout_phase = 0u;
                    g_st.shuffle_runout_ticks = 0u;
                    g_st.shuffle_bypass_blend_ticks = 6u;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[SHUFFLE_BYPASS] in=0x%08X -> 0x%08X drop=%.2fm flat=%u (%s)",
                                in_alias, sub_ret, static_cast<double>(eff_drop),
                                static_cast<unsigned>(g_st.last_jump_was_flat_open_f), reason);
                    }
                    return sub_ret;
                }
            } else {
                if (void* act_a = SafeFindAction(ecx_comp, in_alias, ff)) {
                    ApplyHostAutoBlendFlag(act_a, false);
                }
                g_st.shuffle_runout_phase = 1u;
                g_st.shuffle_runout_ticks = 0u;
                g_st.shuffle_runout_foot_r = (in_alias == 0x6D200161u) ? 1u : 0u;
                g_st.shuffle_runout_drop = eff_drop;
                if (g_cfg.log_actions != 0) {
                    LogLine("[SHUFFLE_EARNED] in=0x%08X drop=%.2fm (%s)",
                            in_alias, static_cast<double>(eff_drop), reason);
                }
            }
        } else if ((in_alias == 0x6E9C754Au || in_alias == 0x6E9C754Cu || in_alias == 0x6E9C7557u ||
                    in_alias == 0x6E9C702Au || in_alias == 0x6E9C702Bu) &&
                   g_cfg.momentum_land_max_height > 0.0f && g_st.stick_pushed_f != 0 &&
                   g_st.target_rank_mode != 0u && g_st.v4_vanilla_target_f == 0 &&
                   g_st.roll_active == 0 && g_st.l3_landing_roll_ticks == 0 && g_st.y_breakfall_armed == 0 &&
                   g_st.flip_unfinished_roll_ticks == 0u &&
                   std::isfinite(g_st.drop_height) && g_st.drop_height <= g_cfg.momentum_land_max_height + 0.01f &&
                   !IsLandingStickReorienting() && !(g_st.drop_height >= 2.20f && IsLandingNearRoofEdgeDrop())) {
            if (g_st.flip_playrate_active != 0) {
                ResetPlayerFlipPlayRateAndArcState(ecx_comp, true);
            }
            float eff_drop = 0.0f;
            const char* reason = "low_routine";
            const bool earned = ShouldPlayCrouchShuffleLanding(was_flip_air_pre, &eff_drop, &reason);
            const bool right_foot = (in_alias != 0x6E9C754Au && in_alias != 0x6E9C702Au);
            const uint32_t fwd_alias = earned ? (right_foot ? 0x6D200161u : 0x6D200160u)
                                              : (right_foot ? 0x6D200163u : 0x6D200162u);
            if (!earned) {
                const uint32_t sub_ret = SubmitWeightedSoftRunout(fwd_alias, 0.08f);
                if (sub_ret != 0u) {
                    g_st.shuffle_runout_phase = 0u;
                    g_st.shuffle_runout_ticks = 0u;
                    g_st.shuffle_bypass_blend_ticks = 6u;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[MOMENTUM_LAND] wait_stop=0x%08X -> out=0x%08X drop=%.2fm earned=0 (%s)",
                                in_alias, sub_ret, static_cast<double>(eff_drop), reason);
                    }
                    return sub_ret;
                }
            } else {
                FnFindActionForTest ff = ResolveFindActionFn();
                void* out_act = (ff != nullptr)
                                    ? SafeFindAction(ecx_comp, fwd_alias, ff)
                                    : reinterpret_cast<void*>(1);
                if (out_act != nullptr) {
                    if (ff != nullptr) ApplyHostAutoBlendFlag(out_act, false);
                    g_st.shuffle_runout_phase = 1u;
                    g_st.shuffle_runout_ticks = 0u;
                    g_st.shuffle_runout_foot_r = right_foot ? 1u : 0u;
                    g_st.shuffle_runout_drop = eff_drop;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[MOMENTUM_LAND] wait_stop=0x%08X -> out=0x%08X drop=%.2fm earned=1 (%s)",
                                in_alias, fwd_alias, static_cast<double>(eff_drop), reason);
                    }
                    return fwd_alias;
                }
            }
        }
    }

    // Roll safety: drop loco during roll body, ignore pedestrian bumps, immediately clean up on ANY jump/wall/ledge/air/combat interrupt!
    // v6.13 (Pass 95C-3): Also cancel immediately on 0x0112B589/AC, 0x040C793D, 0x01157C6B, rva==0xBBCFAD, & WallRunUp
    // so RollTick NEVER submits 0x00000057 over an active HumanInAir jump takeoff (fixes floating stuck-in-air soft-lock!).
    if (g_st.roll_active > 0) {
        const bool is_combat_interrupt = IsCombatAlias(in_alias) ||
            rva == 0x14CE611u || rva == 0x150F484u || rva == 0x14F9108u;
        const bool is_jump_or_wall_interrupt =
            (rva == 0x00BBCFADu) ||
            in_alias == 0x0A4C8C0Eu || in_alias == 0x0A4C8C0Fu ||
            in_alias == 0x0112B589u || in_alias == 0x0112B5ACu ||
            in_alias == 0x040C793Du || in_alias == 0x01157C6Bu ||
            in_alias == 0x00000021u || IsWallRunUpAlias(in_alias);
        if (is_jump_or_wall_interrupt ||
            IsAirLandingOrCatchAlias(in_alias) || IsLedgeAlias(in_alias) || is_combat_interrupt) {
            g_st.roll_ledge_seen = 1;
            CancelRollNow(ecx_comp);
        } else if (g_st.roll_age < g_st.roll_body_ticks && rva != 0u && IsLocoSubmitSite(rva)) {
            g_st.skip_submit = 1;
            return in_alias;
        } else if (g_cfg.roll_ignore_bump != 0 && IsStumbleAlias(in_alias)) {
            g_st.skip_submit = 1;
            g_st.roll_bump_seen = 1;
            return in_alias;
        }
    }

    // Snapshot active flip state BEFORE ResetPlayerFlipPlayRateAndArcState clears arc fields!
    const bool was_flip_air = (g_st.arc_flip_host_alias != 0 && g_st.arc_is_vault_f == 0u) ||
                              (g_st.trick_used_this_air != 0 && IsFlipTrick(g_st.v4_selected_trick));

    // Reset Arc PlayRate & Capsule whenever a non-overlay non-host alias takes over
    // (preserve live_arc_active while still playing live_arc_s1_alias / live_arc_s2_alias!)
    if (!IsPartialBodyOverlayAlias(in_alias) && in_alias != g_st.arc_flip_host_alias) {
        const bool is_live_non_trick_arc = (g_st.live_arc_active != 0 && g_st.arc_flip_host_alias == 0 &&
                                            (in_alias == g_st.live_arc_s1_alias || in_alias == g_st.live_arc_s2_alias));
        if (!is_live_non_trick_arc) {
            ResetPlayerFlipPlayRateAndArcState(ecx_comp, in_alias != g_st.arc_orig_s1_alias);
        }
    }

    // v4.84/v5.73: Preserve #168 Wide-Surface Vault-to-Feet & Double-Kong (incl. mirrored L/R vault hosts!),
    // and restore play rate + clear state immediately if any unrelated non-overlay clip takes over!
    if (!IsPartialBodyOverlayAlias(in_alias) &&
        (g_st.vault_wide_finish_phase != 0u || g_st.vault_wide_rate_active != 0u)) {
        const bool is_vault_wide_clip =
            IsAnyVaultHostAlias(in_alias) ||
            in_alias == 0x09A0A7E1u || in_alias == 0x09A0A7E2u;
        if (!is_vault_wide_clip) {
            ResetVaultWideFinishState(ecx_comp);
        }
    }

    // Restored RT-Only Upward Wall-Run Boost (10297_-_HumanWalling upward clips)
    // v4.42 Pass 4: Never boost/hijack wall-run while a Flip is armed (fixes 21% unfired wall-run-eaten flips!)
    // v4.94 / v6.15 (Pass 95C-5): Flush ground takeoff jump/wall-entry pulses ONLY on initial entry (0x00000044)
    // so the ground A press that started the wall-run never double-fires, while a fresh mid-wall-run A press/tap
    // survives across 0x01004122 / 0x00000045 -> instant WallRunEject (+0x162D613) without waiting for a grab!
    if (IsWallRunUpAlias(in_alias)) {
        // v6.19 (Pass 96M): Flush carried ground A press/tap/hold on ANY fresh entry into HumanWallRun
        // (0x00000044, 0x01004122, 0x0100759B, 0x0564BB1D, 0x3BD05B01, etc.), while preserving mid-wall-run
        // transitions (0x00000044 -> 0x01004122 -> 0x00000045) so fresh mid-wall-run A taps survive!
        const bool entering_wallrun_fresh =
            (in_alias == 0x00000044u) ||
            (!IsWallRunUpAlias(prev_alias) && prev_alias != 0x0121847Au);
        if (entering_wallrun_fresh) {
            g_st.manual_jump_pulse_ticks = 0;
            g_st.a_press_jump_f = 0;
            g_st.a_hold_consumed = 1;  // Carried ground A press/hold that started HumanWallRun MUST NOT 180-rebound!
            g_st.wall_entry_grab_ticks = 0;
            g_st.wall_entry_active_f = 0;
            g_st.a_jump_buffer_ticks = 0;
        }
        const bool flip_armed_now = (g_st.trick_intent_ticks > 0 && IsFlipTrick(g_st.v4_selected_trick));
        if (!flip_armed_now && g_st.target_rank_mode == 2 && g_st.v4_vanilla_target_f == 0 &&
            g_cfg.rt_wallrun_play_rate > 1.02f && g_st.arc_flip_host_alias == 0) {
            g_st.wallrun_rate_pending = 2;
            g_st.wallrun_rate_age = 0;
        }
    } else if (!IsPartialBodyOverlayAlias(in_alias) && (g_st.wallrun_boost_active != 0 || g_st.wallrun_rate_pending != 0)) {
        g_st.wallrun_boost_active = 0;
        g_st.wallrun_rate_pending = 0;
        if (g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
            g_st.wall_settle_rate_active == 0 && g_st.roll_rate_active == 0 && g_st.vault_wide_rate_active == 0) {
            SafeSetLayerPlayRate(ecx_comp, 1.0f);
        }
    }

    // v6.23/v6.24 (Pass 96Q/96R): Immediately restore 1.00x the instant an accelerated pull-up/crest or
    // 0x011FFC1A/B wall-eject windup exits into ground / idle / launch arc / climb / any non-boosted alias!
    const bool is_wall_rate_in = (in_alias == 0x3BD06488u || in_alias == 0x0106CFC5u ||
                                  in_alias == 0x0564BB1Eu || in_alias == 0x06E8BD80u ||
                                  in_alias == 0x011FFC1Au || in_alias == 0x011FFC1Bu);
    if (!IsPartialBodyOverlayAlias(in_alias) && g_st.wall_settle_rate_active != 0u && !is_wall_rate_in) {
        RestoreWallSettlePlayRate(ecx_comp);
    }

    // v5.88 (Pass 74): HumanPilotis (post/chimney perch 0x39193BBF / 0x388E97DA / 0xB097D2D8) is a separate
    // Anvil state that doesn't pass through HumanNSO::OnEnter -> clear stale HANG_W and mark on_nso_f=1 cleanly!
    if (in_alias == 0x39193BBFu || in_alias == 0x388E97DAu || in_alias == 0xB097D2D8u) {
        g_st.on_hang_f = 0;
        g_st.on_hang_wall_f = 0;
        g_st.on_hang_free_f = 0;
        g_st.on_air_f = 0;
        g_st.on_ground_f = 0;
        g_st.on_nso_f = 1;
    }

    // Free-Hang Swing alias state transitions (matches proven v3.161 bar chain timing)
    if (in_alias == 0x0292655Bu) {
        g_st.on_hang_f = 0;
        g_st.on_hang_free_f = 0;
        g_st.on_air_f = 1;
    } else if (in_alias == 0xC0001097u) {
        g_st.on_hang_f = 0;
        g_st.on_hang_free_f = 0;
        g_st.swing_launch_latch = 0;
        g_st.swing_charge_kind = SWING_NONE;
        g_st.swing_b_vault_f = 0;
        g_st.swing_self_flip_f = 0;
        g_st.swing_horse_flip_latch = 0;
        g_st.swing_horse_flip_perch_latch = 0;
    } else if (in_alias == 0x02926510u || in_alias == 0x023E0C60u || in_alias == 0x012719F1u) {
        const bool was_free_hang = (g_st.on_hang_free_f != 0);
        g_st.on_air_f = 0;
        g_st.on_ground_f = 0;
        g_st.on_hang_f = 1;
        g_st.on_hang_free_f = 1;
        // v5.61: Only clear swing_launch_latch on a fresh bar catch (!was_free_hang) or fresh dive-catch
        // (0x02926510); preserve armed launches across 0x02926510->0x023E0C60 AND internal 0x012719F1 settles!
        if (!was_free_hang || in_alias == 0x02926510u) {
            g_st.swing_launch_latch = 0;
            g_st.swing_b_vault_f = 0;
        }
    }

    // v4.99/v5.73: Stage-2 Vault Hand-Plant Transition (0x0A4C9776/0x0B5640DB @ HumanInAir +0x06D3D19)
    //              AND Stage-2 Vault Over (0x09A0A7E1/E2 @ HumanVault +0x0679DFC) -> single continuous playthrough
    //              with [B-13] auto L/R mirrored Dash & 360 selection locked Entry -> Over -> Exit!
    const bool vault_tr_in   = (in_alias == 0x0A4C9776u || in_alias == 0x0B5640DBu);
    const bool vault_over_in = (in_alias == 0x09A0A7E1u || in_alias == 0x09A0A7E2u);
    if (!vault_tr_in && !vault_over_in && !IsPartialBodyOverlayAlias(in_alias)) {
        g_st.vault_tr_over_alias = 0u;
    }
    if (vault_tr_in || vault_over_in) {
        const uint32_t latch_age = g_st.tick_counter - g_st.vault_entry_anim_tick;
        const bool latch_ok = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u && latch_age <= 240u);
        const bool site_ok = vault_tr_in
            ? ((g_base == 0) ? (rva == 0x06D3D19u || rva == 0x00500000u) : (rva == 0x06D3D19u))
            : ((g_base == 0) ? (rva == 0x0679DFCu || rva == 0x00500000u) : (rva == 0x0679DFCu));
        if (site_ok) {
            uint8_t style = latch_ok ? g_st.vault_entry_anim_var
                          : ((g_st.v4_vault_variant >= 1u && g_st.v4_vault_variant <= 3u) ? g_st.v4_vault_variant : 0u);
            if (style < 1u || style > 3u) {
                g_st.v4_vault_rng_idx = static_cast<uint8_t>((g_st.v4_vault_rng_idx + 1u) % 3u);
                style = static_cast<uint8_t>(g_st.v4_vault_rng_idx + 1u);
            }
            const bool is_kong_vault_down = (g_st.vault_context_clip == 2u && style == 1u);
            const bool is_kong_ctx = (g_st.vault_context_clip == 1u) || is_kong_vault_down;
            // v6.17 (Pass 96A): Single-owner L/R mirror lock across Entry -> Over -> Exit!
            // VAULT_DIRECT_ENTER, VAULT_DIVE_ARC, and VAULT_AIR_BLEND set vault_mirror_locked_f=1 (surviving
            // VAULT_AIR_ARRIVE's ResetPlayerFlipPlayRateAndArcState!). Only resolve mirror side when no Entry
            // clip has locked it yet (or latch expired >240t) — zero mid-vault L<->R snaps!
            if (!latch_ok) {
                g_st.vault_mirror_locked_f = 0u;
            }
            if (is_kong_ctx) {
                g_st.vault_mirror_f = 0u;
                g_st.vault_mirror_locked_f = 0u;
            } else if (g_st.vault_mirror_locked_f == 0u) {
                g_st.vault_mirror_f = ResolveVaultMirrorSide(style, g_st.player_rotation.x, g_st.player_rotation.y, in_alias);
                g_st.vault_mirror_locked_f = (style == 2u || style == 3u) ? 1u : 0u;
            }
            uint32_t over_alias = GetVaultOverAlias(style, false);
            float base_over_dur = GetVaultOverDurSec(style);
            FnFindActionForTest ff = ResolveFindActionFn();
            void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(ecx_comp));
            void* over_act = nullptr;
            if (is_kong_ctx) {
                over_alias = (g_st.vault_context_clip == 1u) ? ALIAS_VAULT_MANTLE_149 : GetVaultExitAlias(1u, false);
                base_over_dur = (g_st.vault_context_clip == 1u) ? 0.566667f : GetVaultExitDurSec(1u);
                over_act = (ff != nullptr)
                               ? SafeFindAction(ecx_comp, over_alias, ff)
                               : reinterpret_cast<void*>(1);
                if (over_act == nullptr) {
                    g_st.vault_context_clip = 0u;
                    base_over_dur = GetVaultOverDurSec(style);
                    over_act = FindVaultActionWithMirrorFallback(
                        ff, comp_ptr,
                        GetVaultOverAlias(style, false), GetVaultOverAlias(style, true),
                        &over_alias, &g_st.vault_mirror_f);
                }
            } else {
                over_act = FindVaultActionWithMirrorFallback(
                    ff, comp_ptr,
                    GetVaultOverAlias(style, false), GetVaultOverAlias(style, true),
                    &over_alias, &g_st.vault_mirror_f);
            }
            if (over_act != nullptr) {
                if (ff != nullptr) {
                    ApplyHostAutoBlendFlag(over_act, false);
                }
                g_st.vault_entry_anim_var = style;
                g_st.vault_entry_anim_tick = g_st.tick_counter;
                if (vault_over_in) {
                    const uint32_t tr_age = g_st.tick_counter - g_st.vault_tr_over_tick;
                    const bool tr_match = (g_st.vault_tr_over_alias == over_alias && tr_age <= 12u);
                    g_st.vault_tr_over_alias = 0u;

                    bool continue_seamless = false;
                    float rem_sec = base_over_dur;
                    if (tr_match) {
                        const float cur_t = (ecx_comp != 0u) ? SafeGetCurrentTime(ecx_comp) : -1.0f;
                        const float tot_d = (ecx_comp != 0u) ? SafeGetTotalDuration(ecx_comp) : -1.0f;
                        if (tot_d > 0.05f && std::fabs(tot_d - base_over_dur) < 0.12f && cur_t >= 0.0f) {
                            if (cur_t < (tot_d - 0.030f)) {
                                continue_seamless = true;
                                rem_sec = tot_d - cur_t;
                            }
                        } else if (tr_age <= 10u) {
                            const float elapsed_est = static_cast<float>(tr_age) / 60.0f;
                            if (elapsed_est < (base_over_dur - 0.030f)) {
                                continue_seamless = true;
                                rem_sec = base_over_dur - elapsed_est;
                            }
                        }
                    }

                    // v6.11/v6.12: Kong Vault-Down / Roof-Lip plays Kong 2nd half (#6610, 0x8E83C41E) ONCE directly
                    // into Stage-3 glide (ZERO #5951 double-play!). Hold 5 ticks (~83ms) so hands plant cleanly on
                    // the lip before LT probe/auto-hang or seamless Stage-3 glide continuation!
                    const bool kong_down_direct = (g_st.vault_context_clip == 2u && style == 1u &&
                                                   over_alias == GetVaultExitAlias(1u, false));
                    g_st.vault_over_started_f = 1u;
                    g_st.vault_over_ticks = kong_down_direct ? GetVaultStage2OverMaxTicks(1u) : 0u;
                    const float over_rate = GetVaultStage2OverRate(style);
                    const uint8_t half_over = static_cast<uint8_t>(GetVaultStage2OverMaxTicks(style) / 2u);
                    if (kong_down_direct) {
                        g_st.vault_anim_hold_ticks = 5u;
                        g_st.vault_tr_over_alias = over_alias;
                        g_st.vault_tr_over_tick = g_st.tick_counter;
                    } else if (g_st.force_outer_hang_180_f != 0) {
                        g_st.vault_anim_hold_ticks = 0u;
                    } else if (g_st.vault_jump_interrupt_f != 0) {
                        g_st.vault_anim_hold_ticks = half_over;
                    } else {
                        int hold_t = static_cast<int>((rem_sec / over_rate) * 60.0f - 0.5f);
                        if (hold_t < 2) hold_t = 2;
                        if (hold_t > 34) hold_t = 34;
                        g_st.vault_anim_hold_ticks = static_cast<uint8_t>(hold_t);
                    }
                    if (continue_seamless) {
                        g_st.skip_submit = 1;
                    }
                    if (g_cfg.log_actions != 0) {
                        LogLine("[VAULT_ANIM] style=%u (req=%u) in=0x%08X -> out=0x%08X cont=%u rem=%.3fs hold=%ut ret=+0x%X",
                                static_cast<unsigned>(style),
                                static_cast<unsigned>(g_st.v4_vault_variant), in_alias, over_alias,
                                continue_seamless ? 1u : 0u, static_cast<double>(rem_sec),
                                static_cast<unsigned>(g_st.vault_anim_hold_ticks), rva);
                    }
                } else {
                    g_st.vault_tr_over_alias = over_alias;
                    g_st.vault_tr_over_tick = g_st.tick_counter;
                    g_st.vault_anim_hold_ticks = 0u;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[VAULT_TR_ANIM] style=%u (req=%u) in=0x%08X -> out=0x%08X ret=+0x%X",
                                static_cast<unsigned>(style),
                                static_cast<unsigned>(g_st.v4_vault_variant), in_alias, over_alias, rva);
                    }
                }
                return over_alias;
            }
            if (g_cfg.log_actions != 0) LogLine("[VAULT_ANIM_MISS] style=%u alias 0x%08X not mounted -> vanilla", static_cast<unsigned>(style), over_alias);
        } else if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_ANIM_RVA] skip in=0x%08X unexpected ret=+0x%X", in_alias, rva);
        }
    }

    // v5.73 (Phase 1): Smooth native skeletal AutoBlend (disable_auto_blend=false!) across ALL Vault exit bridges:
    //   - 180-deg Vault-to-Hang (0x09A0B647/48/49/4A — fixes v5.36 inverted `true` flag that disabled AutoBlend!)
    //   - Vault-to-Fall (0x0109BB53 / 0x0109B7C8) & Vault-to-Run clean mount (0x0A4CAAC5 / 0x0A4CAAC6)
    // Also resets any active Stage-2/3 playrate cleanly to 1.00x so bridges never inherit accelerated exit speed!
    const bool is_vault_hang_bridge = (in_alias == 0x09A0B647u || in_alias == 0x09A0B648u ||
                                       in_alias == 0x09A0B649u || in_alias == 0x09A0B64Au);
    const bool is_vault_exit_bridge = (in_alias == 0x0109BB53u || in_alias == 0x0109B7C8u ||
                                       in_alias == 0x0A4CAAC5u || in_alias == 0x0A4CAAC6u);
    if (is_vault_hang_bridge || is_vault_exit_bridge) {
        if (g_st.vault_wide_rate_active != 0u) {
            if (ecx_comp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
                g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
                g_st.roll_rate_active == 0 && g_st.crouch_on == 0) {
                SafeSetLayerPlayRate(ecx_comp, 1.0f);
            }
            g_st.vault_wide_rate_active = 0u;
        }
        if (is_vault_hang_bridge) {
            g_st.vault_land_smooth_f = 0u;
        }
        if (void* br_act = SafeFindAction(ecx_comp, in_alias)) {
            ApplyHostAutoBlendFlag(br_act, false);  // AutoBlend ON!
        }
    }

    // v5.36 ([A-25]): Free-Hang Bar Pull-Up (0x0127199E, FROMANIM) stays native FROMANIM + sustains stick!
    // Wall-Hang vaults are now owned by TryDirectWallHangVaultHelper (+0x16FF12B -> HumanVault State 7 upward #149
    // mantle), retiring the broken HumanHang 0x0106D2C5 -> #149 swap that played below the lip without lifting Ezio!
    if (g_st.rb_hang_vault_swap_ticks > 0 && in_alias == 0x0127199Eu) {
        g_st.rb_hang_vault_swap_ticks = 0;
        g_st.roam_bar_vault_latch = 0;
        g_st.roam_hang_vault_latch = 0;
        g_st.vault_hang_sustain_ticks = 14u;
        if (g_cfg.log_actions != 0) {
            LogLine("[HANG_VAULT_BAR] bar pull-up 0x0127199E kept native FROMANIM (zero mismatch!)");
        }
    }

    // v4.22/v4.79/v5.23: Latch dive_beam_f=1 ONLY for native targeted Force-Grab dives (to_swing_0x80 / to_surface_0x40);
    // untargeted [OPEN_IMPULSE] / open_fg_carry AND mid-air A->B [MIDAIR_DIVE] transfers MUST keep dive_beam_f=0
    // so Hook #17 (+0x06D113F) stays active to catch walls/ledges/bars on contact!
    if ((in_alias == 0x0121A149u || in_alias == 0x0121A151u ||
         in_alias == 0x011E555Bu || in_alias == 0x011E555Cu) &&
        g_st.dive_open_untargeted_f == 0 &&
        g_st.midair_dive_active == 0u &&
        (g_st.forced_hang_enable != 0 || g_st.dive_beam_enable != 0 || g_st.dive_beam_far_enable != 0)) {
        g_st.dive_beam_f = 1;
        g_st.dive_beam_air_ticks = 0;
        g_st.dive_beam_ground_ticks = 0;
    }

    if (g_cfg.log_actions != 0 && (g_st.forced_hang_enable != 0 || g_st.dive_beam_f != 0)) {
        const char* dive_tag = nullptr;
        bool is_breakfall_tag = false;
        if (in_alias == 0x0121A149u || in_alias == 0x0121A151u) dive_tag = "to_swing_0x80";
        else if (in_alias == 0x011E555Bu || in_alias == 0x011E555Cu) dive_tag = "to_surface_0x40";
        else if (in_alias == 0x02926510u) dive_tag = "dive_arrive_swing";
        else if (in_alias == 0x8E5444EEu) dive_tag = "dive_arrive_hangwall";
        else if (in_alias == 0x011FF16Au) dive_tag = "dive_arrive_surface";
        else if (in_alias == 0x4C237C80u || in_alias == 0x1F0C22C2u || in_alias == 0xCD6F5E10u) {
            dive_tag = "breakfall_jumpfalling01";
            is_breakfall_tag = true;
        } else if (in_alias == 0x1F0C0C23u || in_alias == 0x1F0C0C2Du ||
                   in_alias == 0x1F0C2EB8u || in_alias == 0x1F0C2EB9u) {
            dive_tag = "breakfall_tr_hang";
            is_breakfall_tag = true;
        }
        if (dive_tag != nullptr) {
            bool emit_log = true;
            if (is_breakfall_tag) {
                if (g_st.last_breakfall_log_tick != ~0u &&
                    (g_st.tick_counter - g_st.last_breakfall_log_tick) < 30u) {
                    emit_log = false;
                } else {
                    g_st.last_breakfall_log_tick = g_st.tick_counter;
                }
            }
            if (emit_log) {
                LogLine("[DIVE_CATCH] submit=0x%08X (%s) fg=%u db=%u air=%u",
                        in_alias, dive_tag,
                        static_cast<unsigned>(g_st.forced_hang_enable),
                        static_cast<unsigned>(g_st.dive_beam_f),
                        static_cast<unsigned>(g_st.on_air_f));
            }
        }
    }

    if (IsPlayerWallHangAlias(in_alias)) {
        g_st.player_wall_hang_latch = 1;
        // v4.47/v5.96 Flip-to-Wall Catch 180 Snap-Off Fix: crisp 4t (67ms) catch guard & flush residual flip takeoff state!
        if (was_flip_air) {
            g_st.flip_wall_catch_guard_ticks = 4;
        }
        if (g_st.wall_trick_pending == 0) {
            g_st.trick_takeoff_ticks = 0;
            g_st.trick_intent_ticks = 0;
            g_st.trick_jump_started = 0;
            g_st.trick_rt_primed = 0;
            g_st.trick_pulse_phase = 0;
        }
    } else if (IsGroundTakeoffAlias(in_alias) || IsAirLandingOrCatchAlias(in_alias) || IsPlayerResetToGroundAlias(in_alias)) {
        if (was_flip_air && IsAirLandingOrCatchAlias(in_alias) &&
            (in_alias == 0x011E555Bu || in_alias == 0x011E555Cu ||
             in_alias == 0x01271631u || in_alias == 0x01271632u ||
             in_alias == 0x01271639u || in_alias == 0x0127163Au || in_alias == 0x0121A8B1u)) {
            g_st.flip_wall_catch_guard_ticks = 4;
        }
        g_st.player_wall_hang_latch = 0;
        g_st.wall_trick_pending = 0;
        g_st.wall_eject_hold_ticks = 0;
        if (IsGroundTakeoffAlias(in_alias) || IsPlayerResetToGroundAlias(in_alias)) {
            g_st.on_hang_f = 0;
            g_st.on_hang_wall_f = 0;
            g_st.on_hang_free_f = 0;
        }
    } else if (IsArcStage1FlipCandidateAlias(in_alias) || IsAirborneFlipCandidateAlias(in_alias)) {
        g_st.player_wall_hang_latch = 0;
        g_st.wall_eject_hold_ticks = 0;
    }

    if (IsGroundTakeoffAlias(in_alias) && g_st.trick_intent_ticks > 0 && g_st.trick_used_this_air == 0) {
        g_st.trick_jump_started = 1;
        if (g_st.trick_takeoff_ticks < 20) g_st.trick_takeoff_ticks = 20;
    }

    if (IsSacrificialHostAlias(in_alias) || IsPartialBodyOverlayAlias(in_alias) || IsLeapOfFaithAlias(in_alias)) {
        return in_alias;
    }

    if (IsAirLandingOrCatchAlias(in_alias) || (IsArcStage2FlightAlias(in_alias) && g_st.trick_used_this_air != 0)) {
        g_st.trick_intent_ticks = 0;
        g_st.trick_used_this_air = 0;
        g_st.trick_cooldown_ticks = 0;
        g_st.trick_takeoff_ticks = 0;
        g_st.trick_air_lock_ticks = 0;
        g_st.trick_jump_started = 0;
        g_st.trick_launch_tier = 0;
        g_st.wall_trick_pending = 0;
        g_st.wall_eject_hold_ticks = 0;
        g_st.disable_ledge_grab_enable = 0;
        return in_alias;
    }

    if (!IsGroundTakeoffAlias(in_alias) && !IsWallPreEjectAlias(in_alias) && !IsWallRunUpAlias(in_alias) &&
        !IsArcStage1FlipCandidateAlias(in_alias) && !IsAirborneFlipCandidateAlias(in_alias) &&
        (g_st.trick_air_lock_ticks == 0 || IsPlayerResetToGroundAlias(in_alias))) {
        g_st.trick_used_this_air = 0;
        g_st.trick_air_lock_ticks = 0;
        g_st.trick_jump_started = 0;
        if (g_st.trick_takeoff_ticks == 0) g_st.trick_launch_tier = 0;
        g_st.wall_trick_pending = 0;
        g_st.wall_eject_hold_ticks = 0;
        g_st.disable_ledge_grab_enable = 0;
    }

    // Non-Arc Trick Routing (Wall Pre-Eject & Ground Takeoff Arming ONLY; never swap freefall
    // non-arc aliases to FROMAI+IgnoreGravity hosts, which traps Ezio in mid-air!)
    if (g_st.trick_intent_ticks > 0 && g_st.trick_used_this_air == 0 &&
        g_st.trick_cooldown_ticks == 0 && g_st.v4_selected_trick != TRICK_NONE) {
        if (IsWallPreEjectAlias(in_alias)) {
            g_st.trick_intent_ticks = 55;
            g_st.wall_trick_pending = 1;
            if (g_st.wall_eject_hold_ticks < 18) g_st.wall_eject_hold_ticks = 18;
            if (g_st.trick_launch_tier < 2u) g_st.trick_launch_tier = 2u;
        } else if (IsGroundTakeoffAlias(in_alias)) {
            g_st.trick_intent_ticks = 55;
        }
    }

    return in_alias;
}

extern "C" void __cdecl RouteSubmittedAliasStackHelper(
    uint32_t ecx_comp,
    uint32_t owner_entity,
    uint32_t* entry_esp,
    uint8_t* /*caller_ebp*/
) {
    if (!entry_esp) return;
    const uint32_t ret_addr = entry_esp[0];
    const uint32_t in_alias = entry_esp[1];
    const uint32_t out_alias = RouteSubmittedAliasHelper(ecx_comp, owner_entity, in_alias, ret_addr);
    entry_esp[1] = out_alias;
    // v5.93 (Pass 79): Strip HumanGround's stale PassoverToRoll explicit ActionTransition (0x082FB27C -> GF#6279
    // xx_roll_hipm_tr_h_jog_hipm_footr, HipsZ=+0.27m kneeling crushed pose!) queued at +0x5B5C11/+0x5B5E31 when
    // exiting a vault into MoveCycle (0x05923BDB) or ground idle/stop after upright VAULT_SHUFFLE_HANDOFF!
    if (g_cfg.enabled != 0 && g_st.pEntity != 0 && owner_entity == g_st.pEntity && g_st.skip_submit == 0 &&
        g_st.vault_strip_roll_tr_ticks > 0u && g_st.roll_active == 0 && entry_esp[3] != 0u &&
        (out_alias == ALIAS_LOCO_FAN || out_alias == 0x00000032u || out_alias == 0x00000033u ||
         out_alias == 0x00000035u || out_alias == 0x00000056u || out_alias == 0x00000057u ||
         IsPlayerResetToGroundAlias(out_alias))) {
        entry_esp[3] = 0u;
        g_st.vault_strip_roll_tr_ticks = 0u;
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_STRIP_ROLL_TR] cleared stale 0x082FB27C transition on alias=0x%08X", out_alias);
        }
    }
    if (g_cfg.enabled != 0 && g_st.pEntity != 0 && owner_entity == g_st.pEntity && g_st.skip_submit == 0) {
        OnPlayerActionSubmittedTelemetry(ecx_comp, in_alias, out_alias, ret_addr);
    }
}

// v4.96 Pass 3 / v5.54: Single-owner mid-air wall-slam rebound gate called from Hook #135 (+0x16FCDEF).
// Returns 1 to skip HumanInAir::DoWallRebound (0x01271A1F/0x01271A20 — which otherwise rotates Ezio 180 deg
// away from the wall and wipes [human+0x219/21A] grabs!), or 0 to allow DoWallRebound.
extern "C" uint32_t __cdecl ShouldSkipAirWallReboundHelper(uint32_t human_in_air_ptr, const Vec4* wall_normal) {
    auto MaybeLog = []([[maybe_unused]] const char* act, [[maybe_unused]] const char* reason,
                       [[maybe_unused]] float spd, [[maybe_unused]] float ang_deg) {
        if (g_cfg.log_actions == 0 && g_cfg.log_sequence_trace == 0) return;
        if (g_st.last_wall_rebound_log_tick != ~0u &&
            (g_st.tick_counter - g_st.last_wall_rebound_log_tick) < 20u) {
            return;
        }
        g_st.last_wall_rebound_log_tick = g_st.tick_counter;
        if (g_cfg.log_actions != 0) {
            LogLine("[WALL_REBOUND] %s reason=%s spd=%.2f/%.2f ang=%.0f/%.0f",
                    act, reason,
                    static_cast<double>(spd), static_cast<double>(g_cfg.air_wall_rebound_min_speed),
                    static_cast<double>(ang_deg), static_cast<double>(g_cfg.air_wall_rebound_max_angle_deg));
        }
        if (g_cfg.log_sequence_trace != 0) {
            char det[96];
            std::snprintf(det, sizeof(det), "%s:%s spd=%.2f ang=%.0f",
                          act, reason, static_cast<double>(spd), static_cast<double>(ang_deg));
            EmitSequenceTraceEvent("WALL_REBOUND", g_st.last_alias, 0x16FCDEFu, g_st.census_solve_seq, -1, det);
        }
    };

    // 1) Never bounce away during active dives, inner-ledge vaults, air-vault arm, VAULT_CARRY_ARC, Flips, or freeform drops.
    const bool live_dive_arc = (g_st.live_arc_active != 0 &&
                                (g_st.live_arc_s2_alias == 0x0121A149u || g_st.live_arc_s2_alias == 0x0121A151u ||
                                 g_st.live_arc_s2_alias == 0x011E555Bu || g_st.live_arc_s2_alias == 0x011E555Cu));
    if (g_st.disable_ledge_grab_enable != 0 || g_st.dive_beam_f != 0 || g_st.vault_inner_ledge_f != 0 ||
        g_st.arc_is_vault_f != 0u || g_st.arc_flip_host_alias != 0u ||
        g_st.v4_air_vault_timing_ticks > 0u || live_dive_arc) {
        MaybeLog("SKIP", live_dive_arc ? "dive_arc_active" : (g_st.v4_air_vault_timing_ticks > 0u ? "air_vault_armed" : "dive_vault_freeform"), 0.0f, 0.0f);
        return 1u;
    }

    // 2) Never bounce away or wipe [human+0x219/21A] grabs whenever ANY grab or wall-catch is armed!
    if (g_st.forced_hang_enable != 0 || g_st.wall_collision_catch_enable != 0 ||
        g_st.b_grasp_pulse_ticks > 0u || g_st.wall_entry_grab_ticks > 0u || g_st.wall_entry_active_f != 0) {
        MaybeLog("SKIP", "grab_armed", 0.0f, 0.0f);
        return 1u;
    }

    // 3) INI toggle: AirWallReboundMinSpeed <= 0 disables mid-air wall-slam bounce-off completely.
    if (g_cfg.air_wall_rebound_min_speed <= 0.0f) {
        MaybeLog("SKIP", "ini_off", 0.0f, 0.0f);
        return 1u;
    }

    // 4) Tighten vanilla 2.0 m/s & 60 deg head-on check using live PhysMover velocity + CanWallRebound normal.
    uint32_t human_ptr = 0u;
    if (human_in_air_ptr != 0u) {
        human_ptr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_in_air_ptr) + 0x08u);
    }
    float vx = 0.0f, vy = 0.0f;
    if (!ReadPlayerPhysMoverHorizVel(human_ptr, &vx, &vy) || wall_normal == nullptr) {
        MaybeLog("SKIP", "no_vel_or_norm", 0.0f, 0.0f);
        return 1u;
    }
    const float spd = std::sqrt(vx * vx + vy * vy);
    const float nx = wall_normal->x;
    const float ny = wall_normal->y;
    const float nlen = std::sqrt(nx * nx + ny * ny);
    if (!std::isfinite(nlen) || nlen < 1e-4f || spd < 1e-4f) {
        MaybeLog("SKIP", "deg_norm", spd, 90.0f);
        return 1u;
    }
    float cos_into = -(vx * nx + vy * ny) / (spd * nlen);
    if (cos_into < -1.0f) cos_into = -1.0f;
    if (cos_into > 1.0f) cos_into = 1.0f;
    const float ang_deg = std::acos(cos_into) * 57.2957795f;
    const float max_deg = std::clamp(g_cfg.air_wall_rebound_max_angle_deg, 1.0f, 60.0f);
    const float min_cos = std::cos(max_deg * 0.0174532925f);
    if (spd > 15.5f) {
        // v5.54: Reject impossible 1-frame SetMoverMatrix spline-snap velocity spikes (e.g. 26..45 m/s)
        MaybeLog("SKIP", "spline_spike", spd, ang_deg);
        return 1u;
    }
    if (spd < g_cfg.air_wall_rebound_min_speed) {
        MaybeLog("SKIP", "low_speed", spd, ang_deg);
        return 1u;
    }
    if (cos_into < min_cos) {
        MaybeLog("SKIP", "glancing", spd, ang_deg);
        return 1u;
    }
    MaybeLog("ALLOW", "hard_headon", spd, ang_deg);
    return 0u;
}
