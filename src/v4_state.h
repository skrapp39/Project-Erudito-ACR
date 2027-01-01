#pragma once
// ============================================================================
// ACR_Erudito.asi (Project Erudito) - State, Config & INI Loader
// Ticket: T-056-parkour
// ============================================================================
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#ifndef ACR_UNIT_TEST_ONLY
namespace {
#endif

// Controller indices in [esi + 0x18 .. 0x27] and g_st.raw_act[0..15]
[[maybe_unused]] constexpr int PAD_A  = 0x00, PAD_X  = 0x01, PAD_Y  = 0x02, PAD_B  = 0x03;
[[maybe_unused]] constexpr int PAD_DPAD_DOWN = 0x04, PAD_DPAD_LEFT = 0x05, PAD_DPAD_RIGHT = 0x06, PAD_DPAD_UP = 0x07;
[[maybe_unused]] constexpr int PAD_LT = 0x0A, PAD_LB = 0x0B, PAD_RT = 0x0C, PAD_RB = 0x0D;
[[maybe_unused]] constexpr int PAD_LS = 0x0E, PAD_RS = 0x0F;

// KBM virtual indices
constexpr int K_MB1   = 0x00;
constexpr int K_MB2   = 0x01;
constexpr int K_E     = 0x1A;
constexpr int K_F     = 0x29;
constexpr int K_C     = 0x36;
constexpr int K_ALT   = 0x40;
constexpr int K_SPACE = 0x41;

// Clean Zero-Inbound Sacrificial Host Alias Hashes (10296 HumanInAir, pkg_id=30)
constexpr uint32_t ALIAS_HOST_F1_27  = 0x010DC966u;  // #27 Standing / Air Flip (FROMPHYSICS)
constexpr uint32_t ALIAS_HOST_F2_95  = 0x20136CF7u;  // #95 Extended Power Front Flip (FROMAI + IgnoreGravity)
constexpr uint32_t ALIAS_HOST_F3_96  = 0x20136CF8u;  // #96 Compact Tuck Front Flip (FROMAI + IgnoreGravity)
constexpr uint32_t ALIAS_HOST_V1_97  = 0x20136CF9u;  // #97 Vault Slot 1 (Stage 1 temp Kong -> Stage 3 Next-Gen Passover)
constexpr uint32_t ALIAS_HOST_V2_98  = 0x20136CFAu;  // #98 Vault Slot 2 (5292 Kong Vault)
constexpr uint32_t ALIAS_HOST_V3_107 = 0x215D640Eu;  // #107 Vault Slot 3 (Stage 1 Kong Dolphin Dive)
constexpr uint32_t ALIAS_VAULT_MANTLE_149 = 0x01C3217Au;  // #149 Mantle-Up Kong (10298 FROMAI, CanDoFeetIK=True, 0.567s)
constexpr uint32_t ALIAS_VAULT_DOWN_5951  = 0x01C3217Cu;  // #5951 Standing Vault-Down (10298 FROMAI, CanDoFeetIK=True, 0.533s)
// [B-13] Mirrored L/R Dash (#5232) & 360 (#7874) 100% dead cut-mechanic `hangknee` 10298 ActionBlock host aliases
constexpr uint32_t ALIAS_VAULT_DASH_M_ENTRY = 0x0106C58Cu;  // #134+#135 Mirrored Dash Entry (0.300s)
constexpr uint32_t ALIAS_VAULT_DASH_M_OVER  = 0x0106CABCu;  // #139+#140 Mirrored Dash Over  (0.433s)
constexpr uint32_t ALIAS_VAULT_DASH_M_EXIT  = 0x0106C58Bu;  // #132+#133 Mirrored Dash Exit  (0.433s)
constexpr uint32_t ALIAS_VAULT_360_M_ENTRY  = 0x0106C58Du;  // #162+#136 Mirrored 360 Entry  (0.333s, hangknee — #7212 restored vanilla!)
constexpr uint32_t ALIAS_VAULT_360_M_OVER   = 0x0106CABDu;  // #141+#163 Mirrored 360 Over   (0.367s, hangknee — #7753 restored vanilla!)
constexpr uint32_t ALIAS_VAULT_360_M_EXIT   = 0x0106CABBu;  // #137+#138 Mirrored 360 Exit   (0.567s)

// Vanilla aliases referenced across helpers
constexpr uint32_t ALIAS_ROLL_HIPM   = 0x010AD729u;
constexpr uint32_t ALIAS_LOCO_FAN    = 0x05923BDBu;
constexpr uint32_t ALIAS_GROUND_IDLE = 0x00000057u;

enum ControllerLayer : uint8_t {
    LAYER_ROAM    = 0,  // !LT && !RT (Vanilla roam + L3 crouch/Eagle Vision)
    LAYER_COMBAT  = 1,  // combat_ticks > 0 && !RT (100% Vanilla combat)
    LAYER_PARKOUR = 2,  // LT only (Close) OR RT only (Far+Up)
    LAYER_CHASE   = 3,  // LT && RT (Vanilla Auto-Freerun + Chase interactions)
    LAYER_FLIP    = 4,  // (LT ^ RT) && LB (X=Flip1, Y=Flip2, B=Flip3, A=Jump)
    LAYER_VAULT   = 5,  // (LT ^ RT) && RB (X=Vault1, B=Vault2, Y=Vault3, A=Jump)
};

enum TrickKind : uint8_t {
    TRICK_NONE   = 0,
    TRICK_FLIP1  = 1,
    TRICK_FLIP2  = 2,
    TRICK_FLIP3  = 3,
};

enum SwingChargeKind : uint8_t {
    SWING_NONE   = 0,
    SWING_JUMP   = 1,
    SWING_FLIP1  = 2,
    SWING_FLIP2  = 3,
    SWING_FLIP3  = 4,
    SWING_VAULT1 = 5,
    SWING_VAULT2 = 6,
    SWING_VAULT3 = 7,
    SWING_FORCE_GRAB = 8,
    SWING_HORSE_FLIP = 9,
    SWING_FREEFORM   = 10,
};

struct WeightArrayView {
    float* ptr;
    uint16_t cap_flags;
    uint16_t count_flags;
};

struct alignas(16) Vec4 {
    float x, y, z, w;
};

constexpr size_t kMaxArcBlendWeights = 256u;

struct IniConfig {
    // [General]
    int enabled = 1;
#ifdef ACR_TESTER_BUILD
    int only_on_parkour_profile = 0;
    int hot_reload_vk = 0x79;  // F10
    int log_actions = 0;
    int log_world_census = 0;
    int log_sequence_trace = 0;
    int log_anim_timing = 0;
#else
    int only_on_parkour_profile = 1;
    int hot_reload_vk = 0x79;  // F10
    int log_actions = 1;
    int log_world_census = 1;         // v4.25/v5.54: CSV dump of ALL spatial candidates & reject reasons (GAME/scripts/ACR_WorldCensus.csv)
    int log_sequence_trace = 1;       // v5.54: CSV timeline of states, mechanics, handoffs, Havok capsule & contacts (GAME/scripts/ACR_SequenceTrace.csv)
    int log_anim_timing = 1;          // v5.54: CSV per-clip timing, seek, playrate & world speed across handoffs (GAME/scripts/ACR_AnimTiming.csv)
#endif
    int log_all_aliases = 0;
    int log_anim_rec_xray = 0;        // v5.94 (Pass 80): 1 = 60Hz [ANIM_REC] post-vault X-Ray in log (0 = silent; CSV keeps OIDs!)
    int world_census_min_ticks = 6;   // v4.25: throttle ticks (~100ms) between identical census dumps

    // [Movement]
    float walk_scale = 1.00f;
    float jog_scale = 0.92f;          // v6.10 (Pass 95A): Slightly crisper LT Jog pace vs RT Sprint (1.06) & Chase (1.10)
    float sprint_scale = 1.06f;       // v6.10 (Pass 95A): Slightly brisker RT Sprint pace
    float chase_scale = 1.10f;        // v6.10 (Pass 95A): Fastest all-out vanilla Chase sprint (LT+RT)
    float jog_play_rate = 1.03f;      // v6.17 (Pass 96H): Crisp jitter-free LT Jog MoveCycle cadence
    float sprint_play_rate = 1.05f;   // v6.17 (Pass 96H): Crisp jitter-free RT Sprint MoveCycle cadence
    float ground_turn_rate_walk = 16.00f;      // v6.06 (Pass 92): Instant blended on-spot 360-deg Walk turning (rad/s; R=0.11m, 90deg=98ms)
    float ground_turn_rate_jog = 15.50f;       // v6.06 (Pass 92): Instant blended on-spot 360-deg LT Jog turning (rad/s; R=0.28m, 90deg=101ms)
    float ground_turn_rate_sprint = 15.00f;    // v6.06 (Pass 92): Instant blended on-spot 360-deg RT Sprint turning (rad/s; R=0.37m, 90deg=105ms, 180deg=209ms)
    float ground_turn_step_cadence = 1.00f;    // v5.88: Neutral 1.00x (clean step blend, zero overspeed cadence twitch)
    float stick_deadzone = 0.12f;
    float target_stick_min = 0.16f;
    float auto_freerun_edge_stick_min = 0.25f; // v5.63: Left Stick required for LT/RT Auto-Flow (neutral stick NEVER moves Ezio!)

    // [Calibration] - v4.51e Calibrated 3-Signal Wall & Swing Flick Sensitivity (AutoCal + F9)
    int auto_calibrate = 1;                  // 1 = continuously adapt wall & swing flick velocity threshold per player
    int calibrate_hotkey_vk = 0x78;          // F9: optional 5-second guided stick push/flick calibration
    float flick_vel_min = 0.68f;             // Wall & Swing 3-signal ramp speed seed
    float flick_impulse_min = 0.38f;         // Signal 2: 2-frame magnitude jump from rest (blocks rim-roll climb switches!)
    float flick_vel_floor = 0.56f;           // Auto-calibration lower safety floor
    float flick_vel_ceil = 0.80f;            // Auto-calibration upper safety ceiling
    float flick_peak_min = 0.72f;            // Flick-and-release peak threshold (v4_router.h)
    float flick_rest_max = 0.25f;            // Rest boundary (<= this clears neutral wall modifier buffer)
    int flick_max_ticks = 18;                // v4.85: generous flick-and-release ceiling (300ms @ 60Hz; holds > 18t climb!)

    // [Controls] - Timings (all tunable via F10)
    int l3_eagle_hold_ticks = 15;        // ~0.25s: L3 < hold = Crouch toggle, >= hold = Eagle Vision
    int r3_cam_hold_ticks = 14;          // ~0.23s: R3 < hold = Target Lock/Unlock pulse, >= hold = Reset Camera
    int b_hold_force_grab_ticks = 11;    // ~0.18s: (LT|RT)+B < hold (air release) = Grasp pulse; hold = Force-Grab
    int b_double_tap_ticks = 18;         // ~0.30s: (LT|RT)+B double-tap = Drop (CT #08/#09/#10)
    int b_grasp_pulse_ticks = 20;        // ~0.33s: B tap catch window (clears 0.20s takeoff grace)
    int b_drop_pulse_ticks = 16;         // ~0.26s: drop command hold window
    int auto_jump = 1;                       // v5.82: 1 = Edge-Only Auto-Freerun on LT/RT + Stick (0 = Manual A Jump via F10!)
    int auto_freerun_gate_ticks = 0;         // v5.66: 0 = instant parkour responsiveness (no hidden 400ms startup freeze; F10-tunable if desired)
    int auto_freerun_idle_decay_ticks = 0;   // v5.66: 0 = disabled (no hidden 2s idle re-lock; F10-tunable if desired)
    int gate_wall_climb_to_a_tap = 0;    // v5.63: 0 = LT/RT + stick transitions naturally into wall-grabs/climbs on parabola (1 = gate wall climb to A tap)
    int wall_entry_grab_ticks = 22;      // ~0.36s: (LT|RT)+A tap wall-entry grab window (LT=lower ledge, RT=higher ledge; X Freeform cancels)
    int wall_catch_guard_ticks = 3;      // v5.96 (Pass 82, ~50ms): crisp catch-bounce guard on wall hang (cleared instantly by stick dip, flick, or A eject!)
    int quick_trick_tap_ticks = 14;      // v4.47 (~0.23s): (LT|RT)+tap LB/RB Quick-Flip / Quick-Vault window on ground/walls/air
    int a_hold_force_foot_ticks = 12;    // ~0.20s: holding (LT|RT)+A >= this goes straight into Force-Foot (zero jump!); < this on release = Jump/Wall-Entry tap
    int lock_pulse_ticks = 8;            // raw-LT pulse duration on Target Lock toggle
    int combat_hold_ticks = 180;         // ~3.0s combat layer timer refreshed on combat aliases
    int disable_stumble = 1;             // 1 = block roof-edge hangknee stumble (CT #13 @ +0x06D26E4, clean dtor exit +0x06D27CB)

