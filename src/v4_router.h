#pragma once
// ============================================================================
// ACR_Erudito.asi (Project Erudito) - 5-Layer Controller Router
// Ticket: T-056-parkour
// Layers:
//   Global R3        : R3 Tap = Target Lock/Unlock, R3 Hold = Reset Camera EVERYWHERE (Combat, Roam, Freerun, Chase; LT/RT never leak Target Lock!)
//   Layer 1 (Combat) : combat_ticks > 0        -> 100% vanilla combat (RT shifts combat face buttons natively!)
//   Layer 0 (Roam)   : !LT && !RT              -> 100% vanilla (LB/RB/Y restored!) + L3 tap Crouch / hold Eagle Vision + mid-air B Breakfall/Hookblade/Grab
//   Layer 3 (Chase)  : LT && RT                -> Vanilla auto-freerun + LB/RB/B/X/Y unblocked + L3 tap Fast Roll / hold Eagle + R3 Lock
//   Layer 2 (Parkour): LT ^ RT (!LB && !RB)    -> LT Close / RT Far+Up, Y Secondary Tool muted, A Jump+FootPrio, B Hold=ForceGrab+Dive / Vault=180 Hang, X Freeform, L3 tap Jog/Sprint Roll, Smooth 360 Ground Turn
//   Layer 4 (Flip)   : (LT ^ RT) && LB         -> X=Flip1, Y=Flip2, B=Flip3, A=Jump (Frame-0 Arc + Skeletal Cross-Fade + Mid-Vault LB Flip Breakout!)
//   Layer 5 (Vault)  : (LT ^ RT) && RB         -> X=Vault1, B=Vault2, Y=Vault3, A=Jump (Design 2 Direct Hub + Target-Verified RT Carry Chain!)
//   Unified Bar Swing: Free-Hang + (LT ^ RT)   -> Triggers pump swing, A tap = quick micro-pump hop, A/B/X hold prime landing, Stick directs & releases, Y = Horse Flip (Action 0x15 -> #7752/#7753)
// ============================================================================
#include "v4_tricks.h"

static void ClearTrickTakeoffState() {
    g_st.trick_takeoff_ticks = 0;
    g_st.trick_jump_started = 0;
    g_st.trick_rt_primed = 0;
    g_st.trick_pulse_phase = 0;
}

static void ArmTrickLaunch(uint8_t trick_kind, bool rt_held, bool stick_pushed, bool wall_hanging_now) {
    if (trick_kind == TRICK_NONE || !IsFlipTrick(trick_kind)) return;
    const bool in_air_or_launching_arc =
        (g_st.on_air_f != 0 && g_st.on_hang_f == 0) ||
        (g_st.live_arc_active != 0 && g_st.live_arc_launch_grace_ticks > 0 && g_st.on_hang_f == 0);
    if (g_st.trick_used_this_air != 0 || g_st.trick_cooldown_ticks != 0) return;

    // v4.47/v4.48 Responsive Maneuver Interrupt: allow Flip to smoothly cancel late roll recovery
    // AND immediately exit the active roll clip so HumanGround unlocks jump/flip on the exact same frame!
    if (g_st.roll_active > 0 && g_st.roll_age >= static_cast<uint16_t>(g_st.roll_body_ticks / 2u)) {
        CancelRollNow(g_st.pPlayerActionComp);
        if (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 && g_st.pPlayerActionComp != 0u) {
            SubmitGroundLocomotionExit(stick_pushed, true, false);
        }
    }

    // v5.76 (Pass 69B): Mid-Vault LB Flip Breakout — NEVER submit IgnoreGravity #95/#96 directly in freefall!
    // Instead arm Action 8 Jump-Out (vault_jump_interrupt_f=1) + Frame-0 Flip intent so HumanInAir::OnEnter
    // launches a real Point A -> Point B spline Flip with skeletal cross-fade (flags=0)!
    if (g_st.on_vault_f != 0 || g_st.vault_approach_ticks > 0u) {
        g_st.vault_rt_carry_f = 0u;
        g_st.vault_rt_carry_style = 0u;
        g_st.vault_hang_180_latch_f = 0u;
        g_st.vault_chain_pending_ticks = 0u;
        g_st.vault_jump_interrupt_f = 1u;
        const uint8_t ji_style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                     ? g_st.vault_entry_anim_var : 1u;
        const uint8_t half_over = static_cast<uint8_t>(GetVaultStage2OverMaxTicks(ji_style) / 2u);
        if (g_st.vault_anim_hold_ticks > 0u) {
            const uint8_t over_t = (g_st.vault_over_started_f != 0) ? g_st.vault_over_ticks : 0u;
            const uint8_t rem = (over_t >= half_over) ? 0u : static_cast<uint8_t>(half_over - over_t);
            if (g_st.vault_anim_hold_ticks > rem) g_st.vault_anim_hold_ticks = rem;
        }
        g_st.v4_selected_trick = trick_kind;
        g_st.trick_intent_ticks = 55;
        g_st.trick_launch_tier = rt_held ? 3u : 2u;
        g_st.trick_takeoff_ticks = 0;
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_FLIP_OUT] trick=%u tier=%u ov=%u app=%u -> action8_flip",
                    static_cast<unsigned>(trick_kind), static_cast<unsigned>(g_st.trick_launch_tier),
                    (g_st.on_vault_f != 0) ? 1u : 0u, static_cast<unsigned>(g_st.vault_approach_ticks));
        }
        return;
    }

    // v4.47/v4.48 Free-Jump -> Mid-Air Flip: NEVER submit FROMAI + IgnoreGravity directly from UnityRouterTick!
    // Instead, post a short midair_flip_req_ticks request consumed ONLY inside SyncArcStage2TickHelper
    // on an actively ticking Point A -> Point B HumanInAir spline with t_rem >= MidAirFlipMinRemSec
    // (also handles Frame-0/1 launches while live_arc_launch_grace_ticks > 0 before HumanInAir sets on_air_f=1!).
    if (in_air_or_launching_arc) {
        g_st.midair_flip_req_ticks = 10;
        g_st.midair_flip_kind = trick_kind;
        if (g_cfg.log_actions != 0) {
            LogLine("[MIDAIR_FLIP_REQ] trick=%u live_arc=%u grace=%u",
                    static_cast<unsigned>(trick_kind),
                    static_cast<unsigned>(g_st.live_arc_active),
                    static_cast<unsigned>(g_st.live_arc_launch_grace_ticks));
        }
        return;
    }

    // Ground / NSO / Wall-Hang launch: arm Frame-0 Arc pipeline + takeoff impulse
    // v4.48 Fix: check same_armed BEFORE overwriting v4_selected_trick so switching tricks cleanly resets takeoff!
    const bool same_armed = (g_st.trick_intent_ticks > 0 && g_st.v4_selected_trick == trick_kind &&
                             g_st.trick_used_this_air == 0);
    g_st.v4_selected_trick = trick_kind;
    g_st.trick_intent_ticks = 55;
    const uint8_t takeoff_dur = 34u;
    if (same_armed) {
        if (g_st.trick_takeoff_ticks < takeoff_dur) g_st.trick_takeoff_ticks = takeoff_dur;
    } else {
        g_st.trick_takeoff_ticks = takeoff_dur;
        g_st.trick_jump_started = 0;
        g_st.trick_rt_primed = g_st.prev_high_profile;
        g_st.trick_pulse_phase = 0;
    }
    if (!stick_pushed && !wall_hanging_now) {
        g_st.trick_launch_tier = 1u;  // Standing flat flip
    } else {
        g_st.trick_launch_tier = rt_held ? 3u : 2u;
    }
    if (wall_hanging_now) {
        g_st.wall_catch_stick_guard = 0;
        g_st.flip_wall_catch_guard_ticks = 0;
        g_st.wall_trick_pending = 1;
        g_st.wall_eject_hold_ticks = 18;
    }
    if (g_cfg.log_actions != 0) {
        LogLine("[TRICK_ARM] trick=%u tier=%u wall=%d",
                static_cast<unsigned>(trick_kind), static_cast<unsigned>(g_st.trick_launch_tier),
                wall_hanging_now ? 1 : 0);
    }
}

static bool IsSwingVaultKind(uint8_t sw) {
    return sw == SWING_VAULT1 || sw == SWING_VAULT2 || sw == SWING_VAULT3;
}

static uint8_t SwingVaultKindToVar(uint8_t sw) {
    if (sw == SWING_VAULT1) return 1u;
    if (sw == SWING_VAULT2) return 2u;
    if (sw == SWING_VAULT3) return 3u;
    return 0u;
}

static uint8_t SwingKindToTrick(uint8_t sw) {
    switch (sw) {
        case SWING_FLIP1:  return TRICK_FLIP1;
        case SWING_FLIP2:  return TRICK_FLIP2;
        case SWING_FLIP3:  return TRICK_FLIP3;
        default:           return TRICK_NONE;
    }
}

static uint8_t TrickToSwingKind(uint8_t tr) {
    switch (tr) {
        case TRICK_FLIP1:  return SWING_FLIP1;
        case TRICK_FLIP2:  return SWING_FLIP2;
        case TRICK_FLIP3:  return SWING_FLIP3;
        default:           return SWING_NONE;
    }
}

static uint8_t PickRandomBarTrick() {
    uint32_t x = g_st.quick_trick_rng;
    if (x == 0u) x = 0x5A3C91E7u;
    x ^= (x << 13);
    x ^= (x >> 17);
    x ^= (x << 5);
    g_st.quick_trick_rng = x;
    const uint32_t idx = (x + g_st.tick_counter) % 3u;
    return static_cast<uint8_t>(TRICK_FLIP1 + idx);
}

static void ResetBarSwingTrackers() {
    g_st.swing_charge_kind = SWING_NONE;
    g_st.swing_hold_ticks = 0;
    g_st.free_hang_swing_armed = 0;
    g_st.swing_diag_ticks = 0;
    g_st.swing_diag_f = 0;
    g_st.swing_b_vault_f = 0;
    g_st.swing_self_flip_f = 0;
    g_st.swing_180_safe_ok = 0;
    g_st.bar_btn_active = 0;
    g_st.bar_btn_down_ticks = 0;
    g_st.bar_btn_carried_in = 0;
    g_st.bar_btn_combo_used = 0;
    g_st.bar_pending_eject_kind = SWING_NONE;
    g_st.bar_pending_eject_perch = 0;
    g_st.bar_pending_eject_a_ff = 0;
}

// ============================================================================
// v4.51 Section A1: Explicit State x Context Profile Table
//   Single auditable source of truth across 6 physical states (Ground, NSO,
//   WallHang, Swing, Air, Trick) x (LT/RT) x (A/B/X/Flick/Trick) — zero
//   cross-contamination between contexts!
// ============================================================================
enum PhysState : uint8_t {
    PHYS_GROUND    = 0,
    PHYS_NSO       = 1,
    PHYS_WALL_HANG = 2,
    PHYS_SWING     = 3,
    PHYS_AIR       = 4,
    PHYS_TRICK     = 5,
};

enum TriggerMode : uint8_t {
    TRIG_LT = 0,
    TRIG_RT = 1,
};

struct ContextModifiers {
    bool a_hold = false;
    bool b_hold = false;
    bool x_hold = false;
    bool a_tap = false;
    bool a_press = false;
    bool flick_eject = false;
    bool trick_driving = false;
    bool trick_is_flip = false;
    bool trick_is_vault = false;
    bool wall_entry = false;
    bool swing_launch = false;
    bool gate_wall_climb = true;
    CamBand cam_band = CAM_BAND_FWD;
};

struct ContextProfile {
    uint8_t target_rank_mode = 1;       // 1=LT close stride, 2=RT far athletic stride (Option A)
    uint8_t lt_single_step_climb_f = 0; // WallHang Gates #1 & #2: 1=LT single-step + Climb-Leap locked; 0=RT big steps + Climb-Leap ON
    uint8_t wall_eject_armed_f = 0;     // WallHang Gate #3 (+0x16FEB3B/+0x17005B5): 1 ONLY on calibrated flick, explicit A, or wall trick!
    uint8_t allow_wall_climb = 0;       // Ground vertical wall-climb (Action 0x3E): A4 keeps A hold Force-Foot unblocked!
    uint8_t force_foot_active = 0;
    uint8_t force_grab_active = 0;
    uint8_t freeform_active = 0;
};

static ContextProfile ResolveContextProfile(PhysState state, TriggerMode trig, const ContextModifiers& m) {
    ContextProfile p{};
    const bool is_rt = (trig == TRIG_RT);
    p.target_rank_mode = is_rt ? 2u : 1u;
    p.freeform_active = m.x_hold ? 1u : 0u;
    p.force_grab_active = (!m.x_hold && m.b_hold) ? 1u : 0u;
    p.force_foot_active = (!m.x_hold && !m.b_hold && m.a_hold) ? 1u : 0u;

    switch (state) {
        case PHYS_GROUND:
            p.lt_single_step_climb_f = 0u;
            p.wall_eject_armed_f = 0u;
            // v4.51 A4 / v5.00: A hold (Force-Foot) keeps vertical wall climbs open, while ground Flips & RB Vaults
            // block Action 0x3E uncommanded wall-run so approaching a waist/chest parapet never hijacks into WALLRUN_RT!
            p.allow_wall_climb = (!m.trick_is_flip && !m.trick_is_vault &&
                                  (!m.gate_wall_climb || m.wall_entry || m.b_hold || m.a_hold ||
                                   m.a_tap || m.a_press || m.trick_driving || m.swing_launch)) ? 1u : 0u;
            break;
        case PHYS_NSO:
            p.lt_single_step_climb_f = 0u;
            p.wall_eject_armed_f = 0u;
            p.allow_wall_climb = 1u;
            break;
        case PHYS_WALL_HANG:
            // v4.51d A3: 3-Gate WallHang Split
            //   Gates #1 & #2: LT = single-step & Climb-Leap LOCKED; RT = big steps & Climb-Leap ON (never leaves wall!)
            //   Gate #3: Literal off-wall eject strictly gated on timed input->peak->release flick, explicit A, or wall trick!
            p.lt_single_step_climb_f = is_rt ? 0u : 1u;
            p.wall_eject_armed_f = (m.flick_eject || m.a_tap || m.trick_driving) ? 1u : 0u;
            p.allow_wall_climb = 1u;
            break;
        case PHYS_SWING:
            p.lt_single_step_climb_f = 0u;
            p.wall_eject_armed_f = 0u;
            p.allow_wall_climb = 1u;
            break;
        case PHYS_AIR:
            p.lt_single_step_climb_f = 0u;
            p.wall_eject_armed_f = 0u;
            p.allow_wall_climb = 1u;
            break;
        case PHYS_TRICK:
            p.lt_single_step_climb_f = 0u;
            p.wall_eject_armed_f = 0u;
            p.allow_wall_climb = m.trick_is_flip ? 0u : 1u;
            break;
    }
    return p;
}

// ============================================================================
// v4.51c Section A2: Per-Player Auto-Calibrating 3-Signal Flick Detector
//   Signal 1: Ramp speed d3 >= eff_flick_vel_min && raw_mag >= 0.58
//   Signal 2: Impulse jump (mag - min(prev1, prev2) >= FlickImpulseMin) OR
//             directional reversal snap (2-frame dot <= -0.25 / 90-deg snap, or 3-frame strict opposite dot <= -0.45)
//   Signal 3: Camera-independent wall-relative direction (dot(world_stick, player_rotation) <= 0.82 -> rejects ONLY
//             straight-INTO-wall +/-35 deg climb cone; works from ANY 360 deg camera angle on Frame 0 AND Frame 1+!)
// ============================================================================
struct StickFlickEval {
    float d3 = 0.0f;
    float impulse = 0.0f;
    float min_prev_mag = 0.0f;   // v4.51e: minimum stick magnitude in 2-frame history (distinguishes rest-to-rim flicks from rim-roll climb direction changes!)
    float into_wall_dot = 0.0f;  // +1 = straight INTO wall (0 deg), 0 = sideways (90 deg), -1 = straight AWAY (180 deg)
    float rel_wall_deg = 90.0f;  // 0 deg = straight into wall, 90 deg = side eject, 180 deg = back eject
    float cam_wall_dot = 1.0f;   // +1 = camera facing wall, 0 = sideways along wall, -1 = camera looking behind Ezio
    bool reversal = false;
    bool wall_dir_ok = true;
    bool is_flick = false;
};

static float ComputeWallStickIntoDot(float sx, float sy, float raw_mag, float* out_rel_deg) {
    if (raw_mag <= 1e-4f) {
        if (out_rel_deg) *out_rel_deg = 90.0f;
        return 0.0f;
    }
    const float ux = sx / raw_mag;
    const float uy = sy / raw_mag;
    const float cf_len = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x +
                                   g_st.cam_forward.y * g_st.cam_forward.y);
    const float pr_len = std::sqrt(g_st.player_rotation.x * g_st.player_rotation.x +
                                   g_st.player_rotation.y * g_st.player_rotation.y);
    float dot = uy;
    if (cf_len > 1e-4f && pr_len > 1e-4f) {
        // ACR right-handed Z-up basis (verified v4_targeting.h:159,205): Right = Forward x Up = (+cfy, -cfx).
        // World stick unit vector on current Frame 0 (zero 1-frame lag from +0x133F9E2!):
        const float cfx = g_st.cam_forward.x / cf_len;
        const float cfy = g_st.cam_forward.y / cf_len;
        const float crx = cfy;
        const float cry = -cfx;
        const float wx = ux * crx + uy * cfx;
        const float wy = ux * cry + uy * cfy;
        // Entity world forward (player_rotation = [pEntity+0x20], verified +0x1E9080) points INTO the wall on WallHang!
        const float pfx = g_st.player_rotation.x / pr_len;
        const float pfy = g_st.player_rotation.y / pr_len;
        dot = wx * pfx + wy * pfy;
    }
    dot = std::clamp(dot, -1.0f, 1.0f);
    if (out_rel_deg) *out_rel_deg = std::acos(dot) * 57.2957795f;
    return dot;
}

// v4.75: Project Ezio's world wall-into forward (player_rotation = [pEntity+0x20]) into camera-local
// (sx, sy) stick space so ACR's +0x16FF113 (|angle_vs_wall_into| < 45 deg) ALWAYS passes regardless of
// 360-deg camera angle! Orthonormal XY inverse of ComputeWallStickIntoDot:
//   cr = (+cfy, -cfx), cf = (cfx, cfy) -> sx = dot(pf, cr), sy = dot(pf, cf).
static void ComputeWallIntoCameraStick(float& out_sx, float& out_sy) {
    const float cf_len = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x +
                                   g_st.cam_forward.y * g_st.cam_forward.y);
    const float pr_len = std::sqrt(g_st.player_rotation.x * g_st.player_rotation.x +
                                   g_st.player_rotation.y * g_st.player_rotation.y);
    if (cf_len > 1e-4f && pr_len > 1e-4f) {
        const float cfx = g_st.cam_forward.x / cf_len;
        const float cfy = g_st.cam_forward.y / cf_len;
        const float pfx = g_st.player_rotation.x / pr_len;
        const float pfy = g_st.player_rotation.y / pr_len;
        out_sx = pfx * cfy - pfy * cfx;
        out_sy = pfx * cfx + pfy * cfy;
    } else {
        out_sx = 0.0f;
        out_sy = 1.0f;
    }
}

// v6.14 (Pass 95C-4): Camera-local stick <-> World XY conversion using the exact verified ACR right-handed basis
// (cr = (+cfy, -cfx), cf = (cfx, cfy)). Locking wall-eject flicks in world space keeps direction invariant to camera
// orbit across the 200ms 0x011FFC1A/B windup!
static bool ComputeCameraStickToWorld(float sx, float sy, float& out_wx, float& out_wy) {
    const float mag = std::sqrt(sx * sx + sy * sy);
    const float cf_len = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x +
                                   g_st.cam_forward.y * g_st.cam_forward.y);
    if (mag <= 1e-4f || cf_len <= 1e-4f) {
        out_wx = 0.0f;
        out_wy = 0.0f;
        return false;
    }
    const float ux = sx / mag;
    const float uy = sy / mag;
    const float cfx = g_st.cam_forward.x / cf_len;
    const float cfy = g_st.cam_forward.y / cf_len;
    out_wx = ux * cfy + uy * cfx;
    out_wy = -ux * cfx + uy * cfy;
    const float wl = std::sqrt(out_wx * out_wx + out_wy * out_wy);
    if (wl > 1e-4f) {
        out_wx /= wl;
        out_wy /= wl;
        return true;
    }
    out_wx = 0.0f;
    out_wy = 0.0f;
    return false;
}

static void WriteLatchedWallFlickStick(float* stick_xy) {
    if (!stick_xy) return;
    if (g_st.wall_flick_world_valid != 0u) {
        const float cf_len = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x +
                                       g_st.cam_forward.y * g_st.cam_forward.y);
        if (cf_len > 1e-4f) {
            const float cfx = g_st.cam_forward.x / cf_len;
            const float cfy = g_st.cam_forward.y / cf_len;
            stick_xy[0] = g_st.wall_flick_wx * cfy - g_st.wall_flick_wy * cfx;
            stick_xy[1] = g_st.wall_flick_wx * cfx + g_st.wall_flick_wy * cfy;
            return;
        }
    }
    stick_xy[0] = g_st.wall_flick_sx;
    stick_xy[1] = g_st.wall_flick_sy;
}

static bool WriteWorldDirToCameraStick(float wx, float wy, float* stick_xy) {
    if (!stick_xy) return false;
    const float wlen = std::sqrt(wx * wx + wy * wy);
    const float cf_len = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x +
                                   g_st.cam_forward.y * g_st.cam_forward.y);
    if (wlen <= 1e-4f || cf_len <= 1e-4f) return false;
    const float uwx = wx / wlen;
    const float uwy = wy / wlen;
    const float cfx = g_st.cam_forward.x / cf_len;
    const float cfy = g_st.cam_forward.y / cf_len;
    stick_xy[0] = uwx * cfy - uwy * cfx;
    stick_xy[1] = uwx * cfx + uwy * cfy;
    return true;
}

static float ComputeWallCamDot() {
    const float cf_len = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x +
                                   g_st.cam_forward.y * g_st.cam_forward.y);
    const float pr_len = std::sqrt(g_st.player_rotation.x * g_st.player_rotation.x +
                                   g_st.player_rotation.y * g_st.player_rotation.y);
    if (cf_len <= 1e-4f || pr_len <= 1e-4f) return 1.0f;  // Default: looking at wall (safe climb-down mode)
    const float dot = (g_st.cam_forward.x * g_st.player_rotation.x +
                       g_st.cam_forward.y * g_st.player_rotation.y) / (cf_len * pr_len);
    return std::clamp(dot, -1.0f, 1.0f);
}

// v4.51e 360-Degree Free Wall-Flick Direction Rule:
// v5.62 ([A-03]): Single-owner 360-degree camera-independent wall-eject direction rule!
//   - Rejects ONLY the narrow +/-45 deg cone straight INTO the wall (into_wall_dot > 0.7071f, rel_wall_deg < 45 deg),
//     matching ACR's exact kDiagClimbLeap236 (2.36 rad = 135 deg from away) diagonal-eject vs climb-leap boundary!
//   - Enables EVERY other direction (45..180 deg: left, right, diagonal-back, straight-back) from EVERY 360-deg camera
//     angle (facing wall, sideways, diagonal, or looking behind Ezio) — ZERO cam_wall_dot blocking!
static bool IsWallEjectDirAllowed(float into_wall_dot) {
    return (into_wall_dot <= 0.7071f);
}

// v5.62 ([A-03]): Single-owner back-camera screen-UP-away check!
// Looking genuinely behind Ezio (cam <= -0.30) + pushing screen-UP away from wall (sy > 0.35, into <= -0.35)
// keeps HangController climb-up suppressed consistently across both flick pulses and holds (zero tick-19 lurch!).
static inline bool IsWallBackCamUpAway(bool stick_pushed, float cam_dot, float raw_sy, float into_wall_dot) {
    return stick_pushed && (cam_dot <= -0.30f) && (raw_sy > 0.35f) && (into_wall_dot <= -0.35f);
}

static void ResetWallPulseState(bool ready) {
    g_st.wall_pulse_active = 0;
    g_st.wall_pulse_ready = ready ? 1u : 0u;
    g_st.wall_pulse_ticks = 0;
    g_st.wall_pulse_peak_mag = 0.0f;
    g_st.wall_pulse_peak_sx = 0.0f;
    g_st.wall_pulse_peak_sy = 0.0f;
    g_st.wall_pulse_peak_into_dot = 0.0f;
    g_st.wall_pulse_peak_rel_deg = 90.0f;
    g_st.wall_pulse_peak_cam_dot = 1.0f;
}

// v5.62 ([A-03]): Single-owner reset for all wall-hang flick/eject/defer state across exit & layer transitions.
static void ResetWallHangEjectState(bool pulse_ready = false) {
    RestoreWallSettlePlayRate(g_st.pPlayerActionComp);
    g_st.wall_hang_ticks = 0;
    g_st.wall_catch_stick_guard = 0;
    g_st.wall_flick_eject_ticks = 0;
    g_st.wall_flick_settle_hold_ticks = 0;
    g_st.wall_flick_mod_mask = 0;
    g_st.wall_flick_sx = 0.0f;
    g_st.wall_flick_sy = 0.0f;
    g_st.wall_flick_wx = 0.0f;
    g_st.wall_flick_wy = 0.0f;
    g_st.wall_flick_world_valid = 0;
    g_st.wall_pre_flick_defer_ticks = 0;
    g_st.prev_wall_eject_stick = 0;
    ResetWallPulseState(pulse_ready);
}

struct WallReleaseFlickEval {
    bool triggered = false;
    bool dir_ok = false;
    bool cur_dir_ok = false;
    float cur_into_dot = 0.0f;
    float cur_rel_deg = 90.0f;
    float cur_cam_dot = 1.0f;
    float peak_mag = 0.0f;
    float peak_sx = 0.0f;
    float peak_sy = 0.0f;
    float peak_into_dot = 0.0f;
    float peak_rel_deg = 90.0f;
    float peak_cam_dot = 1.0f;
    uint16_t pulse_ticks = 0;
};

// v4.51f 360-Deg Flick-and-Release Wall Eject Detector:
//   - NEVER triggers on direct/rising/held stick input -> smashing 0 -> 1 left/right/down and holding ALWAYS climbs!
//   - Triggers ONLY on flick-and-release: rest (<= FlickRestMax=0.25) -> peak (>= FlickPeakMin=0.72) ->
//     return to rest (<= FlickRestMax=0.25) within 1..FlickMaxTicks (14t, ~233ms @ 60Hz).
//   - 360-deg camera-independent direction: rejects ONLY straight INTO wall (into_wall_dot > 0.7071, rel < 45 deg),
//     enabling side, diagonal, and back ejects from EVERY camera angle (facing wall, sideways, or looking behind Ezio!).
//   - Peak direction captured only while raw_mag >= peak_mag - 0.05 (immune to spring-back wobble).
//   - Holding stick > FlickMaxTicks expires the pulse -> releasing after climbing NEVER ejects.
//   - Catching a wall while holding stick starts with wall_pulse_ready=0 -> releasing after catch NEVER ejects.
static WallReleaseFlickEval EvaluateWallFlickRelease(float raw_sx, float raw_sy, float raw_mag, bool eject_already_active) {
    WallReleaseFlickEval out{};
    out.cur_into_dot = ComputeWallStickIntoDot(raw_sx, raw_sy, raw_mag, &out.cur_rel_deg);
    out.cur_cam_dot = ComputeWallCamDot();
    out.cur_dir_ok = IsWallEjectDirAllowed(out.cur_into_dot);

    const float peak_min = (g_cfg.flick_peak_min > 0.30f) ? g_cfg.flick_peak_min : 0.72f;
    const float rest_max = (g_cfg.flick_rest_max > 0.05f && g_cfg.flick_rest_max < peak_min - 0.10f)
                         ? g_cfg.flick_rest_max : 0.25f;
    const uint16_t max_ticks = static_cast<uint16_t>(g_cfg.flick_max_ticks > 2 ? g_cfg.flick_max_ticks : 18);
    const bool in_rest = (raw_mag <= rest_max);

    if (eject_already_active) {
        ResetWallPulseState(in_rest);
        return out;
    }

    if (in_rest) {
        if (g_st.wall_pulse_active != 0) {
            out.peak_mag = g_st.wall_pulse_peak_mag;
            out.peak_sx = g_st.wall_pulse_peak_sx;
            out.peak_sy = g_st.wall_pulse_peak_sy;
            out.peak_into_dot = g_st.wall_pulse_peak_into_dot;
            out.peak_rel_deg = g_st.wall_pulse_peak_rel_deg;
            out.peak_cam_dot = g_st.wall_pulse_peak_cam_dot;
            out.pulse_ticks = g_st.wall_pulse_ticks;
            out.dir_ok = IsWallEjectDirAllowed(out.peak_into_dot);
            if (out.peak_mag >= peak_min && out.pulse_ticks >= 1u && out.pulse_ticks <= max_ticks && out.dir_ok) {
                out.triggered = true;
            }
            if (g_cfg.log_actions != 0 && out.peak_mag >= 0.50f) {
                [[maybe_unused]] const float ang_deg = std::atan2(out.peak_sy, out.peak_sx) * 57.2957795f;
                LogLine("[STICK_CAL] wall_rel peak=%.2f dur=%ut(%.0fms) max=%ut ang=%.0f rel=%.0f cam=%.2f dir_ok=%d flick=%d",
                        static_cast<double>(out.peak_mag),
                        static_cast<unsigned>(out.pulse_ticks),
                        static_cast<double>(out.pulse_ticks) * 16.6667,
                        static_cast<unsigned>(max_ticks),
                        static_cast<double>(ang_deg),
                        static_cast<double>(out.peak_rel_deg),
                        static_cast<double>(out.peak_cam_dot),
                        out.dir_ok ? 1 : 0,
                        out.triggered ? 1 : 0);
            }
        }
        ResetWallPulseState(true);
        return out;
    }

    if (g_st.wall_pulse_active == 0) {
        if (g_st.wall_pulse_ready != 0) {
            g_st.wall_pulse_active = 1;
            g_st.wall_pulse_ticks = 1;
            g_st.wall_pulse_peak_mag = raw_mag;
            g_st.wall_pulse_peak_sx = raw_sx;
            g_st.wall_pulse_peak_sy = raw_sy;
            g_st.wall_pulse_peak_into_dot = out.cur_into_dot;
            g_st.wall_pulse_peak_rel_deg = out.cur_rel_deg;
            g_st.wall_pulse_peak_cam_dot = out.cur_cam_dot;
        }
        return out;
    }

    if (g_st.wall_pulse_ticks < 0xFFFFu) ++g_st.wall_pulse_ticks;
    if (raw_mag >= g_st.wall_pulse_peak_mag - 0.05f) {
        if (raw_mag > g_st.wall_pulse_peak_mag) g_st.wall_pulse_peak_mag = raw_mag;
        g_st.wall_pulse_peak_sx = raw_sx;
        g_st.wall_pulse_peak_sy = raw_sy;
        g_st.wall_pulse_peak_into_dot = out.cur_into_dot;
        g_st.wall_pulse_peak_rel_deg = out.cur_rel_deg;
        g_st.wall_pulse_peak_cam_dot = out.cur_cam_dot;
    }
    // v6.24 (Pass 96R): Fast snap-back crossing — fire sharp flicks (<= 8t) as soon as stick snaps back
    // past 0.50 (>= 0.22 below peak) instead of waiting 4-6 extra frames to settle below 0.25!
    // ResetWallPulseState(false) keeps wall_pulse_ready=0 until rest so the spring tail never double-fires;
    // held climb sticks stay near rim and NEVER trip fast_snapback.
    const bool fast_snapback =
        (g_st.wall_pulse_peak_mag >= peak_min) &&
        (g_st.wall_pulse_ticks >= 2u && g_st.wall_pulse_ticks <= 8u) &&
        (raw_mag <= 0.50f) &&
        (raw_mag <= g_st.wall_pulse_peak_mag - 0.22f);
    if (fast_snapback) {
        out.peak_mag = g_st.wall_pulse_peak_mag;
        out.peak_sx = g_st.wall_pulse_peak_sx;
        out.peak_sy = g_st.wall_pulse_peak_sy;
        out.peak_into_dot = g_st.wall_pulse_peak_into_dot;
        out.peak_rel_deg = g_st.wall_pulse_peak_rel_deg;
        out.peak_cam_dot = g_st.wall_pulse_peak_cam_dot;
        out.pulse_ticks = g_st.wall_pulse_ticks;
        out.dir_ok = IsWallEjectDirAllowed(out.peak_into_dot);
        if (out.dir_ok) {
            out.triggered = true;
        }
        ResetWallPulseState(false);
        return out;
    }
    if (g_st.wall_pulse_ticks > max_ticks) {
        if (g_cfg.log_actions != 0 && g_st.wall_pulse_peak_mag >= 0.50f) {
            LogLine("[STICK_CAL] wall_hold_expire peak=%.2f dur=%ut max=%ut rel=%.0f cam=%.2f",
                    static_cast<double>(g_st.wall_pulse_peak_mag),
                    static_cast<unsigned>(g_st.wall_pulse_ticks),
                    static_cast<unsigned>(max_ticks),
                    static_cast<double>(g_st.wall_pulse_peak_rel_deg),
                    static_cast<double>(g_st.wall_pulse_peak_cam_dot));
        }
        ResetWallPulseState(false);
    }
    return out;
}

static float ComputeCalPercentile(const float* buf, uint8_t cnt, float pct) {
    if (!buf || cnt == 0u) return 0.0f;
    float tmp[32];
    const uint8_t n = (cnt > 32u) ? 32u : cnt;
    for (uint8_t i = 0; i < n; ++i) tmp[i] = buf[i];
    std::sort(tmp, tmp + n);
    float fidx = pct * static_cast<float>(n - 1u);
    if (fidx < 0.0f) fidx = 0.0f;
    uint8_t idx = static_cast<uint8_t>(fidx + 0.5f);
    if (idx >= n) idx = static_cast<uint8_t>(n - 1u);
    return tmp[idx];
}

static float GetEffectiveFlickVelMin() {
    const float lo = (g_cfg.flick_vel_floor > 0.20f) ? g_cfg.flick_vel_floor : 0.56f;
    const float hi = (g_cfg.flick_vel_ceil > lo + 0.05f) ? g_cfg.flick_vel_ceil : 0.80f;
    const float seed = (g_cfg.flick_vel_min > 0.15f) ? g_cfg.flick_vel_min : 0.68f;
    if (g_cfg.auto_calibrate != 0 && g_st.cal_flick_vel_eff > 0.15f) {
        return std::clamp(g_st.cal_flick_vel_eff, lo, hi);
    }
    return std::clamp(seed, 0.15f, hi);
}

static void RecomputeAutoCalFlickThreshold(bool guided_complete) {
    if (g_cfg.auto_calibrate == 0 && !guided_complete) return;
    const uint8_t min_pushes = guided_complete ? 4u : 12u;
    const uint8_t min_flicks = guided_complete ? 2u : 4u;
    if (g_st.cal_push_cnt < min_pushes && g_st.cal_flick_cnt < min_flicks) return;

    const float lo = (g_cfg.flick_vel_floor > 0.20f) ? g_cfg.flick_vel_floor : 0.56f;
    const float hi = (g_cfg.flick_vel_ceil > lo + 0.05f) ? g_cfg.flick_vel_ceil : 0.80f;
    const float p90_push = (g_st.cal_push_cnt >= min_pushes)
                         ? ComputeCalPercentile(g_st.cal_push_samples, g_st.cal_push_cnt, 0.90f)
                         : g_st.cal_last_p90_push;
    g_st.cal_last_p90_push = p90_push;

    float target = p90_push + 0.12f;
    if (g_st.cal_flick_cnt >= min_flicks) {
        const float p25_flick = ComputeCalPercentile(g_st.cal_flick_samples, g_st.cal_flick_cnt, 0.25f);
        g_st.cal_last_p25_flick = p25_flick;
        const float push_floor = p90_push + 0.08f;
        const float flick_cap = std::max(push_floor, p25_flick - 0.04f);
        target = std::clamp(0.5f * (p90_push + p25_flick), push_floor, flick_cap);
    }
    const float eff = std::clamp(target, lo, hi);
    g_st.cal_flick_vel_eff = eff;
    if (g_cfg.log_actions != 0 && (guided_complete || std::fabs(eff - g_st.cal_last_logged_eff) >= 0.02f)) {
        g_st.cal_last_logged_eff = eff;
        LogLine("[STICK_CAL] %s: push_n=%u p90=%.2f flick_n=%u p25=%.2f -> eff_flick_vel=%.2f",
                guided_complete ? "F9 guided COMPLETE" : "auto-calibrated",
                static_cast<unsigned>(g_st.cal_push_cnt), static_cast<double>(g_st.cal_last_p90_push),
                static_cast<unsigned>(g_st.cal_flick_cnt), static_cast<double>(g_st.cal_last_p25_flick),
                static_cast<double>(eff));
    }
}

static void RecordStickCalibrationSample(float d3, float raw_mag, bool sig2_impulse_or_rev, bool guided_mode) {
    if (g_cfg.auto_calibrate == 0 && !guided_mode) return;
    if (g_st.cal_sample_cooldown > 0u) return;
    // v4.51c: Record flicks down to d3 >= 0.62 (avoid upward bias on p25_flick), and record ONLY genuine
    // smooth push ramps (raw_mag < 0.92, d3 <= 0.62) so full-rim steering rolls (mag=1.00, d3=0.76, imp=0.00)
    // never poison p90_push or push eff_flick_vel above crisp 0.70-0.80 flicks!
    if (d3 >= 0.62f && sig2_impulse_or_rev && raw_mag >= 0.62f) {
        g_st.cal_flick_samples[g_st.cal_flick_pos & 15u] = d3;
        g_st.cal_flick_pos = static_cast<uint8_t>((g_st.cal_flick_pos + 1u) & 15u);
        if (g_st.cal_flick_cnt < 16u) ++g_st.cal_flick_cnt;
        g_st.cal_sample_cooldown = 8u;
        if (!guided_mode) RecomputeAutoCalFlickThreshold(false);
    } else if (d3 >= 0.18f && d3 <= 0.62f && !sig2_impulse_or_rev && raw_mag >= 0.30f && raw_mag < 0.92f) {
        g_st.cal_push_samples[g_st.cal_push_pos & 31u] = d3;
        g_st.cal_push_pos = static_cast<uint8_t>((g_st.cal_push_pos + 1u) & 31u);
        if (g_st.cal_push_cnt < 32u) ++g_st.cal_push_cnt;
        g_st.cal_sample_cooldown = 8u;
        if (!guided_mode) RecomputeAutoCalFlickThreshold(false);
    }
}

static void SeedStickHistoryFromPrev() {
    g_st.wall_stick_hx[0] = g_st.prev_stick_x;
    g_st.wall_stick_hy[0] = g_st.prev_stick_y;
    g_st.wall_stick_hpos = 1u;
    g_st.wall_stick_hcnt = 1u;
}

static StickFlickEval EvaluateStickFlick3Signal(float sx, float sy, float raw_mag,
                                                bool wall_context, bool record_cal, bool guided_mode) {
    StickFlickEval ev{};
    const uint8_t cur_slot = g_st.wall_stick_hpos & 3u;
    g_st.wall_stick_hx[cur_slot] = sx;
    g_st.wall_stick_hy[cur_slot] = sy;
    if (g_st.wall_stick_hcnt < 4u) ++g_st.wall_stick_hcnt;

    const float eff_vel = GetEffectiveFlickVelMin();
    const float imp_min = (g_cfg.flick_impulse_min > 0.10f) ? g_cfg.flick_impulse_min : 0.38f;

    float min_prev_mag = raw_mag;
    float prev1_mag = raw_mag;
    bool rev = false;
    const auto check_prev = [&](uint8_t slot, bool is_prev1) {
        const float px = g_st.wall_stick_hx[slot];
        const float py = g_st.wall_stick_hy[slot];
        const float dx = sx - px;
        const float dy = sy - py;
        const float d = std::sqrt(dx * dx + dy * dy);
        if (d > ev.d3) ev.d3 = d;
        const float pmag = std::sqrt(px * px + py * py);
        if (is_prev1) prev1_mag = pmag;
        if (pmag < min_prev_mag) min_prev_mag = pmag;
        if (pmag >= 0.40f && raw_mag >= 0.60f) {
            const float dot = (px * sx + py * sy) / (pmag * raw_mag);
            if (dot <= -0.25f || (dot <= 0.15f && d >= eff_vel * 1.15f)) {
                rev = true;
            }
        }
    };

    if (g_st.wall_stick_hcnt >= 2u) {
        check_prev(static_cast<uint8_t>((cur_slot + 3u) & 3u), true);
        if (g_st.wall_stick_hcnt >= 3u) {
            check_prev(static_cast<uint8_t>((cur_slot + 2u) & 3u), false);
        }
        // v4.51c: Also detect 3-frame (50ms) strict opposite-hemisphere reversal (+1 -> 0 -> -1 crossing center)
        // WITHOUT expanding smooth-ramp d3/impulse beyond 2 frames!
        if (g_st.wall_stick_hcnt >= 4u && raw_mag >= 0.60f) {
            const uint8_t prev3 = static_cast<uint8_t>((cur_slot + 1u) & 3u);
            const float px = g_st.wall_stick_hx[prev3];
            const float py = g_st.wall_stick_hy[prev3];
            const float pmag = std::sqrt(px * px + py * py);
            if (pmag >= 0.45f) {
                const float dx = sx - px;
                const float dy = sy - py;
                const float d = std::sqrt(dx * dx + dy * dy);
                const float dot = (px * sx + py * sy) / (pmag * raw_mag);
                if (dot <= -0.45f && d >= 1.20f) {
                    rev = true;
                    if (d > ev.d3) ev.d3 = d;
                }
            }
        }
    }
    ev.min_prev_mag = min_prev_mag;
    ev.impulse = raw_mag - min_prev_mag;
    ev.reversal = rev;
    ev.into_wall_dot = ComputeWallStickIntoDot(sx, sy, raw_mag, &ev.rel_wall_deg);
    ev.cam_wall_dot = ComputeWallCamDot();

    // Signal 1 (calibrated FlickVelMin sensitivity):
    //   - Walls require >= 0.65 peak mag; Bars keep 0.58.
    // Signal 2 (calibrated FlickImpulseMin sensitivity):
    //   - Walls require genuine rest-to-rim launch (impulse >= FlickImpulseMin AND min_prev_mag <= 0.48
    //     AND NOT already sitting at the rim on prev1: !(prev1_mag >= 0.70 && raw_mag - prev1_mag < 0.20)),
    //     blocking both steady rim-roll reversals AND immediate climb-up -> sideways rim-rolls!
    //   - Bars keep (impulse >= FlickImpulseMin || reversal) untouched!
    // Signal 3 (360-deg camera-independent wall-relative direction):
    //   - Rejects ONLY straight INTO the wall (into_wall_dot > 0.7071, rel_wall_deg < 45 deg).
    //   - Allows ALL sideways, diagonal-back, and straight-back flicks at EVERY 360-deg camera angle!
    const bool prev1_on_rim = (prev1_mag >= 0.70f) && ((raw_mag - prev1_mag) < 0.20f);
    const bool sig1_ramp = (ev.d3 >= eff_vel) && (raw_mag >= (wall_context ? 0.65f : 0.58f));
    const bool sig2_pulse = wall_context
                          ? ((ev.impulse >= imp_min) && (ev.min_prev_mag <= 0.48f) && !prev1_on_rim)
                          : ((ev.impulse >= imp_min) || ev.reversal);
    ev.wall_dir_ok = !wall_context || IsWallEjectDirAllowed(ev.into_wall_dot);
    ev.is_flick = sig1_ramp && sig2_pulse && ev.wall_dir_ok;

    // [STICK_CAL] wall diagnostic trace (logs every fired flick + throttled fast climbs/attempts)
    if (wall_context && g_cfg.log_actions != 0 && g_st.wall_stick_hcnt >= 2u) {
        const bool log_now = ev.is_flick ||
                             ((ev.d3 >= 0.45f) && ((g_st.tick_counter - g_st.last_stick_cal_log_tick) >= 12u));
        if (log_now) {
            g_st.last_stick_cal_log_tick = g_st.tick_counter;
            [[maybe_unused]] const float ang_deg = (raw_mag > 1e-4f) ? (std::atan2(sy, sx) * 57.2957795f) : 0.0f;
            LogLine("[STICK_CAL] wall mag=%.2f d3=%.2f imp=%.2f minp=%.2f eff=%.2f ang=%.0f rel=%.0f cam=%.2f dir_ok=%d flick=%d",
                    static_cast<double>(raw_mag), static_cast<double>(ev.d3),
                    static_cast<double>(ev.impulse), static_cast<double>(ev.min_prev_mag),
                    static_cast<double>(eff_vel),
                    static_cast<double>(ang_deg), static_cast<double>(ev.rel_wall_deg),
                    static_cast<double>(ev.cam_wall_dot),
                    ev.wall_dir_ok ? 1 : 0, ev.is_flick ? 1 : 0);
        }
    }
    g_st.wall_stick_hpos = static_cast<uint8_t>((cur_slot + 1u) & 3u);

    if (record_cal) {
        RecordStickCalibrationSample(ev.d3, raw_mag, sig2_pulse, guided_mode);
    }
    return ev;
}

static inline void SyncWallReboundRuntimeConfig() {
    g_st.ground_wall_bump_dist = std::clamp(g_cfg.ground_wall_bump_max_dist, 0.25f, 2.00f);
    g_st.ground_wall_bump_off = std::clamp(g_cfg.ground_wall_bump_offset, 0.05f, 0.40f);
}

extern "C" void __cdecl UnityRouterTick(uint8_t* esi) {
    if (g_cfg.hot_reload_vk > 0 && (GetAsyncKeyState(g_cfg.hot_reload_vk) & 1) != 0) {
        g_cfg = ParseIniFile(g_ini_path);
        g_st.disable_stumble_f = (g_cfg.disable_stumble != 0) ? 1 : 0;
        SyncWallReboundRuntimeConfig();
        g_st.cal_flick_vel_eff = 0.0f;  // Re-seed effective flick threshold from reloaded [Calibration] INI
        g_st.cal_last_logged_eff = 0.0f;
        if (g_cfg.log_world_census != 0 && g_st.census_header_written == 0) {
            EnsureWorldCensusHeader(true);
        }
        if (g_cfg.log_sequence_trace != 0 && g_st.seq_header_written == 0) {
            EnsureSequenceTraceHeader(true);
        }
        if (g_cfg.log_anim_timing != 0 && g_st.anim_header_written == 0) {
            EnsureAnimTimingHeader(true);
        }
#ifdef ACR_TESTER_BUILD
        StatusLogLine("Settings reloaded");
#else
        LogLine("F10 Hot-Reload v6.16: AutoJump=%d HeadLook=%d Turn=%.1f/%.1f/%.1f StepCad=%.2fx LT=%.2f/%.2fm RT=%.2f/%.2fm Walk=%.2f Jog=%.2f Sprint=%.2f Chase=%.2f RTWallRate=%.2fx VaultRate=%.2fx JumpRate=%.2fx LTClose=%.2fm WallBump=%.2f/%.2fm AirReb=%.2f/%.0fdeg Cam=%.1f/+%.1f/-%.1f DownZ=%.1fm Cone=%.0f/%.0f PasCone=%.0f/%.0f EdgeStick=%.2f LTDropPop=%.2fm OpenImp=%.2f/%.2f MaxH=%.2fm MaxReach=%.2fm SwingShift=%.2f/%.2f SwingLSGate=%d Tuck=%d DisableStumble=%d R3CamHold=%d AutoCal=%d FlickVel=%.2f FlickImp=%.2f FlickRel=%.2f/%.2f/%dt WallGuard=%d QuickTap=%d SwingHold=%d SwingTap=%d SwingTakeoff=%.2f MidAirRem=%.2fs ShuffleMinDrop=%.2fm TakeoffSel=%d Census=%d Seq=%d Anim=%d",
                g_cfg.auto_jump, g_cfg.dynamic_head_lookat,
                static_cast<double>(g_cfg.ground_turn_rate_walk),
                static_cast<double>(g_cfg.ground_turn_rate_jog),
                static_cast<double>(g_cfg.ground_turn_rate_sprint),
                static_cast<double>(g_cfg.ground_turn_step_cadence),
                static_cast<double>(g_cfg.lt_jump_dist), static_cast<double>(g_cfg.lt_jump_peak),
                static_cast<double>(g_cfg.rt_jump_dist), static_cast<double>(g_cfg.rt_jump_peak),
                static_cast<double>(g_cfg.walk_scale), static_cast<double>(g_cfg.jog_scale),
                static_cast<double>(g_cfg.sprint_scale), static_cast<double>(g_cfg.chase_scale),
                static_cast<double>(g_cfg.rt_wallrun_play_rate), static_cast<double>(g_cfg.vault_play_rate),
                static_cast<double>(g_cfg.jump_arc_play_rate), static_cast<double>(g_cfg.lt_max_close_dist),
                static_cast<double>(g_st.ground_wall_bump_dist), static_cast<double>(g_st.ground_wall_bump_off),
                static_cast<double>(g_cfg.air_wall_rebound_min_speed), static_cast<double>(g_cfg.air_wall_rebound_max_angle_deg),
                static_cast<double>(g_cfg.cam_neutral_deg), static_cast<double>(g_cfg.cam_up_deg),
                static_cast<double>(g_cfg.cam_down_deg), static_cast<double>(g_cfg.cam_down_box_min_z),
                static_cast<double>(g_cfg.primary_cone_deg), static_cast<double>(g_cfg.fallback_cone_deg),
                static_cast<double>(g_cfg.passive_edge_cone_deg), static_cast<double>(g_cfg.passive_edge_fallback_deg),
                static_cast<double>(g_cfg.auto_freerun_edge_stick_min),
                static_cast<double>(g_cfg.lt_drop_arc_pop_height),
                static_cast<double>(g_cfg.open_lt_impulse_scale), static_cast<double>(g_cfg.open_rt_impulse_scale),
                static_cast<double>(g_cfg.max_real_target_horiz), static_cast<double>(g_cfg.max_coupled_target_reach),
                static_cast<double>(g_cfg.swing_far_dist), static_cast<double>(g_cfg.swing_far_height),
                g_cfg.swing_require_stick_release,
                g_cfg.enable_tuck_capsule, g_cfg.disable_stumble, g_cfg.r3_cam_hold_ticks,
                g_cfg.auto_calibrate, static_cast<double>(g_cfg.flick_vel_min), static_cast<double>(g_cfg.flick_impulse_min),
                static_cast<double>(g_cfg.flick_peak_min), static_cast<double>(g_cfg.flick_rest_max), g_cfg.flick_max_ticks,
                g_cfg.wall_catch_guard_ticks, g_cfg.quick_trick_tap_ticks,
                g_cfg.swing_min_hold_ticks, g_cfg.swing_tap_hold_ticks, static_cast<double>(g_cfg.swing_takeoff_stick_min),
                static_cast<double>(g_cfg.midair_flip_min_rem_sec),
                static_cast<double>(g_cfg.shuffle_min_drop_height), g_cfg.jump_takeoff_selector,
                g_cfg.log_world_census, g_cfg.log_sequence_trace, g_cfg.log_anim_timing);
#endif
        MessageBeep(MB_OK);
    }
    // v4.51 A2: Optional F9 5-second guided stick push/flick calibration
    if (g_cfg.calibrate_hotkey_vk > 0 && (GetAsyncKeyState(g_cfg.calibrate_hotkey_vk) & 1) != 0) {
        g_st.cal_guided_ticks = 300u;
        g_st.cal_push_cnt = 0u;
        g_st.cal_push_pos = 0u;
        g_st.cal_flick_cnt = 0u;
        g_st.cal_flick_pos = 0u;
        g_st.cal_sample_cooldown = 0u;
        g_st.wall_stick_hcnt = 0u;
        g_st.wall_stick_hpos = 0u;
        if (g_cfg.log_actions != 0) {
            LogLine("[STICK_CAL] F9 guided calibration STARTED (5.0s) — perform 3 smooth pushes & 3 sharp flicks!");
        }
        MessageBeep(MB_OK);
    }

    ++g_st.tick_counter;
    SyncWallReboundRuntimeConfig();
    if (esi != nullptr) {
        std::memcpy(g_st.raw_act, esi + 0x18, 16);
    }

    // 1. Decay timers & maintain safety restores
    if (g_st.combat_ticks > 0) {
        --g_st.combat_ticks;
        if (g_st.combat_ticks == 0 && g_cfg.log_actions != 0) LogLine("[COMBAT] OFF (timeout)");
    }
    if (g_st.lock_pulse > 0) --g_st.lock_pulse;
    if (g_st.last_trig_grace_ticks > 0) {
        if (--g_st.last_trig_grace_ticks == 0) g_st.last_trig_mode = 0;
    }
    if (g_st.b_tap_gap > 0) --g_st.b_tap_gap;
    if (g_st.b_drop_pulse_ticks > 0) --g_st.b_drop_pulse_ticks;
    if (g_st.b_grasp_pulse_ticks > 0) --g_st.b_grasp_pulse_ticks;
    if (g_st.b_grasp_pulse_ticks == 0) g_st.b_air_tap_grab_f = 0;
    if (g_st.manual_jump_pulse_ticks > 0) --g_st.manual_jump_pulse_ticks;
    if (g_st.a_jump_buffer_ticks > 0) --g_st.a_jump_buffer_ticks;
    if (g_st.wall_entry_grab_ticks > 0) --g_st.wall_entry_grab_ticks;
    if (g_st.swing_launch_latch > 0) --g_st.swing_launch_latch;
    if (g_st.swing_diag_ticks > 0) {
        if (--g_st.swing_diag_ticks == 0) g_st.swing_diag_f = 0;
    } else {
        g_st.swing_diag_f = 0;
    }
    if (g_st.bar_roam_jump_latch > 0) --g_st.bar_roam_jump_latch;
    if (g_st.vault_grab_gate_ticks > 0) --g_st.vault_grab_gate_ticks;
    // v5.48: Decay RT pre-jump vault takeoff latch once airborne/vaulting (keeps v4_air_vault_timing_ticks alive across Ground s1!)
    if (g_st.vault_rt_dive_ticks > 0u) {
        if (g_st.on_air_f != 0u || g_st.on_vault_f != 0u || g_st.combat_ticks > 0 || --g_st.vault_rt_dive_ticks == 0u) {
            g_st.vault_rt_dive_entry_f = 0u;
            g_st.vault_rt_dive_ticks = 0u;
        }
    } else if (g_st.vault_rt_dive_entry_f != 0u && (g_st.on_air_f != 0u || g_st.on_vault_f != 0u || g_st.combat_ticks > 0)) {
        g_st.vault_rt_dive_entry_f = 0u;
    }
    if (g_st.vault_entry_anim_var != 0u) {
        const uint32_t vault_latch_age = g_st.tick_counter - g_st.vault_entry_anim_tick;
        const bool vault_in_flight = (g_st.arc_flip_host_alias != 0u) || (g_st.vault_commit_pulse_f != 0) ||
                                     (g_st.vault_rt_dive_entry_f != 0u) ||
                                     (g_st.vault_approach_ticks > 0u) || (g_st.on_vault_f != 0) ||
                                     (g_st.on_air_f != 0) || (vault_latch_age <= 15u);
        // v4.81: Once a real Mid-Vault Jump-Interrupt commits (vault_ji_breakout_fired_f!=0), clear vault_entry_anim_var
        // so the real jump plays its native jump animation (never hijacked by Stage-3 VAULT_EXIT_ARC!).
        if ((g_st.vault_ji_breakout_fired_f != 0u && g_st.vault_rt_carry_f == 0u) ||
            (g_st.combat_ticks > 0 && !vault_in_flight) || vault_latch_age > 240u ||
            ((g_st.on_ground_f != 0 || g_st.on_nso_f != 0 || g_st.on_hang_f != 0) && !vault_in_flight)) {
            g_st.vault_entry_anim_var = 0u;
            g_st.vault_mirror_locked_f = 0u;
        }
    }
    if (g_st.vault_anim_hold_ticks > 0) {
        if (g_st.on_air_f != 0 || g_st.force_outer_hang_180_f != 0 ||
            (g_st.combat_ticks > 0 && g_st.on_vault_f == 0)) {
            g_st.vault_anim_hold_ticks = 0;
        } else if (g_st.vault_jump_interrupt_f != 0) {
            const uint8_t ji_style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                         ? g_st.vault_entry_anim_var : 1u;
            const uint8_t half_over = static_cast<uint8_t>(GetVaultStage2OverMaxTicks(ji_style) / 2u);
            const uint8_t over_t = (g_st.vault_over_started_f != 0) ? g_st.vault_over_ticks : 0u;
            if (over_t >= half_over) {
                g_st.vault_anim_hold_ticks = 0;
            } else {
                const uint8_t max_rem = static_cast<uint8_t>(half_over - over_t);
                if (g_st.vault_anim_hold_ticks > max_rem) g_st.vault_anim_hold_ticks = max_rem;
                --g_st.vault_anim_hold_ticks;
            }
        } else {
            --g_st.vault_anim_hold_ticks;
        }
    }
    if (g_st.roam_hang_vault_latch > 0) --g_st.roam_hang_vault_latch;
    if (g_st.roam_bar_vault_latch > 0) {
        if (g_st.on_ground_f != 0 || g_st.on_nso_f != 0 || g_st.on_hang_wall_f != 0 ||
            g_st.on_vault_f != 0 || g_st.on_air_f != 0 || g_st.on_hang_free_f == 0) {
            g_st.roam_bar_vault_latch = 0;
        } else {
            --g_st.roam_bar_vault_latch;
        }
    }
    if (g_st.rb_hang_vault_swap_ticks > 0) {
        if (g_st.on_vault_f != 0 ||
            (g_st.on_hang_f == 0 && (g_st.on_ground_f != 0 || g_st.on_nso_f != 0 || g_st.on_air_f != 0))) {
            g_st.rb_hang_vault_swap_ticks = 0;
        } else {
            --g_st.rb_hang_vault_swap_ticks;
        }
    }
    if (g_st.trick_intent_ticks > 0) --g_st.trick_intent_ticks;
    if (g_st.trick_cooldown_ticks > 0) --g_st.trick_cooldown_ticks;
    if (g_st.trick_takeoff_ticks > 0) --g_st.trick_takeoff_ticks;
    if (g_st.wall_eject_hold_ticks > 0) --g_st.wall_eject_hold_ticks;
    if (g_st.b_recent_ticks > 0) --g_st.b_recent_ticks;
    if (g_st.a_recent_ticks > 0) --g_st.a_recent_ticks;
    if (g_st.b_to_a_skip_ticks > 0) --g_st.b_to_a_skip_ticks;
    if (g_st.a_to_b_same_obj_ticks > 0) --g_st.a_to_b_same_obj_ticks;
    if (g_st.l3_landing_roll_ticks > 0) --g_st.l3_landing_roll_ticks;
    // v5.33 ([A-22]): Single Roll Owner guard countdown (cleared on air/hang/nso/vault/combat)
    if (g_st.vanilla_roll_guard_ticks > 0) {
        if (g_st.on_air_f != 0 || g_st.on_hang_f != 0 || g_st.on_nso_f != 0 || g_st.on_vault_f != 0 || g_st.combat_ticks > 0) {
            g_st.vanilla_roll_guard_ticks = 0;
        } else {
            --g_st.vanilla_roll_guard_ticks;
        }
    }
    if (g_st.haybale_arc_latch_ticks > 0) --g_st.haybale_arc_latch_ticks;
    if (g_st.flip_wall_catch_guard_ticks > 0) --g_st.flip_wall_catch_guard_ticks;
    if (g_st.landing_open_leap_guard_ticks > 0) --g_st.landing_open_leap_guard_ticks;
    if (g_st.midair_flip_req_ticks > 0) {
        if (--g_st.midair_flip_req_ticks == 0) g_st.midair_flip_kind = TRICK_NONE;
    }
    if (g_st.midair_dive_req_ticks > 0) {
        --g_st.midair_dive_req_ticks;
    }
    if (g_st.on_air_f != 0) {
        g_st.live_arc_launch_grace_ticks = 0;
    } else {
        // v4.48 Fix: SyncArcFlipDurationHelper snapshots live_arc_active=1 on Frame 0 while on_air_f==0.
        // Keep live_arc_active alive across the launch grace window until HumanInAir sets on_air_f=1,
        // and wipe IMMEDIATELY on air->ground/hang touchdown (prev_on_air_f != 0) or grace expiry!
        if (g_st.live_arc_launch_grace_ticks > 0) --g_st.live_arc_launch_grace_ticks;
        if (g_st.prev_on_air_f != 0 || g_st.live_arc_launch_grace_ticks == 0) {
            if (g_st.live_arc_rate_active != 0) {
                if (g_st.pPlayerActionComp != 0u && g_st.flip_playrate_active == 0 &&
                    g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
                    g_st.roll_rate_active == 0 && g_st.vault_wide_rate_active == 0 &&
                    g_st.crouch_on == 0) {
                    SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
                }
                g_st.live_arc_rate_active = 0;
                g_st.live_arc_play_rate = 1.0f;
            }
            g_st.live_arc_active = 0;
            g_st.live_arc_is_open = 0;
            g_st.live_arc_launch_grace_ticks = 0;
            g_st.midair_flip_req_ticks = 0;
            g_st.midair_flip_kind = TRICK_NONE;
            g_st.midair_dive_req_ticks = 0;
            g_st.midair_dive_used_this_air = 0;
            g_st.midair_dive_active = 0;
            g_st.rt_vault_air_blend_armed = 0;
            g_st.rt_vault_air_blend_alias = 0;
            g_st.midair_dive_s2_u = 0.0f;
            g_st.midair_dive_s2_orig_rate = 1.0f;  // v5.25: single Frame-0 weight set (removed dead per-frame ramp state)
        }
    }

    if (g_st.flip_capsule_active != 0 &&
        (g_cfg.enable_tuck_capsule == 0 ||
         (g_st.flip_capsule_active == 1u && g_st.arc_flip_host_alias == 0u) ||
         (g_st.flip_capsule_active == 2u && g_st.live_arc_active == 0u) ||
         g_st.on_ground_f != 0 || g_st.on_hang_f != 0 || g_st.on_nso_f != 0 || g_st.on_vault_f != 0)) {
        RestorePlayerFlipCapsule();
    }

    if (g_st.on_air_f != 0 && g_st.trick_used_this_air != 0) {
        ClearTrickTakeoffState();
        g_st.wall_eject_hold_ticks = 0;
        g_st.wall_trick_pending = 0;
    }
    if (g_st.trick_air_lock_ticks > 0) {
        --g_st.trick_air_lock_ticks;
    } else if (g_st.trick_cooldown_ticks == 0 && g_st.on_air_f == 0) {
        g_st.trick_used_this_air = 0;
    }
    if (g_st.trick_intent_ticks == 0) {
        g_st.wall_eject_hold_ticks = 0;
        g_st.wall_trick_pending = 0;
        if (g_st.trick_takeoff_ticks == 0) {
            g_st.trick_launch_tier = 0;
            g_st.v4_selected_trick = TRICK_NONE;
        }
    }
    if (g_st.trick_takeoff_ticks == 0) {
        ClearTrickTakeoffState();
    }
    if (g_st.flip_playrate_active != 0 && g_st.trick_intent_ticks == 0 &&
        g_st.trick_air_lock_ticks == 0 && g_st.arc_flip_host_alias == 0) {
        ResetPlayerFlipPlayRateAndArcState(g_st.pPlayerActionComp, false);
    }

    // Restored RT-only upward wall-run ClimbPlayRate application & auto-restore
    if (g_st.wallrun_rate_pending > 0 && --g_st.wallrun_rate_pending == 0) {
        if (g_st.pPlayerActionComp != 0u && g_st.arc_flip_host_alias == 0u &&
            g_cfg.rt_wallrun_play_rate > 1.02f) {
            if (SafeSetLayerPlayRate(g_st.pPlayerActionComp, g_cfg.rt_wallrun_play_rate)) {
                g_st.wallrun_boost_active = 1;
                g_st.wallrun_rate_age = 0;
                if (g_cfg.log_actions != 0 &&
                    (g_st.last_wallrun_log_tick == ~0u || g_st.tick_counter - g_st.last_wallrun_log_tick >= 45u)) {
                    g_st.last_wallrun_log_tick = g_st.tick_counter;
                    LogLine("[WALLRUN_RT] ClimbPlayRate=%.2fx", static_cast<double>(g_cfg.rt_wallrun_play_rate));
                }
            }
        }
    }
    if (g_st.wallrun_boost_active != 0) {
        ++g_st.wallrun_rate_age;
        if (g_st.wallrun_rate_age > 90u ||
            (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && IsPlayerResetToGroundAlias(g_st.last_alias))) {
            g_st.wallrun_boost_active = 0;
            g_st.wallrun_rate_age = 0;
            if (g_st.pPlayerActionComp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
                g_st.wall_settle_rate_active == 0 && g_st.roll_rate_active == 0) {
                SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
            }
        }
    }
    if (g_st.gait_rate_active != 0 &&
        g_st.active_layer == LAYER_COMBAT &&
        g_st.pPlayerActionComp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
        g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
        g_st.roll_rate_active == 0 && g_st.vault_wide_rate_active == 0 && g_st.crouch_on == 0) {
        SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
        g_st.gait_rate_val = 1.0f;
        g_st.gait_rate_active = 0;
    }

    // 2. Reset all per-tick hook ABI flags to clean neutral defaults
    // v4.55 Pass A5: Safety watchdog against any stuck on_vault_f (mutually exclusive with HumanInAir or >120t / 2.0s)
    if (g_st.on_vault_f != 0) {
        if (g_st.on_air_f != 0) {
            g_st.on_vault_f = 0;
            g_st.on_vault_hold_ticks = 0;
        } else if (++g_st.on_vault_hold_ticks > 120u) {
            g_st.on_vault_f = 0;
            g_st.on_vault_hold_ticks = 0;
            g_st.vault_phase0_glide_active = 0;
            g_st.vault_direct_valid_f = 0;
            g_st.vault_from_roof_lip_f = 0;
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_WATCHDOG] cleared stale on_vault_f (>120t)");
            }
        }
    } else {
        g_st.on_vault_hold_ticks = 0;
    }
    const uint8_t grab_gate_cfg = static_cast<uint8_t>(g_cfg.vault_grab_gate_ticks > 0 ? g_cfg.vault_grab_gate_ticks : 14);
    const bool just_entered_vault = (g_st.on_vault_f != 0 && g_st.prev_on_vault_f == 0);
    const bool just_exited_vault = (g_st.on_vault_f == 0 && g_st.prev_on_vault_f != 0);
    const bool just_vault_committed = (g_st.vault_commit_pulse_f != 0);
    if (just_vault_committed) {
        g_st.vault_commit_pulse_f = 0;
        g_st.vault_grab_gate_ticks = grab_gate_cfg;
        g_st.v4_native_vault_armed_ticks = 0;
        g_st.v4_air_vault_timing_ticks = 0;
        g_st.air_rb_fresh_f = 0;
        g_st.v4_air_vault_touchdown_f = 0;
        g_st.vault_chain_pending_ticks = 0;
        g_st.trick_used_this_air = 0;
        ResetVaultWideFinishState(g_st.pPlayerActionComp);
    }
    const int raw_air_win = (g_cfg.vault_air_timing_ticks > 0) ? g_cfg.vault_air_timing_ticks : 45;
    const uint8_t cfg_air_win = static_cast<uint8_t>((raw_air_win > 180) ? 180 : raw_air_win);
    bool armed_just_carried_air = false;
    if (g_st.on_vault_f != 0) {
        g_st.v4_native_vault_active_ticks = 5;
        g_st.v4_native_vault_armed_ticks = 0;
        g_st.v4_air_vault_timing_ticks = 0;
        g_st.air_rb_fresh_f = 0;
        g_st.v4_air_vault_touchdown_f = 0;
        if (g_st.vault_chain_pending_ticks > 0) --g_st.vault_chain_pending_ticks;
        g_st.swing_vault_latch = 0;
        g_st.roam_hang_vault_latch = 0;
        g_st.roam_bar_vault_latch = 0;
        g_st.vault_grab_gate_ticks = grab_gate_cfg;
    } else {
        if (g_st.vault_wide_finish_phase != 0u || g_st.vault_wide_rate_active != 0u) {
            ResetVaultWideFinishState(g_st.pPlayerActionComp);
        }
        // v5.07: Single clean owner for clearing direct-vault & Phase-0 state AFTER genuine vault exit!
        // Protects the 1..4 tick handoff window after EnterHumanVaultDirectFromGround so AssassinTaskGround::OnExit
        // (+0x15E0C30) can NEVER wipe vault_phase0_glide_active before HumanVault::OuterUpdate runs!
        if (g_st.vault_direct_enter_tick == 0u || (g_st.tick_counter - g_st.vault_direct_enter_tick) > 4u) {
            g_st.vault_phase0_glide_active = 0u;
            g_st.vault_direct_valid_f = 0u;
            g_st.vault_from_roof_lip_f = 0u;
        }
        // v4.55 Pass A3 / v4.75: Clear Phase-2 hub linger & stale vault_grab_gate_ticks IMMEDIATELY once Ezio
        // lands, perches, or grabs a wall/bar after vault exit (zero lingering disable_ledge_grab into running!).
        if (g_st.on_ground_f != 0 || g_st.on_nso_f != 0 || g_st.on_hang_f != 0) {
            g_st.v4_native_vault_active_ticks = 0;
            if (!just_vault_committed && g_st.on_air_f == 0 &&
                g_st.v4_native_vault_armed_ticks == 0 && g_st.vault_approach_ticks == 0) {
                g_st.vault_grab_gate_ticks = 0;
            }
        } else if (g_st.v4_native_vault_active_ticks > 0) {
            --g_st.v4_native_vault_active_ticks;
        }
        const bool had_armed_vault = (g_st.v4_native_vault_armed_ticks > 0u);
        if (g_st.v4_native_vault_armed_ticks > 0) --g_st.v4_native_vault_armed_ticks;
        // Hard non-mid-air guard for Phase-1 ground/NSO arming (mid-air uses tight v4_air_vault_timing_ticks only!)
        // If Ezio just entered air with an unconsumed RB vault arm, hand off into v4_air_vault_timing_ticks -> +0x06D3CB0!
        if (g_st.on_air_f != 0 && g_st.swing_launch_latch == 0 && g_st.swing_vault_latch == 0) {
            if (had_armed_vault && g_st.prev_on_air_f == 0 && !just_vault_committed &&
                g_st.vault_approach_ticks == 0u && g_st.v4_air_vault_timing_ticks == 0u &&
                g_st.vault_jump_interrupt_f == 0u) {
                g_st.v4_air_vault_timing_ticks = cfg_air_win;
                armed_just_carried_air = true;
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_AIR_CARRY] var=%u mode=%s win=%ut",
                            static_cast<unsigned>(g_st.v4_vault_variant),
                            g_st.v4_vault_entry_rt ? "RT" : "LT",
                            static_cast<unsigned>(cfg_air_win));
                }
            }
            g_st.v4_native_vault_armed_ticks = 0;
        }
        // v5.38/v5.46 ([A-23]): Decay single-phase crouch-shuffle window (13/14/15) & cleanly restore 1.00x play rate!
        if (g_st.vault_crouch_shuffle_handoff_ticks > 0u) --g_st.vault_crouch_shuffle_handoff_ticks;
        // v5.94 (Pass 80): Pause vault_strip_roll_tr_ticks decay across active L3 rolls (and keep >=30t if armed)
        // so HumanGround's stale vault 0x082FB27C (GF#6279) NEVER leaks out after a post-vault L3 roll!
        if (g_st.roll_active > 0) {
            if (g_st.vault_strip_roll_tr_ticks > 0u && g_st.vault_strip_roll_tr_ticks < 30u) {
                g_st.vault_strip_roll_tr_ticks = 30u;
            }
        } else if (g_st.vault_strip_roll_tr_ticks > 0u) {
            --g_st.vault_strip_roll_tr_ticks;
        }
        if (g_st.ezio_fse_entry_seen_ticks > 0u) --g_st.ezio_fse_entry_seen_ticks;
        if (g_st.on_air_f == 0) {
            g_st.momentum_land_smooth_f = 0u;
        }
        // v5.58 ([A-23]): Track true airborne entry/peak Z across air spans & step earned shuffle run-out!
        if (g_st.on_air_f != 0u) {
            if (g_st.air_z_tracked_f == 0u) {
                g_st.air_entry_z = g_st.player_coords.z;
                g_st.air_peak_z = g_st.player_coords.z;
                g_st.air_z_tracked_f = 1u;
            } else if (g_st.player_coords.z > g_st.air_peak_z) {
                g_st.air_peak_z = g_st.player_coords.z;
            }
        } else if (g_st.prev_on_air_f == 0u &&
                   (g_st.on_ground_f != 0u || g_st.on_hang_f != 0u || g_st.on_nso_f != 0u || g_st.on_vault_f != 0u)) {
            g_st.air_z_tracked_f = 0u;
            g_st.air_entry_z = 0.0f;
            g_st.air_peak_z = 0.0f;
            if (g_st.shuffle_runout_phase == 0u) {
                g_st.last_jump_was_flat_open_f = 0u;
            }
        }
        if (g_st.shuffle_bypass_blend_ticks > 0u) --g_st.shuffle_bypass_blend_ticks;
        if (g_st.shuffle_runout_phase != 0u) {
            StepEarnedShuffleRunOut(g_st.pPlayerActionComp);
        }
        const bool shuffle_interrupt =
            (g_st.on_hang_f != 0 || g_st.on_air_f != 0 || g_st.on_hide_f != 0 || g_st.roll_active != 0 || g_st.combat_ticks > 0);
        if (g_st.vault_crouch_shuffle_style >= 13u &&
            (g_st.vault_crouch_shuffle_handoff_ticks == 0u || shuffle_interrupt || g_st.on_vault_f != 0)) {
            ClearShuffleRunOutState(g_st.pPlayerActionComp, false);
        }
        if (shuffle_interrupt) {
            g_st.vault_crouch_shuffle_handoff_ticks = 0u;
            g_st.vault_crouch_shuffle_style = 0u;
            if (g_st.roll_active == 0) {
                g_st.vault_strip_roll_tr_ticks = 0u;
            }
            g_st.ezio_fse_entry_seen_ticks = 0u;
        }
        if (g_st.v4_native_vault_active_ticks == 0) {
            g_st.vault_wide_blocked_f = 0;
            if (g_st.on_air_f == 0) {
                g_st.vault_to_fall_f = 0;
                // v5.34/v5.35 ([A-24]): Preserve vault_land_smooth_f while roll_active > 0 so low-lip edge rolls
                // carry smooth landing protection across the 1-3 ground ticks into HumanInAir!
                if (g_st.on_vault_f == 0 && g_st.vault_ji_commit_pending_f == 0 &&
                    g_st.vault_rt_carry_f == 0 && g_st.roll_active == 0) {
                    g_st.vault_land_smooth_f = 0;
                }
                if (g_st.roam_hang_vault_latch == 0) {
                    g_st.vault_roam_perch_f = 0;
                }
            }
            if (g_st.on_hang_f != 0 || g_st.on_nso_f != 0 || g_st.on_hide_f != 0 || g_st.combat_ticks > 0) {
                g_st.vault_land_smooth_f = 0;
            }
            if (!just_vault_committed && g_st.v4_native_vault_armed_ticks == 0 && g_st.v4_air_vault_timing_ticks == 0 &&
                g_st.vault_chain_pending_ticks == 0 &&
                g_st.vault_approach_ticks == 0 && g_st.on_vault_f == 0) {
                g_st.v4_vault_variant = 0;
            }
        }
    }
    if (g_st.trick_intent_ticks > 0 && IsFlipTrick(g_st.v4_selected_trick)) {
        g_st.vault_to_fall_f = 0;
        g_st.vault_land_smooth_f = 0;
    }
    g_st.v4_vanilla_target_f = 0;
    g_st.freeform_enable = 0;
    g_st.forced_step_enable = 0;
    g_st.vault_enable = 0;
    g_st.vault_inner_ledge_enable = 0;
    g_st.dive_beam_enable = 0;
    g_st.dive_beam_far_enable = 0;
    g_st.vault_landing_far_enable = 0;
    g_st.vault_landing_low_enable = 0;
    g_st.disable_ledge_grab_enable = 0;
    g_st.forced_ledge_grab_enable = 0;
    g_st.wall_collision_catch_enable = 0;
    g_st.block_passive_breakfall_f = 0;
    g_st.block_air_tackle_f = (g_cfg.enabled != 0 && g_st.pause_f == 0) ? 1 : 0;
    g_st.b_drop_hold_f = 0;
    g_st.force_outer_hang_180_f = 0;
    g_st.force_untargeted_flat_flip_f = 0;
    g_st.ground_sprint_only_f = 0;
    g_st.lt_jog_lock_f = 0;
    g_st.ground_smooth_steer_f = 0;
    g_st.ground_suppress_runstop_f = 0;
    if (g_st.crouch_on == 0) g_st.crouch_steer_active = 0;
    g_st.block_uncommanded_climb_f = 0;
    g_st.block_passive_ground_mount_f = 0;
    g_st.block_passive_nso_jump_f = 0;
    g_st.wall_climb_gated_f = 0;
    g_st.wall_entry_active_f = 0;
    g_st.allow_untargeted_edge_leap_f = 0;
    g_st.nso_open_edge_leap_f = 0;
    g_st.allow_open_hang_eject_f = 0;
    g_st.rt_block1_expand_f = 0;
    g_st.up_box_expand_f = 0;
    g_st.hang_sm0_box_f = 0;
    g_st.block_edge_prime_loop_f = 0;
    g_st.flip_haybale_priority_f = 0;
    g_st.a_press_jump_f = 0;
    g_st.forced_hang_enable = 0;
    g_st.vanilla_beam_entry_enable = 1;
    g_st.swing_b_vault_f = 0;
    g_st.swing_block_180_f = 0;
    g_st.swing_allow_release_f = 0;
    g_st.allow_stand_on_poles_f = (g_cfg.allow_stand_on_poles != 0) ? 1 : 0;
    // v4.14 Pass 2: honor 3-band camera overhead-bar natural grab vs perch-on-top air latch
    // (explicit A Force-Foot, B Force-Grab, X Freeform, or Horse Flip below always override these!)
    if (g_st.on_hang_f != 0) {
        g_st.auto_bar_grab_ticks = 0;
        g_st.auto_bar_perch_ticks = 0;
    } else {
        if (g_st.auto_bar_grab_ticks > 0) {
            --g_st.auto_bar_grab_ticks;
            g_st.vanilla_beam_entry_enable = 0;
            g_st.allow_stand_on_poles_f = 0;
        } else if (g_st.auto_bar_perch_ticks > 0) {
            --g_st.auto_bar_perch_ticks;
            g_st.vanilla_beam_entry_enable = 1;
            g_st.allow_stand_on_poles_f = 1;
        }
    }
    g_st.disable_stumble_f = (g_cfg.disable_stumble != 0) ? 1 : 0;
    g_st.target_rank_mode = 0;
    g_st.lt_edge_mode = 0;
    g_st.parkour_down_edge_hang_f = 0;
    if (g_st.flat_ground_open_jump_f > 0u) --g_st.flat_ground_open_jump_f;
    if (g_st.on_hang_f != 0u || g_st.on_nso_f != 0u || g_st.on_vault_f != 0u || g_st.combat_ticks > 0) {
        g_st.flat_ground_open_jump_f = 0u;
    }
    g_st.diagonal_eject_enable = 0;
    g_st.lt_single_step_climb_f = 0;
    if (g_st.wall_flick_eject_ticks > 0) {
        const bool on_wall_for_decay =
            (g_st.on_hang_wall_f != 0 || g_st.player_wall_hang_latch != 0) &&
            g_st.on_air_f == 0;
        const bool wall_eject_winding_decay =
            on_wall_for_decay &&
            (g_st.last_alias == 0x011FFC1Au || g_st.last_alias == 0x011FFC1Bu);
        const bool wall_settle_hold_decay =
            on_wall_for_decay &&
            IsWallHangUninterruptibleSettleAlias(g_st.last_alias) &&
            g_st.wall_flick_settle_hold_ticks < 66u;
        if (wall_eject_winding_decay) {
            // v6.14 (Pass 95C-4): Never let the latched flick expire mid-200ms 0x011FFC1A/B windup before 0x01157C6B reads launch dir!
            if (g_st.wall_flick_eject_ticks < 6u) g_st.wall_flick_eject_ticks = 6u;
        } else if (wall_settle_hold_decay) {
            // v6.16 (Pass 96B): Hold latched flick alive at >=12t (200ms) across uninterruptible wall-catch / 0x3BD06488
            // settle (max 66t = 1.1s) so Gate #3 fires on Frame 0 the instant 0x0106F2E8 opens (still cancelled by wall-climb!).
            ++g_st.wall_flick_settle_hold_ticks;
            if (g_st.wall_flick_eject_ticks > 12u) --g_st.wall_flick_eject_ticks;
            else if (g_st.wall_flick_eject_ticks < 12u) g_st.wall_flick_eject_ticks = 12u;
        } else {
            --g_st.wall_flick_eject_ticks;
            if (g_st.wall_flick_eject_ticks == 0) {
                g_st.wall_flick_settle_hold_ticks = 0;
                g_st.wall_flick_sx = 0.0f;
                g_st.wall_flick_sy = 0.0f;
                g_st.wall_flick_wx = 0.0f;
                g_st.wall_flick_wy = 0.0f;
                g_st.wall_flick_world_valid = 0;
            }
        }
    } else {
        g_st.wall_flick_settle_hold_ticks = 0;
    }
    if (g_st.cal_sample_cooldown > 0) --g_st.cal_sample_cooldown;
    g_st.wall_eject_armed_f = 0;
    g_st.wall_bypass_climb_f = 0;
    g_st.wallrun_eject_skip_grab_f = 0;
    g_st.swing_side_rad = g_cfg.swing_side_deg * 0.0174532925f;
    g_st.swing_back_rad = g_cfg.swing_back_deg * 0.0174532925f;
    // v4.22 Pass 1c: Clean dive_beam_f lifecycle (NEVER wipe during ground/wall Force-Grab takeoff windup!).
    // Clears automatically on air->non-air landing/catch edge, after 90-tick (~1.5s) missed-dive freefall safety valve,
    // after 45-tick (~0.75s) grounded abort without lifting off, or when releasing Force-Grab while not in air.
    const bool just_touched_from_air = (g_st.prev_on_air_f != 0 && g_st.on_air_f == 0);
    bool air_td_first_tick = false;
    // v4.82 Pass C / v4.87 / v5.01 ([A-10]): Carry buffered mid-vault RB chain across vault exit when Action 8 didn't direct-chain Obj 2,
    // AND preserve an early Stage-1 (ov=0) or 67ms VAULT_TR_ANIM lip-plant Double-Kong/chain buffer until HumanVault (on_vault_f==1) starts!
    const bool in_vault_tr_over =
        (g_st.vault_tr_over_alias != 0u && (g_st.tick_counter - g_st.vault_tr_over_tick) <= 12u);
    bool chain_just_carried_air = false;
    if (g_st.vault_chain_pending_ticks > 0 && g_st.on_vault_f == 0 && !just_vault_committed) {
        if (g_st.vault_approach_ticks > 0u || in_vault_tr_over) {
            --g_st.vault_chain_pending_ticks;
        } else if (g_st.on_air_f != 0) {
            g_st.v4_vault_variant = g_st.vault_chain_var;
            g_st.v4_vault_entry_rt = g_st.vault_chain_rt;
            g_st.v4_air_vault_timing_ticks = cfg_air_win;
            g_st.v4_native_vault_armed_ticks = 0u;
            g_st.v4_native_vault_active_ticks = 0u;
            g_st.vault_chain_pending_ticks = 0u;
            g_st.auto_freerun_unlocked = 1;
            chain_just_carried_air = true;
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_CHAIN_CARRY] to=AIR var=%u mode=%s win=%ut",
                        static_cast<unsigned>(g_st.v4_vault_variant),
                        g_st.v4_vault_entry_rt ? "RT" : "LT", static_cast<unsigned>(cfg_air_win));
            }
        } else if (g_st.on_ground_f != 0 || g_st.on_nso_f != 0 || g_st.on_hang_f != 0) {
            const bool c_free_bar = (g_st.on_hang_f != 0 && g_st.on_hang_free_f != 0);
            const bool c_wall_hang = (g_st.on_hang_wall_f != 0) || (g_st.on_hang_f != 0 && g_st.on_hang_free_f == 0);
            const bool c_nso = (g_st.on_nso_f != 0);
            g_st.v4_vault_variant = g_st.vault_chain_var;
            g_st.v4_vault_entry_rt = g_st.vault_chain_rt;
            g_st.vault_chain_pending_ticks = 0u;
            g_st.v4_native_vault_active_ticks = 0u;
            if (c_free_bar) {
                g_st.v4_air_vault_touchdown_f = 2u;
            } else if (c_wall_hang) {
                g_st.v4_native_vault_armed_ticks = 18u;
                g_st.rb_hang_vault_swap_ticks = 24u;
                g_st.v4_air_vault_touchdown_f = 1u;
                g_st.wall_catch_stick_guard = 0;
                g_st.auto_freerun_unlocked = 1;
                air_td_first_tick = true;
            } else {
                const uint8_t c_win = c_nso ? 20u : 28u;
                g_st.v4_native_vault_armed_ticks = c_win;
                g_st.v4_air_vault_touchdown_f = 1u;
                g_st.auto_freerun_unlocked = 1;
                air_td_first_tick = !c_nso;
            }
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_CHAIN_CARRY] to=%s var=%u mode=%s win=%ut",
                        c_free_bar ? "BAR" : (c_wall_hang ? "WALL" : (c_nso ? "NSO" : "GND")),
                        static_cast<unsigned>(g_st.v4_vault_variant),
                        g_st.v4_vault_entry_rt ? "RT" : "LT",
                        static_cast<unsigned>(g_st.v4_native_vault_armed_ticks));
            }
        } else {
            --g_st.vault_chain_pending_ticks;
        }
    }
    // Pure Design 2 Mid-Air & Bar-Swing RB Contact-Vault Window (+0x06D3CB0 + touchdown fallback)
    if (g_st.on_air_f != 0) {
        if (!chain_just_carried_air && !armed_just_carried_air && g_st.v4_air_vault_timing_ticks > 0) --g_st.v4_air_vault_timing_ticks;
    } else if (just_touched_from_air && g_st.v4_air_vault_timing_ticks > 0 && g_st.on_vault_f == 0) {
        g_st.air_rb_fresh_f = 0u;
        const bool td_free_bar = (g_st.on_hang_f != 0 && g_st.on_hang_free_f != 0);
        const bool td_wall_hang = (g_st.on_hang_wall_f != 0) || (g_st.on_hang_f != 0 && g_st.on_hang_free_f == 0);
        if (td_free_bar) {
            g_st.v4_air_vault_touchdown_f = 2u;
            g_st.v4_air_vault_timing_ticks = 0u;
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_AIR_TD] touchdown=BAR var=%u", static_cast<unsigned>(g_st.v4_vault_variant));
            }
        } else if (td_wall_hang) {
            // v5.49 (Stage 1B-2): Never re-inflate a decaying mid-air vault latch on touchdown!
            const uint8_t wall_td = (g_st.v4_air_vault_timing_ticks > 12u) ? 12u : g_st.v4_air_vault_timing_ticks;
            g_st.v4_native_vault_armed_ticks = wall_td;
            g_st.rb_hang_vault_swap_ticks = (wall_td > 0u) ? static_cast<uint8_t>(wall_td + 6u) : 0u;
            g_st.v4_air_vault_touchdown_f = 1u;
            g_st.v4_air_vault_timing_ticks = 0u;
            g_st.wall_catch_stick_guard = 0;
            g_st.auto_freerun_unlocked = 1;
            air_td_first_tick = true;
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_AIR_TD] touchdown=WALL var=%u win=%ut swap=%ut",
                        static_cast<unsigned>(g_st.v4_vault_variant),
                        static_cast<unsigned>(wall_td),
                        static_cast<unsigned>(g_st.rb_hang_vault_swap_ticks));
            }
        } else if (g_st.on_ground_f != 0 || g_st.on_nso_f != 0) {
            const bool td_nso = (g_st.on_nso_f != 0);
            // v5.49 (Stage 1B-2): Cap post-touchdown carry strictly to remaining ticks <= 12t (~200ms GND, <=10t NSO)
            // instead of re-inflating up to 28..36t (kills v5.48 L171->L173 769ms zombie uphill vault!).
            const uint8_t max_td = td_nso ? 10u : 12u;
            const uint8_t td_win = (g_st.v4_air_vault_timing_ticks > max_td) ? max_td : g_st.v4_air_vault_timing_ticks;
            g_st.v4_native_vault_armed_ticks = td_win;
            g_st.v4_air_vault_touchdown_f = 1u;
            g_st.v4_air_vault_timing_ticks = 0u;
            g_st.auto_freerun_unlocked = 1;
            air_td_first_tick = !td_nso;
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_AIR_TD] touchdown=%s var=%u win=%ut",
                        td_nso ? "NSO" : "GND",
                        static_cast<unsigned>(g_st.v4_vault_variant), static_cast<unsigned>(td_win));
            }
        } else {
            g_st.v4_air_vault_timing_ticks = 0u;
        }
    } else if (g_st.swing_vault_latch != 0 && g_st.swing_launch_latch > 0 && g_st.v4_air_vault_timing_ticks > 0u) {
        // Preserve Bar-Swing RB air-contact vault window across bar release frames until on_air_f == 1!
        g_st.air_rb_fresh_f = 0u;
    } else if ((g_st.on_nso_f != 0 || g_st.on_hang_f != 0 || g_st.wall_eject_hold_ticks > 0 ||
                g_st.vault_rt_dive_entry_f != 0 || g_st.arc_is_vault_f == 1u) &&
               g_st.v4_air_vault_timing_ticks > 0u) {
        // v5.11/v5.30: Preserve NSO, Wall-Eject, & Ground RT Dive-to-Vault air-contact window across launch frames until on_air_f == 1!
        g_st.air_rb_fresh_f = 0u;
        --g_st.v4_air_vault_timing_ticks;
    } else {
        g_st.v4_air_vault_timing_ticks = 0u;
        g_st.air_rb_fresh_f = 0u;
    }
    if (g_st.v4_air_vault_touchdown_f == 1u && g_st.v4_native_vault_armed_ticks == 0 && g_st.v4_air_vault_timing_ticks == 0) {
        g_st.v4_air_vault_touchdown_f = 0u;
    }
    if (just_touched_from_air) {
        g_st.dive_beam_f = 0;
        g_st.dive_open_untargeted_f = 0;
        g_st.dive_beam_air_ticks = 0;
        g_st.dive_beam_ground_ticks = 0;
    }
    if (g_st.dive_beam_f != 0 && g_st.on_air_f != 0) {
        g_st.dive_beam_ground_ticks = 0;
        if (g_st.dive_beam_air_ticks < 0xFFFFu) ++g_st.dive_beam_air_ticks;
        if (g_st.dive_beam_air_ticks >= 90u) {
            g_st.dive_beam_f = 0;
            g_st.dive_beam_air_ticks = 0;
        }
    } else if (g_st.dive_beam_f != 0 && g_st.on_air_f == 0 && g_st.on_ground_f != 0) {
        g_st.dive_beam_air_ticks = 0;
        if (g_st.dive_beam_ground_ticks < 0xFFFFu) ++g_st.dive_beam_ground_ticks;
        if (g_st.dive_beam_ground_ticks >= 45u) {
            g_st.dive_beam_f = 0;
            g_st.dive_beam_ground_ticks = 0;
        }
    } else if (g_st.dive_beam_f == 0) {
        g_st.dive_beam_air_ticks = 0;
        g_st.dive_beam_ground_ticks = 0;
    }
    g_st.prev_on_air_f = (g_st.on_air_f != 0) ? 1 : 0;

    if (!esi || g_st.pause_f != 0 || g_cfg.enabled == 0) {
        g_st.v4_vanilla_target_f = 1;
        g_st.block_air_tackle_f = 0;
        return;
    }

    // 3. Read 0-frame-lag live controller inputs from raw_act (freshly copied at +0x1829312 right AFTER
    //    XInputGetState; CapturePadHelper @ +0x182A92F runs BEFORE XInputGetState and lags 1 frame on both
    //    press and release!) + KBM fallbacks
    bool lt_held = (g_st.raw_act[PAD_LT] != 0) || (g_st.kbm[K_ALT] != 0) || (g_st.kbm[K_F] != 0);
    bool rt_held = (g_st.raw_act[PAD_RT] != 0) || (g_st.kbm[K_MB2] != 0);
    const bool a_held  = (g_st.raw_act[PAD_A]  != 0) || (g_st.kbm[K_SPACE] != 0);
    const bool x_held  = (g_st.raw_act[PAD_X]  != 0) || (g_st.kbm[K_MB1] != 0);
    const bool y_held  = (g_st.raw_act[PAD_Y]  != 0);
    const bool b_held  = (g_st.raw_act[PAD_B]  != 0) || (g_st.kbm[K_E] != 0) || (g_st.kbm[K_C] != 0);
    const bool lb_now  = (g_st.raw_act[PAD_LB] != 0);
    const bool rb_now  = (g_st.raw_act[PAD_RB] != 0);
    const bool ls_now  = (g_st.raw_act[PAD_LS] != 0);
    const bool rs_now  = (g_st.raw_act[PAD_RS] != 0);

    float* stick_xy = reinterpret_cast<float*>(esi + 0x190);
    const float raw_sx = stick_xy[0];
    const float raw_sy = stick_xy[1];
    struct PrevStickSaver {
        float x, y;
        ~PrevStickSaver() {
            g_st.prev_stick_x = x;
            g_st.prev_stick_y = y;
        }
    } prev_stick_saver{raw_sx, raw_sy};
    const float raw_mag = std::sqrt(raw_sx * raw_sx + raw_sy * raw_sy);
    const bool stick_pushed = (raw_mag >= g_cfg.stick_deadzone);
    const bool parkour_stick_pushed = (raw_mag >= g_cfg.target_stick_min);
    const bool dir_nonzero = (std::fabs(g_st.direction_input.x) > 1e-5f || std::fabs(g_st.direction_input.y) > 1e-5f);
    g_st.stick_pushed_f = (stick_pushed || dir_nonzero) ? 1 : 0;
    g_st.stick_parkour_pushed_f = parkour_stick_pushed ? 1 : 0;
    if (!stick_pushed) g_st.relative_input_f = 0.0f;
    // v6.04 (Pass 90): Signed world-stick alignment vs Ezio's facing (+1=forward, 0=90deg turn, -1=pull-back).
    if (stick_pushed) {
        const float cf_len = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x +
                                       g_st.cam_forward.y * g_st.cam_forward.y);
        const float pr_len = std::sqrt(g_st.player_rotation.x * g_st.player_rotation.x +
                                       g_st.player_rotation.y * g_st.player_rotation.y);
        g_st.stick_fwd_dot = (cf_len > 1e-4f && pr_len > 1e-4f)
            ? ComputeWallStickIntoDot(raw_sx, raw_sy, raw_mag, nullptr)
            : std::clamp(raw_sy / raw_mag, -1.0f, 1.0f);
    } else if (dir_nonzero) {
        const float pf_len = std::sqrt(g_st.player_rotation.x * g_st.player_rotation.x +
                                       g_st.player_rotation.y * g_st.player_rotation.y);
        const float dl = std::sqrt(g_st.direction_input.x * g_st.direction_input.x +
                                   g_st.direction_input.y * g_st.direction_input.y);
        g_st.stick_fwd_dot = (pf_len > 1e-4f && dl > 1e-4f)
            ? std::clamp((g_st.direction_input.x * g_st.player_rotation.x +
                          g_st.direction_input.y * g_st.player_rotation.y) / (pf_len * dl), -1.0f, 1.0f)
            : 1.0f;
    } else {
        g_st.stick_fwd_dot = 1.0f;
    }

    const bool perched_or_grounded = (g_st.on_nso_f != 0 || g_st.on_ground_f != 0) && (g_st.on_hang_f == 0);
    const bool wall_hanging_now = !perched_or_grounded && ((g_st.on_hang_wall_f != 0) || (g_st.player_wall_hang_latch != 0));
    const bool in_free_hang = !perched_or_grounded && (g_st.on_hang_f != 0) && (g_st.on_hang_free_f != 0) && (g_st.on_air_f == 0);
    const bool hanging_any_now = !perched_or_grounded && (wall_hanging_now || (g_st.on_hang_f != 0));
    const bool on_wall_hang = hanging_any_now && !in_free_hang;
    // v4.94 Pass 1 / v6.14 (Pass 95C-4): Single-truth HumanWallRun detector (no new hooks).
    // Include 0x0121847A (step1_tr_rebound Substate 6 apex) AND NSO-entry wall-runs so passive Auto-Flow (esi[0x18]=1)
    // NEVER auto-rebounds Ezio backward off the top of a wall-run before the player directs an explicit A / flick eject!
    const bool wall_run_alias_now = IsWallRunUpAlias(g_st.last_alias) || (g_st.last_alias == 0x0121847Au);
    const bool on_wall_run_now = (g_st.on_air_f == 0 && !hanging_any_now && g_st.on_vault_f == 0 &&
                                  (wall_run_alias_now ||
                                   (g_st.on_nso_f == 0 && (g_st.wallrun_boost_active != 0 || g_st.wallrun_rate_pending > 0))));
    // v6.14 (Pass 95C-4): Track direct wall-climb / wall-run transitions into overhang free-hang (cleared in air so
    // mid-air bar catches still arm Swing immediately while wall-climb -> overhang requires LS neutral first!).
    if (on_wall_hang || on_wall_run_now) {
        g_st.wall_to_overhang_guard_ticks = 14u;
    } else if (g_st.on_air_f != 0) {
        g_st.wall_to_overhang_guard_ticks = 0u;
    } else if (g_st.wall_to_overhang_guard_ticks > 0u && !in_free_hang) {
        --g_st.wall_to_overhang_guard_ticks;
    }

    // v5.06/v5.10 (Design 2): Halfway-and-Over Mid-Vault Intercept Trackers:
    //   - A or X (without RB) -> Direct Native Action 8 Jump Intercept (vault_jump_interrupt_f)
    //   - B (without RB/LB/X) -> Direct Native +0x0681590 180-deg Vault-to-Hang (vault_hang_180_latch_f)
    //   Both work identically from LT, RT, Chase (LT+RT), OR Roam (no trigger — bare A/X or bare B)!
    if (just_exited_vault && (a_held || b_held)) {
        // v5.76: Seamless post-vault A (Force-Foot) / B (Force-Grab) — clear vault_to_fall_f immediately while
        // preserving vault_grab_gate_ticks for passive anti-rubber-band if the player releases B 1 tick later!
        g_st.vault_to_fall_f = 0;
    }
    const bool ji_btn_held = a_held || (x_held && !rb_now);
    const bool hang180_btn_held = b_held && !rb_now && !lb_now && !x_held;
    const bool b_carried_from_rb = b_held && (rb_now || ((g_st.trick_btn_carried_in & 4u) != 0u));
    const bool direct_fresh = (g_st.on_vault_f != 0) && (g_st.vault_direct_valid_f != 0u) &&
                              (g_st.tick_counter >= g_st.vault_direct_enter_tick) &&
                              ((g_st.tick_counter - g_st.vault_direct_enter_tick) <= 2u);
    if (just_vault_committed && !direct_fresh) {
        g_st.vault_approach_ticks = 60u;
        g_st.vault_a_entered_held = ji_btn_held ? 1u : 0u;
        g_st.vault_a_down_ticks = 0u;
        g_st.vault_jump_interrupt_f = 0u;
        g_st.vault_b_entered_held = b_carried_from_rb ? 1u : 0u;
        g_st.vault_hang_180_latch_f = 0u;
        g_st.vault_stick_was_pushed = stick_pushed ? 1u : 0u;
        g_st.vault_release_zone = 0u;
        g_st.vault_stick_rel_ticks = 0u;
        g_st.vault_180_far_dist = 0.0f;
        g_st.vault_ji_commit_pending_f = 0u;
        g_st.vault_ji_real_jump_f = 0u;
        g_st.vault_rt_carry_f = 0u;
        g_st.vault_rt_carry_style = 0u;
        g_st.vault_touch_ticks = 0u;
        g_st.vault_over_ticks = 0u;
        g_st.vault_over_started_f = 0u;
        g_st.vault_ji_breakout_fired_f = 0u;
    }
    // v5.37 ([A-26]): Preserve vault_rt_carry_f across the 1-tick HumanVault -> HumanInAir transition frame when
    // Action 8 committed (vault_ji_commit_pending_f==1) and HumanVault::OnExit cleared on_vault_f=0 BEFORE
    // HumanInAir::OnEnter ran PrepareArcFlipStage1Helper (fixes L778 +1.19m carry targets falling back to jump pose!).
    // Clearing vault_ji_commit_pending_f=0 here guarantees automatic next-tick cleanup if takeoff ever aborts (zero leak!).
    const bool carry_handoff_keep =
        (g_st.on_vault_f == 0u) && (g_st.vault_ji_commit_pending_f != 0u) && (g_st.vault_rt_carry_f != 0u) &&
        (g_st.on_ground_f == 0u) && (g_st.on_hang_f == 0u) && (g_st.on_nso_f == 0u) &&
        (g_st.on_air_f == 0u) && (g_st.combat_ticks == 0);
    if (g_st.on_vault_f != 0) {
        if (g_st.prev_on_vault_f == 0 && g_st.vault_approach_ticks == 0u) {
            g_st.vault_a_entered_held = ji_btn_held ? 1u : 0u;
            g_st.vault_a_down_ticks = 0u;
            g_st.vault_b_entered_held = b_carried_from_rb ? 1u : 0u;
            g_st.vault_hang_180_latch_f = 0u;
            g_st.vault_stick_was_pushed = stick_pushed ? 1u : 0u;
            g_st.vault_release_zone = 0u;
            g_st.vault_stick_rel_ticks = 0u;
            g_st.vault_180_far_dist = 0.0f;
            if (!direct_fresh) {
                g_st.vault_jump_interrupt_f = 0u;
                g_st.vault_ji_commit_pending_f = 0u;
                g_st.vault_ji_real_jump_f = 0u;
                g_st.vault_rt_carry_f = 0u;
                g_st.vault_rt_carry_style = 0u;
            }
        }
        if (g_st.prev_on_vault_f == 0) {
            if (rt_held) g_st.v4_vault_entry_rt = 1u;
            else if (lt_held) g_st.v4_vault_entry_rt = 0u;
            g_st.vault_touch_ticks = 0u;
            g_st.vault_ji_breakout_fired_f = 0u;
            if (!direct_fresh) {
                g_st.vault_ji_real_jump_f = 0u;
                g_st.vault_rt_carry_f = 0u;
                g_st.vault_rt_carry_style = 0u;
            }
            g_st.vault_stick_was_pushed = stick_pushed ? 1u : 0u;
            g_st.vault_release_zone = 0u;
            g_st.vault_stick_rel_ticks = 0u;
        }
        if (g_st.vault_touch_ticks < 255u) ++g_st.vault_touch_ticks;
        if (g_st.vault_over_started_f != 0 && g_st.vault_over_ticks < 255u) ++g_st.vault_over_ticks;
        // v5.36 ([A-25]): Left-Stick Release Control during active HumanVault (with 3t debounce!):
        //   - Stick pushed: remembers push, clears release debounce & cancels any unexecuted release zone!
        //   - Stick released in 51..75% (>=3 consecutive neutral ticks): Zone 3 -> far-side 180-deg drop to hang!
        //   - 0..50% / >75% / stationary: full vault clip follow-through (Zone-1 broken entry-side 180 flip retired!).
        if (stick_pushed) {
            g_st.vault_stick_was_pushed = 1u;
            g_st.vault_release_zone = 0u;
            g_st.vault_stick_rel_ticks = 0u;
        } else if (g_st.vault_release_zone == 0u &&
                   g_st.vault_jump_interrupt_f == 0u && g_st.vault_ji_breakout_fired_f == 0u &&
                   g_st.vault_hang_180_latch_f == 0u) {
            if (g_st.vault_stick_was_pushed != 0u) {
                if (g_st.vault_stick_rel_ticks < 255u) ++g_st.vault_stick_rel_ticks;
                if (g_st.vault_stick_rel_ticks >= 3u) {
                    const uint8_t rz_style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                                 ? g_st.vault_entry_anim_var : 1u;
                    static const float kStage3NomTicks[3] = { 18.0f, 26.0f, 34.0f };
                    const float s3_rate = GetVaultWidePhase2Rate(g_st.v4_vault_entry_rt != 0u, rz_style);
                    const uint32_t s3_nom = static_cast<uint32_t>(kStage3NomTicks[rz_style - 1u] / s3_rate + 0.5f);
                    const uint32_t tot_t = static_cast<uint32_t>(g_st.vault_phase0_max_ticks) +
                                           static_cast<uint32_t>(GetVaultStage2OverMaxTicks(rz_style)) +
                                           s3_nom;
                    const float pct = (tot_t > 0u)
                        ? std::min(1.0f, static_cast<float>(g_st.vault_touch_ticks) / static_cast<float>(tot_t))
                        : 1.0f;
                    if (pct > 0.50f && pct <= 0.75f) {
                        g_st.vault_release_zone = 3u;
                    }
                    if (g_st.vault_release_zone != 0u && g_cfg.log_actions != 0) {
                        LogLine("[VAULT_STICK_REL] zone=3(far_180_hang) pct=%.0f%% vt=%u/%u style=%u",
                                static_cast<double>(pct * 100.0f),
                                static_cast<unsigned>(g_st.vault_touch_ticks),
                                static_cast<unsigned>(tot_t),
                                static_cast<unsigned>(rz_style));
                    }
                }
            }
        }
        g_st.vault_approach_ticks = 0u;
    } else {
        g_st.vault_touch_ticks = 0u;
        g_st.vault_over_ticks = 0u;
        g_st.vault_over_started_f = 0u;
        g_st.vault_stick_was_pushed = 0u;
        g_st.vault_release_zone = 0u;
        g_st.vault_stick_rel_ticks = 0u;
        g_st.vault_ji_breakout_fired_f = 0u;
        g_st.vault_ji_commit_pending_f = 0u;
        g_st.vault_ji_real_jump_f = 0u;
        if (!carry_handoff_keep) {
            g_st.vault_rt_carry_f = 0u;
            g_st.vault_rt_carry_style = 0u;
        }
        // v5.39: Preserve vault_context_clip (#149 mantle) across Phase-0 glide before HumanVault state bit flips!
        if (g_st.vault_phase0_glide_active == 0u && !just_vault_committed) {
            g_st.vault_context_clip = 0u;
        }
        if (!just_vault_committed && g_st.vault_approach_ticks > 0u) {
            if (g_st.on_hang_f != 0 && g_st.vault_approach_ticks < 45u) {
                g_st.vault_approach_ticks = 0u;
            } else {
                --g_st.vault_approach_ticks;
            }
        }
    }
    // v5.31: Countdown hang-vault mantle stick sustain (cancels instantly on landing, freefall, or intentional B drop)
    if (g_st.vault_hang_sustain_ticks > 0u) {
        if (b_held || g_st.on_ground_f != 0 || g_st.on_nso_f != 0 || g_st.on_air_f != 0) {
            g_st.vault_hang_sustain_ticks = 0u;
        } else {
            --g_st.vault_hang_sustain_ticks;
        }
    }
    const bool in_vault_or_approach = (g_st.on_vault_f != 0) || (g_st.vault_approach_ticks > 0u);
    if (in_vault_or_approach) {
        if (!ji_btn_held) {
            g_st.vault_a_entered_held = 0u;
            g_st.vault_a_down_ticks = 0u;
        } else if (g_st.vault_a_entered_held == 0u) {
            const bool fresh_ji_edge = (g_st.a_prev_down == 0 && a_held) || (x_held && !rb_now && g_st.vault_a_down_ticks == 0u) || (g_st.vault_a_down_ticks == 0u);
            if (g_st.vault_a_down_ticks < 0xFFFFu) ++g_st.vault_a_down_ticks;
            if (g_st.vault_a_down_ticks == 1u && fresh_ji_edge &&
                g_st.vault_jump_interrupt_f == 0u && g_st.vault_hang_180_latch_f == 0u) {
                g_st.vault_rt_carry_f = 0u;
                g_st.vault_rt_carry_style = 0u;
                g_st.vault_jump_interrupt_f = 1u;
                g_st.vault_chain_pending_ticks = 0u;
                if (a_held) g_st.a_hold_consumed = 1;
                // v5.05 (Design 2): Enforce Halfway-and-Over Intercept Gate (7t/11t/6t = 50% of Stage-2 Over)!
                // Early presses buffer cleanly until halfway; presses at/after halfway (or in Stage-3) intercept at 0ms!
                const uint8_t ji_style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                             ? g_st.vault_entry_anim_var : 1u;
                const uint8_t half_over = static_cast<uint8_t>(GetVaultStage2OverMaxTicks(ji_style) / 2u);
                if (g_st.vault_anim_hold_ticks > 0u) {
                    const uint8_t over_t = (g_st.vault_over_started_f != 0) ? g_st.vault_over_ticks : 0u;
                    const uint8_t rem = (over_t >= half_over) ? 0u : static_cast<uint8_t>(half_over - over_t);
                    if (g_st.vault_anim_hold_ticks > rem) g_st.vault_anim_hold_ticks = rem;
                }
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_JUMP_INT] mid-vault %s press -> halfway+ jump intercept armed (ov=%u vt=%u over_t=%u/%u app=%u)",
                            a_held ? "A" : "X",
                            (g_st.on_vault_f != 0) ? 1u : 0u,
                            static_cast<unsigned>(g_st.vault_touch_ticks),
                            static_cast<unsigned>(g_st.vault_over_ticks),
                            static_cast<unsigned>(half_over),
                            static_cast<unsigned>(g_st.vault_approach_ticks));
                }
            }
        }
        // v5.10: Mid-Vault B -> Native 180-deg Vault-to-Hang Latch (mirrors A Jump Intercept across LT, RT, Chase & Roam!)
        if (!b_held) {
            g_st.vault_b_entered_held = 0u;
        } else if (hang180_btn_held && g_st.vault_b_entered_held == 0u &&
                   g_st.vault_jump_interrupt_f == 0u && g_st.vault_hang_180_latch_f == 0u &&
                   ((g_st.trick_btn_carried_in & 4u) == 0u)) {
            g_st.vault_hang_180_latch_f = 1u;
            g_st.vault_chain_pending_ticks = 0u;
            g_st.vault_anim_hold_ticks = 0u;
            if (g_cfg.log_actions != 0) {
                const uint8_t h_style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                            ? g_st.vault_entry_anim_var : 1u;
                [[maybe_unused]] const uint8_t half_over = static_cast<uint8_t>(GetVaultStage2OverMaxTicks(h_style) / 2u);
                [[maybe_unused]] const char* m_str = (lt_held && rt_held) ? "CHASE" : (rt_held ? "RT" : (lt_held ? "LT" : "ROAM"));
                LogLine("[VAULT_TO_HANG] mid-vault B press -> 180 hang armed (mode=%s ov=%u vt=%u over_t=%u/%u lip=%u)",
                        m_str,
                        (g_st.on_vault_f != 0) ? 1u : 0u,
                        static_cast<unsigned>(g_st.vault_touch_ticks),
                        static_cast<unsigned>(g_st.vault_over_ticks),
                        static_cast<unsigned>(half_over),
                        static_cast<unsigned>(g_st.vault_from_roof_lip_f));
            }
        }
    } else {
        g_st.vault_a_entered_held = 0u;
        g_st.vault_a_down_ticks = 0u;
        g_st.vault_b_entered_held = 0u;
        if (g_st.v4_native_vault_active_ticks == 0) {
            g_st.vault_jump_interrupt_f = 0u;
            g_st.vault_hang_180_latch_f = 0u;
            g_st.vault_180_far_dist = 0.0f;
            g_st.vault_ji_commit_pending_f = 0u;
            g_st.vault_ji_real_jump_f = 0u;
            if (!carry_handoff_keep) {
                g_st.vault_rt_carry_f = 0u;
                g_st.vault_rt_carry_style = 0u;
            }
        }
    }
    g_st.prev_on_vault_f = (g_st.on_vault_f != 0) ? 1u : 0u;

    // v4.51 A2: Advance optional F9 5-second guided calibration when not on bar (bar swings sample directly)
    if (g_st.cal_guided_ticks > 0u) {
        if (!in_free_hang) {
            EvaluateStickFlick3Signal(raw_sx, raw_sy, raw_mag, false, true, true);
        }
        if (--g_st.cal_guided_ticks == 0u) {
            RecomputeAutoCalFlickThreshold(true);
            MessageBeep(MB_OK);
        }
    }

    // 4. Advance Roll & Breakfall Landing Detection
    if (g_st.on_air_f != 0 || g_st.on_hang_f != 0 || g_st.on_vault_f != 0 || g_st.on_hide_f != 0) {
        g_st.human_in_movecycle_f = 0u;
    }
    RollTick(stick_pushed);
    if (g_st.roll_stick_gap > 0) {
        stick_xy[0] = 0.0f;
        stick_xy[1] = 0.0f;
    }
    const bool just_landed = (g_st.prev_air_for_breakfall != 0 && g_st.on_air_f == 0 &&
                              g_st.on_ground_f != 0 && g_st.on_hang_f == 0);
    // v5.03 ([A-14]): Track air -> Ground/NSO touchdowns and A held continuously from mid-air into landing
    // so landing on a narrow beam/parapet/roof-edge NEVER fires a blind 7.50m untargeted open jump while
    // still allowing instant real-target chaining (vt+0x18), fresh A presses/taps, X Freeform, and Flips!
    const bool just_landed_any = (g_st.prev_air_for_breakfall != 0 && g_st.on_air_f == 0 &&
                                  (g_st.on_ground_f != 0 || g_st.on_nso_f != 0) && !hanging_any_now);
    if (g_st.on_air_f != 0) {
        g_st.landing_open_leap_guard_ticks = 0;
        if (a_held) g_st.air_carried_a_no_open_f = 1;
    } else if (hanging_any_now) {
        g_st.landing_open_leap_guard_ticks = 0;
        g_st.air_carried_a_no_open_f = 0;
    } else {
        if (just_landed_any) {
            g_st.landing_open_leap_guard_ticks = 22u;
            if (a_held) g_st.air_carried_a_no_open_f = 1;
        }
        if (!a_held) {
            g_st.air_carried_a_no_open_f = 0;
        }
    }
    if (just_landed) {
        g_st.b_to_a_skip_ticks = 0;
        g_st.a_to_b_same_obj_ticks = 0;
        g_st.last_win_is_grab_f = 0;
    }
    if (just_landed && (g_st.l3_landing_roll_ticks > 0 || g_st.y_breakfall_armed != 0) && g_st.roll_active == 0) {
        g_st.l3_landing_roll_ticks = 0;
        g_st.y_breakfall_armed = 0;
        g_st.flip_unfinished_roll_ticks = 0u;
        // v4.56 P0-2: Clear air-accumulated nonground_ticks before FireRollNow so L3 landing breakfall ALWAYS fires!
        g_st.nonground_ticks = 0;
        g_st.nonground_ground_ticks = 0;
        const bool bf_fired = FireRollNow(rt_held, stick_pushed);
        if (bf_fired && g_cfg.log_actions != 0) LogLine("[BREAKFALL] landing -> Roll triggered (rt=%d)", rt_held ? 1 : 0);
    } else if (g_st.on_hang_f != 0 || g_st.on_ground_f != 0) {
        g_st.l3_landing_roll_ticks = 0;
        g_st.y_breakfall_armed = 0;
    }
    if (g_st.flip_unfinished_roll_ticks > 0u) {
        if (g_st.on_hang_f != 0 || g_st.on_nso_f != 0 || g_st.on_vault_f != 0 ||
            g_st.on_hide_f != 0 || g_st.combat_ticks > 0 || g_st.roll_active > 0) {
            g_st.flip_unfinished_roll_ticks = 0u;
        } else if (g_st.on_ground_f != 0 && g_st.on_air_f == 0) {
            g_st.flip_unfinished_roll_ticks = 0u;
            ClearShuffleRunOutState(g_st.pPlayerActionComp, false);
            g_st.nonground_ticks = 0;
            g_st.nonground_ground_ticks = 0;
            const bool mf_fired = FireRollNow(false, true, true);
            if (mf_fired && g_cfg.log_actions != 0) {
                LogLine("[FLIP_MINI_ROLL] unfinished flip -> compact mini-roll blend");
            }
        } else {
            --g_st.flip_unfinished_roll_ticks;
        }
    }
    g_st.prev_air_for_breakfall = (g_st.on_air_f != 0) ? 1 : 0;

    // Roll momentum hand-back (preserve LT/RT gait briefly ONLY while stick is actively pushed and no modifier is held)
    if (g_st.roll_gait_hold > 0 && stick_pushed && !lt_held && !rt_held && !b_held && !a_held && !x_held) {
        if (g_st.roll_gait == 2) rt_held = true;
        else if (g_st.roll_gait == 1) lt_held = true;
    }

    // -----------------------------------------------------------------------
    // GLOBAL TARGET LOCK REBIND (EVERYWHERE — Combat, Roam, Parkour & Chase — v5.76):
    //   R3 Tap (< R3CamHoldTicks) -> Target Lock / Unlock pulse on esi[0x22] (NOT LT or RT!)
    //   R3 Hold (>= R3CamHoldTicks) -> Vanilla Reset Camera on esi[0x27]
    //   LT NEVER leaks Target Lock in any layer!
    // -----------------------------------------------------------------------
    const uint16_t r3_cam_hold = static_cast<uint16_t>(g_cfg.r3_cam_hold_ticks > 0 ? g_cfg.r3_cam_hold_ticks : 14);
    bool lock_pulse_rising = false;
    if (rs_now) {
        if (g_st.r3_down_ticks < 0xFFFFu) ++g_st.r3_down_ticks;
        if (g_st.r3_down_ticks >= r3_cam_hold) {
            if (g_st.r3_cam_active == 0) {
                esi[0x08 + PAD_RS] = 0;  // Guaranteed fresh 0->1 Reset Camera edge!
                if (g_cfg.log_actions != 0) LogLine("[CAM] R3 hold -> Reset Camera");
            }
            g_st.r3_cam_active = 1;
            esi[0x27] = 1;
            *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_RS) = 1.0f;
            g_st.bind_capture[PAD_RS] = 1;
        } else {
            esi[0x27] = 0;
            *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_RS) = 0.0f;
            g_st.bind_capture[PAD_RS] = 0;
        }
    } else {
        if (g_st.r3_prev_down != 0 && g_st.r3_cam_active == 0 && g_st.r3_down_ticks > 0) {
            g_st.lock_pulse = static_cast<uint16_t>(g_cfg.lock_pulse_ticks > 0 ? g_cfg.lock_pulse_ticks : 8);
            lock_pulse_rising = true;
            if (g_cfg.log_actions != 0) {
                LogLine("[LOCK] R3 tap -> Target Lock pulse (%u ticks)", static_cast<unsigned>(g_st.lock_pulse));
            }
        }
        g_st.r3_down_ticks = 0;
        g_st.r3_cam_active = 0;
        esi[0x27] = 0;
        *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_RS) = 0.0f;
        g_st.bind_capture[PAD_RS] = 0;
    }
    g_st.r3_prev_down = rs_now ? 1 : 0;

    if (g_st.lock_pulse > 0) {
        if (lock_pulse_rising) esi[0x08 + PAD_LT] = 0;  // Guaranteed fresh 0->1 JustPressed(PAD_LT) edge!
        esi[0x22] = 1;
        *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_LT) = 1.0f;
        g_st.bind_capture[PAD_LT] = 1;
    } else {
        esi[0x22] = 0;
        *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_LT) = 0.0f;
        g_st.bind_capture[PAD_LT] = 0;
    }

    // v5.82 (Pass 70B): Single-Owner Merged Vanilla + 360-deg Ground Turn Control!
    //   1) Drives #172 (+0x05C913F): WaitTurn handles standing >=90 deg pivots, SteerVec3 (12/10/8 rad/s) steers
    //      full unrestricted 360-deg analog motion across 0..145 deg, RunTurn180 handles straight-back >=145 deg cuts!
    //   2) ZERO stick magnitude chopping (stick_xy passes 100% intact -> zero 16ms MoveCycle<->Idle bounces!).
    //   3) Single-owner ground MoveCycle Layer-0 play rate across Roam Walk, LT Jog & RT Sprint.
    auto ApplySmoothGroundSteer = [&]() {
        const bool can_write_gait_rate =
            (g_st.pPlayerActionComp != 0u) && (g_st.flip_playrate_active == 0) &&
            (g_st.live_arc_rate_active == 0) && (g_st.wallrun_boost_active == 0) &&
            (g_st.wall_settle_rate_active == 0) &&
            (g_st.roll_rate_active == 0) && (g_st.roll_rate_pending == 0) &&
            (g_st.vault_wide_rate_active == 0) && (g_st.crouch_on == 0);
        auto SyncGaitPlayRate = [&](float want_r) {
            if (!can_write_gait_rate) return;
            if (std::fabs(want_r - g_st.gait_rate_val) > 0.01f) {
                if (SafeSetLayerPlayRate(g_st.pPlayerActionComp, want_r)) {
                    g_st.gait_rate_val = want_r;
                    g_st.gait_rate_active = (std::fabs(want_r - 1.0f) > 0.01f) ? 1 : 0;
                }
            }
        };
        const bool smooth_ground_ok =
            (g_st.crouch_on == 0) && (g_st.combat_ticks == 0) &&
            (g_st.on_ground_f != 0) && (g_st.on_air_f == 0) &&
            (g_st.on_hang_f == 0) && (g_st.on_nso_f == 0) &&
            (g_st.on_vault_f == 0) && (g_st.on_hide_f == 0) &&
            (g_st.roll_active == 0) && (g_st.vault_phase0_glide_active == 0u) &&
            (g_st.vault_wide_finish_phase == 0u) && (g_st.trick_takeoff_ticks == 0) &&
            (g_st.v4_native_vault_armed_ticks == 0) && (g_st.vault_approach_ticks == 0u);
        if (!smooth_ground_ok) {
            g_st.ground_smooth_steer_f = 0;
            g_st.ground_suppress_runstop_f = 0;
            g_st.ground_stick_idle_ticks = 0;
            g_st.hg_turn_raw_abs_ang = 0.0f;
            if (g_st.gait_rate_active != 0) SyncGaitPlayRate(1.0f);
            return;
        }
        g_st.ground_smooth_steer_f = 1;
        if (stick_pushed) {
            g_st.ground_stick_idle_ticks = 0;
        } else {
            if (g_st.ground_stick_idle_ticks < 255u) ++g_st.ground_stick_idle_ticks;
            g_st.hg_turn_raw_abs_ang = 0.0f;
        }
        // v5.87: 1-tick (~16ms) flick-crossing guard only; >=2t neutral forces instant MoveCycle -> RunStop
        // inside TuneHumanGroundTurnHelper. Natural 1.00x START/RunStop playback (removes v5.85 1.65x/1.75x leak!).
        g_st.ground_suppress_runstop_f = (stick_pushed || g_st.ground_stick_idle_ticks <= 1u) ? 1u : 0u;
        float want_turn = g_cfg.ground_turn_rate_walk;
        if (rt_held) want_turn = g_cfg.ground_turn_rate_sprint;
        else if (lt_held) want_turn = g_cfg.ground_turn_rate_jog;
        if (!(want_turn >= 2.0f && want_turn <= 60.0f && std::isfinite(want_turn))) want_turn = 15.50f;
        g_st.ground_turn_rate_rad = want_turn;

        float want_rate = 1.0f;
        if (stick_pushed && g_st.force_untargeted_flat_flip_f == 0) {
            if (IsGroundTurnPivotAlias(g_st.last_alias)) {
                // v5.90 (Pass 76): Crisp 1.28x playback on 90/180 WaitTurn & RunTurn180 pivots (never slowed to 0.96x by Sprint!)
                want_rate = 1.28f;
            } else if (g_st.active_layer == LAYER_PARKOUR && g_st.human_in_movecycle_f != 0u) {
                // v6.17 (Pass 96H): Apply Jog/Sprint playrate ONLY inside active MoveCycle locomotion (never toggle
                // 1.00<->1.05 on landings 0x6D200162/63, stops 0x00000035, or climb handoffs -> eliminates gait jitter!).
                want_rate = rt_held ? g_cfg.sprint_play_rate : g_cfg.jog_play_rate;
            }
            if (g_st.human_in_movecycle_f != 0u && !rt_held && !IsGroundTurnPivotAlias(g_st.last_alias) &&
                std::isfinite(g_cfg.ground_turn_step_cadence) && g_cfg.ground_turn_step_cadence > 1.01f) {
                const float max_cad = std::clamp(g_cfg.ground_turn_step_cadence, 1.0f, 2.50f);
                const float abs_ang = std::isfinite(g_st.hg_turn_raw_abs_ang) ? g_st.hg_turn_raw_abs_ang : 0.0f;
                const float u_c = std::clamp((abs_ang - 0.25f) / 0.90f, 0.0f, 1.0f);
                const float s_c = u_c * u_c * (3.0f - 2.0f * u_c);
                const float gait_scale = lt_held ? 0.35f : 1.0f;
                const float turn_rate = 1.0f + gait_scale * (max_cad - 1.0f) * s_c;
                if (turn_rate > want_rate) want_rate = turn_rate;
            }
        }
        SyncGaitPlayRate(want_rate);
    };

    // -----------------------------------------------------------------------
    // LAYER 1 — COMBAT (combat_ticks > 0): 100% Vanilla Combat Passthrough
    //   RT stays in Combat (shifts combat face buttons natively!); R3 Tap unlocks Target Lock!
    // -----------------------------------------------------------------------
    if (g_st.combat_ticks > 0) {
        g_st.active_layer = LAYER_COMBAT;
        g_st.v4_vanilla_target_f = 1;
        g_st.block_air_tackle_f = 0;
        g_st.last_trig_mode = 0;
        g_st.last_trig_grace_ticks = 0;
        g_st.l3_down_ticks = 0;
        g_st.l3_prev_down = ls_now ? 1 : 0;
        g_st.l3_eagle_active = 0;
        g_st.l3_landing_roll_ticks = 0;
        g_st.b_down_ticks = 0;
        g_st.b_prev_down = b_held ? 1 : 0;
        g_st.b_parkour_release_guard = 0;
        g_st.b_grasp_pulse_ticks = 0;
        g_st.b_air_tap_grab_f = 0;
        g_st.b_drop_pulse_ticks = 0;
        g_st.b_tap_gap = 0;
        g_st.a_down_ticks = 0;
        g_st.a_prev_down = a_held ? 1 : 0;
        g_st.a_hold_consumed = 0;
        g_st.manual_jump_pulse_ticks = 0;
        g_st.a_jump_buffer_ticks = 0;
        g_st.landing_open_leap_guard_ticks = 0;
        g_st.air_carried_a_no_open_f = 0;
        g_st.wall_entry_grab_ticks = 0;
        g_st.auto_freerun_gate_ticks = 0;
        g_st.auto_freerun_idle_ticks = 0;
        g_st.auto_freerun_unlocked = 0;
        g_st.x_prev_down = x_held ? 1 : 0;
        g_st.y_prev_down = y_held ? 1 : 0;
        g_st.lb_prev_down = lb_now ? 1 : 0;
        g_st.rb_prev_down = rb_now ? 1 : 0;
        g_st.parkour_lb_down_ticks = 0;
        g_st.parkour_lb_combo_used = 0;
        g_st.parkour_rb_down_ticks = 0;
        g_st.parkour_rb_combo_used = 0;
        g_st.v4_native_vault_armed_ticks = 0;
        g_st.v4_native_vault_active_ticks = 0;
        g_st.v4_air_vault_timing_ticks = 0;
        g_st.air_rb_fresh_f = 0;
        g_st.v4_air_vault_touchdown_f = 0;
        g_st.vault_commit_pulse_f = 0;
        g_st.vault_grab_gate_ticks = 0;
        g_st.vault_jump_interrupt_f = 0;
        g_st.vault_hang_180_latch_f = 0;
        g_st.vault_b_entered_held = 0;
        g_st.vault_180_far_dist = 0.0f;
        g_st.vault_ji_commit_pending_f = 0;
        g_st.vault_ji_real_jump_f = 0;
        g_st.vault_chain_pending_ticks = 0;
        g_st.trick_used_this_air = 0;
        ResetVaultWideFinishState(g_st.pPlayerActionComp);
        g_st.vault_approach_ticks = 0;
        g_st.vault_touch_ticks = 0;
        g_st.vault_ji_breakout_fired_f = 0;
        g_st.on_vault_hold_ticks = 0;
        g_st.roam_hang_rb_ticks = 0;
        g_st.roam_hang_rb_wheel_active = 0;
        g_st.roam_hang_vault_latch = 0;
        g_st.roam_bar_vault_latch = 0;
        g_st.rb_hang_vault_swap_ticks = 0;
        g_st.vault_hang_sustain_ticks = 0;
        if (g_st.on_vault_f == 0 && g_st.vault_approach_ticks == 0 && g_st.vault_phase0_glide_active == 0u) {
            g_st.vault_context_clip = 0;
        }
        g_st.vault_roam_perch_f = 0;
        g_st.rb_x_down_ticks = 0;
        g_st.rb_b_down_ticks = 0;
        g_st.rb_y_down_ticks = 0;
        ResetBarSwingTrackers();
        g_st.swing_launch_latch = 0;
        g_st.swing_force_grab_latch = 0;
        g_st.swing_force_foot_latch = 0;
        g_st.swing_horse_flip_latch = 0;
        g_st.swing_horse_flip_perch_latch = 0;
        g_st.swing_freeform_latch = 0;
        g_st.swing_vault_latch = 0;
        g_st.bar_roam_jump_latch = 0;
        g_st.prev_in_free_hang = 0;
        g_st.prev_wall_hang_f = 0;
        g_st.prev_on_wall_run_f = 0;
        ResetWallHangEjectState(false);
        g_st.prev_wall_eject_armed_f = 0;
        g_st.trick_btn_carried_in = 0;
        g_st.b_recent_ticks = 0;
        g_st.a_recent_ticks = 0;
        g_st.b_to_a_skip_ticks = 0;
        g_st.a_to_b_same_obj_ticks = 0;
        g_st.last_win_is_grab_f = 0;
        g_st.wall_stick_hcnt = 0;
        g_st.wall_stick_hpos = 0;
        if (g_st.on_air_f == 0) {
            g_st.dive_beam_f = 0;
            g_st.dive_beam_air_ticks = 0;
            g_st.dive_beam_ground_ticks = 0;
        }
        g_st.prev_high_profile = esi[0x24];
        return;
    }

    // -----------------------------------------------------------------------
    // GLOBAL NON-COMBAT L3 HANDLER (Unified across Roam, LT, RT, & Chase — v4.46):
    //   L3 Hold (>= L3EagleHoldTicks) -> Eagle Vision EVERYWHERE (esi[0x26] = 1)
    //   L3 Tap  (< L3EagleHoldTicks)  ->
    //     * Roam (!LT && !RT, ground) -> Crouch toggle (stand/walk straight to Crouch!)
    //     * LT Jog (moving, ground)   -> Slow/Compact Roll (RollLT)
    //     * RT Sprint / Chase (moving)-> Fast/Long Roll (RollRT)
    //     * Mid-Air (any layer)       -> Arm landing breakfall roll (36t buffer)
    // -----------------------------------------------------------------------
    bool l3_tap_edge = false;
    const uint16_t l3_eagle_hold = static_cast<uint16_t>(g_cfg.l3_eagle_hold_ticks > 0 ? g_cfg.l3_eagle_hold_ticks : 15);
    if (ls_now) {
        if (g_st.l3_down_ticks < 0xFFFFu) ++g_st.l3_down_ticks;
        if (g_st.l3_down_ticks >= l3_eagle_hold) {
            if (g_st.l3_eagle_active == 0 && g_cfg.log_actions != 0) {
                LogLine("[EAGLE] L3 hold -> Eagle Vision ON");
            }
            g_st.l3_eagle_active = 1;
            esi[0x26] = 1;  // Eagle Vision
        } else {
            esi[0x26] = 0;  // Suppress Eagle Vision during short Crouch/Roll tap
        }
    } else {
        if (g_st.l3_prev_down != 0 && g_st.l3_eagle_active == 0 && g_st.l3_down_ticks > 0) {
            l3_tap_edge = true;
        }
        g_st.l3_down_ticks = 0;
        g_st.l3_eagle_active = 0;
    }
    g_st.l3_prev_down = ls_now ? 1 : 0;

    if (l3_tap_edge && g_st.on_air_f != 0 && g_st.on_hang_f == 0) {
        g_st.l3_landing_roll_ticks = 36;
        l3_tap_edge = false;
        if (g_cfg.log_actions != 0) LogLine("[ROLL] L3 air tap -> landing roll armed");
    }

    // v4.54: Single-Trigger Tap-Grace (15t / ~250ms) for LT/RT -> RB/LB trick taps & releases!
    //   Preserves last single-trigger context (LT=1 / RT=2) if trigger is released slightly before or during
    //   RB/LB tap-release without flashing Roam Weapon Wheel / Recruits. Bare Roam RB/LB outside grace stays 100% vanilla!
    bool trig_from_grace = false;
    if (!lt_held && !rt_held && g_st.last_trig_grace_ticks > 0 && g_st.last_trig_mode != 0 &&
        g_st.roam_bar_vault_latch == 0) {
        // v4.55 Pass A2/A4/A6: Fresh RB press while hanging in Roam (!LT && !RT, parkour_rb_down_ticks==0) routes
        // straight to Roam Hang Insta-Vault UP / Bar-Vault UP (never hijacked back into LT/RT Swing!);
        // active v4_air_vault_timing_ticks preserves LT/RT context cleanly through mid-air RB touchdown!
        const bool hang_roam_rb = hanging_any_now && (g_st.parkour_rb_down_ticks == 0);
        const bool rb_for_grace = rb_now && !hang_roam_rb;
        const bool rb_rel_for_grace = (g_st.rb_prev_down != 0) && !hang_roam_rb;
        const bool trick_grace_needed =
            rb_for_grace || lb_now ||
            rb_rel_for_grace || (g_st.lb_prev_down != 0) ||
            (g_st.prev_rb_b != 0) || (g_st.prev_rb_y != 0) || (g_st.prev_rb_x != 0) ||
            (g_st.prev_lb_x != 0) || (g_st.prev_lb_y != 0) || (g_st.prev_lb_b != 0) ||
            (g_st.v4_native_vault_armed_ticks > 0) || (g_st.v4_air_vault_timing_ticks > 0) ||
            (g_st.on_vault_f != 0 && g_st.vault_roam_perch_f == 0);
        if (trick_grace_needed) {
            if (g_st.last_trig_mode == 2u) rt_held = true;
            else if (g_st.last_trig_mode == 1u) lt_held = true;
            trig_from_grace = true;
        }
    }

    // -----------------------------------------------------------------------
    // LAYER 0 — ROAM (!LT && !RT): 100% Vanilla (LB/RB/Y restored!) + L3 Crouch/Eagle + Mid-Air B Force-Grab
    // -----------------------------------------------------------------------
    if (!lt_held && !rt_held) {
        g_st.active_layer = LAYER_ROAM;
        g_st.v4_vanilla_target_f = 1;
        g_st.block_air_tackle_f = 0;
        g_st.manual_jump_pulse_ticks = 0;
        g_st.a_jump_buffer_ticks = 0;
        // v5.88/v5.94: On a perched post/chimney (HumanPilotis) in bare Roam (!LT && !RT), gentle stick tilt
        // (< 0.65) rotates in place cleanly while a full committed push (>= 0.65) steps/strides off freely!
        if (stick_pushed && raw_mag < 0.65f && !b_held && g_st.b_drop_pulse_ticks == 0 &&
            (g_st.last_alias == 0x388E97DAu || g_st.last_alias == 0x39193BBFu || g_st.last_alias == 0xB097D2D8u)) {
            esi[0x24] = 1;
            esi[0x18] = 0;
        }

        CrouchTick(l3_tap_edge, stick_pushed, false, false, a_held, raw_mag);

        // v4.46: LB (Recruits) & RB (Weapon Wheel) restored 100% vanilla in Roam!

        // v4.52b: Roam (!LT && !RT) B & X Rule:
        //   - X held in mid-air: Freeform / Parachute wins -> ZERO collision grab (disable_ledge_grab_enable=1).
        //   - Mid-air (on_air_f && !on_hang_f): B alone (!X) = Force-Grab + collide-grab!
        //     (Unless continuing an active double-tap B drop without a fresh B press -> keeps dropping cleanly!)
        //   - Hanging on wall/bar OR perched on beam/pole (on_hang_f || on_nso_f):
        //     * Single B press/hold = Grab/Stay (NEVER drops! Protects catching a ledge with Roam B alone!)
        //     * Double-tap B (2nd B press within BDoubleTapTicks) = Drop (fires BDropPulseTicks with catch muted!)
        //   - Ground (street/rooftop): vanilla Interact/Loot/Gentle Push/Edge-Hang (guarded by b_parkour_release_guard).
        const bool roam_b_edge = b_held && (g_st.b_prev_down == 0);
        const uint16_t b_dt_ticks = static_cast<uint16_t>(g_cfg.b_double_tap_ticks > 0 ? g_cfg.b_double_tap_ticks : 18);
        const uint8_t b_drop_ticks = static_cast<uint8_t>(g_cfg.b_drop_pulse_ticks > 0 ? g_cfg.b_drop_pulse_ticks : 16);
        const uint16_t roam_b_hold_thresh = static_cast<uint16_t>(g_cfg.b_hold_force_grab_ticks > 0 ? g_cfg.b_hold_force_grab_ticks : 11);
        const uint8_t roam_b_grasp_ticks = static_cast<uint8_t>(g_cfg.b_grasp_pulse_ticks > 0 ? g_cfg.b_grasp_pulse_ticks : 20);

        if (!b_held) {
            g_st.b_parkour_release_guard = 0;
        }

        if (g_st.on_air_f != 0 && g_st.on_hang_f == 0) {
            // Fresh B tap/hold in mid-air cancels any earlier drop pulse so player can double-tap drop -> press B to catch lower ledge!
            if (roam_b_edge && g_st.b_parkour_release_guard == 0) {
                g_st.b_drop_pulse_ticks = 0;
                g_st.b_down_ticks = 0;
                g_st.b_grasp_pulse_ticks = 0;
                g_st.b_air_tap_grab_f = 0;
                g_st.vault_to_fall_f = 0;
            }
            if (x_held) {
                g_st.disable_ledge_grab_enable = 1;
                g_st.wall_collision_catch_enable = 0;
                g_st.forced_hang_enable = 0;
                g_st.dive_beam_enable = 0;
                g_st.b_down_ticks = 0;
                g_st.b_grasp_pulse_ticks = 0;
                g_st.b_air_tap_grab_f = 0;
                esi[0x1B] = 0;
                *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_B) = 0.0f;
                g_st.bind_capture[PAD_B] = 0;
            } else if (g_st.b_drop_pulse_ticks > 0) {
                g_st.b_drop_hold_f = 1;
                g_st.disable_ledge_grab_enable = 1;
                g_st.wall_collision_catch_enable = 0;
                g_st.b_down_ticks = 0;
                g_st.b_grasp_pulse_ticks = 0;
                g_st.b_air_tap_grab_f = 0;
                esi[0x1B] = 1;
                g_st.bind_capture[PAD_B] = 1;
            } else if (b_held && g_st.b_parkour_release_guard != 0) {
                g_st.b_down_ticks = 0;
                g_st.b_grasp_pulse_ticks = 0;
                g_st.b_air_tap_grab_f = 0;
                esi[0x1B] = 0;
                *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_B) = 0.0f;
                g_st.bind_capture[PAD_B] = 0;
            } else if (b_held) {
                if (g_st.b_down_ticks < 0xFFFFu) ++g_st.b_down_ticks;
                g_st.b_grasp_pulse_ticks = 0;
                g_st.b_air_tap_grab_f = 0;
                // Mid-air B hold in Roam: universal dive-to-swing / ledge-catch / Hookblade zipline reach!
                g_st.v4_vanilla_target_f = 0;
                g_st.target_rank_mode = 1u;
                g_st.forced_hang_enable = 1;
                g_st.dive_beam_enable = 1;
                g_st.vanilla_beam_entry_enable = 0;
                g_st.allow_stand_on_poles_f = 0;
                if (g_st.dive_beam_f == 0) {
                    g_st.wall_collision_catch_enable = 1;
                    esi[0x1B] = 1;
                    g_st.bind_capture[PAD_B] = 1;
                } else {
                    esi[0x1B] = 0;
                    g_st.bind_capture[PAD_B] = 0;
                }
            } else {
                // v4.95 Pass 2: Roam mid-air short B tap release (< roam_b_hold_thresh) arms a full
                // BGraspPulseTicks (20t ~333ms, clearing 0.20s takeoff grace) catch + Hookblade reach pulse!
                if (g_st.b_prev_down != 0 && g_st.b_down_ticks > 0 && g_st.b_down_ticks < roam_b_hold_thresh) {
                    g_st.b_grasp_pulse_ticks = roam_b_grasp_ticks;
                    g_st.vault_to_fall_f = 0;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[ROAM] B short tap (air) -> Catch pulse (%u ticks)",
                                static_cast<unsigned>(g_st.b_grasp_pulse_ticks));
                    }
                }
                g_st.b_down_ticks = 0;
                if (g_st.b_grasp_pulse_ticks > 0) {
                    g_st.v4_vanilla_target_f = 0;
                    g_st.target_rank_mode = 1u;
                    g_st.forced_hang_enable = 1;
                    g_st.dive_beam_enable = 1;
                    g_st.vanilla_beam_entry_enable = 0;
                    g_st.allow_stand_on_poles_f = 0;
                    if (g_st.dive_beam_f == 0) {
                        g_st.wall_collision_catch_enable = 1;
                        esi[0x1B] = 1;
                        g_st.bind_capture[PAD_B] = 1;
                    } else {
                        esi[0x1B] = 0;
                        g_st.bind_capture[PAD_B] = 0;
                    }
                }
            }
            g_st.b_tap_gap = 0;
        } else if (g_st.on_hang_f != 0 || g_st.on_nso_f != 0) {
            g_st.b_grasp_pulse_ticks = 0;
            g_st.b_down_ticks = 0;
            if (b_held && g_st.b_parkour_release_guard != 0) {
                esi[0x1B] = 0;
                *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_B) = 0.0f;
                g_st.bind_capture[PAD_B] = 0;
                g_st.b_tap_gap = 0;
                g_st.b_drop_pulse_ticks = 0;
            } else {
                if (roam_b_edge) {
                    if (g_st.b_tap_gap > 0) {
                        g_st.b_tap_gap = 0;
                        g_st.b_drop_pulse_ticks = b_drop_ticks;
                        if (g_cfg.log_actions != 0) {
                            LogLine("[ROAM] B double-tap -> Drop (hang=%d nso=%d)",
                                    g_st.on_hang_f ? 1 : 0, g_st.on_nso_f ? 1 : 0);
                        }
                    } else {
                        g_st.b_tap_gap = b_dt_ticks;
                    }
                }
                if (g_st.b_drop_pulse_ticks > 0) {
                    g_st.b_drop_hold_f = 1;
                    g_st.disable_ledge_grab_enable = 1;
                    esi[0x1B] = 1;
                    g_st.bind_capture[PAD_B] = 1;
                } else {
                    // Single B press/hold on hang/bar/beam = Grab/Stay (NEVER drops!)
                    esi[0x1B] = 0;
                    *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_B) = 0.0f;
                    g_st.bind_capture[PAD_B] = 0;
                }
            }
        } else {
            g_st.b_grasp_pulse_ticks = 0;
            g_st.b_down_ticks = 0;
            g_st.b_tap_gap = 0;
            g_st.b_drop_pulse_ticks = 0;
            if (b_held && g_st.b_parkour_release_guard != 0) {
                esi[0x1B] = 0;
                *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_B) = 0.0f;
                g_st.bind_capture[PAD_B] = 0;
            }
        }

        // Free-Hang Bar in Roam (!LT && !RT):
        //   - Fresh A press -> Quick Jump off the bar (fresh 0->1 High Profile + Legs edge!)
        //   - Left-Stick Up (>= 0.45, !B, not dropping) -> Pull-Up onto beams AND round poles (L3 click stays untouched!)
        //   - Single B -> Grab/Stay; Double-tap B -> Clean vanilla Drop (with catch muted during drop pulse)
        //   - Neutral stick -> Calm hang (esi[0x18] = 0)
        if (in_free_hang) {
            if (g_st.b_drop_pulse_ticks > 0 || (b_held && g_st.b_parkour_release_guard == 0)) {
                g_st.bar_roam_jump_latch = 0;
                if (g_st.b_drop_pulse_ticks > 0) g_st.roam_bar_vault_latch = 0;
            }
            const bool roam_a_edge = a_held && (g_st.a_prev_down == 0);
            if (roam_a_edge) {
                g_st.bar_roam_jump_latch = 12;
                g_st.roam_bar_vault_latch = 0;
                if (g_cfg.log_actions != 0) LogLine("[BAR_ROAM] A tap -> Quick Jump");
            }
            if (g_st.bar_roam_jump_latch > 0) {
                if (g_st.bar_roam_jump_latch == 12) {
                    esi[0x08] = 0;  // Guaranteed fresh 0->1 JustPressed(0) rising edge!
                }
                esi[0x24] = 1;
                esi[0x18] = 1;
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
            } else if (stick_xy[1] >= 0.45f && !b_held && g_st.b_drop_pulse_ticks == 0) {
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
                esi[0x18] = 1;
            } else {
                esi[0x18] = 0;
            }
        } else {
            g_st.bar_roam_jump_latch = 0;
            g_st.roam_bar_vault_latch = 0;
        }

        // v4.56: Roam (!LT && !RT) Hang RB Short Tap -> Hang-to-Feet Vault UP (ZERO Weapon Wheel, ZERO horse_flip_enable!)
        //   - Short tap (< QuickTrickTapTicks): hard-mutes Weapon Wheel (esi[0x25], prev byte, float, bind_capture):
        //       * Free-Hang Bar: drives native #24 pull_up + arms rb_hang_vault_swap_ticks (30t) so pull-up middle state
        //         0x0127199E swaps cleanly to 0x0109BBBD (xx_h_hangwall_tr_passover_handr) blending natively into perch!
        //       * Wall Hang: 18t native vault_from_hang UP + arms rb_hang_vault_swap_ticks (30t) for wall pull-up fallback.
        //   - Deliberate hold (>= QuickTrickTapTicks): opens Weapon Wheel cleanly with fresh 0->1 edge!
        const uint16_t roam_rb_thresh = static_cast<uint16_t>(g_cfg.quick_trick_tap_ticks > 0 ? g_cfg.quick_trick_tap_ticks : 14);
        if (hanging_any_now) {
            if (rb_now) {
                if (g_st.roam_hang_rb_ticks < 0xFFFFu) ++g_st.roam_hang_rb_ticks;
                if (g_st.roam_hang_rb_ticks >= roam_rb_thresh) {
                    if (g_st.roam_hang_rb_wheel_active == 0) {
                        esi[0x08 + PAD_RB] = 0;  // Clean 0->1 Weapon Wheel rising edge on deliberate hold
                    }
                    g_st.roam_hang_rb_wheel_active = 1;
                } else {
                    esi[0x25] = 0;
                    esi[0x08 + PAD_RB] = 0;
                    *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_RB) = 0.0f;
                    g_st.bind_capture[PAD_RB] = 0;
                }
            } else {
                if (g_st.rb_prev_down != 0 && g_st.roam_hang_rb_wheel_active == 0 && g_st.roam_hang_rb_ticks > 0) {
                    if (in_free_hang) {
                        g_st.roam_bar_vault_latch = 24u;
                        g_st.rb_hang_vault_swap_ticks = 30u;
                        g_st.roam_hang_vault_latch = 0u;
                        if (g_cfg.log_actions != 0) {
                            LogLine("[ROAM_HANG_VAULT] rb_tap (%ut) -> bar pullup_vault_swap (wall=0 bar=1)",
                                    static_cast<unsigned>(g_st.roam_hang_rb_ticks));
                        }
                    } else if (on_wall_hang) {
                        g_st.roam_hang_vault_latch = 18u;
                        g_st.rb_hang_vault_swap_ticks = 30u;
                        g_st.vault_roam_perch_f = 1u;
                        if (g_cfg.log_actions != 0) {
                            LogLine("[ROAM_HANG_VAULT] rb_tap (%ut) -> insta-vault UP (wall=1 bar=0)",
                                    static_cast<unsigned>(g_st.roam_hang_rb_ticks));
                        }
                    }
                }
                g_st.roam_hang_rb_ticks = 0;
                g_st.roam_hang_rb_wheel_active = 0;
            }
            if (g_st.roam_hang_vault_latch > 0 && on_wall_hang) {
                esi[0x25] = 0;
                esi[0x08 + PAD_RB] = 0;
                *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_RB) = 0.0f;
                g_st.bind_capture[PAD_RB] = 0;
                g_st.v4_vanilla_target_f = 0;
                g_st.target_rank_mode = 1u;
                // v5.36 ([A-25]): Keep vault_enable=1 across the full latch so +0x16FF12B TryDirectWallHangVaultHelper
                // enters HumanVault State 7 directly with upward Phase-0 #149 mantle over the lip!
                g_st.vault_enable = 1;
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
                esi[0x24] = 1;
                esi[0x08] = 0;
                esi[0x18] = 1;
                ComputeWallIntoCameraStick(stick_xy[0], stick_xy[1]);
                g_st.stick_pushed_f = 1;
            }
        } else {
            g_st.roam_hang_rb_ticks = 0;
            g_st.roam_hang_rb_wheel_active = 0;
            g_st.roam_hang_vault_latch = 0;
        }

        // v4.56: Drive Roam Free-Hang Bar RB Tap via native #24 pull_up (+0x0689431 -> +0x068945D) while
        // rb_hang_vault_swap_ticks swaps the pull-up middle state (0x0127199E) -> 0x0109BBBD (passover_handr)
        // to blend natively onto perch/stand — ZERO horse_flip_enable, ZERO swing launch, Weapon Wheel & B 100% muted!
        if (g_st.roam_bar_vault_latch > 0 && in_free_hang) {
            esi[0x25] = 0;
            esi[0x08 + PAD_RB] = 0;
            *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_RB) = 0.0f;
            g_st.bind_capture[PAD_RB] = 0;
            esi[0x1B] = 0;
            *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_B) = 0.0f;
            g_st.bind_capture[PAD_B] = 0;
            g_st.force_swing_f = 0;
            g_st.self_swing_enable = 0;
            g_st.swing_nso_enable = 0;
            g_st.swing_allow_release_f = 0;
            g_st.allow_stand_on_poles_f = 1;
            g_st.vanilla_beam_entry_enable = 1;
            esi[0x24] = 1;
            if (g_st.roam_bar_vault_latch == 24u) {
                esi[0x08] = 0;  // Guaranteed fresh 0->1 JustPressed(0) rising edge!
            }
            esi[0x18] = 1;
            stick_xy[0] = 0.0f;
            stick_xy[1] = 1.0f;
            g_st.stick_pushed_f = 1;
        }

        if (g_st.vault_hang_sustain_ticks > 0u && !stick_pushed && (on_wall_hang || in_free_hang || g_st.on_vault_f != 0)) {
            esi[0x24] = 1;
            esi[0x18] = 1;
            if (in_free_hang) {
                stick_xy[0] = 0.0f;
                stick_xy[1] = 1.0f;
            } else {
                ComputeWallIntoCameraStick(stick_xy[0], stick_xy[1]);
            }
            g_st.stick_pushed_f = 1;
        }

        // Complete an active Roam hang insta-vault UP, mid-vault 180 Vault-to-Hang (bare B!), or Jump-Interrupt cleanly!
        if (g_st.on_vault_f != 0) {
            g_st.v4_vanilla_target_f = 0;
            if (g_st.vault_hang_180_latch_f != 0u || g_st.vault_release_zone == 3u) {
                g_st.target_rank_mode = 1u;
                g_st.force_outer_hang_180_f = 1;
                g_st.vault_inner_ledge_enable = 1;
                g_st.vault_anim_hold_ticks = 0;
                esi[0x1B] = 0;
                g_st.bind_capture[PAD_B] = 0;
            } else if (g_st.vault_jump_interrupt_f != 0 || g_st.vault_ji_breakout_fired_f != 0u) {
                const bool ji_rt = (g_st.v4_vault_entry_rt != 0);
                g_st.target_rank_mode = ji_rt ? 2u : 1u;
                g_st.vault_landing_far_enable = ji_rt ? 1 : 0;
                g_st.vault_landing_low_enable = (!ji_rt) ? 1 : 0;
            } else {
                g_st.target_rank_mode = 1u;
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
            }
            esi[0x24] = 1;
            // v5.40: Never leak synthetic Legs/Jump=1 across Stage-3 VAULT_WIDE_FEET CleanMount into HumanGround!
            const bool vault_stage3_clean =
                (g_st.vault_wide_finish_phase == 2u || g_st.vault_wide_finish_phase == 5u) &&
                g_st.vault_jump_interrupt_f == 0 && !a_held;
            esi[0x18] = vault_stage3_clean ? 0 : 1;
            if (vault_stage3_clean) {
                g_st.block_edge_prime_loop_f = 1;
                g_st.block_passive_ground_mount_f = 1;
            }
        }

        // Ground walk speed scale
        if (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 &&
            std::fabs(g_cfg.walk_scale - 1.0f) > 0.005f) {
            stick_xy[0] *= g_cfg.walk_scale;
            stick_xy[1] *= g_cfg.walk_scale;
        }

        g_st.b_prev_down = b_held ? 1 : 0;
        g_st.a_down_ticks = 0;
        g_st.a_prev_down = a_held ? 1 : 0;
        g_st.a_hold_consumed = 0;
        g_st.manual_jump_pulse_ticks = 0;
        g_st.a_jump_buffer_ticks = 0;
        g_st.landing_open_leap_guard_ticks = 0;
        g_st.air_carried_a_no_open_f = 0;
        g_st.wall_entry_grab_ticks = 0;
        g_st.auto_freerun_gate_ticks = 0;
        // v4.32 Timer 2 (Keep-Alive Idle Grace): releasing triggers into Roam no longer wipes
        // auto_freerun_unlocked on frame 1! Stays alive across brief stops / trigger swaps and
        // only re-locks after AutoFreerunIdleDecayTicks (~2.0s) grounded in Roam.
        if (g_st.auto_freerun_unlocked != 0) {
            if (g_st.on_air_f != 0 || hanging_any_now || g_st.on_nso_f != 0) {
                g_st.auto_freerun_idle_ticks = 0;
            } else if (g_cfg.auto_freerun_idle_decay_ticks <= 0) {
                g_st.auto_freerun_unlocked = 0;
                g_st.auto_freerun_idle_ticks = 0;
            } else {
                if (g_st.auto_freerun_idle_ticks < 0xFFFFu) ++g_st.auto_freerun_idle_ticks;
                if (g_st.auto_freerun_idle_ticks >= static_cast<uint16_t>(g_cfg.auto_freerun_idle_decay_ticks)) {
                    g_st.auto_freerun_unlocked = 0;
                    g_st.auto_freerun_idle_ticks = 0;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[PARKOUR] Auto-Freerun idle grace expired (%d ticks)",
                                g_cfg.auto_freerun_idle_decay_ticks);
                    }
                }
            }
        } else {
            g_st.auto_freerun_idle_ticks = 0;
        }
        g_st.x_prev_down = x_held ? 1 : 0;
        g_st.y_prev_down = y_held ? 1 : 0;
        g_st.lb_prev_down = lb_now ? 1 : 0;
        g_st.rb_prev_down = rb_now ? 1 : 0;
        g_st.prev_lb_x = 0; g_st.prev_lb_y = 0; g_st.prev_lb_b = 0;
        g_st.prev_rb_b = 0; g_st.prev_rb_y = 0; g_st.prev_rb_x = 0;
        g_st.lb_entered_face_mask = 0; g_st.rb_entered_face_mask = 0;
        g_st.lb_x_down_ticks = 0; g_st.lb_y_down_ticks = 0; g_st.lb_b_down_ticks = 0;
        g_st.parkour_lb_down_ticks = 0; g_st.parkour_lb_combo_used = 0;
        g_st.parkour_rb_down_ticks = 0; g_st.parkour_rb_combo_used = 0;
        g_st.v4_native_vault_armed_ticks = 0;
        g_st.v4_air_vault_timing_ticks = 0;
        g_st.air_rb_fresh_f = 0;
        g_st.v4_air_vault_touchdown_f = 0;
        if (g_st.on_vault_f == 0 && g_st.vault_approach_ticks == 0u) {
            g_st.vault_chain_pending_ticks = 0;
        }
        if (g_st.on_vault_f == 0 && g_st.roam_hang_vault_latch == 0) {
            g_st.v4_native_vault_active_ticks = 0;
        }
        g_st.rb_x_down_ticks = 0;
        g_st.rb_b_down_ticks = 0;
        g_st.rb_y_down_ticks = 0;
        ResetBarSwingTrackers();
        g_st.swing_launch_latch = 0;
        g_st.swing_force_grab_latch = 0;
        g_st.swing_force_foot_latch = 0;
        g_st.swing_freeform_latch = 0;
        g_st.swing_vault_latch = 0;
        if (g_st.roam_bar_vault_latch > 0) {
            g_st.prev_in_free_hang = in_free_hang ? 1 : 0;
        } else {
            g_st.swing_horse_flip_latch = 0;
            g_st.swing_horse_flip_perch_latch = 0;
            g_st.prev_in_free_hang = 0;
            g_st.force_swing_f = 0;
            g_st.self_swing_enable = 0;
        }
        g_st.prev_wall_hang_f = 0;
        g_st.prev_on_wall_run_f = 0;
        ResetWallHangEjectState(false);
        g_st.prev_wall_eject_armed_f = 0;
        g_st.trick_btn_carried_in = 0;
        g_st.b_recent_ticks = 0;
        g_st.a_recent_ticks = 0;
        g_st.b_to_a_skip_ticks = 0;
        g_st.a_to_b_same_obj_ticks = 0;
        g_st.last_win_is_grab_f = 0;
        g_st.wall_stick_hcnt = 0;
        g_st.wall_stick_hpos = 0;
        if (g_st.on_air_f == 0) {
            g_st.dive_beam_f = 0;
            g_st.dive_beam_air_ticks = 0;
            g_st.dive_beam_ground_ticks = 0;
        }
        ApplySmoothGroundSteer();
        g_st.prev_high_profile = esi[0x24];
        return;
    }

    // Any trigger held cancels Crouch cleanly so free-run starts immediately (L3 stays active globally!)
    CrouchTick(false, stick_pushed, lt_held, rt_held, false, raw_mag);

    // -----------------------------------------------------------------------
    // HIDING SPOT EXIT PASSTHROUGH (v4.77: Haystacks, Haycarts, Roof Gardens, Wells, Booths/Kiosks)
    //   When hidden (on_hide_f == 1) and holding LT or RT (or LT+RT):
    //   - Keep v4_vanilla_target_f = 1 so HayStackExitQuery (+0x079DE40 -> +0x079DF43 solve_mode=2)
    //     runs 100% native vanilla targeting (EnterExitToHandPassOver / EnterExitToFreeStep).
    //   - Drive High Profile (esi[0x24]=1) + Legs (esi[0x18]=1 on A/RB/stick, fresh JustPressed(0)
    //     on A/RB edge, synthetic forward stick on stationary A/RB) so Ezio ALWAYS vaults/jumps cleanly
    //     out of hiding spots even with AutoJump=0!
    //   - Keep X (stealth assassinate), B (vanilla exit), and Y 100% unblocked; mute RB Weapon Wheel.
    // -----------------------------------------------------------------------
    if (g_st.on_hide_f != 0) {
        g_st.active_layer = (lt_held && rt_held) ? LAYER_CHASE : LAYER_PARKOUR;
        g_st.v4_vanilla_target_f = 1;
        g_st.allow_stand_on_poles_f = 1;
        g_st.vanilla_beam_entry_enable = 1;
        g_st.block_air_tackle_f = 0;
        g_st.last_trig_mode = 0;
        g_st.last_trig_grace_ticks = 0;
        g_st.force_swing_f = 0;
        g_st.self_swing_enable = 0;
        ResetBarSwingTrackers();
        g_st.swing_launch_latch = 0;
        g_st.swing_force_grab_latch = 0;
        g_st.swing_force_foot_latch = 0;
        g_st.swing_horse_flip_latch = 0;
        g_st.swing_horse_flip_perch_latch = 0;
        g_st.swing_freeform_latch = 0;
        g_st.swing_vault_latch = 0;
        g_st.bar_roam_jump_latch = 0;
        g_st.prev_in_free_hang = 0;
        g_st.b_grasp_pulse_ticks = 0;
        g_st.b_air_tap_grab_f = 0;
        g_st.b_drop_pulse_ticks = 0;
        g_st.b_tap_gap = 0;
        g_st.trick_intent_ticks = 0;
        g_st.v4_selected_trick = TRICK_NONE;
        g_st.trick_used_this_air = 0;
        g_st.v4_native_vault_armed_ticks = 0;
        g_st.v4_native_vault_active_ticks = 0;
        g_st.v4_air_vault_timing_ticks = 0;
        g_st.air_rb_fresh_f = 0;
        g_st.v4_air_vault_touchdown_f = 0;
        g_st.vault_commit_pulse_f = 0;
        g_st.vault_chain_pending_ticks = 0;
        g_st.vault_grab_gate_ticks = 0;
        g_st.dive_beam_f = 0;
        g_st.dive_beam_air_ticks = 0;
        g_st.dive_beam_ground_ticks = 0;
        ResetWallHangEjectState(false);

        esi[0x24] = 1;  // High Profile ON ([Human+0x2030] = 1)
        const bool hide_rb_exit = rb_now && !(lt_held && rt_held);
        if (hide_rb_exit) {
            esi[0x25] = 0;
            esi[0x08 + PAD_RB] = 0;
            *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_RB) = 0.0f;
            g_st.bind_capture[PAD_RB] = 0;
            g_st.vault_enable = 1;
        }
        const bool hide_exit_btn = a_held || hide_rb_exit;
        const bool hide_exit_edge = (a_held && g_st.a_prev_down == 0) || (hide_rb_exit && g_st.rb_prev_down == 0);
        esi[0x18] = (hide_exit_btn || stick_pushed) ? 1 : 0;
        if (hide_exit_edge) {
            esi[0x08] = 0;  // Fresh JustPressed(0) rising edge for HS_2000/HS_4000!
        }
        if (hide_exit_btn && !stick_pushed) {
            stick_xy[0] = 0.0f;
            stick_xy[1] = 1.0f;
            g_st.stick_pushed_f = 1;
            g_st.stick_parkour_pushed_f = 1;
        }

        g_st.b_down_ticks = 0;
        g_st.b_prev_down = b_held ? 1 : 0;
        g_st.a_down_ticks = 0;
        g_st.a_prev_down = a_held ? 1 : 0;
        g_st.a_hold_consumed = 0;
        g_st.manual_jump_pulse_ticks = 0;
        g_st.a_jump_buffer_ticks = 0;
        g_st.landing_open_leap_guard_ticks = 0;
        g_st.air_carried_a_no_open_f = 0;
        g_st.wall_entry_grab_ticks = 0;
        g_st.auto_freerun_idle_ticks = 0;
        g_st.auto_freerun_unlocked = 1;
        g_st.x_prev_down = x_held ? 1 : 0;
        g_st.y_prev_down = y_held ? 1 : 0;
        g_st.lb_prev_down = lb_now ? 1 : 0;
        g_st.rb_prev_down = rb_now ? 1 : 0;
        g_st.prev_lb_x = 0; g_st.prev_lb_y = 0; g_st.prev_lb_b = 0;
        g_st.prev_rb_b = 0; g_st.prev_rb_y = 0; g_st.prev_rb_x = 0;
        g_st.lb_entered_face_mask = 0; g_st.rb_entered_face_mask = 0;
        g_st.lb_x_down_ticks = 0; g_st.lb_y_down_ticks = 0; g_st.lb_b_down_ticks = 0;
        g_st.parkour_lb_down_ticks = 0; g_st.parkour_lb_combo_used = 0;
        g_st.parkour_rb_down_ticks = 0; g_st.parkour_rb_combo_used = 0;
        g_st.prev_high_profile = esi[0x24];
        return;
    }

    // -----------------------------------------------------------------------
    // LAYER 3 — CHASE (LT && RT): Vanilla Auto-Freerun + Full Vanilla Actions
    //   LB Recruits & RB Weapon Wheel UNBLOCKED (instant vanilla!)
    //   L3 Tap (moving) = Fast Roll | L3 Hold = Eagle Vision (global!)
    //   R3 Tap (or A double-tap) = Target Lock/Unlock pulse
    //   B = Tackle/Hook-and-Run, X = Weapon, Y = Secondary Tool (UNBLOCKED)
    // -----------------------------------------------------------------------
    if (lt_held && rt_held) {
        g_st.active_layer = LAYER_CHASE;
        g_st.v4_vanilla_target_f = 1;
        g_st.block_air_tackle_f = 0;
        g_st.last_trig_mode = 0;
        g_st.last_trig_grace_ticks = 0;
        g_st.force_swing_f = 0;
        g_st.self_swing_enable = 0;
        ResetBarSwingTrackers();
        g_st.swing_launch_latch = 0;
        g_st.swing_force_grab_latch = 0;
        g_st.swing_force_foot_latch = 0;
        g_st.swing_horse_flip_latch = 0;
        g_st.swing_horse_flip_perch_latch = 0;
        g_st.swing_freeform_latch = 0;
        g_st.swing_vault_latch = 0;
        g_st.bar_roam_jump_latch = 0;
        g_st.prev_in_free_hang = 0;

        // L3 Tap while moving in Chase -> Fast/Long Roll
        if (l3_tap_edge && stick_pushed && g_st.on_ground_f != 0 && g_st.on_air_f == 0 &&
            g_st.on_hang_f == 0 && g_st.on_nso_f == 0 && g_st.on_vault_f == 0 && g_st.roll_active == 0) {
            FireRollNow(true, true);
        }

        if (!b_held) g_st.b_parkour_release_guard = 0;
        g_st.b_grasp_pulse_ticks = 0;
        g_st.b_air_tap_grab_f = 0;
        g_st.b_drop_pulse_ticks = 0;
        g_st.b_tap_gap = 0;

        // v4.46: LB (Recruits) & RB (Weapon Wheel) pass straight through natively in Chase!

        // High Profile + Vanilla Auto-Freerun Legs (B/X/Y pass straight through untouched!)
        // v4.62: While actively inside HumanVault during LT+RT Chase, keep Action 8 RT momentum & A jump-cut active!
        esi[0x24] = 1;
        if (g_st.on_vault_f != 0) {
            g_st.v4_vanilla_target_f = 0;
            g_st.target_rank_mode = 2u;
            if (g_st.vault_hang_180_latch_f != 0u || g_st.vault_release_zone == 3u) {
                g_st.force_outer_hang_180_f = 1;
                g_st.vault_inner_ledge_enable = 1;
                g_st.vault_anim_hold_ticks = 0;
                esi[0x1B] = 0;
                g_st.bind_capture[PAD_B] = 0;
            } else if (g_st.vault_jump_interrupt_f != 0 || g_st.vault_ji_breakout_fired_f != 0u) {
                g_st.vault_landing_far_enable = 1;
                g_st.vault_landing_low_enable = 0;
            } else {
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
            }
            esi[0x18] = 1;
        } else {
            esi[0x18] = stick_pushed ? 1 : 0;
        }

        if (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 &&
            std::fabs(g_cfg.chase_scale - 1.0f) > 0.005f) {
            stick_xy[0] *= g_cfg.chase_scale;
            stick_xy[1] *= g_cfg.chase_scale;
        }

        g_st.b_down_ticks = 0;
        g_st.b_prev_down = b_held ? 1 : 0;
        g_st.a_down_ticks = 0;
        g_st.a_prev_down = a_held ? 1 : 0;
        g_st.a_hold_consumed = 0;
        g_st.manual_jump_pulse_ticks = 0;
        g_st.a_jump_buffer_ticks = 0;
        g_st.landing_open_leap_guard_ticks = 0;
        g_st.air_carried_a_no_open_f = 0;
        g_st.wall_entry_grab_ticks = 0;
        g_st.auto_freerun_idle_ticks = 0;
        g_st.auto_freerun_unlocked = 1;  // Seamless continuation when dropping out of Chase into single-trigger Parkour
        g_st.x_prev_down = x_held ? 1 : 0;
        g_st.y_prev_down = y_held ? 1 : 0;
        g_st.lb_prev_down = lb_now ? 1 : 0;
        g_st.rb_prev_down = rb_now ? 1 : 0;
        g_st.prev_lb_x = 0; g_st.prev_lb_y = 0; g_st.prev_lb_b = 0;
        g_st.prev_rb_b = 0; g_st.prev_rb_y = 0; g_st.prev_rb_x = 0;
        g_st.lb_entered_face_mask = 0; g_st.rb_entered_face_mask = 0;
        g_st.lb_x_down_ticks = 0; g_st.lb_y_down_ticks = 0; g_st.lb_b_down_ticks = 0;
        g_st.parkour_lb_down_ticks = 0; g_st.parkour_lb_combo_used = 0;
        g_st.parkour_rb_down_ticks = 0; g_st.parkour_rb_combo_used = 0;
        g_st.v4_native_vault_armed_ticks = 0;
        g_st.v4_native_vault_active_ticks = 0;
        g_st.v4_air_vault_timing_ticks = 0;
        g_st.air_rb_fresh_f = 0;
        g_st.v4_air_vault_touchdown_f = 0;
        g_st.vault_commit_pulse_f = 0;
        g_st.vault_chain_pending_ticks = 0;
        g_st.vault_grab_gate_ticks = 0;
        if (g_st.on_vault_f == 0 && g_st.vault_approach_ticks == 0) {
            g_st.vault_jump_interrupt_f = 0;
            g_st.vault_hang_180_latch_f = 0;
            g_st.vault_b_entered_held = 0;
            g_st.vault_180_far_dist = 0.0f;
            g_st.vault_ji_commit_pending_f = 0;
            g_st.vault_ji_real_jump_f = 0;
            g_st.vault_approach_ticks = 0;
            g_st.vault_touch_ticks = 0;
            g_st.vault_ji_breakout_fired_f = 0;
        }
        g_st.on_vault_hold_ticks = 0;
        g_st.roam_hang_rb_ticks = 0;
        g_st.roam_hang_rb_wheel_active = 0;
        g_st.roam_hang_vault_latch = 0;
        g_st.roam_bar_vault_latch = 0;
        g_st.rb_hang_vault_swap_ticks = 0;
        g_st.vault_hang_sustain_ticks = 0;
        if (g_st.on_vault_f == 0 && g_st.vault_approach_ticks == 0 && g_st.vault_phase0_glide_active == 0u) {
            g_st.vault_context_clip = 0;
        }
        g_st.vault_roam_perch_f = 0;
        g_st.rb_x_down_ticks = 0;
        g_st.rb_b_down_ticks = 0;
        g_st.rb_y_down_ticks = 0;
        g_st.prev_wall_hang_f = 0;
        g_st.prev_on_wall_run_f = 0;
        ResetWallHangEjectState(false);
        g_st.prev_wall_eject_armed_f = 0;
        g_st.trick_btn_carried_in = 0;
        g_st.b_recent_ticks = 0;
        g_st.a_recent_ticks = 0;
        g_st.b_to_a_skip_ticks = 0;
        g_st.a_to_b_same_obj_ticks = 0;
        g_st.last_win_is_grab_f = 0;
        g_st.wall_stick_hcnt = 0;
        g_st.wall_stick_hpos = 0;
        if (g_st.on_air_f == 0) {
            g_st.dive_beam_f = 0;
            g_st.dive_beam_air_ticks = 0;
            g_st.dive_beam_ground_ticks = 0;
        }
        ApplySmoothGroundSteer();
        g_st.prev_high_profile = esi[0x24];
        return;
    }

    // -----------------------------------------------------------------------
    // LAYERS 2, 4, 5 — SINGLE-TRIGGER PARKOUR (LT ^ RT)
    //   LT only = Close Context Parkour (AutoJump=0 default; Edge-Only if AutoJump=1)
    //   RT only = Far+Up Parkour + Restored Wall-Run / Eject Reach
    //   LB Recruits, RB Weapon Wheel, Y Secondary Tool & LT Target Lock ALL BLOCKED!
    // -----------------------------------------------------------------------
    if (!trig_from_grace) {
        g_st.last_trig_mode = rt_held ? 2u : 1u;
        g_st.last_trig_grace_ticks = 15u;
    }
    g_st.bar_roam_jump_latch = 0;

    // Block LB, RB & Y Secondary Tool unconditionally in single-trigger parkour (Target Lock routed via R3 everywhere!)
    esi[0x1A] = 0;
    esi[0x23] = 0;
    esi[0x25] = 0;
    *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_Y) = 0.0f;
    *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_LB) = 0.0f;
    *reinterpret_cast<float*>(esi + 0x148 + 4 * PAD_RB) = 0.0f;
    g_st.bind_capture[PAD_Y] = 0;
    g_st.bind_capture[PAD_LB] = 0;
    g_st.bind_capture[PAD_RB] = 0;
    esi[0x24] = 1;  // High Profile active for both LT and RT parkour/sprint/jog
    if (b_held) g_st.b_parkour_release_guard = 1;

    g_st.target_rank_mode = rt_held ? 2u : 1u;
    // v6.00 (Pass 86): Scope diagonal_eject_enable strictly to active wall-hang (#12/#13/#16/#17) — NEVER ground or
    // HumanWallRun — so #14 (+0x162C532) & #15 (+0x17013CA) stop firing sideways 91.7/97.4 deg along-wall ejects!
    g_st.diagonal_eject_enable = (g_cfg.unlock_diagonal_wall_eject != 0 && on_wall_hang) ? 1 : 0;
    g_st.ground_sprint_only_f = (rt_held && g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0) ? 1 : 0;
    g_st.lt_jog_lock_f = (lt_held && g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0) ? 1 : 0;

    if (lb_now && !rb_now) {
        g_st.active_layer = LAYER_FLIP;
    } else if (rb_now) {
        g_st.active_layer = LAYER_VAULT;
    } else {
        g_st.active_layer = LAYER_PARKOUR;
    }

    // -----------------------------------------------------------------------
    // UNIFIED FREE-HANG BAR SWING (v4.13 Pass 1):
    //   - LT or RT alone immediately auto-swings & sustains pumping while stick < SwingTakeoffStickMin (0.88).
    //   - Flow Quick-Release: full-rim stick (>= 0.88) in ANY 360 deg direction with no button held launches
    //     automatically after SwingMinHoldTicks (14).
    //   - Short Fresh Tap (< SwingTapHoldTicks = 11, not carried-in from mid-air): instant Swing Eject
    //     (buffered cleanly through min_hold if tapped right after catch):
    //       B Tap  -> Swing-to-Grab (Force-Grab)
    //       A Tap  -> Swing-to-Foot-Landing (Force-Foot)
    //       X Tap  -> Swing-to-Freeform
    //       LB Tap -> Random Quick-Flip (1-3)
    //       RB Tap -> Random Quick-Vault (1-3, LT=Onto / RT=Passover)
    //       Y Tap  -> Horse Flip to Perched on Current Bar (180 blocked + zero forward shift + closest bar!)
    //   - Hold (>= 11 ticks, carried-in, or held + full-rim stick >= 0.88):
    //       Pumps < 0.88 with modifier active; launches 360 deg on full-rim >= 0.88; releasing after hold
    //       cancels cleanly back to continuous LT/RT auto-swing!
    //       Y Hold + full-rim stick 360 -> Horse Flip 360 Eject (180 Action 0x15 strictly blocked!).
    //       LB+X/Y/B & RB+B/Y/X retain manual Flip/Vault variant picking (release to launch).
    //   - Roam (!LT && !RT) handles Left-Stick Up Pull-Up (L3 click untouched!), B Drop, & A Quick Jump.
    // -----------------------------------------------------------------------
    // v4.37: Compute live 3-band camera pitch BEFORE Swing early return so Free-Hang Swing,
    // Wall-Hang (0x16FEC2E/0x170064E), Ground, and NSO ALL share live CAM_BAND_UP / FWD / DOWN!
    {
        float live_aim_x = g_st.direction_input.x;
        float live_aim_y = g_st.direction_input.y;
        float live_aim_len = std::sqrt(live_aim_x * live_aim_x + live_aim_y * live_aim_y);
        if (live_aim_len <= 1e-4f) {
            const float ch = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x + g_st.cam_forward.y * g_st.cam_forward.y);
            if (ch > 1e-4f) {
                live_aim_x = g_st.cam_forward.x;
                live_aim_y = g_st.cam_forward.y;
                live_aim_len = ch;
            }
        }
        if (live_aim_len > 1e-4f) {
            live_aim_x /= live_aim_len;
            live_aim_y /= live_aim_len;
        } else {
            ComputeUnitAim2D(&live_aim_x, &live_aim_y);
        }
        // v5.65: Apply elevated-vantage downward-band margin on free-hang bar swing so live_cam_band matches RankParkourTargetHelper!
        const float live_down_margin = GetContextCamDownMarginDeg(in_free_hang, false);
        g_st.live_cam_band = static_cast<uint8_t>(
            ComputeCamBandForAim(live_aim_x, live_aim_y, nullptr, nullptr, nullptr, nullptr, live_down_margin));
        // v4.38/v4.97/v5.15: Arm SM0 box helper on BOTH LT & RT wall-hang FWD (!in_free_hang), UP/DOWN,
        // AND ALL Force-Grab states (incl. Bar-Swing FWD!) so Wall-Eject & Bar-Swing unlock full Force-Dive AABB!
        const bool hang_fg_now = (g_st.forced_hang_enable != 0 || g_st.dive_beam_enable != 0 ||
                                  g_st.dive_beam_far_enable != 0 || g_st.swing_force_grab_latch != 0 ||
                                  (b_held && !x_held));
        g_st.hang_sm0_box_f = (hanging_any_now && g_st.target_rank_mode != 0 &&
                               g_st.v4_vanilla_target_f == 0 && g_st.freeform_enable == 0 &&
                               (g_st.live_cam_band == CAM_BAND_UP || g_st.live_cam_band == CAM_BAND_DOWN ||
                                !in_free_hang || hang_fg_now)) ? 1 : 0;
    }

    if (in_free_hang && g_cfg.swing_enable != 0) {
        constexpr uint8_t BAR_BTN_NONE = 0;
        constexpr uint8_t BAR_BTN_A    = 1;
        constexpr uint8_t BAR_BTN_B    = 2;
        constexpr uint8_t BAR_BTN_X    = 3;
        constexpr uint8_t BAR_BTN_Y    = 4;
        constexpr uint8_t BAR_BTN_LB   = 5;
        constexpr uint8_t BAR_BTN_RB   = 6;
        auto bar_btn_bit = [](uint8_t b) -> uint8_t {
            return (b >= 1 && b <= 6) ? static_cast<uint8_t>(1u << (b - 1u)) : 0u;
        };
        auto is_bar_btn_down = [&](uint8_t b) -> bool {
            switch (b) {
                case BAR_BTN_A:  return a_held;
                case BAR_BTN_B:  return b_held;
                case BAR_BTN_X:  return x_held;
                case BAR_BTN_Y:  return y_held;
                case BAR_BTN_LB: return lb_now;
                case BAR_BTN_RB: return rb_now;
                default:         return false;
            }
        };

        g_st.auto_freerun_unlocked = 1;
        g_st.wall_entry_grab_ticks = 0;
        g_st.a_down_ticks = 0;
        g_st.a_hold_consumed = 0;
        g_st.b_tap_gap = 0;
        g_st.b_drop_pulse_ticks = 0;
        g_st.b_grasp_pulse_ticks = 0;
        g_st.b_air_tap_grab_f = 0;
        if (g_st.active_layer == LAYER_PARKOUR && b_held) {
            if (g_st.b_down_ticks < 0xFFFFu) ++g_st.b_down_ticks;
        } else {
            g_st.b_down_ticks = 0;
        }

        // Mute weapon/tool/drop unconditionally while swinging under LT or RT
        esi[0x09] = 0;
        esi[0x19] = 0;
        esi[0x1A] = 0;
        esi[0x1B] = 0;
        g_st.bind_capture[PAD_X] = 0;

        // v6.17 (Pass 96F): Fallback restore if still hanging on bar/overhang (guarantees zero stale matrix twist!)
        if (g_st.swing_mat_temp_rotated_f != 0u && g_st.on_air_f == 0u && g_st.last_alias != 0x0292655Bu) {
            RestoreSwingTempEntityMatrix();
        }

        // Fresh bar catch clears stale launch latches & snapshots already-held buttons + carried-in stick!
        g_st.roam_bar_vault_latch = 0;
        if (g_st.prev_in_free_hang == 0) {
            g_st.swing_launch_latch = 0;
            g_st.swing_force_grab_latch = 0;
            g_st.swing_force_foot_latch = 0;
            g_st.swing_horse_flip_latch = 0;
            g_st.swing_horse_flip_perch_latch = 0;
            g_st.swing_freeform_latch = 0;
            ResetBarSwingTrackers();
            g_st.swing_launch_dir_x = 0.0f;
            g_st.swing_launch_dir_y = 0.0f;
            g_st.swing_launch_dir_valid = 0u;
            // v4.18 / v6.14 (Pass 95C-4): Require Left Stick neutral before swinging when entering overhang free-hang
            // directly from wall-climb/wall-hang/wall-run (clean pull-up passthrough!), while keeping mid-air bar/pole
            // catches (prev_on_air_f != 0) armed immediately when SwingRequireStickRelease=0!
            const bool entered_from_wall =
                (g_st.prev_on_air_f == 0) &&
                (g_st.prev_wall_hang_f != 0 || g_st.wall_to_overhang_guard_ticks > 0u);
            g_st.wall_to_overhang_guard_ticks = 0u;
            g_st.free_hang_swing_armed = ((g_cfg.swing_require_stick_release != 0 || entered_from_wall) && stick_pushed) ? 0 : 1;
            SeedStickHistoryFromPrev();
            uint8_t carried = 0u;
            if (a_held && g_st.a_prev_down != 0) carried |= bar_btn_bit(BAR_BTN_A);
            if (b_held && g_st.b_prev_down != 0) carried |= bar_btn_bit(BAR_BTN_B);
            if (x_held && g_st.x_prev_down != 0) carried |= bar_btn_bit(BAR_BTN_X);
            if (y_held && g_st.y_prev_down != 0) carried |= bar_btn_bit(BAR_BTN_Y);
            if (lb_now && g_st.lb_prev_down != 0) carried |= bar_btn_bit(BAR_BTN_LB);
            if (rb_now && g_st.rb_prev_down != 0) carried |= bar_btn_bit(BAR_BTN_RB);
            g_st.bar_btn_carried_in = carried;
        }
        // v4.55 Pass A6: Timed mid-air RB tap onto free-hang bar -> buffer Swing-to-Vault cleanly after catch follow-through!
        if (g_st.v4_air_vault_touchdown_f == 2u) {
            g_st.bar_pending_eject_kind = (g_st.v4_vault_variant == 2u) ? SWING_VAULT2
                                        : ((g_st.v4_vault_variant == 3u) ? SWING_VAULT3 : SWING_VAULT1);
            g_st.bar_pending_eject_perch = (g_st.v4_vault_variant == 0u) ? 2u : 0u;
            g_st.bar_pending_eject_a_ff = 0;
            g_st.v4_air_vault_touchdown_f = 0u;
        }

        const uint16_t min_hold = static_cast<uint16_t>(g_cfg.swing_min_hold_ticks > 0 ? g_cfg.swing_min_hold_ticks : 8);
        const uint16_t tap_hold = static_cast<uint16_t>(g_cfg.swing_tap_hold_ticks > 0 ? g_cfg.swing_tap_hold_ticks : 10);
        const float takeoff_min = (g_cfg.swing_takeoff_stick_min > g_cfg.stick_deadzone) ? g_cfg.swing_takeoff_stick_min : 0.55f;
        const StickFlickEval sw_flick = EvaluateStickFlick3Signal(raw_sx, raw_sy, raw_mag, false, false, false);

        auto LaunchBarSwing = [&](uint8_t kind, bool hf_perch, uint8_t forced_trick, const char* reason, bool compose_a_ff = false, int native_vault_var = -1) {
            (void)reason;
            const uint8_t raw_trick = (forced_trick != TRICK_NONE) ? forced_trick : SwingKindToTrick(kind);
            const bool launch_vault = (native_vault_var >= 0) || IsSwingVaultKind(kind);
            const uint8_t v_var = (native_vault_var >= 0) ? static_cast<uint8_t>(native_vault_var) : SwingVaultKindToVar(kind);
            const uint8_t trick = launch_vault ? TRICK_NONE : raw_trick;
            if (trick != TRICK_NONE) {
                g_st.v4_selected_trick = trick;
                g_st.trick_intent_ticks = 55;
                g_st.trick_launch_tier = rt_held ? 3u : 2u;
            }
            if (launch_vault) {
                // Pure Design 2: Bar-Swing RB launches a REAL native swing jump + arms air-contact HumanVault (+0x06D3CB0)!
                g_st.swing_vault_latch = 1;
                if (g_st.on_vault_f == 0 && g_st.vault_approach_ticks == 0 &&
                    g_st.arc_flip_host_alias == 0 && g_st.rt_vault_air_blend_alias == 0u) {
                    g_st.vault_entry_anim_var = 0u;
                    g_st.vault_mirror_locked_f = 0u;
                }
                g_st.v4_vault_variant = v_var;
                g_st.v4_vault_entry_rt = rt_held ? 1u : 0u;
                g_st.v4_air_vault_timing_ticks = cfg_air_win;
                g_st.v4_native_vault_armed_ticks = 0u;
                g_st.vault_enable = 0;
            } else {
                g_st.swing_vault_latch = 0;
            }
            const bool launch_hf = !launch_vault && (kind == SWING_HORSE_FLIP);
            const bool launch_xf = !launch_vault && !launch_hf && (kind == SWING_FREEFORM);
            const bool launch_fg = !launch_vault && !launch_hf && !launch_xf && (kind == SWING_FORCE_GRAB);
            const bool launch_ff = !launch_vault && !launch_hf && !launch_xf && !launch_fg && (kind == SWING_JUMP || compose_a_ff);

            g_st.swing_horse_flip_latch = launch_hf ? 1 : 0;
            g_st.swing_horse_flip_perch_latch = launch_hf ? 1 : 0;
            (void)hf_perch;
            g_st.swing_freeform_latch = launch_xf ? 1 : 0;
            g_st.swing_force_grab_latch = launch_fg ? 1 : 0;
            g_st.swing_force_foot_latch = launch_ff ? 1 : 0;

            if (launch_vault) {
                g_st.vanilla_beam_entry_enable = 0;
                g_st.forced_hang_enable = 0;
                g_st.forced_step_enable = 0;
                g_st.freeform_enable = 0;
                g_st.disable_ledge_grab_enable = 0;
                g_st.dive_beam_enable = 0;
                g_st.dive_beam_far_enable = 0;
            } else if (launch_hf) {
                // v4.56 Horse Flip = Native Same-Bar 180 Flip onto feet (Action 0x15 -> 0xC0001097)!
                // Keep swing_b_vault_f=1, swing_self_flip_f=1, swing_block_180_f=0!
                g_st.swing_b_vault_f = 1;
                g_st.swing_self_flip_f = 1;
                g_st.swing_block_180_f = 0;
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
                g_st.forced_hang_enable = 0;
                g_st.forced_step_enable = 0;
                g_st.freeform_enable = 0;
                g_st.disable_ledge_grab_enable = 0;
                g_st.dive_beam_enable = 0;
                g_st.dive_beam_far_enable = 0;
            } else if (launch_xf) {
                g_st.vanilla_beam_entry_enable = 0;
                g_st.freeform_enable = 1;
                g_st.disable_ledge_grab_enable = 1;
                g_st.forced_hang_enable = 0;
                g_st.forced_step_enable = 0;
                g_st.dive_beam_enable = 0;
                g_st.dive_beam_far_enable = 0;
            } else if (launch_fg) {
                g_st.vanilla_beam_entry_enable = 0;
                g_st.forced_hang_enable = 1;
                g_st.dive_beam_enable = 1;
                g_st.dive_beam_far_enable = rt_held ? 1 : 0;
                g_st.allow_stand_on_poles_f = 0;
                g_st.y_breakfall_armed = 0;
            } else if (launch_ff) {
                g_st.vanilla_beam_entry_enable = 0;
                g_st.forced_step_enable = 1;
                g_st.allow_stand_on_poles_f = 1;
            } else {
                g_st.vanilla_beam_entry_enable = 0;
            }

            // v5.61 Mutual Exclusion:
            //   - Normal bar ejects: block 180 Action 0x15 + 3-tick swing_diag_f + instant_swingoff_f=1.
            //   - Horse Flip (launch_hf): ALLOW 180 Action 0x15 (swing_b_vault_f=1, swing_self_flip_f=1,
            //     swing_block_180_f=0, instant_swingoff_f=1 gated strictly on 0x023E0C60 in Hook #16, swing_diag_f=0).
            if (launch_hf) {
                g_st.swing_block_180_f = 0;
                g_st.swing_b_vault_f = 1;
                g_st.swing_self_flip_f = 1;
                g_st.instant_swingoff_f = 1;
                g_st.swing_diag_f = 0;
                g_st.swing_diag_ticks = 0;
            } else {
                g_st.swing_block_180_f = 1;
                g_st.swing_b_vault_f = 0;
                g_st.swing_self_flip_f = 0;
                g_st.instant_swingoff_f = 1;
                // v6.14 (Pass 95C-4): Do NOT mutate Entity yaw during building-lip overhang settle (0x01A2490B)
                // or calm hang (0x012719F1) — only steer 1-shot once actively releasing from a swing!
                const bool in_overhang_settle = (g_st.last_alias == 0x01A2490Bu || g_st.last_alias == 0x012719F1u);
                g_st.swing_diag_f = in_overhang_settle ? 0 : 1;
                g_st.swing_diag_ticks = in_overhang_settle ? 0 : 3;
            }
            g_st.force_swing_f = 1;
            g_st.self_swing_enable = 1;
            g_st.swing_allow_release_f = 1;
            // v5.70 (Pass B): Deliberate 3-signal flick_360 ALWAYS enables open-air eject (no 2.08s bar trap when
            // flicking away with no target ahead!); keep open=0 strictly on Force-Grab (B), Horse-Flip (Y), & Vault (RB).
            const bool is_deliberate_flick = (reason != nullptr && std::strcmp(reason, "flick_360") == 0);
            g_st.allow_open_hang_eject_f = (kind == SWING_JUMP || launch_xf || trick != TRICK_NONE || is_deliberate_flick) ? 1 : 0;
            g_st.swing_nso_enable = (g_cfg.swing_coords != 0) ? 1 : 0;
            // v6.16 (Pass 96B): Unified 40-tick (666ms) swing release latch for ALL bar launches including bare flick_360
            // (trimmed to 6t immediately on detach; eliminates 18t mid-backswing fizzles at live L338/L917/L943/L1461!).
            g_st.swing_launch_latch = 40;
            g_st.swing_angle_rad = g_st.swing_side_rad;
            // v6.17 (Pass 96D): Snapshot world-space launch/flick aim so releasing the stick back to neutral
            // during the 40-tick swing_launch_latch keeps BOTH Anvil's [ebp-0xC0] search AND RankParkourTargetHelper
            // locked on the exact intended eject direction (instead of snapping back to camera/bar 0 deg!).
            g_st.swing_launch_dir_valid = 0u;
            g_st.swing_launch_dir_x = 0.0f;
            g_st.swing_launch_dir_y = 0.0f;
            if (stick_pushed) {
                const float dlen = std::sqrt(g_st.direction_input.x * g_st.direction_input.x +
                                             g_st.direction_input.y * g_st.direction_input.y);
                if (dlen > 1e-4f) {
                    g_st.swing_launch_dir_x = g_st.direction_input.x / dlen;
                    g_st.swing_launch_dir_y = g_st.direction_input.y / dlen;
                    g_st.swing_launch_dir_valid = 1u;
                } else {
                    float lwx = 0.0f, lwy = 0.0f;
                    if (ComputeCameraStickToWorld(raw_sx, raw_sy, lwx, lwy)) {
                        g_st.swing_launch_dir_x = lwx;
                        g_st.swing_launch_dir_y = lwy;
                        g_st.swing_launch_dir_valid = 1u;
                    }
                }
            }
            esi[0x24] = 1;
            esi[0x08] = 0;
            esi[0x18] = 1;
            esi[0x1B] = 0;
            if (!stick_pushed) {
                if (g_st.swing_launch_dir_valid == 0u ||
                    !WriteWorldDirToCameraStick(g_st.swing_launch_dir_x, g_st.swing_launch_dir_y, stick_xy)) {
                    ComputeWallIntoCameraStick(stick_xy[0], stick_xy[1]);
                }
                g_st.stick_pushed_f = 1;
            }
            if (g_cfg.log_actions != 0) {
                LogLine("[SWING] %s launch kind=%u trick=%u fg=%u ff=%u xf=%u hf=%u perch=%u open=%u hold=%u mag=%.2f",
                        reason ? reason : "go",
                        static_cast<unsigned>(kind), static_cast<unsigned>(trick),
                        static_cast<unsigned>(g_st.swing_force_grab_latch),
                        static_cast<unsigned>(g_st.swing_force_foot_latch),
                        static_cast<unsigned>(g_st.swing_freeform_latch),
                        static_cast<unsigned>(g_st.swing_horse_flip_latch),
                        static_cast<unsigned>(g_st.swing_horse_flip_perch_latch),
                        static_cast<unsigned>(g_st.allow_open_hang_eject_f),
                        static_cast<unsigned>(g_st.swing_hold_ticks),
                        static_cast<double>(raw_mag));
            }
            g_st.swing_charge_kind = SWING_NONE;
            g_st.swing_hold_ticks = 0;
            g_st.bar_pending_eject_kind = SWING_NONE;
            g_st.bar_pending_eject_perch = 0;
            g_st.bar_pending_eject_a_ff = 0;
        };

        // v4.18 / v6.14 (Pass 95C-4) Left-Stick Release Gate: wait for Left Stick to return to neutral before arming Swing
        // (active when SwingRequireStickRelease=1 OR when entering overhang free-hang directly from wall-climb/wall-run!)
        if (g_st.free_hang_swing_armed == 0) {
            if (!stick_pushed) {
                g_st.free_hang_swing_armed = 1;
                uint8_t carried = 0u;
                if (a_held) carried |= bar_btn_bit(BAR_BTN_A);
                if (b_held) carried |= bar_btn_bit(BAR_BTN_B);
                if (x_held) carried |= bar_btn_bit(BAR_BTN_X);
                if (y_held) carried |= bar_btn_bit(BAR_BTN_Y);
                if (lb_now) carried |= bar_btn_bit(BAR_BTN_LB);
                if (rb_now) carried |= bar_btn_bit(BAR_BTN_RB);
                g_st.bar_btn_carried_in = carried;
                if (g_cfg.log_actions != 0) {
                    LogLine("[SWING] LS neutral -> Swing ARMED");
                }
            } else {
                // Clean pull-up / climb passthrough while holding LT/RT + Left Stick pushed!
                g_st.force_swing_f = 0;
                g_st.self_swing_enable = 0;
                g_st.swing_nso_enable = 0;
                g_st.swing_allow_release_f = 0;
                g_st.swing_diag_f = 0;
                g_st.swing_diag_ticks = 0;
                g_st.instant_swingoff_f = 0;
                g_st.swing_self_flip_f = 0;
                g_st.swing_block_180_f = 0;
                g_st.vanilla_beam_entry_enable = 1;
                g_st.allow_stand_on_poles_f = 1;
                g_st.swing_hold_ticks = 0;
                esi[0x24] = 1;
                esi[0x18] = 1;
                esi[0x19] = 0;
                esi[0x1A] = 0;
                esi[0x1B] = 0;
                uint8_t carried = 0u;
                if (a_held) carried |= bar_btn_bit(BAR_BTN_A);
                if (b_held) carried |= bar_btn_bit(BAR_BTN_B);
                if (x_held) carried |= bar_btn_bit(BAR_BTN_X);
                if (y_held) carried |= bar_btn_bit(BAR_BTN_Y);
                if (lb_now) carried |= bar_btn_bit(BAR_BTN_LB);
                if (rb_now) carried |= bar_btn_bit(BAR_BTN_RB);
                g_st.bar_btn_carried_in = carried;
            }
        }

        if (g_st.free_hang_swing_armed == 0) {
            // Pull-up / climb passthrough active; skip pumping & launch until Left Stick returns to neutral.
        } else if (g_st.swing_launch_latch > 0) {
            // Keep bar release flags & synthetic forward stick alive across the full pendulum cycle until detach!
            // v5.61: Keep instant_swingoff_f = 1 refreshed every tick (Hook #16 whitelists 0x023E0C60) so calm-hang
            // StartSwing transitions fire on the very first swing frame for BOTH normal ejects AND Horse Flip!
            g_st.force_swing_f = 1;
            g_st.self_swing_enable = 1;
            g_st.swing_allow_release_f = 1;
            g_st.instant_swingoff_f = 1;
            // v5.70 (Pass B): Preserve open=1 across all ticks of SWING_JUMP / FREEFORM / FLIP / deliberate flick_360
            // latches; keep open=0 strictly for target-locked Force-Grab (B), Horse-Flip (Y), and Vault (RB)!
            g_st.allow_open_hang_eject_f = (g_st.swing_force_grab_latch == 0 && g_st.swing_horse_flip_latch == 0 &&
                                            g_st.swing_vault_latch == 0) ? 1 : 0;
            if (g_st.swing_horse_flip_latch == 0) {
                g_st.swing_block_180_f = 1;
                g_st.swing_b_vault_f = 0;
                g_st.swing_self_flip_f = 0;
            }
            if (g_st.swing_vault_latch != 0 && g_st.on_vault_f == 0) {
                g_st.vanilla_beam_entry_enable = 0;
                g_st.vault_enable = 0;
                g_st.forced_hang_enable = 0;
                g_st.forced_step_enable = 0;
                g_st.freeform_enable = 0;
                g_st.dive_beam_enable = 0;
                g_st.dive_beam_far_enable = 0;
            } else if (g_st.swing_horse_flip_latch != 0) {
                g_st.swing_b_vault_f = 1;
                g_st.swing_self_flip_f = 1;
                g_st.swing_block_180_f = 0;
                g_st.swing_diag_f = 0;
                g_st.swing_diag_ticks = 0;
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
                g_st.forced_hang_enable = 0;
                g_st.forced_step_enable = 0;
                g_st.freeform_enable = 0;
                g_st.disable_ledge_grab_enable = 0;
                g_st.dive_beam_enable = 0;
                g_st.dive_beam_far_enable = 0;
            } else if (g_st.swing_freeform_latch != 0) {
                g_st.vanilla_beam_entry_enable = 0;
                g_st.freeform_enable = 1;
                g_st.disable_ledge_grab_enable = 1;
                g_st.forced_hang_enable = 0;
                g_st.forced_step_enable = 0;
                g_st.dive_beam_enable = 0;
                g_st.dive_beam_far_enable = 0;
            } else if (g_st.swing_force_grab_latch != 0) {
                g_st.vanilla_beam_entry_enable = 0;
                g_st.forced_hang_enable = 1;
                g_st.dive_beam_enable = 1;
                g_st.dive_beam_far_enable = rt_held ? 1 : 0;
                g_st.allow_stand_on_poles_f = 0;
                g_st.y_breakfall_armed = 0;
            } else if (g_st.swing_force_foot_latch != 0) {
                g_st.vanilla_beam_entry_enable = 0;
                g_st.forced_step_enable = 1;
                g_st.allow_stand_on_poles_f = 1;
            } else {
                g_st.vanilla_beam_entry_enable = 0;
            }
            g_st.swing_nso_enable = (g_cfg.swing_coords != 0) ? 1 : 0;
            esi[0x24] = 1;
            esi[0x18] = 1;
            esi[0x1B] = 0;
            if (!stick_pushed) {
                if (g_st.swing_launch_dir_valid == 0u ||
                    !WriteWorldDirToCameraStick(g_st.swing_launch_dir_x, g_st.swing_launch_dir_y, stick_xy)) {
                    ComputeWallIntoCameraStick(stick_xy[0], stick_xy[1]);
                }
                g_st.stick_pushed_f = 1;
            }
        } else {
            // Continuous LT/RT bar pumping tick counter
            if (g_st.swing_hold_ticks < 0xFFFFu) ++g_st.swing_hold_ticks;

            // Detect manual Flip/Vault combo (LB+X/Y/B or RB+X/B/Y) vs single bar button (RB > LB > X > B > A > Y)
            uint8_t manual_combo = SWING_NONE;
            if (g_st.active_layer == LAYER_FLIP) {
                if (x_held) manual_combo = SWING_FLIP1;
                else if (y_held) manual_combo = SWING_FLIP2;
                else if (b_held) manual_combo = SWING_FLIP3;
                else if (a_held) manual_combo = SWING_JUMP;
            } else if (g_st.active_layer == LAYER_VAULT) {
                if (x_held) manual_combo = SWING_VAULT1;
                else if (b_held) manual_combo = SWING_VAULT2;
                else if (y_held) manual_combo = SWING_VAULT3;
            }

            uint8_t cur_btn = BAR_BTN_NONE;
            if (rb_now) cur_btn = BAR_BTN_RB;
            else if (lb_now) cur_btn = BAR_BTN_LB;
            else if (x_held) cur_btn = BAR_BTN_X;
            else if (b_held) cur_btn = BAR_BTN_B;
            else if (a_held) cur_btn = BAR_BTN_A;
            else if (y_held) cur_btn = BAR_BTN_Y;

            const uint8_t prev_btn = g_st.bar_btn_active;
            const uint16_t prev_down_ticks = g_st.bar_btn_down_ticks;
            const uint8_t prev_combo_used = g_st.bar_btn_combo_used;
            const uint8_t prev_charge_kind = g_st.swing_charge_kind;

            // Update button hold duration & combo state
            if (cur_btn != BAR_BTN_NONE) {
                if (cur_btn == prev_btn) {
                    if (g_st.bar_btn_down_ticks < 0xFFFFu) ++g_st.bar_btn_down_ticks;
                } else {
                    g_st.bar_btn_active = cur_btn;
                    g_st.bar_btn_down_ticks = 1;
                    g_st.bar_btn_combo_used = 0;
                }
                if (manual_combo != SWING_NONE) {
                    g_st.bar_btn_combo_used = 1;
                }
            } else {
                g_st.bar_btn_active = BAR_BTN_NONE;
                g_st.bar_btn_down_ticks = 0;
                g_st.bar_btn_combo_used = 0;
            }

            bool launched_now = false;

            // 1) Manual LB+XYB / RB+BYX combo released -> Launch (or buffer until min_hold)!
            const bool prev_was_manual_combo = (prev_combo_used != 0) &&
                                               (prev_charge_kind != SWING_NONE) &&
                                               (manual_combo == SWING_NONE);
            const bool bar_trick_rel_with_a = a_held && (cur_btn == BAR_BTN_A) &&
                                              (prev_btn == BAR_BTN_RB || prev_btn == BAR_BTN_LB) &&
                                              !is_bar_btn_down(prev_btn);
            if (prev_was_manual_combo) {
                const bool combo_a_ff = a_held && IsSwingVaultKind(prev_charge_kind);
                if (g_st.swing_hold_ticks >= min_hold) {
                    LaunchBarSwing(prev_charge_kind, false, SwingKindToTrick(prev_charge_kind),
                                   combo_a_ff ? "combo_a_ff" : "combo_rel", combo_a_ff);
                    launched_now = true;
                } else {
                    g_st.bar_pending_eject_kind = prev_charge_kind;
                    g_st.bar_pending_eject_perch = 0;
                    g_st.bar_pending_eject_a_ff = combo_a_ff ? 1 : 0;
                }
            }
            // 2) Short Fresh Tap released (< SwingTapHoldTicks, not carried-in, not part of manual combo) -> Instant Eject!
            //    v4.54: Also fires when releasing RB/LB tap while A (Force-Foot) remains held for Swing-to-Up Vault!
            else if ((cur_btn == BAR_BTN_NONE || bar_trick_rel_with_a) && prev_btn != BAR_BTN_NONE && !is_bar_btn_down(prev_btn) &&
                     (g_st.bar_btn_carried_in & bar_btn_bit(prev_btn)) == 0u &&
                     prev_combo_used == 0 && prev_down_ticks > 0 && prev_down_ticks < tap_hold) {
                uint8_t tap_kind = SWING_NONE;
                bool tap_perch = false;
                uint8_t tap_trick = TRICK_NONE;
                const bool tap_a_ff = (prev_btn == BAR_BTN_RB && a_held);
                if (prev_btn == BAR_BTN_B) {
                    tap_kind = SWING_FORCE_GRAB;
                } else if (prev_btn == BAR_BTN_A) {
                    // v5.76: Quick A tap (even from idle/calm hang, no full pump!) = instant micro-pump mini-hop eject off bar!
                    // (Pull-Up belongs cleanly to Roam Stick-Up / RB Tap; triggers pump, A primes Force-Foot, Stick directs!)
                    tap_kind = SWING_JUMP;
                } else if (prev_btn == BAR_BTN_X) {
                    tap_kind = SWING_FREEFORM;
                } else if (prev_btn == BAR_BTN_Y) {
                    tap_kind = SWING_HORSE_FLIP;
                    tap_perch = true;
                } else if (prev_btn == BAR_BTN_LB) {
                    tap_trick = PickRandomBarTrick();
                    tap_kind = TrickToSwingKind(tap_trick);
                } else if (prev_btn == BAR_BTN_RB) {
                    tap_kind = SWING_VAULT1;  // Pass A native 0x02 random variant (var=0)
                    tap_trick = TRICK_NONE;
                }
                if (tap_kind != SWING_NONE) {
                    const int tap_vvar = (prev_btn == BAR_BTN_RB) ? 0 : -1;
                    const uint16_t tap_min_h = (prev_btn == BAR_BTN_A) ? 2u : min_hold;
                    if (bar_trick_rel_with_a) {
                        g_st.bar_btn_carried_in |= bar_btn_bit(BAR_BTN_A);
                    }
                    if (g_st.swing_hold_ticks >= tap_min_h) {
                        LaunchBarSwing(tap_kind, tap_perch, tap_trick,
                                       tap_a_ff ? "tap_a_ff" : ((prev_btn == BAR_BTN_A) ? "tap_quick_hop" : "tap"),
                                       tap_a_ff, tap_vvar);
                        launched_now = true;
                    } else {
                        g_st.bar_pending_eject_kind = tap_kind;
                        g_st.bar_pending_eject_perch = (tap_vvar == 0) ? 2u : (tap_perch ? 1u : 0u);
                        g_st.bar_pending_eject_a_ff = tap_a_ff ? 1 : 0;
                    }
                }
            }

            // Clear released bits from bar_btn_carried_in AFTER the tap-release check above!
            if (!a_held) g_st.bar_btn_carried_in &= static_cast<uint8_t>(~bar_btn_bit(BAR_BTN_A));
            if (!b_held) g_st.bar_btn_carried_in &= static_cast<uint8_t>(~bar_btn_bit(BAR_BTN_B));
            if (!x_held) g_st.bar_btn_carried_in &= static_cast<uint8_t>(~bar_btn_bit(BAR_BTN_X));
            if (!y_held) g_st.bar_btn_carried_in &= static_cast<uint8_t>(~bar_btn_bit(BAR_BTN_Y));
            if (!lb_now) g_st.bar_btn_carried_in &= static_cast<uint8_t>(~bar_btn_bit(BAR_BTN_LB));
            if (!rb_now) g_st.bar_btn_carried_in &= static_cast<uint8_t>(~bar_btn_bit(BAR_BTN_RB));

            // 3) Buffered early tap / combo release -> Auto-launch the instant swing_hold_ticks >= required hold (2t for quick A hop)!
            const uint16_t pend_min_h = (g_st.bar_pending_eject_kind == SWING_JUMP) ? 2u : min_hold;
            if (!launched_now && g_st.bar_pending_eject_kind != SWING_NONE && g_st.swing_hold_ticks >= pend_min_h) {
                const uint8_t pend_kind = g_st.bar_pending_eject_kind;
                const bool pend_vrand = (pend_kind == SWING_VAULT1 && g_st.bar_pending_eject_perch == 2u);
                const bool pend_perch = (!pend_vrand && g_st.bar_pending_eject_perch != 0);
                const bool pend_a_ff = (g_st.bar_pending_eject_a_ff != 0);
                LaunchBarSwing(pend_kind, pend_perch, pend_vrand ? TRICK_NONE : SwingKindToTrick(pend_kind),
                               pend_a_ff ? "buf_a_ff" : "buf_rel", pend_a_ff, pend_vrand ? 0 : -1);
                launched_now = true;
            }

            // 4) v5.70 (Pass B) Responsive Bar-Swing Ejects:
            //    - Explicit button holds (A/B/X/Y/LB) + stick past min_hold (8t) launch cleanly with zero stick-carry lockout!
            //    - Deliberate 3-signal stick flick fires instant LaunchBarSwing with allow_open_hang_eject_f=1!
            //    - Holding LT/RT + stick alone (no button, no flick) falls to Step 5: instant target-locked eject
            //      the very tick a real target enters your cone/parabola (ZERO 750ms pct=50% wait, ZERO empty-air yeets!).
            const bool swing_flick_now = sw_flick.is_flick && (g_st.swing_hold_ticks >= min_hold);
            const bool swing_btn_hold_now = (cur_btn != BAR_BTN_NONE) && (cur_btn != BAR_BTN_RB) &&
                                            (raw_mag >= takeoff_min) && (g_st.swing_hold_ticks >= min_hold);
            if (!launched_now && manual_combo == SWING_NONE && g_st.bar_pending_eject_kind == SWING_NONE &&
                cur_btn != BAR_BTN_RB && (swing_flick_now || swing_btn_hold_now)) {
                uint8_t dir_kind = SWING_NONE;
                uint8_t dir_trick = TRICK_NONE;
                bool dir_a_ff = false;
                if (cur_btn == BAR_BTN_X) dir_kind = SWING_FREEFORM;
                else if (cur_btn == BAR_BTN_B) dir_kind = SWING_FORCE_GRAB;
                else if (cur_btn == BAR_BTN_A) dir_kind = SWING_JUMP;
                else if (cur_btn == BAR_BTN_Y) dir_kind = SWING_HORSE_FLIP;
                else if (cur_btn == BAR_BTN_LB) {
                    dir_trick = PickRandomBarTrick();
                    dir_kind = TrickToSwingKind(dir_trick);
                }
                if (cur_btn != BAR_BTN_NONE) {
                    g_st.bar_btn_carried_in |= bar_btn_bit(cur_btn);
                }
                const char* swing_reason = dir_a_ff ? "hold_360_a_ff"
                                         : ((cur_btn != BAR_BTN_NONE) ? "hold_360" : "flick_360");
                LaunchBarSwing(dir_kind, false, dir_trick, swing_reason, dir_a_ff, -1);
                launched_now = true;
            }

            // 5) Still on the bar -> Holding LT/RT ALWAYS pumps smoothly on the bar (NO Left-Stick push required to start swinging!).
            //    - Neutral stick: swings back-and-forth safely (swing_allow_release_f=0, esi[0x18]=0); tap A for Option-2 Pull-Up!
            //    - Committed stick (>= takeoff_min after min_hold, no button charging): releases cleanly at natural forward apex
            //      (+0x066416A) ONLY when a verified target exists (instant_swingoff_f=0, allow_open_hang_eject_f=0).
            //    - Release LT/RT (Roam): stops swinging calmly!
            if (!launched_now) {
                uint8_t active_kind = SWING_NONE;
                if (manual_combo != SWING_NONE) active_kind = manual_combo;
                else if (cur_btn == BAR_BTN_X) active_kind = SWING_FREEFORM;
                else if (cur_btn == BAR_BTN_B) active_kind = SWING_FORCE_GRAB;
                else if (cur_btn == BAR_BTN_A) active_kind = SWING_JUMP;
                else if (cur_btn == BAR_BTN_Y) active_kind = SWING_HORSE_FLIP;

                g_st.swing_charge_kind = active_kind;
                const uint8_t preview_kind = (g_st.bar_pending_eject_kind != SWING_NONE) ? g_st.bar_pending_eject_kind : active_kind;

                if (preview_kind == SWING_HORSE_FLIP) {
                    g_st.swing_block_180_f = 0;
                } else if (preview_kind == SWING_FREEFORM) {
                    g_st.freeform_enable = 1;
                    g_st.disable_ledge_grab_enable = 1;
                } else if (preview_kind == SWING_FORCE_GRAB) {
                    g_st.forced_hang_enable = 1;
                    g_st.dive_beam_enable = 1;
                    g_st.dive_beam_far_enable = rt_held ? 1 : 0;
                    g_st.allow_stand_on_poles_f = 0;
                    g_st.y_breakfall_armed = 0;
                    g_st.b_recent_ticks = 30;
                } else if (preview_kind == SWING_JUMP ||
                           (a_held && (cur_btn == BAR_BTN_RB || IsSwingVaultKind(preview_kind)))) {
                    g_st.forced_step_enable = 1;
                    g_st.allow_stand_on_poles_f = 1;
                    g_st.a_recent_ticks = 30;
                }

                g_st.force_swing_f = 1;
                g_st.self_swing_enable = 1;
                g_st.vanilla_beam_entry_enable = 0;
                g_st.swing_nso_enable = (g_cfg.swing_coords != 0) ? 1 : 0;
                g_st.allow_open_hang_eject_f = 0;
                const uint16_t passive_swing_min = (min_hold > 16u) ? min_hold : 16u;
                const bool fluid_apex_ready = stick_pushed && (raw_mag >= takeoff_min) &&
                                              (g_st.swing_hold_ticks >= passive_swing_min) &&
                                              (active_kind == SWING_NONE) &&
                                              (g_st.bar_pending_eject_kind == SWING_NONE) &&
                                              (cur_btn == BAR_BTN_NONE);
                // v5.94 (Pass 80): Bar-Swing pump cadence polish — wait >=16t (~266ms) before passive target release
                // and let 16..21t release at Anvil's natural forward apex (+0x066416A, instant_swingoff_f=0) so
                // 0x023E0C60 (GF#6024) never flashes for 16ms mid-StartSwing; >=22t enables instant fallback!
                // (Manual A quick-hop 2t, B/X/LB/RB holds/taps, and deliberate flicks remain 100% instant!)
                g_st.instant_swingoff_f = (fluid_apex_ready && g_st.swing_hold_ticks >= 22u) ? 1 : 0;
                g_st.swing_allow_release_f = fluid_apex_ready ? 1 : 0;
                g_st.swing_block_180_f = (preview_kind == SWING_HORSE_FLIP) ? 0 : 1;
                esi[0x18] = fluid_apex_ready ? 1 : 0;
            }
        }

        g_st.bind_capture[PAD_B] = esi[0x1B];
        g_st.b_prev_down = b_held ? 1 : 0;
        g_st.a_prev_down = a_held ? 1 : 0;
        g_st.x_prev_down = x_held ? 1 : 0;
        g_st.y_prev_down = y_held ? 1 : 0;
        g_st.lb_prev_down = lb_now ? 1 : 0;
        g_st.rb_prev_down = rb_now ? 1 : 0;
        g_st.prev_lb_x = (g_st.active_layer == LAYER_FLIP && x_held) ? 1 : 0;
        g_st.prev_lb_y = (g_st.active_layer == LAYER_FLIP && y_held) ? 1 : 0;
        g_st.prev_lb_b = (g_st.active_layer == LAYER_FLIP && b_held) ? 1 : 0;
        g_st.prev_rb_b = (g_st.active_layer == LAYER_VAULT && b_held) ? 1 : 0;
        g_st.prev_rb_y = (g_st.active_layer == LAYER_VAULT && y_held) ? 1 : 0;
        g_st.prev_rb_x = (g_st.active_layer == LAYER_VAULT && x_held) ? 1 : 0;
        g_st.parkour_lb_down_ticks = 0; g_st.parkour_lb_combo_used = 0;
        g_st.parkour_rb_down_ticks = 0; g_st.parkour_rb_combo_used = 0;
        g_st.lb_entered_face_mask = 0; g_st.rb_entered_face_mask = 0;
        g_st.lb_x_down_ticks = 0; g_st.lb_y_down_ticks = 0; g_st.lb_b_down_ticks = 0;
        g_st.rb_x_down_ticks = 0; g_st.rb_b_down_ticks = 0; g_st.rb_y_down_ticks = 0;
        g_st.prev_in_free_hang = 1;
        g_st.prev_wall_hang_f = 0;
        g_st.prev_on_wall_run_f = 0;
        ResetWallHangEjectState(false);
        g_st.prev_wall_eject_armed_f = 0;
        g_st.trick_btn_carried_in = 0;
        g_st.prev_high_profile = esi[0x24];
        return;
    }

    // Not in free-hang: clear swing charge once off bar and trim launch latch once detached into air
    if (g_st.prev_in_free_hang != 0 && g_st.swing_launch_latch > 6) {
        g_st.swing_launch_latch = 6;
    }
    g_st.prev_in_free_hang = 0;
    g_st.swing_mat_temp_rotated_f = 0u;  // Detached into air: commit rotated launch WorldMatrix (never un-rotate mid-flight!)
    g_st.swing_launch_dir_valid = 0u;
    g_st.swing_launch_dir_x = 0.0f;
    g_st.swing_launch_dir_y = 0.0f;
    ResetBarSwingTrackers();
    g_st.force_swing_f = 0;
    g_st.self_swing_enable = 0;
    g_st.swing_nso_enable = 0;
    if (g_st.swing_launch_latch > 0) {
        g_st.swing_allow_release_f = 1;
        g_st.swing_block_180_f = 1;
        if (g_st.swing_vault_latch != 0 && g_st.on_vault_f == 0) {
            g_st.vault_enable = 0;
            g_st.forced_hang_enable = 0;
            g_st.forced_step_enable = 0;
            g_st.freeform_enable = 0;
            g_st.dive_beam_enable = 0;
            g_st.dive_beam_far_enable = 0;
        } else if (g_st.swing_horse_flip_latch != 0) {
            g_st.swing_b_vault_f = 1;
            g_st.swing_self_flip_f = 1;
            g_st.swing_block_180_f = 0;
            g_st.allow_stand_on_poles_f = 1;
            g_st.vanilla_beam_entry_enable = 1;
        } else if (g_st.swing_freeform_latch != 0) {
            g_st.freeform_enable = 1;
            g_st.disable_ledge_grab_enable = 1;
        } else if (g_st.swing_force_grab_latch != 0) {
            g_st.forced_hang_enable = 1;
            g_st.dive_beam_enable = 1;
            g_st.dive_beam_far_enable = rt_held ? 1 : 0;
            g_st.vanilla_beam_entry_enable = 0;
            g_st.allow_stand_on_poles_f = 0;
            if (g_st.on_air_f != 0 && g_st.on_hang_f == 0 && g_st.dive_beam_f == 0) {
                g_st.wall_collision_catch_enable = 1;
            }
        } else if (g_st.swing_force_foot_latch != 0) {
            g_st.forced_step_enable = 1;
            g_st.vanilla_beam_entry_enable = 1;
            g_st.allow_stand_on_poles_f = 1;
            if (g_st.on_air_f != 0 && g_st.on_hang_f == 0 && g_st.last_win_is_grab_f == 0) {
                g_st.disable_ledge_grab_enable = 1;
            }
        }
    } else {
        g_st.swing_force_grab_latch = 0;
        g_st.swing_force_foot_latch = 0;
        g_st.swing_horse_flip_latch = 0;
        g_st.swing_horse_flip_perch_latch = 0;
        g_st.swing_freeform_latch = 0;
        g_st.swing_vault_latch = 0;
    }

    // -----------------------------------------------------------------------
    // v4.51f A2/A3: 360-DEG FLICK-AND-RELEASE WALL EJECT + PRE-GATE-3 CLIMB BYPASS
    //   - Smash 0 -> 1 as fast as you want and HOLD -> NEVER ejects, ALWAYS climbs!
    //   - Flick-and-Release (0 -> >=FlickPeakMin -> <=FlickRestMax within <=FlickMaxTicks=14) in ANY
    //     non-into-wall direction (rel >= 45 deg, into_wall_dot <= 0.7071) from ANY 360-deg camera angle ->
    //     arms Gate #3 (+0x16FEB3B/+0x17005B5) + Pre-Gate-3 climb bypass (#153..#158) with full peak vector!
    //   - Short 4-tick (~66ms) pre-release climb hold during an active off-wall flick pulse (full pulse when looking
    //     behind Ezio + pushing screen-UP) keeps Ezio idle on the ledge until release so HangController/0x133EB10
    //     never hijacks the flick into a shimmy or rooftop climb-up, while held smashes start climbing cleanly!
    // -----------------------------------------------------------------------
    [[maybe_unused]] float wall_flick_peak = 0.0f;
    [[maybe_unused]] uint16_t wall_flick_dur = 0;
    [[maybe_unused]] float wall_rel_deg = 90.0f;
    float wall_cam_dot = 1.0f;
    bool wall_off_dir_now = true;
    bool wall_back_cam_up_away = false;
    bool wall_flick_edge = false;
    // v5.96 (Pass 82): Wall-Jump Force-Foot Chain Tracker (committed wall-grab or wall-run first, max 3 -> 4th grabs!).
    if (on_wall_hang || on_wall_run_now) {
        g_st.wall_ff_committed_f = 1u;
    } else if (g_st.on_air_f != 0) {
        if (g_st.prev_on_air_f == 0 && g_st.wall_ff_promoted_pending_f != 0u) {
            g_st.wall_ff_promoted_pending_f = 0u;
            if (g_st.wall_ff_chain_count < 3u) ++g_st.wall_ff_chain_count;
        }
    } else if (g_st.on_ground_f != 0 || g_st.on_nso_f != 0 || in_free_hang || g_st.on_vault_f != 0) {
        g_st.wall_ff_committed_f = 0u;
        g_st.wall_ff_chain_count = 0u;
        g_st.wall_ff_promoted_pending_f = 0u;
    }

    if (on_wall_hang) {
        const uint16_t wall_guard_t = static_cast<uint16_t>(g_cfg.wall_catch_guard_ticks > 0 ? g_cfg.wall_catch_guard_ticks : 3);
        const float rest_max_w = (g_cfg.flick_rest_max > 0.05f && g_cfg.flick_rest_max < 0.50f)
                               ? g_cfg.flick_rest_max : 0.25f;
        if (g_st.prev_wall_hang_f == 0) {
            g_st.wall_hang_ticks = 0;
            g_st.wall_catch_stick_guard = stick_pushed ? 1 : 0;
            g_st.wall_flick_eject_ticks = 0;
            g_st.wall_flick_settle_hold_ticks = 0;
            g_st.wall_flick_mod_mask = 0;
            g_st.wall_flick_sx = 0.0f;
            g_st.wall_flick_sy = 0.0f;
            g_st.wall_flick_wx = 0.0f;
            g_st.wall_flick_wy = 0.0f;
            g_st.wall_flick_world_valid = 0;
            g_st.wall_pre_flick_defer_ticks = 0;
            g_st.manual_jump_pulse_ticks = 0;  // Cancel any residual ground A-tap pulse on wall catch
            g_st.swing_launch_latch = 0;
            SeedStickHistoryFromPrev();
            ResetWallPulseState(raw_mag <= rest_max_w);
            // v4.47/v4.54 Flip-to-Wall Catch 180 Snap-Off Fix (guarded by wall_trick_pending==0 so A1 Air-Rescue survives catch!):
            if (g_st.wall_trick_pending == 0 && (g_st.trick_takeoff_ticks > 0 || g_st.trick_intent_ticks > 0)) {
                g_st.trick_intent_ticks = 0;
                ClearTrickTakeoffState();
            }
            if (g_st.wall_trick_pending == 0 &&
                (g_st.trick_used_this_air != 0 ||
                 (g_st.arc_flip_host_alias != 0 &&
                  g_st.arc_flip_host_alias != 0x0121A149u &&
                  g_st.arc_flip_host_alias != 0x0121A151u))) {
                g_st.flip_wall_catch_guard_ticks = 4;
            }
        } else if (g_st.last_alias == 0x3BD05B01u) {
            // v6.14 (Pass 95C-4): Hookblade wall-run switches GND -> HANG_W ~330ms before reaching the wall top;
            // hold catch guard & keep wall pulse reset until arrival so pre-top stick motion never auto-ejects on tick 1 of 0x3BD06488!
            g_st.wall_hang_ticks = 0;
            g_st.wall_catch_stick_guard = stick_pushed ? 1 : 0;
            ResetWallPulseState(raw_mag <= rest_max_w);
        } else if (g_st.wall_hang_ticks < 0xFFFFu) {
            ++g_st.wall_hang_ticks;
        }
        const WallReleaseFlickEval w_rel = EvaluateWallFlickRelease(raw_sx, raw_sy, raw_mag, g_st.wall_flick_eject_ticks > 0);
        wall_flick_peak = w_rel.peak_mag;
        wall_flick_dur = w_rel.pulse_ticks;
        wall_rel_deg = w_rel.triggered ? w_rel.peak_rel_deg : w_rel.cur_rel_deg;
        wall_cam_dot = w_rel.triggered ? w_rel.peak_cam_dot : w_rel.cur_cam_dot;
        wall_off_dir_now = (!stick_pushed) || w_rel.cur_dir_ok;
        // v5.62 ([A-03]): Single-owner back-camera UP-away suppression (consistent across both pulses & holds!).
        wall_back_cam_up_away = IsWallBackCamUpAway(stick_pushed, w_rel.cur_cam_dot, raw_sy, w_rel.cur_into_dot);

        if (!stick_pushed || raw_mag <= rest_max_w || raw_mag < 0.55f) {
            g_st.wall_catch_stick_guard = 0;
            g_st.flip_wall_catch_guard_ticks = 0;
        } else if (g_st.wall_hang_ticks >= wall_guard_t) {
            g_st.wall_catch_stick_guard = 0;
        }

        // Cancel any stale latched eject buffer ONLY before 0x011FFC1A/B windup has committed:
        //   1) Actively pushing (>= 0.55) straight INTO the wall (climb-up override), OR
        //   2) Switching modifiers (B/X/A/Y) while stick is at rest!
        // v6.14 (Pass 95C-4): Once 0x011FFC1A/B windup is already playing, NEVER wipe the locked flick vector
        // mid-windup (tapping A/B during windup previously wiped wall_flick_sx/sy -> straight-back launch!).
        const bool wall_eject_winding_up = (g_st.last_alias == 0x011FFC1Au || g_st.last_alias == 0x011FFC1Bu);
        const uint8_t cur_wall_mod_mask = static_cast<uint8_t>((b_held ? 1u : 0u) | (x_held ? 2u : 0u) | (a_held ? 4u : 0u) | (y_held ? 8u : 0u));
        const bool cur_climb_override = (raw_mag >= 0.55f) && !w_rel.cur_dir_ok;
        if (!wall_eject_winding_up &&
            (cur_climb_override ||
             (raw_mag <= rest_max_w && g_st.wall_flick_eject_ticks > 0 && cur_wall_mod_mask != g_st.wall_flick_mod_mask))) {
            g_st.wall_flick_eject_ticks = 0;
            g_st.wall_flick_settle_hold_ticks = 0;
            g_st.wall_flick_mod_mask = 0;
            g_st.wall_flick_sx = 0.0f;
            g_st.wall_flick_sy = 0.0f;
            g_st.wall_flick_wx = 0.0f;
            g_st.wall_flick_wy = 0.0f;
            g_st.wall_flick_world_valid = 0;
        }

        // Arm wall eject STRICTLY on flick-and-release (NEVER on rising edge or while holding!)
        if (w_rel.triggered && g_st.wall_catch_stick_guard == 0 && g_st.flip_wall_catch_guard_ticks == 0) {
            wall_flick_edge = true;
            g_st.wall_flick_eject_ticks = 24;
            g_st.wall_flick_settle_hold_ticks = 0;
            g_st.wall_flick_mod_mask = cur_wall_mod_mask;
            g_st.wall_flick_sx = w_rel.peak_sx;
            g_st.wall_flick_sy = w_rel.peak_sy;
            float fwx = 0.0f, fwy = 0.0f;
            if (ComputeCameraStickToWorld(w_rel.peak_sx, w_rel.peak_sy, fwx, fwy)) {
                g_st.wall_flick_wx = fwx;
                g_st.wall_flick_wy = fwy;
                g_st.wall_flick_world_valid = 1u;
            } else {
                g_st.wall_flick_wx = 0.0f;
                g_st.wall_flick_wy = 0.0f;
                g_st.wall_flick_world_valid = 0u;
            }
            g_st.wall_pre_flick_defer_ticks = 0;
        } else if (g_st.wall_flick_eject_ticks == 0 && g_st.wall_pulse_active != 0 &&
                   g_st.wall_catch_stick_guard == 0 && g_st.flip_wall_catch_guard_ticks == 0 &&
                   IsWallEjectDirAllowed(w_rel.cur_into_dot)) {
            // v5.62 ([A-03]): Crisp anti-stutter climb deferral:
            //   - Ticks 1..2 (33ms): always hold ramp-up so sharp flicks don't trigger premature shimmy.
            //   - Ticks 3..5 (50..83ms): continue holding ONLY when the pulse actually hit flick peak (>= FlickPeakMin),
            //     so gentle slow analog wall shimmies (< 0.72) release cleanly at tick 3 instead of stuttering 83ms!
            //   - Spring-back release (< 0.70 after peak) & unified wall_back_cam_up_away stay smoothly suppressed.
            const float peak_min_w = (g_cfg.flick_peak_min > 0.30f) ? g_cfg.flick_peak_min : 0.72f;
            const bool sharp_flick_window = (g_st.wall_pulse_ticks <= 2u) ||
                                            (g_st.wall_pulse_ticks <= 5u && g_st.wall_pulse_peak_mag >= peak_min_w);
            const bool releasing_from_peak = (g_st.wall_pulse_peak_mag >= peak_min_w) &&
                                             (raw_mag < 0.70f) &&
                                             (raw_mag < g_st.wall_pulse_peak_mag - 0.12f);
            g_st.wall_pre_flick_defer_ticks = (sharp_flick_window || releasing_from_peak || wall_back_cam_up_away) ? 1u : 0u;
        } else {
            g_st.wall_pre_flick_defer_ticks = 0;
        }
    } else if (on_wall_run_now) {
        // v6.16 (Pass 95C-6): Quick off-wall Left-Stick flick during wall-run entry (0x00000044/0x01004122/0x00000045/0x0121847A)
        // interrupts immediately into directed WallRunEject (+0x162D613 -> +0x162C450) with world-locked direction,
        // without waiting for wall grab or requiring an A tap (plain forward RT+Stick stays 100% rebound-free!).
        g_st.wall_hang_ticks = 0;
        g_st.wall_catch_stick_guard = 0;
        g_st.wall_pre_flick_defer_ticks = 0;
        g_st.prev_wall_eject_stick = 0;
        ResetWallPulseState(false);
        if (g_st.wall_stick_hcnt == 0u) {
            SeedStickHistoryFromPrev();
        } else if (g_st.wall_flick_eject_ticks == 0 &&
                   g_st.last_alias != 0x3BD05B01u &&
                   g_st.b_drop_pulse_ticks == 0 &&
                   g_st.on_air_f == 0 &&
                   !b_held && !x_held && !rb_now && !lb_now) {
            const StickFlickEval wr_ev = EvaluateStickFlick3Signal(raw_sx, raw_sy, raw_mag, false, false, false);
            if (wr_ev.is_flick && IsWallEjectDirAllowed(wr_ev.into_wall_dot)) {
                g_st.wall_flick_eject_ticks = 14u;
                g_st.wall_flick_mod_mask = 0u;
                g_st.wall_flick_sx = raw_sx;
                g_st.wall_flick_sy = raw_sy;
                float fwx = 0.0f, fwy = 0.0f;
                if (ComputeCameraStickToWorld(raw_sx, raw_sy, fwx, fwy)) {
                    g_st.wall_flick_wx = fwx;
                    g_st.wall_flick_wy = fwy;
                    g_st.wall_flick_world_valid = 1u;
                } else {
                    g_st.wall_flick_wx = 0.0f;
                    g_st.wall_flick_wy = 0.0f;
                    g_st.wall_flick_world_valid = 0u;
                }
                g_st.auto_freerun_unlocked = 1;
                g_st.manual_jump_pulse_ticks = 12u;
                if (g_cfg.log_actions != 0) {
                    LogLine("[WALLRUN_FLICK_EJECT] peak=%.2f d3=%.2f imp=%.2f rev=%d rel=%.0f",
                            static_cast<double>(raw_mag), static_cast<double>(wr_ev.d3),
                            static_cast<double>(wr_ev.impulse), wr_ev.reversal ? 1 : 0,
                            static_cast<double>(wr_ev.rel_wall_deg));
                }
            }
        }
    } else {
        ResetWallHangEjectState(false);
        if (g_st.cal_guided_ticks == 0u) {
            g_st.wall_stick_hcnt = 0;
            g_st.wall_stick_hpos = 0;
        }
    }
    const bool wall_flick_active = on_wall_hang &&
                                   (g_st.wall_flick_eject_ticks > 0) &&
                                   (g_st.wall_catch_stick_guard == 0) &&
                                   (g_st.flip_wall_catch_guard_ticks == 0);
    const bool wallrun_flick_active = on_wall_run_now && !on_wall_hang &&
                                      (g_st.wall_flick_eject_ticks > 0);
    // v4.51g: NEVER inject synthetic JustPressed(0) (esi[0x08]=0, esi[0x18]=1) for passive RT wall stick!
    // RT already keeps HighProfile ([Human+0x2030]=1) + lt_single_step_climb_f=0 -> Gate #1 big on-wall steps/reach
    // stay 100% active without stamping [Human+0x2029]/[Human+0x202A] (which caused Climb-Leap jumps on RT re-press!).
    const bool wall_eject_stick = wall_flick_active;

    // -----------------------------------------------------------------------
    // LAYER 4 (FLIP), LAYER 5 (VAULT), AND LAYER 2 (PARKOUR) BUTTON DISPATCH
    // -----------------------------------------------------------------------
    // Clear trick chord release-carry bits as soon as each face button is lifted
    if (!x_held) g_st.trick_btn_carried_in &= static_cast<uint8_t>(~1u);
    if (!y_held) g_st.trick_btn_carried_in &= static_cast<uint8_t>(~2u);
    if (!b_held) g_st.trick_btn_carried_in &= static_cast<uint8_t>(~4u);
    const bool x_parkour_held = x_held && ((g_st.trick_btn_carried_in & 1u) == 0u);
    const bool b_parkour_held = b_held && ((g_st.trick_btn_carried_in & 4u) == 0u);
    const bool a_edge = a_held && (g_st.a_prev_down == 0);
    const bool b_edge = b_parkour_held && (g_st.b_prev_down == 0);

    // Cancel any residual ground manual-jump pulse immediately once Ezio becomes airborne
    if (g_st.manual_jump_pulse_ticks > 0 && g_st.on_air_f != 0) {
        g_st.manual_jump_pulse_ticks = 0;
    }

    // v4.54/v4.75/v4.85 Directional Wall-Hang Vault split:
    //   - Require EXPLICIT off-wall eject intent for HANG_EJECT (calibrated off-wall flick, OR active stick away
    //     while looking sideways/off-wall: wall_cam_dot <= 0.35).
    //   - Otherwise keep HANG_UP (zero false WALL_EJECT when facing the wall and tapping RB to vault onto the roof!).
    const bool wall_explicit_eject_intent =
        wall_flick_active ||
        (stick_pushed && wall_off_dir_now && wall_cam_dot <= 0.35f);
    const bool vault_wall_into_dir = on_wall_hang && !wall_explicit_eject_intent;

    // Clear Roam hang RB state when inside single-trigger parkour (RB is unconditionally muted above!)
    g_st.roam_hang_rb_ticks = 0;
    g_st.roam_hang_rb_wheel_active = 0;
    g_st.roam_hang_vault_latch = 0;
    g_st.roam_bar_vault_latch = 0;

    // v5.08 (Pure Design 2): Direct Ground/Roof-Lip & Air-Contact HumanVault Entry + Chain/Double-Kong Buffer
    //   - Ground / Wall-Hang: ArmNativeVault (close obstacle <=1.55m or roof lip -> direct SetState(7), ZERO air jump!)
    //   - Mid-Vault (on_vault_f != 0): buffers vault_chain_pending_ticks (Double-Kong on wide flat tops or carry to next air/ground!)
    //   - Mid-Air (on_air_f != 0 && on_vault_f == 0): ArmAirTimingVault (VaultAirTimingTicks ~45t -> +0x06D3CB0 direct HumanVault!)
    auto ArmAirTimingVault = [&](uint8_t variant, bool rt, const char* reason) {
        (void)reason;
        if (g_st.on_vault_f != 0) return;
        // During the 67ms VAULT_TR_ANIM lip-plant transition (hands ALREADY planted entering HumanVault!),
        // buffer a fresh RB / RB+X/B/Y tap straight into vault_chain_pending_ticks for Double-Kong/chain!
        if (in_vault_tr_over) {
            if (g_st.vault_jump_interrupt_f == 0 && g_st.vault_ji_breakout_fired_f == 0u) {
                g_st.vault_chain_pending_ticks = 45u;
                g_st.vault_chain_var = variant;
                g_st.vault_chain_rt = rt ? 1u : 0u;
                g_st.auto_freerun_unlocked = 1;
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_CHAIN_BUF] src=%s var=%u mode=%s ov=0",
                            reason ? reason : "tr_over_rb", static_cast<unsigned>(variant), rt ? "RT" : "LT");
                }
            }
            return;
        }
        const uint8_t air_win = cfg_air_win;
        if (g_st.on_vault_f == 0 && g_st.vault_approach_ticks == 0 &&
            g_st.arc_flip_host_alias == 0 && g_st.rt_vault_air_blend_alias == 0u) {
            g_st.vault_entry_anim_var = 0u;
            g_st.vault_mirror_locked_f = 0u;
        }
        g_st.v4_vault_variant = variant;
        g_st.v4_vault_entry_rt = rt ? 1u : 0u;
        g_st.v4_air_vault_timing_ticks = air_win;
        g_st.v4_native_vault_armed_ticks = 0u;
        g_st.v4_native_vault_active_ticks = 0u;
        g_st.auto_freerun_unlocked = 1;
        g_st.wall_catch_stick_guard = 0;
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_AIR_TIME] src=%s var=%u mode=%s win=%ut",
                    reason ? reason : "air_rb", static_cast<unsigned>(variant), rt ? "RT" : "LT",
                    static_cast<unsigned>(air_win));
        }
    };
    auto ArmNativeVault = [&](uint8_t variant, bool rt, const char* reason) {
        if (g_st.on_vault_f != 0) {
            if (g_st.vault_jump_interrupt_f != 0 || g_st.vault_ji_breakout_fired_f != 0u) return;
            g_st.vault_chain_pending_ticks = 45u;
            g_st.vault_chain_var = variant;
            g_st.vault_chain_rt = rt ? 1u : 0u;
            g_st.auto_freerun_unlocked = 1;
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_CHAIN_BUF] src=%s var=%u mode=%s ov=1",
                        reason ? reason : "vault_rb", static_cast<unsigned>(variant), rt ? "RT" : "LT");
            }
            return;
        }
        if (g_st.on_air_f != 0) {
            ArmAirTimingVault(variant, rt, reason);
            return;
        }
        if (g_st.roll_active > 0 && g_st.roll_age >= static_cast<uint16_t>(g_st.roll_body_ticks / 2u)) {
            CancelRollNow(g_st.pPlayerActionComp);
            if (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 && g_st.pPlayerActionComp != 0u) {
                SubmitGroundLocomotionExit(stick_pushed, true, false);
            }
        }
        if (g_st.on_vault_f == 0 && g_st.vault_approach_ticks == 0 &&
            g_st.arc_flip_host_alias == 0 && g_st.rt_vault_air_blend_alias == 0u) {
            g_st.vault_entry_anim_var = 0u;
            g_st.vault_mirror_locked_f = 0u;
        }
        g_st.v4_vault_variant = variant;
        g_st.v4_vault_entry_rt = rt ? 1u : 0u;
        g_st.v4_native_vault_armed_ticks = 45u;
        g_st.v4_air_vault_timing_ticks = 0u;
        g_st.v4_native_vault_active_ticks = 0u;
        if (on_wall_hang) {
            g_st.rb_hang_vault_swap_ticks = 45u;
        }
        g_st.auto_freerun_unlocked = 1;
        g_st.wall_catch_stick_guard = 0;
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_HUB_ARM] src=%s var=%u mode=%s wall=%d nso=%d",
                    reason ? reason : "rb", static_cast<unsigned>(variant), rt ? "RT" : "LT",
                    on_wall_hang ? 1 : 0, (g_st.on_nso_f != 0) ? 1 : 0);
        }
    };
    const uint16_t v_tap = static_cast<uint16_t>(g_cfg.vault_variant_tap_ticks > 0 ? g_cfg.vault_variant_tap_ticks : 18);
    // v4.82 Pass C: Anti-carry guards across HumanVault entry/exit transitions so carried-in Vault-1 holds or
    // Phase-2 held exit modifiers (Grab/180/Freeform) NEVER fire phantom chains on release, while fresh quick taps DO!
    if (just_entered_vault) {
        if (rb_now) {
            g_st.parkour_rb_combo_used = 1;
            if (x_held) { g_st.rb_x_down_ticks = v_tap; g_st.prev_rb_x = 1; }
            if (b_held) { g_st.rb_b_down_ticks = v_tap; g_st.prev_rb_b = 1; }
            if (y_held) { g_st.rb_y_down_ticks = v_tap; g_st.prev_rb_y = 1; }
        } else {
            if (x_held && g_st.prev_rb_x != 0) g_st.rb_x_down_ticks = v_tap;
            if (b_held && g_st.prev_rb_b != 0) g_st.rb_b_down_ticks = v_tap;
            if (y_held && g_st.prev_rb_y != 0) g_st.rb_y_down_ticks = v_tap;
        }
    } else if (just_exited_vault) {
        if (rb_now && (x_held || b_held || y_held || a_held)) g_st.parkour_rb_combo_used = 1;
        if (x_held && (rb_now || g_st.prev_rb_x != 0)) g_st.rb_x_down_ticks = v_tap;
        if (b_held && (rb_now || g_st.prev_rb_b != 0)) g_st.rb_b_down_ticks = v_tap;
        if (y_held && (rb_now || g_st.prev_rb_y != 0)) g_st.rb_y_down_ticks = v_tap;
        // v5.76: Seamless post-vault B hold (never swallowed by stale RB+B carry bit!)
        if (b_held && !rb_now) {
            g_st.trick_btn_carried_in &= static_cast<uint8_t>(~4u);
        }
    }

    // v5.06 (#10): Track face buttons ALREADY HELD when LB or RB is pressed!
    //   - Face button (X/A/B) held FIRST -> tap LB/RB: keeps Force-Foot/Force-Grab/Freeform modifier active
    //     and triggers a RANDOM Flip / RANDOM Vault on bumper release (NEVER hijacked as a variant chord!).
    //   - Bumper (LB/RB) held FIRST -> tap & release X/Y/B (< v_tap): plays the exact Flip/Vault variant!
    if (lb_now && g_st.lb_prev_down == 0) {
        g_st.lb_entered_face_mask = static_cast<uint8_t>(
            ((x_held && g_st.x_prev_down != 0) ? 1u : 0u) |
            ((y_held && g_st.y_prev_down != 0) ? 2u : 0u) |
            ((b_held && g_st.b_prev_down != 0) ? 4u : 0u) |
            ((a_held && g_st.a_prev_down != 0) ? 8u : 0u));
    }
    if (!lb_now) {
        g_st.lb_entered_face_mask = 0u;
    } else {
        if (!x_held) g_st.lb_entered_face_mask &= static_cast<uint8_t>(~1u);
        if (!y_held) g_st.lb_entered_face_mask &= static_cast<uint8_t>(~2u);
        if (!b_held) g_st.lb_entered_face_mask &= static_cast<uint8_t>(~4u);
        if (!a_held) g_st.lb_entered_face_mask &= static_cast<uint8_t>(~8u);
    }
    if (rb_now && g_st.rb_prev_down == 0) {
        g_st.rb_entered_face_mask = static_cast<uint8_t>(
            ((x_held && g_st.x_prev_down != 0) ? 1u : 0u) |
            ((y_held && g_st.y_prev_down != 0) ? 2u : 0u) |
            ((b_held && g_st.b_prev_down != 0) ? 4u : 0u) |
            ((a_held && g_st.a_prev_down != 0) ? 8u : 0u));
    }
    if (!rb_now) {
        g_st.rb_entered_face_mask = 0u;
    } else {
        if (!x_held) g_st.rb_entered_face_mask &= static_cast<uint8_t>(~1u);
        if (!y_held) g_st.rb_entered_face_mask &= static_cast<uint8_t>(~2u);
        if (!b_held) g_st.rb_entered_face_mask &= static_cast<uint8_t>(~4u);
        if (!a_held) g_st.rb_entered_face_mask &= static_cast<uint8_t>(~8u);
    }

    auto ApplyCarriedFaceModifiersDuringBumper = [&](uint8_t entered_mask) {
        const bool carry_b = ((entered_mask & 4u) != 0u) && b_parkour_held;
        const bool carry_x = ((entered_mask & 1u) != 0u) && x_parkour_held && !carry_b;
        const bool carry_a = ((entered_mask & 8u) != 0u) && a_held && !carry_b && !carry_x;
        if (carry_b) {
            if (g_st.b_down_ticks < 0xFFFFu) ++g_st.b_down_ticks;
            g_st.forced_hang_enable = 1;
            g_st.dive_beam_enable = 1;
            g_st.dive_beam_far_enable = rt_held ? 1 : 0;
            g_st.vanilla_beam_entry_enable = 0;
            g_st.allow_stand_on_poles_f = 0;
            g_st.b_recent_ticks = 30;
            if (g_st.on_air_f != 0 && g_st.on_hang_f == 0 && g_st.dive_beam_f == 0) {
                g_st.wall_collision_catch_enable = 1;
            }
        } else {
            g_st.b_down_ticks = 0;
        }
        if (carry_x) {
            g_st.freeform_enable = 1;
            g_st.disable_ledge_grab_enable = 1;
            g_st.allow_untargeted_edge_leap_f = 1;
            g_st.nso_open_edge_leap_f = 1;
        }
        if (carry_a) {
            if (g_st.a_down_ticks < 0xFFFFu) ++g_st.a_down_ticks;
            const uint16_t a_ff_hold_b = static_cast<uint16_t>(g_cfg.a_hold_force_foot_ticks > 0 ? g_cfg.a_hold_force_foot_ticks : 12);
            if (g_st.a_down_ticks >= a_ff_hold_b || g_st.on_air_f != 0) {
                g_st.forced_step_enable = 1;
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
                g_st.a_recent_ticks = 30;
            }
        } else {
            g_st.a_down_ticks = 0;
            g_st.a_hold_consumed = 0;
        }
    };

    if (g_st.active_layer == LAYER_FLIP) {
        // Layer 4: (LT|RT)+LB -> Hold LB + tap & release X=Flip1, Y=Flip2, B=Flip3 (< v_tap), A=Jump
        //          Tap LB alone (or while already holding A/B/X modifier!) -> Random Quick-Flip keeping modifier active!
        g_st.block_passive_breakfall_f = 1;
        esi[0x19] = 0;
        esi[0x1A] = 0;
        esi[0x1B] = 0;
        if (g_st.parkour_lb_down_ticks < 0xFFFFu) ++g_st.parkour_lb_down_ticks;
        g_st.parkour_rb_down_ticks = 0;
        g_st.parkour_rb_combo_used = 0;

        const bool lb_x_fresh = x_held && ((g_st.lb_entered_face_mask & 1u) == 0u);
        const bool lb_y_fresh = y_held && ((g_st.lb_entered_face_mask & 2u) == 0u);
        const bool lb_b_fresh = b_held && ((g_st.lb_entered_face_mask & 4u) == 0u);
        const bool lb_a_fresh = a_edge && ((g_st.lb_entered_face_mask & 8u) == 0u);
        if (lb_x_fresh || lb_y_fresh || lb_b_fresh || lb_a_fresh) {
            g_st.parkour_lb_combo_used = 1;
        }
        const uint16_t prev_lb_x_ticks = g_st.lb_x_down_ticks;
        const uint16_t prev_lb_y_ticks = g_st.lb_y_down_ticks;
        const uint16_t prev_lb_b_ticks = g_st.lb_b_down_ticks;
        if (lb_x_fresh) { if (g_st.lb_x_down_ticks < 0xFFFFu) ++g_st.lb_x_down_ticks; } else { g_st.lb_x_down_ticks = 0; }
        if (lb_y_fresh) { if (g_st.lb_y_down_ticks < 0xFFFFu) ++g_st.lb_y_down_ticks; } else { g_st.lb_y_down_ticks = 0; }
        if (lb_b_fresh) { if (g_st.lb_b_down_ticks < 0xFFFFu) ++g_st.lb_b_down_ticks; } else { g_st.lb_b_down_ticks = 0; }

        // Specific Flip X/Y/B triggers strictly ON RELEASE of a face button tapped AFTER LB was held (< v_tap)!
        if (!lb_x_fresh && g_st.prev_lb_x != 0 && prev_lb_x_ticks > 0 && prev_lb_x_ticks < v_tap) {
            g_st.auto_freerun_unlocked = 1;
            ArmTrickLaunch(TRICK_FLIP1, rt_held, stick_pushed, wall_hanging_now);
        } else if (!lb_y_fresh && g_st.prev_lb_y != 0 && prev_lb_y_ticks > 0 && prev_lb_y_ticks < v_tap) {
            g_st.auto_freerun_unlocked = 1;
            ArmTrickLaunch(TRICK_FLIP2, rt_held, stick_pushed, wall_hanging_now);
        } else if (!lb_b_fresh && g_st.prev_lb_b != 0 && prev_lb_b_ticks > 0 && prev_lb_b_ticks < v_tap) {
            g_st.auto_freerun_unlocked = 1;
            ArmTrickLaunch(TRICK_FLIP3, rt_held, stick_pushed, wall_hanging_now);
        } else if (lb_a_fresh) {
            if (g_st.roll_active > 0 && g_st.roll_age >= static_cast<uint16_t>(g_st.roll_body_ticks / 2u)) {
                CancelRollNow(g_st.pPlayerActionComp);
                if (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 && g_st.pPlayerActionComp != 0u) {
                    SubmitGroundLocomotionExit(stick_pushed, true, false);
                }
            }
            g_st.wall_catch_stick_guard = 0;
            g_st.auto_freerun_unlocked = 1;
            g_st.manual_jump_pulse_ticks = on_wall_hang ? 18 : 6;
        }
        g_st.prev_lb_x = lb_x_fresh ? 1 : 0;
        g_st.prev_lb_y = lb_y_fresh ? 1 : 0;
        g_st.prev_lb_b = lb_b_fresh ? 1 : 0;
        g_st.prev_rb_b = 0; g_st.prev_rb_y = 0; g_st.prev_rb_x = 0;
        g_st.rb_x_down_ticks = 0; g_st.rb_b_down_ticks = 0; g_st.rb_y_down_ticks = 0;
        g_st.air_rb_fresh_f = 0u;
        ApplyCarriedFaceModifiersDuringBumper(g_st.lb_entered_face_mask);
        g_st.landing_open_leap_guard_ticks = 0;
        g_st.air_carried_a_no_open_f = 0;
        g_st.wall_entry_grab_ticks = 0;
    } else if (g_st.active_layer == LAYER_VAULT) {
        // Layer 5 (v5.06 Design 2): Native Direct Vault Hub
        //   - Tap RB alone (OR while already holding A/B/X!) -> Random variant (0) while keeping held modifier active!
        //   - Hold RB first + Tap & Release X / B / Y (< v_tap) -> Variant 1 (X) / 2 (B) / 3 (Y)!
        //   - Hold RB + fresh A press outside vault -> clean Jump!
        g_st.block_passive_breakfall_f = 1;
        esi[0x19] = 0;
        esi[0x1A] = 0;
        esi[0x1B] = 0;
        if (g_st.parkour_rb_down_ticks < 0xFFFFu) ++g_st.parkour_rb_down_ticks;
        g_st.parkour_lb_down_ticks = 0;
        g_st.parkour_lb_combo_used = 0;

        const bool rb_x_fresh = x_held && ((g_st.rb_entered_face_mask & 1u) == 0u);
        const bool rb_y_fresh = y_held && ((g_st.rb_entered_face_mask & 2u) == 0u);
        const bool rb_b_fresh = b_held && ((g_st.rb_entered_face_mask & 4u) == 0u);
        const bool rb_a_fresh = a_edge && ((g_st.rb_entered_face_mask & 8u) == 0u);
        if (rb_x_fresh || rb_b_fresh || rb_y_fresh || rb_a_fresh) {
            g_st.parkour_rb_combo_used = 1;
        }

        if (g_st.on_vault_f != 0) {
            g_st.air_rb_fresh_f = 0u;
            const uint16_t prev_rb_x_ticks = g_st.rb_x_down_ticks;
            const uint16_t prev_rb_b_ticks = g_st.rb_b_down_ticks;
            const uint16_t prev_rb_y_ticks = g_st.rb_y_down_ticks;

            if (rb_x_fresh) { if (g_st.rb_x_down_ticks < 0xFFFFu) ++g_st.rb_x_down_ticks; } else { g_st.rb_x_down_ticks = 0; }
            if (rb_b_fresh) { if (g_st.rb_b_down_ticks < 0xFFFFu) ++g_st.rb_b_down_ticks; } else { g_st.rb_b_down_ticks = 0; }
            if (rb_y_fresh) { if (g_st.rb_y_down_ticks < 0xFFFFu) ++g_st.rb_y_down_ticks; } else { g_st.rb_y_down_ticks = 0; }

            if (!rb_x_fresh && g_st.prev_rb_x != 0 && prev_rb_x_ticks > 0 && prev_rb_x_ticks < v_tap) {
                ArmNativeVault(1u, rt_held, "vault_rb_x_chain");
            } else if (!rb_b_fresh && g_st.prev_rb_b != 0 && prev_rb_b_ticks > 0 && prev_rb_b_ticks < v_tap) {
                ArmNativeVault(2u, rt_held, "vault_rb_b_chain");
            } else if (!rb_y_fresh && g_st.prev_rb_y != 0 && prev_rb_y_ticks > 0 && prev_rb_y_ticks < v_tap) {
                ArmNativeVault(3u, rt_held, "vault_rb_y_chain");
            }
            g_st.prev_rb_b = rb_b_fresh ? 1 : 0;
            g_st.prev_rb_y = rb_y_fresh ? 1 : 0;
            g_st.prev_rb_x = rb_x_fresh ? 1 : 0;
        } else {
            const uint16_t prev_rb_x_ticks = g_st.rb_x_down_ticks;
            const uint16_t prev_rb_b_ticks = g_st.rb_b_down_ticks;
            const uint16_t prev_rb_y_ticks = g_st.rb_y_down_ticks;

            if (rb_x_fresh) { if (g_st.rb_x_down_ticks < 0xFFFFu) ++g_st.rb_x_down_ticks; } else { g_st.rb_x_down_ticks = 0; }
            if (rb_b_fresh) { if (g_st.rb_b_down_ticks < 0xFFFFu) ++g_st.rb_b_down_ticks; } else { g_st.rb_b_down_ticks = 0; }
            if (rb_y_fresh) { if (g_st.rb_y_down_ticks < 0xFFFFu) ++g_st.rb_y_down_ticks; } else { g_st.rb_y_down_ticks = 0; }

            if (!rb_x_fresh && g_st.prev_rb_x != 0 && prev_rb_x_ticks > 0 && prev_rb_x_ticks < v_tap) {
                ArmNativeVault(1u, rt_held, "rb_x_tap");
            } else if (!rb_b_fresh && g_st.prev_rb_b != 0 && prev_rb_b_ticks > 0 && prev_rb_b_ticks < v_tap) {
                ArmNativeVault(2u, rt_held, "rb_b_tap");
            } else if (!rb_y_fresh && g_st.prev_rb_y != 0 && prev_rb_y_ticks > 0 && prev_rb_y_ticks < v_tap) {
                ArmNativeVault(3u, rt_held, "rb_y_tap");
            }
            if (rb_a_fresh) {
                if (g_st.roll_active > 0 && g_st.roll_age >= static_cast<uint16_t>(g_st.roll_body_ticks / 2u)) {
                    CancelRollNow(g_st.pPlayerActionComp);
                    if (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 && g_st.pPlayerActionComp != 0u) {
                        SubmitGroundLocomotionExit(stick_pushed, true, false);
                    }
                }
                g_st.v4_native_vault_armed_ticks = 0u;
                g_st.v4_air_vault_timing_ticks = 0u;
                g_st.air_rb_fresh_f = 0u;
                g_st.vault_chain_pending_ticks = 0u;
                g_st.wall_catch_stick_guard = 0;
                g_st.auto_freerun_unlocked = 1;
                g_st.manual_jump_pulse_ticks = on_wall_hang ? 18u : 6u;
            } else if (on_wall_hang &&
                       (wall_flick_edge || (wall_flick_active && g_st.v4_native_vault_armed_ticks == 0))) {
                const uint8_t wf_var = (rb_x_fresh && g_st.rb_x_down_ticks < v_tap) ? 1u
                                     : ((rb_b_fresh && g_st.rb_b_down_ticks < v_tap) ? 2u
                                     : ((rb_y_fresh && g_st.rb_y_down_ticks < v_tap) ? 3u : g_st.v4_vault_variant));
                if (wf_var != 0u) {
                    ArmNativeVault(wf_var, rt_held, "rb_wall_flick");
                }
            }

            if (g_st.on_air_f != 0 && (!a_held || (g_st.rb_entered_face_mask & 8u) != 0u)) {
                const bool fresh_rb_air = (g_st.rb_prev_down == 0);
                const bool fresh_face_air = (rb_x_fresh && g_st.prev_rb_x == 0) ||
                                            (rb_b_fresh && g_st.prev_rb_b == 0) ||
                                            (rb_y_fresh && g_st.prev_rb_y == 0);
                if (fresh_rb_air || fresh_face_air) {
                    g_st.air_rb_fresh_f = 1u;
                }
            } else {
                g_st.air_rb_fresh_f = 0u;
            }

            g_st.prev_rb_b = rb_b_fresh ? 1 : 0;
            g_st.prev_rb_y = rb_y_fresh ? 1 : 0;
            g_st.prev_rb_x = rb_x_fresh ? 1 : 0;
        }
        g_st.prev_lb_x = 0; g_st.prev_lb_y = 0; g_st.prev_lb_b = 0;
        g_st.lb_x_down_ticks = 0; g_st.lb_y_down_ticks = 0; g_st.lb_b_down_ticks = 0;
        ApplyCarriedFaceModifiersDuringBumper(g_st.rb_entered_face_mask);
        g_st.landing_open_leap_guard_ticks = 0;
        g_st.air_carried_a_no_open_f = 0;
        g_st.wall_entry_grab_ticks = 0;
    } else {
        // Layer 2: Core Single-Trigger Parkour (LT Close / RT Far+Up)
        // v5.06: Only face buttons tapped AFTER LB/RB went down (prev_lb_* / prev_rb_*) trigger specific variants;
        // face buttons already held before LB/RB tapped NEVER poison trick_btn_carried_in and fall cleanly into
        // bare LB/RB tap -> Random Flip / Random Vault while keeping Force-Foot / Force-Grab / Freeform active!
        const uint16_t qt_thresh = static_cast<uint16_t>(g_cfg.quick_trick_tap_ticks > 0 ? g_cfg.quick_trick_tap_ticks : 14);
        if (g_st.prev_lb_x != 0) {
            if (x_held) g_st.trick_btn_carried_in |= 1u;
            if (g_st.lb_x_down_ticks > 0 && g_st.lb_x_down_ticks < v_tap) {
                g_st.auto_freerun_unlocked = 1;
                ArmTrickLaunch(TRICK_FLIP1, rt_held, stick_pushed, wall_hanging_now);
            }
        } else if (g_st.prev_lb_y != 0) {
            if (y_held) g_st.trick_btn_carried_in |= 2u;
            if (g_st.lb_y_down_ticks > 0 && g_st.lb_y_down_ticks < v_tap) {
                g_st.auto_freerun_unlocked = 1;
                ArmTrickLaunch(TRICK_FLIP2, rt_held, stick_pushed, wall_hanging_now);
            }
        } else if (g_st.prev_lb_b != 0) {
            if (b_held) g_st.trick_btn_carried_in |= 4u;
            if (g_st.lb_b_down_ticks > 0 && g_st.lb_b_down_ticks < v_tap) {
                g_st.auto_freerun_unlocked = 1;
                ArmTrickLaunch(TRICK_FLIP3, rt_held, stick_pushed, wall_hanging_now);
            }
        } else if (g_st.prev_rb_x != 0) {
            if (x_held) g_st.trick_btn_carried_in |= 1u;
            if (g_st.rb_x_down_ticks > 0 && g_st.rb_x_down_ticks < v_tap) {
                ArmNativeVault(1u, rt_held, "rb_x_chord_rel");
            }
        } else if (g_st.prev_rb_b != 0) {
            if (b_held) g_st.trick_btn_carried_in |= 4u;
            if (g_st.rb_b_down_ticks > 0 && g_st.rb_b_down_ticks < v_tap) {
                ArmNativeVault(2u, rt_held, "rb_b_chord_rel");
            }
        } else if (g_st.prev_rb_y != 0) {
            if (y_held) g_st.trick_btn_carried_in |= 2u;
            if (g_st.rb_y_down_ticks > 0 && g_st.rb_y_down_ticks < v_tap) {
                ArmNativeVault(3u, rt_held, "rb_y_chord_rel");
            }
        } else if (!lb_now && g_st.lb_prev_down != 0 && !rb_now &&
            g_st.parkour_lb_combo_used == 0 && g_st.parkour_lb_down_ticks > 0 && g_st.parkour_lb_down_ticks < qt_thresh) {
            g_st.auto_freerun_unlocked = 1;
            ArmTrickLaunch(PickRandomBarTrick(), rt_held, stick_pushed, wall_hanging_now);
        } else if (!rb_now && g_st.rb_prev_down != 0 && !lb_now &&
                   g_st.parkour_rb_combo_used == 0 && g_st.parkour_rb_down_ticks > 0 && g_st.parkour_rb_down_ticks < qt_thresh) {
            ArmNativeVault(0u, rt_held, "rb_tap");
        }
        g_st.parkour_lb_down_ticks = 0;
        g_st.parkour_lb_combo_used = 0;
        g_st.parkour_rb_down_ticks = 0;
        g_st.parkour_rb_combo_used = 0;
        g_st.lb_x_down_ticks = 0;
        g_st.lb_y_down_ticks = 0;
        g_st.lb_b_down_ticks = 0;
        g_st.rb_x_down_ticks = 0;
        g_st.rb_b_down_ticks = 0;
        g_st.rb_y_down_ticks = 0;
        g_st.air_rb_fresh_f = 0u;
        g_st.prev_lb_x = 0; g_st.prev_lb_y = 0; g_st.prev_lb_b = 0;
        g_st.prev_rb_b = 0; g_st.prev_rb_y = 0; g_st.prev_rb_x = 0;
        const bool b_eff_held = b_parkour_held && ((g_st.trick_btn_carried_in & 4u) == 0u);
        const bool x_eff_held = x_parkour_held && ((g_st.trick_btn_carried_in & 1u) == 0u);

        // Once attached to a wall (or airborne), trip straight out of wall-entry back to stick climbing / ejects & unlock auto-freerun!
        if (hanging_any_now) {
            g_st.wall_entry_grab_ticks = 0;
            g_st.auto_freerun_unlocked = 1;
        } else if (g_st.on_air_f != 0) {
            g_st.auto_freerun_unlocked = 1;
        }

        // v4.10: While holding LT or RT, B is 100% Force-Grab (hold, Tick-1 active) / Mid-Air Grasp (short tap release)
        //        and NEVER triggers Drop! (Release LT/RT + press B in Layer 0 Roam for clean vanilla Drop.)
        const uint16_t b_hold_thresh = static_cast<uint16_t>(g_cfg.b_hold_force_grab_ticks > 0 ? g_cfg.b_hold_force_grab_ticks : 11);
        g_st.b_tap_gap = 0;
        g_st.b_drop_pulse_ticks = 0;
        if (b_edge) {
            g_st.landing_open_leap_guard_ticks = 0;
            g_st.b_down_ticks = 0;
            g_st.b_grasp_pulse_ticks = 0;  // Never flash raw B breakfall while holding Force-Grab!
            g_st.b_air_tap_grab_f = 0;
            if (g_st.on_air_f != 0) {
                g_st.vault_to_fall_f = 0;  // Fresh mid-air B press overrides vault-drop no-grab guard!
            }
        }
        if (b_eff_held) {
            if (g_st.b_down_ticks < 0xFFFFu) ++g_st.b_down_ticks;
            g_st.auto_freerun_unlocked = 1;
            g_st.wall_entry_grab_ticks = 0;
            g_st.forced_step_enable = 0;
            g_st.disable_ledge_grab_enable = 0;
            g_st.swing_force_foot_latch = 0;
            g_st.b_to_a_skip_ticks = 0;
            // v4.15 Asymmetric A -> B flip: Drop foot landing & immediately catch THAT SAME OBJECT!
            // Keep dive_beam_f=0 on A->B flip (zero 0.20s takeoff grace delay!) while preserving
            // genuine B-takeoff dive_beam_f dives when a_recent_ticks == 0.
            if (g_st.a_recent_ticks > 0) {
                g_st.a_recent_ticks = 0;
                g_st.dive_beam_f = 0;
                if (g_st.last_win_valid != 0 && (g_st.tick_counter - g_st.last_win_tick) <= 120u) {
                    g_st.a_to_b_obj_pos = g_st.last_win_pos;
                    g_st.a_to_b_same_obj_ticks = 30;
                }
                if (g_cfg.log_actions != 0) {
                    LogLine("[MOD_FLIP] A->B catch-same-obj (air=%d same=%u)",
                            g_st.on_air_f ? 1 : 0, static_cast<unsigned>(g_st.a_to_b_same_obj_ticks));
                }
            }
            g_st.b_recent_ticks = 30;
            if (a_held) g_st.a_hold_consumed = 1;
            g_st.forced_hang_enable = 1;
            g_st.auto_bar_perch_ticks = 0;
            g_st.vanilla_beam_entry_enable = 0;
            g_st.allow_stand_on_poles_f = 0;
            g_st.dive_beam_enable = 1;
            g_st.dive_beam_far_enable = rt_held ? 1 : 0;
            g_st.y_breakfall_armed = 0;
            g_st.b_grasp_pulse_ticks = 0;
            g_st.b_air_tap_grab_f = 0;
            if ((g_st.on_air_f != 0 || (g_st.live_arc_active != 0 && g_st.live_arc_launch_grace_ticks > 0)) &&
                g_st.on_hang_f == 0 && g_st.dive_beam_f == 0) {
                // v5.22/v5.23: NEVER set un-timed forced_ledge_grab_enable=1 on mid-air B hold (it bypassed #17's 0.20s
                // takeoff grace timer & snapped Ezio onto takeoff/intermediate obstacles!). Enable 0.20s-grace-guarded
                // wall_collision_catch_enable on open leaps/freefall, past Stage-1 descent, OR active midair_dive_active,
                // and arm smooth Stage-2 mid-air 0x0121A149 dive transfer only on real air gaps (h>=1.80m or dz<=-1.20m)
                // while keeping esi[0x1B]=0 & block_passive_breakfall_f=1 -> ZERO Hookblade 0x4C237C80 takeover!
                const bool real_dive_gap = (g_st.live_arc_active != 0) &&
                                           (g_st.live_arc_ab_horiz >= 1.80f || g_st.live_arc_ab_dz <= -1.20f);
                if (g_st.on_air_f != 0) {
                    // v5.95 (Pass 81): Unlock mid-air B wall/ledge catch cleanly past ACR's 0.20s takeoff grace
                    // (or immediately on open leaps, active dive transfer, or A->B save) instead of locking out
                    // catches across the entire first half of Stage 2 (#17 also enforces [esi+0x150] 0.20s timer!).
                    const bool open_or_freefall = (g_st.live_arc_active == 0) || (g_st.live_arc_is_open != 0);
                    const bool past_takeoff_grace = (g_st.live_arc_active != 0) && (g_st.live_arc_elapsed >= 0.20f);
                    if (open_or_freefall || past_takeoff_grace || g_st.midair_dive_active != 0 ||
                        g_st.a_to_b_same_obj_ticks > 0) {
                        g_st.wall_collision_catch_enable = 1;
                    }
                }
                if (g_st.midair_dive_used_this_air == 0 && g_st.on_vault_f == 0 &&
                    g_st.arc_flip_host_alias == 0 && real_dive_gap) {
                    g_st.midair_dive_req_ticks = 12;
                }
            }
            // Holding B on LT/RT stays 100% pure Force Dive-Grab + instant physical catch (100% drop-proof,
            // NEVER auto-jumps on ground, NEVER overrides Force Dive-Grab with Hookblade breakfall!).
            esi[0x1B] = 0;
            g_st.block_passive_breakfall_f = 1;
            if (g_st.b_down_ticks == 1 && g_cfg.log_actions != 0) {
                LogLine("[PARKOUR] Force-Grab ON (mode=%s air=%d hang=%d)",
                        rt_held ? "RT" : "LT", g_st.on_air_f ? 1 : 0, g_st.on_hang_f ? 1 : 0);
            }
        } else {
            // v5.10/v5.14: Quick-tap B release (< b_hold_thresh) while holding LT/RT:
            //   - Mid-air (on_air_f != 0 && on_vault_f == 0): arms BGraspPulseTicks (20t) + b_air_tap_grab_f=1
            //     so quick-tapping B mid-air grabs nearby bars/ledges/ziplines without overriding B-hold Force Dive-Grab.
            //     (Mid-vault B inside on_vault_f==1 is owned solely by native +0x0681590 180-deg Vault-to-Hang!)
            //   - Ground / NSO (on_air_f == 0 && on_vault_f == 0): keeps b_air_tap_grab_f=0 (target-locked Force-Grab leap!).
            const uint8_t b_grasp_ticks = static_cast<uint8_t>(g_cfg.b_grasp_pulse_ticks > 0 ? g_cfg.b_grasp_pulse_ticks : 20);
            if (g_st.b_prev_down != 0 && g_st.b_down_ticks > 0 && g_st.b_down_ticks < b_hold_thresh &&
                !x_eff_held && g_st.on_vault_f == 0 && g_st.roll_active == 0) {
                if (g_st.on_air_f != 0 && g_st.on_hang_f == 0) {
                    g_st.b_grasp_pulse_ticks = b_grasp_ticks;
                    g_st.b_air_tap_grab_f = 1;
                    g_st.vault_to_fall_f = 0;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[PARKOUR] B short tap (air) -> Grab pulse (%u ticks)",
                                static_cast<unsigned>(g_st.b_grasp_pulse_ticks));
                    }
                } else if (g_st.on_air_f == 0 && !hanging_any_now && !on_wall_run_now &&
                           g_st.manual_jump_pulse_ticks == 0 &&
                           g_st.v4_native_vault_armed_ticks == 0 && g_st.trick_intent_ticks == 0) {
                    g_st.auto_freerun_unlocked = 1;
                    g_st.b_grasp_pulse_ticks = b_grasp_ticks;
                    g_st.b_air_tap_grab_f = 0;
                    // v5.95 (Pass 81): Crisp 6-tick ground B tap pulse (matches A tap; kills 233ms 14t NO_TARGET
                    // alternating press/release movement lock while keeping full 20t mid-air catch window if launched!).
                    g_st.manual_jump_pulse_ticks = 6;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[PARKOUR] B short tap (ground) -> Force-Grab leap (mode=%s pulse=%ut catch=%ut)",
                                rt_held ? "RT" : "LT",
                                static_cast<unsigned>(g_st.manual_jump_pulse_ticks),
                                static_cast<unsigned>(g_st.b_grasp_pulse_ticks));
                    }
                }
            }
            g_st.b_down_ticks = 0;
            // Cancel any remaining catch/leap pulse once Ezio catches a ledge/bar or settles on ground (preserve across on_vault_f->air!).
            if (g_st.on_hang_f != 0 || (g_st.on_air_f == 0 && g_st.on_vault_f == 0 && g_st.manual_jump_pulse_ticks == 0)) {
                g_st.b_grasp_pulse_ticks = 0;
                g_st.b_air_tap_grab_f = 0;
            }
            if (g_st.b_grasp_pulse_ticks > 0) {
                if (g_st.on_air_f != 0 && g_st.on_hang_f == 0 && g_st.on_vault_f == 0) {
                    if (g_st.dive_beam_f == 0) {
                        g_st.wall_collision_catch_enable = 1;
                        if (g_st.b_air_tap_grab_f != 0) {
                            g_st.forced_hang_enable = 1;
                            g_st.auto_bar_perch_ticks = 0;
                            g_st.vanilla_beam_entry_enable = 0;
                            g_st.allow_stand_on_poles_f = 0;
                            g_st.dive_beam_enable = 1;
                            g_st.dive_beam_far_enable = rt_held ? 1 : 0;
                            g_st.forced_ledge_grab_enable = 1;
                            // v5.15: Keep mid-air LT/RT quick B tap strictly on Frame-0 physical ledge/bar catch
                            // (esi[0x1B]=0, block_passive_breakfall_f=1 -> ZERO Hookblade 0x4C237C80 takeover under LT/RT;
                            // bare B alone in Layer 0 Roam keeps Hookblade + Zipline!).
                            g_st.block_passive_breakfall_f = 1;
                            esi[0x1B] = 0;
                        } else {
                            esi[0x1B] = 0;
                            g_st.block_passive_breakfall_f = 1;
                        }
                    } else {
                        esi[0x1B] = 0;
                        g_st.block_passive_breakfall_f = 1;
                    }
                } else if (g_st.on_air_f == 0 && g_st.on_vault_f == 0 && !hanging_any_now && !on_wall_run_now && g_st.manual_jump_pulse_ticks > 0) {
                    g_st.forced_hang_enable = 1;
                    g_st.auto_bar_perch_ticks = 0;
                    g_st.vanilla_beam_entry_enable = 0;
                    g_st.allow_stand_on_poles_f = 0;
                    g_st.dive_beam_enable = 1;
                    g_st.dive_beam_far_enable = rt_held ? 1 : 0;
                    esi[0x1B] = 0;
                    g_st.block_passive_breakfall_f = 1;
                } else {
                    esi[0x1B] = 0;
                    g_st.block_passive_breakfall_f = 1;
                }
            } else {
                esi[0x1B] = 0;
                // Bare LT or RT without quick-tap B stays free of passive breakfall flailing.
                g_st.block_passive_breakfall_f = 1;
            }
        }

        // v4.46: Y is freed back to 100% vanilla Secondary Tool in Parkour (still Horse Flip on bars / Flip2 / Vault3)!
        // Speed-gated Roll moved to L3 Tap (LT Jog -> Slow/Compact Roll, RT Sprint -> Fast/Long Roll; Roam Walk -> Crouch)!
        g_st.y_breakfall_armed = 0;
        if (l3_tap_edge && stick_pushed && g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 &&
            g_st.on_nso_f == 0 && g_st.on_vault_f == 0 && g_st.roll_active == 0) {
            FireRollNow(rt_held, true);
        }

        // A -> Short Tap (release < AHoldForceFootTicks) = Manual Jump Override + Immediate Wall-Entry Grab
        //      (LT=lower ledge, RT=higher ledge);
        //      Hold (>= AHoldForceFootTicks, or Tick-1 in mid-air) = Straight to Force-Foot with ZERO Jump & ZERO Wall-Climb!
        //      (When X Freeform is held, Force-Foot is disabled so A fires the Freeform half-step leap immediately on press.)
        // v6.19 (Pass 96M): Entering wall-run with A already held/tapped early from ground approach MUST NOT
        // fire a 180-deg back-eject! Flush stale ground A/wall-entry state and consume carried A holds on entry;
        // only a FRESH A press (a_edge) or fresh stick flick AFTER already wall-running interrupts into WallRunEject!
        if (on_wall_run_now && g_st.prev_on_wall_run_f == 0u) {
            g_st.manual_jump_pulse_ticks = 0;
            g_st.wall_entry_grab_ticks = 0;
            g_st.wall_entry_active_f = 0;
            g_st.a_jump_buffer_ticks = 0;
            if (a_held && !a_edge) {
                g_st.a_hold_consumed = 1;
            }
        }
        const uint16_t a_ff_hold = static_cast<uint16_t>(g_cfg.a_hold_force_foot_ticks > 0 ? g_cfg.a_hold_force_foot_ticks : 12);
        if (a_edge) {
            if (g_st.on_air_f == 0) {
                g_st.landing_open_leap_guard_ticks = 0;
                g_st.air_carried_a_no_open_f = 0;
                g_st.shuffle_runout_phase = 0u;
                g_st.shuffle_runout_ticks = 0u;
                g_st.vault_crouch_shuffle_handoff_ticks = 0u;
                g_st.vault_crouch_shuffle_style = 0u;
            }
            g_st.a_down_ticks = 0;
            // v5.88 (Pass 74): Do NOT consume mid-air A-edge immediately! Only vault/JI consumes A-edge;
            // short mid-air/landing A-taps (<a_ff_hold) buffer into a_jump_buffer_ticks for Frame-0 jump chaining!
            g_st.a_hold_consumed = (g_st.on_vault_f != 0 || g_st.vault_jump_interrupt_f != 0) ? 1 : 0;
            // v5.96 (Pass 82): Instant early eject from a Wall-Hang grab on Frame-0 A press with committed off-wall stick (>=0.55)!
            // Clears wall_catch_stick_guard / flip_wall_catch_guard_ticks immediately instead of waiting for catch settle
            // or A release (while keeping neutral-stick / light-shimmy A hold calm for Force-Foot priming!).
            if (on_wall_hang && raw_mag >= 0.55f && wall_off_dir_now && g_st.b_drop_pulse_ticks == 0 && g_st.on_air_f == 0) {
                g_st.wall_catch_stick_guard = 0;
                g_st.flip_wall_catch_guard_ticks = 0;
                g_st.a_hold_consumed = 1;
                g_st.auto_freerun_unlocked = 1;
                g_st.manual_jump_pulse_ticks = 18;
            } else if ((x_eff_held || g_st.forced_hang_enable != 0) && g_st.b_drop_pulse_ticks == 0 && g_st.on_air_f == 0) {
                g_st.a_hold_consumed = 1;
                g_st.auto_freerun_unlocked = 1;
                g_st.manual_jump_pulse_ticks = on_wall_hang ? 18 : 6;
            }
        }
        if (a_held) {
            if (g_st.a_down_ticks < 0xFFFFu) ++g_st.a_down_ticks;
            // v4.15 / v5.95 (Pass 81): Gate on !b_held (NOT forced_hang_enable==0) so switching B->A immediately
            // cancels swing_force_grab_latch + stale dive_beam_f, while requiring deliberate mid-air hold (>=4t)
            // or explicit B->A flip / trick intent before entering Force-Foot in mid-air so quick 1..3t pre-landing
            // A jump-chain taps NEVER slam disable_ledge_grab_enable=1 or hijack mid-air state!
            const bool from_b_flip_peek = (g_st.b_recent_ticks > 0 || g_st.dive_beam_f != 0 ||
                                           g_st.swing_force_grab_latch != 0 || g_st.forced_hang_enable != 0);
            const bool enter_force_foot = !x_eff_held && !b_eff_held && g_st.b_drop_pulse_ticks == 0 &&
                                          ((g_st.a_down_ticks >= a_ff_hold) ||
                                           (g_st.trick_intent_ticks > 0) ||
                                           (g_st.on_air_f == 0 && g_st.air_carried_a_no_open_f != 0u && g_st.wall_entry_grab_ticks == 0) ||
                                           (on_wall_hang && wall_flick_active) ||
                                           (g_st.on_air_f != 0 && g_st.wall_entry_grab_ticks == 0 &&
                                            (g_st.a_down_ticks >= 4u || from_b_flip_peek)));
            if (enter_force_foot) {
                const bool from_b_flip = (g_st.b_recent_ticks > 0 || g_st.dive_beam_f != 0 ||
                                          g_st.swing_force_grab_latch != 0 || g_st.forced_hang_enable != 0);
                // Immediately flush all Force-Grab / dive_beam latches so #127 NEVER deadlocks foot landing!
                g_st.dive_beam_f = 0;
                g_st.forced_hang_enable = 0;
                g_st.dive_beam_enable = 0;
                g_st.dive_beam_far_enable = 0;
                g_st.wall_collision_catch_enable = 0;
                if (g_st.b_grasp_pulse_ticks > 0 && g_st.on_air_f == 0) {
                    g_st.manual_jump_pulse_ticks = 0;
                }
                g_st.b_grasp_pulse_ticks = 0;
                g_st.b_air_tap_grab_f = 0;
                g_st.forced_ledge_grab_enable = 0;
                esi[0x1B] = 0;
                g_st.block_passive_breakfall_f = 1;
                g_st.swing_force_grab_latch = 0;
                g_st.a_to_b_same_obj_ticks = 0;
                g_st.a_recent_ticks = 30;
                if (from_b_flip) {
                    g_st.b_recent_ticks = 0;
                    g_st.b_to_a_skip_ticks = 30;
                    if (g_st.last_win_valid != 0 && (g_st.tick_counter - g_st.last_win_tick) <= 120u) {
                        g_st.b_to_a_skip_pos = g_st.last_win_pos;
                    }
                    if (g_cfg.log_actions != 0) {
                        LogLine("[MOD_FLIP] B->A skip-pt1 (air=%d valid=%u)",
                                g_st.on_air_f ? 1 : 0, static_cast<unsigned>(g_st.last_win_valid));
                    }
                }
                g_st.auto_freerun_unlocked = 1;
                // v5.88: Mid-air A hold stays Force-Foot on Tick 1, but only marks consumed at >=a_ff_hold
                // (or trick/grounded) so releasing a quick pre-landing tap (<a_ff_hold) buffers next jump!
                if (g_st.on_air_f == 0 || g_st.a_down_ticks >= a_ff_hold || g_st.trick_intent_ticks > 0) {
                    g_st.a_hold_consumed = 1;
                    g_st.a_jump_buffer_ticks = 0;
                }
                g_st.wall_entry_grab_ticks = 0;  // Holding A goes straight into Force-Foot (no jump, no wall-entry!)
                g_st.forced_step_enable = 1;
                g_st.auto_bar_grab_ticks = 0;
                g_st.vanilla_beam_entry_enable = 1;
                g_st.allow_stand_on_poles_f = 1;
                // Only suppress ledge grabs mid-air when targeting feet OR explicitly skipping Point 1 (B->A);
                // if A Force-Foot gracefully fell back to a grab OR already hit the 3-wall-jump cap (4th must grab!), never kill that grab!
                if (g_st.on_air_f != 0 && g_st.on_hang_f == 0 &&
                    g_st.wall_ff_chain_count < 3u &&
                    (g_st.last_win_is_grab_f == 0 || g_st.b_to_a_skip_ticks > 0)) {
                    g_st.disable_ledge_grab_enable = 1;
                }
                if ((g_st.a_down_ticks == a_ff_hold || (on_wall_hang && wall_flick_active && g_st.a_down_ticks == 1)) &&
                    g_cfg.log_actions != 0) {
                    LogLine("[PARKOUR] A hold -> Force-Foot ON (mode=%s air=%d hang=%d)",
                            rt_held ? "RT" : "LT", g_st.on_air_f ? 1 : 0, g_st.on_hang_f ? 1 : 0);
                }
            } else if (g_cfg.auto_jump == 0 && !x_eff_held && !b_eff_held &&
                       g_st.b_drop_pulse_ticks == 0 && g_st.on_air_f == 0 && !hanging_any_now && !on_wall_run_now &&
                       g_st.a_hold_consumed == 0 && g_st.a_down_ticks < a_ff_hold) {
                // v4.49 AutoJump=0: Instant Frame-0 contextual A press!
                // On a_down_ticks==1 emits JustPressed(0) -> stamps [Human+0x202A]=1 and unlocks full LT/RT
                // targeting (expanded RT Block 1 4.20m multi-cand, Roof-Edge Block 2 9.0m, & NSO), while keeping
                // block_edge_prime_loop_f=1 so holding A into Force-Foot on open ground never prematurely hops!
                g_st.a_press_jump_f = 1;
            } else if (on_wall_run_now && (g_st.prev_on_wall_run_f != 0u || a_edge) &&
                       !x_eff_held && !b_eff_held &&
                       g_st.b_drop_pulse_ticks == 0 && g_st.a_hold_consumed == 0 &&
                       g_st.a_down_ticks >= 1 && g_st.a_down_ticks < a_ff_hold) {
                // v6.15 (Pass 95C-5): Fresh Frame-0 A press ANYWHERE during wall-run entry (0x00000044/0x01004122/0x00000045/0x0121847A)
                // interrupts immediately into directed WallRunEject (+0x162D613 -> +0x162C450) without waiting for a wall grab!
                // (Ground-entry A press already stamped a_hold_consumed=1 on 0x00000044, and passive RT+Stick never auto-rebounds.)
                g_st.a_press_jump_f = 1;
            }
        } else {
            // Short unconsumed A tap release (< AHoldForceFootTicks):
            //   - v5.88 (Pass 74): Mid-air / landing (on_air_f!=0) short A-tap arms 14t (~233ms) a_jump_buffer_ticks
            //     so jump-to-jump chains launch Frame-0 on touchdown without waiting for landing settle!
            //     If A was carried from pure mid-air flight onto exact touchdown (just_landed_any && !on_landing_clip),
            //     treat it as a Force-Foot touchdown release (zero accidental bounce jump!).
            //   - Ground / NSO / Wall: immediate paired launch (5 on AutoJump=0 where a_press_jump_f already stamped Press,
            //     6 on AutoJump=1 for fresh Press->Release pair!).
            const bool on_landing_clip =
                (g_st.last_alias == 0x6D200160u || g_st.last_alias == 0x6D200161u ||
                 g_st.last_alias == 0x6D200162u || g_st.last_alias == 0x6D200163u ||
                 g_st.last_alias == 0x6E9C754Au || g_st.last_alias == 0x6E9C754Cu ||
                 g_st.last_alias == 0x6E9C7557u ||
                 g_st.last_alias == 0x0D9971FBu || g_st.last_alias == 0x0D9971FCu ||
                 g_st.last_alias == 0x0D9971F9u);
            if (g_st.a_prev_down != 0 && g_st.a_hold_consumed == 0 &&
                g_st.a_down_ticks > 0 && g_st.a_down_ticks < a_ff_hold &&
                !x_eff_held && g_st.forced_hang_enable == 0 && g_st.b_drop_pulse_ticks == 0 &&
                g_st.on_vault_f == 0 &&
                g_st.vault_jump_interrupt_f == 0 && g_st.vault_ji_breakout_fired_f == 0u) {
                if (g_st.on_air_f != 0 && !hanging_any_now) {
                    g_st.a_jump_buffer_ticks = 14u;
                    if (g_cfg.log_actions != 0) {
                        LogLine("[PARKOUR] A tap (air/land) -> Jump chain buffered (14t, mode=%s)",
                                rt_held ? "RT" : "LT");
                    }
                } else if (g_st.on_air_f == 0 && (!just_landed_any || on_landing_clip)) {
                    g_st.auto_freerun_unlocked = 1;
                    g_st.landing_open_leap_guard_ticks = 0;
                    g_st.air_carried_a_no_open_f = 0;
                    g_st.shuffle_runout_phase = 0u;
                    g_st.shuffle_runout_ticks = 0u;
                    g_st.vault_crouch_shuffle_handoff_ticks = 0u;
                    g_st.vault_crouch_shuffle_style = 0u;
                    const uint8_t we_ticks = static_cast<uint8_t>(g_cfg.wall_entry_grab_ticks > 0 ? g_cfg.wall_entry_grab_ticks : 22);
                    const bool moving_ground_now = stick_pushed && (g_st.on_ground_f != 0) &&
                                                   !hanging_any_now && !on_wall_run_now && (g_st.on_nso_f == 0);
                    const bool nso_tap_now = (g_st.on_nso_f != 0) && !hanging_any_now && !on_wall_run_now;
                    const uint8_t ground_tap_ticks =
                        (g_cfg.auto_jump == 0 && !just_landed_any && (moving_ground_now || nso_tap_now)) ? 5 : 6;
                    g_st.manual_jump_pulse_ticks = on_wall_hang ? 18 : (on_wall_run_now ? 12 : ground_tap_ticks);
                    if (!hanging_any_now && g_cfg.gate_wall_climb_to_a_tap != 0) {
                        g_st.wall_entry_grab_ticks = we_ticks;
                    }
                    if (g_cfg.log_actions != 0) {
                        LogLine("[PARKOUR] A tap -> Manual Jump (mode=%s moving=%d nso=%d)",
                                rt_held ? "RT" : "LT", moving_ground_now ? 1 : 0, nso_tap_now ? 1 : 0);
                    }
                }
            }
            g_st.a_down_ticks = 0;
            g_st.a_hold_consumed = 0;
        }
        // v5.88 (Pass 74): Consume buffered pre-landing A-tap on the very first grounded/NSO tick (ZERO landing settle!)
        if (g_st.a_jump_buffer_ticks > 0u && g_st.on_air_f == 0 && !hanging_any_now && !on_wall_run_now &&
            g_st.on_vault_f == 0 && g_st.roll_active == 0 && !x_eff_held && g_st.forced_hang_enable == 0 &&
            g_st.b_drop_pulse_ticks == 0 && (g_st.on_ground_f != 0 || g_st.on_nso_f != 0)) {
            g_st.a_jump_buffer_ticks = 0u;
            g_st.auto_freerun_unlocked = 1;
            g_st.landing_open_leap_guard_ticks = 0;
            g_st.air_carried_a_no_open_f = 0;
            g_st.shuffle_runout_phase = 0u;
            g_st.shuffle_runout_ticks = 0u;
            g_st.vault_crouch_shuffle_handoff_ticks = 0u;
            g_st.vault_crouch_shuffle_style = 0u;
            g_st.manual_jump_pulse_ticks = 6u;
            if (g_cfg.log_actions != 0) {
                LogLine("[PARKOUR] A buffered tap -> Instant Jump Chain (mode=%s nso=%d)",
                        rt_held ? "RT" : "LT", g_st.on_nso_f ? 1 : 0);
            }
        }

        // Opt-in GateWallClimbToATap=1 ground wall-climb window (v5.76/v6.19: ZERO forced mid-air catch or wall-run 180!)
        if (g_st.wall_entry_grab_ticks > 0) {
            if (hanging_any_now || on_wall_run_now || x_eff_held || g_st.forced_step_enable != 0 ||
                g_st.forced_hang_enable != 0 || g_st.b_drop_pulse_ticks > 0 || g_cfg.gate_wall_climb_to_a_tap == 0) {
                g_st.wall_entry_grab_ticks = 0;
            } else {
                g_st.wall_entry_active_f = 1;
            }
        }

        // X Held -> CT #05 Forced Freeform: interrupts wall entry & drops ALL grabs and assisted landings
        // (precision half-step leap / freeform landing only if physically reachable!)
        if (x_eff_held) {
            g_st.landing_open_leap_guard_ticks = 0;
            g_st.air_carried_a_no_open_f = 0;
            g_st.freeform_enable = 1;
            g_st.auto_bar_grab_ticks = 0;
            g_st.auto_bar_perch_ticks = 0;
            g_st.wall_entry_grab_ticks = 0;
            g_st.wall_entry_active_f = 0;
            g_st.forced_hang_enable = 0;
            g_st.forced_step_enable = 0;
            g_st.dive_beam_enable = 0;
            g_st.dive_beam_far_enable = 0;
            g_st.swing_force_grab_latch = 0;
            g_st.b_down_ticks = 0;
            if (g_st.b_grasp_pulse_ticks > 0 && g_st.on_air_f == 0) {
                g_st.manual_jump_pulse_ticks = 0;
            }
            g_st.b_grasp_pulse_ticks = 0;
            g_st.b_air_tap_grab_f = 0;
            g_st.forced_ledge_grab_enable = 0;
            g_st.wall_collision_catch_enable = 0;
            g_st.disable_ledge_grab_enable = 1;
            g_st.block_passive_breakfall_f = 1;
            esi[0x1B] = 0;  // v4.52b: X Freeform unconditionally overrides B Force-Grab/Hookblade/collide-grab!
            g_st.midair_dive_req_ticks = 0;
        }
    }

    // -----------------------------------------------------------------------
    // v4.55 Pass A: NATIVE 2-PHASE 0x02 PASSOVER HUB (Phase 1 Entry vs Phase 2 Exits)
    //   Phase 2 (on_vault_f == 1 || v4_native_vault_active_ticks > 0):
    //     Routes ALL 6 live held exit contexts + Camera/Open-Space Smart Exit regardless of whether RB stays held!
    //   Phase 1 (v4_native_vault_armed_ticks > 0 && on_vault_f == 0 && non-air):
    //     Arms vault_enable=1 while suppressing Phase-2 exit modifiers so Obj 1 ALWAYS commits as 0x02 Vault first!
    // -----------------------------------------------------------------------
    if (g_st.on_vault_f != 0 ||
        (g_st.v4_native_vault_active_ticks > 0 && g_st.on_air_f == 0 && g_st.v4_air_vault_timing_ticks == 0 && g_st.v4_native_vault_armed_ticks == 0)) {
        g_st.vault_enable = 0;
        g_st.auto_freerun_unlocked = 1;
        g_st.wall_collision_catch_enable = 0;
        g_st.wall_entry_grab_ticks = 0;
        g_st.wall_entry_active_f = 0;
        g_st.forced_hang_enable = 0;
        g_st.dive_beam_enable = 0;
        g_st.dive_beam_far_enable = 0;
        g_st.forced_step_enable = 0;
        g_st.freeform_enable = 0;
        g_st.disable_ledge_grab_enable = 0;
        g_st.force_outer_hang_180_f = 0;
        g_st.vault_inner_ledge_enable = 0;
        g_st.vault_landing_far_enable = 0;
        g_st.vault_landing_low_enable = 0;

        // v5.32 (Design 2): Mid-vault modifiers — full clip follow-through & hangs ONLY (mid-vault perch retired!):
        //   - Manual Jump Intercept (A or X at halfway+): REAL jump across (X = Freeform open jump, A = targeted/open jump)
        //   - Tap or Hold B (LT, RT, Chase, or Roam!) / Stick-Release Zone 1 (0-25%) or Zone 3 (51-75%): native +0x0681590 Vault-to-Hang
        //   - Hold RB + B + RT (vault chain chord): Force-Grab primed for opposite obstacle
        //   - Default: full vault clip follow-through onto top/floor behind obstacle or off roof lip!
        const bool b_hub_held = b_held && ((g_st.trick_btn_carried_in & 4u) == 0u) &&
                                (!rb_now || ((g_st.rb_entered_face_mask & 4u) != 0u) || g_st.rb_b_down_ticks >= v_tap);
        if (g_st.vault_jump_interrupt_f != 0 || g_st.vault_ji_breakout_fired_f != 0u) {
            // v6.12 (Pass 95C-2): Preserve LT vs RT identity during VAULT_LT_PROBE / VAULT_RT_CARRY!
            // Previously `|| (g_st.vault_rt_carry_f != 0u)` forced vault_landing_far_enable=1 on every LT probe,
            // flipping 0xFF fallback into mode=RT and preventing VAULT_LT_AUTO_HANG from firing!
            const bool ji_rt = (g_st.vault_rt_carry_f != 0u)
                                   ? (g_st.v4_vault_entry_rt != 0u)
                                   : (rt_held || (!lt_held && g_st.v4_vault_entry_rt != 0));
            g_st.vault_landing_far_enable = ji_rt ? 1 : 0;
            g_st.vault_landing_low_enable = (!ji_rt) ? 1 : 0;
            if (x_held && !a_held && !rb_now) {
                g_st.freeform_enable = 1;
                g_st.disable_ledge_grab_enable = 1;
            } else if (b_hub_held && g_st.vault_rt_carry_f != 0u) {
                // v5.28: Holding B during RT Vault Carry prioritizes Point-C grab (bar/ledge/wall)!
                g_st.forced_hang_enable = 1;
                g_st.dive_beam_enable = 1;
                g_st.dive_beam_far_enable = 1;
                g_st.vanilla_beam_entry_enable = 0;
                g_st.allow_stand_on_poles_f = 0;
            } else {
                g_st.allow_stand_on_poles_f = 1;
                g_st.vanilla_beam_entry_enable = 1;
            }
        } else if (g_st.vault_hang_180_latch_f != 0u || (b_hub_held && !rt_held) ||
                   g_st.vault_release_zone == 3u) {
            // v5.10 / v5.36 ([A-25]): Native Far-Side 180-deg Vault-to-Hang (+0x0681590): explicit B or Zone-3 (51-75%)!
            g_st.force_outer_hang_180_f = 1;
            g_st.vault_inner_ledge_enable = 1;
            g_st.vault_anim_hold_ticks = 0;
        } else if (b_hub_held && rt_held) {
            // RB+B+RT chord -> Force-Grab primed for opposite obstacle
            g_st.forced_hang_enable = 1;
            g_st.dive_beam_enable = 1;
            g_st.dive_beam_far_enable = 1;
            g_st.vault_landing_far_enable = 1;
            g_st.vanilla_beam_entry_enable = 0;
            g_st.allow_stand_on_poles_f = 0;
        } else {
            // Continue through full vault clip onto top/floor behind obstacle or off roof lip (walk/run / natural gravity fall)
            g_st.allow_stand_on_poles_f = 1;
            g_st.vanilla_beam_entry_enable = 1;
        }
    } else if (g_st.v4_native_vault_armed_ticks > 0 && g_st.on_vault_f == 0 && g_st.on_air_f == 0) {
        // Phase 1 Entry: commit close obstacle (<=1.55m) or roof lip via Direct Ground HumanVault (ZERO air jump!).
        // Keep carried-in face modifiers (Force-Foot A / Force-Grab B / Freeform X) untouched when user held face first!
        g_st.vault_enable = 1;
        if (!b_parkour_held) {
            g_st.forced_hang_enable = 0;
            g_st.dive_beam_enable = 0;
            g_st.dive_beam_far_enable = 0;
        }
        if (!a_held) {
            g_st.forced_step_enable = 0;
        }
        if (!x_parkour_held) {
            g_st.freeform_enable = 0;
        }
        if (!b_parkour_held) {
            g_st.allow_stand_on_poles_f = 1;
            g_st.vanilla_beam_entry_enable = 1;
        }
        g_st.force_outer_hang_180_f = 0;
        g_st.vault_inner_ledge_enable = 0;
    }

    // v4.63/v5.09: Passive auto-grab gate ONLY blocks auto-grab when B is neither held nor mid-tap grab pulse!
    // Holding B post-vault stays pure Force Dive-Grab + collide-catch (esi[0x1B]=0, block_passive_breakfall_f=1),
    // while quick-tapping B (b_air_tap_grab_f==1) survives vault_grab_gated & unlocks active bar/obstacle grab!
    const bool b_hold_ok = b_held;
    const bool b_tap_grab_ok = (g_st.b_grasp_pulse_ticks > 0 && g_st.b_air_tap_grab_f != 0);
    const bool manual_b_grab = (b_hold_ok || b_tap_grab_ok) && !x_held && !rb_now && !lb_now;
    const bool vault_grab_gated = (g_st.vault_grab_gate_ticks > 0 ||
                                   g_st.v4_native_vault_armed_ticks > 0 ||
                                   g_st.on_vault_f != 0) &&
                                  (g_st.force_outer_hang_180_f == 0) &&
                                  (g_st.vault_rt_carry_f == 0u) &&
                                  !manual_b_grab;
    if (vault_grab_gated) {
        g_st.wall_collision_catch_enable = 0;
        if ((!b_hold_ok && !b_tap_grab_ok) || x_held) {
            g_st.forced_ledge_grab_enable = 0;
            g_st.b_grasp_pulse_ticks = 0;
            g_st.b_air_tap_grab_f = 0;
            esi[0x1B] = 0;
            g_st.block_passive_breakfall_f = 1;
        }
        if (g_st.forced_hang_enable == 0 && ((!b_hold_ok && !b_tap_grab_ok) || x_held)) {
            g_st.disable_ledge_grab_enable = 1;
        }
    }
    if (manual_b_grab && (g_st.on_vault_f != 0 || g_st.vault_grab_gate_ticks > 0 || g_st.vault_to_fall_f != 0)) {
        g_st.disable_ledge_grab_enable = 0;
        if (g_st.on_air_f != 0 && g_st.on_vault_f == 0) {
            g_st.forced_hang_enable = 1;
            g_st.dive_beam_enable = 1;
            g_st.dive_beam_far_enable = rt_held ? 1 : 0;
            g_st.vanilla_beam_entry_enable = 0;
            g_st.allow_stand_on_poles_f = 0;
            if (g_st.dive_beam_f == 0) {
                // v5.22: Only deliberate quick-tap B release (b_tap_grab_ok) bypasses 0.20s grace to grab the vaulted obstacle;
                // holding B post-vault uses 0.20s-grace-guarded wall_collision_catch_enable so it never snaps back onto the vaulted lip!
                if (b_tap_grab_ok) g_st.forced_ledge_grab_enable = 1;
                g_st.wall_collision_catch_enable = 1;
            }
            // v5.15: Both B hold and quick B tap under LT/RT stay on Frame-0 physical catch (ZERO Hookblade 0x4C237C80!).
            g_st.block_passive_breakfall_f = 1;
            esi[0x1B] = 0;
        } else {
            g_st.block_passive_breakfall_f = 1;
            esi[0x1B] = 0;
        }
    }
    // v4.60/v4.95: Dropping out of a vault (vault_to_fall_f==1) NEVER auto-grabs any ledge — manual B hold/tap only!
    if (g_st.vault_to_fall_f != 0 && g_st.on_air_f != 0 && !b_held &&
        g_st.forced_hang_enable == 0 && g_st.b_grasp_pulse_ticks == 0) {
        g_st.disable_ledge_grab_enable = 1;
        g_st.block_passive_breakfall_f = 1;
    }

    // -----------------------------------------------------------------------
    // SHARED LEGS / AUTO-FREERUN TIMER GATE & WALL-CLIMB GATE
    //   1) Initial on-foot squeeze of LT/RT is gated for AutoFreerunGateTicks (~5.0s):
    //      smooth RT Sprint / LT Jog with zero impulsive jump or leap-loop.
    //      Tapping A (or B/LB/RB) IMMEDIATELY overrides the timer and continues Auto-Freerun!
    //   2) Once Auto-Freerun is unlocked: steps, low boxes, beams, and roof-hops run automatically
    //      on LT/RT + stick, while vertical wall-climb initiation is gated to (LT|RT)+A tap
    //      (GateWallClimbToATap=1). Once ON the wall, it trips straight back to stick ejects/climbing!
    // -----------------------------------------------------------------------
    const bool trick_driving = (g_st.trick_takeoff_ticks > 0 && g_st.trick_used_this_air == 0 && g_st.roll_active == 0) ||
                               (hanging_any_now && g_st.wall_eject_hold_ticks > 0 && g_st.trick_used_this_air == 0);
    const bool native_vault_driving = (g_st.vault_enable != 0 && g_st.on_vault_f == 0 && g_st.roll_active == 0);
    const bool vault_hub_active = (g_st.on_vault_f != 0);
    const bool is_vault_driving = native_vault_driving;
    const bool flip_driving = trick_driving && IsFlipTrick(g_st.v4_selected_trick);
    const bool stick_for_cmd = on_wall_hang ? wall_eject_stick : stick_pushed;
    const bool on_ground_parkour = (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && !hanging_any_now && !on_wall_run_now);
    const bool on_nso_parkour = (g_st.on_nso_f != 0 && g_st.on_air_f == 0 && !hanging_any_now);
    const bool manual_wallrun_eject_now = on_wall_run_now &&
                                          (g_st.a_press_jump_f != 0 || g_st.manual_jump_pulse_ticks > 0 || wallrun_flick_active);
    g_st.wallrun_eject_skip_grab_f = (manual_wallrun_eject_now && (wallrun_flick_active || !stick_pushed || g_st.stick_fwd_dot <= 0.7071f)) ? 1u : 0u;
    const bool manual_parkour_cmd = (g_st.manual_jump_pulse_ticks > 0) ||
                                    (g_st.a_press_jump_f != 0) ||
                                    wallrun_flick_active ||
                                    (g_st.wall_entry_active_f != 0) ||
                                    native_vault_driving ||
                                    vault_hub_active ||
                                    (!on_wall_run_now && g_st.forced_step_enable != 0 && stick_for_cmd) ||
                                    (!on_wall_run_now && g_st.forced_hang_enable != 0 && stick_for_cmd);
    const bool passive_auto_jump_off = (g_cfg.auto_jump == 0) &&
                                       (on_ground_parkour || on_nso_parkour) &&
                                       !trick_driving && !manual_parkour_cmd &&
                                       (g_st.freeform_enable == 0) && (g_st.swing_launch_latch == 0);

    const bool af_active_now = hanging_any_now || g_st.on_nso_f != 0 || g_st.on_air_f != 0 ||
                               trick_driving || manual_parkour_cmd || g_st.swing_launch_latch > 0;
    if (g_cfg.auto_freerun_gate_ticks <= 0 || af_active_now) {
        g_st.auto_freerun_unlocked = 1;
        g_st.auto_freerun_idle_ticks = 0;
    } else if (g_st.auto_freerun_unlocked == 0) {
        g_st.auto_freerun_idle_ticks = 0;
        if (stick_pushed) {
            if (g_st.auto_freerun_gate_ticks < 0xFFFFu) ++g_st.auto_freerun_gate_ticks;
            if (g_st.auto_freerun_gate_ticks >= static_cast<uint16_t>(g_cfg.auto_freerun_gate_ticks)) {
                g_st.auto_freerun_unlocked = 1;
                if (g_cfg.log_actions != 0) {
                    LogLine("[PARKOUR] Auto-Freerun initial gate UNLOCKED (%u ticks)",
                            static_cast<unsigned>(g_st.auto_freerun_gate_ticks));
                }
            }
        } else {
            g_st.auto_freerun_gate_ticks = 0;
        }
    } else if (!stick_pushed && g_st.on_ground_f != 0) {
        // v4.32 Timer 2: stopped dead on ground (stick neutral) counts down AutoFreerunIdleDecayTicks (~2.0s)
        if (g_cfg.auto_freerun_idle_decay_ticks > 0) {
            if (g_st.auto_freerun_idle_ticks < 0xFFFFu) ++g_st.auto_freerun_idle_ticks;
            if (g_st.auto_freerun_idle_ticks >= static_cast<uint16_t>(g_cfg.auto_freerun_idle_decay_ticks)) {
                g_st.auto_freerun_unlocked = 0;
                g_st.auto_freerun_gate_ticks = 0;
                g_st.auto_freerun_idle_ticks = 0;
                if (g_cfg.log_actions != 0) {
                    LogLine("[PARKOUR] Auto-Freerun idle grace expired (%d ticks)",
                            g_cfg.auto_freerun_idle_decay_ticks);
                }
            }
        }
    } else {
        g_st.auto_freerun_idle_ticks = 0;
    }

    const bool initial_gate_closed = (g_st.auto_freerun_unlocked == 0) &&
                                     (g_st.b_drop_pulse_ticks == 0) && (g_st.b_drop_hold_f == 0);
    // v4.16: Single-subsystem HumanGround::Update edge-prime fix:
    //   - allow_untargeted_edge_leap_f == 1: RT sprint (!B Force-Grab), (LT|RT)+X Freeform (+stick),
    //     explicit A tap (manual_jump_pulse_ticks > 0), or active Flip/Vault (trick_driving) ->
    //     bypass EnterEdgeStop stumble (#129) & Action 0x5B auto-hang (#130), and fire ACR's real
    //     untargeted open edge leap (vt+0x1C @ +0x15DAEA3 via #132) at sheer drops!
    //   - allow_untargeted_edge_leap_f == 0: LT, LT+A, LT+B, RT+B -> skip vt+0x1C cleanly (#132 -> +0x15DAEFD)
    //     and stay safely planted / auto-drop-to-hang via Action 0x5B (while valid targets vt+0x18 still launch!).
    //   - block_edge_prime_loop_f == 1: any passive on-ground parkour hold (NOT explicit A tap or trick_driving) ->
    //     block Action 0x3F EnterJumpImpulsion crouch-prime (#133 @ +0x15DB9C5 -> +0x15DBA0E), killing BOTH the
    //     200ms [ebp-0x13] edge bob loop AND the 0.18..0.35 light-stick standing jump-prime trap across all primers!
    // v4.34: Force-Grab ((LT|RT)+B) is strictly target-locking (NO blind untargeted open-air edge leaps!
    // Use (LT|RT)+X Freeform to block targets for open-air jumps -> mid-air B catch on abnormal geometry).
    // v4.47 Haybale Flip Targeting: prioritize ACR's native vt+0x5C 0x0800 World Haystack Scanner when Flip is armed!
    // v6.18: Only prioritize 0x0800 haystacks over normal parkour targets when LB Flip is armed
    // AND camera is pitched DOWN toward the haystack (live_cam_band == 0)! Normal parkour & level/upward flips
    // NEVER get hijacked into a haystack!
    g_st.flip_haybale_priority_f = (g_st.trick_intent_ticks > 0 && g_st.trick_used_this_air == 0 &&
                                    g_st.trick_cooldown_ticks == 0 && IsFlipTrick(g_st.v4_selected_trick) &&
                                    g_st.freeform_enable == 0 && g_st.v4_vanilla_target_f == 0 &&
                                    g_st.live_cam_band == CAM_BAND_DOWN) ? 1 : 0;
    // v4.48/v4.49: When AutoJump=0 (default), passive RT Sprint / LT Jog NEVER auto-mounts or auto-jumps;
    // explicit A press/tap/Force-Foot unlocks full LT/RT contextual targeting & edge leaps with ANY stick (>= 0.16).
    // When AutoJump=1, passive RT edge leaps require deliberate stick commitment (>= AutoFreerunEdgeStickMin=0.85).
    const float af_edge_min = (g_cfg.auto_freerun_edge_stick_min > g_cfg.stick_deadzone) ? g_cfg.auto_freerun_edge_stick_min : 0.25f;
    const bool edge_commit_stick = (raw_mag >= af_edge_min);
    const bool post_land_no_open = (g_st.landing_open_leap_guard_ticks > 0u) || (g_st.air_carried_a_no_open_f != 0u);
    // v5.94 (Pass 80): Edge/roof anti-runoff barrier (#137) removed altogether for player Parkour/Chase (zero
    // invisible walls!), while keeping blind 7.50m open leaps strictly on explicit A/X/LB commands so running off
    // a roof with no target steps/drops off naturally instead of launching a fake open super-leap!
    const bool explicit_open_cmd = (g_st.roll_active == 0 && g_st.b_drop_pulse_ticks == 0 && !is_vault_driving) &&
                                   ((g_st.manual_jump_pulse_ticks > 0 && g_st.b_grasp_pulse_ticks == 0) ||
                                    (g_st.freeform_enable != 0 && stick_pushed) ||
                                    flip_driving);
    g_st.allow_untargeted_edge_leap_f = (on_ground_parkour && explicit_open_cmd) ? 1 : 0;
    g_st.nso_open_edge_leap_f = (on_nso_parkour && explicit_open_cmd) ? 1 : 0;
    g_st.allow_open_hang_eject_f = explicit_open_cmd ? 1 : 0;
    // v5.40: Also keep Hook #133 (Action 0x3F standing jump) blocked across HumanVault -> HumanGround CleanMount
    // and active Arno crouch-shuffle handoff so interruptible 0x0D9971FB NEVER auto-jumps on Frame 0!
    g_st.block_edge_prime_loop_f = ((on_ground_parkour || g_st.on_vault_f != 0 ||
                                     (g_st.vault_crouch_shuffle_handoff_ticks > 0u && g_st.vault_crouch_shuffle_style != 9u)) &&
                                    (g_st.manual_jump_pulse_ticks == 0 || g_st.b_grasp_pulse_ticks > 0) && !flip_driving) ? 1 : 0;
    // v4.29/v5.76/v5.94: Camera-Band-Coupled LT open-jump takeoff gated strictly to EXPLICIT edge commands (A tap/hold)
    // so passive LT+Stick never forces untargeted open_jump_type (passive LT+DOWN gets search_mode=1 close high-to-low
    // targeting directly in GetGroundQueryOriginHelper & PrepareNsoJumpOrDirectVaultHelper + Action 0x5B drop-to-hang!).
    const bool lt_edge_explicit = (g_st.manual_jump_pulse_ticks > 0 || g_st.a_press_jump_f != 0 || g_st.forced_step_enable != 0);
    const bool lt_edge_active = (lt_held && !rt_held && stick_pushed &&
                                 lt_edge_explicit &&
                                 (!post_land_no_open || g_st.manual_jump_pulse_ticks > 0) &&
                                 (g_st.on_ground_f != 0 || g_st.on_nso_f != 0) &&
                                 g_st.on_air_f == 0 && !hanging_any_now && !on_wall_run_now &&
                                 g_st.forced_hang_enable == 0 &&
                                 g_st.freeform_enable == 0 &&
                                 g_st.roll_active == 0 &&
                                 g_st.b_drop_pulse_ticks == 0 &&
                                 g_st.b_drop_hold_f == 0 &&
                                 !trick_driving && !native_vault_driving && !vault_hub_active);
    // v4.29/v5.67/v5.76: Camera-Band-Coupled LT Takeoff (single-owner lt_edge_mode: 0=off, 1=DOWN, 2=FWD, 3=UP)
    if (lt_edge_active) {
        if (g_st.live_cam_band == CAM_BAND_DOWN) {
            g_st.lt_edge_mode = 1u;
        } else if (g_st.live_cam_band == CAM_BAND_UP) {
            g_st.lt_edge_mode = 3u;
        } else {
            g_st.lt_edge_mode = 2u;
        }
    } else {
        g_st.lt_edge_mode = 0u;
    }
    // v5.87/v6.03: Zero-stall natural 180-deg Roof-to-Wall drop-to-hang (Action 0x5B DoDropToHang):
    //   - Passive LT + Stick (CAM_BAND_FWD or CAM_BAND_DOWN, no A/B/X, no roll/vault/trick) when no target
    //     was found by Block 1/2 -> bypasses #137 barrier & #129 0.20s stall timer straight into natural 180 hang!
    //   - Force-Grab B Hold NEVER sets parkour_down_edge_hang_f=1 -> holding B looking down ALWAYS dives off!
    const bool pd_down_common = (on_ground_parkour && stick_pushed &&
                                 g_st.live_cam_band != CAM_BAND_UP &&
                                 g_st.forced_hang_enable == 0 &&
                                 g_st.roll_active == 0 && g_st.freeform_enable == 0 &&
                                 g_st.b_drop_pulse_ticks == 0 && g_st.b_drop_hold_f == 0 &&
                                 !trick_driving && !native_vault_driving && !vault_hub_active);
    const bool pd_lt_down = (!rt_held && lt_held && g_st.manual_jump_pulse_ticks == 0 && g_st.a_press_jump_f == 0);
    g_st.parkour_down_edge_hang_f = (pd_down_common && pd_lt_down) ? 1u : 0u;
    // v4.51 A1/A3/A4: Resolve explicit State x Context Profile Table (single source of truth!)
    const PhysState cur_phys = on_wall_hang ? PHYS_WALL_HANG
                             : (trick_driving ? PHYS_TRICK
                             : (g_st.on_air_f != 0 ? PHYS_AIR
                             : (g_st.on_nso_f != 0 ? PHYS_NSO : PHYS_GROUND)));
    ContextModifiers ctx_mods{};
    ctx_mods.a_hold = (g_st.forced_step_enable != 0);
    ctx_mods.b_hold = (g_st.forced_hang_enable != 0);
    ctx_mods.x_hold = (g_st.freeform_enable != 0);
    ctx_mods.a_tap = (g_st.manual_jump_pulse_ticks > 0 ||
                      (on_wall_hang && (g_st.a_press_jump_f != 0 || g_st.forced_step_enable != 0))) &&
                     (!on_wall_hang || wall_off_dir_now);
    ctx_mods.a_press = (g_st.a_press_jump_f != 0);
    ctx_mods.flick_eject = wall_flick_active;
    ctx_mods.trick_driving = trick_driving ||
                             (native_vault_driving && (!on_wall_hang || !vault_wall_into_dir));
    ctx_mods.trick_is_flip = trick_driving && !hanging_any_now && IsFlipTrick(g_st.v4_selected_trick);
    ctx_mods.trick_is_vault = native_vault_driving && !hanging_any_now;
    ctx_mods.wall_entry = (g_st.wall_entry_active_f != 0);
    ctx_mods.swing_launch = (g_st.swing_launch_latch > 0);
    ctx_mods.gate_wall_climb = (g_cfg.gate_wall_climb_to_a_tap != 0);
    ctx_mods.cam_band = static_cast<CamBand>(g_st.live_cam_band);
    const ContextProfile ctx_prof = ResolveContextProfile(cur_phys, rt_held ? TRIG_RT : TRIG_LT, ctx_mods);
    g_st.target_rank_mode = ctx_prof.target_rank_mode;
    g_st.lt_single_step_climb_f = ctx_prof.lt_single_step_climb_f;
    // v6.19 (Pass 96M): Extend Gate #3 (+0x17012BB AssassinTaskWallRun::Update) to wall-runs!
    // Unarmed wall-runs flush stale 0.300s ground [Human+0x202A] bleed (zero involuntary 180 back-eject
    // when holding/tapping A early on wall approach!); fresh mid-wall-run A press/flick/flip arms Gate #3!
    g_st.wall_eject_armed_f = on_wall_run_now
        ? ((manual_wallrun_eject_now || trick_driving) ? 1u : 0u)
        : ctx_prof.wall_eject_armed_f;
    // v4.51e/v4.55: Pre-Gate-3 HumanHang climb bypass (#153..#158):
    //   Keep wall_bypass_climb_f=0 on Wall-Hang UP/neutral native vault so vault_from_hang (+0x06893E4/+0x16FF12B)
    //   converts the climb-over directly into Hang-to-Foot Vault instead of slow muscle-up!
    const bool hang_vault_up_now = native_vault_driving && (vault_wall_into_dir || g_st.v4_air_vault_touchdown_f != 0);
    g_st.wall_bypass_climb_f = (on_wall_hang && !hang_vault_up_now &&
                                ((g_st.wall_eject_armed_f != 0 && (wall_flick_active || trick_driving || native_vault_driving || wall_off_dir_now)) ||
                                 (g_st.wall_pre_flick_defer_ticks > 0) ||
                                 wall_back_cam_up_away))
                             ? 1u : 0u;
#ifndef ACR_TESTER_BUILD
    if (g_st.wall_eject_armed_f != 0 && g_st.prev_wall_eject_armed_f == 0 && g_cfg.log_actions != 0) {
        const char* w_src = trick_driving ? "trick"
                          : (g_st.manual_jump_pulse_ticks > 0 ? "a_tap"
                          : (wall_flick_active ? "flick" : "cmd"));
        LogLine("[WALL_EJECT] ARMED src=%s mode=%s peak=%.2f dur=%ut rel_deg=%.0f cam=%.2f byp=%u fg=%u ff=%u xf=%u",
                w_src, rt_held ? "RT" : "LT",
                static_cast<double>(wall_flick_peak),
                static_cast<unsigned>(wall_flick_dur),
                static_cast<double>(wall_rel_deg),
                static_cast<double>(wall_cam_dot),
                static_cast<unsigned>(g_st.wall_bypass_climb_f),
                static_cast<unsigned>(g_st.forced_hang_enable),
                static_cast<unsigned>(g_st.forced_step_enable),
                static_cast<unsigned>(g_st.freeform_enable));
    }
#endif

    // v6.23/v6.24 (Pass 96Q/96R):
    //   - Wall-catch / intermediate climb-step ejects break Uninterruptible directly at HumanLedge cmd==1
    //     (+0x0669FBC & +0x0662D00) right after hand contact (35-60ms) with native 0.20s AROLLBROLL blending.
    //   - Give 0x011FFC1A/B wall-eject windup a crisp 1.25x push-off pace (200ms -> 160ms) so flick -> liftoff snaps!
    //   - Keep smooth 1.45x tail flow boost on slow roof-crest / pull-up clips under active Parkour stick.
    const bool wall_eject_windup_boost =
        on_wall_hang && (g_st.on_air_f == 0) &&
        (g_st.active_layer == LAYER_PARKOUR) &&
        (g_st.last_alias == 0x011FFC1Au || g_st.last_alias == 0x011FFC1Bu);
    const bool pullup_flow_alias = (g_st.last_alias == 0x3BD06488u || g_st.last_alias == 0x0106CFC5u ||
                                    g_st.last_alias == 0x0564BB1Eu || g_st.last_alias == 0x06E8BD80u);
    const bool pullup_flow_boost = !wall_eject_windup_boost && (g_st.on_air_f == 0) &&
                                   pullup_flow_alias && (g_st.active_layer == LAYER_PARKOUR) && stick_pushed;
    const bool wall_settle_boost_eligible =
        (g_st.pPlayerActionComp != 0u) &&
        (wall_eject_windup_boost || pullup_flow_boost) &&
        (g_st.flip_playrate_active == 0) &&
        (g_st.live_arc_rate_active == 0) &&
        (g_st.wallrun_boost_active == 0) &&
        (g_st.roll_rate_active == 0) &&
        (g_st.vault_wide_rate_active == 0) &&
        (g_st.crouch_on == 0);
    if (wall_settle_boost_eligible) {
        const float cur_t = SafeGetCurrentTime(g_st.pPlayerActionComp);
        const float tot_d = SafeGetTotalDuration(g_st.pPlayerActionComp);
        const bool tail_ready = wall_eject_windup_boost
            ? true
            : ((tot_d > 0.05f && tot_d < 3.0f && cur_t >= 0.0f) && ((cur_t / tot_d) >= 0.30f));
        const float want_rate = wall_eject_windup_boost ? 1.25f : 1.45f;
        if (tail_ready) {
            if (g_st.wall_settle_rate_active == 0u || std::fabs(g_st.last_applied_play_rate - want_rate) > 0.05f) {
                if (SafeSetLayerPlayRate(g_st.pPlayerActionComp, want_rate)) {
                    g_st.wall_settle_rate_active = 1u;
                }
            }
        } else if (g_st.wall_settle_rate_active != 0u) {
            RestoreWallSettlePlayRate(g_st.pPlayerActionComp);
        }
    } else if (g_st.wall_settle_rate_active != 0u) {
        RestoreWallSettlePlayRate(g_st.pPlayerActionComp);
    }

    // v5.94 (Pass 80): Retired perched_rotate_lock under LT/RT so perched beams/posts/chimneys IMMEDIATELY
    // stride/hop off when pushing Left Stick under LT or RT (zero settling/getting stuck until tapping A!).
    const bool allow_wall_climb_now = (ctx_prof.allow_wall_climb != 0);
    if (initial_gate_closed || passive_auto_jump_off) {
        g_st.block_passive_ground_mount_f = 1;
        g_st.block_passive_nso_jump_f = 1;
        // v5.78: Decouple wall climb from AutoJump=0 — only gate wall climb when GateWallClimbToATap=1 (or initial gate closed)!
        if (initial_gate_closed || !allow_wall_climb_now) {
            g_st.block_uncommanded_climb_f = 1;
            g_st.wall_climb_gated_f = 1;
        }
    } else if (!allow_wall_climb_now && g_st.on_ground_f != 0 && g_st.on_air_f == 0 && !on_wall_run_now) {
        g_st.block_uncommanded_climb_f = 1;
        g_st.wall_climb_gated_f = 1;
    }

    if (trick_driving) {
        if (IsFlipTrick(g_st.v4_selected_trick) && !hanging_any_now && g_st.trick_launch_tier == 1u) {
            g_st.force_untargeted_flat_flip_f = 1;
            g_st.has_locked_target = 0;
            if (!stick_pushed) {
                stick_xy[0] = 0.0f;
                stick_xy[1] = 0.75f;  // Synthetic forward vector for standing flat flip
            }
        }
        esi[0x24] = 1;
        if (hanging_any_now || g_st.on_nso_f != 0) {
            esi[0x08] = 0;
            esi[0x18] = 1;
        } else if (g_st.trick_rt_primed == 0) {
            esi[0x18] = 0;
            g_st.trick_rt_primed = 1;
        } else if (g_st.trick_jump_started != 0) {
            esi[0x18] = 1;
        } else {
            if (g_st.trick_pulse_phase == 0) {
                esi[0x08] = 0;
                esi[0x18] = 1;
            } else if (g_st.trick_pulse_phase == 1) {
                esi[0x18] = 1;
            } else {
                // v4.42 Pass 4: Emit paired JustReleased(0) (esi[0x08]=1, esi[0x18]=0) for instant moving flat-ground flip takeoff!
                esi[0x08] = 1;
                esi[0x18] = 0;
            }
            g_st.trick_pulse_phase = static_cast<uint8_t>((g_st.trick_pulse_phase + 1u) % 3u);
        }
    } else if (native_vault_driving || vault_hub_active) {
        // v4.55 Pass A: Native 2-Phase 0x02 Passover Hub legs routing (ZERO flat-ground jump impulse!)
        esi[0x24] = 1;
        if (on_wall_hang && native_vault_driving) {
            esi[0x08] = 0;
            esi[0x18] = 1;
            if (wall_flick_active && !hang_vault_up_now) {
                WriteLatchedWallFlickStick(stick_xy);
                g_st.stick_pushed_f = 1;
                g_st.stick_parkour_pushed_f = 1;
            } else if (hang_vault_up_now) {
                // v4.75 / v5.36 ([A-25]): Project Ezio's wall-into forward into camera-local stick space so +0x16FF113
                // (|angle| < 45 deg) ALWAYS passes regardless of 360-deg camera angle, keeping vault_enable=1 so
                // +0x16FF12B TryDirectWallHangVaultHelper enters HumanVault State 7 directly with upward #149 mantle!
                ComputeWallIntoCameraStick(stick_xy[0], stick_xy[1]);
                g_st.stick_pushed_f = 1;
            }
        } else {
            // v5.40: During Stage-3 VAULT_WIDE_FEET / CleanMount (phase 2/5), drop synthetic Legs=1 so
            // same-frame HumanVault->HumanGround CleanMount NEVER triggers AssassinTaskGround Action 0x3F jump!
            const bool vault_stage3_clean =
                (g_st.on_vault_f != 0) &&
                (g_st.vault_wide_finish_phase == 2u || g_st.vault_wide_finish_phase == 5u) &&
                g_st.vault_jump_interrupt_f == 0 && !a_held;
            if (vault_stage3_clean) {
                esi[0x18] = 0;
                g_st.block_passive_ground_mount_f = 1;
            } else if (g_st.on_nso_f != 0 && g_st.v4_air_vault_touchdown_f != 0 && !stick_pushed) {
                // v4.76: Neutral-stick NSO touchdown after air RB tap stays safely perched (zero blind beam-end leap!)
                esi[0x18] = 0;
            } else {
                if (air_td_first_tick && native_vault_driving && g_st.on_nso_f == 0) {
                    esi[0x08] = 0;  // Pass A6: Fresh JustPressed(0) on ground air-RB touchdown tick -> immediate obstacle solve!
                }
                esi[0x18] = 1;
            }
        }
    } else if (g_st.vault_hang_sustain_ticks > 0u && !stick_pushed && (on_wall_hang || in_free_hang || g_st.on_vault_f != 0)) {
        // v5.31: Sustain wall-into forward stick across hang-mantle follow-through so letting go of stick NEVER drops Ezio!
        esi[0x24] = 1;
        esi[0x18] = 1;
        if (in_free_hang) {
            stick_xy[0] = 0.0f;
            stick_xy[1] = 1.0f;
        } else {
            ComputeWallIntoCameraStick(stick_xy[0], stick_xy[1]);
        }
        g_st.stick_pushed_f = 1;
    } else if (g_st.b_drop_pulse_ticks > 0 || g_st.b_drop_hold_f != 0) {
        esi[0x18] = 0;
    } else if (g_st.manual_jump_pulse_ticks > 0) {
        // Instant Manual Jump / Wall-Entry Tap:
        //   - Standing / NSO / Wall: clean 0->1 rising edge on tick 6, then hold Legs=1 (ACR +0x15DB992 checks IsHeld(0)).
        //   - Moving on flat ground (stick_pushed): ACR HumanGround (+0x15DB8DC..+0x15DB9B4) requires
        //     HeldTime(0) < 0.4s AND JustReleased(0) (esi[0x08]==1 && esi[0x18]==0)!
        //     Emit paired Press (even ticks 6,4,2: esi[0x08]=0, esi[0x18]=1 -> stamps [esi+0x38] press timer even if
        //     Auto-Freerun held Legs=1, sets [Human+0x202A]=1, and allows immediate wall-entry/gap target jump) ->
        //     Release (odd ticks 5,3,1: esi[0x08]=1, esi[0x18]=0 -> fires moving manual jump via native +0x5CD9A0!).
        const bool moving_ground_tap = stick_pushed && (g_st.on_ground_f != 0) &&
                                       (g_st.on_air_f == 0) && !hanging_any_now && !on_wall_run_now && (g_st.on_nso_f == 0);
        const bool nso_paired_tap = (g_st.on_nso_f != 0) && (g_st.on_air_f == 0) && !hanging_any_now && !on_wall_run_now;
        if ((nso_paired_tap || moving_ground_tap) && (g_st.b_grasp_pulse_ticks == 0 || g_st.b_air_tap_grab_f == 0)) {
            // v5.11/v5.12/v5.53: Both HumanNSO (+0x170631D/+0x1704627) and HumanGround (+0x15DB8C3/+0x15DA9D2)
            // require stick_mag > 0.35! Boost light moving taps (0.16..0.45 -> 0.50) so deliberate A taps never fizzle!
            if (nso_paired_tap && !stick_pushed) {
                stick_xy[0] = 0.0f;
                stick_xy[1] = 0.75f;
            } else if (raw_mag > 1e-4f && raw_mag < 0.45f) {
                const float boost = 0.50f / raw_mag;
                stick_xy[0] *= boost;
                stick_xy[1] *= boost;
            }
        }
        if (moving_ground_tap || nso_paired_tap) {
            if ((g_st.manual_jump_pulse_ticks & 1u) == 0u) {
                esi[0x08] = 0;
                esi[0x18] = 1;
            } else {
                esi[0x08] = 1;
                esi[0x18] = 0;
            }
        } else {
            if (g_st.manual_jump_pulse_ticks == 6 || g_st.manual_jump_pulse_ticks == 14 || on_wall_hang || on_wall_run_now) {
                esi[0x08] = 0;  // Keep fresh JustPressed(0) across wall/standing tap window so [Human+0x202A]=1 fires immediately!
            }
            if (wallrun_flick_active) {
                WriteLatchedWallFlickStick(stick_xy);
                g_st.stick_pushed_f = 1;
                g_st.stick_parkour_pushed_f = 1;
            }
            esi[0x18] = 1;
        }
    } else if (g_st.swing_launch_latch > 0) {
        esi[0x18] = 1;
    } else if (manual_parkour_cmd) {
        // Explicit A (Frame-0 Press / Wall-Entry / Force-Foot), B (Frame-0 Press / Force-Grab + stick), or v4.89 air-vault takeoff defer
        if ((g_st.a_press_jump_f != 0 && g_st.a_down_ticks == 1) ||
            (g_st.forced_hang_enable != 0 && g_st.b_down_ticks == 1 && !on_wall_hang) ||
            wallrun_flick_active) {
            esi[0x08] = 0;  // Guaranteed fresh 0->1 JustPressed(0) rising edge (stamps [Human+0x202A]=1 on Frame 0!)
        } else if (on_wall_hang && (wall_flick_active || (wall_eject_stick && g_st.prev_wall_eject_stick == 0))) {
            esi[0x08] = 0;  // Guaranteed fresh 0->1 JustPressed(0) rising edge for HumanHang big-climb / flick / air-vault eject!
        }
        if (wall_flick_active || wallrun_flick_active) {
            WriteLatchedWallFlickStick(stick_xy);
            g_st.stick_pushed_f = 1;
            g_st.stick_parkour_pushed_f = 1;
        }
        esi[0x18] = 1;
    } else if (on_wall_hang) {
        // v4.51g A3 3-Gate WallHang Split + Pre-Gate-3 Climb Bypass (Zero Synthetic RT Jump!):
        //   - RT smooth stick: esi[0x24]=1, esi[0x18]=0, lt_single_step_climb_f=0, wall_eject_armed_f=0 -> Gate #1 big on-wall steps/reach, ZERO synthetic jump!
        //   - LT smooth stick: esi[0x24]=1, esi[0x18]=0, lt_single_step_climb_f=1, wall_eject_armed_f=0 -> pure single-step climb (Gates #1/#2/#3 LOCKED!)
        //   - Calibrated 360-deg flick-and-release (LT or RT): fresh esi[0x08]=0, esi[0x18]=1, wall_eject_armed_f=1, wall_bypass_climb_f=1 -> Gate #3 OPENS!
        //     Injects world-locked peak vector across full 200ms 0x011FFC1A/B windup!
        if (wall_eject_stick) {
            if (wall_flick_active || g_st.prev_wall_eject_stick == 0 || wall_flick_edge) {
                esi[0x08] = 0;  // Guaranteed fresh 0->1 JustPressed(0) rising edge!
            }
            if (wall_flick_active) {
                WriteLatchedWallFlickStick(stick_xy);
                g_st.stick_pushed_f = 1;
                g_st.stick_parkour_pushed_f = 1;
            }
            esi[0x18] = 1;
        } else {
            esi[0x18] = 0;
            if (stick_pushed && raw_mag > 1e-4f && raw_mag < 0.45f) {
                const float lift = 0.45f / raw_mag;
                stick_xy[0] *= lift;
                stick_xy[1] *= lift;
            }
        }
    } else if (g_st.flip_wall_catch_guard_ticks > 0 && g_st.on_ground_f == 0) {
        // v4.47 Flip-to-Wall Catch 180 Snap-Off Fix: suppress Legs=1 on wall-catch transition frames after a Flip!
        esi[0x18] = 0;
    } else if (g_st.active_layer == LAYER_FLIP || g_st.active_layer == LAYER_VAULT) {
        // v4.48 Quick-Flip / Quick-Vault Protection: while holding LB/RB before tap-release or X/Y/B combo,
        // suppress passive Auto-Jump so an uncommanded edge leap NEVER preempts Quick-Flip / Quick-Vault!
        esi[0x18] = 0;
    } else if (!on_wall_run_now && !initial_gate_closed && !passive_auto_jump_off && stick_pushed && (on_ground_parkour ? edge_commit_stick : true)) {
        // v5.63/v5.94 Auto-Flow: LT/RT + Left Stick pushed flows across verified targets on your parabola
        // (neutral stick NEVER moves Ezio; perched posts/beams immediately stride off under LT/RT + stick!).
        esi[0x18] = 1;
    } else {
        // AutoJump=0 passive RT Sprint / LT Jog (or AutoJump=1 initial gate / stick neutral) -> ZERO auto-jumps!
        esi[0x18] = 0;
    }

    // Ground stick speed scaling (LT Jog vs RT Sprint; MoveCycle play-rate owned singly by ApplySmoothGroundSteer!)
    // Preserve full boosted stick during manual_jump_pulse_ticks so light-stick LT+A taps beat ACR's 0.35f floor!
    if (g_st.on_ground_f != 0 && g_st.on_air_f == 0 && g_st.on_hang_f == 0 &&
        g_st.force_untargeted_flat_flip_f == 0 && g_st.manual_jump_pulse_ticks == 0) {
        const float sc = rt_held ? g_cfg.sprint_scale : g_cfg.jog_scale;
        if (std::fabs(sc - 1.0f) > 0.005f) {
            stick_xy[0] *= sc;
            stick_xy[1] *= sc;
        }
    }

    // Clear dive_beam_f if player released Force-Grab while still grounded/hanging without launching
    if (g_st.on_air_f == 0 && g_st.forced_hang_enable == 0 && g_st.swing_force_grab_latch == 0) {
        g_st.dive_beam_f = 0;
        g_st.dive_beam_air_ticks = 0;
        g_st.dive_beam_ground_ticks = 0;
    }

    // v5.21 Single-Owner X-Attack Mute under LT/RT (Parkour/Flip/Vault):
    // Track X pressed/carried on foot/NSO/hang/vault/bumper so X NEVER triggers sword/hidden-blade attacks
    // on foot, after LB+X / RB+X release (trick_btn_carried_in), during rolls, or across RT+X Freeform landing!
    // (Fresh mid-air X tap in freefall without Freeform/ground-hold still reaches Parachute; Roam/Combat/Chase untouched!)
    if (!x_held) {
        g_st.x_ground_hold_f = 0;
    } else if (g_st.on_air_f == 0 || g_st.on_hang_f != 0 || g_st.on_vault_f != 0 ||
               g_st.trick_takeoff_ticks > 0 || g_st.active_layer != LAYER_PARKOUR) {
        g_st.x_ground_hold_f = 1;
    }
    const bool mute_x_attack_ltrt =
        (g_st.on_air_f == 0) || (g_st.on_hang_f != 0) || (g_st.on_vault_f != 0) ||
        (g_st.trick_takeoff_ticks > 0) || (g_st.active_layer != LAYER_PARKOUR) ||
        ((g_st.trick_btn_carried_in & 1u) != 0u) || (g_st.x_ground_hold_f != 0u) ||
        (g_st.freeform_enable != 0u);
    if (mute_x_attack_ltrt) {
        esi[0x09] = 0;
        esi[0x19] = 0;
    }

    // Mirror routed B & X state into bind_capture so CT #17 (+0x06D08DF/+0x06D113F) & combat never see stale presses!
    g_st.bind_capture[PAD_B] = esi[0x1B];
    g_st.bind_capture[PAD_X] = esi[0x19];
    g_st.b_prev_down = b_held ? 1 : 0;
    g_st.a_prev_down = a_held ? 1 : 0;
    g_st.x_prev_down = x_held ? 1 : 0;
    g_st.y_prev_down = y_held ? 1 : 0;
    g_st.lb_prev_down = lb_now ? 1 : 0;
    g_st.rb_prev_down = rb_now ? 1 : 0;
    g_st.prev_wall_hang_f = on_wall_hang ? 1 : 0;
    g_st.prev_on_wall_run_f = on_wall_run_now ? 1 : 0;
    g_st.prev_wall_eject_stick = wall_eject_stick ? 1 : 0;
    g_st.prev_wall_eject_armed_f = g_st.wall_eject_armed_f;
    ApplySmoothGroundSteer();
    g_st.prev_high_profile = esi[0x24];
    TickParkourTelemetry();
}
