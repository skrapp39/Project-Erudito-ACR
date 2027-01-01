// ============================================================================
// ACR_APS.asi (AC: Advanced Puppeteering System) - ASI Entry Point
// Ticket: T-056-parkour
// Architecture:
//   - v4_state.h      : IniConfig, RuntimeState, INI parser, logger
//   - v4_primitives.h : Alias classifiers, White Room safety, Capsule Tuck, Roll, Crouch
//   - v4_targeting.h  : LT Close / RT Far+Up / Wall-Run+Eject Reach / Option-B Vault Filter / Force-Grab / Foot-Prio / Freeform
//   - v4_tricks.h     : Unified Frame-0 Arc + Capsule Tuck for Flips (LB) & Option-B 1-Clip Vaults (RB) + SubmitAction router
//   - v4_router.h     : 5-Layer Controller Router + Unified Free-Hang Bar Swing
//   - v4_hooks.h      : 172 verified ASLR-safe x86 hook trampolines + 29 verified read-only callees
// ============================================================================
#include "v4_hooks.h"

#ifndef ACR_UNIT_TEST_ONLY

#if defined(ACR_TESTER_BUILD) && !defined(ACR_PUBLIC_RELEASE)
#ifndef ACR_BUILD_TAG
#define ACR_BUILD_TAG "BETA-01"
#endif

struct TesterWatermarkBlock {
    uint8_t bytes[48];
};

static constexpr TesterWatermarkBlock MakeTesterWatermark(const char* tag) {
    TesterWatermarkBlock blk{};
    blk.bytes[0] = 0x9Du;
    blk.bytes[1] = 0x3Au;
    blk.bytes[2] = 0xE7u;
    blk.bytes[3] = 0x51u;
    blk.bytes[4] = static_cast<uint8_t>(6u ^ 0xA5u);
    blk.bytes[5] = static_cast<uint8_t>(16u ^ 0xA5u);
    size_t len = 0;
    while (tag[len] != '\0' && len < 32u) ++len;
    blk.bytes[6] = static_cast<uint8_t>(static_cast<uint8_t>(len) ^ 0x5Au);
    blk.bytes[7] = 0x00u;  // No expiry
    for (size_t i = 0; i < 32u; ++i) {
        const uint8_t ch = (i < len) ? static_cast<uint8_t>(tag[i]) : 0u;
        const uint8_t mask = static_cast<uint8_t>((0x6Du + 13u * i) & 0xFFu);
        blk.bytes[8u + i] = static_cast<uint8_t>(((ch ^ mask) + static_cast<uint8_t>(7u * i)) & 0xFFu);
    }
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < 40u; ++i) {
        h ^= blk.bytes[i];
        h *= 16777619u;
    }
    blk.bytes[40] = static_cast<uint8_t>(h & 0xFFu);
    blk.bytes[41] = static_cast<uint8_t>((h >> 8) & 0xFFu);
    blk.bytes[42] = static_cast<uint8_t>((h >> 16) & 0xFFu);
    blk.bytes[43] = static_cast<uint8_t>((h >> 24) & 0xFFu);
    blk.bytes[44] = 0xC4u;
    blk.bytes[45] = 0x7Eu;
    blk.bytes[46] = 0x19u;
    blk.bytes[47] = 0xB2u;
    return blk;
}

static const TesterWatermarkBlock kTesterWatermark = MakeTesterWatermark(ACR_BUILD_TAG);