    // [Targeting] - LT Closest-in-Path vs RT Far+Up & Restored 2x Wall-Run/Eject Reach
    int parkour_context = 1;
    int bypass_parkour_splines = 0;
    int unlock_diagonal_wall_eject = 1;
    float wall_eject_max_ground_drop = 4.50f; // v6.03: max safe ground drop (m) for untargeted leap-to-feet wall eject when looking outward
    float lt_max_close_dist = 3.60f;
    float lt_jump_dist = 2.65f;          // v5.94: Close step-by-step LT jog/mini-hop/beam span D (m) — hits every step in-between vanilla!
    float lt_jump_peak = 0.62f;          // v5.94: Compact LT jog/mini-hop apex height h_peak (m)
    float rt_jump_dist = 5.40f;          // v5.94: Athletic post-vanilla RT jump span D (m) — skips Step 1 -> Step 2 when capable!
    float rt_jump_peak = 1.18f;          // v5.94: Athletic RT apex height h_peak (m)
    float cam_neutral_deg = -5.0f;       // v4.35: resting 3rd-person follow-cam pitch offset (deg; matches lower 9403 PivotZ=0.84 / Tilt=0.375)
    float cam_up_deg = 8.0f;             // v4.35: eff_deg >= +CamUpDeg -> Band UP (wider upward jump registration!)
    float cam_down_deg = 20.0f;          // v4.35: eff_deg <= -CamDownDeg -> Band DOWN (slight downward tilt stays FWD; deliberate look-down drops!)
    float cam_ref_height = 1.25f;        // chest/shoulder ray origin height (m) for 3D elevation matching
    float bar_grab_min_dz = 1.10f;       // min dz (m) for 0x1000 beam to auto-grab as overhead swing bar
    float max_real_target_horiz = 5.80f; // v4.38: natural 5.80m RT rooftop base (5.30m LT & walls; swing +0.25m=6.05m; deep drops <= 7.5m)
    float max_real_target_up_dz = 4.20f; // real-origin upward reach cap (m)
    float max_coupled_target_reach = 5.85f; // v4.38: coupled reach cap (horiz + up_w*pos_dz - drop_w*drop <= cap; +0.40m RT swing)
    float primary_cone_deg = 18.0f;      // v4.76: synced with INI (tight L3 ground/NSO primary aim half-angle)
    float fallback_cone_deg = 46.0f;     // v4.76: synced with INI (L3 ground/NSO fallback aim half-angle)
    float passive_edge_cone_deg = 16.0f; // v4.76: synced with INI (passive auto-freerun primary cone when AutoJump=1)
    float passive_edge_fallback_deg = 34.0f; // v4.76: synced with INI (passive auto-freerun fallback cone when AutoJump=1)
    float lt_drop_arc_pop_height = 0.00f;// v5.02 ([A-09]): default 0.00m (eliminates upward float-hop on LT ledge drops; F10-tunable!)
    float open_lt_impulse_scale = 0.58f; // v5.02 ([A-09]): fallback LT open-leap scale
    float open_rt_impulse_scale = 0.92f; // v5.02 ([A-09]): fallback RT open-leap scale
    float jump_arc_play_rate = 1.00f;    // v5.63: natural 1.00x default pace (F10-tunable 0.75..1.75)
    float dive_arc_play_rate = 1.00f;    // v5.63: natural 1.00x Dive-to-Hang pace (F10-tunable)
    float rt_block1_fwd_max = 4.20f;     // v4.34: expanded RT Block 1 & NSO Run (search_mode=4) forward AABB max (sees Step 1 + Step 2 together!)
    float rt_block1_up_max = 2.60f;      // v4.33: expanded RT Block 1 & NSO Run (search_mode=4) upward AABB max (vanilla 1.30m hid Step 2/chimneys!)
    float cam_down_box_min_z = -9.00f;   // v4.34: steep CAM_BAND_DOWN AABB z_min floor (vanilla -5.00m clipped chimneys >5m below high roofs!)
    float rt_wallrun_play_rate = 1.00f;  // v5.63: natural 1.00x upward wallingfront ClimbPlayRate (F10-tunable)
    float swing_far_dist = 0.65f;        // v4.38: natural RT swing-peak forward shift (tamed from 1.15m to stop 6.6m warp slingshots)
    float swing_far_height = 0.35f;      // v4.38: natural RT swing-peak upward shift (tamed from 0.55m; CAM_BAND_UP stays 0/0 + #142)
    float ground_wall_bump_max_dist = 0.85f;    // v4.96: max ground sprint wall-bump scan distance (m; vanilla 2.00m, clamped 0.25..2.00)
    float ground_wall_bump_offset = 0.20f;      // v4.96: ground wall-bump push-off standoff (m; vanilla 0.40m, clamped 0.05..0.40)
    float air_wall_rebound_min_speed = 6.50f;   // v4.96: min horiz impact speed (m/s) for mid-air wall bounce-off (vanilla 2.00; 0=never bounce)
    float air_wall_rebound_max_angle_deg = 25.0f; // v4.96: max head-on impact angle (deg) for mid-air wall bounce-off (vanilla 60.0)
    int jump_takeoff_selector = 1;              // v5.58: contextual Stride (0) vs Two-Foot (1) takeoff selector at +0x0BBCD3E (0=vanilla)
    int dynamic_head_lookat = 1;                // v5.68 (Clean Pass 3): Dynamic Idle-vs-Input HumanLookAt Head/Eye tracking (0=vanilla, F10-toggleable)

    // [Swing] - Unified Free-Hang Bar Swing (v4.51 Disciplined Hold/Release + Calibrated 3-Signal Flick Ejects)
    int swing_enable = 1;
    int swing_require_stick_release = 0;    // 0 = arms swing immediately on catch (Step 5 target-only + min_hold=8t prevent accidental catapults!)
    int swing_min_hold_ticks = 8;           // v5.70 (~0.13s): crisp catch follow-through minimum (responsive bar-swing ejects!)
    int swing_tap_hold_ticks = 10;          // ~0.17s: bar button release < this = instant Tap eject; >= this = Hold modifier (release cancels)
    float swing_takeoff_stick_min = 0.55f;  // v5.70: responsive stick push threshold for bar-swing target release & hold_360
    int swing_coords = 1;
    int allow_stand_on_poles = 1;
    float swing_side_deg = 180.0f;
    float swing_back_deg = 135.0f;
    float self_swing_dist = -1.0f;
    float self_swing_height = 0.0f;

    // [Flips] - Layer 4 ((LT|RT)+LB: X=Flip1, Y=Flip2, B=Flip3)
    uint32_t flip1_alias = ALIAS_HOST_F3_96;  // #96 Compact Front Flip
    uint32_t flip2_alias = ALIAS_HOST_F2_95;  // #95 Extended Power Flip
    uint32_t flip3_alias = ALIAS_HOST_F1_27;  // #27 Standing / Aerial Flip (Stage 3 donor swappable)
    float standing_flip_horiz_scale = 0.22f;
    float standing_flip_pop_height = 0.72f;
    float standing_flip_vis_sec = 0.62f;
    float small_open_flip_vis_sec = 0.72f;
    float far_open_flip_vis_sec = 0.82f;
    float short_arc_pop_max_height = 1.10f;
    float short_arc_pop_zero_horiz = 4.20f;
    float short_arc_min_air_sec = 0.72f;    // v4.50: weighted hang-time for short-space flips (prevents sped-up spinning)
    float flip_max_play_rate = 1.15f;       // v6.17 (Pass 96H): Snappy athletic flip tempo (Backflip 1.31s auto-scales +20% to complete cleanly!)
    float flip_entry_seek_sec = 0.00f;
    int frame0_flip_cut_flags = 0;           // v6.18 (Pass 96L): 0 = smooth eased 0.15s AROLLBROLL cross-fade on all Naoe Flips (Vault/Swing/Jump/Eagle -> Flip!)
    int align_wall_rebound_facing = 1;
    float wall_open_min_horiz = 5.50f;
    float midair_flip_min_rem_sec = 0.28f;  // v4.47: minimum remaining active spline time (s) for safe mid-air flip hot-swap

    // [Vaults] - Layer 5 ((LT|RT)+RB): Pure Design 2 Direct Ground/Roof-Lip & Air-Contact HumanVault Tuning (v5.44)
    float vault_play_rate = 1.32f;             // v6.17 (Pass 96H): Boosted crisp 1.32x vault cadence across ALL running types (RT, LT & Roam; F10-tunable!)
    float vault_wide_ledge_pass_dist = 0.85f;  // Wide-wall 180 back-lip passover distance (m)
    float vault_land_height = 2.75f;           // Smooth Vault Ground Landing max drop height (m)
    float momentum_land_max_height = 4.75f;    // v5.38 ([A-23]): Moving LT/RT impact-momentum crouch-shuffle landing max drop height (m; 0=off)
    float shuffle_min_drop_height = 3.00f;     // v6.13 (Pass 95C-3): Min drop height (m) for heavy crouch-impact landing (eliminates routine jump ground-shake & speed drop!)
    float vault_landing_far_dist = 0.00f;      // Manual Jump-Intercept RT forward query shift (m)
    float vault_landing_far_height = 0.25f;    // Manual Jump-Intercept RT vertical query shift (m)
    float vault_landing_low_dist = 0.00f;      // Manual Jump-Intercept LT forward query shift (m)
    float vault_landing_low_height = -0.35f;   // Manual Jump-Intercept LT downward query shift (m)
    int vault_variant_tap_ticks = 18;          // (~300ms): Hold RB/LB first + tap/release face (< this) -> variant 1/2/3
    int vault_air_timing_ticks = 45;           // (~750ms): Mid-air RB contact-vault arrival window (+0x06D3CB0)
    int vault_grab_gate_ticks = 14;            // (~233ms): Entry->Exit passive auto-grab gate (0 on lip_fall & JI!)
    float vault_jump_interrupt_pop = 1.15f;    // Mid-Vault A/X Jump Intercept pop scale above lip (m)

    // [CapsuleTuck] - Shared Havok PhysMover Capsule Tuck for Flips & Option-B Vaults
    int enable_tuck_capsule = 1;
    float tuck_capsule_height = 1.08f;
    float tuck_capsule_radius = 0.28f;
    float tuck_bottom_lift = 0.62f;
    float tuck_open_release_shift = 0.12f;
    int suppress_midair_graze = 1;
    float graze_resume_tau = 0.84f;

    // [Roll] - L3 Tap Ground Roll & Hold Breakfall Landing Roll (Pass 93: full 1.000s upright ACU #5851 rolls!)
    uint32_t roll_alias = 0x010AD729u;         // vanilla standing/fallback roll
    uint32_t roll_alias_lt = 0x010AD72Bu;      // staged LT / flip mini-roll (#4749, 1.000s upright ACU #5851, 2.25m)
    uint32_t roll_alias_rt = 0x010ADBF9u;      // staged RT sprint roll (#4, 1.000s upright ACU #5851, 2.60m)
    uint32_t roll_alias_walk = 0x082FB27Cu;    // walk/jog exit (vanilla roll)
    int roll_lt_body_ticks = 56;               // 56t @ 1.35x - 2t seek = 39t (0.650s -> clip t=0.928s upright!)
    int roll_rt_body_ticks = 56;               // 56t @ 1.35x - 2t seek = 39t (0.650s -> clip t=0.928s upright!)
    float roll_lt_play_rate = 1.35f;           // v6.10 (Pass 95A): Slightly snappier 4-step roll pace (0.650s upright finish)
    float roll_rt_play_rate = 1.35f;           // v6.10 (Pass 95A): Slightly snappier 4-step roll pace (0.650s upright finish)
    int roll_gait_hold_ticks = 8;
    int roll_ignore_bump = 1;
    float roll_edge_hang_min_drop = 2.75f;     // v5.34 ([A-24]): >= min_drop rolls into 180-deg lip grab (DoDropToHang); < min_drop smooth roll-to-landing blend (0=off)
    float roll_entry_seek_sec = 0.05f;         // v6.07 (Pass 93): Trim 50ms lead-in straight into ACU #5851 athletic shoulder tuck

    // [Crouch] - Pass 93 Complete Arno Crouch Set (6 verified dead 10295 slots, native infinite loop + real 90/180 step-turns!)
    uint32_t crouch_alias_idle = 0xE07D49C1u;      // #19 Arno IdleCr (2.667s, native 10295 Loop=0, BlendIn=0.14s)
    uint32_t crouch_alias_walk = 0x06E89D6Au;      // #14 Arno WalkCr (2.800s seamless 3-cycle, native 10295 Loop=0, BlendIn=0.14s)
    uint32_t crouch_alias_turn_l90 = 0xE07D49BEu;  // #17 Arno PlantTurnLt90 (0.433s, BlendIn=0.08s)
    uint32_t crouch_alias_turn_r90 = 0xE07D49C5u;  // #18 Arno PlantTurnRt90 (0.433s, BlendIn=0.08s)
    uint32_t crouch_alias_turn_l180 = 0x01BC382Du; // #2924 Arno PlantTurnLt180 (0.467s, BlendIn=0.08s)
    uint32_t crouch_alias_turn_r180 = 0x0EED4215u; // #16 Arno PlantTurnRt180 (0.467s, BlendIn=0.08s)
    float crouch_rate_walk = 0.90f;                // v6.10 (Pass 95A): ~1.85 m/s brisk stealth walk at gentle stick
    float crouch_rate_jog = 1.30f;                 // v6.10 (Pass 95A): ~2.67 m/s agile Unity crouch jog at full stick
    float crouch_rate_sprint = 1.55f;              // v6.10 (Pass 95A): ~3.18 m/s fast crouch hustle with A held
    float crouch_cancel_delay_sec = 0.20f;
    int crouch_stop_flags = 0;                     // 0 = smooth 10295 skeletal cross-fade on crouch stop/idle/stand-up
};

struct alignas(16) RuntimeState {
    // Core engine pointers captured by hooks
    uint32_t pEntity = 0;
    uint32_t pPlayerActionComp = 0;
    uint32_t pPlayerHuman = 0;
    uint8_t pause_f = 0;

    // Raw controller / KBM capture buffers
    uint8_t bind_capture[16] = {};
    uint8_t raw_act[16] = {};
    uint8_t kbm[256] = {};

    // Engine movement state flags (updated by hooks)
    uint8_t on_hang_f = 0;
    uint8_t on_hang_free_f = 0;
    uint8_t on_hang_wall_f = 0;
    uint8_t on_vault_f = 0;
    uint8_t on_ground_f = 1;
    uint8_t on_nso_f = 0;
    uint8_t on_air_f = 0;
    uint8_t on_hide_f = 0;                // v4.77: 1 while inside AssassinTaskHayStack (+0x1718470) or AssassinTaskKiosk (+0x1716520)
    uint8_t nso_idle_f = 0;

