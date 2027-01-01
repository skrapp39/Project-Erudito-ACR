#pragma once
// ============================================================================
// ACR_Erudito.asi (Project Erudito) - Targeting & Spatial Solver
// Ticket: T-056-parkour
// Scope: Pad/KBM capture, RT forward+up search origins & wall-run/eject reach,
//        LT closest-in-path + camera-pitch ranking, Option-B LT/RT Vault filter,
//        (LT|RT)+A Foot-Landing Priority, (LT|RT)+B Force-Grab, CT #05 Freeform.
// ============================================================================
#include "v4_primitives.h"

// ---------------------------------------------------------------------------
// 1. Input & Aim Capture Helpers (Called from Hook Trampolines)
// ---------------------------------------------------------------------------
extern "C" void __cdecl CaptureBindsHelper(const uint8_t* esi) {
    if (!esi) return;
    std::memcpy(g_st.bind_capture, esi + 0x18, 16);
}

extern "C" void __cdecl CaptureKbmHelper(const uint8_t* kbm_base) {
    if (!kbm_base) return;
    g_st.kbm[K_MB1]   = kbm_base[K_MB1];
    g_st.kbm[K_MB2]   = kbm_base[K_MB2];
    g_st.kbm[K_ALT]   = kbm_base[K_ALT];
    g_st.kbm[K_SPACE] = kbm_base[K_SPACE];
    g_st.kbm[K_E]     = kbm_base[K_E];
    g_st.kbm[K_F]     = kbm_base[K_F];
    g_st.kbm[K_C]     = kbm_base[K_C];
}

static void ComputeUnitAim2D(float* out_dx, float* out_dy) {
    float dx = g_st.direction_input.x;
    float dy = g_st.direction_input.y;
    float lsq = dx * dx + dy * dy;
    if (lsq <= 1e-4f) {
        dx = g_st.player_rotation.x;
        dy = g_st.player_rotation.y;
        lsq = dx * dx + dy * dy;
    }
    if (lsq > 1e-6f) {
        const float inv = 1.0f / std::sqrt(lsq);
        *out_dx = dx * inv;
        *out_dy = dy * inv;
    } else {
        *out_dx = 0.0f;
        *out_dy = 1.0f;
    }
}

static float ComputeCamForwardZ() {
    const float cfx = g_st.cam_forward.x;
    const float cfy = g_st.cam_forward.y;
    const float cfz = g_st.cam_forward.z;
    const float clen3 = std::sqrt(cfx * cfx + cfy * cfy + cfz * cfz);
    return (clen3 > 1e-4f) ? (cfz / clen3) : 0.0f;
}

// v4.29 Shared 3-Band 3D Camera-Pitch Classifier (identical across UnityRouterTick, Query Origins, & RankParkourTargetHelper)
enum CamBand : uint8_t {
    CAM_BAND_DOWN = 0,
    CAM_BAND_FWD  = 1,
    CAM_BAND_UP   = 2
};

// v5.65: Elevated-vantage follow-camera downward-band margin (live v5.64 telemetry:
//   Ground Run p50=-3.3 deg, NSO Run p50=-2.0 deg, Wall Hang p50=-4.9 deg,
//   Bar Swing p50=-18.1 deg, Perch/Beam 0x17065DA p50=-22.0 deg).
// Widens ONLY the downward CAM_BAND_DOWN entry threshold on bars (+10 deg -> eff <= -30 deg)
// and perched beams (+6 deg -> eff <= -26 deg) so level rooftop scanning stays CAM_BAND_FWD
// WITHOUT falsely pushing a level 0 deg camera into CAM_BAND_UP!
static inline float GetContextCamDownMarginDeg(bool is_free_hang_swing, bool is_perch_idle) {
    if (is_free_hang_swing) return 10.0f;
    if (is_perch_idle)      return 6.0f;
    return 0.0f;
}

static CamBand ComputeCamBandForAim(float aim_x, float aim_y,
                                    float* out_cam_deg = nullptr,
                                    float* out_eff_deg = nullptr,
                                    float* out_cam_align = nullptr,
                                    float* out_band_w = nullptr,
                                    float extra_down_margin_deg = 0.0f) {
    float cz = ComputeCamForwardZ();
    if (cz < -1.0f) cz = -1.0f;
    if (cz > 1.0f) cz = 1.0f;
    const float cam_deg = std::asin(cz) * 57.2957795f;
    const float eff_deg = cam_deg - g_cfg.cam_neutral_deg;
    const float down_thresh = g_cfg.cam_down_deg + extra_down_margin_deg;
    const float ch = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x + g_st.cam_forward.y * g_st.cam_forward.y);
    const float raw_cam_dot = (ch > 1e-4f) ? ((g_st.cam_forward.x * aim_x + g_st.cam_forward.y * aim_y) / ch) : 1.0f;
    const float cam_align = (raw_cam_dot < 0.0f) ? 0.0f : ((raw_cam_dot > 1.0f) ? 1.0f : raw_cam_dot);
    CamBand cam_band = CAM_BAND_FWD;
    float band_w = 0.0f;
    if (cam_align >= 0.35f) {
        if (eff_deg >= g_cfg.cam_up_deg) cam_band = CAM_BAND_UP;
        else if (eff_deg <= -down_thresh) cam_band = CAM_BAND_DOWN;
        else cam_band = CAM_BAND_FWD;
        band_w = cam_align;
    } else if (raw_cam_dot >= -0.35f) {
        // v4.24 Pass 2: Preserve clear UP/DOWN vertical camera intent on sideways/angled stick (fixes live L25/L668/L1407!)
        if (eff_deg >= g_cfg.cam_up_deg + 4.0f) cam_band = CAM_BAND_UP;
        else if (eff_deg <= -(down_thresh + 4.0f)) cam_band = CAM_BAND_DOWN;
        else cam_band = CAM_BAND_FWD;
        band_w = (cam_band == CAM_BAND_FWD) ? 0.50f : 0.75f;
    } else {
        // v5.20: Match sideways +4.0 deg threshold so looking clearly UP (e.g. +16.7 deg eff) while wall-ejecting
        // back off a wall stays CAM_BAND_UP instead of downgrading to FWD!
        if (eff_deg >= g_cfg.cam_up_deg + 4.0f) cam_band = CAM_BAND_UP;
        else if (eff_deg <= -(down_thresh + 10.0f)) cam_band = CAM_BAND_DOWN;
        else cam_band = CAM_BAND_FWD;
        band_w = (cam_band == CAM_BAND_UP) ? 0.75f : 0.50f;
    }
    if (out_cam_deg) *out_cam_deg = cam_deg;
    if (out_eff_deg) *out_eff_deg = eff_deg;
    if (out_cam_align) *out_cam_align = cam_align;
    if (out_band_w) *out_band_w = band_w;
    return cam_band;
}

// CT #25 drop_to_hang_2 (+0x0677EC3): v6.17 (Pass 96G) full 360-deg 8-way (N/NE/E/SE/S/SW/W/NW) instant swingoff!
// Retired the old 75..105 deg (E/W) sideways kill-zone; only clears instant_swingoff_f when stick is neutral & unlatched.
extern "C" void __cdecl CheckInstantSwingoffStickHelper() {
    if (g_st.swing_launch_latch > 0) return;
    if (std::fabs(g_st.direction_input.x) < 1e-5f && std::fabs(g_st.direction_input.y) < 1e-5f) {
        g_st.instant_swingoff_f = 0;
        return;
    }
    if (!std::isfinite(g_st.relative_input_f)) {
        g_st.instant_swingoff_f = 0;
    }
}

// v5.61 / v6.17 (Pass 96G): Shared swing aim yaw clamp (default SwingSideDeg=180 -> FULL 360-deg 8-way:
// N, NE, E, SE, S 180-deg back, SW, W, NW!). Transactional Hook H2b/H2 restore prevents any hang-point twist
// while keeping Entity.WorldMatrix 1:1 aligned on launch (zero sideways float, zero +0x00BB3187 crash!).
static void ClampSwingAimToShoulder(float fx, float fy, float tx, float ty, float* out_nx, float* out_ny) {
    const float f2 = fx * fx + fy * fy;
    const float t2 = tx * tx + ty * ty;
    if (f2 <= 1e-6f || t2 <= 1e-6f || !std::isfinite(f2) || !std::isfinite(t2)) {
        if (t2 > 1e-6f && std::isfinite(t2)) {
            const float inv_t = 1.0f / std::sqrt(t2);
            *out_nx = tx * inv_t;
            *out_ny = ty * inv_t;
        } else {
            *out_nx = tx;
            *out_ny = ty;
        }
        return;
    }
    const float inv_f = 1.0f / std::sqrt(f2);
    const float inv_t = 1.0f / std::sqrt(t2);
    const float ufx = fx * inv_f;
    const float ufy = fy * inv_f;
    const float utx = tx * inv_t;
    const float uty = ty * inv_t;
    const float cross = ufx * uty - ufy * utx;
    const float dot = std::clamp(ufx * utx + ufy * uty, -1.0f, 1.0f);
    float delta = std::atan2(cross, dot);
    float max_yaw = (g_st.swing_angle_rad > 0.05f) ? g_st.swing_angle_rad
                  : ((g_st.swing_side_rad > 0.05f) ? g_st.swing_side_rad : 3.14159265f);
    if (max_yaw > 3.14159265f) max_yaw = 3.14159265f;  // Full 360-deg 8-way (N/NE/E/SE/S/SW/W/NW) when SwingSideDeg=180!
    if (max_yaw >= 3.12f) {
        *out_nx = utx;
        *out_ny = uty;
        return;
    }
    if (delta > max_yaw) delta = max_yaw;
    else if (delta < -max_yaw) delta = -max_yaw;
    const float c = std::cos(delta);
    const float s = std::sin(delta);
    *out_nx = ufx * c - ufy * s;
    *out_ny = ufx * s + ufy * c;
}

// v6.17 (Pass 96D): Single-owner swing aim vector shared identically across:
//   1) Hook #22 (+0x01E9098 -> +0x16FF341) writing Anvil's [ebp-0xC0] search & open-launch vector WITHOUT
//      ever mutating Entity's live WorldMatrix (eliminates half-rotation on the hang point!), AND
//   2) RankParkourTargetHelper (CTX_SWING) target-cone aim (eliminates 98/106 REJ_CONE search-vs-ranker splits!).
static bool ResolveSwingAim2D(float base_fx, float base_fy, float* out_x, float* out_y) {
    if (!out_x || !out_y) return false;
    float wx = 0.0f, wy = 0.0f, wlen = 0.0f;
    if (g_st.stick_parkour_pushed_f != 0) {
        wx = g_st.direction_input.x;
        wy = g_st.direction_input.y;
        wlen = std::sqrt(wx * wx + wy * wy);
    }
    if (wlen <= 1e-4f && g_st.swing_launch_latch > 0 && g_st.swing_launch_dir_valid != 0u) {
        wx = g_st.swing_launch_dir_x;
        wy = g_st.swing_launch_dir_y;
        wlen = std::sqrt(wx * wx + wy * wy);
    }
    const float b2 = base_fx * base_fx + base_fy * base_fy;
    const bool base_ok = (b2 > 1e-6f && std::isfinite(b2));
    const float ubfx = base_ok ? (base_fx / std::sqrt(b2)) : 0.0f;
    const float ubfy = base_ok ? (base_fy / std::sqrt(b2)) : 0.0f;
    if (wlen <= 1e-4f) {
        const float ch = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x + g_st.cam_forward.y * g_st.cam_forward.y);
        if (ch > 1e-4f) {
            const float cx = g_st.cam_forward.x / ch;
            const float cy = g_st.cam_forward.y / ch;
            if (!base_ok || (ubfx * cx + ubfy * cy) >= 0.0f) {
                wx = cx; wy = cy; wlen = 1.0f;
            } else {
                wx = ubfx; wy = ubfy; wlen = 1.0f;
            }
        } else if (base_ok) {
            wx = ubfx; wy = ubfy; wlen = 1.0f;
        }
    }
    if (wlen <= 1e-4f) return false;
    wx /= wlen;
    wy /= wlen;
    if (base_ok) {
        ClampSwingAimToShoulder(ubfx, ubfy, wx, wy, out_x, out_y);
    } else {
        *out_x = wx;
        *out_y = wy;
    }
    return true;
}

// v6.17 (Pass 96F): Transactional restore called on EVERY stay-on-bar exit (+0x16FF634 H2b / +0x16FF648 H2 -> +0x16FF6A6)
// and as a hang-frame guard in UnityRouterTick so Entity's WorldMatrix is NEVER left half-rotated on a hang point,
// while actual targeted & open-air launches keep the rotated WorldMatrix (zero sideways floating, zero +0x00BB3187 crash!).
extern "C" void __cdecl RestoreSwingTempEntityMatrix() {
    if (g_st.swing_mat_temp_rotated_f == 0u) return;
    g_st.swing_mat_temp_rotated_f = 0u;
    if (g_st.pEntity == 0u) return;
    if (g_base != 0 && !IsSafeReadablePtr(g_st.pEntity + 0x10u, 32u)) return;
    float* right_v = reinterpret_cast<float*>(static_cast<uintptr_t>(g_st.pEntity) + 0x10u);
    float* fwd_v   = reinterpret_cast<float*>(static_cast<uintptr_t>(g_st.pEntity) + 0x20u);
    right_v[0] = g_st.swing_saved_right.x;
    right_v[1] = g_st.swing_saved_right.y;
    right_v[2] = g_st.swing_saved_right.z;
    right_v[3] = g_st.swing_saved_right.w;
    fwd_v[0]   = g_st.swing_saved_fwd.x;
    fwd_v[1]   = g_st.swing_saved_fwd.y;
    fwd_v[2]   = g_st.swing_saved_fwd.z;
    fwd_v[3]   = g_st.swing_saved_fwd.w;
}

// CT #37 Enhanced Direction (+0x01E9098 inside Entity::GetForwardVector(Vec4* out_dir)):
//   - v6.17 (Pass 96F): Transactional rotate-on-search / restore-on-stay for +0x16FF33C (ret == +0x16FF341)!
//     Anvil's SolveParkourTarget (+0x16FF46B), open-air release (+0x16FF656), and 0x0292655B 8-slot blendspace
//     (+0x00BBA720) ALL read Entity's WorldMatrix. We save the true un-twisted Right/Forward, rotate BOTH
//     Entity WorldMatrix and out_dir ([frame_ebx+8]) to ResolveSwingAim2D(saved_fwd) for search + launch, and
//     Hook H2b (+0x16FF634) / Hook H2 (+0x16FF648) immediately restore the saved matrix whenever Ezio stays on the bar!
//     Result: full directional swing ejects with aligned body facing (zero sideways float, zero +0x00BB3187 crash)
//     AND zero half-rotation or compounding 180 shifts on hang points!
//   - Grounded crouch 360-deg steer (crouch_steer_active != 0 && on_hang_free_f == 0) remains intact.
extern "C" int __cdecl ApplyEnhancedDirectionHelper(uint32_t ent_ecx, float* ent_eax, uint32_t frame_ebx = 0u) {
    if (!ent_eax || ent_ecx == 0u || ent_ecx != g_st.pEntity) return 0;

    // 1) Transactional free-hang swing search & launch alignment (+0x16FF33C -> +0x16FF341 ONLY!)
    if (g_st.on_hang_free_f != 0u && g_st.force_swing_f != 0u &&
        g_st.swing_self_flip_f == 0u && g_st.swing_horse_flip_latch == 0u &&
        (g_st.swing_allow_release_f != 0u || g_st.swing_diag_f != 0u)) {
        if (g_st.last_alias == 0x01A2490Bu && g_st.swing_launch_latch == 0u) {
            g_st.swing_diag_f = 0;
            g_st.swing_diag_ticks = 0;
            return 0;
        }
        if (frame_ebx != 0u && IsSafeReadablePtr(frame_ebx + 4u, 8u)) {
            const uint32_t ret_addr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(frame_ebx) + 4u);
            const bool from_swing_search = (g_base != 0)
                ? (ret_addr == static_cast<uint32_t>(g_base + 0x16FF341u))
                : (ret_addr == 0x16FF341u);
            const uint32_t out_ptr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(frame_ebx) + 8u);
            if (from_swing_search && out_ptr != 0u && IsSafeReadablePtr(out_ptr, 16u)) {
                float* right_v = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(ent_eax) + 0x10);
                float* fwd_v   = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(ent_eax) + 0x20);
                if (g_st.swing_mat_temp_rotated_f == 0u) {
                    g_st.swing_saved_right = {right_v[0], right_v[1], right_v[2], right_v[3]};
                    g_st.swing_saved_fwd   = {fwd_v[0],   fwd_v[1],   fwd_v[2],   fwd_v[3]};
                }
                float base_fx = g_st.swing_saved_fwd.x;
                float base_fy = g_st.swing_saved_fwd.y;
                if (!std::isfinite(base_fx) || !std::isfinite(base_fy) ||
                    (base_fx * base_fx + base_fy * base_fy) <= 1e-6f) {
                    base_fx = g_st.player_rotation.x;
                    base_fy = g_st.player_rotation.y;
                }
                float nx = 0.0f, ny = 0.0f;
                if (ResolveSwingAim2D(base_fx, base_fy, &nx, &ny)) {
                    right_v[0] = ny;  right_v[1] = -nx; right_v[2] = 0.0f; right_v[3] = 0.0f;
                    fwd_v[0]   = nx;  fwd_v[1]   = ny;  fwd_v[2]   = 0.0f; fwd_v[3]   = 0.0f;
                    float* out_v = reinterpret_cast<float*>(static_cast<uintptr_t>(out_ptr));
                    out_v[0] = nx;
                    out_v[1] = ny;
                    out_v[2] = 0.0f;
                    out_v[3] = 0.0f;
                    g_st.swing_temp_aim_x = nx;
                    g_st.swing_temp_aim_y = ny;
                    g_st.swing_mat_temp_rotated_f = 1u;
                    g_st.swing_diag_f = 0;
                    g_st.swing_diag_ticks = 0;
                    return 1;
                }
            }
        }
        return 0;
    }

    // 2) Grounded crouch 360-deg steer (unchanged)
    if (g_st.on_hang_free_f == 0u && g_st.crouch_steer_active != 0) {
        const float fx = g_st.crouch_steer_fx;
        const float fy = g_st.crouch_steer_fy;
        const float f2 = fx * fx + fy * fy;
        if (f2 > 1e-6f && std::isfinite(f2)) {
            const float inv = 1.0f / std::sqrt(f2);
            const float nx = fx * inv;
            const float ny = fy * inv;
            float* right_v = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(ent_eax) + 0x10);
            float* fwd_v   = reinterpret_cast<float*>(reinterpret_cast<uint8_t*>(ent_eax) + 0x20);
            fwd_v[0] = nx;   fwd_v[1] = ny;    fwd_v[2] = 0.0f; fwd_v[3] = 0.0f;
            right_v[0] = ny; right_v[1] = -nx; right_v[2] = 0.0f; right_v[3] = 0.0f;
        }
    }
    return 0;
}

// v4.43: Direct 360-deg smooth yaw steering at Entity::SetWorldMatrix (+0x015FB7F) while crouch-walking
// Writes orthonormal Right (row0) & Forward (row1) while letting row2 (Up), row3 (Pos), & OnTransformChanged run natively!
extern "C" void __cdecl ApplyCrouchSteerMatHelper(uint32_t ent_ecx, float* mat_eax) {
    if (!mat_eax || ent_ecx == 0u || ent_ecx != g_st.pEntity) return;
    if (g_st.crouch_steer_active == 0) return;
    const float fx = g_st.crouch_steer_fx;
    const float fy = g_st.crouch_steer_fy;
    const float len2 = fx * fx + fy * fy;
    if (len2 < 1e-6f || !std::isfinite(len2)) return;
    const float inv = 1.0f / std::sqrt(len2);
    const float nx = fx * inv;
    const float ny = fy * inv;
    mat_eax[0] = ny;  mat_eax[1] = -nx; mat_eax[2] = 0.0f; mat_eax[3] = 0.0f;
    mat_eax[4] = nx;  mat_eax[5] = ny;  mat_eax[6] = 0.0f; mat_eax[7] = 0.0f;
}

// v5.80 (Pass 69F): Single-Owner Spring-Damped Native HumanGround 360-deg Turn Control & Idle-Freeze Guard at +0x05C913F
// Runs inside HumanGround::UpdateTurnAngleDiff (+0x05C9070) EVERY frame, 3 instructions before
// HumanGround::UpdateDirection (+0x05CA310 -> SteerVec3 +0x153CA20 -> Entity::SetDirection +0x15FE30)!
//   1) Idle-Freeze Guard: while standing in Idle (human_in_movecycle_f == 0), caps angular velocity gently at
//      1.20/2.20 rad/s so Ezio NEVER spins like a statue on frozen feet during the 1-3 frames before MoveCycle starts!
//   2) Once MoveCycle is active (human_in_movecycle_f != 0), uses SteerVec3's progressive min_turn_rate ([hg+0xA30])
//      < max_turn_rate ([hg+0xA34]) with angle-coupled spring damping & 165ms takeoff ease-in, and records
//      hg_turn_raw_abs_ang for ApplySmoothGroundSteer's turn-driven Walk step-in-place cadence!
//   3) Disarms rigid >=90 deg WaitTurn / >=120 deg RunTurn180 stalls & deadzone RunStop brakes while preserving 0..83 deg leans.
extern "C" void __cdecl TuneHumanGroundTurnHelper(uint32_t hg_esi) {
    if (!IsSafeReadablePtr(hg_esi, 0xBA0u)) return;
    uint8_t* hg = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(hg_esi));
    const uint32_t human_ptr = *reinterpret_cast<const uint32_t*>(hg + 0x08u);
    // v5.78: Verified Anvil Human* -> Entity* chain is [[human_ptr + 0x108] + 0x04] (same as ValidatePlayerHumanPtr)!
    if (!IsSafeReadablePtr(human_ptr, 0x10Cu)) return;
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
    if (!IsSafeReadablePtr(p108, 0x08u)) return;
    const uint32_t ent_ptr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u);
    if (ent_ptr == 0u || ent_ptr != g_st.pEntity) return;

    float* p_a30 = reinterpret_cast<float*>(hg + 0xA30u);
    float* p_a34 = reinterpret_cast<float*>(hg + 0xA34u);
    if (g_st.ground_smooth_steer_f == 0) {
        g_st.hg_turn_raw_abs_ang = 0.0f;
        if (g_st.hg_turn_rate_overridden_f != 0 && g_st.hg_turn_rate_hg_ptr == hg_esi) {
            *p_a30 = g_st.hg_turn_orig_a30;
            *p_a34 = g_st.hg_turn_orig_a34;
            g_st.hg_turn_rate_overridden_f = 0;
        }
        return;
    }

    const float cur_a30 = *p_a30;
    const float cur_a34 = *p_a34;
    if (g_st.hg_turn_rate_overridden_f == 0 || g_st.hg_turn_rate_hg_ptr != hg_esi ||
        std::fabs(cur_a30 - g_st.hg_turn_applied_a30) > 0.05f ||
        std::fabs(cur_a34 - g_st.hg_turn_applied_a34) > 0.05f) {
        g_st.hg_turn_orig_a30 = cur_a30;
        g_st.hg_turn_orig_a34 = cur_a34;
        g_st.hg_turn_rate_hg_ptr = hg_esi;
        if (g_st.hg_turn_logged_f == 0) {
            g_st.hg_turn_logged_f = 1;
#ifndef ACR_TESTER_BUILD
            if (g_cfg.log_actions != 0) {
                const float b90_v = *reinterpret_cast<const float*>(hg + 0xB90u);
                const uint32_t m934_v = *reinterpret_cast<const uint32_t*>(hg + 0x934u);
                LogLine("[GROUND_TURN] +0x5C913F merged vanilla+360 active: orig_a30=%.2f orig_a34=%.2f b90=%.2f m934=%u -> walk=%.1f jog=%.1f sprint=%.1f rad/s cad=%.2fx",
                        static_cast<double>(cur_a30), static_cast<double>(cur_a34),
                        static_cast<double>(b90_v), static_cast<unsigned>(m934_v),
                        static_cast<double>(g_cfg.ground_turn_rate_walk),
                        static_cast<double>(g_cfg.ground_turn_rate_jog),
                        static_cast<double>(g_cfg.ground_turn_rate_sprint),
                        static_cast<double>(g_cfg.ground_turn_step_cadence));
            }
#endif
        }
    }

    float* p_ang = reinterpret_cast<float*>(hg + 0x96Cu);
    const float raw_ang = *p_ang;
    const float abs_ang = std::isfinite(raw_ang) ? std::fabs(raw_ang) : 0.0f;
    g_st.hg_turn_raw_abs_ang = abs_ang;

    // v6.06 (Pass 92): Instant Blended On-Spot 360-deg Turning from Full Sprint (ZERO Giant Semi-Circle!).
    //   - Small aim (<=13 deg / 0.22 rad): steady eff_min = clamp(base_min * 1.45, 1.30, 1.65) (zero micro-jitter).
    //   - Tight smoothstep ramp (13..54 deg / 0.22..0.95 rad) -> 16.0 / 15.5 / 15.0 rad/s (Walk/Jog/Sprint):
    //       * RT Sprint (5.5 m/s @ 15.0 rad/s): R = 0.37m (was 1.06..4.40m!), 90 deg = 105ms (~6.3f), 180 deg = 209ms (~12.6f)
    //       * LT Jog    (4.4 m/s @ 15.5 rad/s): R = 0.28m, 90 deg = 101ms, 180 deg = 203ms
    //       * Walk      (1.8 m/s @ 16.0 rad/s): R = 0.11m, 90 deg = 98ms,  180 deg = 196ms
    //   - Moving vs Idle split: while moving (human_in_movecycle_f != 0), disarm RunTurn180's 1.15m/531ms brake skid
    //     (hg[0xA4C] &= ~1, clamp [hg+0x96C] <= 1.95 rad) so 180 cuts pivot smoothly on the spot in ~12.6 frames with
    //     full banking lean; while standing idle (human_in_movecycle_f == 0), leave WaitTurn_090/180 quick-step untouched!
    float max_rate = g_st.ground_turn_rate_rad;
    if (!(max_rate >= 2.0f && max_rate <= 60.0f && std::isfinite(max_rate))) max_rate = 15.50f;
    const float base_min = (std::isfinite(g_st.hg_turn_orig_a30) && g_st.hg_turn_orig_a30 > 0.20f)
                               ? g_st.hg_turn_orig_a30 : 0.97f;
    const float base_max = (std::isfinite(g_st.hg_turn_orig_a34) && g_st.hg_turn_orig_a34 > 1.00f)
                               ? g_st.hg_turn_orig_a34 : 2.59f;
    float eff_min = std::clamp(base_min * 1.45f, 1.30f, 1.65f);
    const float u_ang = std::clamp((abs_ang - 0.22f) / 0.73f, 0.0f, 1.0f);
    const float s_ang = u_ang * u_ang * (3.0f - 2.0f * u_ang);
    float eff_max = base_max + (std::max(max_rate, base_max) - base_max) * s_ang;
    if (eff_min > eff_max) eff_min = eff_max;

    *p_a30 = eff_min;
    *p_a34 = eff_max;
    *reinterpret_cast<uint32_t*>(hg + 0xA48u) = 0u;  // Always shortest-arc turn!
    if (g_st.human_in_movecycle_f != 0u) {
        hg[0xA4Cu] &= static_cast<uint8_t>(~1u);     // Disarm moving RunTurn180 brake skid; keep WaitTurn while idle!
        if (abs_ang > 1.95f) {
            *p_ang = (raw_ang >= 0.0f) ? 1.95f : -1.95f;
        }
    }
    g_st.hg_turn_applied_a30 = eff_min;
    g_st.hg_turn_applied_a34 = eff_max;
    g_st.hg_turn_rate_overridden_f = 1;

    // Stick pushed / 1-tick flick crossing -> suppress accidental RunStop; stick released (>=2t) on MoveCycle -> instant RunStop!
    const uint32_t move_in = *reinterpret_cast<const uint32_t*>(hg + 0x10u);
    if (IsSafeReadablePtr(move_in, 0x100u)) {
        uint8_t* p_stop_req = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(move_in) + 0xF9u);
        if (g_st.ground_suppress_runstop_f != 0) {
            *p_stop_req = 0u;
        } else if (g_st.human_in_movecycle_f != 0u && g_st.ground_stick_idle_ticks >= 2u) {
            *p_stop_req = 1u;  // Immediate MoveCycle -> RunStop (zero 1s slow-jog coast!)
        }
    }
}

// ---------------------------------------------------------------------------
// 2. Spatial Search Origin Boosts & Single-Owner AABB Policy (v5.66)
// ---------------------------------------------------------------------------
enum SearchBoxCaller : uint8_t {
    SBOX_SM0_FALLBACK = 0,  // PrepareSearchMode0BoxHelper (#140/#142 hang/swing/wall fallback)
    SBOX_COORDS       = 1,  // ApplyVaultCoordsHelper (ctx 1=swing, 3=wall, 4=NSO/roof)
    SBOX_GROUND       = 2,  // GetGroundQueryOriginHelper (Ground Block 1 SM4 + SM0/SM1)
    SBOX_NSO          = 3   // GetNsoQueryOriginHelper (NSO Run SM4 + SM0)
};

struct SearchBoxSpec {
    bool expand_sm4 = false;
    Vec4 sm4_max = {0.85f, 4.20f, 2.60f, 0.0f};
    bool expand_min = false;
    Vec4 sm0_min = {-1.00f, 0.50f, -5.00f, 0.0f};
    bool expand_max = false;
    Vec4 sm0_max = {1.00f, 9.00f, 4.10f, 0.0f};
};

// v5.66: Single-owner spatial search AABB resolver (replaces 4 duplicated SM0/SM4 blocks).
//   - Tight lateral corridors (+/-1.00m normal, +/-1.15m FG, +0.85/+1.10m SM4) — ZERO +/-1.45/1.55m sideways snaps!
//   - Passive vs. Explicit SM4 Block-1 Split:
//       * Passive LT/RT + stick (no A/B/RB/LB): SM4 stays vanilla tight (2.0m x 1.3m) so stairs, awnings,
//         low beams, and wall-runs flow smoothly without 4m early rips.
//       * Explicit A / B / RB / LB (Manual Jump, Force-Foot, Force-Grab, Vault, Flip): expands SM4 to
//         full athletic reach + multi-candidate collection (#139) so Step-1 skips & big gaps lock cleanly!
static SearchBoxSpec ComputePlayerSearchBoxes(SearchBoxCaller caller, uint8_t coords_ctx = 0u, bool allow_sm4 = false) {
    SearchBoxSpec out{};
    if (g_cfg.enabled == 0 || g_cfg.parkour_context == 0 || g_st.v4_vanilla_target_f != 0 ||
        g_st.freeform_enable != 0 || g_st.target_rank_mode == 0) {
        return out;
    }
    const bool fg_box = (g_st.forced_hang_enable != 0 || g_st.dive_beam_enable != 0 || g_st.dive_beam_far_enable != 0);
    const bool is_rt = (g_st.target_rank_mode == 2 || g_st.dive_beam_far_enable != 0);
    const bool rt_vault = ((caller == SBOX_GROUND || caller == SBOX_NSO) && g_st.vault_enable != 0 && g_st.target_rank_mode == 2);
    const bool explicit_cmd = fg_box || rt_vault ||
                              (g_st.manual_jump_pulse_ticks > 0u) || (g_st.a_press_jump_f != 0u) ||
                              (g_st.forced_step_enable != 0u) || (g_st.trick_intent_ticks > 0u);

    // 1) SM4 (Ground Block 1 + HumanNSO::Run search_mode=4) — expanded ONLY on explicit A/B/RB/LB commands
    //    so passive mid-roof/stairs/awnings stay vanilla tight (2.0m x 1.3m) while edge/gap/beam SM0 (0.5..9.0m)
    //    gives RT full athletic Step-1 skip -> Step-2 reach and LT close 0.65..3.60m stepping-stones!
    if (allow_sm4 && (caller == SBOX_GROUND || caller == SBOX_NSO) &&
        g_st.on_vault_f == 0 && g_st.wall_entry_active_f == 0 && explicit_cmd) {
        if (fg_box) {
            out.sm4_max = {
                is_rt ? 1.10f : 0.85f,
                is_rt ? std::max(g_cfg.rt_block1_fwd_max, 5.40f) : 4.00f,
                is_rt ? 5.60f : 4.20f,
                0.0f
            };
            out.expand_sm4 = true;
        } else if (rt_vault || (g_st.target_rank_mode == 2 && g_st.stick_parkour_pushed_f != 0 &&
                                g_cfg.rt_block1_fwd_max > 2.00f && g_cfg.rt_block1_up_max > 1.30f)) {
            float blk1_up = (g_st.live_cam_band == CAM_BAND_UP)
                ? std::max(g_cfg.rt_block1_up_max, 5.60f)
                : ((caller == SBOX_NSO && g_st.live_cam_band == CAM_BAND_FWD)
                    ? std::max(g_cfg.rt_block1_up_max, 3.85f)
                    : g_cfg.rt_block1_up_max);
            if (rt_vault && blk1_up < 4.20f) blk1_up = 4.20f;
            const float blk1_fwd = rt_vault ? std::max(g_cfg.rt_block1_fwd_max, 5.60f) : g_cfg.rt_block1_fwd_max;
            out.sm4_max = {0.85f, blk1_fwd, blk1_up, 0.0f};
            out.expand_sm4 = true;
        } else if (g_st.target_rank_mode == 1 && g_st.stick_parkour_pushed_f != 0) {
            const float lt_fwd = std::clamp(g_cfg.lt_jump_dist, 2.20f, 3.20f);
            const float lt_up = (g_st.live_cam_band == CAM_BAND_UP) ? 3.50f
                              : ((caller == SBOX_NSO) ? 2.40f : 2.10f);
            out.sm4_max = {0.85f, lt_fwd, lt_up, 0.0f};
            out.expand_sm4 = true;
        }
    }

    // 2) SM0/SM1 (Edge / Gap / Wall-Eject / Swing spatial search boxes) — tight +/-1.00m (+/-1.15m FG)!
    const bool suppress_perch_coords = (caller == SBOX_COORDS && g_st.swing_horse_flip_perch_latch != 0);
    if (fg_box && !suppress_perch_coords) {
        float zmin = std::min(-6.50f, g_cfg.cam_down_box_min_z);
        if (zmin < -11.00f) zmin = -11.00f;
        out.sm0_min = {-1.15f, 0.05f, zmin, 0.0f};
        out.expand_min = true;
        out.sm0_max = {1.15f, 8.20f, is_rt ? 5.60f : 4.60f, 0.0f};
        out.expand_max = true;
    } else if (g_st.live_cam_band == CAM_BAND_UP && !suppress_perch_coords) {
        out.sm0_min = {-1.00f, 0.08f, -5.00f, 0.0f};
        out.expand_min = true;
        out.sm0_max = {1.00f, 9.00f, is_rt ? 5.60f : 4.60f, 0.0f};
        out.expand_max = true;
    } else if (g_st.live_cam_band == CAM_BAND_DOWN && g_cfg.cam_down_box_min_z < -5.00f) {
        float zmin = g_cfg.cam_down_box_min_z;
        if (zmin < -11.00f) zmin = -11.00f;
        const float min_y = (caller == SBOX_GROUND || caller == SBOX_NSO) ? 0.05f : 0.50f;
        out.sm0_min = {-1.00f, min_y, zmin, 0.0f};
        out.expand_min = true;
    } else if (rt_vault) {
        out.sm0_max = {1.00f, 8.20f, 4.60f, 0.0f};
        out.expand_max = true;
    } else if (g_st.live_cam_band == CAM_BAND_FWD && !suppress_perch_coords) {
        if (caller == SBOX_SM0_FALLBACK || (caller == SBOX_COORDS && (coords_ctx == 1u || coords_ctx == 3u))) {
            out.sm0_min = {-1.00f, 0.50f, -5.00f, 0.0f};
            out.expand_min = true;
            out.sm0_max = {1.00f, 9.00f, is_rt ? 4.80f : 4.10f, 0.0f};
            out.expand_max = true;
        } else if (caller == SBOX_GROUND && g_st.on_vault_f == 0 && g_st.wall_entry_active_f == 0) {
            out.sm0_max = {1.00f, 9.00f, is_rt ? 4.80f : 4.10f, 0.0f};
            out.expand_max = true;
        } else if (caller == SBOX_NSO && g_st.on_vault_f == 0 && g_st.wall_entry_active_f == 0) {
            out.sm0_min = {-1.00f, 0.08f, -5.00f, 0.0f};
            out.expand_min = true;
            out.sm0_max = {1.00f, 9.00f, 3.95f, 0.0f};
            out.expand_max = true;
        }
    }
    return out;
}

static void ApplyPlayerSearchBoxes(SearchBoxCaller caller, uint8_t coords_ctx = 0u, bool allow_sm4 = false) {
    const SearchBoxSpec spec = ComputePlayerSearchBoxes(caller, coords_ctx, allow_sm4);
    if (spec.expand_sm4) {
        g_st.rt_block1_box_max = spec.sm4_max;
        g_st.rt_block1_expand_f = 1;
        g_st.rt_block1_multi_f = 1;
    }
    if (spec.expand_min) {
        g_st.down_box_min = spec.sm0_min;
        g_st.down_box_expand_f = 1;
    }
    if (spec.expand_max) {
        g_st.up_box_max = spec.sm0_max;
        g_st.up_box_expand_f = 1;
    }
}

// v4.37/v5.66: Exact player-entity guarded search_mode=0 AABB override helper for #140 (+0x1546836 box_min)
// & #142 (+0x1546873 box_max). Delegates 100% to single-owner ComputePlayerSearchBoxes!
extern "C" uint8_t __cdecl PrepareSearchMode0BoxHelper(const uint8_t* ebx, int is_max) {
    if (!ebx || g_st.pEntity == 0) return 0u;
    const uint32_t ent = *reinterpret_cast<const uint32_t*>(ebx + 0x3Cu);
    if (ent != g_st.pEntity) return 0u;
    const SearchBoxSpec spec = ComputePlayerSearchBoxes(SBOX_SM0_FALLBACK);
    if (is_max != 0) {
        if (!spec.expand_max) return 0u;
        g_st.sm0_box_tmp = spec.sm0_max;
        return 1u;
    }
    if (!spec.expand_min) return 0u;
    g_st.sm0_box_tmp = spec.sm0_min;
    return 1u;
}

// v4.55 Pass A: Static ASLR-safe 0x70-byte ParkourCandidate & refcounted handle for Phase-2 Passover Hub exits
alignas(16) static uint32_t g_fake_cand_handle[4] = {0u, 0x00010000u, 0u, 0u};
alignas(16) static uint8_t g_vault_open_cand[0x70] = {};
alignas(16) static uint8_t g_vault_lip_cand[0x70] = {};

// v5.06 (Design 2): Test-injectable hooks for direct HumanMovement::SetState(7) & Trajectory::SetProgress offline tests
using FnDirectVaultEnterForTest = int(__cdecl*)(uint32_t human_ptr, const uint8_t* cand, float fx, float fy);
static FnDirectVaultEnterForTest g_test_direct_vault_enter = nullptr;
using FnSetTrajProgressForTest = void(__cdecl*)(uint32_t human_ptr, float progress);
static FnSetTrajProgressForTest g_test_set_traj_progress = nullptr;
using FnGetTrajInactiveProgressForTest = int(__cdecl*)(uint32_t human_ptr, float* out_progress);
static FnGetTrajInactiveProgressForTest g_test_get_traj_inactive_progress = nullptr;

// Forward declarations for mover helpers defined below
static void ClearVaultMoverTrajectory(uint32_t human_ptr);
static void SetVaultMoverTrajectoryProgress(uint32_t human_ptr, float progress);
static void ApplyVaultWideMoverPose(uint32_t human_ptr, float fx, float fy, float px, float py, float pz);
static void RestoreVaultWideSurfacePose(uint32_t human_ptr);
static void ResetVaultWideFinishState(uint32_t action_comp);
static int StartUnifiedStage3Finish(uint32_t human_ptr, uint32_t action_comp, const Vec4& ent_pos);
static inline uint8_t GetVaultStage2OverMaxTicks(uint8_t style);

// v5.07 (Design 2): Resolve live player HumanMovement* on HumanGround BEFORE any prior HumanInAir jump!
// Verified in ACRSP.exe (+0x15D883A & +0x0BAAF78 `lea eax, [ecx + 0x10c]`):
// AssassinTaskGround saves [ah+0x10]->GetInterface(0) (= HumanMovement + 0x10C) at [ebp - 0x2C] (never overwritten)!
// (Note: [ebp - 0x68] is GetInterface(0x0F) = HumanGround's parkour-query interface, NOT HumanMovement + 0x10C.)
static uint32_t ResolveGroundHumanPtr(const uint8_t* frame_ebp) {
    if (ValidatePlayerHumanPtr(g_st.pPlayerHuman)) {
        return g_st.pPlayerHuman;
    }
    if (frame_ebp != nullptr && (g_base == 0 || IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(frame_ebp) - 0x2Cu), 4u))) {
        const uint32_t iface0 = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x2Cu);
        const uint32_t cand_human = (iface0 > 0x10Cu) ? (iface0 - 0x10Cu) : 0u;
        if (ValidatePlayerHumanPtr(cand_human)) {
            g_st.pPlayerHuman = cand_human;
            return cand_human;
        }
    }
    return 0u;
}

struct AcrDirectVaultCbCtx {
    uint32_t human_ptr;
    uint32_t state_mgr;
    const uint8_t* cand;
    float init_progress;
};

struct AcrStateTransitionCb {
    uint32_t pad0;
    uint32_t pad1;
    void* user_ctx;
    void(__cdecl* fn)(void* cb, void* ctx);
};

static void __cdecl DirectHumanVaultTransitionCb(void* /*cb*/, void* raw_ctx) {
    const auto* ctx = static_cast<const AcrDirectVaultCbCtx*>(raw_ctx);
    if (!ctx || ctx->human_ptr == 0u || ctx->state_mgr == 0u || ctx->cand == nullptr || g_base == 0u) return;
    using FnGetStateData = uint8_t*(__fastcall*)(void* state_mgr_ecx, void* edx);
    using FnCopyTarget   = void(__fastcall*)(void* dst_ecx, void* edx, const void* src);
    auto fn_get_sd = reinterpret_cast<FnGetStateData>(g_base + 0x08380F0u);
    auto fn_copy   = reinterpret_cast<FnCopyTarget>(g_base + 0x062DB00u);
    uint8_t* sd = fn_get_sd(reinterpret_cast<void*>(static_cast<uintptr_t>(ctx->state_mgr)), nullptr);
    if (!sd || !IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(sd)), 0x160u)) return;
    const uint32_t src_handle = *reinterpret_cast<const uint32_t*>(ctx->cand + 0x5Cu);
    if (src_handle == 0u || !IsSafeReadablePtr(src_handle, 0x10u)) return;
    *reinterpret_cast<float*>(sd + 0x150u) = 0.5f;
    fn_copy(sd + 0xA0u, nullptr, ctx->cand);
    *reinterpret_cast<uint32_t*>(sd + 0x5Cu) = 0x0Cu;  // HumanVault sub-mode!
    *reinterpret_cast<uint32_t*>(sd + 0x60u) = 0u;     // v5.07: Guarantee Stage-2 gate [sd+0x60]==0 before HumanLedge::OnEnter!
    // v5.06: Explicitly write native Trajectory::SetProgress (+0x042D820) + clear bits 0..2 so
    // Trajectory::GetProgress (+0x042D7F0) returns exact 1.0f (roof lip / flush curb -> Frame-0 Stage-2)
    // OR 0.0f (close obstacle -> grounded Phase-0 hand-plant glide up to lip, ZERO deadlock & ZERO HumanInAir!).
    SetVaultMoverTrajectoryProgress(ctx->human_ptr, ctx->init_progress);
}

// v5.06 (Design 2): Enter HumanVault (State 7, mode 0xC) DIRECTLY from HumanGround with ZERO HumanInAir Entry arc!
//   - Roof lip or flush curb (h <= 0.35m && |dz| <= 0.25m): Trajectory progress = 1.0f -> Stage-2 Over on Frame 0!
//   - Close obstacle (crate/rail/wall 0.36..1.55m ahead or dz > 0.25m): grounded 5..12t Phase-0 hand-plant glide
//     INSIDE HumanVault smoothly carries Ezio up to the obstacle lip (cand+0x00), then sets progress = 1.0f so
//     HumanVault::Update probes 0x00FB8A40 right at the lip (accurate is_thin + zero torso clipping)!
static int EnterHumanVaultDirectFromGround(uint32_t human_ptr, const uint8_t* cand, float fx, float fy,
                                           const char* src_tag, float h_dist, float dz_val, bool is_roof_lip) {
    if (g_cfg.enabled == 0 || cand == nullptr || g_st.on_vault_f != 0 || g_st.on_air_f != 0) return 0;
    if (!ValidatePlayerHumanPtr(human_ptr)) return 0;

    uint8_t style = (g_st.v4_vault_variant >= 1u && g_st.v4_vault_variant <= 3u) ? g_st.v4_vault_variant : 0u;
    if (style < 1u || style > 3u) {
        g_st.v4_vault_rng_idx = static_cast<uint8_t>((g_st.v4_vault_rng_idx + 1u) % 3u);
        style = static_cast<uint8_t>(g_st.v4_vault_rng_idx + 1u);
    }

    const Vec4 lip_pos = *reinterpret_cast<const Vec4*>(cand + 0x00u);
    Vec4 start_pos = g_st.player_coords;
    if (g_base != 0u && IsSafeReadablePtr(human_ptr, 0x110u)) {
        const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
        const uint32_t ent = (p108 != 0u && IsSafeReadablePtr(p108, 0x10u))
                                 ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u) : 0u;
        if (ent != 0u && IsSafeReadablePtr(ent, 0x50u)) {
            const Vec4 ep = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(ent) + 0x40u);
            if (std::isfinite(ep.x) && std::isfinite(ep.y) && std::isfinite(ep.z)) {
                start_pos = ep;
            }
        }
    }

    // v5.31/v5.36 ([A-25]): Direct Hang-to-Vault ("hang_wall") ALWAYS runs upward Phase-0 glide with #149 Mantle-Up
    // Kong lifting Ezio smoothly OVER the lip before Stage-2 Over (ZERO below-the-lip HumanHang stall!).
    // Perched/roof-lip/flush-standing vaults keep Frame-0 Stage-2 entry; moving ground (>0.55m) uses Phase-0 approach.
    const bool is_hang_src = (src_tag != nullptr && std::strncmp(src_tag, "hang_", 5) == 0);
    const bool is_perch_drop_src = (src_tag != nullptr && std::strncmp(src_tag, "nso_perch", 9) == 0);
    const bool is_close_stand = (h_dist <= 0.55f && dz_val <= 0.35f);
    const bool is_high_mantle = (!is_roof_lip && dz_val >= 1.15f && h_dist <= 1.65f);
    const bool is_lip_approach = (is_roof_lip && h_dist > 0.65f);
    // v6.16 (Pass 95C-6): Only true underfoot nso_perch drops skip Phase-0 glide; nso_idle_obs / nso_run_obs
    // targeting an obstacle 0.80..1.55m ahead MUST glide up to the obstacle lip instead of firing Stage-2 from Ezio's feet!
    const bool need_phase0_glide = is_hang_src || is_lip_approach || !(is_roof_lip || is_perch_drop_src || is_close_stand || (is_high_mantle && h_dist <= 0.65f));
    const bool is_vault_down_drop = !is_hang_src && (is_roof_lip || is_perch_drop_src || dz_val <= -0.45f);
    uint8_t ctx_clip = 0u;
    if (is_hang_src) {
        ctx_clip = 1u;  // #149 Mantle-Up Kong (0x01C3217A, FROMAI, 0.567s) lifts Ezio cleanly from hang OVER the lip!
    } else if (is_vault_down_drop) {
        ctx_clip = 2u;  // v6.11 (Pass 95C): High-to-low / roof-lip vault-down -> Kong plays #6610 2nd half only; Dash & 360 play whole clip!
    } else if (is_high_mantle && style == 1u) {
        ctx_clip = 1u;  // #149 Mantle-Up Kong (0x01C3217A, FROMAI, 0.567s)
    }
    const float v_rate = GetVaultPlayRate();
    uint8_t p0_max_ticks = 0u;
    if (need_phase0_glide) {
        int mt = 0;
        if (is_hang_src) {
            mt = static_cast<int>((std::fabs(dz_val) / 0.085f + 2.0f) / v_rate + 0.5f);
            if (mt < 10) mt = 10;
            if (mt > 16) mt = 16;
        } else {
            const float span = std::max(h_dist, std::fabs(dz_val));
            mt = static_cast<int>((span / 0.11f + 4.5f) / v_rate + 0.5f);
            if (mt < 7) mt = 7;
            if (mt > 16) mt = 16;
        }
        p0_max_ticks = static_cast<uint8_t>(mt);
    }

    if (g_test_direct_vault_enter != nullptr) {
        if (g_test_direct_vault_enter(human_ptr, cand, fx, fy) == 0) return 0;
        SetVaultMoverTrajectoryProgress(human_ptr, need_phase0_glide ? 0.0f : 1.0f);
    } else {
        if (g_base == 0u) return 0;
        if (!IsSafeReadablePtr(human_ptr, 0x110u)) return 0;
        const uint8_t slot = *reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(human_ptr) + 0x100u);
        if (slot >= 8u) return 0;
        const uint32_t fsm = human_ptr + 8u + static_cast<uint32_t>(slot) * 0x30u;
        if (!IsSafeReadablePtr(fsm, 0x30u)) return 0;
        const uint32_t cur_state = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(fsm) + 0x14u);
        if (!IsSafeReadablePtr(cur_state, 0x18u)) return 0;
        const uint32_t state_mgr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(cur_state) + 0x0Cu);
        if (!IsSafeReadablePtr(state_mgr, 0x28u)) return 0;

        // Keep exact current world position (ZERO teleport!), align facing yaw toward lip/obstacle
        if (std::isfinite(start_pos.x) && std::isfinite(start_pos.y) && std::isfinite(start_pos.z) &&
            std::fabs(fx) + std::fabs(fy) > 0.5f) {
            ApplyVaultWideMoverPose(human_ptr, fx, fy, start_pos.x, start_pos.y, start_pos.z);
        }

        AcrDirectVaultCbCtx ctx{human_ptr, state_mgr, cand, need_phase0_glide ? 0.0f : 1.0f};
        AcrStateTransitionCb cb{0u, 0u, &ctx, &DirectHumanVaultTransitionCb};
        using FnSetHumanState = void(__fastcall*)(void* human_ecx, void* edx, int new_state, AcrStateTransitionCb* cb_ptr);
        auto fn_set_state = reinterpret_cast<FnSetHumanState>(g_base + 0x0068B90u);
        fn_set_state(reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr)), nullptr, 7, &cb);
    }

    ResetVaultWideFinishState(g_st.pPlayerActionComp);
    g_st.v4_vault_entry_rt = (g_st.target_rank_mode == 2u) ? 1u : 0u;
    g_st.vault_jump_interrupt_f = 0u;
    g_st.vault_ji_commit_pending_f = 0u;
    g_st.vault_ji_real_jump_f = 0u;
    g_st.vault_ji_breakout_fired_f = 0u;
    g_st.vault_rt_carry_f = 0u;
    g_st.vault_rt_carry_style = 0u;
    g_st.vault_hang_180_latch_f = 0u;
    g_st.vault_180_far_dist = 0.0f;
    g_st.vault_touch_ticks = 0u;
    g_st.vault_over_ticks = 0u;
    g_st.vault_over_started_f = 0u;
    g_st.vault_context_clip = ctx_clip;
    g_st.rt_vault_convert_f = 0u;
    g_st.vault_enable = 0u;
    g_st.v4_native_vault_armed_ticks = 0u;
    g_st.v4_air_vault_timing_ticks = 0u;
    g_st.vault_entry_anim_var = style;
    g_st.vault_entry_anim_tick = g_st.tick_counter;
    g_st.vault_mirror_f = (ctx_clip == 0u) ? ResolveVaultMirrorSide(style, fx, fy, 0u) : 0u;
    g_st.vault_mirror_locked_f = (ctx_clip == 0u && (style == 2u || style == 3u)) ? 1u : 0u;
    g_st.vault_commit_pulse_f = 1u;
    g_st.vault_from_roof_lip_f = is_roof_lip ? 1u : 0u;
    g_st.vault_direct_valid_f = 1u;
    g_st.vault_direct_enter_tick = g_st.tick_counter;
    g_st.vault_direct_lip = lip_pos;
    g_st.vault_direct_fx = fx;
    g_st.vault_direct_fy = fy;
    g_st.vault_phase0_glide_active = need_phase0_glide ? 1u : 0u;
    g_st.vault_phase0_ticks = 0u;
    g_st.vault_phase0_max_ticks = p0_max_ticks;
    g_st.vault_phase0_last_tick = 0u;
    g_st.vault_phase0_start = start_pos;
    g_st.vault_phase0_lip = lip_pos;
    g_st.on_vault_f = 1u;
    g_st.on_ground_f = 0u;
    g_st.on_nso_f = 0u;
    if (is_hang_src) {
        g_st.on_hang_f = 0u;
        g_st.on_hang_wall_f = 0u;
        g_st.on_hang_free_f = 0u;
        g_st.roam_hang_vault_latch = 0u;
        g_st.rb_hang_vault_swap_ticks = 0u;
        g_st.vault_hang_sustain_ticks = 18u;
    }
    g_st.trick_used_this_air = 0u;
    g_st.trick_intent_ticks = 0u;
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_DIRECT_ENTER] src=%s var=%u ctx=%u mode=%s h=%.2fm dz=%+.2fm p0=%ut",
                src_tag ? src_tag : "ground",
                static_cast<unsigned>(style),
                static_cast<unsigned>(ctx_clip),
                (g_st.target_rank_mode == 2u) ? "RT" : "LT",
                static_cast<double>(h_dist), static_cast<double>(dz_val),
                static_cast<unsigned>(p0_max_ticks));
    }
#else
    (void)src_tag; (void)h_dist; (void)dz_val;
#endif
    return 1;
}

// v5.07: Exact bit-identical reader of native Trajectory::GetProgress (+0x042D7F0) for inactive-trajectory self-heal.
// Returns true ONLY when mover->traj is INACTIVE (bit 0 == 0, so the engine cannot self-advance it!) AND progress < 1.0f.
static bool IsVaultMoverTrajectoryStalledInactive(uint32_t human_ptr, float* out_progress) {
    if (g_test_get_traj_inactive_progress != nullptr) {
        return g_test_get_traj_inactive_progress(human_ptr, out_progress) != 0;
    }
    if (human_ptr == 0u || g_base == 0u) return false;
    FnGetPhysMover fn_get_mover = g_test_get_phys_mover;
    if (fn_get_mover == nullptr) fn_get_mover = reinterpret_cast<FnGetPhysMover>(g_base + 0x01BEDA0u);
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
    if (p108 == 0u || !IsSafeReadablePtr(p108, 0x10u) || fn_get_mover == nullptr) return false;
    void* mover = fn_get_mover(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
    if (mover == nullptr) return false;
    const uint32_t m_addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mover));
    if (!IsSafeReadablePtr(m_addr, 0x500u)) return false;
    const uint32_t traj = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(mover) + 0x4F8u);
    if (traj < 0x10000u || !IsSafeReadablePtr(traj, 0x20u)) return false;
    const uint8_t flags = *reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(traj) + 0x0Cu);
    if ((flags & 0x01u) != 0u) return false;  // Active trajectory (e.g. HumanInAir arrival) -> engine advances it natively!
    const uint32_t inner = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(traj) + 0x18u);
    if (inner < 0x10000u) return false;       // inner==0 -> Traj::GetProgress (+0x042D817) returns 1.0f already!
    const bool bit3 = ((flags >> 3u) & 1u) != 0u;
    const uint32_t p_off = bit3 ? 0x08u : 0xB8u;
    if (!IsSafeReadablePtr(inner + p_off, 4u)) return false;
    const float prog = *reinterpret_cast<const float*>(static_cast<uintptr_t>(inner) + p_off);
    if (out_progress) *out_progress = prog;
    return (!std::isfinite(prog) || prog < 0.999f);
}

// v5.07 (Design 2): Grounded Phase-0 Hand-Plant Glide + Inactive-Trajectory Self-Heal inside HumanVault (+0x0683910)!
// Runs on every player HumanVault::OuterUpdate tick (arg0==0) BEFORE HumanVault::Update (+0x0679D20):
//   - Active Phase-0 glide: carries Ezio smoothly onto close obstacle lip (5..12t, ZERO HumanInAir), then unlocks 1.0f!
//   - Inactive-trajectory self-heal: if Phase-0 is NOT active, Stage-2 has NOT started ([sd+0x60]==0), and mover->traj is
//     inactive (bit0==0) with progress < 1.0f, immediately forces SetProgress(1.0f) so a running-loop deadlock is impossible!
extern "C" void __cdecl TickVaultPhase0ApproachHelper(uint32_t hv_ecx) {
    if (g_cfg.enabled == 0 || hv_ecx == 0u) return;
    uint32_t human_ptr = 0u;
    if (!ValidatePlayerHumanState(hv_ecx, &human_ptr, nullptr, 0x20u)) {
        g_st.vault_phase0_glide_active = 0u;
        return;
    }
    if (g_st.vault_phase0_glide_active == 0u) {
        if (g_st.vault_over_started_f == 0u) {
            bool sd60_zero = true;
            if (g_base != 0u) {
                const uint32_t sd_addr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(hv_ecx) + 0x10u);
                if (IsSafeReadablePtr(sd_addr, 0x64u)) {
                    sd60_zero = (*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(sd_addr) + 0x60u) == 0u);
                }
            }
            float stalled_p = 1.0f;
            if (sd60_zero && IsVaultMoverTrajectoryStalledInactive(human_ptr, &stalled_p)) {
                SetVaultMoverTrajectoryProgress(human_ptr, 1.0f);
#ifndef ACR_TESTER_BUILD
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_P0_UNSTUCK] unlocked inactive traj progress=%.2f -> 1.00", static_cast<double>(stalled_p));
                }
#endif
            }
        }
        return;
    }
    // v5.47: If HumanVault::Update already entered Stage-2 (e.g. mover->traj->inner==NULL on first ground vault
    // so Traj::GetProgress returned 1.0f immediately), yield IMMEDIATELY so Phase-0 NEVER fights Stage-2 mover!
    if (g_st.vault_over_started_f != 0u) {
        g_st.vault_phase0_glide_active = 0u;
        return;
    }
    if (g_st.tick_counter != 0u && g_st.vault_phase0_last_tick == g_st.tick_counter) return;
    g_st.vault_phase0_last_tick = g_st.tick_counter;

    const uint8_t max_t = (g_st.vault_phase0_max_ticks >= 4u) ? g_st.vault_phase0_max_ticks : 6u;
    const uint8_t style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                              ? g_st.vault_entry_anim_var : 1u;

    // Frame 0: submit custom Stage-1 Entry (#107/#97/#98 or mirrored L/R) at VaultPlayRate with distance-trimmed start!
    if (g_st.vault_phase0_ticks == 0u) {
        uint32_t action_comp = g_st.pPlayerActionComp;
        if (action_comp == 0u && g_base != 0) {
            const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
            if (p108 != 0u && IsSafeReadablePtr(p108, 0x10u)) {
                using FnGetActionComp = void*(__fastcall*)(void* p108_ecx, void* edx);
                auto fn_ac = reinterpret_cast<FnGetActionComp>(g_base + 0x01BED80u);
                action_comp = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(
                    fn_ac(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr)));
            }
        }
        FnFindActionForTest fn_find = ResolveFindActionFn();
        FnSubmitAction fn_submit = g_test_submit_action;
        FnResetWeights fn_reset_w = g_test_reset_weights;
        FnSetWeight fn_set_w = g_test_set_weight;
        if (fn_submit == nullptr && g_base != 0) fn_submit = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
        if (fn_reset_w == nullptr && g_base != 0) fn_reset_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
        if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);
        if (action_comp != 0u && fn_submit != nullptr && EnsureActionCompReadyOrEvict(action_comp)) {
            void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
            const bool is_mantle_p0 = (g_st.vault_context_clip == 1u);
            uint32_t entry_alias = is_mantle_p0 ? ALIAS_VAULT_MANTLE_149 : GetVaultEntryAlias(style, false);
            void* act_ptr = is_mantle_p0
                                ? ((fn_find != nullptr) ? SafeFindAction(action_comp, entry_alias, fn_find) : reinterpret_cast<void*>(1))
                                : FindVaultActionWithMirrorFallback(
                                      fn_find, comp_ptr,
                                      GetVaultEntryAlias(style, false), GetVaultEntryAlias(style, true),
                                      &entry_alias, &g_st.vault_mirror_f);
            if (act_ptr != nullptr) {
                if (fn_find != nullptr) ApplyHostAutoBlendFlag(act_ptr, false);
                const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
                fn_submit(comp_ptr, nullptr, entry_alias, 0, 0, ch_mask);
                if (fn_reset_w != nullptr) fn_reset_w(comp_ptr, nullptr, 0);
                if (fn_set_w != nullptr) fn_set_w(comp_ptr, nullptr, 0, 1.0f, 0);
                const float raw_dur = is_mantle_p0 ? 0.566667f : GetVaultEntryDurSec(style);
                const float glide_sec = static_cast<float>(max_t) / 60.0f;
                // v5.47: ONE unified vault gait playrate (zero 0.72x slow-mo Phase-0 stretch!)
                const float r = GetVaultPlayRate();
                const float dz_init = g_st.vault_phase0_lip.z - g_st.vault_phase0_start.z;
                float seek_t = 0.0f;
                if (!(is_mantle_p0 && dz_init > 0.80f) && glide_sec > 0.05f && raw_dur > glide_sec * r + 0.01f) {
                    seek_t = std::min(0.45f * raw_dur, std::max(0.0f, raw_dur - glide_sec * r));
                }
                if (std::fabs(r - 1.0f) > 0.005f && SafeSetLayerPlayRate(action_comp, r)) {
                    g_st.vault_wide_rate_active = 1u;
                }
                if (seek_t > 0.005f) {
                    SafeSetCurrentTime(action_comp, seek_t);
                }
            }
        }
    }

    if (g_st.vault_phase0_ticks < 255u) ++g_st.vault_phase0_ticks;
    float u = static_cast<float>(g_st.vault_phase0_ticks) / static_cast<float>(max_t);
    if (u > 1.0f) u = 1.0f;
    const float dz_p0 = g_st.vault_phase0_lip.z - g_st.vault_phase0_start.z;
    float xy_ease = 0.50f * u + 0.50f * (1.0f - (1.0f - u) * (1.0f - u));
    float z_ease = xy_ease;
    float hop_amp = (g_st.vault_from_roof_lip_f != 0u) ? 0.05f : 0.12f;
    if (g_st.vault_context_clip == 1u && dz_p0 > 0.80f && g_st.vault_from_roof_lip_f == 0u) {
        // v5.36 ([A-25]): Wall-hang pull-up rises vertically FIRST to clear the wall face, then tops out onto lip!
        xy_ease = u * u * u;
        z_ease = 1.0f - (1.0f - u) * (1.0f - u);
        hop_amp = 0.10f;
    } else if (dz_p0 > 0.25f && g_st.vault_from_roof_lip_f == 0u) {
        // v6.16 (Pass 95C-6): Smoothstep vertical rise finishing by u=0.69 (zero Frame-1 +14.19 m/s rocket pop off feet
        // while still clearing vertical crate front faces above lip height by u=0.50!).
        xy_ease = 0.65f * u + 0.35f * u * u;
        const float zt = (u * 1.45f < 1.0f) ? (u * 1.45f) : 1.0f;
        z_ease = zt * zt * (3.0f - 2.0f * zt);
        hop_amp = std::min(0.22f, 0.10f + 0.10f * dz_p0);
    }
    const float hop_z = (u < 1.0f) ? (hop_amp * 4.0f * u * (1.0f - u)) : 0.0f;
    const float px = g_st.vault_phase0_start.x + (g_st.vault_phase0_lip.x - g_st.vault_phase0_start.x) * xy_ease;
    const float py = g_st.vault_phase0_start.y + (g_st.vault_phase0_lip.y - g_st.vault_phase0_start.y) * xy_ease;
    const float pz = g_st.vault_phase0_start.z + dz_p0 * z_ease + hop_z;
    ApplyVaultWideMoverPose(human_ptr, g_st.vault_direct_fx, g_st.vault_direct_fy, px, py, pz);

    if (g_st.vault_phase0_ticks >= max_t) {
        g_st.vault_phase0_glide_active = 0u;
        const bool seamless_mantle_handoff = (g_st.vault_context_clip == 1u && style == 1u);
        if (seamless_mantle_handoff) {
            // v5.36 ([A-25]): Hand off #149 seamlessly into Stage-2 Over without rewinding or double-playing!
            g_st.vault_tr_over_alias = ALIAS_VAULT_MANTLE_149;
            g_st.vault_tr_over_tick = g_st.tick_counter;
        } else {
            if (g_st.vault_context_clip == 1u && dz_p0 > 0.80f) {
                // Style 2 (SlideOver #151) / Style 3 (SkipOver #150) transitions cleanly over the lip in Stage-2!
                g_st.vault_context_clip = 0u;
            }
            if (g_st.vault_wide_rate_active != 0u) {
                if (g_st.pPlayerActionComp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
                    g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
                    g_st.roll_rate_active == 0 && g_st.crouch_on == 0) {
                    SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
                }
                g_st.vault_wide_rate_active = 0u;
            }
        }
        SetVaultMoverTrajectoryProgress(human_ptr, 1.0f);  // Unlock Stage-2 Over right ON the obstacle lip!
    } else {
        SetVaultMoverTrajectoryProgress(human_ptr, 0.0f);  // Keep HumanVault::Update in Phase 0 until lip reached
    }
}

// v5.36 ([A-25]): Direct Wall-Hang -> HumanVault Upward Mantle-Up @ AssassinTaskHang (+0x16FF12B, 0 new hooks).
// Reads exact hand-grip ledge midpoint 0.5*([hh+0x9B0]+[hh+0x9C0]) from HumanHang*, verifies CanPullUp or
// CanVaultFromHang so overhanging ceilings stay safe, and transitions directly into HumanVault State 7 with
// upward Phase-0 #149 Mantle-Up lifting Ezio smoothly OVER the lip (retires broken HumanHang 0x0106D2C5 swap!).
extern "C" int __cdecl TryDirectWallHangVaultHelper(uint32_t task_esi, uint32_t ihang_edi, uint32_t can_pullup_eax) {
    if (g_cfg.enabled == 0 || g_st.vault_enable == 0 || g_st.on_hang_free_f != 0 ||
        g_st.on_vault_f != 0 || task_esi == 0u || ihang_edi == 0u) {
        return 0;
    }
    if (g_base != 0u && !IsSafeReadablePtr(task_esi, 0x18u)) return 0;
    const uint32_t task_owner = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(task_esi) + 0x10u);
    if (task_owner == 0u || (g_base != 0u && !IsSafeReadablePtr(task_owner, 0x18u))) return 0;
    if (g_base != 0u && g_st.pEntity != 0u) {
        const uint32_t ent_ptr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(task_owner) + 0x0Cu);
        if (ent_ptr != g_st.pEntity) return 0;
    }
    const uint32_t human_ptr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(task_owner) + 0x10u);
    if (!ValidatePlayerHumanPtr(human_ptr)) return 0;

    bool can_go = ((can_pullup_eax & 0xFFu) != 0u);
    if (!can_go && g_base != 0u && IsSafeReadablePtr(ihang_edi, 4u)) {
        const uint32_t vt = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ihang_edi));
        if (vt != 0u && IsSafeReadablePtr(vt, 0x50u)) {
            using FnCanVaultFromHang = uint8_t(__fastcall*)(void* ihang_ecx, void* edx);
            auto fn_cv = reinterpret_cast<FnCanVaultFromHang>(
                *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(vt) + 0x48u));
            if (fn_cv != nullptr && fn_cv(reinterpret_cast<void*>(static_cast<uintptr_t>(ihang_edi)), nullptr) != 0u) {
                can_go = true;
            }
        }
    }
    if (!can_go) return 0;

    if (g_base != 0u && !IsSafeReadablePtr(human_ptr, 0x110u)) return 0;
    const uint8_t slot = *reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(human_ptr) + 0x100u);
    if (slot >= 8u) return 0;
    const uint32_t fsm = human_ptr + 8u + static_cast<uint32_t>(slot) * 0x30u;
    if (g_base != 0u && !IsSafeReadablePtr(fsm, 0x20u)) return 0;
    const uint32_t hh = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(fsm) + 0x14u);
    uint32_t chk_human = 0u;
    alignas(16) Vec4 ent_pos = {0.f, 0.f, 0.f, 1.f};
    if (!ValidatePlayerHumanState(hh, &chk_human, &ent_pos, 0x9E0u)) return 0;

    const Vec4 ledge_l = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(hh) + 0x9B0u);
    const Vec4 ledge_r = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(hh) + 0x9C0u);
    alignas(16) Vec4 lip = {
        0.5f * (ledge_l.x + ledge_r.x),
        0.5f * (ledge_l.y + ledge_r.y),
        0.5f * (ledge_l.z + ledge_r.z),
        1.0f
    };
    if (!std::isfinite(lip.x) || !std::isfinite(lip.y) || !std::isfinite(lip.z)) return 0;
    const float dx = lip.x - ent_pos.x;
    const float dy = lip.y - ent_pos.y;
    const float h_lip = std::sqrt(dx * dx + dy * dy);
    const float dz_lip = lip.z - ent_pos.z;
    if (!std::isfinite(h_lip) || !std::isfinite(dz_lip) || h_lip > 1.50f || dz_lip < 0.35f || dz_lip > 2.50f) {
        return 0;
    }

    float rfx = g_st.player_rotation.x;
    float rfy = g_st.player_rotation.y;
    const float rlen = std::sqrt(rfx * rfx + rfy * rfy);
    if (rlen > 0.1f) { rfx /= rlen; rfy /= rlen; }
    else { rfx = 0.0f; rfy = 1.0f; }

    float fx = rfx, fy = rfy;
    if (h_lip >= 0.12f) {
        const float lfx = dx / h_lip;
        const float lfy = dy / h_lip;
        if (rlen <= 0.1f || (lfx * rfx + lfy * rfy) >= 0.15f) {
            fx = lfx;
            fy = lfy;
        }
    }

    std::memset(g_vault_lip_cand, 0, sizeof(g_vault_lip_cand));
    g_fake_cand_handle[0] = 0u;
    if (g_fake_cand_handle[1] < 0x00008000u) g_fake_cand_handle[1] = 0x00010000u;
    g_fake_cand_handle[2] = 0u;
    g_fake_cand_handle[3] = 0u;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x00u) = lip;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x10u) = Vec4{0.0f, 0.0f, 1.0f, 0.0f};
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x20u) = lip;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x30u) = Vec4{-fx, -fy, 0.0f, 0.0f};
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x50u) = 2u;
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x54u) = 1u;
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x58u) = 2u;
    *reinterpret_cast<uint32_t**>(g_vault_lip_cand + 0x5Cu) = &g_fake_cand_handle[0];

    const int entered = EnterHumanVaultDirectFromGround(human_ptr, g_vault_lip_cand, fx, fy, "hang_wall", h_lip, dz_lip, false);
#ifndef ACR_TESTER_BUILD
    if (entered != 0 && g_cfg.log_actions != 0) {
        LogLine("[HANG_VAULT_DIRECT] lip=(%.2f,%.2f,%.2f) h=%.2fm dz=%+.2fm var=%u p0=%ut -> HumanVault",
                static_cast<double>(lip.x), static_cast<double>(lip.y), static_cast<double>(lip.z),
                static_cast<double>(h_lip), static_cast<double>(dz_lip),
                static_cast<unsigned>(g_st.vault_entry_anim_var),
                static_cast<unsigned>(g_st.vault_phase0_max_ticks));
    }
#endif
    return entered;
}

// v5.53 ([A-27]): Single-owner Ground Block-2 untargeted open-jump selector inside #132 (+0x15DAE66).
// Distinguishes real drop edges (edge_det!=0 && drop_h>=1.10m) from flat ground / shallow sloped roof folds:
//   - Flat ground / shallow slope fold (edge_det==0 || drop_h < 1.10m):
//       * Explicit A-tap / X Freeform / LB Flip -> sets flat_ground_open_jump_f=1 and returns 0 (open_jump_type=0
//         athletic jump — NEVER roof-drop type 1/2 which caused zero-air LT micro-hops!).
//       * Passive Force-Foot / Force-Grab / AutoJump=1 without explicit tap -> returns -1 (kills BOTH sloped-roof
//         micro-hop loops AND unwanted flat-ground B auto-jumps!).
//   - Real drop edge (edge_det!=0):
//       * LT: UP(3)->0, DOWN(1)->-1 if parkour_down_edge_hang_f && drop_h>3.80m else 1, FWD(2)->2.
//       * RT / B Force-Dive (>=0.85m drop) / X Freeform / A-tap / Flip -> 0 (full athletic open leap / open B-dive!).
// Returns: -1 = skip (+0x15DAEFD), 0 = type 0 (+0x15DAEA3), 1 = type 1 (+0x15DAEB3), 2 = type 2 (+0x15DAEB3).
extern "C" int __cdecl SelectGroundOpenJumpTypeHelper(const uint8_t* frame_ebp) {
    g_st.flat_ground_open_jump_f = 0u;
    if (g_cfg.enabled == 0 || frame_ebp == nullptr) return -1;
    const uint8_t edge_det = *reinterpret_cast<const uint8_t*>(frame_ebp - 0x3Cu);
    const float drop_h = *reinterpret_cast<const float*>(frame_ebp - 0x110u);
    const bool finite_drop = std::isfinite(drop_h);
    const bool real_drop_edge = (edge_det != 0u) && finite_drop && (drop_h >= 1.10f);
    const bool fg_drop_edge = (edge_det != 0u) && finite_drop && (drop_h >= 0.85f);
    const bool explicit_flat_cmd = (g_st.manual_jump_pulse_ticks > 0u && g_st.b_grasp_pulse_ticks == 0u) ||
                                   (g_st.freeform_enable != 0u) ||
                                   (g_st.trick_takeoff_ticks > 0u && g_st.trick_used_this_air == 0u &&
                                    IsFlipTrick(g_st.v4_selected_trick));
    const bool fg_active = (g_st.forced_hang_enable != 0u) || (g_st.dive_beam_enable != 0u) ||
                           (g_st.dive_beam_far_enable != 0u);

    // v6.11/v6.16: RT + Vault (RB) NEVER fires a roof-lip vault underfoot; at a roof lip with stick pushed
    // on a FRESH RB tap (>=20t left) it triggers the open jump + air-vault window (while stale 500..700ms missed
    // RB taps stay safely grounded instead of flinging Ezio off unrelated roof edges!).
    if (g_st.vault_enable != 0u && g_st.target_rank_mode == 2u) {
        if (g_st.stick_pushed_f != 0u && g_st.v4_native_vault_armed_ticks >= 20u &&
            edge_det != 0u && finite_drop && drop_h >= 0.55f) {
            const int raw_air_win = (g_cfg.vault_air_timing_ticks > 0) ? g_cfg.vault_air_timing_ticks : 45;
            g_st.v4_air_vault_timing_ticks = static_cast<uint8_t>((raw_air_win > 180) ? 180 : raw_air_win);
            g_st.v4_native_vault_armed_ticks = 0u;
            g_st.vault_enable = 0u;
            return 0;
        }
        return -1;
    }

    if (g_st.lt_edge_mode != 0u) {
        if (!real_drop_edge) {
            if (explicit_flat_cmd) {
                g_st.flat_ground_open_jump_f = 6u;
                return 0;
            }
            return -1;
        }
        if (g_st.lt_edge_mode == 3u) return 0;
        if (g_st.lt_edge_mode == 1u) {
            if (g_st.parkour_down_edge_hang_f != 0u && drop_h > 3.80f) return -1;
            return 1;
        }
        return 2;
    }

    if (g_st.allow_untargeted_edge_leap_f != 0u) {
        if (fg_active) {
            return fg_drop_edge ? 0 : -1;
        }
        if (!real_drop_edge) {
            if (explicit_flat_cmd) {
                g_st.flat_ground_open_jump_f = 6u;
                return 0;
            }
            return -1;
        }
        return 0;
    }
    return -1;
}

// v6.05 (Pass 91): Height-Safe Untargeted Wall-Eject to Ground (#175 Crouch +0x16FED33, #176 Stand +0x170073D).
// When SolveParkourTarget finds no parkour target (-1), decides whether an untargeted leap-to-feet wall eject is allowed:
//   - X Freeform / LB Flip: always allowed (explicit player override).
//   - Force-Grab B / B-Drop / active Roll: always blocked.
//   - Manual A / Force-Foot A / off-wall flick: allowed at ANY camera angle (including looking dead-on at Ezio!)
//     whenever Havok fn_drop confirms safe non-lethal ground within WallEjectMaxGroundDrop (default 4.50m) with no cliff abyss!
extern "C" int __cdecl ShouldAllowOpenWallEjectHelper(const Vec4* eject_dir) {
    if (g_cfg.enabled == 0) return 1;
    const bool flip_active = (g_st.trick_takeoff_ticks > 0 && g_st.trick_used_this_air == 0 &&
                              IsFlipTrick(g_st.v4_selected_trick));
    if (g_st.freeform_enable != 0u || flip_active) {
        return 1;
    }
    if (g_st.forced_hang_enable != 0u || g_st.b_drop_pulse_ticks > 0u || g_st.roll_active != 0u) {
        return 0;
    }
    if (g_st.allow_open_hang_eject_f == 0u && g_st.wall_eject_armed_f == 0u) {
        return 0;
    }
    const float max_drop = g_cfg.wall_eject_max_ground_drop;
    if (!std::isfinite(max_drop) || max_drop <= 0.50f) {
        return 0;
    }

    float dx = 0.0f, dy = 0.0f;
    bool dir_ok = false;
    if (eject_dir != nullptr && (g_base == 0 || IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(eject_dir)), 16u))) {
        const float ex = eject_dir->x;
        const float ey = eject_dir->y;
        const float elsq = ex * ex + ey * ey;
        if (std::isfinite(elsq) && elsq > 1e-4f) {
            const float inv = 1.0f / std::sqrt(elsq);
            dx = ex * inv;
            dy = ey * inv;
            dir_ok = true;
        }
    }
    if (!dir_ok) {
        ComputeUnitAim2D(&dx, &dy);
    }

    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop == nullptr) return 0;
    if (g_base != 0 && !ValidatePlayerHumanPtr(g_st.pPlayerHuman)) return 0;
    void* human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(g_st.pPlayerHuman));

    alignas(16) Vec4 ent_pos = g_st.player_coords;
    if (g_base != 0) {
        if (g_st.pEntity == 0u || !IsSafeReadablePtr(g_st.pEntity, 0x50u)) return 0;
        ent_pos = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(g_st.pEntity) + 0x40u);
    }
    if (!std::isfinite(ent_pos.x) || !std::isfinite(ent_pos.y) || !std::isfinite(ent_pos.z)) return 0;

    auto ProbeEjectGround = [&](float dist_m) -> float {
        alignas(16) const Vec4 start = {ent_pos.x, ent_pos.y, ent_pos.z + 0.50f, 1.0f};
        alignas(16) const Vec4 dir   = {dx, dy, 0.0f, 0.0f};
        const float raw_d = fn_drop(human_void, nullptr, 0, &start, &dir, 14.0f, dist_m, 0.0f);
        if (!std::isfinite(raw_d) || (g_base != 0 && raw_d <= 0.05f)) return 99.0f;
        return raw_d - 0.50f;
    };
    const float d1 = ProbeEjectGround(1.35f);
    const float d2 = ProbeEjectGround(2.25f);
    const bool has_safe_land = (d1 >= 0.30f && d1 <= max_drop) || (d2 >= 0.30f && d2 <= max_drop);
    const bool no_cliff_abyss = (d1 <= max_drop + 1.25f) && (d2 <= max_drop + 1.25f);
    if (has_safe_land && no_cliff_abyss) {
        if (g_cfg.log_actions != 0) {
            LogLine("[WALL_EJECT_GROUND] d1=%.2fm d2=%.2fm max=%.2fm -> allow",
                    static_cast<double>(d1), static_cast<double>(d2), static_cast<double>(max_drop));
        }
        return 1;
    }
    if (g_cfg.log_actions != 0) {
        LogLine("[WALL_EJECT_BLOCK_HIGH] d1=%.2fm d2=%.2fm max=%.2fm",
                static_cast<double>(d1), static_cast<double>(d2), static_cast<double>(max_drop));
    }
    return 0;
}

// v5.34/v5.35 ([A-24]): Height-Aware Edge Roll Controller @ AssassinTaskGround #9 (+0x15DB6F1, 0 new hooks).
// Uses Anvil's exact lip drop_h ([ebp-0x110]) + ProbeVaultDropFromLip cross-check so rolling into a roof lip
// NEVER cuts off abruptly or gets sniped by HumanGround::DoStepOff (+0x15DB7B6):
//   - Tall / sheer drop (>= RollEdgeHangMinDrop, default 2.75m): once at the lip (edge_dist <= 0.85m), verifies
//     HumanGround::CanDropToHang (vt+0x668), cleans up roll playrate/state, and returns 1 -> native Action 0x5B
//     DoDropToHang (+0x15DB97A) for a seamless 180-deg roll-to-lip grab (ungrabbable cliffs return 0 -> safe stop!).
//   - Low / safe drop (0.45m .. < RollEdgeHangMinDrop): arms vault_land_smooth_f = 1u (<= 0.90m) so #169/#170 route
//     touchdown into a smooth roll-to-landing run-out blend (zero stumble / zero vanilla double-roll) and returns 2 ->
//     +0x15DB932 (bypasses Action 0x5A AND CanStepOff->DoStepOff so Ezio physically completes the tucked roll over the lip!).
extern "C" int __cdecl EvaluateRollAtEdgeHelper(const uint8_t* hg_esi, void* hg_edi, const uint8_t* frame_ebp) {
    if (g_cfg.enabled == 0 || g_cfg.roll_edge_hang_min_drop <= 0.05f ||
        g_st.roll_active == 0u || g_st.on_air_f != 0u || g_st.on_vault_f != 0u || g_st.on_hang_f != 0u ||
        hg_esi == nullptr || frame_ebp == nullptr) {
        return 0;
    }
    if (g_base != 0) {
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hg_esi) + 0x394u), 4u)) return 0;
        const uint32_t ah = *reinterpret_cast<const uint32_t*>(hg_esi + 0x394u);
        if (!IsSafeReadablePtr(ah, 0x10u)) return 0;
        if (*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ah) + 0x0Cu) != g_st.pEntity) return 0;
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(frame_ebp) - 0x140u), 0x110u)) return 0;
    }
    const uint8_t edge_det = *reinterpret_cast<const uint8_t*>(frame_ebp - 0x3Cu);
    if (edge_det == 0u) return 0;
    const float drop_h = *reinterpret_cast<const float*>(frame_ebp - 0x110u);
    const float edge_dist = *reinterpret_cast<const float*>(frame_ebp - 0x10Cu);
    if (!std::isfinite(drop_h) || drop_h < 0.45f || !std::isfinite(edge_dist) || edge_dist < 0.0f || edge_dist > 1.15f) {
        return 0;
    }
    const Vec4 player_pos = *reinterpret_cast<const Vec4*>(frame_ebp - 0xB0u);
    const Vec4 edge_norm  = *reinterpret_cast<const Vec4*>(frame_ebp - 0x120u);
    if (!std::isfinite(player_pos.x) || !std::isfinite(player_pos.y) || !std::isfinite(player_pos.z) ||
        !std::isfinite(edge_norm.x) || !std::isfinite(edge_norm.y)) {
        return 0;
    }
    const float nlen = std::sqrt(edge_norm.x * edge_norm.x + edge_norm.y * edge_norm.y);
    if (nlen < 0.5f) return 0;
    const float ux = edge_norm.x / nlen;
    const float uy = edge_norm.y / nlen;

    if (g_st.stick_pushed_f != 0u) {
        float aim_dx = ux, aim_dy = uy;
        ComputeUnitAim2D(&aim_dx, &aim_dy);
        const float dot_edge = aim_dx * ux + aim_dy * uy;
        if (dot_edge < 0.20f) return 0;
    } else if (edge_dist > 0.70f) {
        return 0;
    }

    float eff_drop = drop_h;
    const uint32_t human_ptr = ResolveGroundHumanPtr(frame_ebp);
    FnProbeFloorDrop fn_drop = (human_ptr != 0u) ? ResolveProbeFloorDrop() : nullptr;
    if (fn_drop != nullptr) {
        const float lip_step = (edge_dist < 0.22f) ? 0.22f : edge_dist;
        const Vec4 lip = {player_pos.x + ux * lip_step, player_pos.y + uy * lip_step, player_pos.z, 1.0f};
        const Vec4 fwd = {ux, uy, 0.0f, 0.0f};
        const float far_drop = ProbeVaultDropFromLip(fn_drop, reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr)), lip, fwd, 0.65f);
        if (std::isfinite(far_drop) && far_drop > eff_drop) {
            eff_drop = far_drop;
        }
    }

    if (eff_drop >= g_cfg.roll_edge_hang_min_drop) {
        const uint16_t min_age = (edge_dist <= 0.45f) ? 1u : 3u;
        if (edge_dist <= 0.85f && g_st.roll_age >= min_age) {
            bool can_hang = true;
            if (g_base != 0) {
                can_hang = false;
                if (hg_edi != nullptr && IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hg_edi)), 4u)) {
                    const uint32_t vt = *reinterpret_cast<const uint32_t*>(hg_edi);
                    if (IsSafeReadablePtr(vt + 0x668u, 4u)) {
                        const uint32_t fn_addr = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(vt + 0x668u));
                        if (fn_addr != 0u) {
                            using FnCanDropToHang = uint8_t(__thiscall*)(void*, const void*);
                            can_hang = (reinterpret_cast<FnCanDropToHang>(static_cast<uintptr_t>(fn_addr))(
                                            hg_edi, frame_ebp - 0x140u) != 0u);
                        }
                    }
                }
            }
            if (can_hang) {
                CancelRollNow(g_st.pPlayerActionComp);
                g_st.roll_ledge_seen = 1u;
                g_st.vault_land_smooth_f = 0u;
                if (g_cfg.log_actions != 0) {
                    LogLine("[ROLL_EDGE] drop=%.2fm dist=%.2fm -> 180_grab (DoDropToHang)",
                            static_cast<double>(eff_drop), static_cast<double>(edge_dist));
                }
                return 1;
            }
            return 0;  // Ungrabbable sheer drop: let vanilla Action 0x5A / #137 barrier stop Ezio safely!
        }
        return 2;  // Approaching tall lip (0.85..1.15m or early tick): skip premature Action 0x5A stop
    }

    if (edge_dist <= 0.90f) {
        const bool newly_armed = (g_st.vault_land_smooth_f == 0u);
        g_st.vault_land_smooth_f = 1u;
        if (newly_armed && g_cfg.log_actions != 0) {
            LogLine("[ROLL_EDGE] drop=%.2fm dist=%.2fm -> low_roll_land_blend (smooth)",
                    static_cast<double>(eff_drop), static_cast<double>(edge_dist));
        }
    }
    return 2;  // v5.35: Bypass Action 0x5A + DoStepOff (+0x15DB932) across full low-lip approach (<= 1.15m)
}

// v5.06 / v5.29 (Design 2 + 3-Point RT Dive-to-Vault):
//   - Pre-Block-1 (+0x15DA9BD): LT fires local roof-lip vault immediately; RT DEFERS Point-A so Block 1 & Block 2
//     can find a reachable Point B (0.95..4.50m) for Dive-to-Vault!
//   - Post-Block-2 Fallback (#132 +0x15DAE66): If neither Block 1 nor Block 2 found a reachable Point B,
//     TryDirectRoofLipVaultFallbackHelper falls back cleanly to local Point-A roof-lip vault (with real Phase-0 Entry)!
static int TryDirectRoofLipVaultCore(const uint8_t* hg_esi, const uint8_t* frame_ebp) {
    if (g_cfg.enabled == 0 || g_st.vault_enable == 0 || g_st.on_vault_f != 0 || g_st.on_air_f != 0 ||
        hg_esi == nullptr || frame_ebp == nullptr) {
        return 0;
    }
    if (g_base != 0) {
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hg_esi) + 0x394u), 4u)) return 0;
        const uint32_t ah = *reinterpret_cast<const uint32_t*>(hg_esi + 0x394u);
        if (!IsSafeReadablePtr(ah, 0x10u)) return 0;
        if (*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ah) + 0x0Cu) != g_st.pEntity) return 0;
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(frame_ebp) - 0x120u), 0xF0u)) return 0;
    }
    const uint8_t edge_det = *reinterpret_cast<const uint8_t*>(frame_ebp - 0x3Cu);
    if (edge_det == 0u) return 0;
    const float drop_h = *reinterpret_cast<const float*>(frame_ebp - 0x110u);
    const float edge_dist = *reinterpret_cast<const float*>(frame_ebp - 0x10Cu);
    if (!std::isfinite(drop_h) || drop_h < 0.55f || !std::isfinite(edge_dist) || edge_dist < 0.0f || edge_dist > 1.35f) {
        return 0;
    }
    const Vec4 player_pos = *reinterpret_cast<const Vec4*>(frame_ebp - 0xB0u);
    const Vec4 edge_norm  = *reinterpret_cast<const Vec4*>(frame_ebp - 0x120u);
    if (!std::isfinite(player_pos.x) || !std::isfinite(player_pos.y) || !std::isfinite(player_pos.z) ||
        !std::isfinite(edge_norm.x) || !std::isfinite(edge_norm.y)) {
        return 0;
    }
    const float nlen = std::sqrt(edge_norm.x * edge_norm.x + edge_norm.y * edge_norm.y);
    if (nlen < 0.5f) return 0;
    const float ux = edge_norm.x / nlen;
    const float uy = edge_norm.y / nlen;

    float aim_dx = ux, aim_dy = uy;
    ComputeUnitAim2D(&aim_dx, &aim_dy);
    const float dot_edge = aim_dx * ux + aim_dy * uy;
    if (dot_edge < 0.15f) return 0;

    const float lip_step = (edge_dist < 0.22f) ? 0.22f : edge_dist;
    const Vec4 lip = {player_pos.x + ux * lip_step, player_pos.y + uy * lip_step, player_pos.z, 1.0f};
    const Vec4 fwd = {ux, uy, 0.0f, 0.0f};

    const uint32_t human_ptr = ResolveGroundHumanPtr(frame_ebp);
    if (human_ptr == 0u) return 0;
    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop != nullptr) {
        const float far_drop = ProbeVaultDropFromLip(fn_drop, reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr)), lip, fwd, 0.80f);
        if (!std::isfinite(far_drop) || far_drop < 0.45f) return 0;
    }

    std::memset(g_vault_lip_cand, 0, sizeof(g_vault_lip_cand));
    g_fake_cand_handle[0] = 0u;
    if (g_fake_cand_handle[1] < 0x00008000u) g_fake_cand_handle[1] = 0x00010000u;
    g_fake_cand_handle[2] = 0u;
    g_fake_cand_handle[3] = 0u;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x00u) = lip;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x10u) = {0.0f, 0.0f, 1.0f, 0.0f};
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x20u) = lip;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x30u) = {-ux, -uy, 0.0f, 0.0f};
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x50u) = 2u;
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x54u) = 1u;
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x58u) = 2u;
    *reinterpret_cast<uint32_t**>(g_vault_lip_cand + 0x5Cu) = &g_fake_cand_handle[0];

    return EnterHumanVaultDirectFromGround(human_ptr, g_vault_lip_cand, ux, uy, "roof_lip", edge_dist, -drop_h, true);
}

extern "C" int __cdecl TryDirectRoofLipVaultHelper(const uint8_t* hg_esi, const uint8_t* frame_ebp) {
    if (g_st.target_rank_mode != 1u) {
        return 0;  // v6.11 (Pass 95C+): ONLY LT vault fires roof-lip vault; RT always jumps off lips!
    }
    return TryDirectRoofLipVaultCore(hg_esi, frame_ebp);
}

extern "C" int __cdecl TryDirectRoofLipVaultFallbackHelper(const uint8_t* hg_esi, const uint8_t* frame_ebp) {
    if (g_st.target_rank_mode != 1u) {
        return 0;  // v6.11 (Pass 95C+): ONLY LT vault fires roof-lip vault; RT always jumps off lips!
    }
    const int ret = TryDirectRoofLipVaultCore(hg_esi, frame_ebp);
    if (ret != 0 && g_base != 0 && hg_esi != nullptr &&
        IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hg_esi) + 0x394u), 4u)) {
        const uint32_t ah = *reinterpret_cast<const uint32_t*>(hg_esi + 0x394u);
        if (ah >= 0x10000u && IsBadWritePtr(reinterpret_cast<void*>(static_cast<uintptr_t>(ah) + 0x202Au), 1u) == 0) {
            *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(ah) + 0x202Au) = 0u;
        }
    }
    return ret;
}

// v5.06 (Design 2): Direct Close-Obstacle On-Foot HumanVault Entry from Block 1 (+0x15DAAFB) & Block 2 (+0x15DAE66)!
extern "C" int __cdecl TryDirectGroundCandVaultHelper(const uint8_t* hg_esi, const uint8_t* cand,
                                                      const uint8_t* frame_ebp, int block_id) {
    if (g_cfg.enabled == 0 || g_st.rt_vault_convert_f == 0 || g_st.on_vault_f != 0 || g_st.on_air_f != 0 ||
        hg_esi == nullptr || cand == nullptr) {
        return 0;
    }
    if (g_base != 0) {
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hg_esi) + 0x394u), 4u)) return 0;
        const uint32_t ah = *reinterpret_cast<const uint32_t*>(hg_esi + 0x394u);
        if (!IsSafeReadablePtr(ah, 0x10u)) return 0;
        if (*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ah) + 0x0Cu) != g_st.pEntity) return 0;
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(cand)), 0x60u)) return 0;
    }
    const uint32_t human_ptr = ResolveGroundHumanPtr(frame_ebp);
    if (human_ptr == 0u) return 0;
    const Vec4 cpos = *reinterpret_cast<const Vec4*>(cand + 0x00u);
    const Vec4 cnorm = *reinterpret_cast<const Vec4*>(cand + 0x30u);
    if (!std::isfinite(cpos.x) || !std::isfinite(cpos.y) || !std::isfinite(cpos.z)) return 0;
    const float dx = cpos.x - g_st.player_coords.x;
    const float dy = cpos.y - g_st.player_coords.y;
    const float dz = cpos.z - g_st.player_coords.z;
    const float h = std::sqrt(dx * dx + dy * dy);
    float fx = 0.0f, fy = 1.0f;
    const float nlen = std::sqrt(cnorm.x * cnorm.x + cnorm.y * cnorm.y);
    if (nlen > 0.5f) {
        fx = -cnorm.x / nlen;
        fy = -cnorm.y / nlen;
    } else if (h > 0.05f) {
        fx = dx / h;
        fy = dy / h;
    } else {
        ComputeUnitAim2D(&fx, &fy);
    }
    const char* tag = (block_id == 2) ? "blk2_obs" : "blk1_obs";
    return EnterHumanVaultDirectFromGround(human_ptr, cand, fx, fy, tag, h, dz, false);
}

extern "C" int __cdecl TryDirectBlock2CandVaultHelper(const uint8_t* hg_esi, const uint8_t* frame_ebp) {
    if (frame_ebp == nullptr || g_st.rt_vault_convert_f == 0) return 0;
    const int32_t idx = *reinterpret_cast<const int32_t*>(frame_ebp - 0x18u);
    if (idx < 0 || idx >= 128) return 0;
    const uint32_t arr_base = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x58u);
    if (arr_base == 0u) return 0;
    const uint8_t* cand = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(arr_base) + static_cast<uintptr_t>(idx) * 0x70u);
    return TryDirectGroundCandVaultHelper(hg_esi, cand, frame_ebp, 2);
}

// v5.11: Resolve live player HumanMovement* inside HumanNSO::Idle ([ebp-0x20]) & HumanNSO::Run ([ebp-0x18]).
// Verified in ACRSP.exe (+0x17050F5 Idle & +0x1703C79 Run: both store [ah+0x10]->GetInterface(0) == HumanMovement+0x10C).
static uint32_t ResolveNsoHumanPtr(const uint8_t* frame_ebp, int is_run) {
    if (ValidatePlayerHumanPtr(g_st.pPlayerHuman)) {
        return g_st.pPlayerHuman;
    }
    const uint32_t off = (is_run != 0) ? 0x18u : 0x20u;
    if (frame_ebp != nullptr &&
        (g_base == 0 || IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(frame_ebp) - off), 4u))) {
        const uint32_t iface0 = *reinterpret_cast<const uint32_t*>(frame_ebp - off);
        const uint32_t cand_human = (iface0 > 0x10Cu) ? (iface0 - 0x10Cu) : 0u;
        if (ValidatePlayerHumanPtr(cand_human)) {
            g_st.pPlayerHuman = cand_human;
            return cand_human;
        }
    }
    return 0u;
}

// v5.11: Direct Perch/Beam/Railing/Tightrope Vault Helper (Design 2 parity with TryDirectRoofLipVaultHelper).
// Fires directly from HumanNSO::Idle (+0x170637E) & HumanNSO::Run (+0x17046FE) when RB is armed on a perch over a drop
// (>= 0.45m ahead, thin perch at 0.80m -> is_roof_lip=true; wide parapet at 1.35m -> is_roof_lip=false), entering
// HumanVault (State 7) with ZERO forced jump arc. Returns 0 when a higher obstacle sits ahead so SolveParkourTarget
// can vault that close obstacle (<= 1.55m) via TryDirectNsoCandVaultHelper.
extern "C" int __cdecl TryDirectNsoPerchVaultHelper(const uint8_t* nso_esi, const uint8_t* frame_ebp, int is_run) {
    if (g_cfg.enabled == 0 || g_st.vault_enable == 0 || g_st.target_rank_mode != 1u || g_st.on_vault_f != 0 ||
        g_st.on_air_f != 0 || nso_esi == nullptr || frame_ebp == nullptr) {
        return 0;
    }
    // Preserve v4.76 neutral-stick air-RB touchdown perch safety (never auto-vault off a beam when stick is neutral!)
    if (g_st.v4_air_vault_touchdown_f != 0u && g_st.stick_pushed_f == 0u) {
        return 0;
    }
    if (g_base != 0) {
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(nso_esi) + 0xF4u), 4u)) return 0;
        const uint32_t ah = *reinterpret_cast<const uint32_t*>(nso_esi + 0xF4u);
        if (!IsSafeReadablePtr(ah, 0x10u)) return 0;
        if (*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ah) + 0x0Cu) != g_st.pEntity) return 0;
    }
    const uint32_t human_ptr = ResolveNsoHumanPtr(frame_ebp, is_run);
    if (human_ptr == 0u) return 0;

    Vec4 start_pos = g_st.player_coords;
    if (g_base != 0u && IsSafeReadablePtr(human_ptr, 0x110u)) {
        const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
        const uint32_t ent = (p108 != 0u && IsSafeReadablePtr(p108, 0x10u))
                                 ? *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(p108) + 0x04u) : 0u;
        if (ent != 0u && IsSafeReadablePtr(ent, 0x50u)) {
            const Vec4 ep = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(ent) + 0x40u);
            if (std::isfinite(ep.x) && std::isfinite(ep.y) && std::isfinite(ep.z)) {
                start_pos = ep;
            }
        }
    }
    if (!std::isfinite(start_pos.x) || !std::isfinite(start_pos.y) || !std::isfinite(start_pos.z)) return 0;

    float ux = 0.0f, uy = 1.0f;
    ComputeUnitAim2D(&ux, &uy);
    const Vec4 lip = {start_pos.x + ux * 0.20f, start_pos.y + uy * 0.20f, start_pos.z, 1.0f};
    const Vec4 fwd = {ux, uy, 0.0f, 0.0f};

    float far_drop = 1.50f;
    bool is_thin_perch_lip = true;
    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop != nullptr) {
        const float drop_080 = ProbeVaultDropFromLip(fn_drop, reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr)), lip, fwd, 0.80f);
        if (!std::isfinite(drop_080) || drop_080 < -0.25f) {
            return 0;  // Higher obstacle/wall directly ahead -> let SolveParkourTarget vault that close obstacle!
        }
        if (drop_080 >= 0.45f) {
            far_drop = drop_080;
            is_thin_perch_lip = true;
        } else {
            // Wide stone parapet (0.60..1.10m thick): verify drop at 1.35m and unobstructed chest clearance
            const float drop_135 = ProbeVaultDropFromLip(fn_drop, reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr)), lip, fwd, 1.35f);
            if (!std::isfinite(drop_135) || drop_135 < 0.45f) {
                return 0;
            }
            FnProbeForwardClear fn_clear = ResolveProbeForwardClear();
            if (fn_clear != nullptr) {
                const Vec4 head_pos = {lip.x, lip.y, lip.z + 0.55f, 1.0f};
                const Vec4 head_end = {lip.x + ux * 1.15f, lip.y + uy * 1.15f, lip.z + 0.55f, 1.0f};
                const Vec4 up_v = {0.0f, 0.0f, 1.0f, 0.0f};
                if (fn_clear(reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr)), nullptr, &head_pos, &head_end, &up_v, 0) == 0u) {
                    return 0;
                }
            }
            far_drop = drop_135;
            is_thin_perch_lip = false;
        }
    }

    std::memset(g_vault_lip_cand, 0, sizeof(g_vault_lip_cand));
    g_fake_cand_handle[0] = 0u;
    if (g_fake_cand_handle[1] < 0x00008000u) g_fake_cand_handle[1] = 0x00010000u;
    g_fake_cand_handle[2] = 0u;
    g_fake_cand_handle[3] = 0u;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x00u) = lip;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x10u) = {0.0f, 0.0f, 1.0f, 0.0f};
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x20u) = lip;
    *reinterpret_cast<Vec4*>(g_vault_lip_cand + 0x30u) = {-ux, -uy, 0.0f, 0.0f};
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x50u) = 2u;
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x54u) = 1u;
    *reinterpret_cast<uint32_t*>(g_vault_lip_cand + 0x58u) = 2u;
    *reinterpret_cast<uint32_t**>(g_vault_lip_cand + 0x5Cu) = &g_fake_cand_handle[0];

    return EnterHumanVaultDirectFromGround(human_ptr, g_vault_lip_cand, ux, uy,
                                           is_thin_perch_lip ? "nso_perch" : "nso_parapet",
                                           0.20f, -far_drop, is_thin_perch_lip);
}

// v5.11: Direct Close-Obstacle (<= 1.55m) HumanVault Entry from HumanNSO::Run (#146) & HumanNSO::Idle (#147).
extern "C" int __cdecl TryDirectNsoCandVaultHelper(const uint8_t* nso_esi, const uint8_t* frame_ebp,
                                                   int32_t win_idx, int is_run) {
    if (g_cfg.enabled == 0 || g_st.rt_vault_convert_f == 0 || g_st.on_vault_f != 0 || g_st.on_air_f != 0 ||
        nso_esi == nullptr || frame_ebp == nullptr || win_idx < 0 || win_idx >= 128) {
        return 0;
    }
    if (g_base != 0) {
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(nso_esi) + 0xF4u), 4u)) return 0;
        const uint32_t ah = *reinterpret_cast<const uint32_t*>(nso_esi + 0xF4u);
        if (!IsSafeReadablePtr(ah, 0x10u)) return 0;
        if (*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ah) + 0x0Cu) != g_st.pEntity) return 0;
    }
    const uint32_t arr_off = (is_run != 0) ? 0x58u : 0x30u;
    if (g_base != 0 && !IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(frame_ebp) - arr_off), 4u)) return 0;
    const uint32_t arr_base = *reinterpret_cast<const uint32_t*>(frame_ebp - arr_off);
    if (arr_base == 0u) return 0;
    const uint8_t* cand = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(arr_base) + static_cast<uintptr_t>(win_idx) * 0x70u);
    if (g_base != 0 && !IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(cand)), 0x60u)) return 0;
    const uint32_t human_ptr = ResolveNsoHumanPtr(frame_ebp, is_run);
    if (human_ptr == 0u) return 0;

    const Vec4 cpos = *reinterpret_cast<const Vec4*>(cand + 0x00u);
    const Vec4 cnorm = *reinterpret_cast<const Vec4*>(cand + 0x30u);
    if (!std::isfinite(cpos.x) || !std::isfinite(cpos.y) || !std::isfinite(cpos.z)) return 0;
    const float dx = cpos.x - g_st.player_coords.x;
    const float dy = cpos.y - g_st.player_coords.y;
    const float dz = cpos.z - g_st.player_coords.z;
    const float h = std::sqrt(dx * dx + dy * dy);
    float fx = 0.0f, fy = 1.0f;
    const float nlen = std::sqrt(cnorm.x * cnorm.x + cnorm.y * cnorm.y);
    if (nlen > 0.5f) {
        fx = -cnorm.x / nlen;
        fy = -cnorm.y / nlen;
    } else if (h > 0.05f) {
        fx = dx / h;
        fy = dy / h;
    } else {
        ComputeUnitAim2D(&fx, &fy);
    }
    return EnterHumanVaultDirectFromGround(human_ptr, cand, fx, fy,
                                           (is_run != 0) ? "nso_run_obs" : "nso_idle_obs", h, dz, false);
}

// v5.11: Single-owner HumanNSO Jump & Direct-Vault Controller @ #10 (+0x170637E Idle) & #11 (+0x17046FE Run).
// Runs unconditionally AFTER Anvil's edge-only & >80-deg tightrope guards and BEFORE beam-walk/step-off/target-solve:
//   - Returns 1: Direct Perch Vault fired -> clean SEH exit (+0x1706DAE Idle / +0x1704A7A Run).
//   - Returns 2: Explicit jump command (A tap / X Freeform / LB Flip) -> unlocked search_mode & open_jump_type anywhere
//                on perch/beam/tightrope (edge OR middle, even >80-deg sideways!), cleared [ebp-0x13]=0, skips beam-walk
//                / step-off / connected-rail directly to +0x17064DA (Idle) / +0x1704864 (Run).
//   - Returns 0: Normal continuation (preserves at-edge LT/RT camera-band modes, mid-rope A/B target search with
//                open_jump_type=7, and passive AutoJump=0 beam-walk / rooftop step-off untouched).
extern "C" int __cdecl PrepareNsoJumpOrDirectVaultHelper(const uint8_t* nso_esi, uint8_t* frame_ebp, int is_run) {
    if (g_cfg.enabled == 0 || nso_esi == nullptr || frame_ebp == nullptr) return 0;
    if (g_base != 0) {
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(nso_esi) + 0xF4u), 4u)) return 0;
        const uint32_t ah = *reinterpret_cast<const uint32_t*>(nso_esi + 0xF4u);
        if (!IsSafeReadablePtr(ah, 0x10u)) return 0;
        if (*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ah) + 0x0Cu) != g_st.pEntity) return 0;
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(frame_ebp) - 0x24u), 0x24u)) return 0;
    }

    int32_t* p_search_mode = reinterpret_cast<int32_t*>(frame_ebp - ((is_run != 0) ? 0x20u : 0x18u));
    int32_t* p_open_type   = reinterpret_cast<int32_t*>(frame_ebp - 0x1Cu);

    // 1) Vault on NSO: ONLY LT fires local perch-lip vault; RT ALWAYS scans/jumps off the perch (#175/#176 fallback)!
    if (g_st.vault_enable != 0 && g_st.on_vault_f == 0 && g_st.on_air_f == 0) {
        if (g_st.target_rank_mode == 1u) {
            if (TryDirectNsoPerchVaultHelper(nso_esi, frame_ebp, is_run) != 0) {
                return 1;
            }
            if (g_st.v4_air_vault_touchdown_f == 0u || g_st.stick_pushed_f != 0u) {
                *p_search_mode = 0;
                *p_open_type = 7;  // Allow close <= 1.55m obstacle solve; never blind open-jump from LT+RB!
            }
            return 0;
        }
        if (g_st.target_rank_mode == 2u) {
            // RT NSO: preserve neutral-stick air-RB touchdown perch safety; otherwise scan ahead for Point B
            // and allow aimed forward open jump off the perch when stick is pushed (never auto-vault current perch!).
            if (g_st.v4_air_vault_touchdown_f != 0u && g_st.stick_pushed_f == 0u) {
                return 0;
            }
            *p_search_mode = 0;
            *p_open_type = (g_st.stick_pushed_f != 0u) ? 0 : 7;
            *reinterpret_cast<uint8_t*>(frame_ebp - 0x13u) = 0u;
            return 2;
        }
        return 0;  // Roam (0u): never fires local perch-lip vault!
    }

    if (g_st.target_rank_mode == 0u || g_st.v4_vanilla_target_f != 0u) return 0;

    auto ApplyBandModes = [&]() {
        if (g_st.lt_edge_mode == 1u) {
            *p_search_mode = 1;
            *p_open_type = 1;
        } else if (g_st.lt_edge_mode == 2u) {
            *p_search_mode = 0;
            *p_open_type = 2;
        } else {
            *p_search_mode = 0;
            *p_open_type = 0;
        }
    };

    // 2) Explicit jump commands (A tap / X Freeform / LB Flip) work ANYWHERE on perches, beams & tightropes!
    const bool explicit_nso_jump =
        (g_st.manual_jump_pulse_ticks > 0u && g_st.b_grasp_pulse_ticks == 0u) ||
        (g_st.freeform_enable != 0u && g_st.stick_parkour_pushed_f != 0u) ||
        (g_st.trick_takeoff_ticks > 0u && g_st.trick_used_this_air == 0u && g_st.roll_active == 0u);
    if (explicit_nso_jump) {
        ApplyBandModes();
        *reinterpret_cast<uint8_t*>(frame_ebp - 0x13u) = 0u;
        return 2;
    }

    // 3) At-edge LT/RT camera-band & open-leap modes (single-owner: keep open_type=7 on passive LT+stick!)
    const bool at_edge = (*reinterpret_cast<const uint8_t*>(frame_ebp - 0x14u) != 0u) &&
                         (*reinterpret_cast<const uint8_t*>(frame_ebp - 0x11u) == 0u);
    if (at_edge && (g_st.lt_edge_mode != 0u || g_st.nso_open_edge_leap_f != 0u)) {
        if (g_st.nso_open_edge_leap_f != 0u) {
            ApplyBandModes();
        } else {
            *p_search_mode = (g_st.lt_edge_mode == 1u) ? 1 : 0;
        }
        return 0;
    }

    // 4) Perched Idle (is_run==0) stride-off when NOT on a continuous walkable wall-top/fence ([ebp-0x11]==0),
    //    OR pushing sharply off-axis (>63 deg sideways/back, stick_fwd_dot < 0.45) off a walkable beam/wall-top,
    //    OR mid-beam Force-Foot/Force-Grab: unlock full target search (search_mode=1 on LT DOWN for close
    //    high-to-low drops, else 0) while keeping open_jump_type=7 so perched posts/beams immediately leap off
    //    at any angle onto real targets without forcing blind self-hops along continuous wall tops / fences!
    const bool has_walkable_rail = (*reinterpret_cast<const uint8_t*>(frame_ebp - 0x11u) != 0u);
    const bool off_rail_aim = (g_st.stick_fwd_dot < 0.45f);
    if (((is_run == 0 && !has_walkable_rail) || (has_walkable_rail && off_rail_aim) ||
         g_st.forced_step_enable != 0u || g_st.forced_hang_enable != 0u) &&
        g_st.stick_parkour_pushed_f != 0u && g_st.block_passive_nso_jump_f == 0u) {
        const bool lt_down_sm1 = (g_st.lt_edge_mode == 1u) ||
                                 (g_st.target_rank_mode == 1u && g_st.live_cam_band == CAM_BAND_DOWN && g_st.forced_hang_enable == 0u);
        *p_search_mode = lt_down_sm1 ? 1 : 0;
    }
    return 0;
}

// v5.69 (Pass A): Single-owner guard at HumanNSO::Idle (#170 +0x17068FF) & HumanNSO::Run (#171 +0x1704C01)
// stopping synthesized passive LT/RT Auto-Flow (Legs=1 with NO explicit A press/hold) from entering
// IHumanNSO::StartJumpImpulsion (0x5288EF5C -> rail snap-around + 0ms/16ms 0x28A3A8E2/E3 crouch stutter
// + 0x516D52E7 pogo hop in place) whenever SolveParkourTarget has no jump target.
// Falls cleanly through to smooth rail walk/run (+0x170693B / +0x1704C49); preserves ROAM & explicit A 100%!
extern "C" int __cdecl ShouldBlockNsoJumpImpulsionHelper(const uint8_t* nso_esi) {
    if (g_cfg.enabled == 0 || nso_esi == nullptr) return 0;
    if (g_base != 0) {
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(nso_esi) + 0xF4u), 4u)) return 0;
        const uint32_t ah = *reinterpret_cast<const uint32_t*>(nso_esi + 0xF4u);
        if (!IsSafeReadablePtr(ah, 0x10u)) return 0;
        if (*reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(ah) + 0x0Cu) != g_st.pEntity) return 0;
    }
    if (g_st.target_rank_mode == 0u || g_st.v4_vanilla_target_f != 0u) return 0;
    // v5.95 (Pass 81): Only explicit A tap/press (not Force-Foot A hold or Force-Grab B tap!) may enter
    // IHumanNSO::StartJumpImpulsion (0x5288EF5C crouch-lock + rail snap-around) so holding A or tapping B on
    // a beam/rail keeps smooth movement flowing until a real jump target locks!
    const bool explicit_a_jump =
        (g_st.manual_jump_pulse_ticks > 0u && g_st.b_grasp_pulse_ticks == 0u) ||
        (g_st.a_press_jump_f != 0u);
    return explicit_a_jump ? 0 : 1;
}

// v4.55 / v5.10 / v5.36 ([A-25]): Mid-Vault Far-Side 180-deg Hang validator with binary-refined exact far lip!
// Pinpoints the real physical drop-off edge (+/-1cm) so DoVaultToHang's FindHangLedgeAt (+0x157F740) locks cleanly!
extern "C" int __cdecl CheckHoldVault180OkHelper(uint32_t hv_esi, int check_clearance) {
    if (g_cfg.enabled == 0 || g_st.force_outer_hang_180_f == 0) return 0;
    uint32_t human_ptr = 0u;
    alignas(16) Vec4 ent_pos = {0.f, 0.f, 0.f, 1.f};
    if (!ValidatePlayerHumanState(hv_esi, &human_ptr, &ent_pos, 0x8C0u)) return 0;
    FnProbeForwardClear fn_clear = ResolveProbeForwardClear();
    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop == nullptr) return 0;

    alignas(16) Vec4 lip = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(hv_esi) + 0x870u);
    if (std::fabs(lip.x) + std::fabs(lip.y) + std::fabs(lip.z) < 1e-3f) {
        lip = (g_st.vault_direct_valid_f != 0u) ? g_st.vault_direct_lip : ent_pos;
    }
    const bool is_thin = IsHumanVaultThinFence(hv_esi);
    const bool is_roof_lip = (g_st.vault_from_roof_lip_f != 0u);
    float fx = 0.0f, fy = 1.0f;
    ExtractVaultForward2D(hv_esi, &fx, &fy);
    alignas(16) Vec4 fwd = {fx, fy, 0.0f, 0.0f};
    void* human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr));

    constexpr float kHang180MinDrop = 1.05f;
    if (check_clearance != 0 && fn_clear != nullptr) {
        if (fn_clear(human_void, nullptr, &ent_pos, &lip, &fwd, 0) == 0u) {
            g_st.vault_inner_ledge_f = 0;
            g_st.vault_wide_blocked_f = 1;
            return 0;
        }
    }

    float far_dist = 0.0f;
    bool drop_ok = false;

    // v5.98 (Pass 84): Tall roof-lip drop probe (14.0m max depth instead of 6.0m — fixes live v5.97 L0321 where a
    // -7.00m roof lip missed the 6.0m probe -> returned 0.0 - 1.60 = -1.60 < 1.05m and falsely skipped 180 hang!).
    auto ProbeHangDrop = [&](float dist_m) -> float {
        alignas(16) const Vec4 elev_lip = {lip.x, lip.y, lip.z + kVaultElevProbeUp, 1.0f};
        const float elev_d = fn_drop(human_void, nullptr, 0, &elev_lip, &fwd, 14.0f + kVaultElevProbeUp, dist_m, 0.0f);
        if (g_base != 0 && std::isfinite(elev_d) && elev_d <= 0.05f) {
            return 14.0f;  // Open sheer drop > 14m below roof lip -> valid deep hang!
        }
        return elev_d - kVaultElevProbeUp;
    };

    if (is_thin || is_roof_lip) {
        float found_drop = ProbeHangDrop(0.35f);
        if (is_roof_lip && (!std::isfinite(found_drop) || found_drop < kHang180MinDrop)) {
            found_drop = ProbeHangDrop(0.75f);  // Outer parapet rim offset
        }
        drop_ok = (std::isfinite(found_drop) && found_drop >= kHang180MinDrop);
        far_dist = 0.0f;
    } else {
        float wide_dist = g_cfg.vault_wide_ledge_pass_dist;
        if (wide_dist < 0.35f) wide_dist = 0.35f;
        if (wide_dist > 1.80f) wide_dist = 1.80f;
        const float max_scan = std::max(1.55f, wide_dist + 0.30f);
        float prev_solid = 0.0f;
        float first_drop = -1.0f;
        for (float d = 0.30f; d <= max_scan + 0.01f; d += 0.25f) {
            const float dd = ProbeHangDrop(d);
            if (std::isfinite(dd) && dd >= kHang180MinDrop) {
                first_drop = d;
                break;
            }
            prev_solid = d;
        }
        if (first_drop < 0.0f && prev_solid < max_scan - 0.01f) {
            const float dd = ProbeHangDrop(max_scan);
            if (std::isfinite(dd) && dd >= kHang180MinDrop) {
                first_drop = max_scan;
            }
        }
        if (first_drop > 0.0f) {
            float lo = prev_solid;
            float hi = first_drop;
            for (int it = 0; it < 5; ++it) {
                const float mid = 0.5f * (lo + hi);
                const float dm = ProbeHangDrop(mid);
                if (std::isfinite(dm) && dm >= kHang180MinDrop) hi = mid;
                else lo = mid;
            }
            far_dist = (lo > 0.05f) ? lo : 0.0f;
            drop_ok = true;
        }
    }

    if (!drop_ok) {
        g_st.vault_inner_ledge_f = 0;
        g_st.vault_180_far_dist = 0.0f;
        if (check_clearance != 0) g_st.vault_wide_blocked_f = 1;
        return 0;
    }

    g_st.vault_180_far_dist = far_dist;
    if (!is_thin || is_roof_lip) {
        g_st.vault_inner_ledge_f = 1;
    } else {
        g_st.vault_inner_ledge_f = 0;
    }
    return 1;
}

// v5.10 / v5.36 ([A-25]): Single-owner HumanVault -> Native 180-deg Vault-to-Hang (+0x0681590) gate @ #164 (+0x0669945)!
// Handles explicit B 180-deg hang and Zone-3 (51-75% stick release) far-side 180 hang (Zone-1 entry_hang retired!).
// Lets Stage-2 Over cross 75% (apex hand-plant) and resets custom playrate to 1.00x before handing off -> zero snappy cut!
extern "C" int __cdecl ShouldEnterVaultToHangNowHelper(uint32_t hv_esi) {
    if (g_cfg.enabled == 0 || hv_esi == 0u) return 0;
    uint32_t human_ptr = 0u;
    if (!ValidatePlayerHumanState(hv_esi, &human_ptr, nullptr, 0x8C0u)) return 0;
    if (g_st.force_outer_hang_180_f == 0u) return 0;

    // Wait while Phase-0 approach glide is still carrying Ezio to the lip
    if (g_st.vault_over_started_f == 0u) return -1;

    const uint8_t style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                              ? g_st.vault_entry_anim_var : 1u;
    const uint8_t hang_over_t = static_cast<uint8_t>((GetVaultStage2OverMaxTicks(style) * 3u + 3u) / 4u);
    if (g_st.vault_over_ticks < hang_over_t) {
        return -1;  // Let hands plant & swing through 75% apex before smoothly rotating into 180 hang!
    }

    if (CheckHoldVault180OkHelper(hv_esi, 0) != 0) {
        if (g_st.vault_wide_finish_phase != 0u) {
            RestoreVaultWideSurfacePose(human_ptr);
        }
        ResetVaultWideFinishState(g_st.pPlayerActionComp);
        if (g_st.pPlayerActionComp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
            g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
            g_st.roll_rate_active == 0 && g_st.crouch_on == 0) {
            SafeSetLayerPlayRate(g_st.pPlayerActionComp, 1.0f);
        }
#ifndef ACR_TESTER_BUILD
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_TO_HANG_EXEC] side=far180 thin=%d lip=%u far=%.2fm over_t=%u/%u -> +0x681590",
                    IsHumanVaultThinFence(hv_esi) ? 1 : 0,
                    static_cast<unsigned>(g_st.vault_from_roof_lip_f),
                    static_cast<double>(g_st.vault_180_far_dist),
                    static_cast<unsigned>(g_st.vault_over_ticks),
                    static_cast<unsigned>(hang_over_t));
        }
#endif
        return 1;
    }

    // No hang room (< 1.05m drop) -> clear latch cleanly and finish full vault follow-through
    g_st.vault_hang_180_latch_f = 0u;
    g_st.force_outer_hang_180_f = 0u;
    g_st.vault_inner_ledge_f = 0u;
    g_st.vault_180_far_dist = 0.0f;
    if (g_st.vault_release_zone == 3u) {
        g_st.vault_release_zone = 4u;
    }
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_TO_HANG_SKIP] side=far180 no hang drop (<1.05m) -> finish_vault");
    }
#endif
    return -1;
}

// v4.55 / v5.10 / v5.36 ([A-25]): Wide-Ledge/Roof-Lip 180-deg Hang Endpoint Synthesizer @ +0x067D604 (#165)
// Writes exact binary-refined far_pos, outward far_norm, AND initializes sd+0x154 = 0.0f (clean wall depth + blend weights)!
extern "C" int __cdecl PopulateWideLedgeFencePassoverHelper(Vec4* far_pos_eax, Vec4* far_norm_edx, uint32_t human_vault_esi) {
    if (g_cfg.enabled == 0 || far_pos_eax == nullptr || far_norm_edx == nullptr || human_vault_esi == 0) {
        return 0;
    }
    const bool native_far_valid = (std::fabs(far_pos_eax->x) + std::fabs(far_pos_eax->y) + std::fabs(far_pos_eax->z) > 1e-3f);
    if (g_st.vault_inner_ledge_f == 0u) {
        // Keep ACR's native thin-fence far_pos when valid; only synthesize if uninitialized (0,0,0) during 180 hang!
        if (g_st.force_outer_hang_180_f == 0u || native_far_valid) {
            return 0;
        }
    }
    if (g_base != 0) {
        if (!ValidatePlayerHumanState(human_vault_esi, nullptr, nullptr, 0x8C0u)) return 0;
    }
    const Vec4* lip_ptr = reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(human_vault_esi) + 0x870u);
    Vec4 lip = *lip_ptr;
    if (std::fabs(lip.x) + std::fabs(lip.y) + std::fabs(lip.z) < 1e-3f) {
        lip = (g_st.vault_direct_valid_f != 0u) ? g_st.vault_direct_lip : g_st.player_coords;
    }
    float fx = 0.0f, fy = 1.0f;
    ExtractVaultForward2D(human_vault_esi, &fx, &fy);
    const bool is_thin = IsHumanVaultThinFence(human_vault_esi);
    float dist = 0.0f;
    if (g_st.vault_from_roof_lip_f != 0u || is_thin) {
        dist = 0.0f;  // Roof lip & thin rails are ALREADY at the outer hang edge!
    } else if (g_st.vault_180_far_dist > 0.01f) {
        dist = g_st.vault_180_far_dist;
    } else {
        dist = g_cfg.vault_wide_ledge_pass_dist;
        if (dist < 0.35f) dist = 0.35f;
        if (dist > 1.80f) dist = 1.80f;
    }

    far_pos_eax->x = lip.x + fx * dist;
    far_pos_eax->y = lip.y + fy * dist;
    far_pos_eax->z = lip.z;
    far_pos_eax->w = 1.0f;

    far_norm_edx->x = fx;
    far_norm_edx->y = fy;
    far_norm_edx->z = 0.0f;
    far_norm_edx->w = 0.0f;

    uint8_t* raw_pos = reinterpret_cast<uint8_t*>(far_pos_eax);
    *reinterpret_cast<float*>(raw_pos + 0x20u) = -1.0f;
    *reinterpret_cast<float*>(raw_pos + 0x24u) = 0.0f;
    *(raw_pos + 0x2Cu) = 0u;
    if (g_base != 0u) {
        // sd+0x154 (raw_pos + 0x34u): BlendTree weight & wall offset (1-w)*0.30m -> 0.0f gives exact 0.20m wall hang!
        *reinterpret_cast<float*>(raw_pos + 0x34u) = 0.0f;
    }

    g_st.vault_inner_ledge_f = 0;
    g_st.vault_180_far_dist = 0.0f;
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_WIDE_180_LIP] side=far180 lip=(%.2f,%.2f,%.2f) norm=(%.2f,%.2f) dist=%.2fm -> far=(%.2f,%.2f,%.2f)",
                static_cast<double>(lip.x), static_cast<double>(lip.y), static_cast<double>(lip.z),
                static_cast<double>(fx), static_cast<double>(fy), static_cast<double>(dist),
                static_cast<double>(far_pos_eax->x), static_cast<double>(far_pos_eax->y), static_cast<double>(far_pos_eax->z));
    }
    return 1;
}

// v4.62: Action 8 ParkourWorldQuery & SolveParkourTarget Camera/Stick Direction Steering @ +0x16FEF9B (#173)
// Native Action 8 locks [ebp-0xD0] and [ebp-0xE0] to Ezio's obstacle-facing vector; steer BOTH to live Stick / Camera!
extern "C" void __cdecl SteerVaultExitQueryDirHelper(uint32_t edi_iface, uint8_t* frame_ebp) {
    if (edi_iface < 0x20u || frame_ebp == nullptr || g_cfg.enabled == 0) return;
    if (g_st.force_outer_hang_180_f != 0) return;
    const uint32_t hv_esi = edi_iface - 0x14u;
    if (!ValidatePlayerHumanState(hv_esi, nullptr, nullptr, 0x8C0u)) return;

    float obs_fx = 0.0f, obs_fy = 1.0f;
    ExtractVaultForward2D(hv_esi, &obs_fx, &obs_fy);

    float lx = 0.0f, ly = 0.0f, llen = 0.0f;
    if (g_st.stick_parkour_pushed_f != 0) {
        lx = g_st.direction_input.x;
        ly = g_st.direction_input.y;
        llen = std::sqrt(lx * lx + ly * ly);
    }
    if (llen <= 1e-4f) {
        lx = g_st.cam_forward.x;
        ly = g_st.cam_forward.y;
        llen = std::sqrt(lx * lx + ly * ly);
    }
    if (llen <= 1e-4f) return;
    lx /= llen;
    ly /= llen;

    const float min_dot = (g_st.vault_jump_interrupt_f != 0) ? -0.70f : -0.35f;
    if (lx * obs_fx + ly * obs_fy < min_dot) return;

    float* dir_d0 = reinterpret_cast<float*>(frame_ebp - 0xD0);
    float* dir_e0 = reinterpret_cast<float*>(frame_ebp - 0xE0);
    dir_d0[0] = lx; dir_d0[1] = ly; dir_d0[2] = 0.0f; dir_d0[3] = 0.0f;
    dir_e0[0] = lx; dir_e0[1] = ly; dir_e0[2] = 0.0f; dir_e0[3] = 0.0f;
}

// v5.08 (Pure Design 2): Release vault_to_fall (+0x0683980, #167) cleanly into native gravity fall (+0x0681610)
// once Stage-2 Over / Stage-3 finishes (zero legacy 4t/6t VAULT_EXIT_ARC race defer!).
extern "C" int __cdecl ShouldDeferVaultToFallHelper(uint32_t hv_esi) {
    if (g_cfg.enabled == 0 || hv_esi == 0u) return 0;
    uint32_t human_ptr = 0u;
    if (!ValidatePlayerHumanState(hv_esi, &human_ptr, nullptr, 0x20u)) return 0;
    g_st.vault_to_fall_f = 1;
    g_st.vault_land_smooth_f = 1u;
    // Phase 6 (Natural-Fall-Pending after clearing a high roof lip) -> release into native gravity fall immediately
    // with ZERO grab-gate lock so manual B grab works reliably!
    if (g_st.vault_wide_finish_phase == 6u) {
        RestoreVaultWideSurfacePose(human_ptr);
        ResetVaultWideFinishState(g_st.pPlayerActionComp);
        g_st.vault_entry_anim_var = 0u;
        g_st.vault_mirror_locked_f = 0u;
        g_st.vault_grab_gate_ticks = 0u;
        return 0;
    }
    // v5.10: While latched 180-deg Vault-to-Hang is waiting for Phase-0 / Stage-2 halfway+ to fire +0x0681590,
    // defer CanVaultToFall so HumanVault never dumps Ezio into freefall before +0x0681590 runs!
    if (g_st.vault_hang_180_latch_f != 0u && g_st.force_outer_hang_180_f != 0u) {
        const uint8_t h_style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                    ? g_st.vault_entry_anim_var : 1u;
        const uint8_t half_over = static_cast<uint8_t>(GetVaultStage2OverMaxTicks(h_style) / 2u);
        if (g_st.vault_over_started_f == 0u || g_st.vault_over_ticks < half_over) {
            return 1;
        }
    }
    if (g_st.force_outer_hang_180_f == 0 && g_st.vault_anim_hold_ticks > 0u) {
        return 1;  // Honor Stage-2 hand-planted follow-through
    }
    if (g_st.force_outer_hang_180_f == 0 && g_st.vault_wide_blocked_f == 0 &&
        g_st.vault_rt_carry_f != 0u && g_st.vault_jump_interrupt_f != 0u &&
        g_st.vault_wide_finish_phase == 0u && (g_st.tick_counter - g_st.vault_wide_last_tick <= 3u)) {
        return 1;  // v5.48: Let Action 8 (+0x16FEFDD) solve RT carry target/grab before CanVaultToFall dumps to native_fall!
    }
    if (g_st.force_outer_hang_180_f == 0 && g_st.vault_wide_blocked_f == 0 &&
        g_st.vault_wide_finish_phase != 0u &&
        g_st.vault_jump_interrupt_f == 0u && g_st.vault_ji_breakout_fired_f == 0u) {
        return 1;  // Keep Stage-3 / Double-Kong alive until it reaches Phase 5/6
    }
    g_st.vault_grab_gate_ticks = 0u;
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_FALL_EXIT] wide_blk=%u hold=%u wide_ph=%u hang180=%u -> native_fall",
                static_cast<unsigned>(g_st.vault_wide_blocked_f),
                static_cast<unsigned>(g_st.vault_anim_hold_ticks),
                static_cast<unsigned>(g_st.vault_wide_finish_phase),
                static_cast<unsigned>(g_st.force_outer_hang_180_f));
    }
#endif
    return 0;
}

// v4.91: HumanVault Stage-2 (+0x0679D20 @ +0x067A0D1) sets [mover+0x4F8]+0x0C |= 0x01 WITHOUT bit 2 (auto-stop),
// so PhysMover::Tick (+0x019F3B9 -> Trajectory::Update +0x042E0C0 -> +0x03B42C8 SetMoverMat) runs AFTER
// HumanVault::Update (+0x0683939) every frame and overwrites [mover+0x180] back to the Stage-2 entry lip!
// Clearing bits 0..2 (~0x07, matching engine auto-finish +0x042E27A) stops Trajectory::Update from overwriting our pose.
static void ClearMoverActiveTrajectory(void* mover) {
    if (mover == nullptr) return;
    const uint32_t m_addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mover));
    if (!IsSafeReadablePtr(m_addr, 0x500u)) return;
    const uint32_t traj = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(mover) + 0x4F8u);
    if (traj >= 0x10000u && IsBadWritePtr(reinterpret_cast<void*>(static_cast<uintptr_t>(traj) + 0x0Cu), 1u) == 0) {
        *reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(traj) + 0x0Cu) &= static_cast<uint8_t>(~0x07u);
    }
}

static void ClearVaultMoverTrajectory(uint32_t human_ptr) {
    if (human_ptr == 0u) return;
    FnGetPhysMover fn_get_mover = g_test_get_phys_mover;
    if (fn_get_mover == nullptr && g_base != 0) fn_get_mover = reinterpret_cast<FnGetPhysMover>(g_base + 0x01BEDA0u);
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
    if (p108 != 0u && fn_get_mover != nullptr) {
        void* mover = fn_get_mover(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
        ClearMoverActiveTrajectory(mover);
    }
}

// v5.06: Verified ACRSP.exe Trajectory::GetProgress (+0x042D7F0) reads bit 3 (0x08) and [traj+0x18] progress,
// NOT bits 0..2! Explicitly invoke native Trajectory::SetProgress (+0x042D820) + clear bits 0..2 so
// HumanVault::Update (+0x0679D8B) sees the exact requested progress (0.0f for Phase-0 glide, 1.0f for Stage-2).
static void SetVaultMoverTrajectoryProgress(uint32_t human_ptr, float progress) {
    if (g_test_set_traj_progress != nullptr) {
        g_test_set_traj_progress(human_ptr, progress);
        return;
    }
    if (human_ptr == 0u || g_base == 0u) return;
    FnGetPhysMover fn_get_mover = g_test_get_phys_mover;
    if (fn_get_mover == nullptr) fn_get_mover = reinterpret_cast<FnGetPhysMover>(g_base + 0x01BEDA0u);
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
    if (p108 == 0u || !IsSafeReadablePtr(p108, 0x10u) || fn_get_mover == nullptr) return;
    void* mover = fn_get_mover(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
    if (mover == nullptr) return;
    ClearMoverActiveTrajectory(mover);
    const uint32_t m_addr = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mover));
    if (!IsSafeReadablePtr(m_addr, 0x500u)) return;
    const uint32_t traj = *reinterpret_cast<const uint32_t*>(reinterpret_cast<const uint8_t*>(mover) + 0x4F8u);
    if (traj >= 0x10000u && IsSafeReadablePtr(traj, 0x20u)) {
        using FnTrajSetProgress = void(__fastcall*)(void* traj_ecx, void* edx, float p);
        auto fn_set_p = reinterpret_cast<FnTrajSetProgress>(g_base + 0x042D820u);
        fn_set_p(reinterpret_cast<void*>(static_cast<uintptr_t>(traj)), nullptr, progress);
    }
}

// v4.86/v4.91: Shared mover pose helper for Vault-to-Feet (Phase 2) and Timed Double-Kong Retrigger (Phase 3 Entry #2 / Phase 4 Touch #2)
static void ApplyVaultWideMoverPose(uint32_t human_ptr, float fx, float fy, float px, float py, float pz) {
    FnGetPhysMover fn_get_mover = g_test_get_phys_mover;
    FnSetMoverMat fn_set_mat = g_test_set_mover_mat;
    FnFlushMover fn_flush = g_test_flush_mover;
    if (fn_get_mover == nullptr && g_base != 0) fn_get_mover = reinterpret_cast<FnGetPhysMover>(g_base + 0x01BEDA0u);
    if (fn_set_mat == nullptr && g_base != 0) fn_set_mat = reinterpret_cast<FnSetMoverMat>(g_base + 0x019C040u);
    if (fn_flush == nullptr && g_base != 0) fn_flush = reinterpret_cast<FnFlushMover>(g_base + 0x019C0C0u);
    const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
    if (p108 != 0u && fn_get_mover && fn_set_mat && fn_flush) {
        void* mover = fn_get_mover(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
        if (mover != nullptr) {
            ClearMoverActiveTrajectory(mover);
            alignas(16) Vec4 mat[4];
            mat[0] = {  fy, -fx, 0.0f, 0.0f };
            mat[1] = {  fx,  fy, 0.0f, 0.0f };
            mat[2] = { 0.0f, 0.0f, 1.0f, 0.0f };
            mat[3] = {  px,  py,  pz,  1.0f };
            fn_set_mat(mover, nullptr, mat);
            fn_flush(mover, nullptr, 0);
        }
    }
}

// v5.01 ([A-10]) / v6.17 (Pass 96C): Single-owner carry progress curve shared across VAULT_WIDE_FEET glide & clean-mount restore.
// Blending 45% linear + 55% ease-out delivers an explosive front-loaded push-off burst with a smooth decelerating touchdown!
static inline float EvalVaultWideCarryFrac(uint8_t ph, float u) {
    if (u < 0.0f) u = 0.0f;
    if (u > 1.0f) u = 1.0f;
    if (ph == 3u || ph == 4u) return u;
    const float ease_out = 1.0f - (1.0f - u) * (1.0f - u);
    return 0.45f * u + 0.55f * ease_out;
}

static inline float GetVaultWidePhase2DoneU(uint8_t is_flat_top, uint8_t /*style*/) {
    // v5.83 (Pass 70C): Only lip_fall (into freefall) releases early at 0.72f; ALL ground mounts
    // (Kong, Dash, AND 360) finish cleanly to 0.96f so #218 completes its landing pose (ZERO stand-pose stall!).
    return (is_flat_top == 3u) ? 0.72f : 0.96f;
}

// v5.75 (S3): Single-owner Stage-3 vertical drop curve shared between StepVaultWideFeetPhase2 &
// RestoreVaultWideSurfacePose — eliminates both the `is_lip_fall` (`u*u` vs `u_cl*u_cl`) vertical snap
// and the steep `0.20..1.00` quadratic `floor_drop` Z-slam (-48 m/s Havok impact bounce)!
static inline float EvalVaultWideDropZFrac(uint8_t is_flat_top, float u_cl, float carry_frac) {
    if (is_flat_top == 2u) {
        const float zu = (u_cl <= 0.12f) ? 0.0f : ((u_cl - 0.12f) / 0.88f);
        return 0.55f * zu + 0.45f * zu * zu;
    }
    if (is_flat_top >= 3u) {
        return u_cl * u_cl;
    }
    return carry_frac;
}

// v4.98 ([B-03]): Root-fixed Kong #107/#6610 in build_vault9.py (feet flush +0.10m, zero -0.95m sink!),
// retiring the old Phase-1 +0.88m synthetic mover Z-lift band-aid so all 3 vault styles ride pure surface_z.
static void RestoreVaultWideSurfacePose(uint32_t human_ptr) {
    if (human_ptr == 0u) return;
    const uint8_t ph = g_st.vault_wide_finish_phase;
    if (ph != 2u && ph != 4u && ph != 5u && ph != 6u) return;
    if (std::fabs(g_st.vault_wide_start_pos.x) + std::fabs(g_st.vault_wide_start_pos.y) +
        std::fabs(g_st.vault_wide_start_pos.z) < 1e-3f) return;
    const float u = g_st.vault_wide_max_u;
    const float done_u = GetVaultWidePhase2DoneU(g_st.vault_wide_is_flat_top, g_st.vault_wide_style);
    const float u_eff = (ph == 4u) ? u : ((done_u > 0.10f) ? std::min(1.0f, u / done_u) : u);
    const float frac = EvalVaultWideCarryFrac(ph, u_eff);
    const float z_frac = EvalVaultWideDropZFrac(g_st.vault_wide_is_flat_top, u_eff, frac);
    const float fx = g_st.vault_wide_fx;
    const float fy = g_st.vault_wide_fy;
    const float px = g_st.vault_wide_start_pos.x + fx * (g_st.vault_wide_carry_dist * frac);
    const float py = g_st.vault_wide_start_pos.y + fy * (g_st.vault_wide_carry_dist * frac);
    const float pz = g_st.vault_wide_start_pos.z + g_st.vault_wide_slope_dz * z_frac;
    ApplyVaultWideMoverPose(human_ptr, fx, fy, px, py, pz);
}

static inline float GetVaultFloorDropMaxM(uint8_t style) {
    // v6.13 (Pass 95C-3): Style-aware Stage-3 floor_drop cap:
    //   - Kong (0.300s @ 1.25x = 240ms): <= 1.45m (prevents 14t -2.0m slam while keeping normal crates smooth!)
    //   - Dash (0.433s) & 360 (0.567s):  <= 1.85m (prevents 1.36m LT vaults from dumping into freefall pose!)
    return (style == 1u) ? 1.45f : 1.85f;
}

static inline float GetVaultWidePhase2Rate(bool is_rt, uint8_t /*style*/ = 0u) {
    // v6.11 (Pass 95C): Unified VaultPlayRate (1.25x default) across ALL vault styles (Kong, Dash, 360)
    // and ALL running types (RT, LT, Roam) — removes the extra 360 1.15x multiplier!
    float r = GetVaultGaitRate(is_rt);
    if (r > 1.85f) r = 1.85f;
    return r;
}

static inline float GetVaultDoubleKongRate(bool is_rt) {
    return GetVaultGaitRate(is_rt);
}

// v6.11 (Pass 95C): Single-owner Flat-Surface Vault-to-Run exit. Skips Stage-3 Exit completely on flat/wide surfaces
// (Hang-to-Vault-to-Flat, Vault-to-Flat, and Double-Kong-to-Flat) and hands off straight into upright running!
static int FinishVaultFlatToRun(uint32_t action_comp, const Vec4& pos, uint8_t style, const char* tag) {
    if (g_st.vault_wide_rate_active != 0u) {
        if (action_comp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
            g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
            g_st.roll_rate_active == 0 && g_st.crouch_on == 0) {
            SafeSetLayerPlayRate(action_comp, 1.0f);
        }
        g_st.vault_wide_rate_active = 0u;
    }
    const uint8_t s = (style >= 1u && style <= 3u) ? style : 1u;
    g_st.vault_wide_start_pos = pos;
    g_st.vault_wide_carry_dist = 0.0f;
    g_st.vault_wide_slope_dz = 0.0f;
    g_st.vault_wide_max_u = 1.0f;
    g_st.vault_wide_last_tick = g_st.tick_counter;
    g_st.vault_wide_exit_ticks = 0u;
    g_st.vault_wide_finish_phase = 5u;
    g_st.vault_entry_anim_var = 0u;
    g_st.vault_mirror_locked_f = 0u;
    g_st.vault_crouch_shuffle_handoff_ticks = 16u;
    g_st.vault_crouch_shuffle_style = s;
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_FLAT_RUN] %s style=%u pos=(%.2f,%.2f,%.2f) -> upright_run",
                tag, static_cast<unsigned>(s),
                static_cast<double>(pos.x), static_cast<double>(pos.y), static_cast<double>(pos.z));
    }
#else
    (void)tag;
#endif
    return 2;
}

// v4.90 Pass 2 / v5.01 ([A-10]): Anti-rubber-band monotonic progress for Phase 2 (VAULT_WIDE_FEET) & Phase 3/4 (Double-Kong).
// Rejects stale previous-clip timers on ticks 1..2 AND multi-item Item-0 truncated durations (Style-2 #220+#221 = 0.167s vs 0.367s!),
// enforces strict monotonic u >= vault_wide_max_u, and caps single-frame jumps so mover pose can NEVER snap backward or teleport!
static float ComputeVaultWideMonotonicU(uint32_t action_comp, float base_dur, float rate, float max_tot_d) {
    const float cur_t = (action_comp != 0u) ? SafeGetCurrentTime(action_comp) : -1.0f;
    const float tot_d = (action_comp != 0u) ? SafeGetTotalDuration(action_comp) : -1.0f;
    const float exp_ticks = (rate > 0.05f) ? ((base_dur / rate) * 60.0f) : 12.0f;
    const float tick_u = (exp_ticks > 1.0f) ? (static_cast<float>(g_st.vault_wide_exit_ticks) / exp_ticks) : 1.0f;

    float raw_u = tick_u;
    const bool multi_item_short = (base_dur >= 0.30f && tot_d > 0.05f && tot_d < base_dur * 0.72f);
    if (!multi_item_short && tot_d > 0.05f && tot_d < max_tot_d && cur_t >= 0.0f && cur_t <= (tot_d + 0.05f)) {
        const float ch_u = cur_t / tot_d;
        // v6.14 (Pass 95C-4): Also reject stuck same-alias end-of-clip timer (prev_u < 0.40 while ch_u >= 0.92)
        // so Kong -> Double-Kong can never jump from u=0.11 straight to 1.00 on tick 3-4 while preserving real advancing clips!
        const bool stale_early =
            ((g_st.vault_wide_exit_ticks <= 2u && g_st.vault_wide_max_u < 0.25f) &&
             (ch_u > 0.70f || (std::fabs(tot_d - base_dur) > 0.12f && ch_u > 0.45f))) ||
            (g_st.vault_wide_max_u < 0.40f && ch_u >= 0.92f);
        if (!stale_early) {
            const float eff_dur = (base_dur > 0.05f && tot_d > base_dur * 1.35f) ? (base_dur * 1.35f) : tot_d;
            raw_u = cur_t / eff_dur;
        }
    }
    if (raw_u < 0.0f) raw_u = 0.0f;
    if (raw_u > 1.0f) raw_u = 1.0f;

    const float prev_u = g_st.vault_wide_max_u;
    float u = raw_u;
    if (u < prev_u) u = prev_u;
    if (prev_u <= 1e-4f) {
        if (u > 0.65f) u = 0.65f;
    } else {
        const float max_step = (exp_ticks > 1.0f) ? std::max(0.50f, 3.0f / exp_ticks) : 0.50f;
        if (u > prev_u + max_step) u = prev_u + max_step;
    }
    if (u > 1.0f) u = 1.0f;
    g_st.vault_wide_max_u = u;
    return u;
}

// v6.11 (Pass 95C): Complete Double-Kong 2nd #148 loop -> if drop (>0.65m), play Kong 2nd half (#6610) at 1.25x;
// otherwise (flat <=0.65m or wall ahead), skip Stage-3 completely and flow straight back into upright running!
// Returns +0x068392A route code: 1 = Stage-3 active (#6610 drop), 2 = clean ground mount (Phase 5), 3 = natural fall (Phase 6).
static int FinishDoubleKongToExit(uint32_t human_ptr, uint32_t action_comp, const Vec4& end_pos) {
    const uint8_t style = 1u;
    g_st.vault_mirror_f = 0u;
    const bool exit_rt = (g_st.vault_wide_retrigger_rt != 0u || g_st.vault_wide_rt != 0u);
    const float fx = g_st.vault_wide_fx;
    const float fy = g_st.vault_wide_fy;
    const uint8_t done_ticks = g_st.vault_wide_exit_ticks;

    ApplyVaultWideMoverPose(human_ptr, fx, fy, end_pos.x, end_pos.y, end_pos.z);

    alignas(16) Vec4 fwd = {fx, fy, 0.0f, 0.0f};
    void* human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr));
    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();

    float drop_near = 0.0f, drop_mid = 0.0f, drop_land = 0.0f;
    if (fn_drop != nullptr) {
        drop_near = ProbeVaultDropFromLip(fn_drop, human_void, end_pos, fwd, 0.65f);
        if (!std::isfinite(drop_near) || drop_near < -0.85f) {
            g_st.vault_wide_style = style;
            g_st.vault_wide_is_flat_top = 0u;
            g_st.vault_wide_retrigger_done = 1u;
            g_st.vault_wide_retrigger_armed = 0u;
            g_st.vault_chain_pending_ticks = 0u;
            return FinishVaultFlatToRun(action_comp, end_pos, style, "double_kong_wall");
        }
        drop_mid = ProbeVaultDropFromLip(fn_drop, human_void, end_pos, fwd, 1.05f);
        drop_land = ProbeVaultDropFromLip(fn_drop, human_void, end_pos, fwd, exit_rt ? 1.25f : 1.05f);
    }

    if (!std::isfinite(drop_mid) || drop_mid < -0.85f || drop_mid <= 0.65f) {
        g_st.vault_wide_style = style;
        g_st.vault_wide_rt = exit_rt ? 1u : 0u;
        g_st.vault_wide_is_flat_top = 0u;
        g_st.vault_wide_retrigger_done = 1u;
        g_st.vault_wide_retrigger_armed = 0u;
        g_st.vault_chain_pending_ticks = 0u;
#ifndef ACR_TESTER_BUILD
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_DOUBLE_KONG] loop_done style=1 mode=%s ticks=%u pos=(%.2f,%.2f,%.2f) drop=%.2fm -> flat_run",
                    exit_rt ? "RT" : "LT", static_cast<unsigned>(done_ticks),
                    static_cast<double>(end_pos.x), static_cast<double>(end_pos.y), static_cast<double>(end_pos.z),
                    static_cast<double>(std::isfinite(drop_mid) ? drop_mid : 0.0f));
        }
#else
        (void)done_ticks;
#endif
        return FinishVaultFlatToRun(action_comp, end_pos, style, "double_kong_flat");
    }

    // Drop detected (>0.65m) -> Kong 2nd half (#6610) off the obstacle exit!
    // v6.13 (Pass 95C-3): Style-aware floor_drop ceiling (Kong 1.45m, Dash/360 1.85m).
    const float max_floor_drop = GetVaultFloorDropMaxM(style);
    float floor_d = drop_land;
    float floor_dist = exit_rt ? 1.25f : 1.05f;
    if ((!std::isfinite(floor_d) || floor_d > max_floor_drop) && fn_drop != nullptr) {
        const float d165 = ProbeVaultDropFromLip(fn_drop, human_void, end_pos, fwd, 1.65f);
        if (std::isfinite(d165) && d165 >= -0.85f && d165 <= max_floor_drop) {
            floor_d = d165;
            floor_dist = 1.45f;
        }
    }
    uint8_t mode_kind = 3u;
    float target_from_lip = exit_rt ? 1.35f : 0.85f;
    float target_z = end_pos.z - 0.25f;
    if (std::isfinite(floor_d) && floor_d >= -0.85f && floor_d <= max_floor_drop) {
        mode_kind = 2u;  // floor_drop -> walk/run seamlessly
        target_from_lip = floor_dist;
        target_z = end_pos.z - floor_d;
    }

    g_st.vault_wide_style = style;
    g_st.vault_wide_rt = exit_rt ? 1u : 0u;
    g_st.vault_wide_is_flat_top = mode_kind;
    g_st.vault_wide_retrigger_done = 1u;
    g_st.vault_wide_retrigger_armed = 0u;
    g_st.vault_wide_lip = end_pos;
    g_st.vault_wide_target_from_lip = target_from_lip;
    g_st.vault_wide_target_z = target_z;
    g_st.vault_wide_fx = fx;
    g_st.vault_wide_fy = fy;
    g_st.vault_entry_anim_var = style;
    g_st.vault_entry_anim_tick = g_st.tick_counter;
    g_st.vault_chain_pending_ticks = 0u;
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_DOUBLE_KONG] loop_done style=1 mode=%s ticks=%u pos=(%.2f,%.2f,%.2f) -> kong_2nd_half(%s)",
                exit_rt ? "RT" : "LT", static_cast<unsigned>(done_ticks),
                static_cast<double>(end_pos.x), static_cast<double>(end_pos.y), static_cast<double>(end_pos.z),
                (mode_kind == 3u) ? "lip_fall" : "floor_drop");
    }
#else
    (void)done_ticks;
#endif
    if (StartUnifiedStage3Finish(human_ptr, action_comp, end_pos) != 0) {
        return 1;
    }
    g_st.vault_wide_finish_phase = (mode_kind == 3u) ? 6u : 5u;
    g_st.vault_crouch_shuffle_handoff_ticks = (mode_kind == 2u) ? 16u : 0u;
    g_st.vault_crouch_shuffle_style = (mode_kind == 2u) ? style : 0u;
    return (mode_kind == 3u) ? 3 : 2;
}

// v6.11 (Pass 95C): Launch Phase 4 (Double-Kong loop: Kong 1st half #148, 0x01B70FA9 @ 1.25x with +0.14m hop arc)
// directly from Touch #1 across the obstacle (ZERO dead Entry #2 detour!).
static int StartDoubleKongTouch2(uint32_t human_ptr, uint32_t action_comp, const Vec4& from_pos) {
    const uint8_t style = 1u;
    g_st.vault_mirror_f = 0u;

    FnFindActionForTest fn_find = ResolveFindActionFn();
    FnSubmitAction fn_submit = g_test_submit_action;
    FnResetWeights fn_reset_w = g_test_reset_weights;
    FnSetWeight fn_set_w = g_test_set_weight;
    if (fn_submit == nullptr && g_base != 0) fn_submit = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
    if (fn_reset_w == nullptr && g_base != 0) fn_reset_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
    if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);

    if (action_comp == 0u || fn_submit == nullptr || !EnsureActionCompReadyOrEvict(action_comp)) {
        return FinishDoubleKongToExit(human_ptr, action_comp, from_pos);
    }
    void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
    const uint32_t over_alias = GetVaultOverAlias(style, false);  // #148 Kong 1st half (0x01B70FA9)
    void* act_ptr = (fn_find != nullptr) ? SafeFindAction(action_comp, over_alias, fn_find)
                                         : reinterpret_cast<void*>(1);
    if (act_ptr == nullptr) {
#ifndef ACR_TESTER_BUILD
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_DOUBLE_KONG] kong_loop_miss alias=0x%08X -> exit", over_alias);
        }
#endif
        return FinishDoubleKongToExit(human_ptr, action_comp, from_pos);
    }
    if (fn_find != nullptr) {
        ApplyHostAutoBlendFlag(act_ptr, false);
    }

    const float fx = g_st.vault_wide_fx;
    const float fy = g_st.vault_wide_fy;
    float already_fwd = (from_pos.x - g_st.vault_wide_lip.x) * fx + (from_pos.y - g_st.vault_wide_lip.y) * fy;
    if (already_fwd < 0.0f) already_fwd = 0.0f;
    float carry4 = (g_st.vault_wide_far_edge_dist > 0.50f)
                       ? (g_st.vault_wide_far_edge_dist - already_fwd - 0.12f)
                       : ((g_st.vault_wide_retrigger_rt != 0u) ? 1.45f : 1.15f);
    if (carry4 < 0.55f) carry4 = 0.55f;
    if (carry4 > 2.20f) carry4 = 2.20f;

    float slope_dz = g_st.vault_wide_target_z - from_pos.z;
    if (!std::isfinite(slope_dz)) slope_dz = 0.0f;
    if (std::fabs(slope_dz) < 0.05f) slope_dz = 0.0f;
    if (slope_dz < -0.35f) slope_dz = -0.35f;
    if (slope_dz > 0.35f) slope_dz = 0.35f;

    const float rate = GetVaultDoubleKongRate(g_st.vault_wide_retrigger_rt != 0u);
    int max_t = static_cast<int>((GetVaultOverDurSec(style) / rate) * 60.0f + 6.5f);
    if (max_t < 10) max_t = 10;
    if (max_t > 32) max_t = 32;

    g_st.vault_wide_style = style;
    g_st.vault_wide_start_pos = from_pos;
    g_st.vault_wide_carry_dist = carry4;
    g_st.vault_wide_max_u = 0.0f;
    g_st.vault_wide_hop_h = 0.14f;
    g_st.vault_wide_slope_dz = slope_dz;
    g_st.vault_wide_exit_ticks = 0u;
    g_st.vault_wide_exit_max_ticks = static_cast<uint8_t>(max_t);
    g_st.vault_wide_last_tick = g_st.tick_counter;
    g_st.vault_wide_finish_phase = 4u;
    g_st.vault_crouch_shuffle_handoff_ticks = 0u;
    g_st.vault_crouch_shuffle_style = 0u;
    ClearVaultMoverTrajectory(human_ptr);
    ApplyVaultWideMoverPose(human_ptr, fx, fy, from_pos.x, from_pos.y, from_pos.z);

    const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
    // v6.17 (Pass 96A): Submit with flags=1 (verified ACRSP +0x04D2BB9 `test bl, 1` same-action restart WITH
    // native AutoBlend=ON at +0x04D3025..3E!) so Kong #1 -> Kong #2 genuinely cross-fades instead of flags=2
    // (which skipped PlayAction as a no-op and relied on a 0-frame SafeSetCurrentTime(0.0f) pose teleport!).
    fn_submit(comp_ptr, nullptr, over_alias, 1, 0, ch_mask);
    if (EnsureActionCompReadyOrEvict(action_comp)) {
        if (fn_reset_w != nullptr) fn_reset_w(comp_ptr, nullptr, 0);
        if (fn_set_w != nullptr) fn_set_w(comp_ptr, nullptr, 0, 1.0f, 0);
        const float start_dk_rate = ComputeVaultDynamicTempoRate(rate, 0.0f, false);
        if (std::fabs(rate - 1.0f) > 0.005f && SafeSetLayerPlayRate(action_comp, start_dk_rate)) {
            g_st.vault_wide_rate_active = 1u;
        }
    }
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_DOUBLE_KONG] kong_loop_start alias=0x%08X mode=%s rate=%.2fx carry=%.2fm hop=+0.14m max=%ut",
                over_alias, g_st.vault_wide_retrigger_rt ? "RT" : "LT",
                static_cast<double>(rate), static_cast<double>(carry4), static_cast<unsigned>(max_t));
    }
#endif
    return 1;
}

// v6.11 (Pass 95C): Per-frame stepper for Phase 4 (Double-Kong 2nd #148 loop) inside HumanVault.
static int StepDoubleKongPhase34(uint32_t human_ptr, uint32_t action_comp) {
    if (g_st.vault_wide_finish_phase != 4u) return 0;
    if (g_st.tick_counter != 0u && g_st.vault_wide_last_tick == g_st.tick_counter) {
        return 1;
    }
    g_st.vault_wide_last_tick = g_st.tick_counter;

    if (g_st.vault_wide_exit_ticks < 255u) ++g_st.vault_wide_exit_ticks;
    const float rate = GetVaultDoubleKongRate(g_st.vault_wide_retrigger_rt != 0u);
    const float base_dur = GetVaultOverDurSec(1u);
    const float u = ComputeVaultWideMonotonicU(action_comp, base_dur, rate, 1.2f);
    if (action_comp != 0u && std::fabs(rate - 1.0f) > 0.005f) {
        const float dyn_dk_rate = ComputeVaultDynamicTempoRate(rate, u, false);
        if (g_st.vault_wide_rate_active == 0u || std::fabs(dyn_dk_rate - g_st.last_applied_play_rate) > 0.015f) {
            if (SafeSetLayerPlayRate(action_comp, dyn_dk_rate)) {
                g_st.vault_wide_rate_active = 1u;
            }
        }
    }

    const float fx = g_st.vault_wide_fx;
    const float fy = g_st.vault_wide_fy;
    const float fwd_off = g_st.vault_wide_carry_dist * u;
    const float hop_z = 4.0f * u * (1.0f - u) * g_st.vault_wide_hop_h;
    const float px = g_st.vault_wide_start_pos.x + fx * fwd_off;
    const float py = g_st.vault_wide_start_pos.y + fy * fwd_off;
    const float pz = g_st.vault_wide_start_pos.z + g_st.vault_wide_slope_dz * u + hop_z;
    ApplyVaultWideMoverPose(human_ptr, fx, fy, px, py, pz);

    const bool finished = (u >= 0.90f) || (g_st.vault_wide_exit_ticks >= g_st.vault_wide_exit_max_ticks);
    if (!finished) {
        return 1;
    }

    const Vec4 end_pos = {
        px,
        py,
        g_st.vault_wide_start_pos.z + g_st.vault_wide_slope_dz * u,
        1.0f
    };
    return FinishDoubleKongToExit(human_ptr, action_comp, end_pos);
}

// v4.85/v4.90/v6.11: Shared Stage-3 Vault-Drop Exit Phase-2 per-frame stepper (called EVERY frame from +0x0683939).
// Returns 1 while Phase 2 is still running; returns 0 once finished (-> clean mount or natural fall).
static int StepVaultWideFeetPhase2(uint32_t human_ptr, uint32_t action_comp, const Vec4& /*ent_pos*/) {
    const uint8_t style = (g_st.vault_wide_style >= 1u && g_st.vault_wide_style <= 3u) ? g_st.vault_wide_style : 1u;
    if (g_st.tick_counter != 0u && g_st.vault_wide_last_tick == g_st.tick_counter && g_st.vault_wide_exit_ticks > 0u) {
        return (g_st.vault_wide_finish_phase != 0u && g_st.vault_wide_finish_phase != 5u) ? 1 : 0;
    }
    g_st.vault_wide_last_tick = g_st.tick_counter;

    if (g_st.vault_wide_exit_ticks < 255u) ++g_st.vault_wide_exit_ticks;
    const float flow_rate = GetVaultWidePhase2Rate(g_st.vault_wide_rt != 0u, style);
    const float u = ComputeVaultWideMonotonicU(action_comp, GetVaultExitDurSec(style), flow_rate, 2.0f);
    if (action_comp != 0u && std::fabs(flow_rate - 1.0f) > 0.005f) {
        const float dyn_exit_rate = ComputeVaultDynamicTempoRate(flow_rate, u, true);
        if (g_st.vault_wide_rate_active == 0u || std::fabs(dyn_exit_rate - g_st.last_applied_play_rate) > 0.015f) {
            if (SafeSetLayerPlayRate(action_comp, dyn_exit_rate)) {
                g_st.vault_wide_rate_active = 1u;
            }
        }
    }

    const bool is_lip_fall = (g_st.vault_wide_is_flat_top == 3u);
    const float done_u = GetVaultWidePhase2DoneU(g_st.vault_wide_is_flat_top, style);
    const float u_cl = (done_u > 0.10f) ? std::min(1.0f, u / done_u) : u;

    // v5.75 (S3): Share single-owner EvalVaultWideDropZFrac across StepVaultWideFeetPhase2 & RestoreVaultWideSurfacePose
    // so both floor_drop and lip_fall land cleanly with 0.000m vertical snap and zero -48 m/s Havok impact bounce!
    const float s = EvalVaultWideCarryFrac(2u, u_cl);
    const float z_frac = EvalVaultWideDropZFrac(g_st.vault_wide_is_flat_top, u_cl, s);
    float clear_z = 0.0f;
    if (g_st.vault_wide_is_flat_top == 2u) {
        clear_z = 0.08f * 4.0f * u_cl * (1.0f - u_cl);
    } else if (is_lip_fall) {
        clear_z = 0.06f * 4.0f * u_cl * (1.0f - u_cl);
    } else {
        clear_z = 0.10f * 4.0f * u_cl * (1.0f - u_cl);
    }
    const float fx = g_st.vault_wide_fx;
    const float fy = g_st.vault_wide_fy;
    const float fwd_off = g_st.vault_wide_carry_dist * s;
    const float px = g_st.vault_wide_start_pos.x + fx * fwd_off;
    const float py = g_st.vault_wide_start_pos.y + fy * fwd_off;
    const float pz = g_st.vault_wide_start_pos.z + g_st.vault_wide_slope_dz * z_frac + clear_z;
    ApplyVaultWideMoverPose(human_ptr, fx, fy, px, py, pz);

    const bool finished = (u >= done_u) || (g_st.vault_wide_exit_ticks >= g_st.vault_wide_exit_max_ticks);
    if (!finished) {
        return 1;
    }

    const uint8_t done_ticks = g_st.vault_wide_exit_ticks;
    // v4.92/v4.93/v5.05: Latch phase=5 (HumanGround walk/run) OR phase=6 (Natural Gravity Fall off high roof lip)!
    if (g_st.vault_wide_rate_active != 0u) {
        if (action_comp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
            g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
            g_st.roll_rate_active == 0 && g_st.crouch_on == 0) {
            SafeSetLayerPlayRate(action_comp, 1.0f);
        }
        g_st.vault_wide_rate_active = 0u;
    }
    g_st.vault_wide_finish_phase = is_lip_fall ? 6u : 5u;
    g_st.vault_wide_exit_ticks = 0u;
    g_st.vault_entry_anim_var = 0u;
    g_st.vault_mirror_locked_f = 0u;
    if (is_lip_fall) {
        g_st.vault_grab_gate_ticks = 0u;
        g_st.vault_to_fall_f = 1u;
        g_st.vault_land_smooth_f = 1u;
        g_st.vault_crouch_shuffle_handoff_ticks = 0u;
        g_st.vault_crouch_shuffle_style = 0u;
    } else {
        // v5.83 (Pass 70C): Unify ALL clean ground vault mounts (wide_feet=0, flat_top=1, AND floor_drop=2,
        // plus vault-from-hang) onto single-owner weighted FireSpeedMatchedCrouchShuffle so floor_drop mounts
        // NEVER fall into unweighted 467ms Walk slot[0]! Skip only when a double-vault chain is pending.
        const bool is_vault_to_ground = (g_st.vault_wide_is_flat_top <= 2u);
        const bool is_vault_from_hang = (g_st.vault_context_clip == 1u || g_st.vault_hang_sustain_ticks > 0u);
        if ((is_vault_to_ground || is_vault_from_hang) && g_st.vault_chain_pending_ticks == 0u) {
            g_st.vault_crouch_shuffle_handoff_ticks = 16u;
            g_st.vault_crouch_shuffle_style = style;
        } else {
            g_st.vault_crouch_shuffle_handoff_ticks = 0u;
            g_st.vault_crouch_shuffle_style = 0u;
        }
    }
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_WIDE_FEET] done style=%u u=%.2f ticks=%u carry=%.2fm -> %s",
                static_cast<unsigned>(style), static_cast<double>(u),
                static_cast<unsigned>(done_ticks), static_cast<double>(fwd_off),
                is_lip_fall ? "natural_fall" : "clean mount");
    }
#else
    (void)done_ticks;
#endif
    return 0;
}

// v5.05/v5.73 (Design 2): Launch Stage-3 Exit (#6610/#220/#218 or mirrored L/R) directly inside HumanVault!
static int StartUnifiedStage3Finish(uint32_t human_ptr, uint32_t action_comp, const Vec4& ent_pos) {
    const uint8_t style = (g_st.vault_wide_style >= 1u && g_st.vault_wide_style <= 3u) ? g_st.vault_wide_style : 1u;
    FnFindActionForTest fn_find = ResolveFindActionFn();
    FnSubmitAction fn_submit = g_test_submit_action;
    FnResetWeights fn_reset_w = g_test_reset_weights;
    FnSetWeight fn_set_w = g_test_set_weight;
    if (fn_submit == nullptr && g_base != 0) fn_submit = reinterpret_cast<FnSubmitAction>(g_base + 0x0180D30u);
    if (fn_reset_w == nullptr && g_base != 0) fn_reset_w = reinterpret_cast<FnResetWeights>(g_base + 0x017FB10u);
    if (fn_set_w == nullptr && g_base != 0) fn_set_w = reinterpret_cast<FnSetWeight>(g_base + 0x017FA30u);

    if (action_comp == 0u || fn_submit == nullptr || !EnsureActionCompReadyOrEvict(action_comp)) {
        ResetVaultWideFinishState(action_comp);
        g_st.vault_entry_anim_var = 0u;
        return 0;
    }
    void* comp_ptr = reinterpret_cast<void*>(static_cast<uintptr_t>(action_comp));
    uint32_t exit_alias = GetVaultExitAlias(style, false);
    void* act_ptr = FindVaultActionWithMirrorFallback(
        fn_find, comp_ptr,
        GetVaultExitAlias(style, false), GetVaultExitAlias(style, true),
        &exit_alias, &g_st.vault_mirror_f);
    if (act_ptr == nullptr) {
        ResetVaultWideFinishState(action_comp);
        g_st.vault_entry_anim_var = 0u;
        return 0;
    }
    if (fn_find != nullptr) {
        ApplyHostAutoBlendFlag(act_ptr, false);
    }

    const float fx = g_st.vault_wide_fx;
    const float fy = g_st.vault_wide_fy;
    const float already_fwd = (ent_pos.x - g_st.vault_wide_lip.x) * fx + (ent_pos.y - g_st.vault_wide_lip.y) * fy;
    float carry_rem = g_st.vault_wide_target_from_lip - ((already_fwd > 0.0f) ? already_fwd : 0.0f);
    if (carry_rem < 0.0f) carry_rem = 0.0f;
    if (carry_rem > 1.45f) carry_rem = 1.45f;
    float slope_dz = g_st.vault_wide_target_z - ent_pos.z;
    if (!std::isfinite(slope_dz)) slope_dz = 0.0f;
    if (std::fabs(slope_dz) < 0.05f) slope_dz = 0.0f;
    const float min_dz_clamp = (g_st.vault_wide_is_flat_top == 2u) ? (-GetVaultFloorDropMaxM(style)) : -0.35f;
    if (slope_dz < min_dz_clamp) slope_dz = min_dz_clamp;
    if (slope_dz > 0.45f) slope_dz = 0.45f;

    const float flow_rate = GetVaultWidePhase2Rate(g_st.vault_wide_rt != 0u, style);
    const float done_u_est = GetVaultWidePhase2DoneU(g_st.vault_wide_is_flat_top, style);
    const float expected_sec = (GetVaultExitDurSec(style) * done_u_est) / flow_rate;
    int max_t = static_cast<int>(expected_sec * 60.0f + 7.5f);
    if (max_t < 15) max_t = 15;
    if (max_t > 46) max_t = 46;

    g_st.vault_wide_start_pos = ent_pos;
    g_st.vault_wide_carry_dist = carry_rem;
    g_st.vault_wide_max_u = 0.0f;
    g_st.vault_wide_slope_dz = slope_dz;
    g_st.vault_wide_exit_ticks = 0u;
    g_st.vault_wide_exit_max_ticks = static_cast<uint8_t>(max_t);
    g_st.vault_wide_last_tick = g_st.tick_counter;
    g_st.vault_wide_finish_phase = 2u;
    ClearVaultMoverTrajectory(human_ptr);
    ApplyVaultWideMoverPose(human_ptr, fx, fy, ent_pos.x, ent_pos.y, ent_pos.z);

    const bool seamless_kong_drop =
        (g_st.vault_context_clip == 2u && style == 1u &&
         exit_alias == GetVaultExitAlias(1u, false) &&
         g_st.vault_tr_over_alias == exit_alias &&
         (g_st.tick_counter - g_st.vault_tr_over_tick) <= 14u);
    if (seamless_kong_drop) {
        g_st.vault_tr_over_alias = 0u;
    } else {
        const int ch_mask = (g_base != 0) ? static_cast<int>(*reinterpret_cast<const uint16_t*>(g_base + 0x1F31D80u)) : 0xFFFF;
        fn_submit(comp_ptr, nullptr, exit_alias, 0, 0, ch_mask);
    }
    if (EnsureActionCompReadyOrEvict(action_comp)) {
        if (fn_reset_w != nullptr) fn_reset_w(comp_ptr, nullptr, 0);
        if (fn_set_w != nullptr) fn_set_w(comp_ptr, nullptr, 0, 1.0f, 0);
        const float start_exit_rate = ComputeVaultDynamicTempoRate(flow_rate, 0.0f, true);
        if (std::fabs(flow_rate - 1.0f) > 0.005f && SafeSetLayerPlayRate(action_comp, start_exit_rate)) {
            g_st.vault_wide_rate_active = 1u;
        }
    }
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        const char* kind = (g_st.vault_wide_is_flat_top == 3u) ? "lip_fall"
                         : ((g_st.vault_wide_is_flat_top == 2u) ? "floor_drop"
                         : ((g_st.vault_wide_is_flat_top == 1u) ? "flat_top" : "wide_feet"));
        LogLine("[VAULT_WIDE_FEET] start(%s) style=%u alias=0x%08X mode=%s rate=%.2fx carry=%.2fm dz=%+.2fm max=%ut",
                kind, static_cast<unsigned>(style), exit_alias, g_st.vault_wide_rt ? "RT" : "LT",
                static_cast<double>(flow_rate), static_cast<double>(carry_rem),
                static_cast<double>(slope_dz), static_cast<unsigned>(max_t));
    }
#endif
    return 1;
}

// v5.05 (Design 2): Unified HumanVault Phase-1 per-frame finish & exit router @ +0x068392A.
// Returns:
//   0 = continue vanilla (still in Stage-2 Over or 180 hang)
//   1 = Stage-3 glide active or waiting for manual Jump Intercept -> jmp +0x0683960
//   2 = finished cleanly onto feet / floor -> jmp +0x0683954 (#168 -> +0x0672480 HumanGround walk/run!)
//   3 = finished clearing high roof lip -> jmp +0x0683980 (#167 -> +0x0681610 Natural Gravity Fall!)
extern "C" int __cdecl TickVaultWideFeetPerFrameHelper(uint32_t hv_esi) {
    if (g_cfg.enabled == 0 || hv_esi == 0u ||
        (g_st.on_vault_f == 0u && g_st.vault_wide_finish_phase == 0u && g_st.vault_over_started_f == 0u)) {
        return 0;
    }
    uint32_t human_ptr = 0u;
    alignas(16) Vec4 ent_pos = {0.f, 0.f, 0.f, 1.f};
    if (!ValidatePlayerHumanState(hv_esi, &human_ptr, &ent_pos, 0x8C0u)) return 0;

    uint32_t action_comp = g_st.pPlayerActionComp;
    if (action_comp == 0u && g_base != 0) {
        const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
        if (p108 != 0u && IsSafeReadablePtr(p108, 0x10u)) {
            using FnGetActionComp = void*(__fastcall*)(void* p108_ecx, void* edx);
            auto fn_ac = reinterpret_cast<FnGetActionComp>(g_base + 0x01BED80u);
            void* ac = fn_ac(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
            action_comp = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(ac));
        }
    }

    // 1) Explicit Vault-to-Hang (v5.10/v5.31: B or Zone-1/3 stick release during HumanVault!)
    //    NEVER wipe active Stage-3 (vault_wide_finish_phase != 0) BEFORE verifying a >= 1.05m hang drop exists;
    //    if no hang room exists, clear the hang latch cleanly and keep Stage-3 gliding seamlessly with zero restart!
    if (g_st.force_outer_hang_180_f == 1u) {
        if (g_st.vault_wide_finish_phase == 0u) {
            return 1;  // Yield to #164 -> ShouldEnterVaultToHangNowHelper!
        }
        if (CheckHoldVault180OkHelper(hv_esi, 0) != 0) {
            RestoreVaultWideSurfacePose(human_ptr);
            ResetVaultWideFinishState(action_comp);
            return 1;
        }
        g_st.vault_hang_180_latch_f = 0u;
        g_st.force_outer_hang_180_f = 0u;
        g_st.vault_inner_ledge_f = 0u;
        g_st.vault_180_far_dist = 0.0f;
        if (g_st.vault_release_zone == 3u) {
            g_st.vault_release_zone = 4u;
        }
#ifndef ACR_TESTER_BUILD
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_TO_HANG_SKIP] side=far180 no hang drop (<1.05m) -> continue_stage3");
        }
#endif
    }
    if (g_st.vault_wide_blocked_f == 1u) {
        RestoreVaultWideSurfacePose(human_ptr);
        ResetVaultWideFinishState(action_comp);
        return 2;
    }

    // 2) Manual Jump Intercept (A or X pressed at halfway+!) -> cancel Stage-3 cleanly & yield to Action 8 (capped at 6t!)
    if (g_st.vault_jump_interrupt_f != 0u || g_st.vault_ji_breakout_fired_f != 0u) {
        if (g_st.vault_wide_finish_phase != 0u || g_st.vault_wide_rate_active != 0u) {
            const uint8_t prev_defer = g_st.vault_wide_ji_defer;
            RestoreVaultWideSurfacePose(human_ptr);
            ResetVaultWideFinishState(action_comp);
            g_st.vault_wide_ji_defer = prev_defer;
        }
        if (g_st.tick_counter == 0u || g_st.vault_wide_last_tick != g_st.tick_counter) {
            g_st.vault_wide_last_tick = g_st.tick_counter;
            if (++g_st.vault_wide_ji_defer > 6u) {
                const bool was_lip_carry = (g_st.vault_rt_carry_f != 0u && g_st.vault_wide_is_flat_top == 3u);
                g_st.vault_jump_interrupt_f = 0u;
                g_st.vault_ji_breakout_fired_f = 0u;
                g_st.vault_ji_commit_pending_f = 0u;
                g_st.vault_ji_real_jump_f = 0u;
                g_st.vault_rt_carry_f = 0u;
                g_st.vault_rt_carry_style = 0u;
                g_st.vault_wide_ji_defer = 0u;
                if (g_st.v4_vault_entry_rt == 0u && was_lip_carry) {
                    // v5.99 (Pass 85): LT vault probe timed out with no target -> stamp 0xFF so Phase 0 auto-180-hangs!
                    g_st.vault_rt_carry_style = 0xFFu;
                    return 1;
                }
                g_st.vault_wide_finish_phase = was_lip_carry ? 6u : 5u;
                if (was_lip_carry) {
                    g_st.vault_grab_gate_ticks = 0u;
                    g_st.vault_to_fall_f = 1u;
                    g_st.vault_land_smooth_f = 1u;
                }
                return was_lip_carry ? 3 : 2;  // Blocked Action-8 intercept/carry -> safe fallback (never deadlock!)
            }
        }
        return 1;  // Keep HumanVault alive up to 6t so Action 8 (#171/#172/#176 push 1) launches REAL Jump!
    }

    // 3) Phase 0 -> Wait until Stage-2 Over (#148/#151/#150) finishes, then probe floor & launch unified Stage-3!
    //    (v5.32: Mid-vault perch cut retired — vaults always play full clip cleanly or hang via Zone-1/Zone-3/B!)
    if (g_st.vault_wide_finish_phase == 0u) {
        if (g_st.vault_over_started_f == 0u) return 0;
        const uint8_t style = (g_st.vault_entry_anim_var >= 1u && g_st.vault_entry_anim_var <= 3u)
                                  ? g_st.vault_entry_anim_var : 1u;
        // v6.17 (Pass 96C): 3-beat explosive & clear Stage-2 Over S-curve (fast hand-plant -> clear apex -> explosive push-off!)
        // Updates smoothly every frame (removes old tick<=6 flat one-shot) and clears residual hold ticks on genuine time_done!
        const float over_rate = GetVaultStage2OverRate(style);
        const float cur_t = (action_comp != 0u) ? SafeGetCurrentTime(action_comp) : -1.0f;
        const float tot_d = (action_comp != 0u) ? SafeGetTotalDuration(action_comp) : -1.0f;
        if (action_comp != 0u && std::fabs(over_rate - 1.0f) > 0.005f) {
            float u_over = 0.0f;
            if (tot_d > 0.05f && tot_d < 1.2f && cur_t >= 0.0f) {
                u_over = cur_t / tot_d;
            } else {
                const uint8_t max_t = GetVaultStage2OverMaxTicks(style);
                u_over = (max_t > 0u) ? (static_cast<float>(g_st.vault_over_ticks) / static_cast<float>(max_t)) : 0.0f;
            }
            const float dyn_over_rate = ComputeVaultDynamicTempoRate(over_rate, u_over, false);
            if (g_st.vault_wide_rate_active == 0u || std::fabs(dyn_over_rate - g_st.last_applied_play_rate) > 0.015f) {
                if (SafeSetLayerPlayRate(action_comp, dyn_over_rate)) {
                    g_st.vault_wide_rate_active = 1u;
                }
            }
        }
        const bool time_done = (tot_d > 0.05f && tot_d < 1.0f && cur_t >= 0.0f && cur_t >= (tot_d - 0.025f));
        if (time_done && g_st.vault_over_ticks >= 6u && g_st.vault_context_clip != 2u) {
            g_st.vault_anim_hold_ticks = 0u;
        }
        if (g_st.vault_anim_hold_ticks > 0u) return 1;
        const bool tick_done = (g_st.vault_over_ticks >= GetVaultStage2OverMaxTicks(style));
        if (!time_done && !tick_done) {
            return 1;  // Stay in Stage-2 Over until hand-plant finishes!
        }

        // Stage-2 Over finished cleanly (no Jump Intercept, no 180 Hang) -> probe surface behind lip!
        alignas(16) Vec4 lip = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(hv_esi) + 0x870u);
        const bool hv_lip_zero = (std::fabs(lip.x) + std::fabs(lip.y) + std::fabs(lip.z) < 1e-3f);
        if (hv_lip_zero) {
            lip = (g_st.vault_direct_valid_f != 0u) ? g_st.vault_direct_lip : ent_pos;
        }
        float obs_fx = 0.0f, obs_fy = 1.0f;
        if (hv_lip_zero && g_st.vault_direct_valid_f != 0u &&
            std::fabs(g_st.vault_direct_fx) + std::fabs(g_st.vault_direct_fy) > 0.5f) {
            obs_fx = g_st.vault_direct_fx;
            obs_fy = g_st.vault_direct_fy;
        } else {
            ExtractVaultForward2D(hv_esi, &obs_fx, &obs_fy);
        }
        float fx = obs_fx, fy = obs_fy;
        if (g_st.stick_parkour_pushed_f != 0) {
            const float lx = g_st.direction_input.x, ly = g_st.direction_input.y;
            const float llen = std::sqrt(lx * lx + ly * ly);
            if (llen > 1e-4f && (lx / llen) * obs_fx + (ly / llen) * obs_fy >= 0.35f) {
                fx = lx / llen;
                fy = ly / llen;
            }
        }
        // v5.99 (Pass 85): Preserve LT vault entry identity across the 1-tick Action-8 probe -> 0xFF auto-180-hang!
        // (Releasing LT mid-vault used to flip is_rt=true on the 0xFF fallback tick -> live v5.98 L71/L196 mode=RT!)
        const bool is_rt = (g_st.v4_vault_entry_rt != 0u) ||
                           (g_st.vault_landing_far_enable != 0u) ||
                           (g_st.target_rank_mode == 2u && g_st.vault_rt_carry_style != 0xFFu);
        alignas(16) Vec4 fwd = {fx, fy, 0.0f, 0.0f};
        void* human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr));
        FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();

        float drop_near = 0.0f, drop_mid = 0.0f, drop_land = 0.0f;
        if (fn_drop != nullptr) {
            drop_near = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 0.65f);
            if (!std::isfinite(drop_near) || drop_near < -0.85f) {
                g_st.vault_wide_finish_phase = 5u;
                return 2;  // Wall directly ahead -> safe stop onto feet!
            }
            drop_mid = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 1.05f);
            drop_land = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, is_rt ? 1.25f : 1.05f);
        }

        uint8_t mode_kind = 0u;  // 0=wide/deep, 1=flat_top, 2=floor_drop, 3=lip_fall
        float target_from_lip = is_rt ? 1.25f : 1.00f;
        float target_z = lip.z;
        float far_edge_d = 0.0f;

        if (!std::isfinite(drop_mid) || drop_mid < -0.85f) {
            const bool rising_slant = std::isfinite(drop_mid) &&
                                      (drop_near >= -0.75f && drop_near <= -0.15f) &&
                                      (drop_mid >= -1.15f && drop_mid <= drop_near - 0.12f);
            if (!rising_slant) {
                g_st.vault_wide_finish_phase = 5u;
                return 2;
            }
            mode_kind = 0u;
            target_from_lip = is_rt ? 1.15f : 0.90f;
            target_z = lip.z - drop_mid;
        } else if (drop_mid <= 0.65f) {
            // v5.88 (Pass 74): Low-Surface Vault Guard — stays at surface height (<=0.65m drop) & rolls straight
            // into upright running without dipping into floor_drop or lip_fall!
            // Probe multi-width flat tops (1.90m / 2.50m / 2.95m / 3.40m) so Double-Kong works across crates & wide tables!
            const float drop_190_v = (fn_drop != nullptr) ? ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 1.90f) : 0.0f;
            const bool drop_190 = (std::isfinite(drop_190_v) && drop_190_v > 0.65f);
            bool is_flat_top = drop_190;
            far_edge_d = drop_190 ? 1.90f : 0.0f;
            if (!is_flat_top && fn_drop != nullptr && std::isfinite(drop_190_v) && drop_190_v >= -0.85f) {
                const float d250 = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 2.50f);
                if (std::isfinite(d250) && d250 > 0.65f) {
                    is_flat_top = true; far_edge_d = 2.50f;
                } else if (std::isfinite(d250) && d250 >= -0.85f) {
                    const float d295 = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 2.95f);
                    if (std::isfinite(d295) && d295 > 0.65f) {
                        is_flat_top = true; far_edge_d = 2.95f;
                    } else if (std::isfinite(d295) && d295 >= -0.85f) {
                        const float d340 = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 3.40f);
                        if (std::isfinite(d340) && d340 > 0.65f) {
                            is_flat_top = true; far_edge_d = 3.40f;
                        }
                    }
                }
            }
            mode_kind = is_flat_top ? 1u : 0u;
            target_from_lip = is_flat_top ? (is_rt ? 1.15f : 0.90f) : (is_rt ? 1.30f : 1.05f);
            if (is_flat_top && far_edge_d <= 1.95f && fn_drop != nullptr) {
                const float d140 = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 1.40f);
                if (std::isfinite(d140) && d140 > 0.65f && target_from_lip > 0.80f) {
                    target_from_lip = 0.80f;  // Narrow ~1.2m crate -> keep feet safely inside top!
                }
            }
            target_z = lip.z - std::min(drop_mid, 0.45f);
        } else {
            // v6.13 (Pass 95C-3): Style-aware floor_drop ceiling (Kong <= 1.45m, Dash/360 <= 1.85m) glides smoothly
            // onto feet into live running; deeper drops glide gently past lip (-0.25m) into real Anvil gravity!
            const float max_floor_drop = GetVaultFloorDropMaxM(style);
            float floor_d = drop_land;
            float floor_dist = is_rt ? 1.25f : 1.05f;
            if ((!std::isfinite(floor_d) || floor_d > max_floor_drop) && fn_drop != nullptr) {
                const float d165 = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 1.65f);
                if (std::isfinite(d165) && d165 >= -0.85f && d165 <= max_floor_drop) {
                    floor_d = d165;
                    floor_dist = 1.45f;
                }
            }
            if (std::isfinite(floor_d) && floor_d >= -0.85f && floor_d <= max_floor_drop) {
                mode_kind = 2u;
                target_from_lip = floor_dist;
                target_z = lip.z - floor_d;
            } else {
                // Deep drop / roof lip -> athletic outward carry past lip, then release into Natural Gravity Fall!
                mode_kind = 3u;
                target_from_lip = is_rt ? 1.35f : 0.85f;
                target_z = ent_pos.z - 0.25f;
            }
        }

        // v5.76 / v5.98 / v6.13 (Pass 95C-3): Target-Verified Vault Exit Routing:
        //   - RT Vault (is_rt) on drop/lip: probes Action 8 for next obstacle; if none (0xFF) -> clean Stage 3 floor/fall.
        //   - LT Vault (!is_rt) on drop (mode_kind==3):
        //     1) Probes Action 8 for a valid landing/ledge (incl. lower roofs down to -4.50m!) -> takes natural exit!
        //     2) If NO valid landing exists (0xFF) AND the drop is genuinely too big (>3.20m or abyss):
        //        auto-executes native 180-deg Vault-to-Hang (+0x0681590)!
        //     3) If NO target AND safe drop (<=3.20m): drops cleanly to feet under real gravity!
        const bool lt_probe_drop = !is_rt && (mode_kind == 3u);
        const bool lt_big_hang_drop = lt_probe_drop && (!std::isfinite(drop_land) || drop_land > 3.20f);
        const bool target_probe_ok = (is_rt ? (mode_kind == 2u || mode_kind == 3u) : lt_probe_drop) &&
                                     (g_st.stick_parkour_pushed_f != 0) &&
                                     (g_st.vault_hang_180_latch_f == 0u) &&
                                     (g_st.vault_rt_carry_style != 0xFFu);
        if (target_probe_ok) {
            if (g_st.vault_wide_rate_active != 0u) {
                if (action_comp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
                    g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
                    g_st.roll_rate_active == 0 && g_st.crouch_on == 0) {
                    SafeSetLayerPlayRate(action_comp, 1.0f);
                }
                g_st.vault_wide_rate_active = 0u;
            }
            g_st.vault_rt_carry_f = 1u;
            g_st.vault_rt_carry_style = style;
            g_st.vault_jump_interrupt_f = 1u;
            g_st.vault_ji_commit_pending_f = 1u;
            g_st.vault_ji_real_jump_f = 0u;  // CRITICAL: Keep #176 on original push 4 (ZERO jump pose!)
            g_st.vault_landing_far_enable = is_rt ? 1u : 0u;
            g_st.vault_landing_low_enable = is_rt ? 0u : 1u;
            g_st.vault_anim_hold_ticks = 0u;
            g_st.vault_wide_is_flat_top = mode_kind;
            g_st.vault_wide_ji_defer = 0u;
            g_st.vault_wide_last_tick = g_st.tick_counter;
#ifndef ACR_TESTER_BUILD
            if (g_cfg.log_actions != 0) {
                LogLine("[%s] arm style=%u kind=%s -> action8_push4",
                        is_rt ? "VAULT_RT_CARRY" : "VAULT_LT_PROBE",
                        static_cast<unsigned>(style),
                        (mode_kind == 3u) ? "lip_fall" : "floor_drop");
            }
#endif
            return 1;
        }
        if (lt_big_hang_drop && g_st.vault_rt_carry_style == 0xFFu && g_st.vault_hang_180_latch_f == 0u) {
            g_st.force_outer_hang_180_f = 1u;
            g_st.vault_hang_180_latch_f = 1u;
            g_st.vault_inner_ledge_enable = 1u;
            if (CheckHoldVault180OkHelper(hv_esi, 0) != 0) {
#ifndef ACR_TESTER_BUILD
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_LT_AUTO_HANG] no_target drop=%.2fm lip=%u -> auto_180_hang",
                            static_cast<double>(drop_land), static_cast<unsigned>(g_st.vault_from_roof_lip_f));
                }
#endif
                return 1;  // Yield directly to #164 -> ShouldEnterVaultToHangNowHelper (+0x0681590)!
            }
            g_st.force_outer_hang_180_f = 0u;
            g_st.vault_hang_180_latch_f = 0u;
            g_st.vault_inner_ledge_enable = 0u;
        }

        g_st.vault_wide_finish_phase = 1u;
        g_st.vault_wide_style = style;
        g_st.vault_wide_rt = is_rt ? 1u : 0u;
        g_st.vault_wide_is_flat_top = mode_kind;
        g_st.vault_wide_far_edge_dist = far_edge_d;
        g_st.vault_wide_target_from_lip = target_from_lip;
        g_st.vault_wide_target_z = target_z;
        g_st.vault_wide_fx = fx;
        g_st.vault_wide_fy = fy;
        g_st.vault_wide_lip = lip;

        // v6.11 (Pass 95C): Double Vault on flat/wide obstacle -> loop Kong 1st half (#148) directly!
        if ((mode_kind == 0u || mode_kind == 1u) && g_st.vault_chain_pending_ticks > 0u &&
            g_st.vault_wide_retrigger_done == 0u) {
            bool dk_clear_beyond = true;
            if (fn_drop != nullptr) {
                const float probe_d = (mode_kind == 1u) ? (far_edge_d + 0.35f) : 1.90f;
                const float drop_beyond = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, probe_d);
                if (!std::isfinite(drop_beyond) || drop_beyond < -0.85f) dk_clear_beyond = false;
            }
            g_st.vault_chain_pending_ticks = 0u;
            if (dk_clear_beyond) {
                g_st.vault_wide_retrigger_armed = 1u;
                g_st.vault_wide_retrigger_rt = (g_st.vault_chain_rt != 0u || is_rt) ? 1u : 0u;
                return StartDoubleKongTouch2(human_ptr, action_comp, ent_pos);
            }
        }
        // v6.11 (Pass 95C): Hang-to-Vault & Vault-to-Flat -> First Half ONLY across ALL styles (Kong, Dash, 360),
        // skipping Stage-3 Exit completely and flowing straight into upright running!
        // (Vault-Down / Roof-Lip ctx_clip==2 still enters Stage-3: Kong #6610 glide, Dash/360 2nd half!)
        if ((mode_kind == 0u || mode_kind == 1u) && g_st.vault_context_clip != 2u) {
            return FinishVaultFlatToRun(action_comp, ent_pos, style, (mode_kind == 1u) ? "flat_top" : "wide_flat");
        }
        if (StartUnifiedStage3Finish(human_ptr, action_comp, ent_pos) != 0) {
            return 1;
        }
        g_st.vault_wide_finish_phase = (mode_kind == 3u) ? 6u : 5u;
        return (mode_kind == 3u) ? 3 : 2;
    }

    if (g_st.vault_wide_finish_phase == 1u) {
        if ((g_st.vault_wide_is_flat_top == 0u || g_st.vault_wide_is_flat_top == 1u) &&
            g_st.vault_chain_pending_ticks > 0u &&
            g_st.vault_wide_retrigger_done == 0u && g_st.vault_wide_retrigger_armed == 0u) {
            g_st.vault_wide_retrigger_armed = 1u;
            g_st.vault_wide_retrigger_rt = (g_st.vault_chain_rt != 0u || g_st.vault_wide_rt != 0u) ? 1u : 0u;
            g_st.vault_chain_pending_ticks = 0u;
        }
        const uint8_t style = (g_st.vault_wide_style >= 1u && g_st.vault_wide_style <= 3u) ? g_st.vault_wide_style : 1u;
        const float cur_t = (action_comp != 0u) ? SafeGetCurrentTime(action_comp) : -1.0f;
        const float tot_d = (action_comp != 0u) ? SafeGetTotalDuration(action_comp) : -1.0f;
        const bool time_done = (tot_d > 0.05f && tot_d < 1.0f && cur_t >= 0.0f && cur_t >= (tot_d - 0.025f));
        const bool tick_done = (g_st.vault_over_ticks >= GetVaultStage2OverMaxTicks(style));
        if (g_st.vault_anim_hold_ticks == 0u && (time_done || tick_done)) {
            if (g_st.vault_wide_retrigger_armed != 0u) {
                return StartDoubleKongTouch2(human_ptr, action_comp, ent_pos);
            }
            if ((g_st.vault_wide_is_flat_top == 0u || g_st.vault_wide_is_flat_top == 1u) &&
                g_st.vault_context_clip != 2u) {
                return FinishVaultFlatToRun(action_comp, ent_pos, style,
                                            (g_st.vault_wide_is_flat_top == 1u) ? "flat_top_p1" : "wide_flat_p1");
            }
            if (StartUnifiedStage3Finish(human_ptr, action_comp, ent_pos) != 0) {
                return 1;
            }
            const bool lip_fall = (g_st.vault_wide_is_flat_top == 3u);
            g_st.vault_wide_finish_phase = lip_fall ? 6u : 5u;
            return lip_fall ? 3 : 2;
        }
        return 1;
    }

    if (g_st.vault_wide_finish_phase == 2u) {
        const int keep = StepVaultWideFeetPhase2(human_ptr, action_comp, ent_pos);
        if (keep != 0) return 1;
        return (g_st.vault_wide_finish_phase == 6u) ? 3 : 2;
    }

    if (g_st.vault_wide_finish_phase == 5u || g_st.vault_wide_finish_phase == 6u) {
        const bool is_fall = (g_st.vault_wide_finish_phase == 6u);
        if (g_st.tick_counter == 0u || g_st.vault_wide_last_tick != g_st.tick_counter) {
            g_st.vault_wide_last_tick = g_st.tick_counter;
            if (++g_st.vault_wide_exit_ticks > 20u) {
                RestoreVaultWideSurfacePose(human_ptr);
                ResetVaultWideFinishState(action_comp);
                return is_fall ? 3 : 2;
            }
        }
        return is_fall ? 3 : 2;
    }

    if (g_st.vault_wide_finish_phase == 4u) {
        return StepDoubleKongPhase34(human_ptr, action_comp);
    }
    return 0;
}

// v4.84/v4.85 Pass B: Wide-Surface Vault-to-Feet Playthrough & Breakout Hub @ +0x0683954 (#168)
// Returns 1 to defer +0x0672480 clean mount (contact hold / 180 hang / A jump-cut / flat Kong replay / Stage-3 playthrough),
// or 0 to execute native +0x0672480 clean mount (-> HumanGround).
extern "C" int __cdecl ShouldDeferVaultWideMountHelper(uint32_t hv_esi) {
    if (g_cfg.enabled == 0 || hv_esi == 0u) return 0;
    uint32_t human_ptr = 0u;
    alignas(16) Vec4 ent_pos = {0.f, 0.f, 0.f, 1.f};
    if (!ValidatePlayerHumanState(hv_esi, &human_ptr, &ent_pos, 0x8C0u)) return 0;

    uint32_t action_comp = g_st.pPlayerActionComp;
    if (action_comp == 0u && g_base != 0) {
        const uint32_t p108 = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human_ptr) + 0x108u);
        if (p108 != 0u && IsSafeReadablePtr(p108, 0x10u)) {
            using FnGetActionComp = void*(__fastcall*)(void* p108_ecx, void* edx);
            auto fn_ac = reinterpret_cast<FnGetActionComp>(g_base + 0x01BED80u);
            void* ac = fn_ac(reinterpret_cast<void*>(static_cast<uintptr_t>(p108)), nullptr);
            action_comp = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(ac));
        }
    }

    // 1) Explicit RB+B+LT 180 back-lip hang ALWAYS overrides playthrough & clean mount
    if (g_st.force_outer_hang_180_f == 1u) {
        RestoreVaultWideSurfacePose(human_ptr);
        ResetVaultWideFinishState(action_comp);
        if (g_st.vault_wide_blocked_f == 0u && CheckHoldVault180OkHelper(hv_esi, 1) != 0) {
            return 1;
        }
        return 0;
    }

    // 2) Wall-blocked ahead -> immediate safe native mount
    if (g_st.vault_wide_blocked_f == 1u) {
        RestoreVaultWideSurfacePose(human_ptr);
        ResetVaultWideFinishState(action_comp);
        return 0;
    }

    // 3) Minimum hand-contact playtime hold during Stage-2 Over (v5.32: mid-vault perch cut retired!)
    if (g_st.vault_anim_hold_ticks > 0u) {
        return 1;
    }

    // 5) Mid-vault / mid-playthrough A Real Jump-Interrupt breakout -> cancel playthrough & yield to Action 8 (3t cap)
    if (g_st.vault_jump_interrupt_f != 0u || g_st.vault_ji_breakout_fired_f != 0u) {
        if (g_st.vault_wide_finish_phase != 0u || g_st.vault_wide_rate_active != 0u) {
            const uint8_t prev_defer = g_st.vault_wide_ji_defer;
            RestoreVaultWideSurfacePose(human_ptr);
            ResetVaultWideFinishState(action_comp);
            g_st.vault_wide_ji_defer = prev_defer;
        }
        if (g_st.vault_wide_ji_defer < 3u) {
            ++g_st.vault_wide_ji_defer;
            return 1;
        }
        g_st.vault_wide_ji_defer = 0u;
        return 0;
    }

    // 6) Phase 5 (Clean-Mount-Pending after Stage-3 finished) -> restore pure surface_z & clear play rate,
    //    but KEEP vault_wide_finish_phase=5 until HumanVault actually exits (UpdateV4Router clears it on on_vault_f==0)!
    //    v5.27: Fixes the 24-frame VAULT_WIDE_FEET Stage-3 Frame-0 restart stutter when +0x0672480 defers a tick!
    if (g_st.vault_wide_finish_phase == 5u) {
        RestoreVaultWideSurfacePose(human_ptr);
        if (g_st.vault_wide_rate_active != 0u) {
            if (action_comp != 0u && g_st.flip_playrate_active == 0 && g_st.live_arc_rate_active == 0 &&
                g_st.wallrun_boost_active == 0 && g_st.wall_settle_rate_active == 0 &&
                g_st.roll_rate_active == 0 && g_st.crouch_on == 0) {
                SafeSetLayerPlayRate(action_comp, 1.0f);
            }
            g_st.vault_wide_rate_active = 0u;
        }
        g_st.vault_entry_anim_var = 0u;
        g_st.vault_mirror_locked_f = 0u;
        g_st.vault_from_roof_lip_f = 0u;
        g_st.vault_direct_valid_f = 0u;
        return 0;
    }

    // 7) v5.06 Single-Owner Cleanup: Stage-3 (Phases 1..4) is owned strictly by TickVaultWideFeetPerFrameHelper (+0x068392A).
    //    Defer clean mount while Phases 1..4 are actively stepping; mount immediately on Phase 0 (zero stale a8_grace!).
    return (g_st.vault_wide_finish_phase >= 1u && g_st.vault_wide_finish_phase <= 4u) ? 1 : 0;
}

// v5.32 (Pure Design 2): Phase-2 Passover Hub Action-8 Exit Synthesizer @ +0x16FEFDD (al==0) & +0x16FF03A (eax==-1)
//   call_mode == 1/3: Manual Jump Intercept / RT Carry (A/X at halfway+ -> REAL ACR Running Open Jump)!
//   ZERO VAULT_EXIT_ARC and ZERO mid-vault perch cut anywhere (all unintercepted finishes owned by TickVaultWideFeetPerFrameHelper).
extern "C" int __cdecl EvaluateVaultHubExitHelper(uint32_t edi_iface, uint8_t* /*frame_ebp*/, int call_mode) {
    if (edi_iface < 0x20u || g_cfg.enabled == 0) return 0;
    const uint32_t hv_esi = edi_iface - 0x14u;
    uint32_t human_ptr = 0u;
    alignas(16) Vec4 ent_pos = {0.f, 0.f, 0.f, 1.f};
    if (!ValidatePlayerHumanState(hv_esi, &human_ptr, &ent_pos, 0x8C0u)) return 0;

    alignas(16) Vec4 lip = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(hv_esi) + 0x870u);
    const bool hv_lip_zero = (std::fabs(lip.x) + std::fabs(lip.y) + std::fabs(lip.z) < 1e-3f);
    if (hv_lip_zero) {
        lip = (g_st.vault_direct_valid_f != 0u) ? g_st.vault_direct_lip : ent_pos;
    }
    float obs_fx = 0.0f, obs_fy = 1.0f;
    if (hv_lip_zero && g_st.vault_direct_valid_f != 0u &&
        std::fabs(g_st.vault_direct_fx) + std::fabs(g_st.vault_direct_fy) > 0.5f) {
        obs_fx = g_st.vault_direct_fx;
        obs_fy = g_st.vault_direct_fy;
    } else {
        ExtractVaultForward2D(hv_esi, &obs_fx, &obs_fy);
    }

    // Mode 1/3: Manual Jump Intercept / RT Carry ONLY! (Mid-vault perch cut retired in v5.32!)
    if (call_mode == 2 || g_st.force_outer_hang_180_f != 0) return 0;

    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop == nullptr) return 0;

    const bool is_jump_cut = (call_mode == 3 || g_st.vault_jump_interrupt_f != 0 || g_st.vault_ji_breakout_fired_f != 0);
    if (!is_jump_cut) return 0;

    const bool is_rt = (g_st.target_rank_mode == 2u || g_st.vault_landing_far_enable != 0 ||
                        (g_st.target_rank_mode != 1u && g_st.v4_vault_entry_rt != 0));
    const uint8_t cam_band = g_st.live_cam_band;

    // Steer Mid-Vault A/X Jump Intercept along live Stick / Camera Forward (+/-135 deg redirection, dot >= -0.70)
    float fx = obs_fx, fy = obs_fy;
    float lx = 0.0f, ly = 0.0f, llen = 0.0f;
    if (g_st.stick_parkour_pushed_f != 0) {
        lx = g_st.direction_input.x;
        ly = g_st.direction_input.y;
        llen = std::sqrt(lx * lx + ly * ly);
    }
    if (llen <= 1e-4f) {
        lx = g_st.cam_forward.x;
        ly = g_st.cam_forward.y;
        llen = std::sqrt(lx * lx + ly * ly);
    }
    if (llen > 1e-4f) {
        lx /= llen;
        ly /= llen;
        if (lx * obs_fx + ly * obs_fy >= -0.70f) {
            fx = lx;
            fy = ly;
        }
    }
    alignas(16) Vec4 fwd = {fx, fy, 0.0f, 0.0f};
    void* human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(human_ptr));

    const bool is_rt_carry = (g_st.vault_rt_carry_f != 0u);
    if (is_rt_carry) {
        // v5.76 (Pass 69B): Target-Verified RT Vault Carry ONLY — EvaluateVaultHubExitHelper runs ONLY when
        // FindBestParkourTarget found NO real next obstacle! Cancel Action 8 cleanly and stamp one-shot sentinel
        // (0xFF) so StartUnifiedStage3Finish glides smoothly onto the floor or into natural gravity fall (ZERO fake jumps!).
        g_st.vault_jump_interrupt_f = 0u;
        g_st.vault_ji_commit_pending_f = 0u;
        g_st.vault_ji_real_jump_f = 0u;
        g_st.vault_rt_carry_f = 0u;
        g_st.vault_rt_carry_style = 0xFFu;
        if (g_st.v4_vault_entry_rt == 0u) {
            g_st.vault_landing_far_enable = 0u;
        }
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_RT_CARRY] no_real_target -> clean stage3 fallback");
        }
        return 0;
    }
    const bool is_thin = IsHumanVaultThinFence(hv_esi);
    ResetVaultWideFinishState(g_st.pPlayerActionComp);
    const float drop_near_ji = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 0.65f);
    if (!std::isfinite(drop_near_ji) || drop_near_ji < -0.85f) {
        if (!is_thin) g_st.vault_wide_blocked_f = 1;
        g_st.vault_inner_ledge_f = 0;
        g_st.vault_jump_interrupt_f = 0u;
        g_st.vault_ji_commit_pending_f = 0u;
        g_st.vault_ji_real_jump_f = 0u;
        g_st.vault_rt_carry_f = 0u;
        g_st.vault_rt_carry_style = 0u;
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_HUB_EXIT] real_open_jump_blocked(near_drop=%.2fm) -> safe stop",
                    static_cast<double>(drop_near_ji));
        }
        return 0;
    }

    const float jc_fwd = 7.50f;
    const float jc_dz  = -3.00f;
    [[maybe_unused]] const char* open_kind_str = is_thin ? "rail" : "wide_wall";

    std::memset(g_vault_open_cand, 0, sizeof(g_vault_open_cand));
    g_fake_cand_handle[0] = 0u;
    g_fake_cand_handle[1] = 0x00010000u;
    g_fake_cand_handle[2] = 0u;
    g_fake_cand_handle[3] = 0u;

    const Vec4 jump_pos = {lip.x + fx * jc_fwd, lip.y + fy * jc_fwd, lip.z + jc_dz, 1.0f};
    *reinterpret_cast<Vec4*>(g_vault_open_cand + 0x00u) = jump_pos;
    *reinterpret_cast<Vec4*>(g_vault_open_cand + 0x10u) = {0.0f, 0.0f, 1.0f, 0.0f};
    *reinterpret_cast<Vec4*>(g_vault_open_cand + 0x20u) = jump_pos;
    *reinterpret_cast<Vec4*>(g_vault_open_cand + 0x30u) = {-fx, -fy, 0.0f, 0.0f};
    *reinterpret_cast<uint32_t*>(g_vault_open_cand + 0x50u) = 2u;
    *reinterpret_cast<uint32_t*>(g_vault_open_cand + 0x54u) = 1u;
    *reinterpret_cast<uint32_t*>(g_vault_open_cand + 0x58u) = 1u;
    *reinterpret_cast<uint32_t**>(g_vault_open_cand + 0x5Cu) = &g_fake_cand_handle[0];
    *reinterpret_cast<uint32_t*>(g_vault_open_cand + 0x60u) = 7u;

    g_st.on_vault_f = 1;
    g_st.has_locked_target = 0;            // Guarantees ComputeUnifiedImpulseArc runs [OPEN_IMPULSE] (no stale Obj-1 lock!)
    g_st.target_rank_mode = is_rt ? 2u : 1u;
    g_st.vault_to_fall_f = 0;              // Carry/Jump (NOT static vault drop!) -> ledge grabs & wall catch stay unlocked!
    g_st.vault_land_smooth_f = 0u;
    g_st.vault_grab_gate_ticks = 0;        // Unlock mid-air wall/ledge catch & B Force-Grab immediately!
    g_st.vault_rt_carry_f = 0u;
    g_st.vault_rt_carry_style = 0u;
    g_st.vault_entry_anim_var = 0u;
    g_st.vault_mirror_locked_f = 0u;
    g_st.v4_native_vault_active_ticks = 0;
    g_st.dive_open_untargeted_f = 1;
    g_st.dive_beam_f = 0;
    g_st.vault_ji_commit_pending_f = 1u;              // Hand off to #172 VaultJumpCB_Can inside DoAction(8)!
    g_st.vault_ji_real_jump_f = 1u;                   // Manual A/X/LB Jump-Out -> real push 1 running jump / Flip!
    g_st.vault_jump_interrupt_f = 0u;
    g_st.vault_ji_breakout_fired_f = 1u;
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_actions != 0) {
        const char* cam_str = (cam_band == CAM_BAND_UP) ? "UP" : ((cam_band == CAM_BAND_DOWN) ? "DOWN" : "FWD");
        LogLine("[VAULT_HUB_EXIT] real_open_jump(%s,%s,cam=%s) dist=%.2fm dz=%+.2fm dir=(%.2f,%.2f)",
                open_kind_str, is_rt ? "RT" : "LT", cam_str,
                static_cast<double>(jc_fwd), static_cast<double>(jc_dz),
                static_cast<double>(fx), static_cast<double>(fy));
    }
#else
    (void)cam_band;
#endif
    return 1;
}

// v6.04 / v6.13 (Pass 95C-3): Single-owner landing runoff guards (deliberate pull-back brake + close-cliff drop):
//   - IsLandingStickReorienting: true ONLY when actively pulling backward (>=120 deg, dot < -0.50) so normal
//     rooftop corner turns (70..110 deg) NEVER trigger a 533ms 0x0D9971F9 full-stop deadstop!
//   - IsLandingNearRoofEdgeDrop: checks ONLY immediate cliff (+1.10m ahead) so landing on normal small roofs
//     never falsely blocks MOMENTUM_LAND / smooth landings (previously 2.35m fired on 0.0m..1.0m roof hops!).
static inline bool IsLandingStickReorienting() {
    return g_st.stick_pushed_f != 0u && std::isfinite(g_st.stick_fwd_dot) && g_st.stick_fwd_dot < -0.50f;
}

static bool IsLandingNearRoofEdgeDrop() {
    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop == nullptr) return false;
    void* human_void = nullptr;
    alignas(16) Vec4 ent_pos = g_st.player_coords;
    if (g_base != 0) {
        if (!ValidatePlayerHumanPtr(g_st.pPlayerHuman)) return false;
        if (g_st.pEntity == 0u || !IsSafeReadablePtr(g_st.pEntity, 0x50u)) return false;
        human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(g_st.pPlayerHuman));
        ent_pos = *reinterpret_cast<const Vec4*>(static_cast<uintptr_t>(g_st.pEntity) + 0x40u);
    }
    if (!std::isfinite(ent_pos.x) || !std::isfinite(ent_pos.y) || !std::isfinite(ent_pos.z)) return false;
    float fx = g_st.player_rotation.x;
    float fy = g_st.player_rotation.y;
    float fl = std::sqrt(fx * fx + fy * fy);
    if (fl <= 1e-4f) {
        fx = g_st.direction_input.x;
        fy = g_st.direction_input.y;
        fl = std::sqrt(fx * fx + fy * fy);
    }
    if (fl <= 1e-4f) return false;
    alignas(16) const Vec4 origin = {ent_pos.x, ent_pos.y, ent_pos.z + 1.00f, 1.0f};
    alignas(16) const Vec4 fwd    = {fx / fl, fy / fl, 0.0f, 0.0f};
    const float d1 = fn_drop(human_void, nullptr, 0, &origin, &fwd, 7.0f, 1.10f, 0.0f);
    return !std::isfinite(d1) || (g_base != 0 && d1 <= 0.05f) || d1 > 3.50f;
}

// v5.33 ([A-22]): Skip vanilla >3.0m landing auto-roll (0x010DD70B / 0x256801CC @ +0x06C3751, #169)
//   1) After any vault exit (VAULT_RT_CARRY, lip_fall, wide_feet->fall) up to VaultLandHeight + 1.50m (4.25m default,
//      accounting for vault lip/apex height above approach floor) -> routes cleanly to +0x06C3957 -> #170 smooth land!
//   2) When L3 mid-air breakfall or active custom roll owns the landing (<= 5.50m non-damage drop) -> routes to +0x06C3957
//      so ONLY the custom roll fires (ZERO vanilla auto-roll, ZERO double roll!).
extern "C" int __cdecl ShouldSkipVanillaAutoRollHelper(uint32_t air_esi) {
    if (g_cfg.enabled == 0) return 0;
    if (!ValidatePlayerHumanState(air_esi, nullptr, nullptr, 0x20u)) return 0;
    const float dh = g_st.drop_height;
    if (!std::isfinite(dh)) return 0;
    if (g_st.l3_landing_roll_ticks > 0 || g_st.y_breakfall_armed != 0 || g_st.roll_active > 0) {
        if (dh <= 5.50f) {
            if (g_cfg.log_actions != 0) {
                LogLine("[LAND_NOROLL] drop=%.2fm reason=custom_roll -> skip vanilla auto-roll",
                        static_cast<double>(dh));
            }
            return 1;
        }
        return 0;  // Tall damage drop (>5.5m): keep OnLand fall-damage calc; RouteSubmittedAliasHelper suppresses duplicate 0x010DD70B!
    }
    if (g_st.vault_land_smooth_f == 1u || g_st.vault_to_fall_f != 0) {
        const float max_vault_h = g_cfg.vault_land_height + 1.50f;
        if (dh >= -2.50f && dh <= max_vault_h + 0.01f) {
            g_st.vault_land_smooth_f = 1u;  // Ensure #170 right below (+0x06C39CB) also lands SMOOTH!
            if (g_cfg.log_actions != 0) {
                LogLine("[LAND_NOROLL] drop=%.2fm max=%.2fm reason=vault -> skip vanilla auto-roll",
                        static_cast<double>(dh), static_cast<double>(max_vault_h));
            }
            return 1;
        }
        g_st.vault_land_smooth_f = 0;
        g_st.vault_to_fall_f = 0;
    }
    // v5.38 ([A-23]): Impact-Momentum Keeper — moving LT/RT moderate drops (<= MomentumLandMaxHeight, default 4.75m)
    // skip vanilla >3.0m hard-drop brick-wall stop (0x010DD707) into +0x06C3957 -> #170 Arno crouch-shuffle landing!
    // v6.04 (Pass 90): Skip forward momentum-land if player is steering away/braking OR a sheer roof drop lies ahead!
    if (g_cfg.momentum_land_max_height > 0.0f && g_st.stick_pushed_f != 0 &&
        g_st.target_rank_mode != 0u && g_st.v4_vanilla_target_f == 0 &&
        dh >= -2.50f && dh <= g_cfg.momentum_land_max_height + 0.01f &&
        !IsLandingStickReorienting() && !IsLandingNearRoofEdgeDrop()) {
        g_st.momentum_land_smooth_f = 1u;
        if (g_cfg.log_actions != 0) {
            LogLine("[MOMENTUM_LAND] drop=%.2fm max=%.2fm mode=%s -> keep_momentum",
                    static_cast<double>(dh), static_cast<double>(g_cfg.momentum_land_max_height),
                    (g_st.target_rank_mode == 2u) ? "RT" : "LT");
        }
        return 1;
    }
    return 0;
}

// v4.55/v5.33/v5.38: Smooth Vault & Impact-Momentum Ground Landing @ +0x06C39CB (#170) — skips steep hard-land
// (0x6E9C702A / 0x6E9C7557) for ALL vault air-exits, custom rolls, AND moving LT/RT impact-momentum landings!
extern "C" int __cdecl CheckSmoothVaultLandingHelper(uint32_t air_esi) {
    if (g_cfg.enabled == 0) return 0;
    const bool custom_roll_owns = (g_st.l3_landing_roll_ticks > 0 || g_st.y_breakfall_armed != 0 || g_st.roll_active > 0);
    const bool vault_land = (g_st.vault_land_smooth_f == 1u || g_st.vault_to_fall_f != 0);
    const bool high_drop_cliff = std::isfinite(g_st.drop_height) && (g_st.drop_height >= 2.20f) && IsLandingNearRoofEdgeDrop();
    const bool land_brake = IsLandingStickReorienting() || high_drop_cliff;
    const bool momentum_land =
        !land_brake &&
        ((g_st.momentum_land_smooth_f != 0u) ||
         (g_cfg.momentum_land_max_height > 0.0f && g_st.stick_pushed_f != 0 &&
          g_st.target_rank_mode != 0u && g_st.v4_vanilla_target_f == 0 &&
          std::isfinite(g_st.drop_height) && g_st.drop_height >= -2.50f &&
          g_st.drop_height <= g_cfg.momentum_land_max_height + 0.01f));
    if (!custom_roll_owns && !vault_land && !momentum_land) return 0;
    if (!ValidatePlayerHumanState(air_esi, nullptr, nullptr, 0x20u)) return 0;
    const float dh = g_st.drop_height;
    const bool from_vault_smooth = (g_st.vault_land_smooth_f == 1u);
    g_st.vault_to_fall_f = 0;
    g_st.momentum_land_smooth_f = 0u;
    if (custom_roll_owns) {
        g_st.vault_land_smooth_f = 0;
        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_SMOOTH_LAND] drop=%.2fm custom_roll -> SMOOTH", static_cast<double>(dh));
        }
        return 1;
    }
    if (!vault_land && momentum_land) {
        g_st.vault_land_smooth_f = 0;
        if (g_cfg.log_actions != 0) {
            LogLine("[MOMENTUM_LAND] steep drop=%.2fm max=%.2fm -> SMOOTH_SHUFFLE",
                    static_cast<double>(dh), static_cast<double>(g_cfg.momentum_land_max_height));
        }
        return 1;
    }
    // v5.33: Keep exact VaultLandHeight (2.75m) for bare vault_to_fall_f, and VaultLandHeight + 1.50m (4.25m)
    // for vault_land_smooth_f (accounts for vault lip/apex height on carry & drop!).
    const float max_h = from_vault_smooth ? (g_cfg.vault_land_height + 1.50f) : g_cfg.vault_land_height;
    // v4.74: Negative drop_height (uphill/level vault landing) is NEVER a hard drop!
    const bool smooth = std::isfinite(dh) && (dh >= -2.50f) && (dh <= max_h + 0.01f);
    // v5.91 (Pass 77): Set vault_land_smooth_f=2u (handoff-only token) across the remaining 250 bytes of
    // HumanInAir::OnLand (+0x06C39CB -> +0x06C3B8C) when smooth==true so ShouldPlayCrouchShuffleLanding sees
    // from_vault==true (stops <2.60m vault drops from falling through to high_jump/high_drop!) without
    // re-arming #169/#170/#180 (which strictly check == 1u). Consumed in ShouldPlayCrouchShuffleLanding & ground tick.
    g_st.vault_land_smooth_f = smooth ? 2u : 0u;
    if (g_cfg.log_actions != 0) {
        LogLine("[VAULT_SMOOTH_LAND] drop=%.2fm max=%.2fm -> %s",
                static_cast<double>(dh), static_cast<double>(max_h), smooth ? "SMOOTH" : "HARD");
    }
    return smooth ? 1 : 0;
}

// v5.50 (Stage 1B-2b): Single-owner guard blocking mid-air HumanNSO rail/beam perch snaps
// at BOTH +0x06D24EA (#180: 0xFCB070 -> 0x2F3E9E0C -> c8=4) AND +0x06D2679 (#127: 0xACADA0 -> c8=3)
// so armed air-vaults (0x40000 rails/beams/chimneys), VAULT_CARRY_ARC, Flips, Force-Grab, Freeform,
// and mid-flight targeted jumps (Step-2 over rails/beams) NEVER snap into HumanNSO mid-air!
extern "C" int __cdecl ShouldBlockAirNsoSnapHelper(uint32_t air_esi) {
    if (g_cfg.enabled == 0) return 0;
    if (g_base != 0) {
        if (!ValidatePlayerHumanState(air_esi, nullptr, nullptr, 0x20u)) return 0;
    } else if (air_esi == 0u) {
        return 0;
    }
    if (g_st.forced_hang_enable != 0u || g_st.dive_beam_f != 0u || g_st.midair_dive_active != 0u ||
        g_st.freeform_enable != 0u || g_st.arc_is_vault_f != 0u || g_st.arc_flip_host_alias != 0u ||
        g_st.v4_air_vault_timing_ticks > 0u || g_st.vault_inner_ledge_f != 0u ||
        g_st.vault_to_fall_f != 0u || g_st.vault_land_smooth_f == 1u ||
        g_st.v4_native_vault_active_ticks > 0u || g_st.on_vault_f != 0u || g_st.roll_active != 0u) {
        return 1;
    }
    const bool rb_live_held = (g_st.raw_act[PAD_RB] != 0u);
    const bool lt_live_held = (g_st.raw_act[PAD_LT] != 0u) || (g_st.kbm[K_ALT] != 0u) || (g_st.kbm[K_F] != 0u);
    const bool rt_live_held = (g_st.raw_act[PAD_RT] != 0u) || (g_st.kbm[K_MB2] != 0u);
    const bool a_live_held  = (g_st.raw_act[PAD_A] != 0u) || (g_st.kbm[K_SPACE] != 0u);
    const bool trig_live_ok = ((lt_live_held != rt_live_held) || (g_st.last_trig_grace_ticks > 0u && g_st.last_trig_mode != 0u));
    if ((g_st.air_rb_fresh_f != 0u) && rb_live_held && trig_live_ok && !a_live_held) {
        return 1;
    }
    if (g_st.live_arc_active != 0u && g_st.live_arc_is_open == 0u) {
        const float t_tot = g_st.live_arc_d_s1 + g_st.live_arc_d_s2;
        if (t_tot > 0.05f && g_st.live_arc_elapsed < 0.85f * t_tot) {
            return 1;
        }
    }
    return 0;
}

// v5.46 (Stage 1B-1b): Bypass early HumanInAir::CheckArrival NSO bailout (+0x06D34CD -> +0x06D34E9)
// when mid-air RB vault is armed so NSO beams/chimneys/railings (0x40000 / 0x01) reach #177 (+0x06D3CB0) -> HumanVault!
extern "C" int __cdecl ShouldSkipAirNsoBailoutForVaultHelper(uint32_t air_esi) {
    if (g_cfg.enabled == 0) return 0;
    if (g_st.forced_hang_enable != 0 || g_st.on_vault_f != 0 || g_st.on_hide_f != 0 ||
        g_st.roll_active != 0 || g_st.freeform_enable != 0) {
        return 0;
    }
    if (g_base != 0) {
        if (!ValidatePlayerHumanState(air_esi, nullptr, nullptr, 0x20u)) return 0;
    } else if (air_esi == 0u) {
        return 0;
    }
    const bool rt_dive_armed = (g_st.arc_is_vault_f == 1u);
    const bool timing_armed = (g_st.v4_air_vault_timing_ticks > 0u);
    const bool rb_live_held = (g_st.raw_act[PAD_RB] != 0u);
    const bool lt_live_held = (g_st.raw_act[PAD_LT] != 0u) || (g_st.kbm[K_ALT] != 0u) || (g_st.kbm[K_F] != 0u);
    const bool rt_live_held = (g_st.raw_act[PAD_RT] != 0u) || (g_st.kbm[K_MB2] != 0u);
    const bool a_live_held  = (g_st.raw_act[PAD_A] != 0u) || (g_st.kbm[K_SPACE] != 0u);
    const bool trig_live_ok = ((lt_live_held != rt_live_held) || (g_st.last_trig_grace_ticks > 0u && g_st.last_trig_mode != 0u));
    const bool fresh_hold_armed = (g_st.air_rb_fresh_f != 0u) && rb_live_held && trig_live_ok && !a_live_held &&
                                  (g_st.dive_beam_f == 0u) && (g_st.midair_dive_active == 0u);
    return (rt_dive_armed || timing_armed || fresh_hold_armed) ? 1 : 0;
}

// v4.89 / v5.04 / v5.26: Free-Air -> HumanVault (ret 1) OR Mid-Air Dive -> Hang/Swing Grab (ret 2) @ HumanInAir::CheckArrival (+0x06D3CB0)
//   - Returns 1 -> native case 0x02 (+0x06D3CD8 -> HumanVault State 7, mode 0xC) on RB vault timing/fresh hold.
//   - Returns 2 (v5.26) -> native 0x80 Dive-to-Hang/Swing arrival (+0x06D3E0D) when midair_dive_active==1 or
//     forced_hang_enable==1 arrives at a grab-capable roof lip / parapet / beam / bar / pole (0x01/0x40000/0x1000)
//     with a real horizontal edge normal, preventing mid-air A->B dives from landing foot-first!
extern "C" int __cdecl ConvertAirArrivalToVaultHelper(uint32_t air_esi, uint8_t* frame_ebp, uint32_t arrival_mask) {
    if (g_cfg.enabled == 0 || !frame_ebp) return 0;
    if (arrival_mask != 0x01u && arrival_mask != 0x40000u && arrival_mask != 0x1000u && arrival_mask != 0x80u) return 0;
    if (g_st.on_vault_f != 0 || g_st.on_hide_f != 0 || g_st.roll_active != 0 || g_st.freeform_enable != 0) return 0;
    if (g_base != 0) {
        if (!ValidatePlayerHumanState(air_esi, nullptr, nullptr, 0x20u)) return 0;
    } else if (air_esi == 0u) {
        return 0;
    }

    // Validate live ParkourTarget* stored at [ebp - 0x20] (= arc_state + 0x290)
    const uint32_t tgt_u32 = *reinterpret_cast<const uint32_t*>(frame_ebp - 0x20);
    if (tgt_u32 == 0u) return 0;
    if (g_base != 0 && !IsSafeReadablePtr(tgt_u32, 0x60u)) return 0;
    const uint8_t* tgt = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(tgt_u32));
    const uint32_t sub50 = *reinterpret_cast<const uint32_t*>(tgt + 0x50);
    [[maybe_unused]] const uint32_t sub54 = *reinterpret_cast<const uint32_t*>(tgt + 0x54);
    const uint32_t raw_mask = *reinterpret_cast<const uint32_t*>(tgt + 0x58);

    const bool rt_dive_armed = (g_st.arc_is_vault_f == 1u);
    const uint8_t rt_dive_style = g_st.arc_vault_style;
    const bool timing_armed = (g_st.v4_air_vault_timing_ticks > 0u);
    const bool rb_live_held = (g_st.raw_act[PAD_RB] != 0u);
    const bool lt_live_held = (g_st.raw_act[PAD_LT] != 0u) || (g_st.kbm[K_ALT] != 0u) || (g_st.kbm[K_F] != 0u);
    const bool rt_live_held = (g_st.raw_act[PAD_RT] != 0u) || (g_st.kbm[K_MB2] != 0u);
    const bool a_live_held  = (g_st.raw_act[PAD_A] != 0u) || (g_st.kbm[K_SPACE] != 0u);
    const bool trig_live_ok = ((lt_live_held != rt_live_held) || (g_st.last_trig_grace_ticks > 0u && g_st.last_trig_mode != 0u));
    const bool fresh_hold_armed = (g_st.air_rb_fresh_f != 0u) && rb_live_held && trig_live_ok && !a_live_held &&
                                  (g_st.dive_beam_f == 0u) && (g_st.midair_dive_active == 0u);

    if (g_st.forced_hang_enable == 0 && (rt_dive_armed || timing_armed || fresh_hold_armed)) {
        bool geom_ok = ((raw_mask & (0x0800u | 0x4000u)) == 0u);
        if (geom_ok && !rt_dive_armed) {
            if (arrival_mask == 0x40000u) {
                // v5.46 (Stage 1B-1b): Accept all valid NSO beams/chimneys/sloped roofs (0x0800|0x4000 already excluded above).
                geom_ok = (sub50 == 0u || sub50 == 2u || sub50 == 4u || sub50 == 8u);
            } else if (arrival_mask == 0x01u) {
                geom_ok = (sub50 == 0u || sub50 == 2u || sub50 == 4u || sub50 == 8u || sub50 == 16u);
            } else if (arrival_mask == 0x1000u) {
                geom_ok = ((raw_mask & 0x200000u) == 0u);
            } else if (arrival_mask == 0x80u) {
                geom_ok = (sub50 == 2u);
            }
        }
        if (!geom_ok) {
#ifndef ACR_TESTER_BUILD
            if (timing_armed && g_cfg.log_actions != 0) {
                LogLine("[VAULT_AIR_ARRIVE_SKIP] mask=0x%X raw=0x%X sub50=%u sub54=%u",
                        arrival_mask, raw_mask, sub50, sub54);
            }
#endif
            return 0;
        }

        // v6.10 (Pass 95A): Reject sheer tall walls (>+2.15m without top/rail bits), deep drops (<-3.50m),
        // AND steep vertical plunges (live_dz < -1.50m with descent steeper than ~42 deg: -dz > 0.90 * horiz,
        // e.g. live v6.09 L1844 h=1.78m dz=-3.06m!) while preserving long shallow roof-to-roof leaps (h=4.80m dz=-3.00m)!
        const float live_dz = (g_st.live_arc_active != 0u) ? g_st.live_arc_ab_dz : 0.0f;
        const float live_h  = (g_st.live_arc_active != 0u) ? g_st.live_arc_ab_horiz : 0.0f;
        // v6.16 (Pass 95C-6): Never let bare rb_hold (fresh_hold_armed without timing_armed/rt_dive_armed) convert
        // a flat non-0x02 landing at the end of a VAULT_CARRY_ARC (arc_is_vault_f==2, live v6.15 L607 raw=0x1 dz=0.00m)
        // or a level non-0x02 surface into a phantom vault on flat feet!
        if (!rt_dive_armed && !timing_armed && fresh_hold_armed &&
            arrival_mask == 0x01u && (raw_mask & 0x02u) == 0u &&
            (g_st.arc_is_vault_f == 2u || g_st.live_arc_active == 0u || std::fabs(live_dz) < 0.25f)) {
            return 0;
        }
        const bool sheer_tall_wall = ((raw_mask & (0x01u | 0x02u | 0x1000u | 0x40000u)) == 0u) && (live_dz > 2.15f);
        const bool steep_plunge = (live_dz < -1.50f) && ((-live_dz) > (live_h * 0.90f));
        if (!rt_dive_armed && g_st.live_arc_active != 0u && (live_dz < -3.50f || steep_plunge || sheer_tall_wall)) return 0;

        uint8_t style = 0u;
        if (rt_dive_armed && rt_dive_style >= 1u && rt_dive_style <= 3u) {
            style = rt_dive_style;
        } else if (fresh_hold_armed && !timing_armed) {
            const bool x_live = (g_st.raw_act[PAD_X] != 0u) || (g_st.kbm[K_MB1] != 0u);
            const bool b_live = (g_st.raw_act[PAD_B] != 0u) || (g_st.kbm[K_E] != 0u) || (g_st.kbm[K_C] != 0u);
            const bool y_live = (g_st.raw_act[PAD_Y] != 0u);
            if (x_live) style = 1u;
            else if (b_live) style = 2u;
            else if (y_live) style = 3u;
        }
        if (style < 1u || style > 3u) {
            if (g_st.v4_vault_variant >= 1u && g_st.v4_vault_variant <= 3u) {
                style = g_st.v4_vault_variant;
            } else {
                g_st.v4_vault_rng_idx = static_cast<uint8_t>((g_st.v4_vault_rng_idx + 1u) % 3u);
                style = static_cast<uint8_t>(g_st.v4_vault_rng_idx + 1u);
            }
        }

        ResetPlayerFlipPlayRateAndArcState(g_st.pPlayerActionComp, true);
        ResetVaultWideFinishState(g_st.pPlayerActionComp);
        // v4.92: Entering HumanVault from a mid-air Flip clears trick_used_this_air so Stage-3 VAULT_EXIT_ARC
        // (and optional Flip->Vault->Flip chains) fire cleanly instead of being blocked by the prior air trick!
        g_st.trick_used_this_air = 0u;
        g_st.trick_intent_ticks = 0u;

        g_st.vault_entry_anim_var = style;
        g_st.vault_entry_anim_tick = g_st.tick_counter;
        g_st.v4_vault_variant = style;
        if (rt_dive_armed) g_st.v4_vault_entry_rt = 1u;
        else if (rt_live_held && !lt_live_held) g_st.v4_vault_entry_rt = 1u;
        else if (lt_live_held && !rt_live_held) g_st.v4_vault_entry_rt = 0u;
        g_st.v4_native_vault_active_ticks = 15u;
        g_st.vault_commit_pulse_f = 1u;

        g_st.v4_air_vault_timing_ticks = 0u;
        g_st.v4_air_vault_touchdown_f = 0u;
        g_st.v4_native_vault_armed_ticks = 0u;
        g_st.vault_enable = 0u;
        g_st.rt_vault_convert_f = 0u;
        g_st.air_rb_fresh_f = 0u;
        g_st.vault_chain_pending_ticks = 0u;
        g_st.vault_to_fall_f = 0u;

        if (g_cfg.log_actions != 0) {
            LogLine("[VAULT_AIR_ARRIVE] src=%s mask=0x%X raw=0x%X sub50=%u sub54=%u style=%u mode=%s dz=%+.2fm",
                    rt_dive_armed ? "rt_dive" : (timing_armed ? "timing" : "rb_hold"),
                    arrival_mask, raw_mask, sub50, sub54,
                    static_cast<unsigned>(style),
                    g_st.v4_vault_entry_rt ? "RT" : "LT",
                    static_cast<double>(live_dz));
        }
        return 1;
    }

    // v5.26 / v5.97 (Pass 83): Mid-Air A->B Force-Grab Dive Arrival Repath (0x01/0x1000 Foot -> 0x80 Native Hang/Swing!)
    // Strictly blocks 0x40000 sloped roof faces (live v5.96 L0297: 0x40000->0x80 clipped Ezio inside the roof and
    // dropped him through the building out of the map!) AND requires >=1.75m physical drop clearance below the lip
    // (zero grabs too close to the ground!).
    if ((g_st.midair_dive_active != 0u || g_st.forced_hang_enable != 0u) &&
        arrival_mask != 0x80u && arrival_mask != 0x40000u &&
        ((raw_mask & (0x0800u | 0x4000u | 0x40000u)) == 0u)) {
        const float tx = *reinterpret_cast<const float*>(tgt + 0x00);
        const float ty = *reinterpret_cast<const float*>(tgt + 0x04);
        const float tz = *reinterpret_cast<const float*>(tgt + 0x08);
        const float nx = *reinterpret_cast<const float*>(tgt + 0x30);
        const float ny = *reinterpret_cast<const float*>(tgt + 0x34);
        const float horiz_norm_sq = nx * nx + ny * ny;
        const float horiz_norm = std::isfinite(horiz_norm_sq) ? std::sqrt(horiz_norm_sq) : 0.0f;
        const bool grab_edge_ok =
            (horiz_norm > 0.25f) &&
            (sub50 == 2u || arrival_mask == 0x1000u || (raw_mask & (0x80u | 0x40u)) != 0u);
        bool floor_clear_ok = true;
        if (grab_edge_ok && arrival_mask != 0x1000u) {
            if (FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop()) {
                void* human_void = nullptr;
                bool can_probe = true;
                if (g_base != 0) {
                    can_probe = ValidatePlayerHumanPtr(g_st.pPlayerHuman);
                    human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(g_st.pPlayerHuman));
                }
                if (can_probe) {
                    alignas(16) const Vec4 lip = {tx, ty, tz, 1.0f};
                    alignas(16) const Vec4 out_dir = {nx / horiz_norm, ny / horiz_norm, 0.0f, 0.0f};
                    const float drop_below = fn_drop(human_void, nullptr, 0, &lip, &out_dir, 4.0f, 0.35f, 0.0f);
                    if (std::isfinite(drop_below) && drop_below > 0.05f && drop_below < 1.75f) {
                        floor_clear_ok = false;
                    }
                }
            }
        }
        if (grab_edge_ok && floor_clear_ok) {
            ResetPlayerFlipPlayRateAndArcState(g_st.pPlayerActionComp, true);
            if (g_cfg.log_actions != 0) {
                LogLine("[MIDAIR_DIVE_ARRIVE] mask=0x%X->0x80 raw=0x%X sub50=%u sub54=%u nxy=%.2f",
                        arrival_mask, raw_mask, sub50, sub54,
                        static_cast<double>(horiz_norm));
            }
            return 2;
        }
    }
    return 0;
}

extern "C" void __cdecl ApplyVaultCoordsHelper(float* dst_xmm2_out, const uint8_t* eax_struct) {
    if (!dst_xmm2_out || !eax_struct) return;
    std::memcpy(dst_xmm2_out, eax_struct + 0x30, 16);
    const uint8_t ctx = g_st.coords_context;
    const uint8_t cm = g_st.coords_mod_f;
    g_st.coords_mod_f = 0;
    g_st.coords_context = 0;
    if (cm == 0 || g_cfg.enabled == 0 || g_st.v4_vanilla_target_f != 0 || g_st.freeform_enable != 0) {
        return;
    }

    // v5.66: Single-owner SM0 AABB resolver for Swing (ctx=1), Wall-Eject (ctx=3), & NSO/Roof (ctx=4)
    if (ctx == 1u || ctx == 3u || ctx == 4u) {
        ApplyPlayerSearchBoxes(SBOX_COORDS, ctx, false);
    }

    float aim_dx = 0.0f, aim_dy = 1.0f;
    ComputeUnitAim2D(&aim_dx, &aim_dy);
    float dist_shift = 0.0f;
    float z_shift = 0.0f;

    if (ctx == 1u) {
        // Free-Hang Swing (+0x16FE33C with on_vault_f == 0)
        if (g_st.swing_horse_flip_perch_latch != 0) {
            // v4.13 (LT|RT)+Y Tap Horse Flip Perch: keep search centered directly on the current bar above Ezio's hands!
            dist_shift = 0.0f;
            z_shift = 0.45f;
        } else if (g_cfg.parkour_context != 0 && g_st.live_cam_band == CAM_BAND_UP) {
            // v4.37/v4.41 Close/High Swing-to-Swing fix: ZERO forward shift on CAM_BAND_UP (no 0..1.65m blind spot!),
            // while keeping vertical lift (+0.55m RT / SwingFarHeight LT) so higher bars > +2.40m appear (live s=148..154)!
            dist_shift = 0.0f;
            z_shift = (g_st.target_rank_mode == 2) ? std::max(g_cfg.swing_far_height, 0.55f) : g_cfg.swing_far_height;
        } else if (g_cfg.parkour_context != 0 && g_st.target_rank_mode == 2 && g_st.stick_parkour_pushed_f != 0) {
            dist_shift = g_cfg.swing_far_dist;
            z_shift = g_cfg.swing_far_height;
        }
        g_st.self_swing_f = 0;
    } else if (ctx == 2u) {
        // v4.60: Phase-2 Native 0x02 Passover Hub Query Shift — RT vs LT x Camera Pitch Relativity!
        //   Also preserves live RT/LT momentum on vault_jump_interrupt_f so Action 8 finds real jump targets!
        const bool v_is_rt = (g_st.vault_landing_far_f != 0) ||
                             (g_st.vault_jump_interrupt_f != 0 &&
                              (g_st.target_rank_mode == 2u || g_st.vault_landing_far_enable != 0));
        const bool v_is_lt = (!v_is_rt) &&
                             (g_st.vault_landing_low_f != 0 || g_st.vault_jump_interrupt_f != 0);
        float zmin = g_cfg.cam_down_box_min_z;
        if (zmin < -11.00f) zmin = -11.00f;
        if (zmin > -5.00f) zmin = -5.00f;
        if (v_is_rt) {
            // v4.73: Trim excessive RT Phase-2 forward query shift (+0.45m -> +0.15m FWD, +0.25m -> +0.10m UP, +0.20m -> +0.00m DOWN)
            if (g_st.live_cam_band == CAM_BAND_UP) {
                dist_shift = g_cfg.vault_landing_far_dist + 0.10f;
                z_shift = g_cfg.vault_landing_far_height + 0.20f;
                g_st.down_box_min = {-1.00f, 0.15f, -5.00f, 0.0f};
                g_st.down_box_expand_f = 1;
                g_st.up_box_max = {1.00f, 6.80f, 3.20f, 0.0f};
                g_st.up_box_expand_f = 1;
            } else if (g_st.live_cam_band == CAM_BAND_DOWN) {
                dist_shift = g_cfg.vault_landing_far_dist;
                z_shift = -0.50f;
                g_st.down_box_min = {-1.00f, 0.15f, zmin, 0.0f};
                g_st.down_box_expand_f = 1;
                g_st.up_box_expand_f = 0;
            } else {
                dist_shift = g_cfg.vault_landing_far_dist + 0.15f;
                z_shift = g_cfg.vault_landing_far_height;
                g_st.down_box_min = {-1.00f, 0.15f, -5.00f, 0.0f};
                g_st.down_box_expand_f = 1;
                g_st.up_box_max = {1.00f, 6.80f, 2.60f, 0.0f};
                g_st.up_box_expand_f = 1;
            }
        } else if (v_is_lt) {
            if (g_st.live_cam_band == CAM_BAND_UP) {
                dist_shift = g_cfg.vault_landing_low_dist;
                z_shift = 0.15f;
                g_st.down_box_min = {-1.00f, 0.15f, -5.00f, 0.0f};
                g_st.down_box_expand_f = 1;
                g_st.up_box_max = {1.00f, 4.00f, 2.20f, 0.0f};
                g_st.up_box_expand_f = 1;
            } else if (g_st.live_cam_band == CAM_BAND_DOWN) {
                dist_shift = g_cfg.vault_landing_low_dist - 0.15f;
                z_shift = -0.90f;
                g_st.down_box_min = {-1.00f, 0.15f, zmin, 0.0f};
                g_st.down_box_expand_f = 1;
                g_st.up_box_expand_f = 0;
            } else {
                dist_shift = g_cfg.vault_landing_low_dist;
                z_shift = g_cfg.vault_landing_low_height;
                g_st.down_box_min = {-1.00f, 0.15f, -5.00f, 0.0f};
                g_st.down_box_expand_f = 1;
            }
        }
        g_st.vault_landing_far_f = 0;
        g_st.vault_landing_low_f = 0;
    } else if (ctx == 4u) {
        // NSO Idle (+0x1705429), NSO Run (+0x1703FF5), & Roof-Edge (+0x079DAE9)
        if (g_st.self_swing_f == 1 && g_cfg.swing_coords != 0) {
            dist_shift = g_cfg.self_swing_dist;
            z_shift = g_cfg.self_swing_height;
            g_st.self_swing_f = 0;
        }
    }

    dst_xmm2_out[0] += aim_dx * dist_shift;
    dst_xmm2_out[1] += aim_dy * dist_shift;
    dst_xmm2_out[2] += z_shift;
    g_st.last_xmm2_out = {dst_xmm2_out[0], dst_xmm2_out[1], dst_xmm2_out[2], 1.0f};
    g_st.last_qshift_d = dist_shift;
    g_st.last_qshift_h = z_shift;
    g_st.last_qshift_tick = g_st.tick_counter;
}

extern "C" void __cdecl GetGroundQueryOriginHelper(uint32_t* saved_eax_slot, const uint8_t* esi, const uint8_t* ebp, int /*is_autostep*/, uint32_t* search_mode_slot = nullptr) {
    g_st.rt_block1_expand_f = 0;
    g_st.rt_block1_multi_f = 0;
    g_st.down_box_expand_f = 0;
    g_st.up_box_expand_f = 0;
    if (!saved_eax_slot || !ebp) return;
    const uint8_t* orig_ptr = ebp - 0xB0;
    *saved_eax_slot = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(orig_ptr));
    if (!esi || g_st.pEntity == 0) return;
    const uint32_t human = *reinterpret_cast<const uint32_t*>(esi + 0x394);
    if (human == 0) return;
    if (g_base != 0 && IsBadReadPtr(reinterpret_cast<const void*>(static_cast<uintptr_t>(human)), 0x10u) != 0) return;
    const uint32_t ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human) + 0x0Cu);
    if (ent != g_st.pEntity) return;
    g_st.last_qshift_d = 0.0f;
    g_st.last_qshift_h = 0.0f;
    g_st.last_qshift_tick = g_st.tick_counter;
    if (g_cfg.enabled == 0 || g_cfg.parkour_context == 0 || g_st.v4_vanilla_target_f != 0 || g_st.freeform_enable != 0) return;

    // v4.28/v4.29/v5.67/v5.94: Force Low-Profile short-hop spatial query (search_mode=1: 0.5..4.2m AABB + 4-pt trajectory)
    // on BOTH explicit LT+DOWN (lt_edge_mode==1) AND passive LT+DOWN (target_rank_mode==1 && CAM_BAND_DOWN && !FG)
    // so LT naturally finds close high-to-low beams/ledges without leaking lt_edge_mode into untargeted open jumps!
    const bool lt_down_query_sm1 = (g_st.lt_edge_mode == 1u) ||
                                   (g_st.target_rank_mode == 1u && g_st.live_cam_band == CAM_BAND_DOWN &&
                                    g_st.forced_hang_enable == 0u && g_st.on_vault_f == 0u);
    if (search_mode_slot != nullptr && lt_down_query_sm1 &&
        (*search_mode_slot == 0u || *search_mode_slot == 2u)) {
        *search_mode_slot = 1u;
    }
    // v5.66: Single-owner SM4/SM0/SM1 AABB resolver (passive Block-1 stays vanilla 2.0m x 1.3m; explicit A/B/RB/LB expands!)
    ApplyPlayerSearchBoxes(SBOX_GROUND, 0u, search_mode_slot != nullptr && *search_mode_slot == 4u);

    // v4.29/v5.67: Only active non-zero ground origin lift is LT + CAM_BAND_UP vertical-only +0.35m Z!
    if (g_st.forced_hang_enable != 0 || g_st.dive_beam_far_enable != 0 ||
        g_st.target_rank_mode != 1 || g_st.on_vault_f != 0 ||
        g_st.lt_edge_mode != 3u || g_st.stick_parkour_pushed_f == 0 || g_st.wall_entry_active_f != 0) {
        return;
    }
    constexpr float height = 0.35f;
    std::memcpy(&g_st.ground_query_origin, orig_ptr, 16);
    g_st.ground_query_origin.z += height;
    *saved_eax_slot = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g_st.ground_query_origin));
    g_st.last_qshift_d = 0.0f;
    g_st.last_qshift_h = height;
    g_st.last_qshift_tick = g_st.tick_counter;
}

extern "C" void __cdecl GetNsoQueryOriginHelper(uint32_t* saved_eax_slot, const uint8_t* esi, const uint8_t* ebp, int neg_ebp_off) {
    g_st.rt_block1_expand_f = 0;
    g_st.rt_block1_multi_f = 0;
    g_st.down_box_expand_f = 0;
    g_st.up_box_expand_f = 0;
    if (!saved_eax_slot || !ebp) return;
    const uint8_t* orig_ptr = ebp - neg_ebp_off;
    *saved_eax_slot = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(orig_ptr));
    if (!esi || g_st.pEntity == 0) return;
    const uint32_t human = *reinterpret_cast<const uint32_t*>(esi + 0xF4);
    if (human == 0) return;
    if (g_base != 0 && IsBadReadPtr(reinterpret_cast<const void*>(static_cast<uintptr_t>(human)), 0x10u) != 0) return;
    const uint32_t ent = *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(human) + 0x0Cu);
    if (ent != g_st.pEntity) return;
    g_st.last_qshift_d = 0.0f;
    g_st.last_qshift_h = 0.0f;
    g_st.last_qshift_tick = g_st.tick_counter;
    if (g_cfg.enabled == 0 || g_cfg.parkour_context == 0 || g_st.v4_vanilla_target_f != 0 || g_st.freeform_enable != 0) return;

    // v5.66: Single-owner SM4/SM0 AABB resolver for HumanNSO::Run & Perch
    ApplyPlayerSearchBoxes(SBOX_NSO, 0u, true);

    // v4.29/v5.67: Only active non-zero NSO origin lift is LT + CAM_BAND_UP vertical-only +0.35m Z!
    if (g_st.forced_hang_enable != 0 || g_st.dive_beam_far_enable != 0 ||
        g_st.target_rank_mode != 1 || g_st.on_vault_f != 0 ||
        g_st.lt_edge_mode != 3u || g_st.stick_parkour_pushed_f == 0 || g_st.wall_entry_active_f != 0) {
        return;
    }
    constexpr float height = 0.35f;
    std::memcpy(&g_st.ground_query_origin, orig_ptr, 16);
    g_st.ground_query_origin.z += height;
    *saved_eax_slot = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(&g_st.ground_query_origin));
    g_st.last_qshift_d = 0.0f;
    g_st.last_qshift_h = height;
    g_st.last_qshift_tick = g_st.tick_counter;
}

extern "C" void __cdecl SyncPlayerGroundAimHelper(uint8_t* human_ecx) {
    if (!human_ecx || g_st.pEntity == 0) return;
    if (g_base != 0 && IsBadReadPtr(human_ecx, 0x23D0u) != 0) return;
    const uint32_t ent = *reinterpret_cast<const uint32_t*>(human_ecx + 0x0Cu);
    if (ent != g_st.pEntity) return;
    if (g_cfg.enabled == 0 || g_cfg.parkour_context == 0 || g_st.target_rank_mode == 0 || g_st.v4_vanilla_target_f != 0) {
        return;
    }
    const float stick_mag = *reinterpret_cast<const float*>(human_ecx + 0x2398u);
    if (stick_mag > 0.75f) return;  // v5.66: Never overwrite [Human+0x890] during full-stick movement (preserves native 360 body rotation!)
    Vec4* aim890 = reinterpret_cast<Vec4*>(human_ecx + 0x890u);
    if (stick_mag >= g_cfg.target_stick_min) {
        const Vec4* cam_dir = reinterpret_cast<const Vec4*>(human_ecx + 0x23A0u);
        float dx = cam_dir->x;
        float dy = cam_dir->y;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len <= 1e-4f) {
            const Vec4* raw_dir = reinterpret_cast<const Vec4*>(human_ecx + 0x23C0u);
            dx = raw_dir->x;
            dy = raw_dir->y;
            len = std::sqrt(dx * dx + dy * dy);
        }
        if (len > 1e-4f) {
            aim890->x = dx / len;
            aim890->y = dy / len;
            aim890->z = 0.0f;
            aim890->w = 0.0f;
        }
    } else {
        *aim890 = {0.0f, 0.0f, 0.0f, 0.0f};
    }
}

// ---------------------------------------------------------------------------
// 3. Chosen Target Capture & Restored RT Open-Jump / Eject / Swing Boost (+0x062DB23)
// ---------------------------------------------------------------------------
extern "C" void __cdecl CaptureTargetHelper(uint8_t* edi, const uint8_t* ebx = nullptr) {
    if (!edi) return;
    if (ebx != nullptr) {
        const uint32_t ret_va = *reinterpret_cast<const uint32_t*>(ebx + 4u);
        const uint32_t ret_rva = (g_base != 0) ? (ret_va - static_cast<uint32_t>(g_base)) : ret_va;
        if (ret_rva == 0x0BB3B59u) {
            const uint8_t* caller_ebx = *reinterpret_cast<const uint8_t* const*>(ebx + 0u);
            const uintptr_t origin_mat = caller_ebx ? *reinterpret_cast<const uintptr_t*>(caller_ebx + 8u) : 0u;
            bool is_player = (g_st.pEntity == 0);
            const Vec4* start_v = nullptr;
            if (g_st.pEntity != 0) {
                if (origin_mat == 0u || (g_base != 0 && IsBadReadPtr(reinterpret_cast<const void*>(origin_mat), 0x40u) != 0)) {
                    return;
                }
                start_v = reinterpret_cast<const Vec4*>(origin_mat + 0x30u);
                const bool has_pc = (std::fabs(g_st.player_coords.x) + std::fabs(g_st.player_coords.y) + std::fabs(g_st.player_coords.z)) > 1e-4f;
                const float pdx = start_v->x - g_st.player_coords.x;
                const float pdy = start_v->y - g_st.player_coords.y;
                const float pdz = start_v->z - g_st.player_coords.z;
                is_player = (origin_mat == static_cast<uintptr_t>(g_st.pEntity) + 0x10u) ||
                            (has_pc && (pdx * pdx + pdy * pdy + pdz * pdz < 0.36f));
                if (!is_player) return;
            }
            // v5.96 (Pass 82): Count committed Force-Foot sheer-wall jumps exactly once per launch (max 3 -> 4th grabs!).
            if (is_player && g_st.wall_ff_promoted_pending_f != 0u) {
                g_st.wall_ff_promoted_pending_f = 0u;
                if (g_st.wall_ff_chain_count < 3u) ++g_st.wall_ff_chain_count;
            }

            if (g_st.pEntity != 0 && is_player && start_v != nullptr &&
                g_cfg.enabled != 0 && g_cfg.parkour_context != 0 &&
                g_st.v4_vanilla_target_f == 0 && g_st.freeform_enable == 0 &&
                g_st.trick_intent_ticks == 0 && g_st.trick_takeoff_ticks == 0 &&
                g_st.force_untargeted_flat_flip_f == 0 && g_st.on_vault_f == 0) {
                const Vec4* norm = reinterpret_cast<const Vec4*>(edi + 0x10u);
                const bool is_untargeted = (std::fabs(norm->x) + std::fabs(norm->y) + std::fabs(norm->z)) <= 1e-4f;
                if (is_untargeted && (g_st.target_rank_mode == 1u || g_st.target_rank_mode == 2u)) {
                    Vec4* pos = reinterpret_cast<Vec4*>(edi + 0x00u);
                    const float dx = pos->x - start_v->x;
                    const float dy = pos->y - start_v->y;
                    const float horiz = std::sqrt(dx * dx + dy * dy);
                    if (horiz >= 1.50f) {
                        const float ux = dx / horiz;
                        const float uy = dy / horiz;
                        float d_shift = 0.0f;
                        float z_shift = 0.0f;
                        bool apply_shift = false;

                        if (g_st.on_hang_f != 0 && g_st.on_hang_free_f != 0 && g_st.target_rank_mode == 2u) {
                            // Restored RT Free-Hang Swing Reach Boost!
                            d_shift = g_cfg.swing_far_dist * 0.50f;
                            z_shift = g_cfg.swing_far_height * 0.50f;
                            apply_shift = (std::fabs(d_shift) > 0.01f || std::fabs(z_shift) > 0.01f);
                        }

                        if (apply_shift) {
                            const float new_horiz = horiz + d_shift;
                            pos->x += ux * d_shift;
                            pos->y += uy * d_shift;
                            pos->z += z_shift;
                            if (FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop()) {
                                if (ValidatePlayerHumanPtr(g_st.pPlayerHuman)) {
                                    alignas(16) Vec4 start_aligned = *start_v;
                                    alignas(16) Vec4 fwd_aligned = {ux, uy, 0.0f, 0.0f};
                                    const float drop_dest = fn_drop(
                                        reinterpret_cast<void*>(static_cast<uintptr_t>(g_st.pPlayerHuman)),
                                        nullptr, 0, &start_aligned, &fwd_aligned, 8.0f, new_horiz, 0.0f);
                                    if (std::isfinite(drop_dest) && drop_dest >= -2.50f && drop_dest < 7.50f) {
                                        const float floor_z = start_aligned.z - drop_dest;
                                        if (pos->z < floor_z) pos->z = floor_z;
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    std::memcpy(&g_st.target_norm, edi + 0x10, 16);
    const float nsum = std::fabs(g_st.target_norm.x) + std::fabs(g_st.target_norm.y) + std::fabs(g_st.target_norm.z);
    g_st.has_locked_target = (nsum > 1e-4f) ? 1 : 0;
    g_st.last_target_tick = g_st.tick_counter;
}

// ---------------------------------------------------------------------------
// 4. SolveParkourTarget Entry & Clean v4.0 Unified Ranker (+0x158FF50 / +0x1590419)
// ---------------------------------------------------------------------------
extern "C" void __cdecl OnEnterSolveParkourTargetHelper(const uint8_t* ebx) {
    g_st.cand_passed_bits[0] = 0;
    g_st.cand_passed_bits[1] = 0;
    g_st.cand_passed_bits[2] = 0;
    g_st.cand_passed_bits[3] = 0;
    g_st.solve_is_player_f = 0;
    g_st.rt_vault_convert_f = 0;
    g_st.rt_block1_expand_f = 0;
    g_st.rt_block1_multi_f = 0;
    g_st.down_box_expand_f = 0;
    if (!ebx || g_st.pEntity == 0) return;
    const uint8_t* origin_mat = *reinterpret_cast<const uint8_t* const*>(ebx + 0x0Cu);
    if (!origin_mat) return;
    if (g_base != 0 && IsBadReadPtr(origin_mat, 0x40u) != 0) return;
    bool is_player = (reinterpret_cast<uintptr_t>(origin_mat) == static_cast<uintptr_t>(g_st.pEntity) + 0x10u) ||
                     (origin_mat == reinterpret_cast<const uint8_t*>(&g_st.ground_query_origin));
    if (!is_player) {
        const Vec4* ov = reinterpret_cast<const Vec4*>(origin_mat + 0x30u);
        const bool has_pc = (std::fabs(g_st.player_coords.x) + std::fabs(g_st.player_coords.y) + std::fabs(g_st.player_coords.z)) > 1e-4f;
        if (has_pc) {
            const float dx = ov->x - g_st.player_coords.x;
            const float dy = ov->y - g_st.player_coords.y;
            const float dz = ov->z - g_st.player_coords.z;
            if (dx * dx + dy * dy + dz * dz < 0.09f) is_player = true;
        }
        if (!is_player) {
            const bool has_xm = (std::fabs(g_st.last_xmm2_out.x) + std::fabs(g_st.last_xmm2_out.y) + std::fabs(g_st.last_xmm2_out.z)) > 1e-4f;
            if (has_xm) {
                const float dx2 = ov->x - g_st.last_xmm2_out.x;
                const float dy2 = ov->y - g_st.last_xmm2_out.y;
                const float dz2 = ov->z - g_st.last_xmm2_out.z;
                if (dx2 * dx2 + dy2 * dy2 + dz2 * dz2 < 0.09f) is_player = true;
            }
        }
        if (!is_player) {
            const bool has_gq = (std::fabs(g_st.ground_query_origin.x) + std::fabs(g_st.ground_query_origin.y) + std::fabs(g_st.ground_query_origin.z)) > 1e-4f;
            if (has_gq) {
                const float dx3 = ov->x - g_st.ground_query_origin.x;
                const float dy3 = ov->y - g_st.ground_query_origin.y;
                const float dz3 = ov->z - g_st.ground_query_origin.z;
                if (dx3 * dx3 + dy3 * dy3 + dz3 * dz3 < 0.09f) is_player = true;
            }
        }
    }
    if (!is_player) return;
    g_st.solve_is_player_f = 1;
}

extern "C" void __cdecl RecordConvertedPoleHelper(const uint8_t* ebp) {
    if (!ebp) return;
    const Vec4* pos = reinterpret_cast<const Vec4*>(ebp - 0x120);
    if (!std::isfinite(pos->x) || !std::isfinite(pos->y) || !std::isfinite(pos->z)) return;
    const uint32_t now = g_st.tick_counter;
    for (int i = 0; i < 16; ++i) {
        if (g_st.converted_pole_valid[i] != 0 && now >= g_st.converted_pole_tick[i] &&
            (now - g_st.converted_pole_tick[i]) <= 2u) {
            const float dx = pos->x - g_st.converted_pole_pos[i].x;
            const float dy = pos->y - g_st.converted_pole_pos[i].y;
            const float dz = pos->z - g_st.converted_pole_pos[i].z;
            if (dx * dx + dy * dy + dz * dz <= 0.01f) {
                g_st.converted_pole_tick[i] = now;
                return;
            }
        }
    }
    const uint8_t slot = static_cast<uint8_t>(g_st.converted_pole_head & 15u);
    g_st.converted_pole_pos[slot] = *pos;
    g_st.converted_pole_tick[slot] = now;
    g_st.converted_pole_valid[slot] = 1u;
    g_st.converted_pole_head = static_cast<uint8_t>((slot + 1u) & 15u);
}

static bool IsConvertedSwingPolePos(float wx, float wy, float wz) {
    const uint32_t now = g_st.tick_counter;
    for (int i = 0; i < 16; ++i) {
        if (g_st.converted_pole_valid[i] == 0) continue;
        if (now < g_st.converted_pole_tick[i] || (now - g_st.converted_pole_tick[i]) > 2u) continue;
        const float dx = wx - g_st.converted_pole_pos[i].x;
        const float dy = wy - g_st.converted_pole_pos[i].y;
        const float dz = wz - g_st.converted_pole_pos[i].z;
        if (dx * dx + dy * dy + dz * dz <= 0.25f * 0.25f) return true;
    }
    return false;
}

static uint32_t ResolveFallbackMask_158F9F0(uint32_t m) {
    if (m & 0x80000u) return 0x80000u;
    if (m & 0x4000u)  return 0x4000u;
    if (m & 0x8000u)  return 0x8000u;
    if (m & 0x10000u) return 0x10000u;
    if (m & 0x200000u) return 0x200000u;
    if (m & 0x100u)   return 0x100u;
    if (m & 0x200u)   return 0x200u;
    if (m & 0x400u)   return 0x400u;
    if (m & 0x1000u)  return 0x1000u;
    if (m & 0x40000u) return 0x40000u;
    if (m & 0x01u)    return 0x01u;
    if (m & 0x2000u)  return 0x2000u;
    if (m & 0x02u)    return 0x02u;
    if (m & 0x04u)    return 0x04u;
    if (m & 0x08u)    return 0x08u;
    if (m & 0x40u)    return 0x40u;
    return (m & 0x80u) ? 0x80u : 0x01u;
}

static bool IsFootMask(uint32_t m) {
    return m == 0x01u || m == 0x02u || m == 0x1000u || m == 0x200000u || m == 0x40000u;
}

static bool IsGrabMask(uint32_t m) {
    return m == 0x80u || m == 0x40u;
}

// v4.24 Pass 2: Explicit Height-Level Calculator (dz vs horiz) for LT/RT vertical permissions & steep-object handling
enum HeightLevel : uint8_t {
    HLEVEL_DEEP_DROP  = 0,  // dz <  -1.35m (hard drop / lower roof / street)
    HLEVEL_STEP_DOWN  = 1,  // -1.35m <= dz <  -0.45m (controlled step-down / awning drop)
    HLEVEL_LEVEL      = 2,  // -0.45m <= dz <= +0.55m (same roof / level across-gap)
    HLEVEL_STEP_UP    = 3,  // +0.55m <  dz <  +1.65m (or gentle slope < 38 deg up to +2.25m)
    HLEVEL_HIGH_STEEP = 4   // dz >= +1.65m with steep slope >= 38 deg (high height, short distance), OR any dz >= +2.25m
};

static HeightLevel ClassifyHeightLevel(float horiz, float dz, float* out_slope_deg = nullptr) {
    const float h_eff = (horiz > 0.25f) ? horiz : 0.25f;
    const float slope_deg = std::atan2(dz, h_eff) * 57.2957795f;
    if (out_slope_deg) *out_slope_deg = slope_deg;
    if (dz < -1.35f) return HLEVEL_DEEP_DROP;
    if (dz < -0.45f) return HLEVEL_STEP_DOWN;
    if (dz <= 0.55f) return HLEVEL_LEVEL;
    if (dz >= 2.25f || (dz >= 1.65f && slope_deg >= 38.0f)) return HLEVEL_HIGH_STEEP;
    return HLEVEL_STEP_UP;
}

[[maybe_unused]] static const char* HeightLevelStr(HeightLevel hl) {
    switch (hl) {
        case HLEVEL_DEEP_DROP:  return "DD";
        case HLEVEL_STEP_DOWN:  return "SD";
        case HLEVEL_LEVEL:      return "LV";
        case HLEVEL_STEP_UP:    return "SU";
        case HLEVEL_HIGH_STEEP: return "HS";
        default:                return "??";
    }
}

struct WorldCensusRow {
    int32_t idx;
    uint8_t eng_pass;
    uint32_t raw_mask;
    uint32_t out_mask;
    uint32_t sub50;
    uint32_t sub54;
    float h;
    float dz;
    float dist3d;
    float fwd;
    float lat;
    float ang_deg;
    float slope_deg;
    HeightLevel hlevel;
    float nlen;
    float dot_aim;
    float dot_dir;
    float eff_reach;
    const char* status;
    int32_t tier;
    float score;
};

static WorldCensusRow s_census_rows[128] = {};

#ifdef ACR_TESTER_BUILD
static inline void FlushWorldCensusSolve(uint8_t, uint32_t, bool, const char*,
                                         float, const char*, float, float,
                                         float, float, float, int32_t, int32_t,
                                         int32_t, uint32_t) {}
#else
static float SafeFiniteF(float v) {
    return std::isfinite(v) ? v : 0.0f;
}

static void FlushWorldCensusSolve(uint8_t ctx, uint32_t caller_rva, bool is_rt, const char* mods_str,
                                  float cam_eff, const char* band_str, float qshift_d, float qshift_h,
                                  float px, float py, float pz, int32_t limit, int32_t valid_cnt,
                                  int32_t final_win_idx, uint32_t final_win_mask) {
    if (g_cfg.log_world_census == 0 || !g_census_path[0] || limit <= 0 || g_st.census_solve_seq >= 25000u) return;
    const uint32_t min_ticks = (g_cfg.world_census_min_ticks > 2)
        ? static_cast<uint32_t>(g_cfg.world_census_min_ticks) : 2u;
    const int32_t gx = static_cast<int32_t>(std::floor(SafeFiniteF(px) * 2.0f));
    const int32_t gy = static_cast<int32_t>(std::floor(SafeFiniteF(py) * 2.0f));
    const int32_t gz = static_cast<int32_t>(std::floor(SafeFiniteF(pz) * 2.0f));
    uint32_t chash = (static_cast<uint32_t>(ctx) << 28) ^ (static_cast<uint32_t>(is_rt ? 1u : 0u) << 27) ^
                     (caller_rva * 2654435761u) ^ (static_cast<uint32_t>(limit) << 16) ^
                     (static_cast<uint32_t>(valid_cnt) << 8) ^ static_cast<uint32_t>(final_win_idx & 0xFF) ^
                     (final_win_mask * 37u) ^ (static_cast<uint32_t>(gx) * 73856093u) ^
                     (static_cast<uint32_t>(gy) * 19349663u) ^ (static_cast<uint32_t>(gz) * 83492791u);
    const uint32_t dt_ticks = (g_st.tick_counter >= g_st.last_census_tick)
        ? (g_st.tick_counter - g_st.last_census_tick) : min_ticks;
    const bool first_row = (g_st.census_solve_seq == 0u);
    const bool changed = (chash != g_st.last_census_hash);
    if (!first_row && !(changed && dt_ticks >= 2u) && dt_ticks < min_ticks) {
        return;
    }
    if (g_st.census_header_written == 0) {
        EnsureWorldCensusHeader(true);
    }
    FILE* f = std::fopen(g_census_path, "a");
    if (!f) return;
    const uint32_t solve_id = ++g_st.census_solve_seq;
    g_st.last_census_tick = g_st.tick_counter;
    g_st.last_census_hash = chash;
    for (int32_t i = 0; i < limit; ++i) {
        const WorldCensusRow& r = s_census_rows[i];
        const char* st = (r.status != nullptr) ? r.status : "REJ_UNKNOWN";
        std::fprintf(
            f,
            "%u,%u,%u,0x%07X,%s,%s,%.1f,%s,%.2f,%.2f,%.2f,%.2f,%.2f,"
            "%d,%d,%u,0x%X,0x%X,0x%X,0x%X,%.2f,%.2f,%.2f,%.2f,%.2f,%.1f,"
            "%.1f,%s,%.2f,%.2f,%.2f,%.2f,%s,%d,%.2f,%d,0x%X\n",
            static_cast<unsigned>(solve_id),
            static_cast<unsigned>(g_st.tick_counter),
            static_cast<unsigned>(ctx),
            static_cast<unsigned>(caller_rva),
            is_rt ? "RT" : "LT",
            mods_str,
            static_cast<double>(SafeFiniteF(cam_eff)),
            band_str,
            static_cast<double>(SafeFiniteF(qshift_d)),
            static_cast<double>(SafeFiniteF(qshift_h)),
            static_cast<double>(SafeFiniteF(px)),
            static_cast<double>(SafeFiniteF(py)),
            static_cast<double>(SafeFiniteF(pz)),
            r.idx,
            limit,
            static_cast<unsigned>(r.eng_pass),
            static_cast<unsigned>(r.raw_mask),
            static_cast<unsigned>(r.out_mask),
            static_cast<unsigned>(r.sub50),
            static_cast<unsigned>(r.sub54),
            static_cast<double>(SafeFiniteF(r.h)),
            static_cast<double>(SafeFiniteF(r.dz)),
            static_cast<double>(SafeFiniteF(r.dist3d)),
            static_cast<double>(SafeFiniteF(r.fwd)),
            static_cast<double>(SafeFiniteF(r.lat)),
            static_cast<double>(SafeFiniteF(r.ang_deg)),
            static_cast<double>(SafeFiniteF(r.slope_deg)),
            HeightLevelStr(r.hlevel),
            static_cast<double>(SafeFiniteF(r.nlen)),
            static_cast<double>(SafeFiniteF(r.dot_aim)),
            static_cast<double>(SafeFiniteF(r.dot_dir)),
            static_cast<double>(SafeFiniteF(r.eff_reach)),
            st,
            r.tier,
            static_cast<double>(SafeFiniteF(r.score)),
            final_win_idx,
            static_cast<unsigned>(final_win_mask));
    }
    std::fclose(f);
}
#endif

enum RankCtx : uint8_t {
    CTX_NONE = 0,
    CTX_GROUND_NSO = 1,
    CTX_SWING = 2,
    CTX_WALL_EJECT = 3,
    CTX_AIR = 4
};

// Stage 1 immutable solve frame & pure geometric facts (ZERO LT/RT policy opinions!)
struct SolveEnv {
    RankCtx ctx = CTX_NONE;
    uint32_t caller_rva = 0u;
    uint32_t solve_mode = 0u;
    uint32_t flags20 = 0u;
    int32_t limit = 0;
#ifdef ACR_TESTER_BUILD
    static constexpr bool census_on = false;
#else
    bool census_on = false;
#endif
    float aim_x = 0.0f;
    float aim_y = 1.0f;
    CamBand cam_band = CAM_BAND_FWD;
    float cam_deg = 0.0f;
    float eff_deg = 0.0f;
    float cam_align = 0.0f;
    float band_w = 0.0f;
    float ray_target_deg = 0.0f;
    bool force_grab_only = false;
    bool force_foot_prio = false;
    bool horse_flip_perch = false;
    bool flip_armed = false;
    bool manual_jump_active = false;
    bool wall_entry_active = false;
    bool wall_climb_gated = false;
    float max_real_horiz = 6.00f;
    float max_real_up_dz = 4.20f;
    float max_coupled_base = 5.85f;
    float bar_grab_min_dz = 1.10f;
    float down_box_floor = -8.80f;
    bool is_vault_hub_exit = false;
};

struct GeoCand {
    int32_t idx;
    bool eng_passed;
    uint32_t mask58;
    uint32_t sub50;
    uint32_t sub54;
    float wx, wy, wz;
    float dx, dy, dz;
    float horiz, dist3d, fwd, lat, ang_deg;
    float nlen, nx, ny, dot_aim, dot_dir;
    HeightLevel hlevel;
    float slope_deg;
    bool is_swing_pole;
    bool is_overhead_beam;
    bool is_native_swing_bar;
    bool is_converted_swing_pole;
    bool is_any_bar_or_pole;
    bool is_overhead_bar;
    bool is_standable_ledge_0x80;
    bool is_skip_target;
    bool is_same_obj;
};

struct PolicyCand {
    int32_t idx;
    uint32_t raw_mask;
    uint32_t cand_mask;
    uint32_t sub54;
    float wx, wy, wz;
    float dx, dy, dz;
    float horiz, dist3d, fwd, lat, ang_deg;
    bool in_primary;
    bool native_grab;
    bool is_preferred;
    bool is_skip_target;
    bool is_same_obj;
    bool is_native_swing_bar;
    bool is_converted_swing_pole;
    bool is_any_bar_or_pole;
    bool is_overhead_bar;
    bool is_raw_overhead_swing;
    bool wants_bar_grab;
    bool wants_bar_perch;
    bool is_rt_hard_drop;
    bool is_promoted_top_jump;
    bool is_ff_wall_chain_promo;
    bool is_vault_eligible;
    bool is_vault_direct;
    HeightLevel hlevel;
    float slope_deg;
};

struct PolicyResult {
    int32_t win_idx = -1;
    uint32_t win_mask = 0u;
    uint32_t win_raw = 0u;
    float win_wx = 0.0f, win_wy = 0.0f, win_wz = 0.0f;
    float win_horiz = 0.0f;
    float win_dz = 0.0f;
    HeightLevel win_hlevel = HLEVEL_LEVEL;
    float win_slope_deg = 0.0f;
    bool win_bar_grab = false;
    bool win_bar_perch = false;
    bool win_is_native_bar = false;
    bool win_is_converted_pole = false;
    bool win_ff_wall_chain_promo = false;
    float win_clear_pop_h = 0.0f;
    float win_max_pop_h = 9.0f;
    float win_out_bow_x = 0.0f;
    float win_out_bow_y = 0.0f;
    int32_t valid_cnt = 0;
    bool saw_wall_entry_grab = false;
};

// ---------------------------------------------------------------------------
// v4.97 Option-A ReachProfile (ONLY Distance/Stride difference between LT & RT!)
//   Direction / Vertical Intent (UP / FWD / DOWN), surface classification, Force-Foot,
//   Force-Grab, Vaults, Bars, Cones, and Wall-Ejects are 100% IDENTICAL across LT & RT.
// ---------------------------------------------------------------------------
struct ReachProfile {
    bool is_rt = false;
    float horiz_cap = 4.80f;         // Base horizontal reach (LT: 4.80m / 5.30m hang | RT: 6.35m / 6.60..6.85m hang)
    float reach_cap = 4.95f;         // Coupled 3D reach cap (horiz + up_cost - drop_help)
    float up_dz_base = 3.65f;        // Max upward climb/leap dz (LT: 3.65m / 4.10m high bar | RT: 4.20m / 4.40m)
    float up_dz_high_bar = 4.10f;
    float hard_horiz_base = 6.20f;   // Hard horizontal ceiling (normal)
    float hard_horiz_deep = 6.80f;   // Hard horizontal ceiling on steep CAM_BAND_DOWN drops
    float max_out_bow = 0.60f;       // Parabolic Line 2/3 wall-protrusion outward bow budget
    bool allow_skip_obj1 = false;    // RT skips close Step 1 -> Step 2; LT NEVER skips Step 1!
    bool allow_block1_defer = false; // RT defers low Step-1 crates in Block 1; LT takes close step!
};

static ReachProfile BuildReachProfile(const SolveEnv& env, bool is_rt) {
    ReachProfile p{};
    p.is_rt = is_rt;
    if (is_rt) {
        p.horiz_cap = (env.ctx == CTX_SWING) ? (env.max_real_horiz + 1.05f)
                    : ((env.ctx == CTX_WALL_EJECT) ? (env.max_real_horiz + 0.80f) : (env.max_real_horiz + 0.55f));
        p.reach_cap = (env.ctx == CTX_SWING) ? (env.max_coupled_base + 1.15f)
                    : ((env.ctx == CTX_WALL_EJECT) ? (env.max_coupled_base + 0.75f) : (env.max_coupled_base + 0.50f));
        p.up_dz_base = (env.ctx == CTX_WALL_EJECT || env.ctx == CTX_SWING || env.cam_band == CAM_BAND_UP)
                     ? std::max(env.max_real_up_dz, 4.90f) : env.max_real_up_dz;
        p.up_dz_high_bar = std::max(env.max_real_up_dz, 5.40f);
        p.hard_horiz_base = 7.50f;
        p.hard_horiz_deep = 7.80f;
        p.max_out_bow = 0.95f;
        p.allow_skip_obj1 = true;
        p.allow_block1_defer = true;
    } else {
        // v5.94 (Pass 80): True Close Step-by-Step LT Envelope!
        // Hits EVERY intermediate step, mini-hop, close jog jump, 180 drop-catch, and high-to-low beam hop
        // in between vanilla pathing (~0.65..3.60m ground / 4.20m hang; hard cap 4.20m / 4.80m deep drop)
        // instead of overlapping RT's 5.4..7.5m athletic leaps!
        const float lt_cfg_close = std::clamp(g_cfg.lt_max_close_dist, 2.80f, 4.20f);
        const float lt_ground_h = std::min(lt_cfg_close, 3.70f);
        const float lt_hang_h   = lt_ground_h + 0.60f;
        const float lt_ground_r = lt_ground_h + 0.45f;
        const float lt_hang_r   = lt_hang_h + 0.45f;
        p.horiz_cap = (env.ctx == CTX_WALL_EJECT || env.ctx == CTX_SWING) ? lt_hang_h : lt_ground_h;
        p.reach_cap = (env.ctx == CTX_SWING) ? (lt_hang_r + 0.35f)
                    : ((env.ctx == CTX_WALL_EJECT) ? lt_hang_r : lt_ground_r);
        p.up_dz_base = std::min(env.max_real_up_dz, 3.20f);
        p.up_dz_high_bar = std::max(env.max_real_up_dz, 4.50f);
        p.hard_horiz_base = 4.20f;
        p.hard_horiz_deep = 6.20f;  // Gravity carries real steep CAM_BAND_DOWN drops (e.g. -4.5m ridge->lower roof)
        p.max_out_bow = 0.55f;
        p.allow_skip_obj1 = false;
        p.allow_block1_defer = false;
    }
    return p;
}

// ---------------------------------------------------------------------------
// v4.38/v4.64/v4.97 Shared A->B Parabolic Over/Under Corridor Path Evaluator
//   Uses IDENTICAL obstacle corridor geometry (max_perp, headroom) across LT & RT;
//   scales ONLY athletic clearance bow budget from ReachProfile!
// ---------------------------------------------------------------------------
static bool EvaluateParabolicCorridorPath(
    const SolveEnv& env,
    const GeoCand* geos,
    int32_t geo_cnt,
    const PolicyCand& c,
    const ReachProfile& prof,
    float* out_clear_pop_h,
    bool* out_cleared_over,
    float* out_max_pop_h = nullptr,
    float* out_bow_x = nullptr,
    float* out_bow_y = nullptr
) {
    if (out_clear_pop_h) *out_clear_pop_h = 0.0f;
    if (out_cleared_over) *out_cleared_over = false;
    if (out_max_pop_h) *out_max_pop_h = 9.0f;
    if (out_bow_x) *out_bow_x = 0.0f;
    if (out_bow_y) *out_bow_y = 0.0f;
    if (env.horse_flip_perch) {
        return true;
    }
    if (env.force_grab_only && (c.horiz <= 1.20f || c.is_same_obj)) {
        return true;
    }

    const bool is_rt = prof.is_rt;
    // Check Lines 2 & 3 (Wall Lateral & Vertical +-Z Outward Bow along +n_wall) when on wall!
    bool wall_face_hop = false;
    float req_out = 0.0f;
    float wnx = 0.0f, wny = 0.0f;
    if (env.ctx == CTX_WALL_EJECT) {
        for (int32_t gi = 0; gi < geo_cnt; ++gi) {
            if (geos[gi].idx == c.idx) {
                if (geos[gi].nlen > 1e-4f) {
                    wnx = geos[gi].nx;
                    wny = geos[gi].ny;
                }
                break;
            }
        }
        const float chord3 = c.dist3d;
        const float h_dot_n = (c.horiz > 0.05f) ? ((c.dx * wnx + c.dy * wny) / c.horiz) : 0.0f;
        // v5.49/v5.62 ([A-03]): Gate wall-face outward bows strictly to genuine same-wall lateral/upward hops:
        //   - std::fabs(h_dot_n) <= 0.35f (chord parallel to wall face — excludes opposite-wall & perpendicular-corner jumps
        //     where h_dot_n == -1.0 previously caused false backward bows or false rejections!)
        //   - same_wall_face against -player_rotation when valid (target normal matches Ezio's wall outward normal)
        //   - dz >= -1.80m, chord <= 4.20m (kills unnatural sideways boomerangs on steep drops).
        const float prot_x = g_st.player_rotation.x;
        const float prot_y = g_st.player_rotation.y;
        const float prot_len = std::sqrt(prot_x * prot_x + prot_y * prot_y);
        const bool same_wall_face = (prot_len <= 0.10f) || (((-prot_x * wnx - prot_y * wny) / prot_len) >= 0.50f);
        if ((wnx * wnx + wny * wny) > 0.25f && same_wall_face && chord3 >= 0.65f && chord3 <= 4.20f &&
            c.dz >= -1.80f && std::fabs(h_dot_n) <= 0.35f) {
            wall_face_hop = true;
            const float inv_c2 = 1.0f / (chord3 * chord3);
            const float max_out_bow = prof.max_out_bow;
            const float tx = -wny;
            const float ty = wnx;
            for (int32_t bi = 0; bi < geo_cnt; ++bi) {
                const GeoCand& b = geos[bi];
                if (b.idx == c.idx || b.is_skip_target) continue;
                const float u = (b.dx * c.dx + b.dy * c.dy + b.dz * c.dz) * inv_c2;
                if (u <= 0.12f || u >= 0.88f) continue;

                const float rx = b.dx - u * c.dx;
                const float ry = b.dy - u * c.dy;
                const float rz = b.dz - u * c.dz;
                const float out_depth = rx * wnx + ry * wny;
                if (out_depth <= 0.05f) continue;

                const float in_plane_t = rx * tx + ry * ty;
                const float in_plane_dist = std::sqrt(in_plane_t * in_plane_t + rz * rz);
                if (in_plane_dist > 0.85f) continue;

                const float lift_basis = std::max(0.25f, 4.0f * u * (1.0f - u));
                const float need_out = (out_depth + 0.42f) / lift_basis;
                if (need_out <= max_out_bow) {
                    if (need_out > req_out) req_out = need_out;
                } else {
                    return false;
                }
            }
            if (req_out > 0.01f) {
                if (out_bow_x) *out_bow_x = req_out * wnx;
                if (out_bow_y) *out_bow_y = req_out * wny;
                if (out_cleared_over) *out_cleared_over = true;
            }
        }
    }

    if (c.horiz <= 1.20f) {
        return true;
    }

    const ControlParabola cp = EvalControlParabola(is_rt, env.eff_deg);
    // Anvil's unboosted native jump apex vs total achievable parabolic ceiling cp.peak:
    // clear_pop_h measures the real extra Z-pop required so Ezio's shins clear intermediate rails!
    float base_apex = (env.cam_band == CAM_BAND_DOWN)
        ? (is_rt ? 0.42f : 0.28f)
        : (is_rt ? 0.68f : 0.45f);
    float max_clear_boost = std::clamp(cp.peak - base_apex, is_rt ? 0.55f : 0.20f, is_rt ? 0.85f : 0.45f);
    if (env.ctx == CTX_AIR) max_clear_boost = std::min(max_clear_boost, 0.25f);
    const float h_peak = ((c.dz > 0.0f) ? c.dz : 0.0f) + base_apex;
    const float s1 = std::sqrt(h_peak);
    const float s2 = std::sqrt(h_peak - c.dz);
    const float s_sum = s1 + s2;

    float req_pop = 0.0f;
    float max_headroom_pop = 9.0f;
    bool cleared_over_any = (req_out > 0.01f);
    for (int32_t bi = 0; bi < geo_cnt; ++bi) {
        const GeoCand& b = geos[bi];
        if (b.idx == c.idx || b.is_skip_target) continue;
        if (b.fwd < 0.25f || b.fwd > 3.80f || b.fwd >= c.fwd - 0.55f) continue;

        const float proj = (b.dx * c.dx + b.dy * c.dy) / c.horiz;
        const float min_proj = (env.ctx == CTX_WALL_EJECT) ? 0.35f : 0.25f;
        if (proj <= min_proj || proj >= c.horiz - 0.50f) continue;

        const bool b_is_true_open_bar = ((b.mask58 & (0x1000u | 0x200000u)) != 0u) || b.is_converted_swing_pole;
        const bool b_is_bar = b.is_overhead_bar || (b.is_native_swing_bar && b.dz >= 0.45f);
        const bool b_is_solid_top = !b_is_bar && (b.dz >= 0.40f) &&
                                    (((b.mask58 & 0x40003u) != 0u) || b.is_standable_ledge_0x80 || (b.dz >= 1.45f));
        if (!b_is_bar && !b_is_solid_top) continue;

        // v4.97: Unified corridor width (0.48m solid, 0.40m thin bars) across BOTH LT & RT!
        const float max_perp = b_is_bar ? 0.40f : 0.48f;
        const float perp = std::fabs(b.dx * c.dy - b.dy * c.dx) / c.horiz;
        if (perp > max_perp) continue;

        const float u = proj / c.horiz;
        const float t_off = u * s_sum - s1;
        const float z_arc = h_peak - t_off * t_off;
        const float lift_basis = std::max(0.25f, 4.0f * u * (1.0f - u));

        if (b_is_bar) {
            if (env.force_grab_only) continue;
            // True open-air bars (0x1000/0x200000/converted pole) or explicit Force-Foot use 0.95m (0.65m DOWN);
            // neutral 0x80 sub50=0x20 also represents solid wall facades, so require 1.45m headroom on FWD/UP!
            const float body_top = (env.cam_band == CAM_BAND_DOWN && c.dz <= 0.15f) ? 0.65f
                                 : ((b_is_true_open_bar || env.force_foot_prio) ? 0.95f : 1.45f);
            if (b.dz > z_arc + body_top) {
                const float allow_pop = std::max(0.0f, (b.dz - (z_arc + body_top)) / lift_basis);
                if (allow_pop < max_headroom_pop) max_headroom_pop = allow_pop;
                continue;
            }
            if (wall_face_hop && req_out > 0.01f) continue;
            if (b.dz < z_arc - 0.10f) {
                cleared_over_any = true;
                continue;
            }
            if (env.cam_band != CAM_BAND_UP && b.dz < c.dz + 0.35f) {
                const float need = ((b.dz + 0.20f) - z_arc) / lift_basis;
                if (need <= max_clear_boost) {
                    if (need > req_pop) req_pop = need;
                    cleared_over_any = true;
                    continue;
                }
            }
            return false;
        }

        // Solid standable top / chimney / overhang: check UNDER headroom OR clear OVER within boost!
        const float under_headroom = (c.dz < -0.35f) ? 1.25f : 1.45f;
        if (b.dz >= z_arc + under_headroom) {
            const float allow_pop = std::max(0.0f, (b.dz - (z_arc + under_headroom)) / lift_basis);
            if (allow_pop < max_headroom_pop) max_headroom_pop = allow_pop;
            continue;
        }
        if (wall_face_hop && req_out > 0.01f) continue;
        const float foot_clear = 0.20f;
        if (z_arc >= b.dz + foot_clear) {
            cleared_over_any = true;
            continue;
        }
        const float need = ((b.dz + foot_clear) - z_arc) / lift_basis;
        if (need <= max_clear_boost && b.dz <= std::max(0.0f, c.dz) + 1.55f) {
            if (need > req_pop) req_pop = need;
            cleared_over_any = true;
            continue;
        }
        // v5.15: On Force-Grab dives, a low parapet/lip along the line should skim cleanly (<= 0.15m)
        // rather than discarding the only reachable bar/ledge target behind it!
        if (env.force_grab_only && b.dz <= std::max(0.0f, c.dz) + 1.15f) {
            if (max_clear_boost > req_pop) req_pop = max_clear_boost;
            continue;
        }
        return false;
    }

    if (req_pop > 0.01f && max_headroom_pop < 8.0f && req_pop > max_headroom_pop + 0.02f) {
        return false;
    }

    if (out_clear_pop_h) *out_clear_pop_h = std::min(std::min(max_clear_boost, req_pop), max_headroom_pop);
    if (out_max_pop_h) *out_max_pop_h = max_headroom_pop;
    if (out_cleared_over) *out_cleared_over = cleared_over_any;
    return true;
}

// v5.46 (Stage 1B-1b): Unified Close + Up-Level + Full-Reach RT Vault Envelope shared across SolvePolicy_Unified & RankParkourTargetHelper!
//   - LT (Low Profile): Direct close obstacles & close up-level climb ledges <= 1.65m, dz <= +1.85m (approach defer <= 2.40m).
//   - RT (High Profile): NEVER vaults roof lips underfoot; direct close/up-level <= 1.65m & dz <= +1.85m (clean #149 mantle,
//     ZERO compressed dive snaps!); 1.65..6.00m (full RT jump reach!), down drops to -4.50m on DOWN (-2.20m FWD), or high up-level (+1.85..+3.25m) -> VAULT_DIVE_ARC!
static constexpr float kDesign2CloseHoriz      = 1.65f;
static constexpr float kDesign2RtCloseHoriz    = 1.65f;
static constexpr float kDesign2ApproachHoriz   = 2.40f;
static constexpr float kDesign2RtPreJumpHoriz  = 5.60f;  // v6.12 (Pass 95C-2): +0.8m RT vault approval reach (~1 sprint stride, well under 6.35m max gap!)
static constexpr float kDesign2MinDz           = -0.45f;
static constexpr float kDesign2SlopeDownMinDz  = -0.85f;
static constexpr float kDesign2RtMinDz         = -1.10f; // v5.76: smooth RT vault chain drop acceptance
static constexpr float kDesign2RtDownMinDz     = -1.65f; // v5.76: look-down RT vault chain drop acceptance
static constexpr float kDesign2MaxDz           = 1.85f;  // v5.72: chest-high vaultable ledges (<=1.85m LT)
static constexpr float kDesign2RtMaxDz         = 2.65f;  // v5.76: expanded RT vault height acceptance for chained obstacles

static inline float GetDesign2MaxHoriz(bool is_rt) {
    return is_rt ? kDesign2RtPreJumpHoriz : kDesign2ApproachHoriz;
}

static inline float GetDesign2MaxDz(bool is_rt) {
    return is_rt ? kDesign2RtMaxDz : kDesign2MaxDz;
}

static inline float GetDesign2MinDz(bool is_rt, bool is_40k, bool is_dist_rt, uint8_t cam_band = CAM_BAND_FWD) {
    if (is_rt && cam_band == CAM_BAND_DOWN && (is_40k || is_dist_rt)) return kDesign2RtDownMinDz;
    if (is_rt && (is_40k || is_dist_rt)) return kDesign2RtMinDz;
    return is_40k ? kDesign2SlopeDownMinDz : kDesign2MinDz;
}

static bool IsUnsafeSlope40kForVault(uint32_t ctx, float horiz, float dz, bool is_rt = false, uint8_t cam_band = CAM_BAND_FWD) {
    if (ctx == CTX_WALL_EJECT) return true;
    const float min_slope_dz = (is_rt && cam_band == CAM_BAND_DOWN) ? kDesign2RtDownMinDz : (is_rt ? kDesign2RtMinDz : kDesign2SlopeDownMinDz);
    return (horiz > GetDesign2MaxHoriz(is_rt)) || (dz < min_slope_dz) || (dz > GetDesign2MaxDz(is_rt));
}

static bool IsCandVaultEligibleForSolve(const SolveEnv& env, const GeoCand& g, uint32_t cand_mask, bool is_rt = false) {
    const bool is_40k = ((g.mask58 & 0x40000u) != 0u);
    const bool unsafe_slope_40k = is_40k && IsUnsafeSlope40kForVault(env.ctx, g.horiz, g.dz, is_rt, env.cam_band);
    const bool bad_mask =
        (cand_mask == 0x0800u || cand_mask == 0x200000u || cand_mask == 0x4000u ||
         cand_mask == 0x80u || cand_mask == 0x40u ||
         (g.mask58 & (0x0800u | 0x4000u)) != 0u);
    const float min_dz = GetDesign2MinDz(is_rt, is_40k, g.horiz > kDesign2RtCloseHoriz, env.cam_band);
    return !unsafe_slope_40k && !bad_mask &&
           (g.dz >= min_dz && g.dz <= GetDesign2MaxDz(is_rt)) && (g.horiz <= GetDesign2MaxHoriz(is_rt));
}

static bool IsCandVaultDirectForSolve(const SolveEnv& env, const GeoCand& g, uint32_t cand_mask, bool is_eligible, bool is_rt = false) {
    (void)env;
    (void)cand_mask;
    return is_eligible &&
           (g.dz <= kDesign2MaxDz) &&
           (g.horiz <= (is_rt ? kDesign2RtCloseHoriz : kDesign2CloseHoriz));
}

// v5.69 (Pass A): Distinguish thin handrails/balustrades/fences (0.15..0.40m wide -> far side drops >+0.45m
// at 0.50m past the lip along the inward face normal) from solid wide wooden crates/stone platforms (<=+0.45m).
// Uses existing verified RO callee +0x0BAC1D0 (ProbeVaultDropFromLip) — zero new hooks/callees!
static bool IsCandThinHandrailBarrier(const GeoCand& g, float aim_x, float aim_y) {
    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop == nullptr) return false;
    void* human_void = nullptr;
    if (g_base != 0) {
        if (!ValidatePlayerHumanPtr(g_st.pPlayerHuman)) return false;
        human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(g_st.pPlayerHuman));
    }
    float fx = aim_x;
    float fy = aim_y;
    if (g.nlen > 0.25f) {
        const float sgn = (-(g.nx * aim_x + g.ny * aim_y) >= 0.0f) ? -1.0f : 1.0f;
        fx = sgn * g.nx / g.nlen;
        fy = sgn * g.ny / g.nlen;
    } else {
        const float fl = std::sqrt(fx * fx + fy * fy);
        if (fl > 1e-3f) { fx /= fl; fy /= fl; }
        else { fx = 0.0f; fy = 1.0f; }
    }
    alignas(16) const Vec4 lip = {g.wx, g.wy, g.wz, 1.0f};
    alignas(16) const Vec4 fwd = {fx, fy, 0.0f, 0.0f};
    const float far_drop = ProbeVaultDropFromLip(fn_drop, human_void, lip, fwd, 0.50f);
    return std::isfinite(far_drop) && (far_drop > 0.45f);
}

// v5.97 (Pass 83): Physical hang-clearance guard (+0x0BAC1D0 directly from lip.z, zero overhang false-hits!).
// Probes straight down 0.35m outward along the ledge's hang-side face normal: rejects any non-bar grab whose
// floor/sloped-roof clearance directly beneath Ezio's hanging body is < min_drop (default 1.75m)!
static bool IsGrabLedgeClearAboveGround(const GeoCand& g, float min_drop = 1.75f) {
    if (g.nlen <= 0.25f) return true;
    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop == nullptr) return true;
    void* human_void = nullptr;
    if (g_base != 0) {
        if (!ValidatePlayerHumanPtr(g_st.pPlayerHuman)) return true;
        human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(g_st.pPlayerHuman));
    }
    alignas(16) const Vec4 lip = {g.wx, g.wy, g.wz, 1.0f};
    alignas(16) const Vec4 out_dir = {g.nx / g.nlen, g.ny / g.nlen, 0.0f, 0.0f};
    const float drop_below = fn_drop(human_void, nullptr, 0, &lip, &out_dir, 4.0f, 0.35f, 0.0f);
    return !std::isfinite(drop_below) || (drop_below <= 0.05f) || (drop_below >= min_drop);
}

// v6.01 (Pass 87): Physical midpoint gap check for NSO wall-top / fence running (0x1704A34 & 0x17065DA).
// Probes Havok floor drop straight down at u=0.35 and u=0.65 along the chord from Ezio to a same-level
// candidate (|dz| <= 0.35m). If BOTH midpoints hit solid walkable surface right at wall-top height
// (0.05m < drop < 0.72m from chord+0.40m -> ZERO air gap!), returns true so Ezio RUNS smoothly along the
// fence/wall top instead of hopping along it; any real gap (air drop >= 0.72m or miss) returns false!
static bool IsContinuousNsoWalkSurface(const GeoCand& g) {
    if (g.horiz < 0.45f || g.horiz > 5.00f || std::fabs(g.dz) > 0.35f) return false;
    FnProbeFloorDrop fn_drop = ResolveProbeFloorDrop();
    if (fn_drop == nullptr) return false;
    void* human_void = nullptr;
    if (g_base != 0) {
        if (!ValidatePlayerHumanPtr(g_st.pPlayerHuman)) return false;
        human_void = reinterpret_cast<void*>(static_cast<uintptr_t>(g_st.pPlayerHuman));
    }
    const float rx = g.wx - g.dx;
    const float ry = g.wy - g.dy;
    const float rz = g.wz - g.dz;
    alignas(16) const Vec4 unit_dir = {g.dx / g.horiz, g.dy / g.horiz, 0.0f, 0.0f};
    alignas(16) const Vec4 p1 = {rx, ry, rz + 0.35f * g.dz + 0.40f, 1.0f};
    alignas(16) const Vec4 p2 = {rx, ry, rz + 0.65f * g.dz + 0.40f, 1.0f};
    const float d1 = fn_drop(human_void, nullptr, 0, &p1, &unit_dir, 1.50f, 0.35f * g.horiz, 0.0f);
    if (!std::isfinite(d1) || d1 <= 0.05f || d1 >= 0.72f) return false;
    const float d2 = fn_drop(human_void, nullptr, 0, &p2, &unit_dir, 1.50f, 0.65f * g.horiz, 0.0f);
    return std::isfinite(d2) && (d2 > 0.05f) && (d2 < 0.72f);
}

// ---------------------------------------------------------------------------
// Stage 2 — UNIFIED OPTION-A POLICY SOLVER (v4.97 Single Owner for LT & RT!)
//   Axis 1 (100% IDENTICAL on LT & RT): Camera Pitch Direction (UP / FWD / DOWN),
//     surface masks (incl. standable top-jumps, Force-Foot wall-ledge overrides,
//     strict Force-Grab, Horse Flip, Vaults, Bars/Poles), cones, wall-eject symmetry.
//   Axis 2 (ReachProfile ONLY): LT = closest valid step along your path (<= 3.8m sweet
//     spot, ~4.8m fallback, zero Step-1 skip); RT = far athletic stride along that exact
//     same path (skips Step 1 -> Step 2, 5.8..6.6m reach, Block-1 low-step deferral).
// ---------------------------------------------------------------------------
static PolicyResult SolvePolicy_Unified(const SolveEnv& env, const GeoCand* geos, int32_t geo_cnt, bool is_rt) {
    PolicyResult out{};
    const ReachProfile prof = BuildReachProfile(env, is_rt);
    const bool is_nso_caller = (env.caller_rva == 0x1704A34u || env.caller_rva == 0x17065DAu);

    // v5.64: Balanced wall-facing shield (0.40 normal / 0.35 FG — angled building faces & cornices lock cleanly when aimed!)
    const float min_wall_dot = env.force_grab_only ? 0.35f
                             : (env.wall_entry_active ? 0.25f : ((env.ctx == CTX_SWING) ? 0.40f : 0.40f));
    const float min_dz = env.force_grab_only
        ? ((env.cam_band == CAM_BAND_DOWN) ? std::min(-6.50f, std::max(env.down_box_floor, -9.50f)) : -6.50f)
        : ((env.cam_band == CAM_BAND_DOWN) ? std::min(-6.50f, env.down_box_floor) : -4.50f);

    PolicyCand valid_cands[128];
    int32_t valid_cnt = 0;
    bool saw_foot_cand = false;

    for (int32_t gi = 0; gi < geo_cnt; ++gi) {
        const GeoCand& g = geos[gi];
        const int32_t i = g.idx;
        if (!g.eng_passed) {
            if (env.census_on) s_census_rows[i].status = "REJ_ENG_BITS";
            continue;
        }
        if (env.is_vault_hub_exit) {
            const bool same_lip       = (g.horiz < 0.85f && g.dz >= -0.55f && g.dz <= 0.45f);
            const bool fg_self        = env.force_grab_only && (g.horiz < 1.15f && g.dz >= -0.75f && g.dz <= 0.45f);
            // v5.48 / v6.13: Never drop close wall/ledge grabs OR close LT roof-drop landings (0.45..1.35m ahead,
            // dz down to -4.50m — fixes v6.12 WorldCensus 32,5889 h=0.65m dz=-3.90m falsely auto-hanging!)
            const bool is_grab_raw    = ((g.mask58 & 0xC0u) != 0u) || g.is_any_bar_or_pole;
            const bool lt_close_drop  = !is_rt && !env.force_grab_only && (g.dz <= -0.55f && g.dz >= -4.50f && g.horiz >= 0.45f);
            const bool rt_carry_micro = (g_st.vault_rt_carry_f != 0u && !env.force_grab_only && !lt_close_drop) &&
                                        (is_grab_raw ? (g.is_any_bar_or_pole && g.horiz < 1.05f)
                                                     : (g.horiz < 1.35f || g.fwd < 1.25f));
            const bool under_lip_drop = !lt_close_drop && (g.dz < -1.15f && g.horiz < 1.10f);
            const bool behind_v       = (g.horiz > 0.05f && g.fwd < 0.25f * g.horiz);
            // v5.99 / v6.13 (Pass 95C-3): LT Vault exit envelope (h <= 3.60m, dz in [-4.50m .. +1.85m]):
            // real lower roofs/balconies down to -4.50m take the natural landing exit; sheer >4.50m drops or far
            // >3.60m targets reject cleanly so LT Vault auto-180-hangs on the lip!
            const bool lt_outside_square = !is_rt && !env.force_grab_only &&
                                           (g.horiz > 3.60f || g.dz < -4.50f || g.dz > 1.85f);
            if (same_lip || fg_self || rt_carry_micro || under_lip_drop || behind_v || lt_outside_square) {
                if (env.census_on) s_census_rows[i].status = lt_outside_square ? "REJ_LT_VAULT_SQUARE" : "REJ_VAULT_SELF";
                continue;
            }
        }

        // v6.00 (Pass 86): HumanWallRun (0x162C604) must NEVER lock steep underfoot/along-wall scraps
        // (h < 1.15m && dz < -0.35m, e.g. v5.98 solves #11/#106/#107/#109/#110 at h=0.23..0.92m, dz=-0.87..-1.87m)
        // that yank Ezio sideways/down along the exact same wall instead of running up or ejecting cleanly off it!
        if (env.caller_rva == 0x162C604u &&
            ((g.horiz < 1.15f && g.dz < -0.35f) ||
             (g.horiz < 1.35f && g.slope_deg < -45.0f && (g.mask58 & 0x40000u) != 0u))) {
            if (env.census_on) s_census_rows[i].status = "REJ_WALLRUN_SCRAP";
            continue;
        }

        // Coupled Real Physics Reach Envelope (parameterized strictly by ReachProfile!)
        {
            const bool is_level_cam_street_drop = is_rt && (g.dz < -1.35f) && (env.eff_deg > -4.0f) &&
                                                  !g.is_any_bar_or_pole && !env.force_grab_only &&
                                                  (env.ctx != CTX_SWING) && (env.ctx != CTX_WALL_EJECT);
            float surf_horiz_base = is_level_cam_street_drop ? env.max_real_horiz : prof.horiz_cap;
            float surf_reach_cap = prof.reach_cap;
            const bool is_pole_200k = ((g.mask58 & 0x200000u) != 0u);
            const bool is_true_pole_or_beam = ((g.mask58 & (0x1000u | 0x200000u)) != 0u) || g.is_converted_swing_pole;
            const bool high_swing_up = !env.is_vault_hub_exit && g.is_any_bar_or_pole &&
                                       ((env.ctx == CTX_SWING && g.horiz <= (is_rt ? 5.50f : 4.20f) && g.dz >= 1.20f) ||
                                        (env.ctx == CTX_WALL_EJECT && g.horiz <= (is_rt ? 5.20f : 4.20f) && g.dz >= 1.20f) ||
                                        (env.cam_band == CAM_BAND_UP && (is_rt || is_true_pole_or_beam) && g.horiz <= (is_rt ? 4.80f : 4.20f) && g.dz >= 1.40f) ||
                                        (is_nso_caller && env.cam_band != CAM_BAND_DOWN && g.horiz <= (is_rt ? 4.80f : 4.00f) && g.dz >= 1.20f));
            const bool fwd_pole_up = !env.is_vault_hub_exit &&
                                     (((is_pole_200k || g.is_converted_swing_pole || g.is_overhead_beam) &&
                                       (g.dz > 0.0f) && (g.horiz <= (is_rt ? 5.50f : 4.20f))) ||
                                      (g.is_any_bar_or_pole && (g.dz >= 0.80f) && (g.horiz <= (is_rt ? 5.20f : 4.00f)) &&
                                       (is_nso_caller || env.ctx == CTX_WALL_EJECT || env.cam_band == CAM_BAND_UP || g.is_native_swing_bar)));
            const bool high_wall_grab_up = !env.is_vault_hub_exit && (g.dz >= 2.20f) && (g.horiz <= (is_rt ? 4.50f : 3.80f)) &&
                                           (env.ctx == CTX_WALL_EJECT || env.ctx == CTX_SWING || env.cam_band == CAM_BAND_UP);
            const bool rt_vault_high_up = !env.is_vault_hub_exit && is_rt && (g_st.vault_enable != 0) &&
                                          (g.dz > 1.20f) && (g.dz <= kDesign2RtMaxDz) && (g.horiz <= kDesign2RtPreJumpHoriz);
            const float up_cost_w = env.is_vault_hub_exit ? 0.85f
                                  : (env.force_grab_only
                                      ? ((g.is_any_bar_or_pole && g.horiz <= (is_rt ? 5.20f : 4.20f)) ? 0.30f
                                      : ((env.cam_band == CAM_BAND_UP || env.ctx == CTX_SWING || env.ctx == CTX_WALL_EJECT) ? 0.40f : 0.50f))
                                  : (high_swing_up ? 0.30f
                                  : (fwd_pole_up ? 0.38f
                                  : ((high_wall_grab_up || rt_vault_high_up) ? 0.42f
                                  : ((env.ctx == CTX_SWING) ? 0.50f
                                  : ((env.ctx == CTX_WALL_EJECT) ? 0.70f
                                  : ((env.cam_band == CAM_BAND_UP) ? 0.75f : 0.85f)))))));
            const float drop_help_w = (env.ctx == CTX_SWING && env.cam_band != CAM_BAND_DOWN) ? 0.10f
                                    : ((env.cam_band == CAM_BAND_DOWN && g.dz < -1.35f) ? 0.38f : 0.35f);
            const bool deep_drop_ok = (g.dz < -1.35f) && (env.cam_band == CAM_BAND_DOWN);
            const bool mild_drop_ok = (env.cam_band == CAM_BAND_DOWN) && (g.dz < -0.05f) && !deep_drop_ok;
            const bool fg_drop_ok = env.force_grab_only && (g.dz < -0.25f);
            const bool fwd_drop_ok = (env.cam_band == CAM_BAND_FWD) && (env.eff_deg <= -4.0f) && (g.dz < -0.60f) && (env.ctx != CTX_SWING);
            const bool fwd_bar_drop_ok = (env.cam_band == CAM_BAND_FWD) && g.is_any_bar_or_pole && (g.dz < -0.40f);
            const bool swing_mild_drop_ok = (env.ctx == CTX_SWING) && (env.cam_band == CAM_BAND_FWD) && (g.dz < -0.50f);
            const float max_drop_help_m = deep_drop_ok ? 5.50f : (fg_drop_ok ? 2.60f : 2.00f);
            float drop_extra_horiz = deep_drop_ok
                ? std::min(is_rt ? 2.00f : 2.30f, (is_rt ? 0.62f : 0.62f) * (-g.dz - 1.35f) + (is_rt ? 0.0f : 0.45f))
                : (mild_drop_ok ? std::min(0.55f, 0.42f * (-g.dz)) : 0.0f);
            if (fg_drop_ok) {
                drop_extra_horiz = std::max(drop_extra_horiz, std::min(0.85f, 0.75f * (-g.dz - 0.25f)));
            }
            if (fwd_drop_ok) {
                drop_extra_horiz = std::max(drop_extra_horiz, std::min(is_rt ? 0.90f : 0.50f, 0.45f * (-g.dz - 0.60f)));
            }
            if (fwd_bar_drop_ok) {
                drop_extra_horiz = std::max(drop_extra_horiz, std::min(is_rt ? 1.25f : 0.95f, 0.55f * (-g.dz - 0.40f)));
            }
            if (swing_mild_drop_ok) {
                drop_extra_horiz = std::max(drop_extra_horiz, std::min(0.25f, 0.25f * (-g.dz - 0.50f)));
            }
            // v5.20 ([A-19]): High Bar & High Wall-Eject/Grab Unlock — full vertical bar/grab reach with ZERO magnetic vacuum!
            //   - LT+B (Low Profile): controlled dive (<= 5.00m flat / 5.40m drop, up_dz <= 4.15m wall / 4.50m bar)
            //   - RT+B (High Profile): athletic dive  (<= 6.20m flat / 6.65m swing-or-drop, up_dz <= 5.00m wall / 5.40m bar)
            const float fg_base_ceil = is_rt
                ? ((env.ctx == CTX_SWING) ? 7.35f : ((deep_drop_ok || fg_drop_ok) ? 6.65f : 6.20f))
                : ((env.ctx == CTX_SWING) ? 5.90f : ((deep_drop_ok || fg_drop_ok) ? 5.40f : 5.00f));
            float hard_horiz_ceil = env.force_grab_only
                ? fg_base_ceil
                : (deep_drop_ok ? prof.hard_horiz_deep : prof.hard_horiz_base);
            const float bar_reach_bonus = (g.is_any_bar_or_pole && g.dz >= -1.50f && g.horiz <= (is_rt ? 5.80f : 4.60f))
                ? (is_rt ? 0.65f : 0.40f) : 0.0f;
            float up_dz_cap = env.force_grab_only
                ? (is_rt ? (g.is_any_bar_or_pole ? 5.40f : 5.00f) : (g.is_any_bar_or_pole ? 4.50f : 4.15f))
                : ((high_swing_up || (fwd_pole_up && (is_rt || is_true_pole_or_beam)) || (g.is_any_bar_or_pole && (env.ctx == CTX_WALL_EJECT || env.ctx == CTX_SWING || is_nso_caller || (env.cam_band == CAM_BAND_UP && (is_rt || is_true_pole_or_beam)))))
                    ? prof.up_dz_high_bar : prof.up_dz_base);
            if (env.is_vault_hub_exit) {
                const bool is_grab_or_bar = ((g.mask58 & 0xC0u) != 0u) || g.is_any_bar_or_pole;
                const bool v_chain = env.force_grab_only || is_grab_or_bar || (env.cam_band == CAM_BAND_UP);
                const float v_base = is_rt ? (v_chain ? 6.00f : 5.40f) : 3.35f;
                surf_horiz_base = std::min(surf_horiz_base, v_base);
                surf_reach_cap  = std::min(surf_reach_cap, v_base);
                hard_horiz_ceil = is_rt ? (v_chain ? 6.80f : 6.20f) : 3.95f;
                const bool is_manual_ji = (g_st.vault_jump_interrupt_f != 0u && g_st.vault_rt_carry_f == 0u);
                // v5.48/v5.76: Raised RT Vault chain distance & height acceptability (6.00/6.80m grab, 5.40/6.20m foot; +3.60/+2.75m up!)
                const float v_up_cap = is_rt
                    ? ((is_manual_ji || env.force_grab_only || is_grab_or_bar) ? 3.60f : 2.75f)
                    : ((is_manual_ji || env.force_grab_only || is_grab_or_bar) ? 2.45f : 1.35f);
                up_dz_cap = std::min(up_dz_cap, v_up_cap);
                if (is_manual_ji && env.cam_band != CAM_BAND_DOWN && g.dz < -0.50f) {
                    if (env.census_on) s_census_rows[i].status = "REJ_VAULT_JI_LOW";
                    continue;
                }
            }
            const float cand_horiz_cap = std::min(hard_horiz_ceil, surf_horiz_base + drop_extra_horiz);
            // v6.16 (Pass 96B): Align CTX_SWING Force-Grab eff_reach_cap with fg_base_ceil (7.35m RT / 5.90m LT)
            // so forward upward ledges inside fg_base_ceil (live solve=119..126: h=6.33m, dz=+2.38m, effR=7.28m)
            // aren't silently rejected by 7.00m eff_reach_cap and trap Ezio swinging on the bar!
            const float fg_swing_reach_floor = (env.force_grab_only && env.ctx == CTX_SWING)
                ? (fg_base_ceil + (is_rt ? 0.35f : 0.25f)) : 0.0f;
            const float eff_reach_cap = std::max(surf_reach_cap + (fg_drop_ok ? 0.45f : 0.0f) + bar_reach_bonus,
                                                 fg_swing_reach_floor);
            const float up_cost = (g.dz > 0.0f) ? (up_cost_w * g.dz) : 0.0f;
            const float drop_help = (g.dz < 0.0f) ? (drop_help_w * ((-g.dz < max_drop_help_m) ? -g.dz : max_drop_help_m)) : 0.0f;
            const float eff_reach = g.horiz + up_cost - drop_help;
            if (env.census_on) s_census_rows[i].eff_reach = eff_reach;
            if (g.horiz > cand_horiz_cap || g.dz > up_dz_cap || eff_reach > eff_reach_cap + 0.01f) {
                if (env.census_on) {
                    s_census_rows[i].status = (g.horiz > cand_horiz_cap) ? "REJ_HORIZ"
                                            : ((g.dz > up_dz_cap) ? "REJ_UP_DZ" : "REJ_EFF_REACH");
                }
                continue;
            }
        }

        // Wall-facing normal check (v6.23 Pass 96Q: consolidated into 3 clean continuous geometric cases, 100% unified LT & RT)
        bool wall_facing_ok = false;
        if (g.is_converted_swing_pole || (g.nlen <= 1e-4f && (env.force_grab_only || g.is_native_swing_bar))) {
            // Case 1: Omnidirectional poles or upward/zero-XY edge normals (bars, roof lips under Force-Grab)
            wall_facing_ok = true;
        } else if (g.nlen > 1e-4f) {
            const float eff_dot = (g.horiz > 0.05f) ? std::max(g.dot_aim, g.dot_dir) : g.dot_aim;
            const float min_both_dot = (g.horiz > 0.05f) ? std::min(g.dot_aim, g.dot_dir) : g.dot_aim;

            // Case 2: Standard Wall Face or Overhead Bar/Ledge facing the player or aim sightline
            const bool direct_face =
                (g.dot_aim > min_wall_dot) ||
                ((env.ctx == CTX_SWING || env.ctx == CTX_WALL_EJECT || env.force_grab_only || g.ang_deg <= 25.0f) &&
                 g.horiz > 0.05f && g.dot_dir > min_wall_dot);
            const bool overhead_bar_face =
                (g.is_native_swing_bar &&
                 (env.cam_band == CAM_BAND_UP || env.ctx == CTX_SWING || is_nso_caller || g.dz >= 1.10f || g.dz <= -0.45f) &&
                 eff_dot > 0.25f) ||
                (env.ctx == CTX_SWING && ((env.cam_band == CAM_BAND_UP && g.dz >= 0.80f) || g.is_any_bar_or_pole) &&
                 g.horiz > 0.05f && g.dot_dir >= 0.20f && g.ang_deg <= 85.0f);

            // Case 3: Glancing / Off-Axis Ledge, Angled Climb Wall, or Below-Lip Force-Grab Rim (consistent horiz > 0.05m)
            const bool glancing_rim_face =
                (env.ctx == CTX_WALL_EJECT && min_both_dot >= -0.15f) ||
                (env.ctx == CTX_SWING && ((env.force_grab_only && min_both_dot >= -0.15f) ||
                                          (g.ang_deg <= 32.0f && min_both_dot >= -0.10f))) ||
                (!env.force_grab_only && env.ctx == CTX_GROUND_NSO && ((g.mask58 & 0x40u) != 0u) &&
                 g.ang_deg <= 20.0f && g.dz >= 0.15f && min_both_dot >= 0.05f) ||
                (env.force_grab_only && env.cam_band == CAM_BAND_DOWN &&
                 g.dz <= -0.80f && g.horiz > 0.05f && g.horiz <= 2.40f && g.dot_aim >= -0.25f);

            wall_facing_ok = direct_face || overhead_bar_face || glancing_rim_face;
        }

        // Candidate Mask Classification (100% unified across LT & RT!)
        uint32_t cand_mask = 0u;
        bool is_native_grab = false;
        bool is_preferred = true;
        bool wants_bar_grab = false;
        bool wants_bar_perch = false;
        bool is_promoted_top_jump = false;
        bool is_ff_wall_chain_promo = false;
        const bool vault_intent = (g_st.vault_enable != 0) && !env.is_vault_hub_exit && (env.ctx != CTX_AIR);
        const bool vault_active = vault_intent && (env.ctx == CTX_GROUND_NSO);
        const uint32_t pole_perch_mask = ((g.mask58 & 0x1000u) != 0u) ? 0x1000u : 0x01u;
        const float grab_min_dz = g.is_native_swing_bar ? std::min(min_dz, -4.80f) : min_dz;
        const bool hand_grab_ok =
            ((g.mask58 & 0x80u) != 0u) && g.sub54 == 0x10u &&
            (g.sub50 == 0x20u || env.force_grab_only || env.wall_entry_active) &&
            wall_facing_ok && (g.dz > grab_min_dz);

        // v5.26: Block Leap of Faith (0x0800 haystack) on Force-Grab (B) and Force-Foot (A) so Ezio is never ripped into LOF!
        if ((env.force_grab_only || env.force_foot_prio) && g_st.flip_haybale_priority_f == 0 &&
            (g.mask58 & 0x0800u) != 0u) {
            if (env.census_on) s_census_rows[i].status = "REJ_LOF_BLOCKED";
            continue;
        }

        if (env.force_grab_only) {
            // v5.26/v5.76: Reject non-bar underfoot drop-lips when looking FWD/UP (so B aiming at a bar never flips into
            // the building edge below), BUT exempt deliberate steep look-down (CAM_BAND_DOWN && eff_deg <= -28 deg) so
            // descending from a roof onto a wall handhold below targets cleanly!
            const bool steep_look_down_fg = (env.cam_band == CAM_BAND_DOWN && env.eff_deg <= -28.0f);
            const bool is_underfoot_lip_fg =
                !steep_look_down_fg &&
                (env.ctx == CTX_GROUND_NSO) && !g.is_native_swing_bar && !g.is_converted_swing_pole &&
                ((g.horiz < 1.85f && g.dz <= -0.80f) || (g.horiz < 2.20f && g.dz < -1.19f * g.horiz));
            if (is_underfoot_lip_fg) {
                if (env.census_on) s_census_rows[i].status = "REJ_FG_UNDERFOOT_LIP";
                continue;
            }
            const bool close_wall_grab_fg = (!g.is_native_swing_bar && !g.is_converted_swing_pole &&
                                             (g.mask58 & 0x40u) != 0u && g.horiz < 1.80f && g.dz > -1.00f);
            if (g.is_converted_swing_pole && (g.dz > min_dz)) {
                cand_mask = 0x80u; is_native_grab = true; wants_bar_grab = true;
            } else if (((g.mask58 & 0x80u) != 0u) && wall_facing_ok && (g.dz > min_dz)) {
                cand_mask = close_wall_grab_fg ? 0x40u : 0x80u; is_native_grab = true;
                if (g.is_native_swing_bar) wants_bar_grab = true;
            } else if (((g.mask58 & 0x40u) != 0u) && wall_facing_ok && (g.dz > min_dz)) {
                cand_mask = close_wall_grab_fg ? 0x40u : 0x80u; is_native_grab = true;
            } else if (((g.mask58 & 0x1000u) != 0u) && (g.dz > min_dz)) {
                cand_mask = 0x80u; is_native_grab = true; wants_bar_grab = true;
            } else if (((g.mask58 & 0x200000u) != 0u) && (g.dz > min_dz)) {
                cand_mask = 0x80u; is_native_grab = true; wants_bar_grab = true;
            } else if ((((g.mask58 & 0x01u) != 0u) || ((g.mask58 & 0x02u) != 0u)) &&
                       ((g.mask58 & 0x40000u) == 0u) &&
                       (wall_facing_ok || g.dot_aim >= -0.35f || (g.horiz > 0.05f && g.dot_dir >= -0.35f)) &&
                       (g.dz > min_dz)) {
                // v5.97 (Pass 83): Never convert sloped 0x40000 roofs to 0x80 hang; level rooftop-to-rooftop
                // gaps stay allowed while low ground crates/curbs (<1.75m floor drop) are rejected physically
                // by IsGrabLedgeClearAboveGround(g, 1.75f) below!
                const bool is_edge_or_jump = (env.ctx == CTX_SWING || env.ctx == CTX_AIR || env.ctx == CTX_WALL_EJECT ||
                                              g.is_same_obj || g.horiz >= 1.15f || g.dz <= -0.25f || g.dz >= 0.35f);
                if (is_edge_or_jump) { cand_mask = 0x80u; is_preferred = false; }
            }
        } else if (env.horse_flip_perch) {
            if (g.is_converted_swing_pole) { cand_mask = pole_perch_mask; wants_bar_perch = true; }
            else if ((g.mask58 & 0x1000u) != 0u) cand_mask = 0x1000u;
            else if ((g.mask58 & 0x200000u) != 0u) cand_mask = 0x200000u;
            else if ((g.mask58 & 0x01u) != 0u) cand_mask = 0x01u;
            else if ((g.mask58 & 0x02u) != 0u) cand_mask = 0x01u;
            else if ((g.mask58 & 0x40000u) && g.sub54 == 1u && (g.sub50 == 4u || g.sub50 == 2u)) cand_mask = 0x40000u;
        } else if (env.force_foot_prio) {
            if (g.is_converted_swing_pole) { cand_mask = pole_perch_mask; wants_bar_perch = true; }
            else if ((g.mask58 & 0x1000u) != 0u) { cand_mask = 0x1000u; wants_bar_perch = g.is_overhead_beam; }
            else if ((g.mask58 & 0x200000u) != 0u) { cand_mask = 0x200000u; wants_bar_perch = true; }
            else if ((g.mask58 & 0x01u) != 0u) cand_mask = 0x01u;
            else if ((g.mask58 & 0x02u) != 0u) cand_mask = 0x01u;
            else if ((g.mask58 & 0x40000u) && g.sub54 == 1u && (g.sub50 == 4u || g.sub50 == 2u)) cand_mask = 0x40000u;
            else if (g.is_standable_ledge_0x80 &&
                     (wall_facing_ok || (env.ctx == CTX_GROUND_NSO && env.cam_band == CAM_BAND_DOWN && g.dz <= -0.65f && g.horiz <= 2.20f)) &&
                     (g.dz > min_dz)) {
                cand_mask = 0x01u;
                is_promoted_top_jump = true;
            } else if ((((g.mask58 & 0x80u) != 0u) || ((g.mask58 & 0x40u) != 0u)) &&
                       ((g.mask58 & 0x4000u) == 0u) && wall_facing_ok && (g.dz > min_dz)) {
                // v5.95/v5.96 (Pass 82): Real standable top ledges (g.is_standable_ledge_0x80) already promoted to 0x01 above,
                // and native swing bars perch cleanly on 0x01. Pure non-standable sheer wall ledges (0x40/0x80/0xC0) promote
                // to 0x01 wall-jump ONLY after a wall-grab or wall-run has been committed first (wall_ff_committed_f==1)
                // and for at most 3 wall-jumps in a chain (wall_ff_chain_count < 3) — on the 4th wall (or uncommitted
                // ground/swing launches), stay honest native grab (0x40/0x80, last_win_is_grab_f=1)!
                if (g.is_native_swing_bar) {
                    cand_mask = 0x01u;
                    is_promoted_top_jump = true;
                    wants_bar_perch = true;
                } else if (g_st.wall_ff_committed_f != 0u && g_st.wall_ff_chain_count < 3u) {
                    cand_mask = 0x01u;
                    is_promoted_top_jump = true;
                    is_preferred = false;
                    is_ff_wall_chain_promo = true;
                } else {
                    cand_mask = ((g.mask58 & 0x80u) != 0u) ? 0x80u : 0x40u;
                    is_native_grab = true;
                    is_preferred = false;
                }
            }
        } else if (env.solve_mode == 2u) {
            if (g_st.vault_enable != 0) {
                const float v_sm2_min_dz = GetDesign2MinDz(is_rt, false, g.horiz > kDesign2RtCloseHoriz, env.cam_band);
                const float v_sm2_max_dz = GetDesign2MaxDz(is_rt);
                const float v_sm2_max_h  = GetDesign2MaxHoriz(is_rt);
                if (((g.mask58 & 0x02u) && (g.sub50 == 2u || g.sub50 == 8u)) ||
                    ((g.mask58 & 0x01u) && (g.sub50 == 2u || g.sub50 == 8u)) ||
                    ((g.mask58 & 0x40000u) && g.sub54 == 1u && (g.sub50 == 4u || g.sub50 == 2u)) ||
                    ((g.mask58 & (0x1000u | 0x200000u)) != 0u) ||
                    g.is_converted_swing_pole || g.is_native_swing_bar) {
                    cand_mask = 0x02u;
                } else if (((g.mask58 & 0x80u) != 0u) &&
                           ((g.mask58 & 0x4000u) == 0u) && ((g.mask58 & 0x0800u) == 0u) &&
                           wall_facing_ok && g.dz >= v_sm2_min_dz && g.dz <= v_sm2_max_dz &&
                           g.horiz <= v_sm2_max_h) {
                    // v5.45 (Stage 1B-1): Up-level ledge promotion (0x80/0xC0 -> 0x01, never pure 0x40 mid-wall rungs!)
                    // for BOTH LT (<=1.85m) & RT (<=3.25m)!
                    cand_mask = 0x01u;
                    is_promoted_top_jump = true;
                    const bool close_up_lt = !is_rt && (g.horiz <= kDesign2CloseHoriz) && (g.dz >= 0.30f);
                    if (!g.is_standable_ledge_0x80 && !close_up_lt && env.cam_band != CAM_BAND_UP) is_preferred = false;
                }
            }
        } else if (env.wall_entry_active && (((g.mask58 & 0x80u) != 0u) || ((g.mask58 & 0x40u) != 0u)) &&
                   wall_facing_ok && (g.dz >= 0.25f) && (g.horiz <= 2.40f)) {
            if (g.is_standable_ledge_0x80 && (g.sub54 == 8u || g.sub54 == 0x10u) && g.dz <= 1.85f) {
                cand_mask = 0x01u;
                is_promoted_top_jump = true;
            } else {
                cand_mask = ((g.mask58 & 0x80u) != 0u) ? 0x80u : 0x40u;
                is_native_grab = true;
            }
        } else {
            const float v_max_h = GetDesign2MaxHoriz(is_rt);
            const float v_max_dz = GetDesign2MaxDz(is_rt);
            const float v_min_dz = GetDesign2MinDz(is_rt, false, g.horiz > kDesign2RtCloseHoriz, env.cam_band);
            const bool vault_climb_up_ok = vault_active;
            if (g.is_converted_swing_pole) {
                if (vault_active && g.dz >= v_min_dz && g.dz <= v_max_dz && g.horiz <= v_max_h) {
                    cand_mask = 0x02u;
                } else if (vault_intent) {
                    cand_mask = pole_perch_mask;
                } else if (env.ctx == CTX_SWING && env.cam_band != CAM_BAND_UP) {
                    cand_mask = 0x80u; is_native_grab = true; wants_bar_grab = true;
                } else if (g.dz >= env.bar_grab_min_dz || g.horiz >= 2.40f) {
                    if (env.cam_band == CAM_BAND_UP) { cand_mask = pole_perch_mask; wants_bar_perch = true; }
                    else { cand_mask = 0x80u; is_native_grab = true; wants_bar_grab = true; }
                } else {
                    cand_mask = pole_perch_mask; wants_bar_perch = true;
                }
            } else if ((g.mask58 & 0x1000u) != 0u) {
                if (g.is_overhead_beam && !vault_intent) {
                    if (env.cam_band == CAM_BAND_UP) { cand_mask = 0x1000u; wants_bar_perch = true; }
                    else { cand_mask = 0x80u; wants_bar_grab = true; }
                } else { cand_mask = 0x1000u; }
            } else if ((g.mask58 & 0x200000u) != 0u) {
                if (vault_active && g.dz >= v_min_dz && g.dz <= v_max_dz && g.horiz <= v_max_h) {
                    cand_mask = 0x02u;
                } else if (!vault_intent && !(env.cam_band == CAM_BAND_UP && g.dz >= 0.0f)) {
                    // v5.60 ([A-08]): Natural Dive-to-Swing (0x80 -> 0x0121A149/51 + dive_beam_f=1) on aimed 0x200000 poles
                    // under bare LT/RT; CAM_BAND_UP (dz>=0) & Force-Foot (A) still perch cleanly on top!
                    cand_mask = 0x80u;
                    is_native_grab = true;
                    wants_bar_grab = true;
                } else {
                    cand_mask = 0x200000u;
                    if (!vault_intent && env.cam_band == CAM_BAND_UP && g.dz >= 0.0f) {
                        wants_bar_perch = true;
                    }
                }
            } else if (((g.mask58 & 0x01u) && (g.sub50 == 2u || g.sub50 == 8u ||
                        (vault_active && (g.sub50 == 0u || g.sub50 == 4u)))) ||
                       (vault_active && (g.mask58 & 0x02u) && (g.sub50 == 2u || g.sub50 == 8u))) {
                cand_mask = 0x01u;
            } else if ((g.mask58 & 0x40000u) && g.sub54 == 1u &&
                       (g.sub50 == 4u || ((vault_active || env.ctx == CTX_WALL_EJECT) && g.sub50 == 2u))) {
                cand_mask = 0x40000u;
            } else if (hand_grab_ok) {
                if (g.is_native_swing_bar && vault_active && g.dz >= v_min_dz && g.dz <= v_max_dz && g.horiz <= v_max_h) {
                    cand_mask = 0x02u;
                } else if (vault_climb_up_ok && ((g.mask58 & 0x80u) != 0u) && ((g.mask58 & 0x4000u) == 0u) && ((g.mask58 & 0x0800u) == 0u) &&
                           wall_facing_ok && g.dz >= v_min_dz && g.dz <= v_max_dz && g.horiz <= v_max_h) {
                    // v5.45 (Stage 1B-1): Up-level ledge vault promotion (0x80/0xC0 -> 0x01, never pure 0x40 mid-wall rungs!)
                    cand_mask = 0x01u;
                    is_promoted_top_jump = true;
                    const bool close_up_lt = !is_rt && (g.horiz <= kDesign2CloseHoriz) && (g.dz >= 0.30f);
                    if (!g.is_standable_ledge_0x80 && !close_up_lt && env.cam_band != CAM_BAND_UP) is_preferred = false;
                } else {
                    cand_mask = 0x80u;
                    is_native_grab = true;
                    if (g.is_native_swing_bar && !vault_intent) {
                        wants_bar_grab = true;
                    }
                }
            } else if ((g.mask58 & 0x40000u) && g.sub54 == 1u && g.sub50 == 2u &&
                       (((g.dz > -1.0f && g.dz < -0.5f) || g.dist3d > 3.0f) || ((env.flags20 & 1u) != 0u) ||
                        (env.cam_band == CAM_BAND_DOWN && g.dz <= -0.60f && g.dz > min_dz))) {
                cand_mask = 0x40000u;
            } else if (((env.ctx == CTX_GROUND_NSO) && (env.cam_band == CAM_BAND_DOWN) &&
                        g.is_standable_ledge_0x80 && (g.sub54 == 8u || g.sub54 == 0x10u) &&
                        (g.dz <= -0.55f) && (g.dz > min_dz) &&
                        (g.horiz >= 0.08f) && (g.horiz <= 4.80f) &&
                        (wall_facing_ok || (g.dz <= -0.65f && g.horiz <= 2.20f))) ||
                       ((env.ctx == CTX_GROUND_NSO || env.ctx == CTX_WALL_EJECT) &&
                        g.is_standable_ledge_0x80 && (g.sub54 == 8u || g.sub54 == 0x10u) && wall_facing_ok &&
                        (g.dz >= (vault_active ? v_min_dz : -0.55f)) &&
                        (g.dz <= (vault_active ? v_max_dz : 1.85f)) &&
                        (g.horiz <= (vault_active ? v_max_h : 4.80f)) &&
                        (g.horiz >= 0.80f || g.dz >= 0.35f))) {
                // v4.97/v5.00/v5.04 ([A-02]): Standable perched ledges / chimney tops / balconies / awnings below roof edges
                // promote cleanly to 0x01 foot-step on BOTH LT & RT (incl. close below-edge tops on CAM_BAND_DOWN)!
                cand_mask = 0x01u;
                is_promoted_top_jump = true;
            } else if (vault_climb_up_ok && ((g.mask58 & 0x80u) != 0u) &&
                       ((g.mask58 & 0x4000u) == 0u) && ((g.mask58 & 0x0800u) == 0u) &&
                       !g.is_native_swing_bar && wall_facing_ok &&
                       g.dz >= v_min_dz && g.dz <= v_max_dz && g.horiz <= v_max_h) {
                // v5.45 (Stage 1B-1): Up-level ledge vault fallback (0x80/0xC0 -> 0x01, never pure 0x40 mid-wall rungs!)
                cand_mask = 0x01u;
                is_promoted_top_jump = true;
                const bool close_up_lt = !is_rt && (g.horiz <= kDesign2CloseHoriz) && (g.dz >= 0.30f);
                if (!g.is_standable_ledge_0x80 && !close_up_lt && env.cam_band != CAM_BAND_UP) is_preferred = false;
            } else if ((g.mask58 != 0x80000u) && wall_facing_ok && (g.dz > min_dz)) {
                // v5.63: Keep bare LT/RT surface types honest (retired v5.60 [A-08] bare-RT 0x80 dive hijack!).
                // On CTX_SWING, non-standable wall-grabs (0x40/0x80/0xC0) stay native wall-grabs so swinging
                // naturally transitions onto walls along the parabola without hijacking foot roofs into dives!
                if (env.ctx == CTX_SWING && ((g.mask58 & 0x40u) != 0u) && !g.is_standable_ledge_0x80) {
                    cand_mask = 0x40u;
                    is_native_grab = true;
                } else if (((g.mask58 & 0x80u) != 0u) &&
                    (g.dz <= -0.45f || env.ctx == CTX_SWING || (env.ctx == CTX_WALL_EJECT && g.dz <= 0.15f))) {
                    cand_mask = 0x80u;
                    is_native_grab = true;
                } else {
                    cand_mask = ResolveFallbackMask_158F9F0(g.mask58);
                }
            }
        }

        // Block vanilla dynamic vault (0x02) whenever manual RB vault is NOT armed
        if (cand_mask == 0x02u && g_st.vault_enable == 0) {
            cand_mask = 0x01u;
        }

        // Passive safety cap (+1.85m non-bar / +3.25m bar; explicit A-hold Force-Foot exempted!)
        const bool is_round_pole_or_beam = ((g.mask58 & 0x200000u) != 0u) || ((g.mask58 & 0x1000u) != 0u) || g.is_converted_swing_pole;
        const float foot_max_dz = is_round_pole_or_beam ? 3.25f : 1.85f;
        if (!env.force_foot_prio && !env.horse_flip_perch && g_st.vault_enable == 0 && g.dz > foot_max_dz && IsFootMask(cand_mask)) {
            cand_mask = (is_round_pole_or_beam || wall_facing_ok || g.nlen <= 1e-4f) ? 0x80u : 0u;
        }

        if (cand_mask == 0u) {
            if (env.census_on) {
                const bool needs_wall_dot = ((g.mask58 & 0xC0u) != 0u) || env.force_grab_only;
                if (!wall_facing_ok && g.nlen > 1e-4f && needs_wall_dot) s_census_rows[i].status = "REJ_WALL_DOT";
                else if (g.dz <= min_dz && (needs_wall_dot || ((g.mask58 & 0x40000u) != 0u))) s_census_rows[i].status = "REJ_MIN_DZ";
                else s_census_rows[i].status = "REJ_MASK_RULE";
            }
            continue;
        }
        if (env.census_on) s_census_rows[i].out_mask = cand_mask;

        // v5.97 (Pass 83): Physical anti-low-grab & anti-roof-clip floor-clearance guard (<1.75m below hang side -> REJ_GRAB_TOO_LOW!)
        if (IsGrabMask(cand_mask) && !g.is_native_swing_bar && !g.is_converted_swing_pole &&
            !g.is_any_bar_or_pole && !IsGrabLedgeClearAboveGround(g, 1.75f)) {
            if (env.census_on) s_census_rows[i].status = "REJ_GRAB_TOO_LOW";
            continue;
        }

        if (env.is_vault_hub_exit && !env.force_grab_only && g_st.vault_jump_interrupt_f == 0 &&
            IsGrabMask(cand_mask) && !g.is_native_swing_bar && !g.is_overhead_bar) {
            if (env.census_on) s_census_rows[i].status = "REJ_VAULT_GRAB_B_ONLY";
            continue;
        }

        if (env.wall_climb_gated && !g.is_overhead_bar && !g.is_native_swing_bar && IsGrabMask(cand_mask) &&
            g.horiz <= 1.35f && g.nlen > 0.5f && g.dz >= 0.30f) {
            if (env.census_on) s_census_rows[i].status = "REJ_WALL_GATE";
            continue;
        }

        // L3 Stick Direction Cones (100% unified across LT & RT!)
        const float cfg_pri = (g_cfg.primary_cone_deg >= 10.0f && g_cfg.primary_cone_deg <= 60.0f) ? g_cfg.primary_cone_deg : 22.0f;
        const float cfg_fb  = (g_cfg.fallback_cone_deg >= cfg_pri && g_cfg.fallback_cone_deg <= 85.0f) ? g_cfg.fallback_cone_deg : 38.0f;
        const bool is_passive_ground_af = (env.ctx == CTX_GROUND_NSO) && !env.is_vault_hub_exit && !vault_active &&
                                          !env.force_grab_only && !env.force_foot_prio &&
                                          !env.wall_entry_active && !env.manual_jump_active && !env.flip_armed &&
                                          !env.horse_flip_perch && !g.is_any_bar_or_pole;
        // v5.76/v5.82: Edge-Only passive AutoJump=1 guard — Block-1 (0x15DAAEA) scans mid-surface up to 4.2m ahead,
        // causing early jumps across flat/level awnings & platforms! Cap flat/level/downward (dz < 0.45m) passive
        // Block-1 scans to <= 1.35m while preserving legitimate upward crate/step/wall climbs (dz >= 0.45m).
        if (g_cfg.auto_jump != 0 && is_passive_ground_af && env.caller_rva == 0x15DAAEAu &&
            g.horiz > 1.35f && g.dz < 0.45f) {
            if (env.census_on) s_census_rows[i].status = "REJ_PASSIVE_MID_SURFACE";
            continue;
        }
        // v5.18 ([A-19]): Goldilocks player-aimed Force-Dive cones (34/56 deg ground, 42/64 deg wall/air/vault, 65/90 deg swing) —
        // reliably catches aimed bars/ledges/wall-ejects without 82/135 deg sideways wall vacuum!
        float primary_cone = env.force_grab_only ? std::min(38.0f, std::max(34.0f, cfg_pri + 10.0f)) : cfg_pri;
        float fallback_cone = env.force_grab_only ? std::min(56.0f, std::max(56.0f, cfg_fb + 10.0f)) : cfg_fb;
        if (env.is_vault_hub_exit) {
            if (g_st.vault_rt_carry_f != 0u && !env.force_grab_only && !IsGrabMask(cand_mask)) {
                // v6.17 (Pass 96H): Widened big-gap RT Vault Carry corridor (30/44 deg, lat<=1.90m) so vaults across
                // wide rooftop gaps catch the far roof instead of dropping into 0x0109BB53 mid-air!
                primary_cone = 30.0f;
                fallback_cone = 44.0f;
            } else {
                primary_cone = env.force_grab_only ? 42.0f : 34.0f;
                fallback_cone = env.force_grab_only ? 64.0f : 52.0f;
            }
        } else if (vault_active) {
            // v5.00: Explicit RB vault is NEVER shrunk to passive auto-freerun cone (fixes 34..46 deg no_cand denies!)
            primary_cone = std::max(cfg_pri, 28.0f);
            fallback_cone = std::max(cfg_fb, 52.0f);
        } else if (is_passive_ground_af) {
            const float pas_pri = (g_cfg.passive_edge_cone_deg >= 10.0f && g_cfg.passive_edge_cone_deg <= cfg_pri) ? g_cfg.passive_edge_cone_deg : cfg_pri;
            const float pas_fb  = (g_cfg.passive_edge_fallback_deg >= pas_pri && g_cfg.passive_edge_fallback_deg <= cfg_fb) ? g_cfg.passive_edge_fallback_deg : cfg_fb;
            primary_cone = pas_pri;
            fallback_cone = pas_fb;
        }
        float min_fwd = env.force_grab_only ? 0.04f : 0.08f;
        if (env.ctx == CTX_SWING) {
            if (env.horse_flip_perch) { primary_cone = 180.0f; fallback_cone = 180.0f; min_fwd = -1.50f; }
            else if (env.force_grab_only) { primary_cone = 65.0f; fallback_cone = 90.0f; min_fwd = 0.02f; }
            else {
                // v6.17 (Pass 96G): Keep aim cone crisp (<= 75 deg around your chosen 360-deg stick aim!)
                // even when SwingSideDeg = 180.0 unlocks full 8-way N/NE/E/SE/S/SW/W/NW swing ejects!
                primary_cone = (g_cfg.swing_side_deg > 15.0f) ? std::min(g_cfg.swing_side_deg, 75.0f) : 75.0f;
                fallback_cone = (env.cam_band == CAM_BAND_UP || g.is_any_bar_or_pole)
                    ? std::max(primary_cone, 80.0f) : primary_cone;
                min_fwd = -0.15f;
            }
        } else if (env.ctx == CTX_WALL_EJECT || env.ctx == CTX_AIR) {
            primary_cone = 42.0f;
            fallback_cone = env.force_grab_only ? 64.0f : 62.0f;
            min_fwd = (env.ctx == CTX_WALL_EJECT && env.caller_rva != 0x162C604u && g.horiz <= 0.35f && std::fabs(g.dz) >= 0.55f) ? -0.10f : 0.05f;
        }
        if (g.fwd < min_fwd || g.ang_deg > fallback_cone ||
            (env.is_vault_hub_exit && g_st.vault_rt_carry_f != 0u && !env.force_grab_only && !IsGrabMask(cand_mask) && g.lat > 1.90f)) {
            if (env.census_on) s_census_rows[i].status = "REJ_CONE";
            continue;
        }

        // Unified Camera-Pitch Height-Level Permissions (100% IDENTICAL on LT & RT!)
        //   - CAM_BAND_UP   : Climb/Parkour Up -> rejects deep drops, demotes step-downs.
        //   - CAM_BAND_FWD  : Parkour Level/Forward -> demotes BOTH deep drops & steep high climbs (Tier 2/3),
        //                     never yanks RT up +2.8m or forces LT wall-ejects down when looking level!
        //   - CAM_BAND_DOWN : Parkour Down -> rejects high upward climbs (>+1.25m ground, >=+0.35m wall-eject),
        //                     demotes step-ups so lower awnings/ledges/bars always win!
        const bool is_raw_overhead_swing = !g.is_overhead_bar && g.is_native_swing_bar && (cand_mask == 0x80u) &&
                                           (g.dz >= 0.40f) && (g.dz <= 5.40f) && (g.horiz >= 0.20f);
        const bool is_wall_entry_cand = env.wall_entry_active && IsGrabMask(cand_mask) && (g.horiz <= 2.40f) && (g.dz >= 0.25f);
        const float g_h_ref = (g.horiz > 0.35f) ? g.horiz : 0.35f;
        const float g_elev_deg = std::atan2(g.dz - g_cfg.cam_ref_height, g_h_ref) * 57.2957795f;
        const float g_ray_err = (env.cam_align >= 0.35f) ? std::fabs(g_elev_deg - env.ray_target_deg) : 99.0f;
        const bool g_cam_ray_aimed = (env.cam_align >= 0.35f && g_ray_err <= 16.0f);
        // v5.45 (Stage 1B-1): Close direct obstacles (<= 1.65m, dz <= +1.85m) stay immune ONLY when matching camera pitch
        // intent (FWD, or UP with dz >= 0.35m, or DOWN with dz <= 0.35m) so flat crates never override UP-aimed ledges!
        const bool close_cam_aligned = (env.cam_band == CAM_BAND_FWD) ||
                                       (env.cam_band == CAM_BAND_UP && g.dz >= 0.35f) ||
                                       (env.cam_band == CAM_BAND_DOWN && g.dz <= 0.35f);
        const bool is_close_direct_vault = vault_active && close_cam_aligned &&
                                           (g.horiz <= (is_rt ? kDesign2RtCloseHoriz : kDesign2CloseHoriz)) &&
                                           (g.dz <= kDesign2MaxDz);
        // v5.72: ZERO camera-pitch hard vetoes! Camera pitch ONLY sets soft high-vs-low preference
        // (is_preferred = false -> -2.20 tie-break) when multiple targets exist; if a valid target is in front of you,
        // you ALWAYS go to it whether you are looking up, level, or down!
        bool is_hard_drop = false;
        if (!is_wall_entry_cand && !env.horse_flip_perch && !is_close_direct_vault) {
            if (env.force_grab_only) {
                if (!g.is_same_obj) {
                    if (env.cam_band == CAM_BAND_DOWN && g.dz > 1.25f && !g.is_native_swing_bar) {
                        is_preferred = false;
                    } else if (env.cam_band == CAM_BAND_UP && g.hlevel == HLEVEL_DEEP_DROP) {
                        is_hard_drop = true;
                        is_preferred = false;
                    }
                }
            } else if (env.cam_band == CAM_BAND_FWD) {
                is_hard_drop = (g.hlevel == HLEVEL_DEEP_DROP) || (env.ctx == CTX_SWING && g.dz < -1.10f);
                const bool is_steep_climb_on_fwd = (g.hlevel == HLEVEL_HIGH_STEEP) && !g.is_overhead_bar && !g.is_native_swing_bar && !g_cam_ray_aimed;
                if (is_hard_drop || is_steep_climb_on_fwd) is_preferred = false;
            } else if (env.cam_band == CAM_BAND_UP) {
                is_hard_drop = (g.hlevel == HLEVEL_STEP_DOWN || g.hlevel == HLEVEL_DEEP_DROP);
                if (is_hard_drop) is_preferred = false;
            } else if (env.cam_band == CAM_BAND_DOWN) {
                if ((env.ctx == CTX_WALL_EJECT && g.dz >= 0.35f && !g.is_native_swing_bar) ||
                    (g.dz > 0.35f && !g.is_native_swing_bar) ||
                    (g.hlevel == HLEVEL_STEP_UP || g.hlevel == HLEVEL_HIGH_STEEP)) {
                    is_preferred = false;
                }
            }
        }

        // v5.64/v5.72: Unified walkable-topology self-filter for BOTH A-hold Force-Foot AND passive AutoJump=1!
        // Scopes NSO self-handrail strictly to same-level underfoot segments (|dz| <= 0.35m) so real step-ups
        // (+0.74m ledges dead ahead on 0x17065DA) are NEVER killed as self-slope!
        const bool suppress_walkable_noise = env.force_foot_prio || is_passive_ground_af;
        const bool check_self_surface = (env.ctx == CTX_GROUND_NSO) && !env.horse_flip_perch && !env.force_grab_only &&
                                        !g.is_any_bar_or_pole;
        const bool is_self_slope_0x40000 = check_self_surface && ((g.mask58 & 0x40000u) != 0u) &&
                                           (cand_mask == 0x40000u || cand_mask == 0x01u) &&
                                           (vault_active
                                               ? (g.horiz < 0.90f && g.dz >= -0.25f && g.dz <= 0.25f)
                                               : ((suppress_walkable_noise && g_st.on_nso_f == 0u)
                                                   ? (((g.horiz <= 2.35f) && (g.dz >= -1.25f && g.dz <= 1.15f) &&
                                                       (std::fabs(g.slope_deg) <= 42.0f)) ||
                                                      (is_passive_ground_af && g.horiz < 1.80f &&
                                                       g.dz >= -1.00f && g.dz <= 0.85f))
                                                   : (g.horiz <= 1.15f && g.dz >= -0.55f && g.dz <= 0.35f)));
        const bool is_self_foot_underfoot = check_self_surface && IsFootMask(cand_mask) &&
                                            (vault_active
                                                ? (((g.mask58 & 0x02u) == 0u)
                                                    ? (g.horiz < 0.85f && g.dz >= -0.25f && g.dz <= 0.25f)
                                                    : (g.horiz < 0.35f && g.dz >= -0.20f && g.dz <= 0.20f))
                                                : (is_passive_ground_af
                                                    ? (is_rt
                                                        ? (g.horiz < 1.45f && g.dz >= -0.45f && g.dz <= 0.40f)
                                                        : (g.horiz < 0.65f && g.dz >= -0.25f && g.dz <= 0.25f))
                                                    : (env.force_foot_prio
                                                        ? (g.horiz < 0.85f && g.dz >= -0.45f && g.dz <= 0.65f)
                                                        : (g.horiz < 0.70f && g.dz >= -0.35f && g.dz <= 0.35f))));
        const bool is_self_handrail_ramp = check_self_surface && !vault_active && suppress_walkable_noise &&
                                           (g_st.on_nso_f != 0u) && (env.caller_rva == 0x1704A34u || env.force_foot_prio) &&
                                           (cand_mask == 0x01u || (cand_mask == 0x40000u && is_passive_ground_af)) &&
                                           (g.horiz <= 1.50f) && (g.dz >= -0.35f && g.dz <= 0.35f) &&
                                           (std::fabs(g.slope_deg) <= 35.0f);
        const bool is_passive_low_overhang = check_self_surface && !vault_active && is_passive_ground_af &&
                                             IsGrabMask(cand_mask) &&
                                             (is_rt
                                                 ? (g.horiz < 1.35f && g.dz >= -0.45f && g.dz <= 0.85f)
                                                 : (g.horiz < 0.55f && g.dz >= -0.25f && g.dz <= 0.45f));
        if (is_self_slope_0x40000 || is_self_foot_underfoot || is_self_handrail_ramp || is_passive_low_overhang) {
            if (env.census_on) s_census_rows[i].status = "REJ_SELF_SLOPE";
            continue;
        }
        // v5.69/v5.72: Stop passive ground AutoJump=1 from pulling Ezio sideways onto off-axis handrails (ang > 20 deg)
        // while letting straight-ahead runs (ang <= 20 deg) flow cleanly over low 0x3 barriers instead of slamming into walls!
        if (is_passive_ground_af &&
            (env.caller_rva == 0x15DAAEAu || env.caller_rva == 0x15DB5C9u) &&
            ((g.mask58 & 0x02u) != 0u) && IsFootMask(cand_mask) &&
            (g.ang_deg > 20.0f) &&
            IsCandThinHandrailBarrier(g, env.aim_x, env.aim_y)) {
            if (env.census_on) s_census_rows[i].status = "REJ_PASSIVE_RAIL";
            continue;
        }
        // v5.64: Prevent LB Flips from snapping to tiny close points (<2.0m non-drop curbs/lips -> pogo-stick flips!)
        // and stop Force-Foot/Force-Grab micro self-snaps (<0.65m level) on walls/swings.
        if (env.flip_armed && !env.horse_flip_perch && env.ctx != CTX_WALL_EJECT &&
            ((g.mask58 & 0x0800u) == 0u) && (g.horiz < 2.00f && g.dz > -1.35f)) {
            if (env.census_on) s_census_rows[i].status = "REJ_FLIP_CLOSE";
            continue;
        }
        // v6.02 (Pass 88) / v6.17 (Pass 96F): Free-Hang Bar Swing (0x0292655B, jump_type==3) Anvil Engine Invariants:
        //   1) +0x00BBA720 -> +0x00BBBF00 -> +0x00BB30A0 (+0x00BB3187 crash!): 0x0292655B only has an 8-float forward
        //      blendspace weight array [0..7]. Because Hook #22 (Pass 96F) transactionally aligns Entity.Forward to
        //      (env.aim_x, env.aim_y) on launch (and restores on stay-on-bar), Anvil's SignedAngle2D(Entity.Forward, Target)
        //      equals g.ang_deg! Guard g.fwd >= 0.30m && g.ang_deg <= 80.0 deg (safe margin below 90 deg PI/2 cliff)
        //      while keeping full directional +/-75 deg swing ejects 100% open!
        //   2) Walkable Overhang / Same-Structure Topside Reject: Ezio's hands sit +2.00..+2.45m above player_coords.z.
        //      Reject steep walkable topsides at/above hand height (dz>=1.85m, h<=3.00m, slope>=38 deg) & tangential
        //      same-overhang edges (dot_dir<0.30, live solve=85/86 dz=+2.39m dot_dir=0.00) plus same-beam overhead perches
        //      (use Y Horse Flip for same-bar perch; opposite roofs/walls/bars across gaps remain 100% intact!).
        if (env.ctx == CTX_SWING && !env.horse_flip_perch) {
            if (g.horiz < 0.65f && (g.dz > 1.00f || g.slope_deg > 65.0f)) {
                if (env.census_on) s_census_rows[i].status = "REJ_SWING_OVERHEAD";
                continue;
            }
            if (g.fwd < 0.30f || (g.horiz > 0.05f && g.ang_deg > 80.0f)) {
                if (env.census_on) s_census_rows[i].status = "REJ_SWING_HEMISPHERE";
                continue;
            }
            if (g.dz >= 1.85f) {
                const bool same_beam_perch = IsFootMask(cand_mask) && g.horiz <= 1.50f && g.slope_deg >= 48.0f;
                const bool overhang_walk_top = !g.is_any_bar_or_pole && IsFootMask(cand_mask) &&
                                               g.horiz <= 3.00f && g.slope_deg >= 38.0f;
                const bool overhang_side_lip = !g.is_any_bar_or_pole &&
                                               (IsFootMask(cand_mask) || g.is_standable_ledge_0x80) &&
                                               g.horiz <= 3.20f && g.nlen > 0.50f && g.dot_dir < 0.30f;
                if (same_beam_perch || overhang_walk_top || overhang_side_lip) {
                    if (env.census_on) s_census_rows[i].status = "REJ_SWING_TOPSIDE";
                    continue;
                }
            }
        }
        if ((env.ctx == CTX_WALL_EJECT || env.ctx == CTX_SWING) &&
            (env.force_foot_prio || env.force_grab_only) &&
            !g.is_same_obj && !g.is_any_bar_or_pole &&
            (g.horiz < 0.65f && std::fabs(g.dz) < 0.50f)) {
            if (env.census_on) s_census_rows[i].status = "REJ_SELF_SLOPE";
            continue;
        }
        if (IsFootMask(cand_mask)) saw_foot_cand = true;
        if (is_wall_entry_cand) out.saw_wall_entry_grab = true;
        // v5.78/v5.94/v6.01: Stop NSO wall-top / fence / rail jump-spam (both 0x1704A34 Run & 0x17065DA Idle!):
        //   1) Stair-rail & angled handrail pogo filter on 0x1704A34.
        //   2) Physical Havok midpoint check (IsContinuousNsoWalkSurface) on BOTH 0x1704A34 & 0x17065DA:
        //      if there is solid continuous wall-top/fence right underneath the chord (no air gap!), reject
        //      so Ezio runs smoothly along the fence/wall top instead of hopping down it — while jumping OFF
        //      the fence (air gap, higher ledge, lower roof, bar, or explicit A/LB/RB) works immediately!
        if (!vault_active && !env.flip_armed && !env.force_grab_only && !env.manual_jump_active && !g.is_any_bar_or_pole) {
            const bool is_nso_run_caller = (env.caller_rva == 0x1704A34u);
            const float rail_max_dz = is_rt ? 0.85f : 0.30f;
            const bool is_rail_pogo_cand = (((g.mask58 & 0x40000u) != 0u) && std::fabs(g.dz) < rail_max_dz) ||
                                           (((g.mask58 & 0x03u) != 0u) && std::fabs(g.dz) < 0.30f);
            if (is_nso_run_caller && is_rail_pogo_cand && g.horiz < 1.85f && g.ang_deg < 25.0f) {
                if (env.census_on) s_census_rows[i].status = "REJ_STAIR_RAIL_SPAM";
                continue;
            }
            if (is_nso_caller && (IsFootMask(cand_mask) || cand_mask == 0x40000u) &&
                IsContinuousNsoWalkSurface(g)) {
                if (env.census_on) s_census_rows[i].status = "REJ_NSO_CONT_SURFACE";
                continue;
            }
        }

        const bool cand_vault_eligible = !vault_active || IsCandVaultEligibleForSolve(env, g, cand_mask, is_rt);
        const bool cand_vault_direct = vault_active && IsCandVaultDirectForSolve(env, g, cand_mask, cand_vault_eligible, is_rt);
        valid_cands[valid_cnt++] = {
            i, g.mask58, cand_mask, g.sub54, g.wx, g.wy, g.wz, g.dx, g.dy, g.dz, g.horiz, g.dist3d, g.fwd, g.lat, g.ang_deg,
            (g.ang_deg <= primary_cone), is_native_grab, is_preferred, g.is_skip_target, g.is_same_obj,
            g.is_native_swing_bar, g.is_converted_swing_pole, g.is_any_bar_or_pole, g.is_overhead_bar, is_raw_overhead_swing, wants_bar_grab, wants_bar_perch,
            is_hard_drop, is_promoted_top_jump, is_ff_wall_chain_promo, cand_vault_eligible, cand_vault_direct, g.hlevel, g.slope_deg
        };
    }

    // v5.63: SINGLE-PARABOLA CURVE SELECTOR (replaces the 15-bonus / tier slot machine!)
    //   One C0-continuous ballistic parabola z_arc(x) = s0*x - k*x^2 driven strictly by:
    //     - Trigger (LT=controlled short-mid vs RT=athletic far) + continuous camera pitch angle
    //     - Exact corridor clearance along that parabola (EvaluateParabolicCorridorPath)
    //     - Pure geometric distance to the curve (vertical miss |dz - z_arc(fwd)| + lateral miss |lat|)
    //     - Clean tie-breaks ONLY for explicit player modifiers (Force-Foot A, Force-Grab B, HorseFlip Y, Vault RB).
    const bool vault_active_solve = (g_st.vault_enable != 0) && !env.is_vault_hub_exit &&
                                    (env.ctx == CTX_GROUND_NSO);
    // v5.65: On elevated bar swings / perches where camera naturally hangs downward inside FWD,
    // keep the FWD parabola from diving straight into the street!
    const float cp_eff_deg = (env.cam_band == CAM_BAND_FWD &&
                              (env.ctx == CTX_SWING || env.caller_rva == 0x17065DAu))
                                 ? std::max(env.eff_deg, -12.0f) : env.eff_deg;
    const ControlParabola cp = EvalControlParabola(is_rt, cp_eff_deg);
    const float sweet_fwd = is_rt ? (0.88f * cp.dist)
                          : ((env.cam_band == CAM_BAND_DOWN) ? (0.75f * cp.dist) : std::min(1.65f, 0.65f * cp.dist));

    int32_t win_tier = -1;
    float win_score = -1e30f;
    for (int32_t vi = 0; vi < valid_cnt; ++vi) {
        const PolicyCand& c = valid_cands[vi];

        // Shared 3-Axis Parabolic Over/Under & Outward Wall Corridor Guard
        float c_clear_pop_h = 0.0f;
        float c_max_pop_h = 9.0f;
        float c_bow_x = 0.0f, c_bow_y = 0.0f;
        bool c_cleared_over = false;
        if (!out.saw_wall_entry_grab &&
            !EvaluateParabolicCorridorPath(env, geos, geo_cnt, c, prof, &c_clear_pop_h, &c_cleared_over,
                                           &c_max_pop_h, &c_bow_x, &c_bow_y)) {
            if (env.census_on) s_census_rows[c.idx].status = "REJ_OCCLUDED";
            continue;
        }

        float score = 0.0f;
        if (env.horse_flip_perch) {
            const bool is_bar_or_beam = (c.cand_mask == 0x1000u || c.cand_mask == 0x200000u || c.is_converted_swing_pole);
            const float bar_bonus = (is_bar_or_beam && c.horiz <= 1.25f) ? 20.0f : (is_bar_or_beam ? 4.0f : 0.0f);
            score = bar_bonus - 6.0f * c.horiz - 2.0f * std::fabs(c.dz - 0.85f);
        } else if (out.saw_wall_entry_grab) {
            const bool is_wall_grab = IsGrabMask(c.cand_mask) && c.horiz <= 2.40f && c.dz >= 0.25f;
            score = is_wall_grab
                ? (is_rt ? (12.00f + 2.40f * c.dz - 0.35f * c.horiz - 1.40f * c.lat)
                         : (12.00f - 2.20f * c.dz - 1.20f * c.horiz - 1.40f * c.lat))
                : (-6.00f - c.dist3d - c.lat);
        } else {
            // 1) Pure 3D distance to your LT/RT + Camera-Pitch Control Parabola:
            //    - Landings match the pitch-tilted aim curve z_aim(x)
            //    - Overhead bars / swing grabs & level swing beams (sub54==0x10) intersect the upward flight arch z_arc(x)!
            const bool is_swing_beam_or_bar = (env.ctx == CTX_SWING) &&
                (c.is_any_bar_or_pole || (((c.raw_mask & (0x01u | 0x03u | 0x80u)) != 0u) && c.sub54 == 0x10u && c.dz >= -0.25f));
            const float x_eval = std::max(0.25f, c.horiz);
            const float z_aim = cp.EvalAimRayZ(x_eval);
            const float z_arc = cp.EvalFlightArcZ(x_eval);
            const float dz_err = (c.is_any_bar_or_pole || c.wants_bar_grab || is_swing_beam_or_bar)
                ? std::min(std::fabs(c.dz - z_aim), std::fabs(c.dz - z_arc))
                : std::fabs(c.dz - z_aim);
            const float dist_fit = std::fabs(c.fwd - sweet_fwd);
            const float c_bow_mag = std::sqrt(c_bow_x * c_bow_x + c_bow_y * c_bow_y);
            const float arc_warp_pen = 1.80f * c_clear_pop_h + 1.60f * c_bow_mag;

            // 2) Explicit modifier preference ONLY (no competing magic bonuses!)
            const bool pitch_mismatched_vault_direct = vault_active_solve && c.is_vault_direct &&
                ((env.cam_band == CAM_BAND_UP && c.dz < 0.45f) ||
                 (env.cam_band == CAM_BAND_DOWN && c.dz > 0.35f));
            float mod_bonus = 0.0f;
            if (env.force_grab_only) {
                mod_bonus = (c.native_grab ? 3.00f : 0.80f) +
                            ((c.wants_bar_grab && c.lat <= 1.15f) ? 1.50f : 0.0f) +
                            (c.is_same_obj ? 6.00f : 0.0f);
            } else if (env.force_foot_prio) {
                if (IsFootMask(c.cand_mask)) mod_bonus = c.is_promoted_top_jump ? 1.20f : 2.80f;
                else if (saw_foot_cand && IsGrabMask(c.cand_mask)) mod_bonus = -2.00f;
            } else if (vault_active_solve && c.is_vault_direct && !pitch_mismatched_vault_direct) {
                mod_bonus = (c.is_promoted_top_jump ? 1.00f : 2.50f) - 1.20f * c.horiz;
            } else if (env.is_vault_hub_exit && saw_foot_cand && IsGrabMask(c.cand_mask) &&
                       !c.wants_bar_grab && !c.is_native_swing_bar && !(env.cam_band == CAM_BAND_UP && c.dz >= 0.65f)) {
                mod_bonus = -1.50f;
            } else if ((c.is_any_bar_or_pole || is_swing_beam_or_bar) && c.lat <= 0.90f && !(env.cam_band == CAM_BAND_DOWN && c.dz >= 0.0f)) {
                mod_bonus = c.wants_bar_grab ? 1.45f : (is_swing_beam_or_bar && !c.is_any_bar_or_pole ? 1.25f : 0.85f);
            } else if (IsFootMask(c.cand_mask)) {
                // Clean tie-break when Anvil emits co-located 0x01 foot + 0x80 grab on the exact same ledge vertex
                mod_bonus = c.is_promoted_top_jump ? 0.05f : 0.15f;
            }
            if (!c.is_preferred) {
                mod_bonus -= 2.20f;
            }

            // 3) Clean geometric score with unmistakable LT (close in-between steps) vs RT (far post-vanilla athletic):
            //    - LT (!is_rt): favors every close stepping stone, mini-hop, close beam & high-to-low drop-catch!
            //    - RT (is_rt):  actively rewards post-vanilla athletic strides (>=2.80m fwd or >=1.35m up or big drop)
            //                   so RT skips Step 1 -> Step 2 when capable while still hitting close targets if alone!
            float reach_drive_bonus = 0.0f;
            float fwd_fit_w = 0.40f;
            if (vault_active_solve && c.is_vault_direct && !pitch_mismatched_vault_direct) {
                fwd_fit_w = 0.0f;
            } else if (!vault_active_solve && !env.force_grab_only) {
                if (!is_rt) {
                    fwd_fit_w = (env.cam_band == CAM_BAND_DOWN) ? 0.25f : 0.55f;
                    if (env.cam_band != CAM_BAND_DOWN) {
                        reach_drive_bonus = -0.20f * c.horiz;  // Close step-by-step proximity preference on FWD/UP
                    }
                    if (c.dz <= -0.35f && c.horiz <= 3.20f) {
                        reach_drive_bonus += 0.65f;  // Natural LT high-to-low beam jumps & drop-and-catch!
                    }
                } else {
                    fwd_fit_w = 0.45f;
                    const bool beyond_vanilla = (c.fwd >= 2.80f) || (c.dz >= 1.35f) ||
                                                (env.cam_band == CAM_BAND_DOWN && c.dz <= -1.80f && c.horiz >= 2.40f);
                    // v6.14 (Pass 95C-4): On CTX_SWING, never reward a distant 0x40 sheer wall behind a level bar/beam!
                    const bool swing_sheer_wall = (env.ctx == CTX_SWING) && (c.cand_mask == 0x40u) && !is_swing_beam_or_bar;
                    if (beyond_vanilla && c.in_primary && !swing_sheer_wall) {
                        reach_drive_bonus = 0.60f;   // Athletic RT Step-1 skip -> Step-2 far/high reach (never steals aimed bars!)
                    }
                }
            }
            // v6.14 (Pass 95C-4): On CTX_SWING, weight toward live camera-center sightline when looking roughly forward
            // so visible bars/ledges right in front of the camera beat peripheral/off-screen walls!
            float swing_cam_sight_pen = 0.0f;
            if (env.ctx == CTX_SWING && !env.horse_flip_perch && env.cam_align >= 0.25f && c.horiz > 0.10f) {
                const float ch2 = g_st.cam_forward.x * g_st.cam_forward.x + g_st.cam_forward.y * g_st.cam_forward.y;
                if (ch2 > 1e-6f && std::isfinite(ch2)) {
                    const float inv_ch = 1.0f / std::sqrt(ch2);
                    const float cam_sight_dot = std::clamp(
                        (c.dx * (g_st.cam_forward.x * inv_ch) + c.dy * (g_st.cam_forward.y * inv_ch)) / c.horiz,
                        -1.0f, 1.0f);
                    swing_cam_sight_pen = 1.60f * std::max(0.0f, 1.0f - cam_sight_dot);
                }
            }
            // v6.23 (Pass 96Q): Distance-invariant angular lateral scoring (2.50 * |sin(theta)| for horiz >= 1.50m,
            // singularity-free close floor, exact 2.50m scale parity with existing modifiers & passive quality floor!)
            const float lat_ang = c.lat * (2.50f / std::max(1.50f, c.horiz));
            score = -2.20f * dz_err
                    - 2.60f * lat_ang
                    - 0.80f * lat_ang * lat_ang
                    - fwd_fit_w * dist_fit
                    - arc_warp_pen
                    - swing_cam_sight_pen
                    + mod_bonus
                    + reach_drive_bonus;

            // v5.64/v5.72: Passive auto-flow quality floor — only filter off-axis (>18 deg) ugly low slopes,
            // NEVER drop a dead-center forward target (ang <= 18 deg) regardless of camera pitch!
            const bool is_passive_solve = (env.ctx == CTX_GROUND_NSO) && !env.is_vault_hub_exit && !vault_active_solve &&
                                          !env.force_grab_only && !env.force_foot_prio && !env.wall_entry_active &&
                                          !env.manual_jump_active && !env.flip_armed && !env.horse_flip_perch;
            if (is_passive_solve && IsFootMask(c.cand_mask) && !c.is_any_bar_or_pole &&
                std::fabs(c.dz) < 1.05f && c.horiz < 2.20f &&
                (c.ang_deg > 18.0f) && score < -3.60f) {
                if (env.census_on) {
                    s_census_rows[c.idx].status = "REJ_PASSIVE_QUAL";
                    s_census_rows[c.idx].score = score;
                }
                continue;
            }
        }

        // Minimal structural tier: only separates primary aim cone / skip-target / direct vault — ZERO score-overriding tiers!
        int32_t tier = c.is_skip_target ? 0 : (c.in_primary ? 2 : 1);
        if (vault_active_solve) {
            if (!c.is_vault_eligible) {
                tier = 0;
            } else if (c.is_vault_direct) {
                const bool pitch_mismatched_direct =
                    (env.cam_band == CAM_BAND_UP && c.dz < 0.45f) ||
                    (env.cam_band == CAM_BAND_DOWN && c.dz > 0.35f);
                tier = pitch_mismatched_direct ? (c.in_primary ? 3 : 2) : (c.in_primary ? 4 : 3);
            } else {
                tier = c.in_primary ? 3 : 2;
            }
        }
        if (env.census_on) {
            s_census_rows[c.idx].status = "PASS";
            s_census_rows[c.idx].tier = tier;
            s_census_rows[c.idx].score = score;
        }
        if (out.win_idx < 0 || tier > win_tier || (tier == win_tier && score > win_score)) {
            out.win_idx = c.idx; out.win_mask = c.cand_mask; out.win_raw = c.raw_mask;
            out.win_wx = c.wx; out.win_wy = c.wy; out.win_wz = c.wz;
            out.win_horiz = c.horiz; out.win_dz = c.dz;
            out.win_hlevel = c.hlevel; out.win_slope_deg = c.slope_deg;
            out.win_bar_grab = c.wants_bar_grab; out.win_bar_perch = c.wants_bar_perch;
            out.win_is_native_bar = c.is_native_swing_bar || c.is_any_bar_or_pole;
            out.win_is_converted_pole = c.is_converted_swing_pole;
            out.win_ff_wall_chain_promo = c.is_ff_wall_chain_promo;
            out.win_clear_pop_h = c_clear_pop_h;
            out.win_max_pop_h = c_max_pop_h;
            out.win_out_bow_x = c_bow_x;
            out.win_out_bow_y = c_bow_y;
            win_tier = tier; win_score = score;
        }
    }

    out.valid_cnt = valid_cnt;
    return out;
}

extern "C" void __cdecl RankParkourTargetHelper(uint8_t* ebx, uint8_t* ebp) {
    g_st.ranked_winner_idx = -1;
    if (!ebx || !ebp) return;
    if (g_cfg.enabled == 0 || g_st.force_untargeted_flat_flip_f != 0) return;

    // Player-only guard (never touch NPC solves!)
    const uint8_t* origin_mat = *reinterpret_cast<const uint8_t* const*>(ebx + 0x0C);
    if (!origin_mat || g_st.pEntity == 0) return;
    const Vec4* origin_v = reinterpret_cast<const Vec4*>(ebp - 0xF0);
    const float ox = origin_v->x;
    const float oy = origin_v->y;
    const float oz = origin_v->z;
    const bool has_pcoords = (std::fabs(g_st.player_coords.x) + std::fabs(g_st.player_coords.y) + std::fabs(g_st.player_coords.z)) > 1e-4f;
    const float pdx = ox - g_st.player_coords.x;
    const float pdy = oy - g_st.player_coords.y;
    const float pdz = oz - g_st.player_coords.z;
    const bool is_player =
        (g_st.solve_is_player_f != 0) ||
        (reinterpret_cast<uintptr_t>(origin_mat) == static_cast<uintptr_t>(g_st.pEntity) + 0x10u) ||
        (has_pcoords && (pdx * pdx + pdy * pdy + pdz * pdz < 0.02f));
    if (!is_player) return;

    uint8_t* out_bool = *reinterpret_cast<uint8_t**>(ebx + 0x10);
    uint32_t* out_mask = *reinterpret_cast<uint32_t**>(ebx + 0x08);

    // 1) CT #05 Forced Freeform ((LT|RT)+X held): register ZERO targets (100% pure untargeted free-air),
    //    AND (v4.40) run Obstacle-Avoiding Freeform Parabola scan on the launch corridor before returning -2!
    //    (v5.06: allow Phase-1 direct vault entry when user held X first then tapped RB at a close obstacle!)
    if (g_st.freeform_enable != 0 && g_st.on_vault_f == 0 && g_st.vault_enable == 0) {
        const float rx_ff = has_pcoords ? g_st.player_coords.x : ox;
        const float ry_ff = has_pcoords ? g_st.player_coords.y : oy;
        const float rz_ff = has_pcoords ? g_st.player_coords.z : oz;
        float aim_x_ff = 0.0f, aim_y_ff = 0.0f, alen_ff = 0.0f;
        if (g_st.stick_parkour_pushed_f != 0) {
            aim_x_ff = g_st.direction_input.x;
            aim_y_ff = g_st.direction_input.y;
            alen_ff = std::sqrt(aim_x_ff * aim_x_ff + aim_y_ff * aim_y_ff);
        }
        if (alen_ff <= 1e-4f) {
            const float ch_ff = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x + g_st.cam_forward.y * g_st.cam_forward.y);
            if (ch_ff > 1e-4f) { aim_x_ff = g_st.cam_forward.x; aim_y_ff = g_st.cam_forward.y; alen_ff = ch_ff; }
        }
        if (alen_ff <= 1e-4f) {
            const Vec4* aim_v_ff = reinterpret_cast<const Vec4*>(ebp - 0xE0);
            aim_x_ff = aim_v_ff->x; aim_y_ff = aim_v_ff->y;
            alen_ff = std::sqrt(aim_x_ff * aim_x_ff + aim_y_ff * aim_y_ff);
        }
        if (alen_ff > 1e-4f) { aim_x_ff /= alen_ff; aim_y_ff /= alen_ff; }
        else { ComputeUnitAim2D(&aim_x_ff, &aim_y_ff); }

        const CamBand ff_band = ComputeCamBandForAim(aim_x_ff, aim_y_ff);
        const bool ff_is_rt = (g_st.target_rank_mode == 2);
        const float max_fwd_scan = (ff_band == CAM_BAND_UP) ? 4.50f : ((ff_band == CAM_BAND_FWD) ? 4.00f : 2.25f);
        const float max_lat_scan = (ff_band == CAM_BAND_UP) ? 1.05f : ((ff_band == CAM_BAND_FWD) ? 1.00f : 0.95f);
        const float max_dz_scan  = (ff_band == CAM_BAND_UP) ? 2.40f : ((ff_band == CAM_BAND_FWD) ? 1.95f : 1.25f);
        const float clear_margin = (ff_band == CAM_BAND_UP) ? 0.30f : ((ff_band == CAM_BAND_FWD) ? 0.24f : 0.22f);
        const float max_ff_pop   = (ff_band == CAM_BAND_UP) ? (ff_is_rt ? 0.95f : 0.65f)
                                 : ((ff_band == CAM_BAND_FWD) ? (ff_is_rt ? 0.80f : 0.55f)
                                 : (ff_is_rt ? 0.50f : 0.38f));
        float req_ff_pop = (ff_band == CAM_BAND_UP) ? (ff_is_rt ? 0.35f : 0.22f) : 0.0f;

        const uint8_t* ff_vec = *reinterpret_cast<const uint8_t* const*>(ebx + 0x14);
        const uint8_t* ff_base = ff_vec ? *reinterpret_cast<const uint8_t* const*>(ff_vec) : nullptr;
        const int32_t ff_cnt = *reinterpret_cast<const int32_t*>(ebp - 0xAC);
        if (ff_base != nullptr && ff_cnt > 0) {
            const int32_t lim = (ff_cnt < 128) ? ff_cnt : 128;
            const float h_flight = ff_is_rt ? 6.00f : 4.65f;
            const float base_apex = ff_is_rt ? 0.65f : 0.45f;
            const float s1 = std::sqrt(base_apex);
            const float s2 = std::sqrt(base_apex + 3.00f);
            const float s_sum = s1 + s2;
            for (int32_t fi = 0; fi < lim; ++fi) {
                const uint8_t* fc = ff_base + static_cast<size_t>(fi) * 0x70u;
                const uint32_t fmask = *reinterpret_cast<const uint32_t*>(fc + 0x58);
                if (fmask == 0u) continue;
                const Vec4* fp = reinterpret_cast<const Vec4*>(fc + 0x00);
                const float fdx = fp->x - rx_ff;
                const float fdy = fp->y - ry_ff;
                const float fdz = fp->z - rz_ff;
                if (fdz < 0.25f || fdz > max_dz_scan) continue;
                const float ffwd = fdx * aim_x_ff + fdy * aim_y_ff;
                if (ffwd < 0.30f || ffwd > max_fwd_scan) continue;
                const float flat = std::fabs(-fdx * aim_y_ff + fdy * aim_x_ff);
                if (flat > max_lat_scan) continue;
                float u = ffwd / h_flight;
                if (u < 0.08f) u = 0.08f;
                if (u > 0.88f) u = 0.88f;
                const float t_off = u * s_sum - s1;
                const float z_arc = base_apex - t_off * t_off;
                const float lift_basis = std::max(0.28f, 4.0f * u * (1.0f - u));
                if (fdz + clear_margin > z_arc) {
                    const float need = (fdz + clear_margin - z_arc) / lift_basis;
                    if (need > req_ff_pop) req_ff_pop = need;
                }
            }
        }
        if (req_ff_pop > max_ff_pop) req_ff_pop = max_ff_pop;
        g_st.freeform_clear_pop_h = req_ff_pop;
        g_st.freeform_clear_band = static_cast<uint8_t>(ff_band);
        g_st.freeform_clear_tick = g_st.tick_counter;

        if (out_bool) *out_bool = 0;
        if (out_mask) *out_mask = 0x80000000u;
        g_st.ranked_winner_idx = -2;
        return;
    }
    g_st.freeform_clear_pop_h = 0.0f;

    // 2) Preserve Kiosk / haystack Leap of Faith unless Freeform, Force-Grab, or Force-Foot is active (v5.26!)
    int32_t& kiosk_idx = *reinterpret_cast<int32_t*>(ebp - 0xF4);
    if (kiosk_idx != -1) {
        if ((g_st.forced_hang_enable != 0 || g_st.forced_step_enable != 0) && g_st.flip_haybale_priority_f == 0) {
            kiosk_idx = -1;
        } else {
            return;
        }
    }

    // 3) Vanilla targeting passthrough for Roam, Combat, LT+RT Chase, and Hiding Spots (v4.77)
    if (g_cfg.parkour_context == 0 || g_st.v4_vanilla_target_f != 0 || g_st.target_rank_mode == 0 || g_st.on_hide_f != 0) {
        return;
    }

    const uint8_t* cand_vec = *reinterpret_cast<const uint8_t* const*>(ebx + 0x14);
    const uint8_t* cands_base = cand_vec ? *reinterpret_cast<const uint8_t* const*>(cand_vec) : nullptr;
    const int32_t cand_cnt = *reinterpret_cast<const int32_t*>(ebp - 0xAC);
    if (!cands_base || cand_cnt <= 0) {
        if (g_st.vault_enable != 0 && g_st.on_vault_f == 0 && g_st.on_air_f == 0 &&
            (g_cfg.log_actions != 0 || g_cfg.log_sequence_trace != 0)) {
            const uint32_t dhash = 0x4E4F52u ^ static_cast<uint32_t>(g_st.target_rank_mode);
            if (dhash != g_st.last_vault_deny_hash || (g_st.tick_counter - g_st.last_vault_deny_tick >= 12u)) {
                g_st.last_vault_deny_hash = dhash;
                g_st.last_vault_deny_tick = g_st.tick_counter;
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_DENY] stage=entry reason=no_cand_raw mode=%s cands=0",
                            (g_st.target_rank_mode == 2u) ? "RT" : "LT");
                }
                if (g_cfg.log_sequence_trace != 0) {
                    EmitSequenceTraceEvent("VAULT_DENY", g_st.last_alias, 0u, g_st.census_solve_seq, -1, "entry:no_cand_raw cands=0");
                }
            }
        }
        return;
    }

    // Classify SolveParkourTarget caller RVA (v4.37: 0x16FEC2E Crouch Wall-Hang properly classified as CTX_WALL_EJECT!)
    // v4.55 Pass A: Phase-2 Passover Hub (0x16FF037) steers along live Stick/Camera (CTX_GROUND_NSO) and respects RB+X Freeform!
    const uint32_t ret_va = *reinterpret_cast<const uint32_t*>(ebx + 0x04);
    const uint32_t caller_rva = (g_base != 0) ? (ret_va - static_cast<uint32_t>(g_base)) : ret_va;
    g_st.rt_vault_convert_f = 0;
    if (caller_rva == 0x16FF037u && g_st.on_hang_free_f == 0 &&
        (g_st.on_vault_f != 0 || g_st.v4_native_vault_active_ticks > 0) &&
        g_st.freeform_enable != 0 &&
        (g_st.vault_jump_interrupt_f != 0 || g_st.vault_ji_breakout_fired_f != 0)) {
        if (out_bool) *out_bool = 0;
        if (out_mask) *out_mask = 0x80000000u;
        g_st.ranked_winner_idx = -2;
        return;
    }
    RankCtx ctx = CTX_NONE;
    switch (caller_rva) {
        case 0x15D9BB3u:
        case 0x15D9D08u:
        case 0x15DAAEAu:
        case 0x15DAC87u:
        case 0x15DB5C9u:
        case 0x1704A34u:
        case 0x17065DAu:
        case 0x0B85AFAu:
        case 0x0B85B27u:
        case 0x079DF43u:
            ctx = CTX_GROUND_NSO;
            break;
        case 0x16FF47Au:
        case 0x16FF4AEu:
        case 0x16FF4F5u:
            ctx = CTX_SWING;
            break;
        case 0x16FF037u:
            ctx = (g_st.on_hang_free_f == 0 && (g_st.on_vault_f != 0 || g_st.v4_native_vault_active_ticks > 0))
                      ? CTX_GROUND_NSO : CTX_WALL_EJECT;
            break;
        case 0x16FEC2Eu:
        case 0x16FB840u:
        case 0x170064Eu:
        case 0x162C604u:
        case 0x1636CF5u:
        case 0x163818Du:
            ctx = CTX_WALL_EJECT;
            break;
        case 0x1710A2Au:
        case 0x15FFABEu:
        case 0x126D371u:
        case 0x06C7E16u:
            ctx = CTX_AIR;
            break;
        default:
            return;
    }

    // v4.49 AutoJump=0: Suppress ALL passive ground obstacle/crate/step/edge mounts
    // (0x15D9BB3, 0x15D9D08, 0x15DAAEA Block 1, 0x15DAC87 Block 2, 0x15DB5C9 Autostep)
    // and passive NSO perch/beam-end jumps (0x1704A34, 0x17065DA) while sprinting (RT)
    // or jogging (LT) with no explicit A/B/X/LB/RB command!
    const bool is_ground_mount_caller = (caller_rva == 0x15D9BB3u || caller_rva == 0x15D9D08u ||
                                         caller_rva == 0x15DAAEAu || caller_rva == 0x15DAC87u ||
                                         caller_rva == 0x15DB5C9u);
    const bool is_nso_jump_caller = (caller_rva == 0x1704A34u || caller_rva == 0x17065DAu);
    if ((g_st.block_passive_ground_mount_f != 0 && is_ground_mount_caller) ||
        (g_st.block_passive_nso_jump_f != 0 && is_nso_jump_caller)) {
        if (out_bool) *out_bool = 0;
        if (out_mask) *out_mask = 0x80000000u;
        g_st.ranked_winner_idx = -2;
        return;
    }

    // Reference player origin (use live coords when available for accurate dz/dist)
    const float rx = has_pcoords ? g_st.player_coords.x : ox;
    const float ry = has_pcoords ? g_st.player_coords.y : oy;
    const float rz = has_pcoords ? g_st.player_coords.z : oz;

    // Resolve horizontal aim direction:
    //   1) Active left stick (for ground/NSO/swing/air)
    //   2) Neutral/light stick -> Camera center vector
    //   3) Solver [ebp - 0xE0] (primary for wall ejects including 0x16FEC2E, fallback otherwise) -> player facing
    float aim_x = 0.0f, aim_y = 0.0f, alen = 0.0f;
    if ((ctx == CTX_GROUND_NSO || ctx == CTX_SWING || ctx == CTX_AIR) && g_st.stick_parkour_pushed_f != 0) {
        aim_x = g_st.direction_input.x;
        aim_y = g_st.direction_input.y;
        alen = std::sqrt(aim_x * aim_x + aim_y * aim_y);
    }
    if (alen <= 1e-4f && (ctx == CTX_GROUND_NSO || ctx == CTX_SWING || ctx == CTX_AIR)) {
        const float ch_aim = std::sqrt(g_st.cam_forward.x * g_st.cam_forward.x + g_st.cam_forward.y * g_st.cam_forward.y);
        if (ch_aim > 1e-4f) {
            aim_x = g_st.cam_forward.x;
            aim_y = g_st.cam_forward.y;
            alen = ch_aim;
        }
    }
    if (alen <= 1e-4f) {
        const Vec4* aim_v = reinterpret_cast<const Vec4*>(ebp - 0xE0);
        aim_x = aim_v->x;
        aim_y = aim_v->y;
        alen = std::sqrt(aim_x * aim_x + aim_y * aim_y);
    }
    if (alen > 1e-4f) {
        aim_x /= alen;
        aim_y /= alen;
    } else {
        ComputeUnitAim2D(&aim_x, &aim_y);
    }
    // v6.17 (Pass 96F): Use the EXACT same (nx, ny) written by Hook #22 (+0x01E9098 -> +0x16FF341) into
    // Entity.WorldMatrix & [ebp-0xC0] so Anvil's solver, RankParkourTargetHelper, and 0x0292655B agree 1:1!
    if (ctx == CTX_SWING && g_st.swing_horse_flip_perch_latch == 0) {
        if (g_st.swing_mat_temp_rotated_f != 0u) {
            aim_x = g_st.swing_temp_aim_x;
            aim_y = g_st.swing_temp_aim_y;
        } else {
            float sw_ax = 0.0f, sw_ay = 0.0f;
            if (ResolveSwingAim2D(g_st.player_rotation.x, g_st.player_rotation.y, &sw_ax, &sw_ay)) {
                aim_x = sw_ax;
                aim_y = sw_ay;
            }
        }
    }

    // Build shared Stage 1 SolveEnv (pure facts only!)
    SolveEnv env{};
    env.ctx = ctx;
    env.caller_rva = caller_rva;
    env.is_vault_hub_exit = (caller_rva == 0x16FF037u && g_st.on_hang_free_f == 0 &&
                             (g_st.on_vault_f != 0 || g_st.v4_native_vault_active_ticks > 0));
    env.solve_mode = *reinterpret_cast<const uint32_t*>(ebx + 0x18);
    env.flags20 = *reinterpret_cast<const uint32_t*>(ebx + 0x20);
    env.limit = (cand_cnt < 128) ? cand_cnt : 128;
#ifndef ACR_TESTER_BUILD
    env.census_on = (g_cfg.log_world_census != 0) && (g_census_path[0] != '\0') && (g_st.census_solve_seq < 25000u);
#endif
    env.aim_x = aim_x;
    env.aim_y = aim_y;
    const float ctx_down_margin = GetContextCamDownMarginDeg(ctx == CTX_SWING, caller_rva == 0x17065DAu);
    env.cam_band = ComputeCamBandForAim(aim_x, aim_y, &env.cam_deg, &env.eff_deg, &env.cam_align, &env.band_w, ctx_down_margin);
    // v4.37: Raise ray_target_deg upper clamp 45 -> 75 deg so looking dead UP (53..66 deg) matches close high bars (~63 deg)!
    env.ray_target_deg = (env.eff_deg < -60.0f) ? -60.0f : ((env.eff_deg > 75.0f) ? 75.0f : env.eff_deg);

    const bool is_rt = (g_st.target_rank_mode == 2);
    const bool vault_fg_entry_override = (g_st.vault_enable != 0 && g_st.on_vault_f == 0 && ctx != CTX_AIR && !env.is_vault_hub_exit);
    env.force_grab_only = !vault_fg_entry_override && (g_st.forced_hang_enable != 0 || g_st.dive_beam_enable != 0 || g_st.dive_beam_far_enable != 0);
    env.force_foot_prio = (!env.force_grab_only && g_st.forced_step_enable != 0);
    env.horse_flip_perch = (!env.force_grab_only && ctx == CTX_SWING && g_st.swing_horse_flip_perch_latch != 0);
    // v4.56 Horse Flip Same-Bar 180 Guarantee: when swinging + Y (swing_b_vault_f == 1), NEVER lock any distant
    // roof/ledge at 0x16FF4AE! Force NO TARGET (-2 -> +0x159092A) so ACR unconditionally executes native Action 0x15
    // -> 0xC0001097 (180 flip straight onto Ezio's feet on the exact bar he is swinging on!).
    if (ctx == CTX_SWING && g_st.swing_b_vault_f != 0) {
        g_st.ranked_winner_idx = -2;
        return;
    }
    env.flip_armed = (g_st.trick_intent_ticks > 0 && g_st.trick_used_this_air == 0 && IsFlipTrick(g_st.v4_selected_trick));
    env.manual_jump_active = (g_st.manual_jump_pulse_ticks > 0) || (g_st.a_press_jump_f != 0);
    env.wall_entry_active = (!env.force_grab_only && !env.force_foot_prio && g_st.wall_entry_active_f != 0 &&
                             (ctx == CTX_GROUND_NSO || ctx == CTX_AIR));
    env.wall_climb_gated = (!env.force_grab_only && !env.force_foot_prio && !env.wall_entry_active &&
                            g_st.wall_climb_gated_f != 0 && ctx == CTX_GROUND_NSO);
    // v4.74: Unarmed vanilla dynamic-vault probe (solve_mode == 2, vault_enable == 0)
    // MUST return clean NO TARGET (-2 -> *out_mask = 0x80000000 -> SolveParkourTarget returns -1)!
    // Stops +0x0B85B22 (secondary probe on normal RT/LT jumps) from calling vtable[+0x14] with a bogus 2nd target
    // and stops +0x079DF3E (roof-edge dynamic vault probe) from taking its vault branch!
    if (env.solve_mode == 2u && g_st.vault_enable == 0) {
        if (out_bool) *out_bool = 0;
        if (out_mask) *out_mask = 0x80000000u;
        g_st.ranked_winner_idx = -2;
        return;
    }
    env.max_real_horiz = (g_cfg.max_real_target_horiz > 1.0f) ? g_cfg.max_real_target_horiz : 6.00f;
    env.max_real_up_dz = (g_cfg.max_real_target_up_dz > 1.0f) ? g_cfg.max_real_target_up_dz : 4.20f;
    env.max_coupled_base = (g_cfg.max_coupled_target_reach > 1.0f) ? g_cfg.max_coupled_target_reach : 5.85f;
    env.bar_grab_min_dz = (g_cfg.bar_grab_min_dz > 0.20f) ? g_cfg.bar_grab_min_dz : 1.10f;
    env.down_box_floor = (g_cfg.cam_down_box_min_z < -5.00f)
        ? std::max(-10.80f, g_cfg.cam_down_box_min_z + 0.20f) : -5.50f;

    const bool check_b_to_a_skip = env.force_foot_prio && (g_st.b_to_a_skip_ticks > 0);
    const bool check_a_to_b_same = env.force_grab_only && (g_st.a_to_b_same_obj_ticks > 0);
    const bool has_pass_bits = (g_st.cand_passed_bits[0] | g_st.cand_passed_bits[1] |
                                g_st.cand_passed_bits[2] | g_st.cand_passed_bits[3]) != 0u;
    const char* census_mods = env.horse_flip_perch ? "HF"
                            : (env.force_grab_only ? "FG"
                            : ((env.force_foot_prio && g_st.vault_enable != 0) ? "VA"
                            : (env.force_foot_prio ? "FF"
                            : (env.wall_entry_active ? "WE"
                            : (g_st.vault_enable != 0 ? "V"
                            : (env.flip_armed ? "FL"
                            : (env.manual_jump_active ? "MJ" : "N")))))));
    const bool qshift_fresh = (g_st.tick_counter >= g_st.last_qshift_tick) &&
                              ((g_st.tick_counter - g_st.last_qshift_tick) <= 1u);
    const float qshift_d = qshift_fresh ? g_st.last_qshift_d : 0.0f;
    const float qshift_h = qshift_fresh ? g_st.last_qshift_h : 0.0f;

    // Stage 1: Parse pure world geometry into GeoCand[] (and initialize census rows)
    GeoCand geos[128];
    int32_t geo_cnt = 0;
    for (int32_t i = 0; i < env.limit; ++i) {
        const bool eng_passed = !has_pass_bits ||
            ((g_st.cand_passed_bits[static_cast<uint32_t>(i) >> 5] & (1u << (static_cast<uint32_t>(i) & 31u))) != 0u);
        if (!eng_passed && !env.census_on) continue;

        const uint8_t* cand = cands_base + static_cast<size_t>(i) * 0x70u;
        const Vec4* cpos = reinterpret_cast<const Vec4*>(cand + 0x00);
        const Vec4* cnorm = reinterpret_cast<const Vec4*>(cand + 0x30);
        const uint32_t sub50 = *reinterpret_cast<const uint32_t*>(cand + 0x50);
        const uint32_t sub54 = *reinterpret_cast<const uint32_t*>(cand + 0x54);
        const uint32_t mask58 = *reinterpret_cast<const uint32_t*>(cand + 0x58);

        const float dx = cpos->x - rx;
        const float dy = cpos->y - ry;
        const float dz = cpos->z - rz;
        const float horiz = std::sqrt(dx * dx + dy * dy);
        const float dist3d = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float fwd = dx * aim_x + dy * aim_y;
        const float lat = std::fabs(-dx * aim_y + dy * aim_x);
        float ang_deg = 0.0f;
        if (horiz > 0.05f) {
            float c = fwd / horiz;
            if (c < -1.0f) c = -1.0f;
            if (c > 1.0f) c = 1.0f;
            ang_deg = std::acos(c) * 57.2957795f;
        }
        const float nx = cnorm->x;
        const float ny = cnorm->y;
        const float nlen = std::sqrt(nx * nx + ny * ny);
        float c_dot_aim = 9.99f;
        float c_dot_dir = 9.99f;
        if (nlen > 1e-4f) {
            c_dot_aim = -(nx * aim_x + ny * aim_y) / nlen;
            if (horiz > 0.05f) {
                c_dot_dir = -(nx * (dx / horiz) + ny * (dy / horiz)) / nlen;
            }
        }
        float c_slope_deg = 0.0f;
        const HeightLevel c_hlevel = ClassifyHeightLevel(horiz, dz, &c_slope_deg);
        if (env.census_on) {
            s_census_rows[i] = {
                i, static_cast<uint8_t>(eng_passed ? 1u : 0u), mask58, 0u, sub50, sub54,
                horiz, dz, dist3d, fwd, lat, ang_deg, c_slope_deg, c_hlevel,
                nlen, c_dot_aim, c_dot_dir, horiz, "REJ_UNKNOWN", -1, 0.0f
            };
        }

        const bool is_swing_pole = ((mask58 & 0x200000u) != 0u);
        const bool is_beam_mask = ((mask58 & 0x1000u) != 0u);
        const bool is_overhead_beam = is_beam_mask && (dz >= env.bar_grab_min_dz);
        const bool is_native_swing_bar = ((mask58 & 0x80u) != 0u) && (sub50 == 0x20u);
        const bool is_converted_swing_pole = ((mask58 & (0x01u | 0x02u | 0x1000u)) != 0u) &&
                                             IsConvertedSwingPolePos(cpos->x, cpos->y, cpos->z);
        const bool is_any_bar_or_pole = is_swing_pole || is_beam_mask || is_native_swing_bar || is_converted_swing_pole;
        // v4.39/v4.77: Swing poles (0x200000) only count as OVERHEAD when level/above Ezio (dz >= 0.0f);
        // converted horizontal round swing poles count as OVERHEAD when dz >= bar_grab_min_dz!
        const bool is_overhead_bar = (is_swing_pole && (dz >= 0.0f)) ||
                                     is_overhead_beam ||
                                     (is_converted_swing_pole && (dz >= env.bar_grab_min_dz)) ||
                                     (is_native_swing_bar && (dz >= env.bar_grab_min_dz));
        const bool is_standable_ledge_0x80 = ((mask58 & 0x80u) != 0u) && (sub50 == 2u || sub50 == 8u);

        bool is_skip_target = false;
        if (check_b_to_a_skip) {
            const float sx = cpos->x - g_st.b_to_a_skip_pos.x;
            const float sy = cpos->y - g_st.b_to_a_skip_pos.y;
            const float sz = cpos->z - g_st.b_to_a_skip_pos.z;
            if (sx * sx + sy * sy + sz * sz <= 0.85f * 0.85f) is_skip_target = true;
        }
        bool is_same_obj = false;
        if (check_a_to_b_same) {
            const float ox_d = cpos->x - g_st.a_to_b_obj_pos.x;
            const float oy_d = cpos->y - g_st.a_to_b_obj_pos.y;
            const float oz_d = cpos->z - g_st.a_to_b_obj_pos.z;
            if (ox_d * ox_d + oy_d * oy_d + oz_d * oz_d <= 0.85f * 0.85f) is_same_obj = true;
        }

        geos[geo_cnt++] = {
            i, eng_passed, mask58, sub50, sub54,
            cpos->x, cpos->y, cpos->z, dx, dy, dz, horiz, dist3d, fwd, lat, ang_deg,
            nlen, (nlen > 1e-4f) ? (nx / nlen) : 0.0f, (nlen > 1e-4f) ? (ny / nlen) : 0.0f,
            c_dot_aim, c_dot_dir, c_hlevel, c_slope_deg,
            is_swing_pole, is_overhead_beam, is_native_swing_bar, is_converted_swing_pole, is_any_bar_or_pole, is_overhead_bar,
            is_standable_ledge_0x80, is_skip_target, is_same_obj
        };
    }

    // Stage 2: Single-owner Unified Option-A Solver (identical UP/FWD/DOWN direction; LT=close vs RT=far stride!)
    PolicyResult res = SolvePolicy_Unified(env, geos, geo_cnt, is_rt);

    // Stage 3: Apply winner latches, committed arc plan, census flush, & telemetry
    [[maybe_unused]] const char* band_str = (env.cam_band == CAM_BAND_UP) ? "UP" : ((env.cam_band == CAM_BAND_DOWN) ? "DOWN" : "FWD");
    if (res.win_idx >= 0) {
        if (env.census_on && res.win_idx < env.limit) {
            s_census_rows[res.win_idx].status = "WIN";
        }
        if (out_bool) *out_bool = 0;
        if (out_mask) *out_mask = res.win_mask;
        g_st.ranked_winner_idx = res.win_idx;
        g_st.last_win_pos = {res.win_wx, res.win_wy, res.win_wz, 1.0f};
        g_st.last_win_valid = 1;
        g_st.last_win_tick = g_st.tick_counter;
        g_st.last_win_is_grab_f = IsGrabMask(res.win_mask) ? 1 : 0;
        g_st.wall_ff_promoted_pending_f = res.win_ff_wall_chain_promo ? 1u : 0u;
        g_st.last_win_clear_pop_h = res.win_clear_pop_h;
        g_st.last_win_max_pop_h = res.win_max_pop_h;
        g_st.last_win_out_bow_x = res.win_out_bow_x;
        g_st.last_win_out_bow_y = res.win_out_bow_y;
        g_st.last_win_cam_band = static_cast<uint8_t>(env.cam_band);
        g_st.last_win_is_rt = is_rt ? 1u : 0u;
        g_st.last_win_clear_tick = g_st.tick_counter;
        // v5.08 (Pure Design 2 Everywhere): Direct Ground/Roof-Lip HumanVault + Air-Contact HumanVault (ZERO VAULT_ENTRY_ARC / VAULT_EXIT_ARC!)
        const int raw_air_win = (g_cfg.vault_air_timing_ticks > 0) ? g_cfg.vault_air_timing_ticks : 45;
        const uint8_t cfg_air_win = static_cast<uint8_t>((raw_air_win > 180) ? 180 : raw_air_win);
        auto LogVaultDeny = [&](const char* stage, const char* reason, uint32_t raw, uint32_t mask, int widx, float h, float dz) {
            (void)stage; (void)reason; (void)raw; (void)mask; (void)widx; (void)h; (void)dz;
            if (g_cfg.log_actions == 0 && g_cfg.log_sequence_trace == 0) return;
            uint32_t dhash = (static_cast<uint32_t>(ctx) << 24) ^ (raw & 0xFFFFFu) ^ (static_cast<uint32_t>(widx & 0xF) << 20);
            for (const char* p = reason; *p != '\0'; ++p) dhash = dhash * 33u ^ static_cast<uint8_t>(*p);
            if (dhash != g_st.last_vault_deny_hash || (g_st.tick_counter - g_st.last_vault_deny_tick >= 12u)) {
                g_st.last_vault_deny_hash = dhash;
                g_st.last_vault_deny_tick = g_st.tick_counter;
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_DENY] stage=%s reason=%s ctx=%u mode=%s cam=%.1f(%s) win=%d raw=0x%X mask=0x%X h=%.2fm dz=%+.2fm",
                            stage, reason, static_cast<unsigned>(ctx), is_rt ? "RT" : "LT",
                            static_cast<double>(env.cam_deg), band_str, widx, raw, mask,
                            static_cast<double>(h), static_cast<double>(dz));
                }
                if (g_cfg.log_sequence_trace != 0) {
                    char det[128];
                    std::snprintf(det, sizeof(det), "%s:%s ctx=%u cam=%s raw=0x%X->0x%X h=%.2f dz=%+.2f",
                                  stage, reason, static_cast<unsigned>(ctx), band_str, raw, mask,
                                  static_cast<double>(h), static_cast<double>(dz));
                    EmitSequenceTraceEvent("VAULT_DENY", g_st.last_alias, caller_rva, g_st.census_solve_seq, -1, det);
                }
            }
        };
        if (env.is_vault_hub_exit) {
            ResetVaultWideFinishState(g_st.pPlayerActionComp);
            if (g_st.vault_jump_interrupt_f != 0 || g_st.vault_ji_breakout_fired_f != 0) {
                const bool was_rt_carry = (g_st.vault_rt_carry_f != 0u);
                const bool exit_is_grab = IsGrabMask(res.win_mask);
                // v5.48/v5.51/v5.52: Clean Grab vs Uphill Jump vs Down/Level Vault Carry split on post-vault exits!
                //   - Down/Level Foot Landing (dz <= +0.35m) -> keep RT Vault Carry (VAULT_CARRY_ARC #6610/#220/#218).
                //     For dz <= +0.05m use push 4; for mild step-up (+0.05m < dz <= +0.35m) use push 1 so ACRSP
                //     0x00FBA720 @ 0x00FBBF19 populates valid uphill s1 weights & [arc_state+0x21B]=0 (zero pullback).
                //   - Steep Uphill Climb (dz > +0.35m, e.g. +1.18m..+1.67m): DO NOT overwrite the jump with a downward
                //     vault-landing clip (#6610/#218 -> floaty zero-effort levitation!). Launch native push 1 upward
                //     jump (0x0112B589 + 0x010DDAFA) at VaultPlayRate momentum with zero extra carry apex pop!
                //   - Grab (0x40/0x80 wall/ledge/bar) -> switch to real jump-to-grab (push 1 + native DIVE_ARC/JUMP_ARC).
                const bool exit_is_uphill_jump = was_rt_carry && !exit_is_grab && (res.win_dz > 0.35f);
                const bool keep_carry = was_rt_carry && !exit_is_grab && !exit_is_uphill_jump;
                const bool mild_up_push1 = keep_carry && (res.win_dz > 0.05f);
                g_st.vault_ji_commit_pending_f = 1u;
                g_st.vault_ji_real_jump_f = (keep_carry && !mild_up_push1) ? 0u : 1u;
                g_st.vault_jump_interrupt_f = 0u;
                g_st.vault_ji_breakout_fired_f = 1u;
                g_st.vault_chain_pending_ticks = 0u;
                if (!keep_carry) {
                    g_st.vault_rt_carry_f = 0u;
                    g_st.vault_rt_carry_style = 0u;
                    g_st.vault_entry_anim_var = 0u;
                    g_st.vault_mirror_locked_f = 0u;
                }
                g_st.vault_to_fall_f = 0;             // Carry/Jump (NOT static vault drop!) -> ledge grabs & wall catch stay unlocked!
                g_st.vault_land_smooth_f = (keep_carry || exit_is_uphill_jump) ? 1u : 0u;  // v5.33/v5.52: RT Vault Carry & uphill vault-jump ALWAYS land smooth!
                g_st.vault_grab_gate_ticks = 0;       // Unlock wall/ledge catch & B grab immediately!
                g_st.v4_native_vault_active_ticks = 0;
                if (g_cfg.log_actions != 0) {
                    if (keep_carry) {
                        LogLine("[VAULT_RT_CARRY] target win=%d raw=0x%X mask=0x%X h=%.2fm dz=%+.2fm -> %s",
                                res.win_idx, res.win_raw, res.win_mask,
                                static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz),
                                mild_up_push1 ? "push1_step" : "push4");
                    } else if (exit_is_uphill_jump) {
                        LogLine("[VAULT_RT_CARRY] uphill_jump win=%d raw=0x%X mask=0x%X h=%.2fm dz=%+.2fm -> push1_jump",
                                res.win_idx, res.win_raw, res.win_mask,
                                static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz));
                    } else if (was_rt_carry && exit_is_grab) {
                        LogLine("[VAULT_RT_CARRY] grab_target win=%d raw=0x%X mask=0x%X h=%.2fm dz=%+.2fm -> push1_grab",
                                res.win_idx, res.win_raw, res.win_mask,
                                static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz));
                    } else {
                        LogLine("[VAULT_HUB_EXIT] real_jump_target win=%d raw=0x%X h=%.2fm dz=%+.2fm",
                                res.win_idx, res.win_raw, static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz));
                    }
                }
            } else if (!IsGrabMask(res.win_mask)) {
                g_st.vault_to_fall_f = 1;
                g_st.vault_land_smooth_f = 1u;
            }
        }
        // v5.08 (Pure Design 2): On-foot (ground) vaults trigger ONLY on roof lips (+0x15DA9BD) or close obstacles right in
        // front of Ezio (h <= 1.55m) via DIRECT HumanVault entry (ZERO HumanInAir Entry arc!).
        // Non-ground states (NSO/wall/swing) NEVER force 0x02 VAULT_ENTRY_ARC: empty NSO RB returns -2 (jump manually + RB
        // mid-air -> +0x06D3CB0), while real swing/wall-eject launches arm v4_air_vault_timing_ticks for +0x06D3CB0 arrival!
        [[maybe_unused]] const bool air_vault_tag = (g_st.v4_air_vault_touchdown_f != 0);
        if (g_st.vault_enable != 0 && g_st.on_vault_f == 0 && (ctx != CTX_AIR) && !env.is_vault_hub_exit) {
            const bool is_40k = ((res.win_raw & 0x40000u) != 0u);
            const bool unsafe_slope_40k = is_40k && IsUnsafeSlope40kForVault(ctx, res.win_horiz, res.win_dz, is_rt, env.cam_band);
            const bool is_direct_ground_hook = (caller_rva == 0x15DAAEAu || caller_rva == 0x15DAC87u);
            const bool is_direct_nso_hook = (caller_rva == 0x1704A34u || caller_rva == 0x17065DAu);
            const bool is_ground_caller =
                is_direct_ground_hook ||
                caller_rva == 0x15D9BB3u || caller_rva == 0x15D9D08u || caller_rva == 0x15DB5C9u;
            const bool bad_vault_mask =
                (res.win_mask == 0x0800u || res.win_mask == 0x200000u || res.win_mask == 0x4000u ||
                 res.win_mask == 0x80u || res.win_mask == 0x40u ||
                 (res.win_raw & (0x0800u | 0x4000u)) != 0u);
            const float min_dz_g = GetDesign2MinDz(is_rt, is_40k, res.win_horiz > kDesign2RtCloseHoriz, env.cam_band);
            const bool close_dz_ok = (res.win_dz >= min_dz_g && res.win_dz <= kDesign2MaxDz);
            const bool rt_dive_dz_ok = (res.win_dz >= min_dz_g && res.win_dz <= kDesign2RtMaxDz);
            const bool rt_is_down_drop = is_rt && (res.win_dz <= -0.45f);  // v6.11: matches is_vault_down_drop (-0.45m); RT NEVER direct-vaults down!
            const float close_max_h = is_rt ? kDesign2RtCloseHoriz : kDesign2CloseHoriz;
            const bool rt_pre_jump_ok =
                is_rt && !bad_vault_mask && !unsafe_slope_40k && rt_dive_dz_ok &&
                (res.win_horiz <= kDesign2RtPreJumpHoriz) &&
                (res.win_horiz > kDesign2RtCloseHoriz || res.win_dz > kDesign2MaxDz || rt_is_down_drop);
            auto ArmRtDiveToVault = [&]() {
                uint8_t dive_style = (g_st.v4_vault_variant >= 1u && g_st.v4_vault_variant <= 3u)
                                         ? g_st.v4_vault_variant : 0u;
                if (dive_style < 1u || dive_style > 3u) {
                    g_st.v4_vault_rng_idx = static_cast<uint8_t>((g_st.v4_vault_rng_idx + 1u) % 3u);
                    dive_style = static_cast<uint8_t>(g_st.v4_vault_rng_idx + 1u);
                }
                g_st.rt_vault_convert_f = 0;
                g_st.v4_native_vault_armed_ticks = 0;
                g_st.vault_enable = 0;
                g_st.v4_vault_variant = dive_style;
                g_st.v4_vault_entry_rt = 1u;
                g_st.vault_entry_anim_var = dive_style;
                g_st.vault_entry_anim_tick = g_st.tick_counter;
                g_st.vault_rt_dive_entry_f = 1u;
                // v6.16 (Pass 95C-6): 36t (~600ms) survives 19-tick 0x04A943DE slow-start ground impulsion
                // (live v6.15 r496..r499 expired at tick 18 and wiped v4_air_vault_timing_ticks 1 tick before takeoff!).
                g_st.vault_rt_dive_ticks = 36u;
                g_st.vault_context_clip = 0u;
                g_st.v4_air_vault_timing_ticks = cfg_air_win;
                if (res.win_mask == 0x02u) {
                    const uint32_t demoted_mask = ((res.win_raw & 0x40000u) != 0u) ? 0x40000u
                                                : (((res.win_raw & 0x1000u) != 0u) ? 0x1000u
                                                : (((res.win_raw & (0x01u | 0x02u)) != 0u) ? 0x01u
                                                : (((res.win_raw & 0x200000u) != 0u) ? 0x200000u : 0x80u)));
                    res.win_mask = demoted_mask;
                    if (out_mask) *out_mask = demoted_mask;
                }
                if (g_cfg.log_actions != 0) {
                    LogLine("[VAULT_RT_DIVE_ARM] ctx=%u var=%u win=%d raw=0x%X mask=0x%X h=%.2fm dz=%+.2fm -> air_arm=%ut",
                            static_cast<unsigned>(ctx), static_cast<unsigned>(dive_style),
                            res.win_idx, res.win_raw, res.win_mask,
                            static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz),
                            static_cast<unsigned>(cfg_air_win));
                }
            };
            auto DemoteNonGroundAirVault = [&]() {
                g_st.rt_vault_convert_f = 0;
                g_st.v4_native_vault_armed_ticks = 0;
                g_st.vault_enable = 0;
                if ((res.win_raw & (0x0800u | 0x4000u)) == 0u &&
                    res.win_mask != 0x0800u && res.win_mask != 0x4000u) {
                    g_st.v4_air_vault_timing_ticks = cfg_air_win;
                }
                if (res.win_mask == 0x02u) {
                    const uint32_t demoted_mask = ((res.win_raw & 0x40000u) != 0u) ? 0x40000u
                                                : (((res.win_raw & 0x1000u) != 0u) ? 0x1000u
                                                : (((res.win_raw & (0x01u | 0x02u)) != 0u) ? 0x01u
                                                : (((res.win_raw & 0x200000u) != 0u) ? 0x200000u : 0x80u)));
                    res.win_mask = demoted_mask;
                    if (out_mask) *out_mask = demoted_mask;
                }
            };
            if (is_ground_caller && g_st.on_nso_f == 0u) {
                const bool close_direct_ok = is_direct_ground_hook && !bad_vault_mask && !unsafe_slope_40k &&
                                             !rt_is_down_drop && close_dz_ok &&
                                             (res.win_horiz <= close_max_h);
                const bool approach_wait_ok = !is_rt && is_direct_ground_hook && !bad_vault_mask && !unsafe_slope_40k && close_dz_ok &&
                                              (caller_rva == 0x15DAAEAu) && (g_st.stick_parkour_pushed_f != 0) &&
                                              (res.win_horiz > kDesign2CloseHoriz && res.win_horiz <= kDesign2ApproachHoriz);
                if (close_direct_ok) {
                    g_st.rt_vault_convert_f = 1;
                    if (g_st.v4_native_vault_armed_ticks > 0u && g_st.v4_native_vault_armed_ticks < 24u) {
                        g_st.v4_native_vault_armed_ticks = 24u;
                    }
                    if (g_cfg.log_actions != 0) {
                        LogLine("[VAULT_HUB_ENTRY] ctx=%u mode=%s var=%u air=%u win=%d raw=0x%X h=%.2fm dz=%.2fm",
                                static_cast<unsigned>(ctx), is_rt ? "RT" : "LT",
                                static_cast<unsigned>(g_st.v4_vault_variant), air_vault_tag ? 1u : 0u,
                                res.win_idx, res.win_raw,
                                static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz));
                    }
                } else if (rt_pre_jump_ok && is_direct_ground_hook) {
                    // v5.29 ([A-20]): RT A->B Dive-to-Vault (0.95m < h <= 4.50m) -> VAULT_STRETCH_ARC Mode 1 (ZERO jump pose!) -> #177 Stage-2 Over!
                    ArmRtDiveToVault();
                } else {
                    g_st.rt_vault_convert_f = 0;
                    if (!approach_wait_ok) {
                        // Design 2: Empty roof or far obstacle across gap -> reject target (keep vault_enable=1 for #132 Point-A roof-lip fallback!)
                        LogVaultDeny("entry", (res.win_horiz > close_max_h) ? "design2_far" : (bad_vault_mask ? "bad_mask" : "design2_dz"),
                                     res.win_raw, res.win_mask, res.win_idx, res.win_horiz, res.win_dz);
                    }
                    if (out_bool) *out_bool = 0;
                    if (out_mask) *out_mask = 0x80000000u;
                    g_st.ranked_winner_idx = -2;
                    if (env.census_on) {
                        if (res.win_idx < env.limit) s_census_rows[res.win_idx].status = approach_wait_ok ? "DEF_BLK1_VAULT" : "REJ_DESIGN2_FAR";
                        FlushWorldCensusSolve(static_cast<uint8_t>(ctx), caller_rva, is_rt, census_mods, env.eff_deg, band_str,
                                              qshift_d, qshift_h, rx, ry, rz, env.limit, res.valid_cnt, -2, 0x80000000u);
                    }
                    return;
                }
            } else if (is_direct_nso_hook) {
                const bool nso_close_ok = !bad_vault_mask && !unsafe_slope_40k && !rt_is_down_drop && close_dz_ok &&
                                          (res.win_horiz <= close_max_h);
                if (nso_close_ok) {
                    // v5.11 / v5.29: Close obstacle right in front of perch -> Direct HumanVault via #146/#147 (real Phase-0 Entry!)
                    g_st.rt_vault_convert_f = 1;
                    if (g_st.v4_native_vault_armed_ticks > 0u && g_st.v4_native_vault_armed_ticks < 24u) {
                        g_st.v4_native_vault_armed_ticks = 24u;
                    }
                    if (g_cfg.log_actions != 0) {
                        LogLine("[VAULT_HUB_ENTRY] ctx=%u mode=%s var=%u air=%u win=%d raw=0x%X h=%.2fm dz=%.2fm",
                                static_cast<unsigned>(ctx), is_rt ? "RT" : "LT",
                                static_cast<unsigned>(g_st.v4_vault_variant), air_vault_tag ? 1u : 0u,
                                res.win_idx, res.win_raw,
                                static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz));
                    }
                } else if (rt_pre_jump_ok) {
                    // v5.29 ([A-20]): NSO RT A->B Dive-to-Vault (0.95m < h <= 4.50m) -> VAULT_STRETCH_ARC Mode 1 (ZERO jump pose!) -> #177 Stage-2 Over!
                    ArmRtDiveToVault();
                } else if (env.solve_mode == 1u || (is_rt && !bad_vault_mask)) {
                    // v5.39: Real NSO gap/climb jump (solve_mode==1) OR RT+RB on perch aimed at a far target (>4.50m):
                    // NEVER block the jump or auto-vault the current perch! Jump to the aimed target + arm #177 air-vault!
                    DemoteNonGroundAirVault();
                } else {
                    // Unvaultable candidate on perch: preserve vault_enable=1 on RT+stick so #175/#176 still fires open jump!
                    g_st.rt_vault_convert_f = 0;
                    if (!(is_rt && g_st.stick_pushed_f != 0u)) {
                        g_st.v4_native_vault_armed_ticks = 0;
                        g_st.vault_enable = 0;
                    }
                    LogVaultDeny("entry", (res.win_horiz > close_max_h) ? "design2_nso_far" : (bad_vault_mask ? "bad_mask" : "design2_dz"),
                                 res.win_raw, res.win_mask, res.win_idx, res.win_horiz, res.win_dz);
                    if (out_bool) *out_bool = 0;
                    if (out_mask) *out_mask = 0x80000000u;
                    g_st.ranked_winner_idx = -2;
                    if (env.census_on) {
                        if (res.win_idx < env.limit) s_census_rows[res.win_idx].status = "REJ_DESIGN2_FAR";
                        FlushWorldCensusSolve(static_cast<uint8_t>(ctx), caller_rva, is_rt, census_mods, env.eff_deg, band_str,
                                              qshift_d, qshift_h, rx, ry, rz, env.limit, res.valid_cnt, -2, 0x80000000u);
                    }
                    return;
                }
            } else {
                // Pure Design 2 Non-Ground (NSO / Wall-Eject / Bar Swing): NEVER launch 0x02 VAULT_ENTRY_ARC!
                if (env.solve_mode == 2u) {
                    // Standalone RB on NSO beam -> do NOT force a jump (jump manually with A/X + RB mid-air!)
                    g_st.rt_vault_convert_f = 0;
                    g_st.v4_native_vault_armed_ticks = 0;
                    g_st.vault_enable = 0;
                    LogVaultDeny("entry", "design2_nso_no_jump", res.win_raw, res.win_mask, res.win_idx, res.win_horiz, res.win_dz);
                    if (out_bool) *out_bool = 0;
                    if (out_mask) *out_mask = 0x80000000u;
                    g_st.ranked_winner_idx = -2;
                    if (env.census_on) {
                        FlushWorldCensusSolve(static_cast<uint8_t>(ctx), caller_rva, is_rt, census_mods, env.eff_deg, band_str,
                                              qshift_d, qshift_h, rx, ry, rz, env.limit, res.valid_cnt, -2, 0x80000000u);
                    }
                    return;
                }
                // Real Bar-Swing release or Wall-Eject while RB pressed -> demote any 0x02 to natural jump + arm air-contact vault (+0x06D3CB0)!
                DemoteNonGroundAirVault();
            }
        }
        if (env.force_grab_only && res.win_mask == 0x80u) {
            g_st.dive_beam_ground_ticks = 0;
        }

        if (res.win_bar_grab && !env.force_foot_prio && !env.horse_flip_perch) {
            g_st.auto_bar_grab_ticks = 25;
            g_st.auto_bar_perch_ticks = 0;
        } else if (res.win_bar_perch && !env.force_grab_only) {
            g_st.auto_bar_perch_ticks = 25;
            g_st.auto_bar_grab_ticks = 0;
        } else {
            g_st.auto_bar_grab_ticks = 0;
            g_st.auto_bar_perch_ticks = 0;
        }

        if (env.census_on) {
            FlushWorldCensusSolve(static_cast<uint8_t>(ctx), caller_rva, is_rt, census_mods, env.eff_deg, band_str,
                                  qshift_d, qshift_h, rx, ry, rz, env.limit, res.valid_cnt, res.win_idx, res.win_mask);
        }

        if (g_cfg.log_actions != 0) {
            if (env.force_grab_only || env.force_foot_prio || res.saw_wall_entry_grab || env.horse_flip_perch) {
                if (g_st.tick_counter - g_st.last_fg_log_tick >= 20u) {
                    g_st.last_fg_log_tick = g_st.tick_counter;
                    LogLine("[%s] ctx=%u mode=%s cam=%.1f(eff=%.1f:%s) win=%d raw=0x%X->0x%X h=%.2fm dz=%.2fm valid=%d/%d",
                            env.horse_flip_perch ? "SWING_HF" : (env.force_grab_only ? "TARGET_FG" : (env.force_foot_prio ? "TARGET_FF" : "WALL_ENTRY")),
                            static_cast<unsigned>(ctx), is_rt ? "RT" : "LT",
                            static_cast<double>(env.cam_deg), static_cast<double>(env.eff_deg), band_str,
                            res.win_idx, res.win_raw, res.win_mask,
                            static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz),
                            res.valid_cnt, cand_cnt);
                }
            } else {
                const uint32_t thash = (static_cast<uint32_t>(ctx) << 24) ^ (static_cast<uint32_t>(env.cam_band) << 20) ^
                                       (res.win_mask << 8) ^ static_cast<uint32_t>(res.win_idx);
                if ((thash != g_st.last_target_log_hash && g_st.tick_counter - g_st.last_target_log_tick >= 12u) ||
                    (g_st.tick_counter - g_st.last_target_log_tick >= 45u)) {
                    g_st.last_target_log_hash = thash;
                    g_st.last_target_log_tick = g_st.tick_counter;
                    LogLine("[TARGET] ctx=%u mode=%s cam=%.1f(eff=%.1f:%s) win=%d raw=0x%X->0x%X h=%.2fm dz=%.2fm hl=%s(%.0fd) bg=%u bp=%u valid=%d/%d",
                            static_cast<unsigned>(ctx), is_rt ? "RT" : "LT",
                            static_cast<double>(env.cam_deg), static_cast<double>(env.eff_deg), band_str,
                            res.win_idx, res.win_raw, res.win_mask,
                            static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz),
                            HeightLevelStr(res.win_hlevel), static_cast<double>(res.win_slope_deg),
                            res.win_bar_grab ? 1u : 0u, res.win_bar_perch ? 1u : 0u,
                            res.valid_cnt, cand_cnt);
                    if (g_cfg.log_sequence_trace != 0) {
                        char det[128];
                        std::snprintf(det, sizeof(det), "ctx=%u cam=%s raw=0x%X->0x%X h=%.2f dz=%+.2f v=%d/%d",
                                      static_cast<unsigned>(ctx), band_str, res.win_raw, res.win_mask,
                                      static_cast<double>(res.win_horiz), static_cast<double>(res.win_dz),
                                      res.valid_cnt, cand_cnt);
                        EmitSequenceTraceEvent("SOLVE_WIN", g_st.last_alias, caller_rva, g_st.census_solve_seq, -1, det);
                    }
                }
            }
        }
        return;
    }

    if (env.horse_flip_perch && g_cfg.log_actions != 0 && (g_st.tick_counter - g_st.last_fg_log_tick >= 20u)) {
        g_st.last_fg_log_tick = g_st.tick_counter;
        LogLine("[SWING_HF] ctx=%u mode=%s win=NONE valid=0/%d",
                static_cast<unsigned>(ctx), is_rt ? "RT" : "LT", cand_cnt);
    }
    if (g_st.vault_enable != 0 && g_st.on_vault_f == 0 && (ctx != CTX_AIR) && !env.is_vault_hub_exit &&
        (g_cfg.log_actions != 0 || g_cfg.log_sequence_trace != 0)) {
        const uint32_t dhash = (static_cast<uint32_t>(ctx) << 24) ^ 0x4E4F43u ^ static_cast<uint32_t>(cand_cnt & 0xFF);
        if (dhash != g_st.last_vault_deny_hash || (g_st.tick_counter - g_st.last_vault_deny_tick >= 12u)) {
            g_st.last_vault_deny_hash = dhash;
            g_st.last_vault_deny_tick = g_st.tick_counter;
            if (g_cfg.log_actions != 0) {
                LogLine("[VAULT_DENY] stage=entry reason=no_cand ctx=%u mode=%s cam=%.1f(%s) cands=%d",
                        static_cast<unsigned>(ctx), is_rt ? "RT" : "LT",
                        static_cast<double>(env.cam_deg), band_str, cand_cnt);
            }
            if (g_cfg.log_sequence_trace != 0) {
                char det[96];
                std::snprintf(det, sizeof(det), "entry:no_cand ctx=%u cam=%s cands=%d",
                              static_cast<unsigned>(ctx), band_str, cand_cnt);
                EmitSequenceTraceEvent("VAULT_DENY", g_st.last_alias, caller_rva, g_st.census_solve_seq, -1, det);
            }
        }
    }

    // v5.67: Single-Owner Parkour Solver — when SolvePolicy_Unified rejects EVERY candidate on an active Parkour solve,
    // ALWAYS return -2 (NO TARGET -> 0x80000000) instead of leaking -1 back into ACR's vanilla solver!
    // (Roam/Combat/Chase/Hiding/NPC/ParkourContext=0/cand_cnt==0 already returned -1 cleanly above.)
    if (out_bool) *out_bool = 0;
    if (out_mask) *out_mask = 0x80000000u;
    g_st.ranked_winner_idx = -2;
    if (env.census_on) {
        FlushWorldCensusSolve(static_cast<uint8_t>(ctx), caller_rva, is_rt, census_mods, env.eff_deg, band_str,
                              qshift_d, qshift_h, rx, ry, rz, env.limit, res.valid_cnt, -2, 0x80000000u);
    }
}

// ============================================================================
// v5.68 (Clean Pass 3): Dynamic Idle-vs-Input HumanLookAt Head & Eye Tracking
// Hooked at +0x168EFAB inside HumanLookAt::ApplyTargetsToBoneModifier (+0x168EEE0),
// after all 4 native safety checks (enabled, IsReady, !hard_disabled, anim_allows) pass.
//   - IDLE / Combat / Hiding / High-priority scripted LookAt (prio >= 3) / F10 off:
//       override_f = 0 -> 100% vanilla ambient idle gaze / cutscene / dialogue / combat LookAt!
//   - ACTIVE INPUT / TRAVERSAL (moving stick, LT/RT Parkour aim, air, vault, hang):
//       smoothly links Eyes (ch 0) + Neck/Head (ch 1) to locked Parkour target (70/30 blend)
//       or clamped camera aim ray (12m), keeps Torso (ch 2) relaxed, and smoothly clears all
//       3 channels when the camera orbits behind Ezio's shoulders (dot2d < -0.15, anti-owl-neck!).
// ============================================================================
extern "C" void __cdecl ApplyDynamicHeadLookAtHelper(uint8_t* hla, uint8_t* mod) {
    g_st.dynamic_head_lookat_override_f = 0;
    if (g_cfg.enabled == 0 || g_cfg.dynamic_head_lookat == 0 || !hla || !mod) return;
    if (g_st.active_layer == LAYER_COMBAT || g_st.on_hide_f != 0) return;

    if (g_base != 0) {
        if (!IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(hla)), 0x50u) ||
            !IsSafeReadablePtr(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(mod)), 0x6B8u)) {
            return;
        }
    }

    // Never override Combat / Target-Lock / Dialogue / Cutscene / Mission scripted LookAt (priority >= 3)!
    const uint32_t cur_prio = *reinterpret_cast<const uint32_t*>(hla + 0x3Cu);
    if (cur_prio >= 3u) return;

    // Deliberate Idle-vs-Input separation: idle standing leaves vanilla ambient gaze 100% untouched!
    const bool has_input_motion = (g_st.stick_pushed_f != 0 || g_st.target_rank_mode != 0 ||
                                   g_st.on_air_f != 0 || g_st.on_vault_f != 0 || g_st.on_hang_f != 0);
    if (!has_input_motion) return;

    if (*reinterpret_cast<const uint8_t*>(mod + 0x6B4u) == 0u) return;
    const uint32_t params_addr = *reinterpret_cast<const uint32_t*>(mod + 0x6B0u);
    if (params_addr == 0u) return;
    if (g_base != 0 && !IsSafeReadablePtr(params_addr, 0x100u)) return;

    FnLookAtSetTargetPos fn_set = ResolveLookAtSetTargetPos();
    FnLookAtClearTarget fn_clr = ResolveLookAtClearTarget();
    if (!fn_set || !fn_clr) return;

    float cx = g_st.cam_forward.x;
    float cy = g_st.cam_forward.y;
    float cz = g_st.cam_forward.z;
    const float c_h = std::sqrt(cx * cx + cy * cy);
    const float c_len = std::sqrt(cx * cx + cy * cy + cz * cz);
    if (!(c_h > 1e-4f) || !(c_len > 1e-4f) || !std::isfinite(c_len)) return;
    cx /= c_len;
    cy /= c_len;
    cz /= c_len;

    // Clamp pitch to natural neck/eye comfort elevation [-40 deg, +40 deg] (sin(40 deg) ~= 0.6428)
    constexpr float kMaxSinPitch = 0.6428f;
    if (cz > kMaxSinPitch) cz = kMaxSinPitch;
    if (cz < -kMaxSinPitch) cz = -kMaxSinPitch;
    const float clamped_h = std::sqrt(1.0f - cz * cz);
    const float c_h_norm = std::sqrt(cx * cx + cy * cy);
    if (!(c_h_norm > 1e-4f)) return;
    cx = (cx / c_h_norm) * clamped_h;
    cy = (cy / c_h_norm) * clamped_h;

    const float eye_z_off = (g_st.crouch_on != 0) ? 1.10f : 1.55f;
    const float eye_x = g_st.player_coords.x;
    const float eye_y = g_st.player_coords.y;
    const float eye_z = g_st.player_coords.z + eye_z_off;

    float tx = eye_x + cx * 12.0f;
    float ty = eye_y + cy * 12.0f;
    float tz = eye_z + cz * 12.0f;

    // Priority 1: Fresh committed Parkour target (<= 18t old, LT/RT active) within camera cone -> 70/30 target+ray blend!
    if (g_st.target_rank_mode != 0 && g_st.last_win_valid != 0 &&
        (g_st.tick_counter - g_st.last_win_tick) <= 18u) {
        const float wx = g_st.last_win_pos.x - eye_x;
        const float wy = g_st.last_win_pos.y - eye_y;
        const float wz = g_st.last_win_pos.z - eye_z;
        const float wd = std::sqrt(wx * wx + wy * wy + wz * wz);
        if (wd >= 0.75f && wd <= 14.0f && std::isfinite(wd)) {
            const float dot_cam = (wx * cx + wy * cy + wz * cz) / wd;
            if (dot_cam >= 0.35f) {
                const float ray_x = eye_x + cx * wd;
                const float ray_y = eye_y + cy * wd;
                const float ray_z = eye_z + cz * wd;
                tx = 0.70f * g_st.last_win_pos.x + 0.30f * ray_x;
                ty = 0.70f * g_st.last_win_pos.y + 0.30f * ray_y;
                tz = 0.70f * g_st.last_win_pos.z + 0.30f * ray_z;
            }
        }
    }

    // Anti-Owl-Neck Guard: smoothly relax all 3 channels when camera orbits behind Ezio's shoulders (> ~98 deg)
    const float ldx = tx - eye_x;
    const float ldy = ty - eye_y;
    const float lh = std::sqrt(ldx * ldx + ldy * ldy);
    const float pfx = g_st.player_rotation.x;
    const float pfy = g_st.player_rotation.y;
    const float pflen = std::sqrt(pfx * pfx + pfy * pfy);
    if (lh > 1e-4f && pflen > 1e-4f) {
        const float body_dot = (ldx * pfx + ldy * pfy) / (lh * pflen);
        if (body_dot < -0.15f) {
            fn_clr(mod, nullptr, 1, 0);
            fn_clr(mod, nullptr, 1, 1);
            fn_clr(mod, nullptr, 1, 2);
            g_st.dynamic_head_lookat_override_f = 1;
            return;
        }
    }

    // 16-byte aligned static target Vec4 (100% movaps-safe in +0x004BAF10!)
    g_st.dynamic_lookat_target = {tx, ty, tz, 1.0f};
    uint8_t* params = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(params_addr));
    params[0xEDu] = 0u;  // Smooth dynamic solver mode
    *reinterpret_cast<float*>(params + 0x48u) = 1.0f;  // Channel 0 (Eyes) weight
    *reinterpret_cast<float*>(params + 0x4Cu) = 1.0f;  // Channel 1 (Neck + Head) weight

    fn_set(mod, nullptr, &g_st.dynamic_lookat_target, 0);
    fn_set(mod, nullptr, &g_st.dynamic_lookat_target, 1);
    fn_clr(mod, nullptr, 1, 2);  // Keep Channel 2 (Torso/Spine) relaxed
    g_st.dynamic_head_lookat_override_f = 1;
}