static bool DecodeTesterWatermarkTag(char out_tag[33]) {
    const volatile uint8_t* p = kTesterWatermark.bytes;
    if (p[0] != 0x9Du || p[1] != 0x3Au || p[2] != 0xE7u || p[3] != 0x51u) return false;
    if (p[44] != 0xC4u || p[45] != 0x7Eu || p[46] != 0x19u || p[47] != 0xB2u) return false;
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < 40u; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    const uint32_t stored = static_cast<uint32_t>(p[40]) |
                            (static_cast<uint32_t>(p[41]) << 8) |
                            (static_cast<uint32_t>(p[42]) << 16) |
                            (static_cast<uint32_t>(p[43]) << 24);
    if (h != stored) return false;
    size_t len = static_cast<size_t>(p[6] ^ 0x5Au);
    if (len > 32u) len = 32u;
    for (size_t i = 0; i < len; ++i) {
        const uint8_t raw = static_cast<uint8_t>((p[8u + i] - static_cast<uint8_t>(7u * i)) & 0xFFu);
        const uint8_t mask = static_cast<uint8_t>((0x6Du + 13u * i) & 0xFFu);
        out_tag[i] = static_cast<char>(raw ^ mask);
    }
    out_tag[len] = '\0';
    return len > 0;
}
#elif !defined(ACR_TESTER_BUILD)
[[maybe_unused]] static bool IsParkourProfileActive(const char* game_dir, std::string* out_owner) {
    std::string owner_path = std::string(game_dir) + "\\Extracted\\ACR_Extracted_Owner.txt";
    FILE* f = std::fopen(owner_path.c_str(), "r");
    if (!f) {
        if (out_owner) *out_owner = "<missing>";
        return false;
    }
    char buf[128] = {};
    if (std::fgets(buf, sizeof(buf), f) == nullptr) buf[0] = '\0';
    std::fclose(f);
    std::string ow = TrimStr(buf);
    for (char& ch : ow) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    if (out_owner) *out_owner = ow;
    return ow == "parkour";
}
#endif