    // v4.77: Tick-stamped ring buffer of horizontal round swing poles converted by #24 pole_to_beam (+0x1548925)
    Vec4 converted_pole_pos[16] = {};
    uint32_t converted_pole_tick[16] = {};
    uint8_t converted_pole_valid[16] = {};
    uint8_t converted_pole_head = 0;

    // v4.0 Explicit Layer, Trick, Vault, Freeform & Swing State
    uint8_t active_layer = LAYER_ROAM;
    uint8_t freeform_enable = 0;          // CT #05: (LT|RT)+X held
    uint8_t forced_step_enable = 0;       // (LT|RT)+A held: foot landings over grabs
    uint8_t v4_vanilla_target_f = 0;      // LT+RT Chase / Combat / Roam -> 100% vanilla targeting
    uint8_t v4_selected_trick = TRICK_NONE;
    uint8_t last_trig_mode = 0;                   // 0=none, 1=LT, 2=RT (last single-trigger mode physically held)
    uint8_t last_trig_grace_ticks = 0;            // 15-tick (~250ms) grace after releasing LT/RT for RB/LB trick tap-release
    uint8_t bar_pending_eject_a_ff = 0;           // remembers A+RB Force-Foot composition across min_hold swing buffer
    uint8_t swing_charge_kind = SWING_NONE;
    uint8_t swing_force_grab_latch = 0;
    uint8_t swing_force_foot_latch = 0;
    uint8_t swing_horse_flip_latch = 0;
    uint8_t swing_horse_flip_perch_latch = 0;
    uint8_t swing_freeform_latch = 0;
    uint8_t swing_vault_latch = 0;        // v4.55 Pass A: carries native 0x02 vault_enable across bar detach
    uint8_t swing_block_180_f = 0;
    uint8_t free_hang_swing_armed = 0;    // v4.18: 0 = pull-up/climb passthrough while LS pushed on catch; 1 = Swing armed (LS neutral)
    uint8_t swing_diag_ticks = 0;         // v4.18: max 3-tick single-shot TTL for swing_diag_f (prevents #37 matrix-freeze ghost!)
    uint8_t allow_open_hang_eject_f = 0;  // v5.63: 1 ONLY on manual A jump / X Freeform / LB Flip (blocks blind open-air wall & swing yeets!)
    uint16_t swing_hold_ticks = 0;
    uint8_t bar_roam_jump_latch = 0;
    uint8_t bar_btn_active = 0;
    uint16_t bar_btn_down_ticks = 0;
    uint8_t bar_btn_carried_in = 0;
    uint8_t bar_btn_combo_used = 0;
    uint8_t bar_pending_eject_kind = SWING_NONE;
    uint8_t bar_pending_eject_perch = 0;
    uint8_t x_prev_down = 0;
    uint8_t lb_prev_down = 0;
    uint8_t rb_prev_down = 0;
    uint32_t quick_trick_rng = 0x5A3C91E7u;
    uint32_t last_fg_log_tick = 0;
    uint32_t last_breakfall_log_tick = ~0u; // v4.22: 30-tick (~0.5s) throttle for breakfall_jumpfalling01 / breakfall_tr_hang spam
    uint32_t last_wallrun_log_tick = ~0u;   // v4.22: 45-tick (~0.75s) throttle for [WALLRUN_RT] ClimbPlayRate spam
    uint32_t last_wall_rebound_log_tick = ~0u; // v4.96: 20-tick (~0.33s) throttle for [WALL_REBOUND] diagnostics
    uint32_t last_swing_180_block_tick = ~0u;  // v5.25: 20-tick (~0.33s) throttle for [SWING_WALL_GUARD]/[SWING_180] wall-guard log
    float ground_wall_bump_dist = 0.85f;    // v4.96: clamped ground wall-bump scan distance synced for #173 (+0x15DAD85)
    float ground_wall_bump_off = 0.20f;     // v4.96: clamped ground wall-bump push-off standoff synced for #174 (+0x05E4483)
    uint8_t wallrun_boost_active = 0;
    uint8_t wallrun_rate_pending = 0;
    uint8_t wallrun_rate_age = 0;
    uint8_t stick_parkour_pushed_f = 0;
    uint8_t wall_climb_gated_f = 0;       // 1 = on-foot auto-freerun blocks passive wall grabs (steps/hops still free)
    uint8_t wall_entry_active_f = 0;      // 1 = (LT|RT)+A tap wall-entry grab active (LT=lower ledge, RT=higher ledge)
    uint8_t allow_untargeted_edge_leap_f = 0; // v5.63: 1 ONLY on manual A-tap / X Freeform / LB Flip (ZERO passive open-air leaps!)
    uint8_t nso_open_edge_leap_f = 0;     // v4.31/v4.33: 1 = RT / Force-Grab / Freeform / A-tap / Trick moving on NSO -> search_mode=0 & open_jump_type=0 (#10/#11)
    uint8_t rt_block1_expand_f = 0;       // v4.33/v4.34: single-shot flag for #138 (+0x154670E) expanding player RT search_mode=4 box_max (Block 1 & NSO Run)
    uint8_t rt_block1_multi_f = 0;        // v4.34: single-shot flag for #139 (+0x1547621) unlocking multi-candidate loop in RT Block 1
    uint8_t down_box_expand_f = 0;        // v4.34/v4.37: single-shot flag for #140/#141 (+0x1546836/+0x1546921) SM0/SM1 box_min
    uint8_t up_box_expand_f = 0;          // v4.37: single-shot flag for #142 (+0x1546873) expanding CAM_BAND_UP SM0 box_max.z -> 4.45m
    uint8_t hang_sm0_box_f = 0;           // v4.37: 1 = hanging (wall/swing) + UP/DOWN -> #140/#142 verify player origin & expand box
    uint8_t sm0_box_hit_f = 0;            // v4.37: scratch bool returned by PrepareSearchMode0BoxHelper for #140/#142
    uint8_t block_edge_prime_loop_f = 0;  // v4.16: 1 = passive ground parkour hold -> skip Action 0x3F EnterJumpImpulsion crouch-prime (+0x15DB9C5 -> +0x15DBA0E)
    uint8_t auto_bar_grab_ticks = 0;      // air latch: camera-forward overhead bar target -> natural free-hang swing entry
    uint8_t auto_bar_perch_ticks = 0;     // air latch: camera-up overhead bar/pole target -> land perched on top
    uint32_t last_target_log_hash = 0;
    uint32_t last_target_log_tick = 0;
    uint32_t last_vault_deny_hash = 0;
    uint32_t last_vault_deny_tick = 0;
    uint32_t census_solve_seq = 0;        // v4.25: monotonic logged solve id for ACR_WorldCensus.csv
    uint32_t last_census_tick = 0;
    uint32_t last_census_hash = 0;
    uint8_t census_header_written = 0;
    uint8_t seq_header_written = 0;
    uint8_t anim_header_written = 0;
    uint32_t seq_id = 0;                  // v5.54: monotonic parkour sequence ID linking SequenceTrace & AnimTiming
    uint16_t seq_step = 0;                // v5.54: clip/handoff step index within current sequence
    uint16_t seq_idle_gnd_ticks = 0;      // v5.54: consecutive idle grounded ticks before opening a new seq_id
    uint8_t seq_prev_state = 0;           // v5.54: previous state enum (0=GND,1=NSO,2=AIR,3=VAULT,4=HANG_W,5=HANG_F,6=WALLRUN)
    uint8_t seq_prev_wall_contact = 0;    // v5.54: rising-edge detector for mid-air/vault Havok wall/ceiling contact (0x0C)
    uint8_t anim_track_active = 0;        // v5.54: 1 while Channel-0 clip timing is open
    uint8_t anim_track_sample_pending = 0;
    uint8_t anim_track_state = 0;
    uint8_t anim_track_mode = 0;          // 0=ROAM, 1=LT, 2=RT, 3=CHASE, 4=COMBAT
    uint8_t anim_track_mech = 0;          // classified mechanic bucket for pacing analysis
    uint8_t anim_track_rate_owner = 0;    // active playrate owner bucket
    uint32_t anim_track_seq_id = 0;
    uint16_t anim_track_step = 0;
    uint32_t anim_track_alias = 0;
    uint32_t anim_track_rva = 0;
    uint32_t anim_track_start_tick = 0;
    uint32_t anim_track_start_ms = 0;
    uint32_t anim_track_prev_end_ms = 0;
    uint32_t anim_track_gap_ms = 0;
    float anim_track_raw_dur_ms = 0.0f;
    float anim_track_start_t_ms = 0.0f;
    float anim_track_rate_start = 1.0f;
    float anim_track_rate_end = 1.0f;
    float anim_track_x0 = 0.0f;
    float anim_track_y0 = 0.0f;
    float anim_track_z0 = 0.0f;
    float anim_track_hspd0 = 0.0f;
    float anim_track_hspd_peak = 0.0f;
    uint32_t anim_track_act_oid = 0;      // v5.92 (Pass 78): live Action ObjectID from AnimActionPlayer (+0x2A8 -> +0x1C)
    uint32_t anim_track_anim_oid = 0;     // v5.92 (Pass 78): dominant playing .Animation Record ID (Handle + 0x0C)
    uint32_t anim_track_anim_oid2 = 0;    // v5.92 (Pass 78): 2nd blended .Animation Record ID (if blending)
    uint8_t anim_track_anim_slot = 0;
    uint8_t anim_track_anim_cnt = 0;
    float anim_track_anim_w = 0.0f;
    float anim_track_anim_w2 = 0.0f;
    char anim_track_extra_ch[64] = {};    // v5.92 (Pass 78): secondary channels & blend-stack nodes snapshot
    uint16_t anim_rec_watch_ticks = 0;    // v5.92 (Pass 78): 180t (3.0s) post-vault 60Hz [ANIM_REC] X-Ray watch window
    uint32_t anim_rec_last_hash = 0;      // v5.92 (Pass 78): dedup hash so [ANIM_REC] fires on EVERY clip/slot/stack/channel change!
    float last_applied_play_rate = 1.0f;  // v5.54: exact Layer-0 play rate last written by SafeSetLayerPlayRate
    float last_qshift_d = 0.0f;           // v4.25: active spatial query origin forward shift (m)
    float last_qshift_h = 0.0f;           // v4.25: active spatial query origin vertical shift (m)
    uint32_t last_qshift_tick = ~0u;

    // v4.15 Asymmetric B<->A modifier flip & read-only wall-stick velocity calibration telemetry
    uint8_t last_win_is_grab_f = 0;       // 1 if last ranked winner was a hand-grab (prevents killing A fallback grab in mid-air)
    uint8_t last_win_valid = 0;           // 1 if last_win_pos holds a recent ranked winner
    Vec4 last_win_pos = {};               // World position of last ranked winner
    uint32_t last_win_tick = 0;           // Tick when last_win_pos was recorded
    uint8_t b_recent_ticks = 0;           // ~0.50s memory of B Force-Grab (for B->A skip-Point-1 flip)
    uint8_t a_recent_ticks = 0;           // ~0.50s memory of A Force-Foot (for A->B catch-same-object flip)
    uint8_t b_to_a_skip_ticks = 0;        // ~0.50s window skipping Point 1 after B->A flip
    Vec4 b_to_a_skip_pos = {};            // Point 1 world pos skipped on B->A flip
    uint8_t a_to_b_same_obj_ticks = 0;    // ~0.50s window prioritizing Object 1 as grab after A->B flip
    Vec4 a_to_b_obj_pos = {};             // Object 1 world pos prioritized for grab on A->B flip
    float wall_stick_hx[4] = {};          // 4-frame stick X ring buffer (3-signal flick detector & [STICK_CAL])
    float wall_stick_hy[4] = {};          // 4-frame stick Y ring buffer (3-signal flick detector & [STICK_CAL])
    uint8_t wall_stick_hpos = 0;
    uint8_t wall_stick_hcnt = 0;
    uint32_t last_stick_cal_log_tick = 0;
    float prev_stick_x = 0.0f;            // v4.51: previous tick raw stick X (seeds ring buffer cleanly on wall/bar catch!)
    float prev_stick_y = 0.0f;            // v4.51: previous tick raw stick Y
    float cal_flick_vel_eff = 0.0f;       // v4.51: active per-player calibrated flick velocity threshold (0 = use INI seed)
    float cal_push_samples[32] = {};      // v4.51: ring buffer of smooth climb push d3 peaks
    uint8_t cal_push_cnt = 0;
    uint8_t cal_push_pos = 0;
    float cal_flick_samples[16] = {};     // v4.51: ring buffer of confirmed flick d3 peaks
    uint8_t cal_flick_cnt = 0;
    uint8_t cal_flick_pos = 0;
    uint16_t cal_guided_ticks = 0;        // v4.51: F9 5-second (300-tick) guided calibration countdown
    uint8_t cal_sample_cooldown = 0;      // v4.51: per-burst sample debounce (8 ticks)
    float cal_last_p90_push = 0.63f;      // v4.51: last computed p90 smooth push
    float cal_last_p25_flick = 0.92f;     // v4.51: last computed p25 sharp flick
    float cal_last_logged_eff = 0.0f;     // v4.51: throttle calibration log lines to >= 0.02 changes

    // Hook-shared ABI flags (referenced directly by verified x86 trampolines)
    uint8_t vault_enable = 0;
    uint8_t dive_beam_enable = 0;
    uint8_t dive_beam_far_enable = 0;
    uint8_t vault_landing_far_enable = 0;
    uint8_t disable_ledge_grab_enable = 0;
    uint8_t forced_ledge_grab_enable = 0;
    uint8_t wall_collision_catch_enable = 0;
    uint8_t block_passive_breakfall_f = 0; // v4.46: 1 on bare LT/RT without B -> strictly B-only mid-air breakfall!
    uint8_t disable_stumble_f = 1;
    uint8_t block_air_tackle_f = 0;
    uint8_t b_drop_hold_f = 0;
    uint8_t force_outer_hang_180_f = 0;
    uint8_t vault_inner_ledge_enable = 0;      // v4.55 Pass A: per-tick gate for #162 (+0x15901FB) -> vault_inner_ledge_f
    uint8_t vault_inner_ledge_f = 0;
    uint8_t vault_wide_blocked_f = 0;
    uint8_t coords_mod_f = 0;
    uint8_t vault_landing_far_f = 0;
    uint8_t vault_landing_low_enable = 0;      // v4.55 Pass A: per-tick gate for +0x16F8566 -> vault_landing_low_f
    uint8_t vault_landing_low_f = 0;           // v4.55 Pass A: Phase-2 LT Hub low-landing coords shift latch
    uint8_t vault_to_fall_f = 0;               // v4.55 Pass A: static lip-fall no-auto-grab gate (+0x0683980)
    uint8_t vault_land_smooth_f = 0;           // v5.33 ([A-22]): dedicated Smooth Vault Ground Landing flag across ALL vault exits (#169/#170; decoupled from vault_to_fall_f!)
    uint8_t momentum_land_smooth_f = 0;        // v5.38 ([A-23]): 1-shot #169 -> #170 impact-momentum landing bridge for moving LT/RT drops <= MomentumLandMaxHeight
    uint8_t vault_crouch_shuffle_handoff_ticks = 0; // v5.38 ([A-23]): CleanMount -> HumanGround 0x0E handoff window forcing unmirrored footl Arno crouch-shuffle (0x0D9971FB / 0x0D9971F9)
    uint8_t vault_crouch_shuffle_style = 0;    // v5.38 ([A-23]): latched vault style (1..3) for [VAULT_SHUFFLE_HANDOFF] telemetry across CleanMount
    uint8_t vault_strip_roll_tr_ticks = 0;     // v5.93 (Pass 79): strips stale HumanGround PassoverToRoll 0x082FB27C (GF#6279, HipsZ=+0.27m) explicit transition on next MoveCycle/Stop!
    uint8_t ezio_fse_entry_seen_ticks = 0;     // v5.38 ([A-23]): dedupes vanilla Ezio *_tr_freestep_entry_* -> 0x0D9971FB/FC double crouch-shuffle
    uint8_t shuffle_runout_phase = 0;          // v5.58 ([A-23]): 0=off, 1=rebalance 0x6D200160/61 weights, 2=crouch-absorb (10t), 3=smooth 0x6D200162/63 stride-out (7t)
    uint8_t shuffle_runout_ticks = 0;          // v5.58 ([A-23]): tick counter for active shuffle_runout_phase
    uint8_t shuffle_runout_foot_r = 0;         // v5.58 ([A-23]): 0=Left (0x6D200160/62), 1=Right (0x6D200161/63)
    uint8_t shuffle_bypass_blend_ticks = 0;    // v5.58 ([A-23]): short AutoBlend-on-loco grace after low-drop bypass or earned run-out exit
    uint8_t air_z_tracked_f = 0;               // v5.58 ([A-23]): 1 once air_entry_z / air_peak_z captured for current airborne span
    uint8_t last_jump_was_flat_open_f = 0;     // v5.58: 1 when airborne span launched from flat-ground running open jump (gates unearned crouch-shuffle)
    float air_entry_z = 0.0f;                  // v5.58 ([A-23]): player Z at airborne entry
    float air_peak_z = 0.0f;                   // v5.58 ([A-23]): highest player Z reached during airborne span
    float shuffle_runout_drop = 0.0f;          // v5.58 ([A-23]): effective drop height (m) for Phase-1 crouch weight rebalance
    uint8_t vault_from_roof_lip_f = 0;         // v5.06 (Design 2): 1 when current HumanVault started from TryDirectRoofLipVaultHelper (edge drop-off)
    uint8_t vault_direct_valid_f = 0;          // v5.06 (Design 2): 1 when EnterHumanVaultDirectFromGround cached true lip/fwd (survives 0xFB8A40 miss!)
    uint32_t vault_direct_enter_tick = 0;      // v5.07: tick_counter when EnterHumanVaultDirectFromGround armed (protects 1-frame ATG::OnExit handoff)
    Vec4 vault_direct_lip = {};                // v5.06 (Design 2): cached lip world pos for direct ground/roof-lip vault
    float vault_direct_fx = 0.0f;              // v5.06 (Design 2): cached unit forward X for direct ground/roof-lip vault
    float vault_direct_fy = 1.0f;              // v5.06 (Design 2): cached unit forward Y for direct ground/roof-lip vault
    uint8_t vault_phase0_glide_active = 0;     // v5.06 (Design 2): 1 during grounded Phase-0 hand-plant glide inside HumanVault (ZERO HumanInAir!)
    uint8_t vault_phase0_ticks = 0;            // v5.06 (Design 2): elapsed ticks in Phase-0 hand-plant glide
    uint8_t vault_phase0_max_ticks = 0;        // v5.06 (Design 2): target duration ticks (5..12t) for Phase-0 hand-plant glide
    uint32_t vault_phase0_last_tick = 0;       // v5.06 (Design 2): single-step-per-frame dedup for Phase-0 glide
    Vec4 vault_phase0_start = {};              // v5.06 (Design 2): starting foot pose for Phase-0 glide
    Vec4 vault_phase0_lip = {};                // v5.06 (Design 2): target obstacle lip pose for Phase-0 glide
    uint8_t v4_native_vault_armed_ticks = 0;   // v4.55 Pass A: Phase-1 native 0x02 entry window (ground/NSO/wall/swing)
    uint8_t v4_native_vault_active_ticks = 0;  // v4.55 Pass A: Phase-2 Hub linger grace while on_vault_f transitions
    uint8_t v4_vault_variant = 0;              // v4.55/v4.65: 0=random, 1=X (Monkey 0x09A0A7E1), 2=B (Reverse 0x09A0A7E2), 3=Y (RollVault 0x01B70FA9)
    uint8_t v4_vault_rng_idx = 0;              // v4.65: round-robin/random selector for bare RB tap across 3 vault animations
    uint8_t vault_mirror_f = 0;                // v5.73 ([B-13]): 0=standard, 1=mirrored L/R (Dash/360 locked Entry->Over->Exit)
    uint8_t vault_mirror_locked_f = 0;         // v6.17 (Pass 96A): 1 once Entry/Over locks L/R mirror side for this vault (survives VAULT_AIR_ARRIVE reset!)
    uint8_t vault_mirror_alt_toggle = 0;       // v5.73 ([B-13]): straight-on L/R alternation toggle when approach is dead-center
    uint8_t v4_vault_entry_rt = 0;             // v4.55 Pass A: trigger mode at entry (0=LT, 1=RT)
    uint16_t rb_x_down_ticks = 0;              // v4.55 Pass A: Hold RB + Tap X (< VaultVariantTapTicks) vs Hold X (Freeform)
    uint16_t rb_b_down_ticks = 0;              // v4.55 Pass A: Hold RB + Tap B (< VaultVariantTapTicks) vs Hold B (Grab/180)
    uint16_t rb_y_down_ticks = 0;              // v4.55 Pass A: Hold RB + Tap Y (< VaultVariantTapTicks)
    uint8_t v4_air_vault_timing_ticks = 0;     // Mid-air & bar-swing RB contact-vault window (+0x06D3CB0 or touchdown fallback)
    uint8_t air_rb_fresh_f = 0;                // 1 while a fresh mid-air RB / RB+X/B/Y press is held (0ms hold-into-lip HumanVault conversion; zero carry-in!)
    uint8_t vault_commit_pulse_f = 0;          // v4.55 Pass A2: pulsed by #141 on 0x02 commit -> arms vault_grab_gate_ticks immediately
    uint8_t vault_grab_gate_ticks = 0;         // v4.55 Pass A2: Entry->Exit grab buffer gate (blocks RB+B flat 180 rubber-band!)
    uint8_t vault_jump_interrupt_f = 0;        // v4.55 Pass A2/A5: Mid-Vault fresh A press -> upward height leap off obstacle top!
    uint8_t vault_hang_180_latch_f = 0;        // v5.10: Mid-Vault B tap/hold (LT, RT, Chase, or Roam!) -> native +0x0681590 180-deg Vault-to-Hang!
    uint8_t vault_stick_was_pushed = 0;        // v5.27: 1 once Left Stick was pushed during current vault (gates Zone-3 stick-release 180 hang)
    uint8_t vault_release_zone = 0;            // v5.36: Left-Stick release zone (0=none/full clip, 3=51-75% far 180 hang, 4=declined; Zone-1 entry_hang retired!)
    uint8_t vault_stick_rel_ticks = 0;         // v5.30: consecutive neutral-stick ticks inside vault (>=3t debounce kills 1-frame misfires!)
    uint8_t vault_b_entered_held = 0;          // v5.10: 1 if B was already held from RB+B SlideOver entry (guards accidental 180 hang)
    float vault_180_far_dist = 0.0f;           // v5.36: Binary-refined exact far-lip offset for wide-wall 180 hang (0.0m for thin rails & roof lips!)
    uint8_t prev_on_vault_f = 0;               // v4.55 Pass A2: edge detector for entering on_vault_f
    uint8_t vault_a_entered_held = 0;          // v4.55 Pass A2: 1 if A was already held on vault entry (guards RB+A entry release)
    uint16_t vault_a_down_ticks = 0;           // v4.55 Pass A2/A5: tracks fresh mid-vault A tap vs continuous Hold A+LT perch
    uint8_t vault_approach_ticks = 0;          // v4.56: 60t post-commit approach grace so fresh A press arms Jump-Interrupt (0ms!)
    uint8_t vault_touch_ticks = 0;             // v4.56: ticks spent in active HumanVault
    uint8_t vault_over_ticks = 0;              // v4.75: ticks spent in Stage-2 Over (+0x0679DFC) for true 4t (67ms) A jump-cut hand-plant floor
    uint8_t vault_over_started_f = 0;          // v4.75: 1 once Stage-2 Over (+0x0679DFC) started in current HumanVault
    uint8_t vault_context_clip = 0;            // v6.11 (Pass 95C): 0=normal Over (#148/#151/#150), 1=Mantle-Up (#149), 2=Vault-Down/Roof-Lip (Kong #6610 2nd half only; Dash/360 whole clip)
    uint8_t vault_hang_sustain_ticks = 0;      // v5.31: post-hang-mantle forward stick sustain (prevents neutral-stick drop-off & camera stall!)
    uint8_t vault_ji_breakout_fired_f = 0;     // v4.56: one-shot guard for mid-vault Jump-Interrupt
    uint8_t vault_ji_commit_pending_f = 0;     // v4.62: carries early mid-vault A jump-cut across Action 8 -> DoAction8 (#172)!
    uint8_t vault_ji_real_jump_f = 0;          // v4.81: switches #176 VaultJumpCB_Exec (+0x0663783) push 4 -> push 1 (REAL Running Jump!)
    uint8_t vault_rt_carry_f = 0;              // v5.28/v5.29: 1 when RT Vault Carry launches Action 8 with native push 4 -> VAULT_CARRY_ARC Mode 2 (ZERO jump pose!)
    uint8_t vault_rt_carry_style = 0;          // v5.28/v5.29: latched vault style (1=Kong, 2=SlideOver, 3=SkipOver) for B -> C Vault Carry
    uint8_t vault_rt_dive_entry_f = 0;         // v5.47: 1 while RT pre-jump vault takeoff is armed (preserves air-vault window across native JUMP_ARC takeoff!)
    uint8_t vault_rt_dive_ticks = 0;           // v5.29: short TTL (18t) for vault_rt_dive_entry_f so aborted takeoffs never leak stale dive state
    uint8_t vault_chain_pending_ticks = 0;     // Mid-vault RB / RB+X/B/Y chain & Double-Kong retrigger buffer
    uint8_t vault_chain_var = 0;               // 0=random, 1=Monkey(X), 2=Reverse(B), 3=Roll(Y)
    uint8_t vault_chain_rt = 0;                // trigger mode at chain tap (0=LT, 1=RT)
    uint8_t vault_wide_finish_phase = 0;       // Design 2: 0=off, 1=wait Touch #1, 2=Stage-3 Exit, 4=Double-Kong #148 loop, 5=ground-mount pending, 6=natural-fall pending
    uint8_t vault_wide_style = 0;              // 1=Monkey(#6610), 2=Reverse(#220), 3=Roll(#218)
    uint8_t vault_wide_rt = 0;                 // 0=LT, 1=RT flow rate
    uint8_t vault_wide_is_flat_top = 0;        // 0=wide/deep, 1=flat_top, 2=floor_drop, 3=lip_fall
    uint8_t vault_wide_rate_active = 0;        // 1 while Stage-3 has custom play rate active on ActionComp ch0
    uint8_t vault_wide_ji_defer = 0;           // defer cap (6t) for mid-vault manual Jump-Intercept breakout
    uint8_t vault_wide_exit_ticks = 0;         // Phase 2/3/4 tick counter
    uint8_t vault_wide_exit_max_ticks = 0;     // Phase 2/3/4 hard timeout cap
    uint32_t vault_wide_last_tick = 0;         // single-step-per-frame dedup
    uint8_t vault_wide_retrigger_armed = 0;    // 1 when timed flat-obstacle tap queues Double-Kong #148 loop after Touch #1
    uint8_t vault_wide_retrigger_rt = 0;       // Pass-2 trigger cadence (0=LT, 1=RT)
    uint8_t vault_wide_retrigger_done = 0;     // 1-loop guard (set once Kong loop finishes -> drop #6610 or flat run)
    float vault_wide_far_edge_dist = 0.0f;     // verified far-edge distance (1.90m/2.50m/2.95m/3.40m) on flat obstacle
    float vault_wide_target_from_lip = 0.0f;   // probed safe horizontal landing distance past lip (meters)
    float vault_wide_carry_dist = 0.0f;        // active phase forward carry from phase start pose (meters)
    float vault_wide_max_u = 0.0f;             // monotonic progress high-water mark
    float vault_wide_hop_h = 0.0f;             // Phase-4 Double-Kong #148 hand-to-hand lift arc (+0.14m peak)
    float vault_wide_target_z = 0.0f;          // probed surface Z at target_from_lip (lip.z - drop_at_target)
    float vault_wide_slope_dz = 0.0f;          // clamped active phase Z delta (target_z - start_pos.z)
    float vault_wide_fx = 0.0f;                // unit forward X across wide surface
    float vault_wide_fy = 1.0f;                // unit forward Y across wide surface
    Vec4 vault_wide_lip = {};                  // obstacle lip world pos
    Vec4 vault_wide_start_pos = {};            // live Entity pos captured at phase start
    uint8_t vault_anim_hold_ticks = 0;         // holds Action 8 / vault_to_fall for remaining Stage-2 Over ticks (cleared instantly by A jump-cut!)
    uint32_t vault_tr_over_alias = 0;          // Stage-2 Over alias already launched at VAULT_TR_ANIM (+0x06D3D19) -> skip redundant rewind at +0x0679DFC!
    uint32_t vault_tr_over_tick = 0;           // tick_counter when vault_tr_over_alias was submitted
    uint32_t vault_entry_anim_tick = 0;        // tick_counter when vault style was latched
    uint8_t vault_entry_anim_var = 0;          // latched variant (1..3) matching active vault style
    uint16_t on_vault_hold_ticks = 0;          // 120t safety watchdog clearing any stuck on_vault_f
    uint8_t v4_air_vault_touchdown_f = 0;      // marks converted mid-air RB touchdown (1=ground/NSO/wall, 2=bar)
    uint16_t roam_hang_rb_ticks = 0;           // Roam (!LT && !RT) hang RB short tap vs Weapon Wheel hold
    uint8_t roam_hang_rb_wheel_active = 0;     // 1 once Roam hang RB held >= QuickTrickTapTicks (opens Weapon Wheel)
    uint8_t roam_hang_vault_latch = 0;         // Roam wall-hang RB tap -> insta-vault UP onto current wall
    uint8_t roam_bar_vault_latch = 0;          // Roam free-hang bar RB tap -> native #24 pull-up + mid-state passover vault swap (ZERO horse_flip_enable!)
    uint8_t rb_hang_vault_swap_ticks = 0;      // v5.31: Wall-hang RB pull-up FROMAI mantle swap window (0x0106D2C5 -> #149/#151/#150, zero 0x0109BBBD!)
    uint8_t vault_roam_perch_f = 0;            // remembers Roam hang vault-up perch/stand target across on_vault_f
    float drop_height = 0.0f;                  // captured @ +0x06C3751 (HumanInAir drop height) for +0x06C39CB
    uint8_t dive_beam_f = 0;
    uint8_t dive_open_untargeted_f = 0;   // v4.79: 1 during untargeted [OPEN_IMPULSE] / open_fg_carry dive -> keep +0x06D113F wall/ledge catch active!
    uint16_t dive_beam_air_ticks = 0;     // v4.21: air-tick safety timeout for missed/overshot 0x80 dives
    uint16_t dive_beam_ground_ticks = 0;  // v4.22: ground takeoff windup TTL (45 ticks = ~0.75s) prevents stale db=1 on aborted runs
    uint8_t forced_hang_enable = 0;
    uint8_t self_swing_enable = 0;
    uint8_t self_swing_f = 0;
    uint8_t swing_nso_enable = 0;
    uint8_t force_swing_f = 0;
    uint8_t swing_allow_release_f = 0;
    uint8_t instant_swingoff_f = 0;
    uint8_t vanilla_beam_entry_enable = 1;
    uint8_t allow_stand_on_poles_f = 0;
    uint8_t swing_b_vault_f = 0;
    uint8_t swing_self_flip_f = 0;
    uint8_t swing_180_safe_ok = 0;        // v5.25: 1 iff CheckSafeHangBodyClearanceByHumanHelper confirmed open air below hands (unlocks beams/awnings, blocks solid walls!)
    uint8_t swing_diag_f = 0;
    uint8_t swing_launch_latch = 0;
    float swing_angle_rad = 0.0f;
    float swing_back_rad = 2.3561945f;
    float swing_side_rad = 3.14159265f;