static bool BuildAndInstallAllHooks() {
    g_cave = static_cast<uint8_t*>(VirtualAlloc(nullptr, 65536, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!g_cave) return false;
    g_asm.Init(g_cave, 65536);

    uint32_t site_count = 0;
    if (!EmitAllHooksIntoCave(true, &site_count) || !g_asm.ok) {
        UninstallAllHooks();
        return false;
    }

    LogLine("Hooks active v6.16 (Pass 95C-6: Mid-Wall-Run Quick Stick-Flick & Vault Trigger/Feet-Entry Polish): %u/%u sites installed cleanly (cave used=%u/65536 B, max_rel8=%u)",
            static_cast<unsigned>(site_count), static_cast<unsigned>(g_patches.size()),
            static_cast<unsigned>(g_asm.pos), static_cast<unsigned>(g_asm.max_rel8));
    return true;
}

static DWORD WINAPI InitThread(LPVOID) {
    char dll_path[MAX_PATH] = {};
    GetModuleFileNameA(g_hmod, dll_path, MAX_PATH);

    std::string asi_dir = dll_path;
    const size_t sl1 = asi_dir.find_last_of("\\/");
    asi_dir = (sl1 != std::string::npos) ? asi_dir.substr(0, sl1) : ".";
    std::snprintf(g_ini_path, MAX_PATH, "%s\\ACR_APS.ini", asi_dir.c_str());
    std::snprintf(g_log_path, MAX_PATH, "%s\\ACR_APS.log", asi_dir.c_str());
#ifndef ACR_TESTER_BUILD
    char game_exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, game_exe, MAX_PATH);
    std::snprintf(g_census_path, MAX_PATH, "%s\\ACR_WorldCensus.csv", asi_dir.c_str());
    std::snprintf(g_seq_path, MAX_PATH, "%s\\ACR_SequenceTrace.csv", asi_dir.c_str());
    std::snprintf(g_anim_path, MAX_PATH, "%s\\ACR_AnimTiming.csv", asi_dir.c_str());
    if (FILE* f = std::fopen(g_log_path, "w")) {
        std::fprintf(f, "=== ACR_APS.asi v6.16 (AC: Advanced Puppeteering System) Session Start ===\n");
        std::fclose(f);
    }
    std::string game_dir = game_exe;
    const size_t sl2 = game_dir.find_last_of("\\/");
    game_dir = (sl2 != std::string::npos) ? game_dir.substr(0, sl2) : ".";
#else
#ifdef ACR_PUBLIC_RELEASE
    if (FILE* f = std::fopen(g_log_path, "w")) {
        std::fprintf(f, "=== AC: Advanced Puppeteering System (ACR_APS) v6.16 [RELEASE] ===\n");
        std::fclose(f);
    }
#else
    char build_tag[33] = "BETA";
    DecodeTesterWatermarkTag(build_tag);
    if (FILE* f = std::fopen(g_log_path, "w")) {
        std::fprintf(f, "=== AC: Advanced Puppeteering System (ACR_APS) v6.16 [%s] ===\n", build_tag);
        std::fclose(f);
    }
#endif
#endif

    g_cfg = ParseIniFile(g_ini_path);
    g_st.disable_stumble_f = (g_cfg.disable_stumble != 0) ? 1 : 0;
    SyncWallReboundRuntimeConfig();
#ifndef ACR_TESTER_BUILD
    if (g_cfg.log_world_census != 0) {
        EnsureWorldCensusHeader(true);
    }
    if (g_cfg.log_sequence_trace != 0) {
        EnsureSequenceTraceHeader(true);
    }
    if (g_cfg.log_anim_timing != 0) {
        EnsureAnimTimingHeader(true);
    }
#endif
    if (g_cfg.enabled == 0) {
#ifdef ACR_TESTER_BUILD
        StatusLogLine("Status: Disabled (Enabled=0)");
#else
        LogLine("Disabled in ACR_APS.ini (Enabled=0). Staying dormant.");
#endif
        return 0;
    }

#ifndef ACR_TESTER_BUILD
    std::string owner;
    const bool is_pk = IsParkourProfileActive(game_dir.c_str(), &owner);
    if (g_cfg.only_on_parkour_profile != 0 && !is_pk) {
        LogLine("Dormant: ACR_Extracted_Owner.txt='%s' != 'parkour' (OnlyOnParkourProfile=1).", owner.c_str());
        return 0;
    }
#endif

    HMODULE exe_mod = GetModuleHandleA(nullptr);
    g_base = reinterpret_cast<uintptr_t>(exe_mod);
    if (!g_base) {
#ifdef ACR_TESTER_BUILD
        StatusLogLine("Status: Init failed (E01)");
#else
        LogLine("ERROR: GetModuleHandleA(NULL) returned 0.");
#endif
        return 0;
    }

    Sleep(500);
    if (InterlockedCompareExchange(&g_shutting_down, 0, 0) != 0) return 0;

    if (!VerifyAllHookSites()) {
#ifdef ACR_TESTER_BUILD
        StatusLogLine("Status: Init failed (E02)");
#else
        LogLine("ABORTED: One or more hook sites failed byte check (CE running or unsupported EXE). 0 patches applied.");
#endif
        return 0;
    }
    if (!BuildAndInstallAllHooks()) {
        UninstallAllHooks();
#ifdef ACR_TESTER_BUILD
        StatusLogLine("Status: Init failed (E03)");
#else
        LogLine("ABORTED: Failed allocating/installing hook trampolines.");
#endif
        return 0;
    }

#ifdef ACR_TESTER_BUILD
    StatusLogLine("Status: Active");
#else
    LogLine("Attached v6.16 (g_base=0x%08X Profile=%s AutoJump=%d HeadLook=%d Turn=%.1f/%.1f/%.1f StepCad=%.2fx LT=%.2f/%.2fm RT=%.2f/%.2fm Walk=%.2f Jog=%.2f Sprint=%.2f Chase=%.2f RTWallRate=%.2fx VaultRate=%.2fx JumpRate=%.2fx DiveRate=%.2fx LTClose=%.2fm WallBump=%.2f/%.2fm AirReb=%.2f/%.0fdeg CamNeutral=%.1f Up=+%.1f Down=-%.1f DownZ=%.1fm Cone=%.0f/%.0f PasCone=%.0f/%.0f EdgeStick=%.2f LTDropPop=%.2fm OpenImp=%.2f/%.2f BarDZ=%.2fm MaxH=%.2fm MaxReach=%.2fm RTBlk1=%.2f/%.2f SwingShift=%.2f/%.2f SwingLSGate=%d SwingStick=%.2f AFGate=%d/%d DisableStumble=%d AutoCal=%d FlickVel=%.2f FlickImp=%.2f FlickRel=%.2f/%.2f/%dt WallGuard=%d QuickTap=%d SwingHold=%d FlipMaxRate=%.2fx MidAirRem=%.2fs ShuffleMinDrop=%.2fm TakeoffSel=%d Census=%d Seq=%d Anim=%d)",
            static_cast<unsigned>(g_base), owner.c_str(), g_cfg.auto_jump, g_cfg.dynamic_head_lookat,
            static_cast<double>(g_cfg.ground_turn_rate_walk),
            static_cast<double>(g_cfg.ground_turn_rate_jog),
            static_cast<double>(g_cfg.ground_turn_rate_sprint),
            static_cast<double>(g_cfg.ground_turn_step_cadence),
            static_cast<double>(g_cfg.lt_jump_dist), static_cast<double>(g_cfg.lt_jump_peak),
            static_cast<double>(g_cfg.rt_jump_dist), static_cast<double>(g_cfg.rt_jump_peak),
            static_cast<double>(g_cfg.walk_scale), static_cast<double>(g_cfg.jog_scale),
            static_cast<double>(g_cfg.sprint_scale), static_cast<double>(g_cfg.chase_scale),
            static_cast<double>(g_cfg.rt_wallrun_play_rate), static_cast<double>(g_cfg.vault_play_rate),
            static_cast<double>(g_cfg.jump_arc_play_rate), static_cast<double>(g_cfg.dive_arc_play_rate),
            static_cast<double>(g_cfg.lt_max_close_dist),
            static_cast<double>(g_st.ground_wall_bump_dist), static_cast<double>(g_st.ground_wall_bump_off),
            static_cast<double>(g_cfg.air_wall_rebound_min_speed), static_cast<double>(g_cfg.air_wall_rebound_max_angle_deg),
            static_cast<double>(g_cfg.cam_neutral_deg), static_cast<double>(g_cfg.cam_up_deg),
            static_cast<double>(g_cfg.cam_down_deg), static_cast<double>(g_cfg.cam_down_box_min_z),
            static_cast<double>(g_cfg.primary_cone_deg), static_cast<double>(g_cfg.fallback_cone_deg),
            static_cast<double>(g_cfg.passive_edge_cone_deg), static_cast<double>(g_cfg.passive_edge_fallback_deg),
            static_cast<double>(g_cfg.auto_freerun_edge_stick_min),
            static_cast<double>(g_cfg.lt_drop_arc_pop_height),
            static_cast<double>(g_cfg.open_lt_impulse_scale), static_cast<double>(g_cfg.open_rt_impulse_scale),
            static_cast<double>(g_cfg.bar_grab_min_dz),
            static_cast<double>(g_cfg.max_real_target_horiz), static_cast<double>(g_cfg.max_coupled_target_reach),
            static_cast<double>(g_cfg.rt_block1_fwd_max), static_cast<double>(g_cfg.rt_block1_up_max),
            static_cast<double>(g_cfg.swing_far_dist), static_cast<double>(g_cfg.swing_far_height),
            g_cfg.swing_require_stick_release,
            static_cast<double>(g_cfg.swing_takeoff_stick_min),
            g_cfg.auto_freerun_gate_ticks, g_cfg.auto_freerun_idle_decay_ticks,
            g_cfg.disable_stumble,
            g_cfg.auto_calibrate,
            static_cast<double>(g_cfg.flick_vel_min),
            static_cast<double>(g_cfg.flick_impulse_min),
            static_cast<double>(g_cfg.flick_peak_min),
            static_cast<double>(g_cfg.flick_rest_max),
            g_cfg.flick_max_ticks,
            g_cfg.wall_catch_guard_ticks, g_cfg.quick_trick_tap_ticks,
            g_cfg.swing_min_hold_ticks,
            static_cast<double>(g_cfg.flip_max_play_rate),
            static_cast<double>(g_cfg.midair_flip_min_rem_sec),
            static_cast<double>(g_cfg.shuffle_min_drop_height),
            g_cfg.jump_takeoff_selector,
            g_cfg.log_world_census, g_cfg.log_sequence_trace, g_cfg.log_anim_timing);
#endif
    return 0;
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hmod = hModule;
        DisableThreadLibraryCalls(hModule);
        g_worker = CreateThread(nullptr, 0, InitThread, nullptr, 0, nullptr);
    } else if (reason == DLL_PROCESS_DETACH) {
        InterlockedExchange(&g_shutting_down, 1);
        if (g_worker) {
            WaitForSingleObject(g_worker, 1500);
            CloseHandle(g_worker);
            g_worker = nullptr;
        }
        UninstallAllHooks();
    }
    return TRUE;
}

#endif  // !ACR_UNIT_TEST_ONLY