    uint8_t force_untargeted_flat_flip_f = 0;
    uint8_t impulsion_bypass_now_f = 0;
    uint8_t ground_sprint_only_f = 0;
    uint8_t lt_jog_lock_f = 0;
    uint8_t ground_smooth_steer_f = 0;    // v5.81: 1 = native HumanGround +0x05C913F on-spot 360-deg turn control & stall disarm
    uint8_t ground_suppress_runstop_f = 0;// v5.77: 1 = clear [MoveInput+0xF9] during stick push / <=4t deadzone crossing (zero 180-reversal brake!)
    uint8_t ground_stick_idle_ticks = 0;  // v5.77: consecutive ground ticks with stick neutral (<=4t grace prevents false RunStop)
    uint8_t a_jump_buffer_ticks = 0;      // v5.88: 14t (~233ms) pre-landing A-tap buffer so jump-to-jump chains fire Frame-0 on touchdown!
    float ground_turn_rate_rad = 15.50f;  // v6.06 (Pass 92): desired native HumanGround on-spot 360-deg turn velocity (rad/s) for current gait
    uint8_t hg_turn_rate_overridden_f = 0;// v5.77: 1 = [hg+0xA30/0xA34] boosted; auto-restores vanilla on combat/crouch/air!
    uint8_t hg_turn_logged_f = 0;         // v5.77: 1 = logged 1-time vanilla baseline [hg+0xA30/0xA34/0xB90]
    uint32_t hg_turn_rate_hg_ptr = 0;     // v5.77: HumanGround* owning saved orig_a30/orig_a34 (cleared on entity change!)
    float hg_turn_orig_a30 = 0.0f;        // v5.77: saved vanilla [hg+0xA30] min angular velocity
    float hg_turn_orig_a34 = 0.0f;        // v5.77: saved vanilla [hg+0xA34] max angular velocity
    float hg_turn_applied_a30 = 0.0f;     // v5.79: last boosted min angular velocity written to [hg+0xA30]
    float hg_turn_applied_a34 = 0.0f;     // v5.79: last boosted max angular velocity written to [hg+0xA34]
    float hg_turn_raw_abs_ang = 0.0f;     // v5.80: latest raw |turn_angle_diff| (rad) captured at +0x5C913F for Walk step-in-place cadence
    uint8_t block_uncommanded_climb_f = 0;
    uint8_t block_passive_ground_mount_f = 0;
    uint8_t block_passive_nso_jump_f = 0;
    uint8_t live_cam_band = 1;            // v4.29: 0=CAM_BAND_DOWN, 1=CAM_BAND_FWD, 2=CAM_BAND_UP (synced in UnityRouterTick)
    uint8_t lt_edge_mode = 0;             // v4.29/v5.67: 0=off, 1=DOWN(1.0m low drop), 2=FWD(3.0m gap), 3=UP(full height +0.35m Z)
    uint8_t parkour_down_edge_hang_f = 0; // v5.04/v5.53: 1 = LT+A Hold Force-Foot sheer-drop (>3.80m) -> fluid roof-lip Action 0x5B hang!
    uint8_t flat_ground_open_jump_f = 0;  // v5.53 ([A-27]): single-shot 1 when #132 launches flat-ground untargeted LT/RT jump -> athletic lift!
    uint8_t diagonal_eject_enable = 0;
    uint8_t rt_vault_convert_f = 0;
    uint8_t stick_pushed_f = 0;
    uint8_t target_rank_mode = 0;         // 0=vanilla, 1=LT close, 2=RT far+up
    uint8_t solve_is_player_f = 0;
    uint8_t skip_submit = 0;
    uint8_t coords_context = 0;
    uint32_t cand_passed_bits[4] = {};
    int32_t ranked_winner_idx = -1;
    float relative_input_f = 0.0f;

    // Input edge/tap/hold trackers (v4.0 Clean State Machines)
    uint16_t l3_down_ticks = 0;
    uint8_t l3_prev_down = 0;
    uint8_t l3_eagle_active = 0;
    uint8_t l3_landing_roll_ticks = 0;     // v4.46: mid-air L3 tap buffers landing breakfall roll (~0.60s)
    uint8_t flip_unfinished_roll_ticks = 0;// v6.06 (Pass 92): unfinished flip feet-landing -> compact mini-roll recovery blend
    float flip_clip_raw_dur = 0.0f;        // v6.06 (Pass 92): active flip clip raw duration (s) for landing completion %
    float flip_clip_start_t = 0.0f;        // v6.06 (Pass 92): active flip clip initial seek time (s)
    float flip_clip_rate = 1.0f;           // v6.06 (Pass 92): active flip clip applied play rate
    uint8_t vanilla_roll_guard_ticks = 0;  // v5.33 ([A-22]): blocks FireRollNow while a genuine tall-fall vanilla roll plays (zero double-roll!)

    uint16_t r3_down_ticks = 0;
    uint8_t r3_prev_down = 0;
    uint8_t r3_cam_active = 0;

    uint16_t a_down_ticks = 0;
    uint8_t a_prev_down = 0;
    uint8_t a_hold_consumed = 0;
    uint8_t landing_open_leap_guard_ticks = 0; // v5.03 ([A-14]): post-landing grace blocking blind untargeted open leaps (real targets still chain!)
    uint8_t air_carried_a_no_open_f = 0;       // v5.03 ([A-14]): 1 while A held continuously from mid-air into landing (cleared on A release/fresh press)
    uint8_t manual_jump_pulse_ticks = 0;
    uint8_t wall_entry_grab_ticks = 0;
    uint16_t auto_freerun_gate_ticks = 0;
    uint16_t auto_freerun_idle_ticks = 0;
    uint8_t auto_freerun_unlocked = 0;

    uint16_t b_down_ticks = 0;
    uint16_t b_tap_gap = 0;
    uint8_t b_prev_down = 0;
    uint8_t b_drop_pulse_ticks = 0;
    uint8_t b_grasp_pulse_ticks = 0;
    uint8_t b_air_tap_grab_f = 0;
    uint8_t b_parkour_release_guard = 0;

    uint8_t y_prev_down = 0;
    uint8_t y_breakfall_armed = 0;
    uint8_t prev_air_for_breakfall = 0;
    uint8_t prev_on_air_f = 0;

    uint16_t lock_pulse = 0;

    uint8_t prev_lb_x = 0, prev_lb_y = 0, prev_lb_b = 0;
    uint8_t prev_rb_b = 0, prev_rb_y = 0, prev_rb_x = 0;
    uint8_t lb_entered_face_mask = 0;     // v5.06: face buttons already held when LB pressed (bit0=X,1=Y,2=B,3=A) -> keep modifier, random flip on LB tap!
    uint8_t rb_entered_face_mask = 0;     // v5.06: face buttons already held when RB pressed (bit0=X,1=Y,2=B,3=A) -> keep modifier, random vault on RB tap!
    uint16_t lb_x_down_ticks = 0;         // v5.06: Hold LB + Tap X (< VaultVariantTapTicks) flip variant tracker
    uint16_t lb_y_down_ticks = 0;         // v5.06: Hold LB + Tap Y (< VaultVariantTapTicks) flip variant tracker
    uint16_t lb_b_down_ticks = 0;         // v5.06: Hold LB + Tap B (< VaultVariantTapTicks) flip variant tracker
    uint16_t parkour_lb_down_ticks = 0;   // v4.47: (LT|RT)+tap LB Quick-Flip tracker (ground/NSO/wall/air)
    uint8_t parkour_lb_combo_used = 0;    // 1 if X/Y/B/A pressed while LB held (suppresses tap Quick-Flip on release)
    uint16_t parkour_rb_down_ticks = 0;   // v4.47: (LT|RT)+tap RB Quick-Vault tracker (ground/NSO/wall)
    uint8_t parkour_rb_combo_used = 0;    // 1 if B/Y/X/A pressed while RB held (suppresses tap Quick-Vault on release)
    uint8_t prev_high_profile = 0;
    uint8_t prev_in_free_hang = 0;
    uint8_t prev_wall_hang_f = 0;
    uint8_t prev_on_wall_run_f = 0;
    uint8_t prev_wall_eject_stick = 0;
    uint8_t wall_catch_stick_guard = 0;
    uint8_t wall_ff_committed_f = 0;          // v5.96 (Pass 82): 1 after committing a wall-hang or wall-run (unlocks Force-Foot sheer-wall kicks!)
    uint8_t wall_ff_chain_count = 0;          // v5.96 (Pass 82): committed Force-Foot sheer-wall jumps in current chain (max 3; 4th forces native grab!)
    uint8_t wall_ff_promoted_pending_f = 0;   // v5.96 (Pass 82): 1 when solver promoted a sheer wall -> 0x01 awaiting launch commit
    uint16_t wall_hang_ticks = 0;
    uint8_t lt_single_step_climb_f = 0;       // v4.50/v4.51: 1 when LT held on wall -> Gates #1/#2 force true single-step climb & lock Climb-Leap!
    uint8_t wall_eject_armed_f = 0;           // v4.51 A3: Gate #3 (+0x16FEB3B/+0x17005B5) literal wall eject arm (ONLY calibrated flick, explicit A, or wall trick!)
    uint8_t wall_bypass_climb_f = 0;          // v4.51e: 1 on wall when eject armed (non-into-wall) or 1-frame sharp rising-edge flick -> bypasses HangController + 0x133EB10/ED20/8220/F0E0!
    uint8_t wall_pre_flick_defer_ticks = 0;   // v4.51e: 1-tick (16ms) anti-climb-hijack guard on sharp rest->mid rising edge (prevents 2-frame looking-back flick from climbing UP on Frame 1!)
    uint8_t prev_wall_eject_armed_f = 0;      // v4.51 A3: rising-edge tracker for [WALL_EJECT] logging
    uint8_t wall_flick_eject_ticks = 0;       // v6.14: 24-tick world-locked flick eject window (survives full 200ms 0x011FFC1A/B windup!)
    uint8_t wall_flick_settle_hold_ticks = 0; // v6.16 (Pass 96B): capped hold ticks while waiting out uninterruptible wall-catch/0x3BD06488 settle (max 66t)
    uint8_t wall_settle_rate_active = 0;      // v6.23 (Pass 96Q): 1 while active Parkour stick accelerates slow roof-crest/pull-up tail at 1.45x
    uint8_t wall_flick_mod_mask = 0;          // v4.51e: modifier mask at arm time (cancels stale buffer if player switches B/X/A/Y at neutral!)
    float wall_flick_sx = 0.0f;               // v4.51e: latched peak stick X fallback when cam_forward unavailable
    float wall_flick_sy = 0.0f;               // v4.51e: latched peak stick Y fallback when cam_forward unavailable
    float wall_flick_wx = 0.0f;               // v6.14 (Pass 95C-4): world-space locked flick X (camera-orbit-proof across windup!)
    float wall_flick_wy = 0.0f;               // v6.14 (Pass 95C-4): world-space locked flick Y
    uint8_t wall_flick_world_valid = 0;       // v6.14 (Pass 95C-4): 1 when wall_flick_wx/wy captured from live cam_forward
    uint8_t wall_to_overhang_guard_ticks = 0; // v6.14 (Pass 95C-4): recent wall-climb/wall-run tracker -> requires LS neutral before overhang swings
    uint8_t wallrun_eject_skip_grab_f = 0;    // v6.15 (Pass 95C-5): 1 during explicit mid-wall-run A eject -> Hook #126 skips wall auto-grab!
    float swing_launch_dir_x = 0.0f;          // v6.17 (Pass 96D): latched world-space swing launch/flick aim X (survives stick release!)
    float swing_launch_dir_y = 0.0f;          // v6.17 (Pass 96D): latched world-space swing launch/flick aim Y
    uint8_t swing_launch_dir_valid = 0;       // v6.17 (Pass 96D): 1 when swing_launch_dir_x/y latched on LaunchBarSwing
    Vec4 swing_saved_right{};                 // v6.17 (Pass 96F): saved un-twisted Entity Right (+0x10) before transactional swing search
    Vec4 swing_saved_fwd{};                   // v6.17 (Pass 96F): saved un-twisted Entity Forward (+0x20) before transactional swing search
    float swing_temp_aim_x = 0.0f;            // v6.17 (Pass 96F): exact (nx,ny) written by Hook #22 for 1:1 RankParkourTargetHelper parity
    float swing_temp_aim_y = 0.0f;            // v6.17 (Pass 96F): exact (nx,ny) written by Hook #22 for 1:1 RankParkourTargetHelper parity
    uint8_t swing_mat_temp_rotated_f = 0;     // v6.17 (Pass 96F): 1 while Entity WorldMatrix is temporarily rotated for +0x16FF33C..+0x16FF6A6
    uint8_t wall_pulse_active = 0;            // v4.51d: 1 = stick departed rest (<=FlickRestMax) and is timing a candidate flick pulse
    uint8_t wall_pulse_ready = 0;             // v4.51d: 1 = stick visited rest so a fresh timed flick can begin (blocks held-on-catch release!)
    uint16_t wall_pulse_ticks = 0;            // v4.51d: elapsed ticks since stick departed rest
    float wall_pulse_peak_mag = 0.0f;         // v4.51d: peak magnitude reached during current wall pulse
    float wall_pulse_peak_sx = 0.0f;          // v4.51d: raw stick X at peak
    float wall_pulse_peak_sy = 0.0f;          // v4.51d: raw stick Y at peak
    float wall_pulse_peak_into_dot = 0.0f;    // v4.51d: into_wall_dot captured at peak (+1=into wall, 0=side, -1=away)
    float wall_pulse_peak_rel_deg = 90.0f;    // v4.51d: wall-relative angle (deg) captured at peak
    float wall_pulse_peak_cam_dot = 1.0f;     // v4.51d: cam_wall_dot captured at peak (+1=looking at wall, -1=looking behind Ezio)
    uint8_t trick_btn_carried_in = 0;         // v4.50: suppresses residual X/Y/B after releasing LB/RB chord early until face button is lifted
    uint8_t flip_wall_catch_guard_ticks = 0;  // v4.47: blocks 180 snap-off when a flip lands/catches a wall!
    uint8_t flip_haybale_priority_f = 0;      // v4.47: 1 when Flip armed -> Ground/NSO prioritize vt+0x5C 0x0800 haybales!
    uint8_t a_press_jump_f = 0;               // v4.49: 1 while A is held < AHoldForceFootTicks in AutoJump=0 (instant Frame-0 contextual LT/RT jump!)
    uint8_t haybale_arc_latch_ticks = 0;      // v4.47: set by #148 CommitHaystackTarget (+0x1333320) -> protects haybale arc from open-scale shrink!
    uint8_t midair_flip_req_ticks = 0;        // v4.47: mid-air Flip hot-swap request consumed ONLY inside live HumanInAir spline tick!
    uint8_t midair_flip_kind = TRICK_NONE;
    uint8_t midair_dive_req_ticks = 0;        // v5.21: manual A jump -> mid-air B hold Dive-to-Hang momentum transfer request!
    uint8_t midair_dive_used_this_air = 0;    // v5.21: 1-shot guard per airtime for mid-air A->B dive transfer
    uint8_t midair_dive_active = 0;           // v5.21: 1 while 0x0121A149/51 mid-air dive transfer preserves original s2 root sampling
    uint8_t rt_vault_air_blend_armed = 0;     // v6.12 (Pass 95C-2): 1 when targeted RT vault jump should blend s2 -> Vault Entry (#107/#97/#98) before contact
    uint32_t rt_vault_air_blend_alias = 0;    // v6.12 (Pass 95C-2): active Stage-2 Vault Entry alias preserving 0.000m original s2 root sampling
    uint8_t live_arc_is_open = 0;             // v5.22: 1 when active live_arc is an untargeted [OPEN_IMPULSE] leap (vs targeted spline)
    float midair_dive_s2_u = 0.0f;            // v5.22: continuous tracked Stage-2 normalized time u for zero-teleport SampleActionRoot!
    float midair_dive_s2_orig_rate = 1.0f;    // v5.25: original Stage-2 play rate preserved across mid-air dive transfer (single Frame-0 weight set, zero per-frame ResetWeights fight!)
    uint8_t x_ground_hold_f = 0;              // v5.21: 1 while X was pressed/carried on foot under LT/RT (keeps X attack muted across takeoff/landing!)

    // Combat detection
    uint16_t combat_ticks = 0;

    // Trick (Flip & Option-B Vault) takeoff & arc launch state
    uint8_t trick_intent_ticks = 0;
    uint8_t trick_takeoff_ticks = 0;
    uint8_t trick_used_this_air = 0;
    uint8_t trick_cooldown_ticks = 0;
    uint8_t trick_air_lock_ticks = 0;
    uint8_t trick_jump_started = 0;
    uint8_t trick_rt_primed = 0;
    uint8_t trick_pulse_phase = 0;
    uint8_t trick_launch_tier = 0;  // 1=Standstill, 2=LT, 3=RT
    uint8_t player_wall_hang_latch = 0;
    uint8_t wall_trick_pending = 0;
    uint8_t wall_eject_hold_ticks = 0;

    // Arc Frame-0 & Capsule Tuck state
    uint8_t pending_frame0_flip_launch = 0;
    uint32_t arc_state_cached = 0;
    uint8_t arc_wall_rebound_align = 0;
    uint8_t presolve_valid = 0;
    uint8_t presolve_vault_mode = 0;           // v5.29: 1=A->B Dive Entry (#107/#97/#98), 2=B->C Push-Off Carry (#6610/#220+#221/#218)
    uint8_t presolve_vault_style = 0;          // v5.29: 1=Kong, 2=SlideOver, 3=SkipOver
    uint32_t presolve_s1_act = 0;
    uint32_t presolve_s2_act = 0;
    float presolve_ab_horiz = 0.0f;
    float presolve_ab_dz = 0.0f;
    float presolve_ab_dx = 0.0f;
    float presolve_ab_dy = 0.0f;

    uint32_t arc_orig_s1_alias = 0;
    uint32_t arc_orig_s1_act = 0;
    uint32_t arc_orig_s2_act = 0;
    uint32_t arc_flip_host_alias = 0;
    uint8_t arc_is_vault_f = 0;                // v5.29: 0=Flip, 1=VAULT_STRETCH_ARC A->B Dive Entry, 2=VAULT_STRETCH_ARC B->C Carry
    uint8_t arc_vault_style = 0;               // v5.29: latched style (1..3) for active VAULT_STRETCH_ARC
    uint32_t arc_vault_orig_s2_alias = 0;      // v5.29: original native s2 alias for B->C Point-C grab detection
    uint8_t arc_vault_grab_handoff_f = 0;      // v5.29: 1 once B->C Vault Carry smoothly cross-faded into 0x0121A149/51 overhead grab
    uint8_t arc_is_lof_flip_f = 0;             // v6.18 (Pass 96K): 1 when active Flip is on a real High-LOF 0x23A949B2 arc (>=1.50s)
    uint8_t arc_lof_handoff_done_f = 0;        // v6.18 (Pass 96K): 1 once Flip smoothly cross-faded into 0x23A949B2 Leap of Faith pose
    float arc_lof_flip_dur = 0.0f;             // v6.18 (Pass 96K): wall-clock duration of 1 crisp Flip before LOF pose handoff
    float arc_lof_flip_start_w = 0.0f;         // v6.18 (Pass 96K): arc_wall_elapsed when Flip started (0 Frame-0, >0 Mid-Air)
    uint8_t arc_open_flat = 0;
    float arc_orig_d_s1 = 0.0f;
    float arc_orig_d_s2 = 0.0f;
    float arc_total_dur = 0.0f;
    float arc_tau_split = 0.5f;
    float arc_pushoff_dur = 0.0f;
    float arc_target_vis_dur = 0.0f;
    float arc_wall_elapsed = 0.0f;
    float arc_s2_overflow_dt = 0.0f;
    float arc_orig_res_x = 0.0f;
    float arc_orig_res_y = 0.0f;
    float arc_orig_res_z = 0.0f;
    float arc_out_bow_x = 0.0f;           // v4.64: 3-axis parabolic outward bow (H_out * n_x) for Lines 2 & 3
    float arc_out_bow_y = 0.0f;           // v4.64: 3-axis parabolic outward bow (H_out * n_y) for Lines 2 & 3
    float arc_pop_height = 0.0f;
    // v4.35/v4.38/v4.64 3-Axis Arc Trajectory Shaper state (Line 1 +Z bow, Line 2/3 +n_wall outward bow, headroom tuck; zero clip swap!)
    uint8_t lt_drop_pop_active = 0;
    uint32_t lt_drop_s1_alias = 0;
    uint32_t lt_drop_s2_alias = 0;
    float lt_drop_orig_res_x = 0.0f;
    float lt_drop_orig_res_y = 0.0f;
    float lt_drop_orig_res_z = 0.0f;
    float lt_drop_out_bow_x = 0.0f;
    float lt_drop_out_bow_y = 0.0f;
    float lt_drop_pop_h = 0.0f;
    float lt_drop_total_dur = 0.0f;
    float lt_drop_elapsed = 0.0f;
    float last_win_clear_pop_h = 0.0f;
    float last_win_max_pop_h = 9.0f;      // v4.64 B2: pre-launch overhead ceiling/beam headroom cap (9.0f = unobstructed)
    float last_win_out_bow_x = 0.0f;      // v4.64 B4: Line 2/3 wall outward bow X (H_out * n_x)
    float last_win_out_bow_y = 0.0f;      // v4.64 B4: Line 2/3 wall outward bow Y (H_out * n_y)
    uint8_t last_win_cam_band = 1;        // v4.97: Committed camera band at solve (0=DOWN, 1=FWD, 2=UP)
    uint8_t last_win_is_rt = 0;           // v4.97: Committed reach profile at solve (0=LT close, 1=RT far)
    uint32_t last_win_clear_tick = 0;
    float freeform_clear_pop_h = 0.0f;    // v4.40: Obstacle-avoiding Freeform (X) parabolic clearance lift (m)
    uint8_t freeform_clear_band = 1;      // v4.40: CamBand latched at Freeform corridor scan (0=DOWN, 1=FWD, 2=UP)
    uint32_t freeform_clear_tick = 0;     // v4.40: Tick when Freeform corridor scan latched
    float presolve_clear_pop_h = 0.0f;
    float presolve_max_pop_h = 9.0f;      // v4.64 B2: latched overhead headroom cap for Flips/Vaults/Normal arcs
    float presolve_out_bow_x = 0.0f;      // v4.64 B4: latched Line 2/3 wall outward bow X
    float presolve_out_bow_y = 0.0f;      // v4.64 B4: latched Line 2/3 wall outward bow Y
    float presolve_dz_lift = 0.0f;        // v4.41: Constant endpoint Z lift (m) for untargeted swing-peak UP/FWD boost
    float presolve_open_scale = 1.0f;
    uint8_t presolve_open_untargeted = 0;
    uint8_t presolve_freeform_arc = 0;
    uint8_t presolve_freeform_band = 1;
    float arc_cur_sample_u = 0.0f;
    uint8_t arc_cur_sample_stage = 0;
    uint8_t flip_playrate_active = 0;
    uint8_t flip_capsule_active = 0;
    uint8_t arc_spline_bit4_seen = 0;         // v5.54: latched 1 once HumanInAir [esi+0x1D3]&0x04 observed set on active Flip; clearing triggers clean 0x21 fall handoff
    float flip_capsule_last_w = 0.0f;
    WeightArrayView arc_orig_s1_weights_view = {nullptr, 0x8000u, 0u};
    WeightArrayView arc_orig_s2_weights_view = {nullptr, 0x8000u, 0u};
    float arc_orig_s1_weights_buf[kMaxArcBlendWeights] = {};
    float arc_orig_s2_weights_buf[kMaxArcBlendWeights] = {};
    alignas(16) Vec4 arc_orig_s1_end_mat[4] = {};
    alignas(16) Vec4 arc_wall_facing_mat[4] = {};

    // v4.47/v4.48 Passive live non-trick HumanInAir spline snapshot (enables 0-drift Free-Jump -> Mid-Air Flip hot-swap!)
    uint8_t live_arc_active = 0;
    uint8_t live_arc_launch_grace_ticks = 0;  // v4.48: prevents Frame-0 wipe before HumanInAir::Update sets on_air_f=1!
    uint8_t live_arc_rate_active = 0;         // v5.02 ([A-09]): 1 while JumpArcPlayRate is applied to active non-trick jump arc
    float live_arc_play_rate = 1.0f;          // v5.02 ([A-09]): active non-trick jump Layer-0 play rate (re-applied on Stage 2, reset on exit)
    uint32_t live_arc_state = 0;
    uint32_t live_arc_s1_alias = 0;
    uint32_t live_arc_s2_alias = 0;
    uint32_t live_arc_s1_act = 0;
    uint32_t live_arc_s2_act = 0;
    float live_arc_d_s1 = 0.0f;
    float live_arc_d_s2 = 0.0f;
    float live_arc_elapsed = 0.0f;
    float live_arc_ab_horiz = 0.0f;
    float live_arc_ab_dz = 0.0f;
    float live_arc_orig_res_z = 0.0f;
    WeightArrayView live_arc_s1_weights_view = {nullptr, 0x8000u, 0u};
    WeightArrayView live_arc_s2_weights_view = {nullptr, 0x8000u, 0u};
    float live_arc_s1_weights_buf[kMaxArcBlendWeights] = {};
    float live_arc_s2_weights_buf[kMaxArcBlendWeights] = {};
    alignas(16) Vec4 live_arc_s1_end_mat[4] = {};

    // Target & Spatial Telemetry
    uint32_t tick_counter = 0;
    uint32_t last_target_tick = 0;
    uint32_t entity_ms = 0;
    uint32_t last_alias = 0;
    uint16_t nonground_ticks = 0;
    uint8_t nonground_ground_ticks = 0;    // v4.46: clears stale 900t nonground_ticks after 6 consecutive grounded ticks
    uint8_t has_locked_target = 0;

    // Roll runtime state
    uint16_t roll_active = 0;
    uint16_t roll_age = 0;
    uint16_t roll_stage2 = 0;
    uint16_t roll_body_ticks = 34;
    uint16_t roll_gait_hold = 0;
    uint8_t roll_gait = 0;
    uint8_t roll_ledge_seen = 0;
    uint8_t roll_bump_seen = 0;
    uint8_t roll_stick_gap = 0;
    uint8_t roll_nofollow = 0;
    uint8_t human_in_movecycle_f = 0;      // v5.57: 1 iff HumanGround's native state is MoveCycle (0x05923BDB)
    uint8_t roll_rate_pending = 0;
    uint8_t roll_rate_active = 0;
    float roll_rate_val = 1.0f;

    // Crouch runtime state (Pass 93: native 10295 infinite-loop Arno IdleCr/WalkCr + real 90/180 step-turns)
    uint8_t crouch_on = 0;
    uint8_t crouch_walking = 0;
    uint8_t crouch_turn_ticks = 0;
    uint8_t crouch_turn_cd_ticks = 0;
    uint32_t crouch_active_alias = 0;
    uint16_t crouch_cancel_ticks = 0;
    uint16_t crouch_rel_ticks = 0;
    uint8_t crouch_recover_armed = 0;
    uint16_t crouch_recover_ticks = 0;
    uint8_t crouch_air_on = 0;
    uint16_t crouch_air_ticks = 0;
    float crouch_air_z0 = 0.0f;
    double crouch_last_t = 0.0;
    float crouch_rate_val = 1.0f;
    uint8_t crouch_walk_retry_ticks = 0;
    uint8_t crouch_steer_active = 0;      // v4.43: 1 = direct 360-deg smooth yaw steering while crouch-walking/turning
    float crouch_steer_fx = 0.0f;         // v4.43: smoothed world forward unit X
    float crouch_steer_fy = 1.0f;         // v4.43: smoothed world forward unit Y
    uint8_t gait_rate_active = 0;
    float gait_rate_val = 1.0f;
    float stick_fwd_dot = 1.0f;           // v6.04 (Pass 90): signed dot(world_stick, player_fwd); <0.35 = steering away/pull-back
    uint8_t dynamic_head_lookat_override_f = 0; // v5.68: 1 when ApplyDynamicHeadLookAtHelper drove LookAtBoneModifier channels 0/1/2

    // Aligned 16-byte world/camera vectors (read/written by SSE hook stubs!)
    alignas(16) Vec4 player_coords = {};
    alignas(16) Vec4 player_rotation = {};
    alignas(16) Vec4 direction_input = {};
    alignas(16) Vec4 cam_forward = {};
    alignas(16) Vec4 target_norm = {};
    alignas(16) Vec4 last_xmm2_out = {};
    alignas(16) Vec4 ground_query_origin = {};
    alignas(16) Vec4 rt_block1_box_max = {0.85f, 4.20f, 2.60f, 0.0f};
    alignas(16) Vec4 down_box_min = {-1.00f, 0.50f, -9.00f, 0.0f};
    alignas(16) Vec4 up_box_max = {1.00f, 9.00f, 4.45f, 0.0f};
    alignas(16) Vec4 sm0_box_tmp = {};
    alignas(16) Vec4 dynamic_lookat_target = {}; // v5.68: 16-byte aligned world target for LookAtBoneModifier::SetTargetPosition (+0x4BAF10)
};

static IniConfig g_cfg{};
static RuntimeState g_st{};
static uintptr_t g_base = 0;
static char g_ini_path[MAX_PATH] = {};
static char g_log_path[MAX_PATH] = {};
static char g_census_path[MAX_PATH] = {};
static char g_seq_path[MAX_PATH] = {};
static char g_anim_path[MAX_PATH] = {};
static HMODULE g_hmod = nullptr;
static HANDLE g_worker = nullptr;
static volatile LONG g_shutting_down = 0;
static float g_test_dt = 0.0f;

[[maybe_unused]] static void StatusLogLine(const char* fmt, ...) {
    if (!g_log_path[0]) return;
    FILE* f = std::fopen(g_log_path, "a");
    if (!f) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::fprintf(f, "[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(f, fmt, ap);
    va_end(ap);
    std::fputc('\n', f);
    std::fclose(f);
}

#ifdef ACR_TESTER_BUILD
#define LogLine(...) ((void)0)
[[maybe_unused]] static inline void EnsureWorldCensusHeader(bool) {}
[[maybe_unused]] static inline void EnsureSequenceTraceHeader(bool) {}
[[maybe_unused]] static inline void EnsureAnimTimingHeader(bool) {}
[[maybe_unused]] static inline void AppendSequenceTraceLine(const char*) {}
[[maybe_unused]] static inline void AppendAnimTimingLine(const char*) {}
#else
static void LogLine(const char* fmt, ...) {
    if (!g_log_path[0]) return;
    FILE* f = std::fopen(g_log_path, "a");
    if (!f) return;
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::fprintf(f, "[%02u:%02u:%02u.%03u] ", st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    std::vfprintf(f, fmt, ap);
    va_end(ap);
    std::fputc('\n', f);
    std::fclose(f);
}

static constexpr const char* kWorldCensusCsvHeader =
    "solve_id,tick,ctx,caller,mode,mods,cam_eff,cam_band,qshift_d,qshift_h,px,py,pz,"
    "idx,cand_cnt,eng_pass,raw_mask,out_mask,sub50,sub54,h,dz,dist3d,fwd,lat,ang_deg,"
    "slope_deg,hlevel,nlen,dot_aim,dot_dir,eff_reach,status,tier,score,win_idx,win_mask\n";

static constexpr const char* kSequenceTraceCsvHeader =
    "seq_id,tick,ms,ev,state,prev_state,mode,mods,alias,rva,solve_id,"
    "px,py,pz,hspd,vz,cap_h,cap_r,cap_z,contacts,spline4,detail\n";

static constexpr const char* kAnimTimingCsvHeader =
    "seq_id,step,tick_s,tick_e,wall_ms,gap_ms,state,mode,mech,rate_owner,"
    "alias,next_alias,ret_rva,raw_dur_ms,start_t_ms,end_t_ms,pct_played,"
    "rate_start,rate_end,disp_h,disp_dz,avg_hspd,hspd_s,hspd_peak,hspd_e,"
    "act_oid,anim_oid,anim_slot,anim_oid2,extra_ch\n";

static void EnsureWorldCensusHeader(bool truncate_now) {
    if (!g_census_path[0]) return;
    if (!truncate_now && g_st.census_header_written != 0) return;
    FILE* f = std::fopen(g_census_path, "w");
    if (!f) return;
    std::fputs(kWorldCensusCsvHeader, f);
    std::fclose(f);
    g_st.census_header_written = 1;
    g_st.census_solve_seq = 0;
    g_st.last_census_tick = 0;
    g_st.last_census_hash = 0;
}

static void EnsureSequenceTraceHeader(bool truncate_now) {
    if (!g_seq_path[0]) return;
    if (!truncate_now && g_st.seq_header_written != 0) return;
    FILE* f = std::fopen(g_seq_path, "w");
    if (!f) return;
    std::fputs(kSequenceTraceCsvHeader, f);
    std::fclose(f);
    g_st.seq_header_written = 1;
    if (g_st.seq_id == 0u) g_st.seq_id = 1u;
}

static void EnsureAnimTimingHeader(bool truncate_now) {
    if (!g_anim_path[0]) return;
    if (!truncate_now && g_st.anim_header_written != 0) return;
    FILE* f = std::fopen(g_anim_path, "w");
    if (!f) return;
    std::fputs(kAnimTimingCsvHeader, f);
    std::fclose(f);
    g_st.anim_header_written = 1;
    if (g_st.seq_id == 0u) g_st.seq_id = 1u;
}

static void AppendSequenceTraceLine(const char* line) {
    if (!g_seq_path[0] || !line || !line[0]) return;
    EnsureSequenceTraceHeader(false);
    FILE* f = std::fopen(g_seq_path, "a");
    if (!f) return;
    std::fputs(line, f);
    std::fputc('\n', f);
    std::fclose(f);
}

static void AppendAnimTimingLine(const char* line) {
    if (!g_anim_path[0] || !line || !line[0]) return;
    EnsureAnimTimingHeader(false);
    FILE* f = std::fopen(g_anim_path, "a");
    if (!f) return;
    std::fputs(line, f);
    std::fputc('\n', f);
    std::fclose(f);
}
#endif

[[maybe_unused]] static uint8_t ClampU8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return static_cast<uint8_t>(v);
}

static std::string TrimStr(const std::string& s) {
    size_t b = 0;
    while (b < s.size() && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    size_t e = s.size();
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

static IniConfig ParseIniFile(const char* path) {
    IniConfig cfg{};
    if (!path || !path[0]) return cfg;
    FILE* f = std::fopen(path, "r");
    if (!f) return cfg;

    char buf[512];
    while (std::fgets(buf, sizeof(buf), f)) {
        std::string line = TrimStr(buf);
        if (line.empty() || line[0] == ';' || line[0] == '#' || line[0] == '[') continue;
        size_t semi = line.find(';');
        if (semi != std::string::npos) line = TrimStr(line.substr(0, semi));
        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = TrimStr(line.substr(0, eq));
        std::string v = TrimStr(line.substr(eq + 1));
        if (k.empty() || v.empty()) continue;
        for (char& ch : k) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

        auto as_int = [&]() -> int { return static_cast<int>(std::strtol(v.c_str(), nullptr, 0)); };
#ifndef ACR_TESTER_BUILD
        auto as_u32 = [&]() -> uint32_t { return static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 0)); };
#endif
        auto as_flt = [&]() -> float { return std::strtof(v.c_str(), nullptr); };

        // Player-safe INI keys (active in both Dev and Tester builds; case-insensitive)
        if (k == "enabled") cfg.enabled = as_int();
        else if (k == "hotreloadvk") cfg.hot_reload_vk = as_int();
        else if (k == "walkscale") cfg.walk_scale = as_flt();
        else if (k == "jogscale") cfg.jog_scale = as_flt();
        else if (k == "sprintscale") cfg.sprint_scale = as_flt();
        else if (k == "chasescale") cfg.chase_scale = as_flt();
        else if (k == "jogplayrate") cfg.jog_play_rate = as_flt();
        else if (k == "sprintplayrate") cfg.sprint_play_rate = as_flt();
        else if (k == "groundturnratewalk") cfg.ground_turn_rate_walk = as_flt();
        else if (k == "groundturnratejog") cfg.ground_turn_rate_jog = as_flt();
        else if (k == "groundturnratesprint") cfg.ground_turn_rate_sprint = as_flt();
        else if (k == "groundturnstepcadence") cfg.ground_turn_step_cadence = as_flt();
        else if (k == "stickdeadzone") cfg.stick_deadzone = as_flt();
        else if (k == "autocalibrate") cfg.auto_calibrate = (as_int() != 0) ? 1 : 0;
        else if (k == "calibratehotkeyvk") cfg.calibrate_hotkey_vk = as_int();
        else if (k == "l3eagleholdticks") cfg.l3_eagle_hold_ticks = as_int();
        else if (k == "r3camholdticks") cfg.r3_cam_hold_ticks = as_int();
        else if (k == "bholdforcegrabticks") cfg.b_hold_force_grab_ticks = as_int();
        else if (k == "bdoubletapticks") cfg.b_double_tap_ticks = as_int();
        else if (k == "autojump") cfg.auto_jump = (as_int() != 0) ? 1 : 0;
        else if (k == "autofreerungateticks") cfg.auto_freerun_gate_ticks = as_int();
        else if (k == "autofreerunidledecayticks") cfg.auto_freerun_idle_decay_ticks = as_int();
        else if (k == "gatewallclimbtoatap") cfg.gate_wall_climb_to_a_tap = as_int();
        else if (k == "quicktricktapticks") cfg.quick_trick_tap_ticks = as_int();
        else if (k == "aholdforcefootticks") cfg.a_hold_force_foot_ticks = as_int();
        else if (k == "disablestumble") cfg.disable_stumble = as_int();
        else if (k == "swingrequirestickrelease") cfg.swing_require_stick_release = as_int();
        else if (k == "allowstandonpoles") cfg.allow_stand_on_poles = as_int();
        else if (k == "vaultvarianttapticks") cfg.vault_variant_tap_ticks = as_int();
        else if (k == "vaultairtimingticks") cfg.vault_air_timing_ticks = as_int();
        else if (k == "dynamicheadlookat") cfg.dynamic_head_lookat = as_int();
        else if (k == "camneutraldeg") {
            // v6.24 (Pass 96S): Bounded player/launcher camera pitch offset [-14.0, +4.0] deg
            const float v_c = as_flt();
            if (std::isfinite(v_c)) cfg.cam_neutral_deg = std::clamp(v_c, -14.0f, 4.0f);
        }
#ifndef ACR_TESTER_BUILD
        // Dev-only tuning, solver, parabolic math, capsule, alias, and telemetry keys (baked into Tester builds)
        else if (k == "onlyonparkourprofile") cfg.only_on_parkour_profile = as_int();
        else if (k == "logactions") cfg.log_actions = as_int();
        else if (k == "logallaliases") cfg.log_all_aliases = as_int();
        else if (k == "loganimrecxray") cfg.log_anim_rec_xray = as_int();
        else if (k == "logworldcensus") cfg.log_world_census = as_int();
        else if (k == "logsequencetrace") cfg.log_sequence_trace = as_int();
        else if (k == "loganimtiming") cfg.log_anim_timing = as_int();
        else if (k == "worldcensusminticks") cfg.world_census_min_ticks = as_int();

        // [Movement]
        else if (k == "targetstickmin") cfg.target_stick_min = as_flt();
        else if (k == "autofreerunedgestickmin") cfg.auto_freerun_edge_stick_min = as_flt();

        // [Calibration]
        else if (k == "flickvelmin") cfg.flick_vel_min = as_flt();
        else if (k == "flickimpulsemin") cfg.flick_impulse_min = as_flt();
        else if (k == "flickvelfloor") cfg.flick_vel_floor = as_flt();
        else if (k == "flickvelceil") cfg.flick_vel_ceil = as_flt();
        else if (k == "flickpeakmin") cfg.flick_peak_min = as_flt();
        else if (k == "flickrestmax") cfg.flick_rest_max = as_flt();
        else if (k == "flickmaxticks") cfg.flick_max_ticks = as_int();

        // [Controls]
        else if (k == "bgrasppulseticks") cfg.b_grasp_pulse_ticks = as_int();
        else if (k == "bdroppulseticks") cfg.b_drop_pulse_ticks = as_int();
        else if (k == "wallentrygrabticks") cfg.wall_entry_grab_ticks = as_int();
        else if (k == "wallcatchguardticks") cfg.wall_catch_guard_ticks = as_int();
        else if (k == "lockpulseticks") cfg.lock_pulse_ticks = as_int();
        else if (k == "combatholdticks") cfg.combat_hold_ticks = as_int();

        // [Targeting]
        else if (k == "parkourcontext") cfg.parkour_context = as_int();
        else if (k == "bypassparkoursplines") cfg.bypass_parkour_splines = as_int();
        else if (k == "unlockdiagonalwalleject") cfg.unlock_diagonal_wall_eject = as_int();
        else if (k == "wallejectmaxgrounddrop") cfg.wall_eject_max_ground_drop = as_flt();
        else if (k == "ltmaxclosedist") cfg.lt_max_close_dist = as_flt();
        else if (k == "ltjumpdist") cfg.lt_jump_dist = as_flt();
        else if (k == "ltjumppeak") cfg.lt_jump_peak = as_flt();
        else if (k == "rtjumpdist") cfg.rt_jump_dist = as_flt();
        else if (k == "rtjumppeak") cfg.rt_jump_peak = as_flt();
        else if (k == "camupdeg") cfg.cam_up_deg = as_flt();
        else if (k == "camdowndeg") cfg.cam_down_deg = as_flt();
        else if (k == "camrefheight") cfg.cam_ref_height = as_flt();
        else if (k == "bargrabmindz") cfg.bar_grab_min_dz = as_flt();
        else if (k == "maxrealtargethoriz") cfg.max_real_target_horiz = as_flt();
        else if (k == "maxrealtargetupdz") cfg.max_real_target_up_dz = as_flt();
        else if (k == "maxcoupledtargetreach") cfg.max_coupled_target_reach = as_flt();
        else if (k == "primaryconedeg") cfg.primary_cone_deg = as_flt();
        else if (k == "fallbackconedeg") cfg.fallback_cone_deg = as_flt();
        else if (k == "passiveedgeconedeg") cfg.passive_edge_cone_deg = as_flt();
        else if (k == "passiveedgefallbackdeg") cfg.passive_edge_fallback_deg = as_flt();
        else if (k == "ltdroparcpopheight") cfg.lt_drop_arc_pop_height = as_flt();
        else if (k == "openltimpulsescale") cfg.open_lt_impulse_scale = as_flt();
        else if (k == "openrtimpulsescale") cfg.open_rt_impulse_scale = as_flt();
        else if (k == "jumparcplayrate") cfg.jump_arc_play_rate = as_flt();
        else if (k == "divearcplayrate") cfg.dive_arc_play_rate = as_flt();
        else if (k == "rtblock1fwdmax") cfg.rt_block1_fwd_max = as_flt();
        else if (k == "rtblock1upmax") cfg.rt_block1_up_max = as_flt();
        else if (k == "camdownboxminz") cfg.cam_down_box_min_z = as_flt();
        else if (k == "rtwallrunplayrate") cfg.rt_wallrun_play_rate = as_flt();
        else if (k == "swingfardist") cfg.swing_far_dist = as_flt();
        else if (k == "swingfarheight") cfg.swing_far_height = as_flt();
        else if (k == "groundwallbumpmaxdist") cfg.ground_wall_bump_max_dist = as_flt();
        else if (k == "groundwallbumpoffset") cfg.ground_wall_bump_offset = as_flt();
        else if (k == "airwallreboundminspeed") cfg.air_wall_rebound_min_speed = as_flt();
        else if (k == "airwallreboundmaxangledeg") cfg.air_wall_rebound_max_angle_deg = as_flt();
        else if (k == "jumptakeoffselector") cfg.jump_takeoff_selector = as_int();

        // [Swing]
        else if (k == "swingenable") cfg.swing_enable = as_int();
        else if (k == "swingminholdticks") cfg.swing_min_hold_ticks = as_int();
        else if (k == "swingtapholdticks") cfg.swing_tap_hold_ticks = as_int();
        else if (k == "swingtakeoffstickmin") cfg.swing_takeoff_stick_min = as_flt();
        else if (k == "swingcoords") cfg.swing_coords = as_int();
        else if (k == "swingsidedeg") cfg.swing_side_deg = as_flt();
        else if (k == "swingbackdeg") cfg.swing_back_deg = as_flt();
        else if (k == "selfswingdist") cfg.self_swing_dist = as_flt();
        else if (k == "selfswingheight") cfg.self_swing_height = as_flt();

        // [Flips]
        else if (k == "flip1alias") cfg.flip1_alias = as_u32();
        else if (k == "flip2alias") cfg.flip2_alias = as_u32();
        else if (k == "flip3alias") cfg.flip3_alias = as_u32();
        else if (k == "standingfliphorizscale") cfg.standing_flip_horiz_scale = as_flt();
        else if (k == "standingflippopheight") cfg.standing_flip_pop_height = as_flt();
        else if (k == "standingflipvissec") cfg.standing_flip_vis_sec = as_flt();
        else if (k == "smallopenflipvissec") cfg.small_open_flip_vis_sec = as_flt();
        else if (k == "faropenflipvissec") cfg.far_open_flip_vis_sec = as_flt();
        else if (k == "shortarcpopmaxheight") cfg.short_arc_pop_max_height = as_flt();
        else if (k == "shortarcpopzerohoriz") cfg.short_arc_pop_zero_horiz = as_flt();
        else if (k == "shortarcminairsec") cfg.short_arc_min_air_sec = as_flt();
        else if (k == "flipmaxplayrate") cfg.flip_max_play_rate = as_flt();
        else if (k == "flipentryseeksec") cfg.flip_entry_seek_sec = as_flt();
        else if (k == "frame0flipcutflags") cfg.frame0_flip_cut_flags = as_int();
        else if (k == "alignwallreboundfacing") cfg.align_wall_rebound_facing = as_int();
        else if (k == "wallopenminhoriz") cfg.wall_open_min_horiz = as_flt();
        else if (k == "midairflipminremsec") cfg.midair_flip_min_rem_sec = as_flt();

        // [Vaults]
        else if (k == "vaultplayrate") cfg.vault_play_rate = as_flt();
        else if (k == "vaultwideledgepassdist") cfg.vault_wide_ledge_pass_dist = as_flt();
        else if (k == "vaultlandheight") cfg.vault_land_height = as_flt();
        else if (k == "momentumlandmaxheight") cfg.momentum_land_max_height = as_flt();
        else if (k == "shufflemindropheight") cfg.shuffle_min_drop_height = as_flt();
        else if (k == "vaultlandingfardist") cfg.vault_landing_far_dist = as_flt();
        else if (k == "vaultlandingfarheight") cfg.vault_landing_far_height = as_flt();
        else if (k == "vaultlandinglowdist") cfg.vault_landing_low_dist = as_flt();
        else if (k == "vaultlandinglowheight") cfg.vault_landing_low_height = as_flt();
        else if (k == "vaultgrabgateticks") cfg.vault_grab_gate_ticks = as_int();
        else if (k == "vaultjumpinterruptpop") cfg.vault_jump_interrupt_pop = as_flt();

        // [CapsuleTuck]
        else if (k == "enabletuckcapsule") cfg.enable_tuck_capsule = as_int();
        else if (k == "tuckcapsuleheight") cfg.tuck_capsule_height = as_flt();
        else if (k == "tuckcapsuleradius") cfg.tuck_capsule_radius = as_flt();
        else if (k == "tuckbottomlift") cfg.tuck_bottom_lift = as_flt();
        else if (k == "tuckopenreleaseshift") cfg.tuck_open_release_shift = as_flt();
        else if (k == "suppressmidairgraze") cfg.suppress_midair_graze = as_int();
        else if (k == "grazeresumetau") cfg.graze_resume_tau = as_flt();

        // [Roll]
        else if (k == "rollalias") cfg.roll_alias = as_u32();
        else if (k == "rollaliaslt") cfg.roll_alias_lt = as_u32();
        else if (k == "rollaliasrt") cfg.roll_alias_rt = as_u32();
        else if (k == "rollaliaswalk") cfg.roll_alias_walk = as_u32();
        else if (k == "rollltbodyticks") cfg.roll_lt_body_ticks = as_int();
        else if (k == "rollrtbodyticks") cfg.roll_rt_body_ticks = as_int();
        else if (k == "rollltplayrate") cfg.roll_lt_play_rate = as_flt();
        else if (k == "rollrtplayrate") cfg.roll_rt_play_rate = as_flt();
        else if (k == "rollgaitholdticks") cfg.roll_gait_hold_ticks = as_int();
        else if (k == "rollignorebump") cfg.roll_ignore_bump = as_int();
        else if (k == "rolledgehangmindrop") cfg.roll_edge_hang_min_drop = as_flt();
        else if (k == "rollentryseeksec") cfg.roll_entry_seek_sec = as_flt();

        // [Crouch]
        else if (k == "crouchaliasidle") cfg.crouch_alias_idle = as_u32();
        else if (k == "crouchaliaswalk") cfg.crouch_alias_walk = as_u32();
        else if (k == "crouchaliasturnl90") cfg.crouch_alias_turn_l90 = as_u32();
        else if (k == "crouchaliasturnr90") cfg.crouch_alias_turn_r90 = as_u32();
        else if (k == "crouchaliasturnl180") cfg.crouch_alias_turn_l180 = as_u32();
        else if (k == "crouchaliasturnr180") cfg.crouch_alias_turn_r180 = as_u32();
        else if (k == "crouchratewalk") cfg.crouch_rate_walk = as_flt();
        else if (k == "crouchratejog") cfg.crouch_rate_jog = as_flt();
        else if (k == "crouchratesprint") cfg.crouch_rate_sprint = as_flt();
        else if (k == "crouchcanceldelaysec") cfg.crouch_cancel_delay_sec = as_flt();
        else if (k == "crouchstopflags") cfg.crouch_stop_flags = as_int();
#endif
    }
    std::fclose(f);
    return cfg;
}
