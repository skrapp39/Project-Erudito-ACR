#pragma once
// ============================================================================
// ACR_Erudito.asi (Project Erudito) - ASLR-Safe Hook Trampolines
// Ticket: T-056-parkour
// Scope: 171 verified ASLR-safe hook sites + 29 verified read-only engine callees.
// ============================================================================
#include "v4_router.h"

struct PatchRec {
    uint32_t rva;
    std::vector<uint8_t> orig;
    bool applied = false;
};

class AsmBuf {
public:
    uint8_t* base = nullptr;
    size_t cap = 0;
    size_t pos = 0;
    bool ok = true;
    size_t max_rel8 = 0;

    void Init(uint8_t* p, size_t c) { base = p; cap = c; pos = 0; ok = true; max_rel8 = 0; }
    uintptr_t Cur() const { return reinterpret_cast<uintptr_t>(base + pos); }

    void Emit(const void* data, size_t n) {
        std::memcpy(base + pos, data, n);
        pos += n;
    }
    void Db(uint8_t v) { base[pos++] = v; }
    void Dd(uint32_t v) { Emit(&v, 4); }
    void Ptr(const void* p) { Dd(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p))); }
    void Jmp(uintptr_t target) {
        Db(0xE9);
        int32_t rel = static_cast<int32_t>(target - (Cur() + 4));
        Dd(static_cast<uint32_t>(rel));
    }
    void Jcc(uint8_t cc2, uintptr_t target) {
        Db(0x0F);
        Db(cc2);
        int32_t rel = static_cast<int32_t>(target - (Cur() + 4));
        Dd(static_cast<uint32_t>(rel));
    }
    void Call(uintptr_t target) {
        Db(0xE8);
        int32_t rel = static_cast<int32_t>(target - (Cur() + 4));
        Dd(static_cast<uint32_t>(rel));
    }
    size_t EmitJmpShort() {
        Db(0xEB);
        Db(0x00);
        return pos - 1;
    }
    size_t EmitJccShort(uint8_t cc_short) {
        Db(cc_short);
        Db(0x00);
        return pos - 1;
    }
    void SaveAllXmm() {
        Emit("\x81\xEC\x80\x00\x00\x00", 6);  // sub esp, 0x80
        Emit("\xF3\x0F\x7F\x04\x24", 5);      // movdqu [esp], xmm0
        for (uint8_t reg = 1; reg < 8; ++reg) {
            Db(0xF3);
            Db(0x0F);
            Db(0x7F);
            Db(static_cast<uint8_t>(0x44 | (reg << 3)));
            Db(0x24);
            Db(static_cast<uint8_t>(reg * 0x10));
        }
    }
    void RestoreAllXmm() {
        Emit("\xF3\x0F\x6F\x04\x24", 5);      // movdqu xmm0, [esp]
        for (uint8_t reg = 1; reg < 8; ++reg) {
            Db(0xF3);
            Db(0x0F);
            Db(0x6F);
            Db(static_cast<uint8_t>(0x44 | (reg << 3)));
            Db(0x24);
            Db(static_cast<uint8_t>(reg * 0x10));
        }
        Emit("\x81\xC4\x80\x00\x00\x00", 6);  // add esp, 0x80
    }
    void CallCDeclReg(void* fn_ptr, uint8_t modrm_push_reg) {
        Db(0x9C);  // pushfd
        Db(0x60);  // pushad
        SaveAllXmm();
        if (modrm_push_reg != 0xFF) Db(modrm_push_reg);
        Call(reinterpret_cast<uintptr_t>(fn_ptr));
        if (modrm_push_reg != 0xFF) Emit("\x83\xC4\x04", 3);
        RestoreAllXmm();
        Db(0x61);  // popad
        Db(0x9D);  // popfd
    }
    void CallCDeclTwoRegs(void* fn_ptr, uint8_t push_arg2_op, uint8_t push_arg1_op) {
        Db(0x9C);  // pushfd
        Db(0x60);  // pushad
        SaveAllXmm();
        Db(push_arg2_op);
        Db(push_arg1_op);
        Call(reinterpret_cast<uintptr_t>(fn_ptr));
        Emit("\x83\xC4\x08", 3);
        RestoreAllXmm();
        Db(0x61);  // popad
        Db(0x9D);  // popfd
    }
    void CallCDeclThreeRegs(void* fn_ptr, uint8_t push_arg3_op, uint8_t push_arg2_op, uint8_t push_arg1_op) {
        Db(0x9C);  // pushfd
        Db(0x60);  // pushad
        SaveAllXmm();
        Db(push_arg3_op);
        Db(push_arg2_op);
        Db(push_arg1_op);
        Call(reinterpret_cast<uintptr_t>(fn_ptr));
        Emit("\x83\xC4\x0C", 3);
        RestoreAllXmm();
        Db(0x61);  // popad
        Db(0x9D);  // popfd
    }
    void MovBytePtrAbs(uint8_t* addr, uint8_t val) {
        Db(0xC6);
        Db(0x05);
        Ptr(addr);
        Db(val);
    }
    size_t CmpByteAbs(uint8_t* addr, uint8_t val, uint8_t cc_skip) {
        Db(0x80);
        Db(0x3D);
        Ptr(addr);
        Db(val);
        Db(cc_skip);
        Db(0x00);
        return pos - 1;
    }
    size_t CmpByteAbsRel32(uint8_t* addr, uint8_t val, uint8_t cc2) {
        Db(0x80);
        Db(0x3D);
        Ptr(addr);
        Db(val);
        Db(0x0F);
        Db(cc2);
        Dd(0);
        return pos - 4;
    }
    void PatchRel8(size_t disp_off) {
        size_t delta = pos - (disp_off + 1);
        if (delta > max_rel8) max_rel8 = delta;
        if (delta > 127) {
            ok = false;
            base[disp_off] = 0;
            return;
        }
        base[disp_off] = static_cast<uint8_t>(delta);
    }
    void PatchRel32(size_t disp32_off) {
        int32_t rel = static_cast<int32_t>(pos - (disp32_off + 4));
        std::memcpy(base + disp32_off, &rel, 4);
    }
};

static std::vector<PatchRec> g_patches;
static AsmBuf g_asm;

#ifdef ACR_UNIT_TEST_ONLY
struct TestHookStubRec {
    uint32_t rva;
    size_t len;
    uintptr_t stub_start;
    uintptr_t stub_end;
};
static std::vector<TestHookStubRec> g_test_hook_stubs;
#endif

static bool ParseHex(const char* hex, std::vector<uint8_t>& out) {
    out.clear();
    for (const char* p = hex; *p;) {
        while (*p == ' ') ++p;
        if (!*p) break;
        if (!p[1]) return false;
        char bstr[3] = {p[0], p[1], 0};
        out.push_back(static_cast<uint8_t>(std::strtoul(bstr, nullptr, 16)));
        p += 2;
    }
    return !out.empty();
}

static bool WriteJmpPatch(uint32_t rva, size_t len, uintptr_t stub_addr) {
    uint8_t* dst = reinterpret_cast<uint8_t*>(g_base + rva);
    DWORD oldp = 0;
    if (!VirtualProtect(dst, len, PAGE_EXECUTE_READWRITE, &oldp)) return false;
    dst[0] = 0xE9;
    int32_t rel = static_cast<int32_t>(stub_addr - (reinterpret_cast<uintptr_t>(dst) + 5));
    std::memcpy(dst + 1, &rel, 4);
    for (size_t i = 5; i < len; ++i) dst[i] = 0x90;
    DWORD tmp = 0;
    VirtualProtect(dst, len, oldp, &tmp);
    FlushInstructionCache(GetCurrentProcess(), dst, len);
    for (auto& pr : g_patches) {
        if (pr.rva == rva) pr.applied = true;
    }
    return true;
}

static const float kDiagClimbLeap236 = 2.36f;
static const float kDiagHorizClamp155 = 1.55f;
static const float kDiagClamp190 = 1.90f;
static const float kDiagAngle160 = 1.60f;
static const float kDiagAngleHang170 = 1.70f;
static const float kDiagWallrunBack078 = 0.78f;
static const float kDiagZero = 0.0f;
alignas(16) static const uint64_t kDiagAbsDoubleMask[2] = {0x7FFFFFFFFFFFFFFFULL, 0x7FFFFFFFFFFFFFFFULL};

static bool EmitAllHooksIntoCave(bool apply_exe_patches, uint32_t* out_site_count) {
    uint32_t sites = 0;
#ifdef ACR_UNIT_TEST_ONLY
    g_test_hook_stubs.clear();
#endif
    auto WriteHookOrRecord = [&](uint32_t rva, size_t len, uintptr_t stub_addr) -> bool {
        ++sites;
#ifdef ACR_UNIT_TEST_ONLY
        g_test_hook_stubs.push_back(TestHookStubRec{rva, len, stub_addr, g_asm.Cur()});
#endif
        if (!apply_exe_patches) return true;
        return WriteJmpPatch(rva, len, stub_addr);
    };
    auto HookSimpleState = [&](uint32_t rva, const char* hex, auto emit_actions) {
        std::vector<uint8_t> orig;
        ParseHex(hex, orig);
        uintptr_t stub = g_asm.Cur();
        emit_actions();
        g_asm.Emit(orig.data(), orig.size());
        g_asm.Jmp(g_base + rva + orig.size());
        WriteHookOrRecord(rva, orig.size(), stub);
    };

    HookSimpleState(0x0531431, "8b 4e 0c 85 c9", [] {
        g_asm.Db(0x88); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pause_f);
    });

    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8b\x46\x08\x8b\x48\x08", 6);  // mov eax, [esi+0x08]; mov ecx, [eax+0x08]
        g_asm.Db(0x9C);  // pushfd
        g_asm.Emit("\x85\xc9", 2);  // test ecx, ecx
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_skip = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);  // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t je_skip = g_asm.pos; g_asm.Dd(0);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&OnPlayerEntityCapturedHelper), 0x51);  // push ecx
        g_asm.PatchRel32(jz_skip);
        g_asm.PatchRel32(je_skip);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x133F54D + 6);
        WriteHookOrRecord(0x133F54D, 6, stub);
    }

    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x66\x0f\xd6\x46\x20", 5);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&CaptureBindsHelper), 0x56);
        g_asm.Jmp(g_base + 0x182932B + 5);
        WriteHookOrRecord(0x182932B, 5, stub);
    }

    HookSimpleState(0x133F903, "0f 29 86 c0 23 00 00", [] {
        g_asm.Emit("\x0f\x11\x05", 3); g_asm.Ptr(&g_st.direction_input);
    });

    {
        // v4.62: HumanLedgeClimb::UpdateHead @ +0x0665785 (6B: 8b 4f 10 8b 51 78)
        // Guard against clobbering on_vault_f=0 / on_hang_f=1 while HumanLedgeClimb sub-state [edi+0xF52] == Vault [edi+0x108B]!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x8a\x87\x52\x0f\x00\x00", 6);  // mov al, byte ptr [edi + 0x0F52]
        g_asm.Emit("\x3a\x87\x8b\x10\x00\x00", 6);  // cmp al, byte ptr [edi + 0x108B]
        g_asm.Db(0x58);  // pop eax (preserves ZF)
        size_t je_in_vault = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 1);
        g_asm.Emit("\x8b\x4f\x10\x8b\x51\x78\x83\xfa\x01", 9);
        size_t jne_crouch = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 1);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        size_t jmp_done = g_asm.EmitJmpShort();
        g_asm.PatchRel8(jne_crouch);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 1);
        g_asm.PatchRel8(jmp_done);
        g_asm.Jmp(g_base + 0x0665785 + 6);
        g_asm.PatchRel8(je_in_vault);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x8b\x4f\x10\x8b\x51\x78", 6);  // original 6B
        g_asm.Jmp(g_base + 0x0665785 + 6);
        WriteHookOrRecord(0x0665785, 6, stub);
    }

    HookSimpleState(0x16FFFBD, "8b 6b 04 89 6c 24 04", [] {
        // v4.21: Player-guarded ([ecx+0x08]->[+0x0C]==pEntity) and no per-frame dive_beam_f wipe (CE parity)
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x85\xc9", 2);      // test ecx, ecx
        size_t s_z0 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x41\x08", 3);  // mov eax, [ecx + 0x08] (Human*)
        g_asm.Emit("\x85\xc0", 2);      // test eax, eax
        size_t s_z1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x0c", 3);  // mov eax, [eax + 0x0C] (Entity*)
        g_asm.Emit("\x85\xc0", 2);      // test eax, eax
        size_t s_z2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);  // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 1);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 1);
        g_asm.PatchRel8(s_z0);
        g_asm.PatchRel8(s_z1);
        g_asm.PatchRel8(s_z2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
    });

    HookSimpleState(0x15E0C30, "55 8b ec 8b 45 10", [] {
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 1);
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        g_asm.MovBytePtrAbs(&g_st.player_wall_hang_latch, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 0);
    });

    HookSimpleState(0x06C34A4, "8b 46 08 8b 90 0c 01 00 00", [] {
        g_asm.MovBytePtrAbs(&g_st.vault_inner_ledge_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
    });

    HookSimpleState(0x1707070, "55 8b ec 8b 45 10", [] {
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 1);
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        g_asm.MovBytePtrAbs(&g_st.player_wall_hang_latch, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 0);
    });

    HookSimpleState(0x06D058D, "8b 6b 04 89 6c 24 04", [] {
        // v4.21: Player-guarded ([[[ecx+8]+0x108]+4]==pEntity) and mutually-exclusive state flags (fixes stale air=1 hang=1 / ground=1!)
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x85\xc9", 2);                  // test ecx, ecx
        size_t s_z0 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x41\x08", 3);              // mov eax, [ecx + 0x08]
        g_asm.Emit("\x85\xc0", 2);                  // test eax, eax
        size_t s_z1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x80\x08\x01\x00\x00", 6);  // mov eax, [eax + 0x108]
        g_asm.Emit("\x85\xc0", 2);                  // test eax, eax
        size_t s_z2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x04", 3);              // mov eax, [eax + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);  // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 1);
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.player_wall_hang_latch, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 0);
        g_asm.PatchRel8(s_z0);
        g_asm.PatchRel8(s_z1);
        g_asm.PatchRel8(s_z2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
    });

    HookSimpleState(0x0677F11, "8b ec 83 7d 08 00", [] {
        // v4.21: Player-guarded ([[[ecx+8]+0x108]+4]==pEntity) and arg0==0 (hang enter only) so NPCs/exits never wipe Ezio's dive_beam_f!
        g_asm.Db(0x50);  // push eax (stack: [esp]=eax, [esp+4]=saved_ebp, [esp+8]=ret, [esp+0x0C]=arg0)
        g_asm.Emit("\x83\x7c\x24\x0c\x00", 5);      // cmp dword ptr [esp + 0x0C], 0
        size_t s_ex = g_asm.EmitJccShort(0x75);     // jne skip (arg0 != 0 -> exit, not enter)
        g_asm.Emit("\x85\xc9", 2);                  // test ecx, ecx
        size_t s_z0 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x41\x08", 3);              // mov eax, [ecx + 0x08]
        g_asm.Emit("\x85\xc0", 2);                  // test eax, eax
        size_t s_z1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x80\x08\x01\x00\x00", 6);  // mov eax, [eax + 0x108]
        g_asm.Emit("\x85\xc0", 2);                  // test eax, eax
        size_t s_z2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x04", 3);              // mov eax, [eax + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);  // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_inner_ledge_f, 0);
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 0);
        g_asm.PatchRel8(s_ex);
        g_asm.PatchRel8(s_z0);
        g_asm.PatchRel8(s_z1);
        g_asm.PatchRel8(s_z2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);  // pop eax (orig 8b ec 83 7d 08 00 sets ebp and EFLAGS cleanly)
    });

    HookSimpleState(0x15DA9DF, "8b 17 8b 82 d8 07 00 00", [] {
        // v4.22: Player-guarded ([esi+0x394]->[+0x0C]==pEntity) AND keep dive_beam_f alive during
        // ground-running Force-Grab takeoff windup (forced_hang_enable==1); v4_router.h clears on
        // air->ground landing, B release, or 45-tick (~0.75s) ground abort TTL!
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394] (Human*)
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_z1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_z2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        size_t s_fh = g_asm.CmpByteAbs(&g_st.forced_hang_enable, 1, 0x74);
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 0);
        g_asm.PatchRel8(s_fh);
        g_asm.PatchRel8(s_z1);
        g_asm.PatchRel8(s_z2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
    });

    HookSimpleState(0x158FB1D, "8b 6b 04 89 6c 24 04", [] {
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&OnEnterSolveParkourTargetHelper), 0x53);  // push ebx
    });

    HookSimpleState(0x0683910, "55 8b ec 83 7d 08 00", [] {
        // v4.62: Player-guarded ([[[ecx+8]+0x108]+4]==pEntity) + arg0==0 (tick update) ONLY!
        // CRITICAL FIX: arg0==1 is Anvil's post-update pass on EVERY SINGLE FRAME (NOT vault exit!).
        // Clearing on_vault_f=0 on arg0!=0 previously wiped on_vault_f every frame before UnityRouterTick ran!
        // Exit clears cleanly via HumanInAir/HumanGround/HumanNSO/HumanHang/UpdateHead(!vault) + 120t watchdog.
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x85\xc9", 2);                                          // test ecx, ecx
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_z0 = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x8b\x41\x08", 3);                                      // mov eax, [ecx + 0x08] (Human*)
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_z1 = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x8b\x80\x08\x01\x00\x00", 6);                          // mov eax, [eax + 0x108]
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_z2 = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x8b\x40\x04", 3);                                      // mov eax, [eax + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);           // cmp eax, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ne = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x83\x7c\x24\x0c\x00", 5);                              // cmp dword ptr [esp + 0x0C], 0
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ex = g_asm.pos; g_asm.Dd(0); // jne rel32 skip (post-update pass -> keep on_vault_f intact!)
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 1);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 0);
        // v5.07 (Design 2): Always run Phase-0 / inactive-trajectory self-heal helper BEFORE HumanVault::Update (+0x0679D20)!
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x51);  // push ecx (HumanVault*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&TickVaultPhase0ApproachHelper));
        g_asm.Emit("\x83\xC4\x04", 3);  // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x59);  // pop ecx
        g_asm.PatchRel32(s_ex);
        g_asm.PatchRel32(s_z0);
        g_asm.PatchRel32(s_z1);
        g_asm.PatchRel32(s_z2);
        g_asm.PatchRel32(s_ne);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
    });

    HookSimpleState(0x1708700, "55 8b ec 8b 45 10", [] {
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        g_asm.MovBytePtrAbs(&g_st.player_wall_hang_latch, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 0);
    });

    // v4.77: Track player hiding spots (AssassinTaskHayStack @ +0x1718470 & AssassinTaskKiosk @ +0x1716520)
    // Clears stale on_air_f from mid-air haystack dives & enables clean vanilla HayStackExitQuery (+0x079DF43)!
    HookSimpleState(0x1718470, "55 8b ec 8b 45 10", [] {
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        g_asm.MovBytePtrAbs(&g_st.player_wall_hang_latch, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 1);
    });

    HookSimpleState(0x1716520, "55 8b ec 8b 45 10", [] {
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        g_asm.MovBytePtrAbs(&g_st.player_wall_hang_latch, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 0);
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hide_f, 1);
    });

    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8d\x50\xf8", 3);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&CaptureKbmHelper), 0x52);
        g_asm.Emit("\x0f\xb6\x91\x31\x20\x02\x00", 7);
        g_asm.Jmp(g_base + 0x1794EDB + 7);
        WriteHookOrRecord(0x1794EDB, 7, stub);
    }

    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x66\x0f\xd6\x86\x90\x01\x00\x00", 8);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&UnityRouterTick), 0x56);
        g_asm.Jmp(g_base + 0x182933F + 8);
        WriteHookOrRecord(0x182933F, 8, stub);
    }

    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s1 = g_asm.CmpByteAbs(&g_st.block_air_tackle_f, 1, 0x75);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x1327B42);
        g_asm.PatchRel8(s1);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x84, g_base + 0x1327B42);
        g_asm.Emit("\x8b\x4e\x18", 3);
        g_asm.Jmp(g_base + 0x1327B18 + 5);
        WriteHookOrRecord(0x1327B18, 5, stub);
    }

    // R4 Gate & Unified v3.163 Target Ranker Hook @ +0x1590419 (7B: 83 7b 18 02 8b 53 10)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.CallCDeclTwoRegs(reinterpret_cast<void*>(&RankParkourTargetHelper), 0x55, 0x53);  // push ebp; push ebx -> (ebx, ebp)
        g_asm.Db(0x9C);  // pushfd
        g_asm.Emit("\x83\x3d", 2); g_asm.Ptr(&g_st.ranked_winner_idx); g_asm.Db(0x00);  // cmp dword [ranked_winner_idx], 0
        size_t jl_neg = g_asm.EmitJccShort(0x7C);
        g_asm.Db(0xA1); g_asm.Ptr(&g_st.ranked_winner_idx);                              // mov eax, [ranked_winner_idx]
        g_asm.Emit("\xc7\x05", 2); g_asm.Ptr(&g_st.ranked_winner_idx); g_asm.Dd(0xFFFFFFFFu);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x159088C);
        g_asm.PatchRel8(jl_neg);
        g_asm.Emit("\x83\x3d", 2); g_asm.Ptr(&g_st.ranked_winner_idx); g_asm.Db(0xFE);  // cmp dword [ranked_winner_idx], -2
        size_t jne_van = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\xc7\x05", 2); g_asm.Ptr(&g_st.ranked_winner_idx); g_asm.Dd(0xFFFFFFFFu);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x159092A);
        g_asm.PatchRel8(jne_van);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x83\x7b\x18\x02\x8b\x53\x10", 7);
        g_asm.Jmp(g_base + 0x1590419 + 7);
        WriteHookOrRecord(0x1590419, 7, stub);
    }

    // R4 Takeoff Gate @ +0x1590423 (6B: 0f 85 75 01 00 00 = jne +0x159059E)
    // v4.55 Pass A / v4.73 / v4.74 / v4.77: Player-scoped; 100% vanilla passthrough inside hiding spots (on_hide_f == 1)
    // so HayStackExitQuery (+0x079DF43, solve_mode == 2) works on RT+A / A without requiring RB!
    // Force untargeted 0x80000000 (+0x159092A) ONLY for Tier-1 standstill flat flips OR unarmed solve_mode == 2 outside hiding spots.
    // Normal solve_mode == 1 RT/LT jumps stay 100% untouched (jmp +0x159059E).
    // On non-air LT manual RB vault (on_air_f==0 && parkour_far_enable==0 && vault_enable==1):
    // check [ebp-0xa0] != -1 before falling through to +0x1590429 (if == -1 on wide walls, jump +0x159059E so it NEVER aborts!).
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_pl   = g_asm.CmpByteAbsRel32(&g_st.solve_is_player_f, 1, 0x85);
        size_t s_hide = g_asm.CmpByteAbsRel32(&g_st.on_hide_f, 1, 0x84);         // v4.77: hiding spot -> vanilla exit!
        size_t s_flat = g_asm.CmpByteAbs(&g_st.force_untargeted_flat_flip_f, 1, 0x75);  // jne check_vault
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x159092A);
        g_asm.PatchRel8(s_flat);
        size_t s_ve_off = g_asm.CmpByteAbs(&g_st.vault_enable, 1, 0x75);  // v4.73/v4.74: !vault_enable -> NEVER emit vanilla 0x02!
        size_t s_air  = g_asm.CmpByteAbs(&g_st.on_air_f, 1, 0x74);
        size_t s_pf   = g_asm.CmpByteAbs(&g_st.target_rank_mode, 2, 0x74);
        g_asm.Emit("\x83\xbd\x60\xff\xff\xff\xff", 7);  // cmp dword ptr [ebp - 0xa0], -1
        size_t s_no_vc = g_asm.EmitJccShort(0x74);      // je jump_59E (wide wall -> normal solver + vault_2!)
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x1590423 + 6);
        g_asm.PatchRel8(s_ve_off);
        g_asm.Emit("\x83\x7b\x18\x02", 4);              // v4.74: cmp dword ptr [ebx + 0x18], 2 (solve_mode == 2?)
        size_t s_not_sm2 = g_asm.EmitJccShort(0x75);    // jne jump_59E (normal solve_mode == 1 RT/LT jump untouched!)
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x159092A);                  // unarmed solve_mode == 2 -> return -1 cleanly (no leak to +0x0B85B22/+0x079DF3E!)
        g_asm.PatchRel8(s_not_sm2);
        g_asm.PatchRel8(s_air);
        g_asm.PatchRel8(s_pf);
        g_asm.PatchRel8(s_no_vc);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x159059E);
        g_asm.PatchRel32(s_pl);
        g_asm.PatchRel32(s_hide);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x85, g_base + 0x159059E);
        g_asm.Jmp(g_base + 0x1590423 + 6);
        WriteHookOrRecord(0x1590423, 6, stub);
    }
    // (v5.67: Retired 9 redundant legacy CT #06/#07/G2/G3/G4 solver hooks inside SolveParkourTarget —
    //  +0x159019B, +0x15901ED, +0x1590233, +0x159027F, +0x1590285, +0x1590298, +0x1590461, +0x15904D4, +0x159055A —
    //  RankParkourTargetHelper @ +0x1590419 is now the 100% single owner of active Parkour target selection!)

    {
        // v4.55 Pass A2: Tail-call SolveParkourTarget with exact ACR return VA (g_base + 0x16FF037) on stack!
        // Fixes cave-return bug where RankParkourTargetHelper saw g_cave+off instead of 0x16FF037 (0% Phase-2 solves!).
        uintptr_t stub = g_asm.Cur();
        g_asm.MovBytePtrAbs(&g_st.vault_enable, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_inner_ledge_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 1);
        g_asm.Db(0x68);
        g_asm.Dd(static_cast<uint32_t>(g_base + 0x16FF037u));  // push (g_base + 0x16FF037)
        g_asm.Jmp(g_base + 0x158FB10u);                         // jmp SolveParkourTarget
        WriteHookOrRecord(0x16FF032, 5, stub);
    }

    {
        // v5.05 (Design 2): Pre-Block-1 Roof-Lip Direct HumanVault Gate @ +0x15DA9BD (7B: 80 b8 30 20 00 00 00)
        // Claims roof lip under Ezio's feet BEFORE Block 1 FindBestParkourTarget can grab a distant building 4m away,
        // entering HumanVault (State 7, mode 0xC) DIRECTLY from HumanGround with ZERO HumanInAir Entry arc!
        uintptr_t stub = g_asm.Cur();
        size_t s1 = g_asm.CmpByteAbsRel32(&g_st.vault_enable, 1, 0x85);
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x55);  // push ebp (arg2)
        g_asm.Db(0x56);  // push esi (arg1)
        g_asm.Call(reinterpret_cast<uintptr_t>(&TryDirectRoofLipVaultHelper));
        g_asm.Emit("\x83\xC4\x08", 3);                         // add esp, 8
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                             // test eax, eax (sets ZF)
        g_asm.Db(0x61);  // popad (preserves ZF & restores eax = [esi+0x394]!)
        size_t s_not_lip = g_asm.EmitJccShort(0x74);           // jz not_lip
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\xc6\x80\x2a\x20\x00\x00\x00", 7);         // mov byte ptr [eax + 0x202a], 0
        g_asm.Jmp(g_base + 0x15DBD8Fu);                        // Clean AssassinTaskGround exit (skip Block 1!)
        g_asm.PatchRel8(s_not_lip);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15DA9CAu);                        // Vault armed, not at roof lip -> scan close obstacle
        g_asm.PatchRel32(s1);
        g_asm.Emit("\x80\xb8\x30\x20\x00\x00\x00", 7);
        g_asm.Jmp(g_base + 0x15DA9BD + 7);
        WriteHookOrRecord(0x15DA9BD, 7, stub);
    }


    // v4.20 Forced dive-to-hang & forced-step (CT #07), player-guarded via [ebp-0x24]->owner_ent:
    // 1) @BBCD3E force catch-search mask [ebx+0x14]=0x80 (+ live eax=0x80 & secondary mask [ebx+0x18]=0x80 so
    //    both +0xBB3A70 and Call 2 @+0xBBCE48->+0xBBA720 select 0x0121A149/51 _to_swing dive-catch!),
    //    OR [ebx+0x14]=0x01 (+ eax=0x01) on Force-Foot, OR 0x02 (+ eax=0x02) on Vault, and latch dive_beam_f=1
    //    whenever player [ebx+0x14]==0x80 (both forced and native 0x80)!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        g_asm.Db(0x51);  // push ecx
        g_asm.Emit("\x8b\x4d\xdc", 3);                                        // mov ecx, [ebp - 0x24]
        g_asm.Emit("\x85\xc9", 2);                                            // test ecx, ecx
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_np1 = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x8b\x49\x08", 3);                                        // mov ecx, [ecx + 0x08]
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);             // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jne_np2 = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x59);  // pop ecx
        size_t s_a  = g_asm.CmpByteAbs(&g_st.dive_beam_enable, 1, 0x74);          // je force_hang
        size_t s_b  = g_asm.CmpByteAbs(&g_st.dive_beam_far_enable, 1, 0x74);      // je force_hang
        size_t s_fs = g_asm.CmpByteAbsRel32(&g_st.forced_step_enable, 1, 0x84);   // je force_step
        size_t s_fh = g_asm.CmpByteAbsRel32(&g_st.forced_hang_enable, 1, 0x85);   // jne check_vault2
        size_t s_hf = g_asm.CmpByteAbs(&g_st.on_hang_free_f, 1, 0x74);            // je force_hang
        size_t s_df = g_asm.CmpByteAbsRel32(&g_st.dive_beam_f, 1, 0x85);          // jne check_vault2
        // CT #07 forced_hang_code: force [ebx+0x14]=0x80, eax=0x80, and active [ebx+0x18]=0x80 unless 0x4000
        // v5.15: Strictly require has_locked_target==1 so untargeted open leaps NEVER get stamped with 0x80 / dive_beam_f=1!
        g_asm.PatchRel8(s_a);
        g_asm.PatchRel8(s_b);
        g_asm.PatchRel8(s_hf);
        size_t s_nhl = g_asm.CmpByteAbsRel32(&g_st.has_locked_target, 1, 0x85); // jne check_vault2 (untargeted -> NO 0x80!)
        g_asm.Emit("\x81\x7b\x14\x00\x40\x00\x00", 7);                        // cmp dword [ebx+0x14],0x4000
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_c = g_asm.pos; g_asm.Dd(0);  // je done_pl
        g_asm.Emit("\xc7\x43\x14\x80\x00\x00\x00", 7);                        // mov dword [ebx+0x14],0x80
        g_asm.Emit("\xb8\x80\x00\x00\x00", 5);                                // mov eax, 0x80 (sync live eax -> +0xBB3A70!)
        g_asm.Emit("\x81\x7b\x18\x00\x00\x00\x80", 7);                        // cmp dword [ebx+0x18],0x80000000 (sentinel?)
        size_t s_m2s = g_asm.EmitJccShort(0x74);                              // je skip_m2
        g_asm.Emit("\x81\x7b\x18\x00\x40\x00\x00", 7);                        // cmp dword [ebx+0x18],0x4000
        size_t s_m24 = g_asm.EmitJccShort(0x74);                              // je skip_m2
        g_asm.Emit("\xc7\x43\x18\x80\x00\x00\x00", 7);                        // mov dword [ebx+0x18],0x80 (Call 2 _to_swing!)
        g_asm.PatchRel8(s_m2s);
        g_asm.PatchRel8(s_m24);
        g_asm.Db(0xE9); size_t s_f_done = g_asm.pos; g_asm.Dd(0);             // jmp done_pl
        // v4.94 Pass 1: Single-owner Force-Foot (RankParkourTargetHelper owns [ebx+0x14]!).
        // NEVER stomp 0x40/0x80 grab fallbacks, 0x40000 sloped roofs, 0x1000 beams, or 0x200000 poles into 0x01!
        // ONLY when [ebx+0x14]==0x01 (foot landing chosen by solver), sync Call 2 [ebx+0x18]=0x01 (skipping 0x80000000/0x4000).
        g_asm.PatchRel32(s_fs);
        g_asm.Emit("\x83\x7b\x14\x01", 4);                                    // cmp dword [ebx+0x14], 0x01
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_fs_not01 = g_asm.pos; g_asm.Dd(0); // jne check_vault2 (preserve 0x40/0x80/0x40000/0x1000/0x200000!)
        g_asm.Emit("\x81\x7b\x18\x00\x00\x00\x80", 7);                        // cmp dword [ebx+0x18],0x80000000 (sentinel?)
        size_t s_fs2s = g_asm.EmitJccShort(0x74);                             // je skip_fsm2
        g_asm.Emit("\x81\x7b\x18\x00\x40\x00\x00", 7);                        // cmp dword [ebx+0x18],0x4000
        size_t s_fs24 = g_asm.EmitJccShort(0x74);                             // je skip_fsm2
        g_asm.Emit("\xc7\x43\x18\x01\x00\x00\x00", 7);                        // mov dword [ebx+0x18],0x01 (Call 2 jump_to_foot!)
        g_asm.PatchRel8(s_fs2s);
        g_asm.PatchRel8(s_fs24);
        g_asm.Db(0xE9); size_t s_fs_done = g_asm.pos; g_asm.Dd(0);            // jmp done_pl
        // CT #04 vault_2 (v4.56/v4.75):
        //   - Strictly non-air OR Bar-Swing detach (swing_vault_latch != 0) + valid target -> 0x02 (+ eax=0x02)
        // v5.08 (Pure Design 2 Everywhere): Ground/roof-lip vaults enter HumanVault directly via SetState(7) (#177/#132/+0x15DA9BD)
        // and air-contact vaults enter directly at +0x06D3CB0 — NEVER rewrite [ebx+0x14]=0x02 (ZERO Design-1 VAULT_ENTRY_ARC)!
        // Strip bit 0x02 from ALL non-hiding-spot targets (preserve EnterExitToHandPassOver when on_hide_f == 1).
        g_asm.PatchRel32(s_fh);
        g_asm.PatchRel32(s_df);
        g_asm.PatchRel32(s_nhl);
        g_asm.PatchRel32(s_fs_not01);
        g_asm.Emit("\xf6\x43\x14\x02", 4);                                    // test byte ptr [ebx+0x14], 0x02
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_bv_n02 = g_asm.pos; g_asm.Dd(0); // jz done_pl (Rel32 safe!)
        size_t s_bv_hide = g_asm.CmpByteAbsRel32(&g_st.on_hide_f, 1, 0x84);   // je done_pl (preserve hiding-spot exit!)
        g_asm.Emit("\x83\x63\x14\xfd", 4);                                    // and dword ptr [ebx+0x14], -3 (strip bit 0x02)
        g_asm.Emit("\x83\x7b\x14\x00", 4);                                    // cmp dword ptr [ebx+0x14], 0
        size_t s_bv_k1 = g_asm.EmitJccShort(0x75);                            // jne keep_m1
        g_asm.Emit("\xc7\x43\x14\x01\x00\x00\x00", 7);                        // mov dword ptr [ebx+0x14], 0x01
        g_asm.PatchRel8(s_bv_k1);
        g_asm.Emit("\x8b\x43\x14", 3);                                        // mov eax, dword ptr [ebx+0x14] (sync live eax!)
        g_asm.Emit("\xf6\x43\x18\x02", 4);                                    // test byte ptr [ebx+0x18], 0x02 (0x80000000 skipped!)
        size_t s_bv_m2 = g_asm.EmitJccShort(0x74);                            // jz done_pl
        g_asm.Emit("\x83\x63\x18\xfd", 4);                                    // and dword ptr [ebx+0x18], -3
        g_asm.Emit("\x83\x7b\x18\x00", 4);                                    // cmp dword ptr [ebx+0x18], 0
        size_t s_bv_k2 = g_asm.EmitJccShort(0x75);                            // jne done_pl
        g_asm.Emit("\xc7\x43\x18\x01\x00\x00\x00", 7);                        // mov dword ptr [ebx+0x18], 0x01

        // done_pl: CT #07 lines 247-249 shared latch -> set dive_beam_f=1 whenever player [ebx+0x14]==0x80!
        g_asm.PatchRel32(s_c);
        g_asm.PatchRel32(s_f_done);
        g_asm.PatchRel32(s_fs_done);
        g_asm.PatchRel32(s_bv_n02);
        g_asm.PatchRel32(s_bv_hide);
        g_asm.PatchRel8(s_bv_m2);
        g_asm.PatchRel8(s_bv_k2);
        g_asm.Emit("\x81\x7b\x14\x80\x00\x00\x00", 7);                        // cmp dword [ebx+0x14],0x80
        size_t s_ndb = g_asm.EmitJccShort(0x75);                              // jne skip_db_latch
        g_asm.MovBytePtrAbs(&g_st.dive_beam_f, 1);
        // v5.60 ([A-08]): Sync [ebx+0x18]=0x80 when Call-2 mask is valid (!=0x80000000 && !=0x4000) so natural LT/RT
        // Dive-to-Swing/Hang selects 0x0121A149/0x0121A151 cleanly in BOTH Call 1 and Call 2!
        g_asm.Emit("\x81\x7b\x18\x00\x00\x00\x80", 7);                        // cmp dword [ebx+0x18], 0x80000000
        size_t s_db_m2s = g_asm.EmitJccShort(0x74);                           // je skip_db_m2
        g_asm.Emit("\x81\x7b\x18\x00\x40\x00\x00", 7);                        // cmp dword [ebx+0x18], 0x4000
        size_t s_db_m2h = g_asm.EmitJccShort(0x74);                           // je skip_db_m2
        g_asm.Emit("\xc7\x43\x18\x80\x00\x00\x00", 7);                        // mov dword [ebx+0x18], 0x80
        g_asm.PatchRel8(s_db_m2s);
        g_asm.PatchRel8(s_db_m2h);
        g_asm.PatchRel8(s_ndb);
        // v5.58/v5.59: Contextual Stride (0) vs Two-Foot (1) Jump Takeoff Selector (player-only, 0 new hooks!)
        // Preserves Wall/Vault/Swing (esi > 1), live eax = [ebx+0x14], ecx, edx, and XMM0..XMM7!
        g_asm.Emit("\x83\xfe\x01", 3);                                        // cmp esi, 1
        g_asm.Db(0x0F); g_asm.Db(0x87); size_t s_tk_skip = g_asm.pos; g_asm.Dd(0); // ja skip_takeoff_sel (rel32 safe!)
        g_asm.Db(0x50);                                                       // push eax
        g_asm.Db(0x51);                                                       // push ecx
        g_asm.Db(0x52);                                                       // push edx
        g_asm.SaveAllXmm();
        g_asm.Emit("\xff\x73\x08", 3);                                        // push dword ptr [ebx+0x08] (arg4: target_obj)
        g_asm.Db(0x55);                                                       // push ebp (arg3: frame_ebp)
        g_asm.Emit("\xff\x73\x14", 3);                                        // push dword ptr [ebx+0x14] (arg2: target_type)
        g_asm.Db(0x56);                                                       // push esi (arg1: cur_kind)
        g_asm.Call(reinterpret_cast<uintptr_t>(&SelectJumpTakeoffKindHelper));
        g_asm.Emit("\x83\xc4\x10", 3);                                        // add esp, 16
        g_asm.Emit("\x8b\xf0", 2);                                            // mov esi, eax
        g_asm.RestoreAllXmm();
        g_asm.Db(0x5A);                                                       // pop edx
        g_asm.Db(0x59);                                                       // pop ecx
        g_asm.Db(0x58);                                                       // pop eax
        g_asm.PatchRel32(s_tk_skip);
        g_asm.Db(0x9D);
        g_asm.Emit("\x8b\xd0\x8b\x43\x08", 5);                                // mov edx,eax ; mov eax,[ebx+8]
        g_asm.Jmp(g_base + 0xBBCD3E + 5);
        g_asm.PatchRel32(jz_np1);
        g_asm.PatchRel32(jne_np2);
        g_asm.Db(0x59);  // pop ecx
        g_asm.Db(0x9D);
        g_asm.Emit("\x8b\xd0\x8b\x43\x08", 5);                                // mov edx,eax ; mov eax,[ebx+8]
        g_asm.Jmp(g_base + 0xBBCD3E + 5);
        WriteHookOrRecord(0xBBCD3E, 5, stub);
    }

    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_fs = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x74);
        size_t s_v  = g_asm.CmpByteAbs(&g_st.vault_enable, 1, 0x75);
        size_t s_f  = g_asm.CmpByteAbs(&g_st.on_hang_free_f, 0, 0x75);
        g_asm.PatchRel8(s_fs);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x06899DC);
        g_asm.PatchRel8(s_v);
        g_asm.PatchRel8(s_f);
        g_asm.Db(0x9D);
        g_asm.Emit("\x84\xc0", 2);
        g_asm.Jcc(0x85, g_base + 0x06899DC);
        g_asm.Jmp(g_base + 0x06893E4 + 8);
        WriteHookOrRecord(0x06893E4, 8, stub);
    }

    {   // v5.36 ([A-25]): Direct Wall-Hang -> HumanVault Mantle-Up @ +0x16FF12B (7B: 84 c0 74 0a 8b 42 44)
        // When vault_enable==1 && on_hang_free_f==0, tries TryDirectWallHangVaultHelper(esi, edi, eax):
        //   1 -> jmp +0x16FF6D0 (entered HumanVault State 7 cleanly with upward Phase-0 #149 mantle over lip!)
        //   0 -> fallback to native CanVaultFromHang (+0x16FF139) / DoPullUp!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_v = g_asm.CmpByteAbsRel32(&g_st.vault_enable, 1, 0x85);
        size_t s_f = g_asm.CmpByteAbsRel32(&g_st.on_hang_free_f, 0, 0x85);
        g_asm.Db(0x50);  // push eax (al = CanPullUp result)
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x50);  // push eax (arg2: can_pullup)
        g_asm.Db(0x57);  // push edi (arg1: IHumanHang*)
        g_asm.Db(0x56);  // push esi (arg0: AssassinTaskHang*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&TryDirectWallHangVaultHelper));
        g_asm.Emit("\x83\xc4\x0c", 3);  // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);      // test eax, eax
        g_asm.Db(0x5A);  // pop edx (preserves ZF)
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        g_asm.Db(0x58);  // pop eax (preserves ZF)
        size_t s_not_direct = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x16FF6D0u); // Direct HumanVault mantle entered -> clean exit!
        g_asm.PatchRel8(s_not_direct);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x16FF139u); // Fallback to native CanVaultFromHang
        g_asm.PatchRel32(s_v);
        g_asm.PatchRel32(s_f);
        g_asm.Db(0x9D);
        g_asm.Emit("\x84\xc0", 2);
        size_t s_je = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x42\x44", 3);
        g_asm.Jmp(g_base + 0x16FF12B + 7);
        g_asm.PatchRel8(s_je);
        g_asm.Jmp(g_base + 0x16FF139);
        WriteHookOrRecord(0x16FF12B, 7, stub);
    }

    {   // v5.05/v5.08 (Pure Design 2): Unified HumanVault Phase-1 per-frame finish & exit router @ +0x068392A (6B: 8d 8e b0 08 00 00)
        // Runs EVERY frame of HumanVault Phase 1 for wide walls, thin rails, Double-Kong, AND roof lips:
        //   0 = continue vanilla (lea ecx, [esi+0x8b0]; jmp +0x0683930)
        //   1 = Stage-3 glide active / wait jump-intercept -> jmp +0x0683960 (180 hang + Action-8 intercept still live!)
        //   2 = finished onto feet / floor behind rail -> jmp +0x0683954 (#168 -> +0x0672480 HumanGround walk/run!)
        //   3 = finished clearing high roof lip -> jmp +0x0683980 (#167 -> +0x0681610 Natural Gravity Fall!)
        uintptr_t stub = g_asm.Cur();
        size_t s_run1 = g_asm.CmpByteAbs(&g_st.on_vault_f, 0, 0x75);
        size_t s_run2 = g_asm.CmpByteAbs(&g_st.vault_wide_finish_phase, 0, 0x75);
        size_t s_no_wf = g_asm.CmpByteAbsRel32(&g_st.vault_over_started_f, 0, 0x84);
        g_asm.PatchRel8(s_run1);
        g_asm.PatchRel8(s_run2);
        g_asm.Db(0x9C);  // pushfd
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanVault*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&TickVaultWideFeetPerFrameHelper));
        g_asm.Emit("\x83\xc4\x04", 3);  // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x83\xf8\x01", 3);  // cmp eax, 1
        size_t s_not1 = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0683960u);  // 1 = Stage-3 active / defer mount
        g_asm.PatchRel8(s_not1);
        g_asm.Emit("\x83\xf8\x02", 3);  // cmp eax, 2
        size_t s_not2 = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0683954u);  // 2 = Clean Ground Exit -> #168 -> +0x0672480 HumanGround!
        g_asm.PatchRel8(s_not2);
        g_asm.Emit("\x83\xf8\x03", 3);  // cmp eax, 3
        size_t s_not3 = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0683980u);  // 3 = Natural Gravity Fall -> #167 -> +0x0681610!
        g_asm.PatchRel8(s_not3);
        g_asm.Db(0x9D);  // popfd
        g_asm.PatchRel32(s_no_wf);
        g_asm.Emit("\x8d\x8e\xb0\x08\x00\x00", 6);  // original lea ecx, [esi + 0x8b0]
        g_asm.Jmp(g_base + 0x068392Au + 6u);
        WriteHookOrRecord(0x068392A, 6, stub);
    }

    {   // v4.52b: Mid-Air Collide-Grab Gate (#17 @ +0x06D113F, player-guarded via [ebp-0x3C]==pEntity):
        //   1) disable_ledge_grab_enable==1 (X Freeform / Roam double-tap drop) ALWAYS blocks catch -> +0x06D23BA.
        //   2) forced_ledge_grab_enable==1 ALWAYS catches -> +0x06D1145.
        //   3) dive_beam_f==1 (active prescriptive 0x80 dive) skips breakfall catch -> native arrival (+0x06D4A04).
        //   4) wall_collision_catch_enable==1 ((LT|RT)+B Force-Grab, Roam B alone, A->B flip, or A-tap wall-entry)
        //      is checked BEFORE bind_capture[PAD_B] so mid-air B (esi[0x1B]=1 for Hookblade/Zipline) NEVER bypasses
        //      wall-collision catch (+0x06D1145 -> call +0x06B47A0 after 0.20s takeoff grace)!
        //   5) v4.94 Pass 1: Otherwise fall through cleanly to vanilla [ebp-0x11] wall/ledge collide-grab!
        //      (block_passive_breakfall_f stays strictly on +0x06D08DF/+0x06D0908 to block breakfall/Hookblade flailing,
        //       NEVER blinding physical wall/ledge catches under LT/RT — disable_ledge_grab_enable is the single deny owner!)
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd (preserve ZF from cmp byte [ebp-0x11], 0)
        g_asm.Db(0x51);  // push ecx
        g_asm.Emit("\x8b\x4d\xc4", 3);                            // mov ecx, [ebp - 0x3C] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity); // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x59);  // pop ecx (preserves flags from cmp)
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jnz_orig = g_asm.pos; g_asm.Dd(0);  // jne orig (NPC)
        size_t s_dg = g_asm.CmpByteAbs(&g_st.disable_ledge_grab_enable, 1, 0x75);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06D23BA);
        g_asm.PatchRel8(s_dg);
        size_t s_fg = g_asm.CmpByteAbs(&g_st.forced_ledge_grab_enable, 1, 0x75);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\xc6\x45\xc8\x01", 4);                // v4.79: mov byte ptr [ebp - 0x38], 1 (full 0.50m/0.70m +0x06B47A0 catch reach!)
        g_asm.Jmp(g_base + 0x06D113F + 6);
        g_asm.PatchRel8(s_fg);
        // CT #17 parity + v5.39/v5.50: active 0x80 dive, active vault arc (Mode-1 Dive or Mode-2 Carry: arc_is_vault_f!=0),
        // or armed air-contact RB vault (v4_air_vault_timing_ticks>0) skips mid-air NSO/collide hijack (+0x06D1465)
        // so chimneys (0x40000) & rails reach #177 (+0x06D3CB0) -> HumanVault instead of HumanNSO perch!
        size_t s_db = g_asm.CmpByteAbs(&g_st.dive_beam_f, 1, 0x74);
        size_t s_av = g_asm.CmpByteAbs(&g_st.arc_is_vault_f, 0, 0x75);
        size_t s_vt = g_asm.CmpByteAbs(&g_st.v4_air_vault_timing_ticks, 0, 0x74);
        g_asm.PatchRel8(s_db);
        g_asm.PatchRel8(s_av);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06D23BA);
        g_asm.PatchRel8(s_vt);
        // Non-dive mid-air Force-Grab ((LT|RT)+B or Roam B alone) / A->B flip / A-tap wall-entry (dive_beam_f==0 guaranteed!):
        size_t s_wc = g_asm.CmpByteAbs(&g_st.wall_collision_catch_enable, 1, 0x75);
        g_asm.Db(0x9D);  // popfd (restores ZF from cmp byte [ebp-0x11], 0)
        size_t s_wc_v = g_asm.EmitJccShort(0x75);         // vanilla [ebp-0x11] != 0 -> wc_catch
        g_asm.Db(0x50);                                   // push eax
        g_asm.Db(0x51);                                   // push ecx
        g_asm.Db(0x52);                                   // push edx
        g_asm.Emit("\x8d\x8e\x50\x01\x00\x00", 6);        // lea ecx, [esi + 0x150] (0.20s takeoff grace timer)
        g_asm.Call(g_base + 0x00EF80);                    // __thiscall timer_elapsed() -> al != 0 after 0.20s
        g_asm.Emit("\x84\xc0", 2);                        // test al, al
        g_asm.Db(0x5A);                                   // pop edx
        g_asm.Db(0x59);                                   // pop ecx
        g_asm.Db(0x58);                                   // pop eax (pop preserves ZF)
        g_asm.Jcc(0x84, g_base + 0x06D23BA);              // still within 0.20s takeoff grace -> skip
        g_asm.PatchRel8(s_wc_v);                          // wc_catch:
        g_asm.Emit("\xc6\x45\xc8\x01", 4);                // v4.79: mov byte ptr [ebp - 0x38], 1 (full 0.50m/0.70m +0x06B47A0 reach without Hookblade!)
        g_asm.Emit("\xc6\x85\xdc\xfe\xff\xff\x01", 7);    // v5.21: mov byte ptr [ebp - 0x124], 1 (unlocks +0x06B4C50 hand-bone two-hand catch!)
        g_asm.Jmp(g_base + 0x06D113F + 6);                // >= 0.20s -> +0x06D1145 -> call +0x06B47A0
        g_asm.PatchRel8(s_wc);
        g_asm.PatchRel32(jnz_orig);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x84, g_base + 0x06D23BA);
        g_asm.Jmp(g_base + 0x06D113F + 6);
        WriteHookOrRecord(0x06D113F, 6, stub);
    }

    {   // v4.21/v4.46/v4.78: Player-guarded +0x06D08DF — breakfall/Hookblade (0x4C237C80 / 0x1F0C22C2) ONLY plays
        // when B ALONE is held (!LT && !RT -> block_passive_breakfall_f==0 && bind_capture[PAD_B]==1)!
        // Active 0x80 dives (dive_beam_f==1) AND all LT/RT Parkour/Flip/Vault states (block_passive_breakfall_f==1,
        // including LT+B / RT+B Force Dive-Grab & post-vault grab) jump straight to +0x06D0D96!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x51);                                           // push ecx
        g_asm.Emit("\x8b\x4d\xc4", 3);                            // mov ecx, [ebp - 0x3C] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity); // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x59);                                           // pop ecx (preserves flags)
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jnz_np = g_asm.pos; g_asm.Dd(0);  // jne orig (NPC)
        size_t s_ss = g_asm.CmpByteAbs(&g_st.self_swing_enable, 1, 0x74);
        size_t s_dg = g_asm.CmpByteAbs(&g_st.disable_ledge_grab_enable, 1, 0x74);
        size_t s_bp = g_asm.CmpByteAbs(&g_st.block_passive_breakfall_f, 1, 0x74);  // v4.78: ALL LT/RT (incl. LT+B / RT+B Force-Grab) -> skip breakfall!
        size_t s_db = g_asm.CmpByteAbs(&g_st.dive_beam_f, 1, 0x75);                // dive_beam_f==1 -> skip breakfall!
        g_asm.PatchRel8(s_ss);
        g_asm.PatchRel8(s_dg);
        g_asm.PatchRel8(s_bp);
        g_asm.Jmp(g_base + 0x06D0D96);
        g_asm.PatchRel8(s_db);
        size_t s_fg = g_asm.CmpByteAbs(&g_st.forced_ledge_grab_enable, 1, 0x75);
        g_asm.Jmp(g_base + 0x06D08F2);
        g_asm.PatchRel8(s_fg);
        size_t s_ve = g_asm.CmpByteAbs(&g_st.vault_enable, 1, 0x74);
        size_t s_nb = g_asm.CmpByteAbs(&g_st.bind_capture[PAD_B], 1, 0x75);
        size_t s_dr = g_asm.CmpByteAbs(&g_st.b_drop_hold_f, 1, 0x75);
        g_asm.Jmp(g_base + 0x06D0D96);
        g_asm.PatchRel8(s_dr);
        g_asm.Jmp(g_base + 0x06D08F2);
        g_asm.PatchRel8(s_ve);
        g_asm.PatchRel8(s_nb);
        g_asm.PatchRel32(jnz_np);
        g_asm.Emit("\xf6\x86\xd0\x01\x00\x00\x40", 7);
        g_asm.Jmp(g_base + 0x06D08DF + 7);
        WriteHookOrRecord(0x06D08DF, 7, stub);
    }

    {   // 144) v4.46/v4.78: Hookblade-Equipped Breakfall & Zipline Reach Preserver @ +0x06D0908 (7B: 88 45 c8 c6 45 d8 00)
        //      Vanilla +0x06D090B unconditionally wipes [ebp-0x28]=0 on standard jump takeoffs, downgrading Ezio to
        //      hands-only 0x1F0C22C2/0xCD6F5E10 (which CANNOT latch ziplines!). Strictly when B ALONE is held
        //      (!LT && !RT -> block_passive_breakfall_f==0 && bind_capture[PAD_B]==1) AND ACR's inventory check [ebp-0x20]
        //      reports Hookblade equipped, keep [ebp-0x28]=1 -> Hookblade reach 0x4C237C80 + Zipline latch!
        //      Whenever LT/RT is held (incl. LT+B / RT+B Force Dive-Grab) or Hookblade is unequipped, stays hands-only!
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x88\x45\xc8", 3);                            // mov byte ptr [ebp - 0x38], al (preserve al!)
        g_asm.Db(0x51);                                           // push ecx
        g_asm.Emit("\x8b\x4d\xc4", 3);                            // mov ecx, [ebp - 0x3C] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity); // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x59);                                           // pop ecx (preserves ZF; eax/al untouched!)
        size_t s_np = g_asm.EmitJccShort(0x75);                   // jne orig_zero (NPC)
        size_t s_bp = g_asm.CmpByteAbs(&g_st.block_passive_breakfall_f, 1, 0x74); // je orig_zero (LT/RT -> NEVER Hookblade!)
        size_t s_b  = g_asm.CmpByteAbs(&g_st.bind_capture[PAD_B], 1, 0x75);       // jne orig_zero (strictly B alone!)
        g_asm.Emit("\x80\x7d\xe0\x00", 4);                        // cmp byte ptr [ebp - 0x20], 0 (Hookblade 0x11 equipped?)
        size_t s_nhb = g_asm.EmitJccShort(0x74);                  // je orig_zero (unequipped -> hands-only!)
        g_asm.Emit("\xc6\x45\xd8\x01", 4);                        // mov byte ptr [ebp - 0x28], 1 (Hookblade 0x4C237C80 + Zipline!)
        g_asm.Jmp(g_base + 0x06D0908 + 7);
        g_asm.PatchRel8(s_np);
        g_asm.PatchRel8(s_bp);
        g_asm.PatchRel8(s_b);
        g_asm.PatchRel8(s_nhb);
        g_asm.Emit("\xc6\x45\xd8\x00", 4);                        // mov byte ptr [ebp - 0x28], 0 (original hands-only)
        g_asm.Jmp(g_base + 0x06D0908 + 7);
        WriteHookOrRecord(0x06D0908, 7, stub);
    }

    {
        uintptr_t stub = g_asm.Cur();
        size_t s_fg = g_asm.CmpByteAbs(&g_st.forced_ledge_grab_enable, 1, 0x74);
        size_t s_dg = g_asm.CmpByteAbs(&g_st.disable_ledge_grab_enable, 1, 0x75);
        g_asm.Jmp(g_base + 0x06D0677);
        g_asm.PatchRel8(s_fg);
        g_asm.PatchRel8(s_dg);
        g_asm.Emit("\xf6\x86\xd0\x01\x00\x00\x80", 7);
        g_asm.Jmp(g_base + 0x06D066E + 7);
        WriteHookOrRecord(0x06D066E, 7, stub);
    }

    {   // v3.163: fixed +0x0007730 Coords Modifier (player entity ONLY; never shifts NPCs/world objects)
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x52);  // push edx
        g_asm.Db(0x8B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // mov edx, [g_st.pEntity]
        g_asm.Emit("\x85\xd2", 2);                                 // test edx, edx
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_other = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x83\xc2\x10\x39\xd0", 5);                     // add edx, 0x10; cmp eax, edx
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jne_other = g_asm.pos; g_asm.Dd(0);
        // Player entity (eax == pEntity + 0x10):
        g_asm.Db(0x5A);  // pop edx
        g_asm.Emit("\x0f\x28\x50\x10", 4);                         // movaps xmm2, [eax+0x10]
        g_asm.Emit("\x0f\x11\x15", 3); g_asm.Ptr(&g_st.player_rotation);
        g_asm.Emit("\x0f\x28\x50\x30", 4);                         // movaps xmm2, [eax+0x30]
        g_asm.Emit("\x0f\x11\x15", 3); g_asm.Ptr(&g_st.player_coords);
        size_t s_cm32 = g_asm.CmpByteAbsRel32(&g_st.coords_mod_f, 1, 0x85);  // jne rel32 -> no_shift
        g_asm.Db(0x60);  // pushad (pushfd already pushed)
        g_asm.SaveAllXmm();
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x68); g_asm.Ptr(&g_st.last_xmm2_out);
        g_asm.Call(reinterpret_cast<uintptr_t>(&ApplyVaultCoordsHelper));
        g_asm.Emit("\x83\xc4\x08", 3);
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x0f\x10\x15", 3); g_asm.Ptr(&g_st.last_xmm2_out);
        g_asm.Emit("\x8b\x43\x08", 3);
        g_asm.Jmp(g_base + 0x0007730 + 7);

        g_asm.PatchRel32(s_cm32);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x0f\x28\x50\x30\x8b\x43\x08", 7);
        g_asm.Jmp(g_base + 0x0007730 + 7);

        g_asm.PatchRel32(jz_other);
        g_asm.PatchRel32(jne_other);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x0f\x28\x50\x30\x8b\x43\x08", 7);
        g_asm.Jmp(g_base + 0x0007730 + 7);
        WriteHookOrRecord(0x0007730, 7, stub);
    }

        {   // v3.142 force swing H1 +0x16FF32B (CT Swing dynamic1): diag swing flag + side angle (v4.18: gated on swing_diag_ticks != 0!)
        uintptr_t stub = g_asm.Cur();
        size_t j1 = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x75);
        size_t j2 = g_asm.CmpByteAbs(&g_st.swing_self_flip_f, 1, 0x74);
        size_t j3 = g_asm.CmpByteAbs(&g_st.swing_diag_ticks, 0, 0x74);
        g_asm.MovBytePtrAbs(&g_st.swing_diag_f, 1);
        g_asm.Emit("\x8b\x0d", 2); g_asm.Ptr(&g_st.swing_side_rad);    // mov ecx,[swing_side_rad]
        g_asm.Emit("\x89\x0d", 2); g_asm.Ptr(&g_st.swing_angle_rad);   // mov [swing_angle_rad],ecx
        g_asm.PatchRel8(j1); g_asm.PatchRel8(j2); g_asm.PatchRel8(j3);
        g_asm.Emit("\x8b\x4e\x10\x8d\x95\x40\xff\xff\xff", 9);          // original
        g_asm.Jmp(g_base + 0x16FF32B + 9);
        WriteHookOrRecord(0x16FF32B, 9, stub);
    }
    {   // H2 +0x16FF648 (CT dynamic3): v5.63/v5.76/v6.17 Target-Only Bar-Swing Gate + Pass 96F Stay-on-Bar Matrix Restore!
        // Bypass untargeted release skip ONLY when (allow_open_hang_eject_f == 1 OR swing_b_vault_f == 1) with
        // force_swing_f && swing_allow_release_f. Any path jumping to +0x16FF6A6 (stay on bar) immediately restores
        // the saved un-twisted Entity WorldMatrix so Ezio NEVER half-rotates on a hang point!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);   // pushfd
        size_t j_hf = g_asm.CmpByteAbs(&g_st.swing_b_vault_f, 1, 0x74);
        size_t j_open = g_asm.CmpByteAbs(&g_st.allow_open_hang_eject_f, 1, 0x75);
        g_asm.PatchRel8(j_hf);
        size_t j_fg1 = g_asm.CmpByteAbs(&g_st.forced_hang_enable, 1, 0x74);
        size_t j_fg2 = g_asm.CmpByteAbs(&g_st.dive_beam_enable, 1, 0x74);
        size_t j_fg3 = g_asm.CmpByteAbs(&g_st.dive_beam_far_enable, 1, 0x74);
        size_t j1 = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x75);
        size_t j2 = g_asm.CmpByteAbs(&g_st.swing_allow_release_f, 1, 0x75);
        g_asm.Db(0x9D);   // popfd
        g_asm.Emit("\x8b\x4d\xe8", 3);                                   // mov ecx,[ebp-18h]
        g_asm.Jmp(g_base + 0x16FF648 + 5);
        g_asm.PatchRel8(j_open);
        g_asm.PatchRel8(j_fg1);
        g_asm.PatchRel8(j_fg2);
        g_asm.PatchRel8(j_fg3);
        g_asm.PatchRel8(j1);
        g_asm.PatchRel8(j2);
        g_asm.Db(0x9D);   // popfd (flags of the original test al,al)
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t j_stay = g_asm.pos; g_asm.Dd(0);  // original je -> stay_on_bar restore!
        g_asm.Emit("\x8b\x4d\xe8", 3);
        g_asm.Jmp(g_base + 0x16FF648 + 5);
        g_asm.PatchRel32(j_stay);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&RestoreSwingTempEntityMatrix), 0xFF);
        g_asm.Jmp(g_base + 0x16FF6A6);
        WriteHookOrRecord(0x16FF648, 5, stub);
    }
    {   // 143) v4.40/v5.15/v5.63/v5.76/v6.17 H2b +0x16FF634 (6B: 80 7e 09 00 75 6c -> cmp byte [esi+9],0; jne +0x16FF6A6):
        //      - Any path jumping to +0x16FF6A6 (stay on bar) calls RestoreSwingTempEntityMatrix() BEFORE dtor so
        //        Entity's live WorldMatrix returns to its exact un-twisted hang orientation before rendering!
        //      - Player + (allow_open_hang_eject_f == 1 OR swing_b_vault_f == 1 [Horse Flip Action 0x15!]) with
        //        force_swing_f && swing_allow_release_f: bypass [esi+9]!=0 -> +0x16FF63A release / Horse Flip!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);   // pushfd
        g_asm.Db(0x50);   // push eax
        g_asm.Emit("\x8b\x46\x10", 3);                                    // mov eax, [esi + 0x10] (Human*)
        g_asm.Emit("\x85\xc0", 2);                                        // test eax, eax
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t j_null = g_asm.pos; g_asm.Dd(0);  // je orig_pop
        g_asm.Emit("\x8b\x40\x0c", 3);                                    // mov eax, [eax + 0x0C] (Entity*)
        g_asm.Emit("\x3b\x05", 2); g_asm.Ptr(&g_st.pEntity);              // cmp eax, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t j_npc = g_asm.pos; g_asm.Dd(0);   // jne orig_pop
        size_t j_van = g_asm.CmpByteAbs(&g_st.v4_vanilla_target_f, 0, 0x75);
        size_t j_hf = g_asm.CmpByteAbs(&g_st.swing_b_vault_f, 1, 0x74);
        size_t j_no_open = g_asm.CmpByteAbs(&g_st.allow_open_hang_eject_f, 1, 0x75);
        g_asm.PatchRel8(j_hf);
        size_t j_fg1 = g_asm.CmpByteAbs(&g_st.forced_hang_enable, 1, 0x74);
        size_t j_fg2 = g_asm.CmpByteAbs(&g_st.dive_beam_enable, 1, 0x74);
        size_t j_fg3 = g_asm.CmpByteAbs(&g_st.dive_beam_far_enable, 1, 0x74);
        size_t j1 = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x75);
        size_t j2 = g_asm.CmpByteAbs(&g_st.swing_allow_release_f, 1, 0x75);
        g_asm.Db(0x58);   // pop eax
        g_asm.Db(0x9D);   // popfd
        g_asm.Jmp(g_base + 0x16FF63Au);                                   // bypass [esi+9]!=0 -> manual open swing release / Horse Flip!
        g_asm.PatchRel8(j_no_open);
        g_asm.PatchRel8(j_fg1);
        g_asm.PatchRel8(j_fg2);
        g_asm.PatchRel8(j_fg3);
        g_asm.Db(0x58);   // pop eax
        g_asm.Db(0x9D);   // popfd
        g_asm.Db(0xE9); size_t j_stay1 = g_asm.pos; g_asm.Dd(0);          // stay on bar -> restore WorldMatrix -> +0x16FF6A6!
        g_asm.PatchRel32(j_null);
        g_asm.PatchRel32(j_npc);
        g_asm.PatchRel8(j_van);
        g_asm.PatchRel8(j1);
        g_asm.PatchRel8(j2);
        g_asm.Db(0x58);   // pop eax
        g_asm.Db(0x9D);   // popfd
        g_asm.Emit("\x80\x7e\x09\x00", 4);                                // original: cmp byte ptr [esi + 9], 0
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t j_stay2 = g_asm.pos; g_asm.Dd(0);  // original jne -> restore WorldMatrix -> +0x16FF6A6!
        g_asm.Jmp(g_base + 0x16FF634u + 6u);
        g_asm.PatchRel32(j_stay1);
        g_asm.PatchRel32(j_stay2);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&RestoreSwingTempEntityMatrix), 0xFF);
        g_asm.Jmp(g_base + 0x16FF6A6u);
        WriteHookOrRecord(0x16FF634u, 6, stub);
    }
    {   // H3 +0x16FF2E9 (CT dynamic4, v3.161/v5.61): >=SwingBackDeg or Y HorseFlip -> self_flip (Action 0x15);
        // v5.61: Respect swing_block_180_f == 1 so normal bar ejects NEVER flip swing_self_flip_f = 1 (which skips H1!).
        // ApplyEnhancedDirectionHelper unconditionally owns <=SwingSideDeg anatomical yaw clamp (dead swing_clamp_f deleted!).
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);   // pushfd
        size_t j1 = g_asm.CmpByteAbsRel32(&g_st.force_swing_f, 1, 0x85);
        g_asm.Db(0x9D);   // popfd
        size_t j_nbv = g_asm.CmpByteAbs(&g_st.swing_b_vault_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.swing_self_flip_f, 1);
        g_asm.Jmp(g_base + 0x16FF2E9 + 6);
        g_asm.PatchRel8(j_nbv);
        g_asm.MovBytePtrAbs(&g_st.swing_self_flip_f, 0);
        size_t j_blk = g_asm.CmpByteAbs(&g_st.swing_block_180_f, 1, 0x75);
        g_asm.Jmp(g_base + 0x16FF2E9 + 6);
        g_asm.PatchRel8(j_blk);
        g_asm.Emit("\xd9\x45\xbc", 3);                                    // fld dword [ebp-44h]  (st0 = angle_rad)
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&g_st.swing_back_rad);       // fld dword [swing_back_rad] (st0=back, st1=angle)
        g_asm.Emit("\xdf\xf1", 2);                                        // fcomip st0,st1 (pops back; st0=angle)
        g_asm.Emit("\xdd\xd8", 2);                                        // fstp st0 (pops angle -> stack balanced!)
        size_t j_nbk = g_asm.EmitJccShort(0x77);                          // ja skip_self_flip (back > angle)
        g_asm.MovBytePtrAbs(&g_st.swing_self_flip_f, 1);
        g_asm.PatchRel8(j_nbk);
        g_asm.Jmp(g_base + 0x16FF2E9 + 6);
        g_asm.PatchRel32(j1);
        g_asm.Db(0x9D);   // popfd
        g_asm.Jcc(0x86, g_base + 0x16FF6BA);                               // original jbe
        g_asm.Jmp(g_base + 0x16FF2E9 + 6);
        WriteHookOrRecord(0x16FF2E9, 6, stub);
    }
    {   // H4 +0x6781A9 (CT dynamic6): self flip jumps ahead (v4.13: blocked when swing_block_180_f == 1 for Horse Flip!
        // v5.24: Havok Wall-Clearance Guard via CheckSafeBar180FlipHelper(esi) before Action 0x15 disables mover collision!
        // If solid wall blocks behind bar, jump cleanly to +0x678274 (return false -> stay safely on bar, zero wall clip!).)
        uintptr_t stub = g_asm.Cur();
        size_t j1 = g_asm.CmpByteAbsRel32(&g_st.force_swing_f, 1, 0x85);
        size_t j2 = g_asm.CmpByteAbsRel32(&g_st.swing_self_flip_f, 1, 0x85);
        size_t j3 = g_asm.CmpByteAbsRel32(&g_st.swing_block_180_f, 1, 0x84);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&CheckSafeBar180FlipHelper), 0x56);  // push esi (HumanHang*)
        size_t j_wall = g_asm.CmpByteAbs(&g_st.swing_180_safe_ok, 1, 0x75);
        g_asm.Jmp(g_base + 0x6781F1);                                     // Safe! Enter Action 0x15
        g_asm.PatchRel8(j_wall);
        g_asm.Jmp(g_base + 0x678274);                                     // Wall behind bar! Stay safely on bar (return false)
        g_asm.PatchRel32(j1); g_asm.PatchRel32(j2); g_asm.PatchRel32(j3);
        g_asm.Emit("\x33\xc9\x8d\x55\xf8", 5);                            // original
        g_asm.Jmp(g_base + 0x6781A9 + 5);
        WriteHookOrRecord(0x6781A9, 5, stub);
    }
    {   // H5 +0x67820F (CT dynamic7): v5.24: ONLY bypass je +0x678274 when force_swing_f == 1 AND swing_180_safe_ok == 1
        // (consumes swing_180_safe_ok -> 0 so Action 0x15 can NEVER force-flip into a building wall!).
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);   // pushfd
        size_t j1 = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x75);
        size_t j2 = g_asm.CmpByteAbs(&g_st.swing_180_safe_ok, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.swing_180_safe_ok, 0);
        g_asm.Db(0x9D);   // popfd
        g_asm.Emit("\x8d\x8e\x54\x0f\x00\x00", 6);                        // lea ecx,[esi+0F54h]
        g_asm.Jmp(g_base + 0x67820F + 8);
        g_asm.PatchRel8(j1);
        g_asm.PatchRel8(j2);
        g_asm.Db(0x9D);   // popfd
        g_asm.Jcc(0x84, g_base + 0x678274);                                // original je
        g_asm.Emit("\x8d\x8e\x54\x0f\x00\x00", 6);
        g_asm.Jmp(g_base + 0x67820F + 8);
        WriteHookOrRecord(0x67820F, 8, stub);
    }

    {   // v3.166 +0x16FE33C (Swing / Opt-In Vault / LT+RT Deep-Drop call +0x7700; zero shift on normal LT/RT matching CT #43)
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);  // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jnz_np = g_asm.pos; g_asm.Dd(0);
        g_asm.MovBytePtrAbs(&g_st.self_swing_f, 0);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 4);
        size_t s_nhf = g_asm.CmpByteAbs(&g_st.on_hang_free_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 1);
        g_asm.PatchRel8(s_nhf);
        size_t s_nv = g_asm.CmpByteAbs(&g_st.on_vault_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 2);
        g_asm.PatchRel8(s_nv);
        size_t s_vf = g_asm.CmpByteAbs(&g_st.vault_landing_far_f, 1, 0x74);
        size_t s_vl = g_asm.CmpByteAbs(&g_st.vault_landing_low_f, 1, 0x74);
        size_t s_df = g_asm.CmpByteAbs(&g_st.dive_beam_far_enable, 1, 0x74);
        size_t s_hf_off = g_asm.CmpByteAbs(&g_st.on_hang_free_f, 1, 0x75);
        size_t s_rm_off = g_asm.CmpByteAbs(&g_st.target_rank_mode, 0, 0x74);
        g_asm.PatchRel8(s_vf);
        g_asm.PatchRel8(s_vl);
        g_asm.PatchRel8(s_df);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 1);
        g_asm.PatchRel8(s_hf_off);
        g_asm.PatchRel8(s_rm_off);
        g_asm.PatchRel32(jnz_np);
        g_asm.Db(0x9D);
        g_asm.Call(g_base + 0x7700);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 0);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 0);
        g_asm.Jmp(g_base + 0x16FE33C + 5);
        WriteHookOrRecord(0x16FE33C, 5, stub);
    }
    {   // v3.147 NSO idle +0x1705401: nso_idle_f (only while the swing context is on)
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8b\x8e\xf4\x00\x00\x00", 6);        // mov ecx,[esi+0xF4]
        g_asm.Db(0x9C);
        size_t n0 = g_asm.CmpByteAbs(&g_st.swing_nso_enable, 1, 0x75);
        g_asm.Emit("\x80\xb9\x30\x20\x00\x00\x00", 7);    // cmp byte [ecx+0x2030],0
        size_t n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x80\xb9\x29\x20\x00\x00\x00", 7);    // cmp byte [ecx+0x2029],0
        size_t n2 = g_asm.EmitJccShort(0x74);
        g_asm.MovBytePtrAbs(&g_st.nso_idle_f, 1);
        g_asm.PatchRel8(n0); g_asm.PatchRel8(n1); g_asm.PatchRel8(n2);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x1705401 + 6);
        WriteHookOrRecord(0x1705401, 6, stub);
    }
    {   // v3.165 NSO idle +0x1705429 (call +0x7700): CT #46 self-swing ONLY (LT/RT jump-query shift moved to non-mutating +0x1706579)
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);  // cmp ecx, [g_st.pEntity]
        size_t s_np = g_asm.EmitJccShort(0x75);
        size_t b0 = g_asm.CmpByteAbs(&g_st.nso_idle_f, 1, 0x75);
        size_t b1 = g_asm.CmpByteAbs(&g_st.swing_nso_enable, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.self_swing_f, 1);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 4);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 1);
        size_t b2 = g_asm.EmitJmpShort();
        g_asm.PatchRel8(b1);
        g_asm.MovBytePtrAbs(&g_st.nso_idle_f, 0);
        g_asm.PatchRel8(b0);
        g_asm.PatchRel8(b2);
        g_asm.PatchRel8(s_np);
        g_asm.Db(0x9D);
        g_asm.Call(g_base + 0x7700);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 0);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 0);
        g_asm.Jmp(g_base + 0x1705429 + 5);
        WriteHookOrRecord(0x1705429, 5, stub);
    }
    {   // v3.147 NSO idle +0x1705D72: nso_idle_f forces al = 1
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x88\x45\xec", 3);                    // mov [ebp-0x14],al
        g_asm.Db(0x9C);
        size_t c0 = g_asm.CmpByteAbs(&g_st.nso_idle_f, 1, 0x75);
        g_asm.Emit("\xb0\x01", 2);                        // mov al,1
        g_asm.Emit("\x88\x45\xec", 3);                    // mov [ebp-0x14],al
        g_asm.MovBytePtrAbs(&g_st.nso_idle_f, 0);
        g_asm.PatchRel8(c0);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x86, g_base + 0x1705D80);              // original jbe
        g_asm.Jmp(g_base + 0x1705D72 + 5);
        WriteHookOrRecord(0x1705D72, 5, stub);
    }
    {   // v3.147 NSO idle +0x1706299: jbe +0x17062CB dropped while the swing context is on
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t d0 = g_asm.CmpByteAbs(&g_st.swing_nso_enable, 1, 0x75);
        g_asm.Db(0x9D);
        g_asm.Emit("\x83\x7d\xd4\x02", 4);                // cmp dword [ebp-0x2c],2
        g_asm.Jmp(g_base + 0x1706299 + 6);
        g_asm.PatchRel8(d0);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x86, g_base + 0x17062CB);              // original jbe
        g_asm.Emit("\x83\x7d\xd4\x02", 4);
        g_asm.Jmp(g_base + 0x1706299 + 6);
        WriteHookOrRecord(0x1706299, 6, stub);
    }
    {   // v3.147 NSO idle self swing gate +0x1706125 (je +0x17061FA)
        uintptr_t stub = g_asm.Cur();
        size_t e0 = g_asm.CmpByteAbs(&g_st.swing_nso_enable, 1, 0x75);
        g_asm.Jmp(g_base + 0x17061FA);
        g_asm.PatchRel8(e0);
        g_asm.Emit("\x84\xc0", 2);                        // test al,al
        g_asm.Jcc(0x84, g_base + 0x17061FA);              // original je
        g_asm.Jmp(g_base + 0x1706125 + 6);
        WriteHookOrRecord(0x1706125, 6, stub);
    }
    {   // v3.147 NSO idle self swing gate +0x1705E67 (je +0x1705F93)
        uintptr_t stub = g_asm.Cur();
        size_t e0 = g_asm.CmpByteAbs(&g_st.swing_nso_enable, 1, 0x75);
        g_asm.Jmp(g_base + 0x1705F93);
        g_asm.PatchRel8(e0);
        g_asm.Emit("\x84\xc0", 2);                        // test al,al
        g_asm.Jcc(0x84, g_base + 0x1705F93);              // original je
        g_asm.Jmp(g_base + 0x1705E67 + 6);
        WriteHookOrRecord(0x1705E67, 6, stub);
    }

    // --- v3.160: 23 verified Force-Hang / Beam-Swing / Horse-Flip / Instant-Swingoff / Enhanced-Direction hooks ---
    {   // 1) #01 relative_input @ +0x133F9E2 (6B: d9 9e 9c 23 00 00)
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\xd9\x15", 2); g_asm.Ptr(&g_st.relative_input_f);
        g_asm.Emit("\xd9\x9e\x9c\x23\x00\x00", 6);
        g_asm.Jmp(g_base + 0x133F9E2 + 6);
        WriteHookOrRecord(0x133F9E2, 6, stub);
    }
    // (v5.61: retired dead #01 get_velocity @ +0x003AC6B / g_st.pVelocity)
    // (v5.67: retired dead #07 dive_beam_far @ +0x15904D4 & forced_hang_2 @ +0x159027F)
    // (v5.61: retired dead #24 hang @ +0x0664EAA / UpdateLedgeSelfFlipHelper / ledge_self_flip_f)
    {   // 8) #24 pole_to_beam @ +0x1548925 (6B: 8b 45 b4 83 f8 04)
        // v4.77: Record converted round swing pole world position ([ebp - 0x120]) via Rel32 guard
        // before rewriting [ebp-0x4c]=1 so RankParkourTargetHelper perches level/low/CAM_UP/Force-Foot
        // poles while still swinging cleanly on overhead poles, B Force-Grab, and CTX_SWING chains!
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8b\x45\xb4", 3);                                     // mov eax, [ebp-0x4c]
        size_t s_ap = g_asm.CmpByteAbsRel32(&g_st.allow_stand_on_poles_f, 1, 0x85);
        size_t s_fh = g_asm.CmpByteAbsRel32(&g_st.forced_hang_enable, 1, 0x84);
        g_asm.Emit("\x83\xf8\x04", 3);                                     // cmp eax, 4
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_n4 = g_asm.pos; g_asm.Dd(0);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&RecordConvertedPoleHelper), 0x55);  // push ebp
        g_asm.Emit("\xb8\x01\x00\x00\x00\x89\x45\xb4", 8);                 // mov eax, 1; mov [ebp-0x4c], eax
        g_asm.PatchRel32(s_ap);
        g_asm.PatchRel32(s_fh);
        g_asm.PatchRel32(s_n4);
        g_asm.Emit("\x83\xf8\x04", 3);                                     // cmp eax, 4
        g_asm.Jmp(g_base + 0x1548925 + 6);
        WriteHookOrRecord(0x1548925, 6, stub);
    }
    {   // 9) #24 release_beam @ +0x0664141 (9B: 75 eb 83 be b0 0b 00 00 03)
        // v5.61: Hooks #11/#12 already guard body clearance on overhanging beams/awnings where [esi+0xBAC] != 3;
        // once force_swing_f == 1 && swing_allow_release_f == 1, allow release for ALL bar ejects (not just HorseFlip)!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_van = g_asm.CmpByteAbsRel32(&g_st.force_swing_f, 1, 0x85);
        g_asm.Db(0x9D);
        size_t s_rel = g_asm.CmpByteAbs(&g_st.swing_allow_release_f, 1, 0x74);
        g_asm.Jmp(g_base + 0x066412E);
        g_asm.PatchRel8(s_rel);
        g_asm.Jmp(g_base + 0x066414C);
        g_asm.PatchRel32(s_van);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x85, g_base + 0x066412E);
        g_asm.Emit("\x83\xbe\xb0\x0b\x00\x00\x03", 7);
        g_asm.Jmp(g_base + 0x0664141 + 9);
        WriteHookOrRecord(0x0664141, 9, stub);
    }
    {   // 10) #24 pull_up @ +0x0689431 (6B: 0f 84 a5 05 00 00)
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_ap = g_asm.CmpByteAbs(&g_st.allow_stand_on_poles_f, 1, 0x75);
        size_t s_fs = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x74);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x068945D);
        g_asm.PatchRel8(s_ap);
        g_asm.PatchRel8(s_fs);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x84, g_base + 0x06899DC);
        g_asm.Jmp(g_base + 0x0689431 + 6);
        WriteHookOrRecord(0x0689431, 6, stub);
    }
    {   // 11) #24 swing_idle @ +0x0663CC5 (6B: 0f 85 28 01 00 00)
        // v5.25: Unconditionally bypass [esi+0xBAC]==3 && [esi+0xBB0]==3 when force_swing_f == 1 so
        // non-swingable overhanging beams & awnings reach the Havok check at #12 (+0x0663DE8), where
        // CheckSafeSwingBodyClearanceHelper differentiates open-air beams/awnings from solid walls!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_fs = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x75);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x0663CD7);
        g_asm.PatchRel8(s_fs);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x85, g_base + 0x0663DF3);
        g_asm.Jmp(g_base + 0x0663CC5 + 6);
        WriteHookOrRecord(0x0663CC5, 6, stub);
    }
    {   // 12) #24 swing_idle_2 @ +0x0663DE8 (6B: 0f 87 31 ff ff ff = ja +0x0663D1F)
        // v5.25: Smart Obstacle-Differentiating Havok Guard!
        //   - If Anvil's native z+1.00m ([z+0.20..z+1.80m]) sweep PASSED (jbe) -> jump straight to +0x0663DEE (allow!).
        //   - If native sweep FAILED (ja -> hit awning roof/beam overhead OR hit solid wall) AND force_swing_f == 1:
        //     call CheckSafeSwingBodyClearanceHelper(esi = Human*) sweeping strictly BELOW hand height ([z+0.05..z+1.05m]).
        //     Open air below hands (beam/awning!) -> ALLOW (+0x0663DEE); solid wall -> BLOCK (+0x0663D1F)!
        uintptr_t stub = g_asm.Cur();
        g_asm.Jcc(0x86, g_base + 0x0663DEEu);                                      // jbe +0x0663DEE (native clear -> allow!)
        g_asm.Db(0x9C);                                                            // pushfd
        size_t s_nf = g_asm.CmpByteAbsRel32(&g_st.force_swing_f, 1, 0x85);         // jne block_wall (rel32!)
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&CheckSafeSwingBodyClearanceHelper), 0x56);  // push esi (Human*)
        size_t s_nb = g_asm.CmpByteAbs(&g_st.swing_180_safe_ok, 1, 0x75);          // jne block_wall
        g_asm.MovBytePtrAbs(&g_st.swing_180_safe_ok, 0);
        g_asm.Db(0x9D);                                                            // popfd
        g_asm.Jmp(g_base + 0x0663DEEu);                                            // Beam/awning clear below hands -> ALLOW!
        g_asm.PatchRel32(s_nf);
        g_asm.PatchRel8(s_nb);
        g_asm.Db(0x9D);                                                            // popfd
        g_asm.Jmp(g_base + 0x0663D1Fu);                                            // Solid wall below hands -> BLOCK!
        WriteHookOrRecord(0x0663DE8, 6, stub);
    }
    {   // 13) #24 vanilla_beam_entry @ +0x06644B1 (5B: b8 03 00 00 00)
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_v  = g_asm.CmpByteAbs(&g_st.vanilla_beam_entry_enable, 1, 0x75);
        size_t s_ap = g_asm.CmpByteAbs(&g_st.allow_stand_on_poles_f, 1, 0x75);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x06644C6);
        g_asm.PatchRel8(s_v);
        g_asm.PatchRel8(s_ap);
        g_asm.Db(0x9D);
        g_asm.Emit("\xb8\x03\x00\x00\x00", 5);
        g_asm.Jmp(g_base + 0x06644B1 + 5);
        WriteHookOrRecord(0x06644B1, 5, stub);
    }
    {   // 14) #24 swing_entry @ +0x06644BC (8B: 75 08 39 86 b0 0b 00 00)
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_v = g_asm.CmpByteAbs(&g_st.vanilla_beam_entry_enable, 0, 0x75);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x0664508);
        g_asm.PatchRel8(s_v);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x85, g_base + 0x06644C6);
        g_asm.Emit("\x39\x86\xb0\x0b\x00\x00", 6);
        g_asm.Jmp(g_base + 0x06644BC + 8);
        WriteHookOrRecord(0x06644BC, 8, stub);
    }
    {   // 15) #24 swing_camera @ +0x066B63A (9B: 74 09 83 be b0 0b 00 00 03)
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_fs = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x74);
        size_t s_v  = g_asm.CmpByteAbs(&g_st.vanilla_beam_entry_enable, 0, 0x75);
        g_asm.PatchRel8(s_fs);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x066B645);
        g_asm.PatchRel8(s_v);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x84, g_base + 0x066B645);
        g_asm.Emit("\x83\xbe\xb0\x0b\x00\x00\x03", 7);
        g_asm.Jmp(g_base + 0x066B63A + 9);
        WriteHookOrRecord(0x066B63A, 9, stub);
    }
    {   // 16) #25 instant_swingoff @ +0x066416A (7B: f6 86 d5 0b 00 00 40)
        // v5.70 (Pass B): Whitelist BOTH 0x023E0C60 (active swing loop) AND 0x012719F1 (calm free-hang loop)
        // so ejecting from a calm bar hang fires IMMEDIATELY instead of waiting 578ms + 781ms for pct=50%,
        // while STILL protecting catch clips (0x02926510/0x1F0C2EB8/0x0564BB1E) & 180 turn (0x01A2490D)!
        uintptr_t stub = g_asm.Cur();
        size_t s_fs    = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x75);
        size_t s_rel   = g_asm.CmpByteAbs(&g_st.swing_allow_release_f, 1, 0x75);
        size_t s_if    = g_asm.CmpByteAbs(&g_st.instant_swingoff_f, 1, 0x75);
        g_asm.Emit("\x85\xc0", 2);                                        // test eax, eax
        size_t s_null  = g_asm.EmitJccShort(0x74);                        // jz orig
        g_asm.Emit("\x81\x78\x08\x60\x0c\x3e\x02", 7);                    // cmp dword ptr [eax + 8], 0x023E0C60
        size_t s_ok1   = g_asm.EmitJccShort(0x74);                        // je fire_instant (active swing loop!)
        g_asm.Emit("\x81\x78\x08\xf1\x19\x27\x01", 7);                    // cmp dword ptr [eax + 8], 0x012719F1
        size_t s_nswg  = g_asm.EmitJccShort(0x75);                        // jne orig (protect catch clips & 180 turn!)
        g_asm.PatchRel8(s_ok1);
        g_asm.MovBytePtrAbs(&g_st.instant_swingoff_f, 0);
        g_asm.Jmp(g_base + 0x06641A5);
        g_asm.PatchRel8(s_fs);
        g_asm.PatchRel8(s_rel);
        g_asm.PatchRel8(s_if);
        g_asm.PatchRel8(s_null);
        g_asm.PatchRel8(s_nswg);
        g_asm.Emit("\xf6\x86\xd5\x0b\x00\x00\x40", 7);
        g_asm.Jmp(g_base + 0x066416A + 7);
        WriteHookOrRecord(0x066416A, 7, stub);
    }
    {   // 17) #25 disable_pullup_rotate @ +0x16FF0EC (6B: 0f 86 8d 00 00 00)
        // v5.63: Retired broken v5.60 bar_turn_180_f spin loop; when force_swing_f == 1 -> skip PullUp & Rotate180 (+0x16FF17F).
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                   // pushfd
        size_t s_fs = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x75);
        g_asm.Db(0x9D);                                                   // popfd
        g_asm.Jmp(g_base + 0x16FF17F);
        g_asm.PatchRel8(s_fs);
        g_asm.Db(0x9D);                                                   // popfd
        g_asm.Jcc(0x86, g_base + 0x16FF17F);
        g_asm.Jmp(g_base + 0x16FF0EC + 6);
        WriteHookOrRecord(0x16FF0EC, 6, stub);
    }
    {   // 17b) v4.51g/v5.63 auto_swing_hold & calm-brake @ +0x16FF19C (8B: c6 46 05 00 c6 46 06 01):
        //      - force_swing_f == 1 (LT/RT + stick pushed): [esi+0xB]=0, [esi+5]=1, [esi+6]=0 -> continuous swing.
        //      - force_swing_f == 0 && player (Roam OR LT/RT neutral stick!): [esi+0xB]=1, [esi+5]=0, [esi+6]=1 -> calm hang brake!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                          // pushfd
        size_t s_fs = g_asm.CmpByteAbs(&g_st.force_swing_f, 1, 0x75);            // jne check_calm
        g_asm.Db(0x9D);                                                          // popfd
        g_asm.Emit("\xc6\x46\x0b\x00\xc6\x46\x05\x01\xc6\x46\x06\x00", 12);      // [esi+0xB]=0, [esi+5]=1, [esi+6]=0
        g_asm.Jmp(g_base + 0x16FF1D5);
        g_asm.PatchRel8(s_fs);
        g_asm.Db(0x50);                                                          // push eax
        g_asm.Emit("\x8b\x46\x10", 3);                                           // mov eax, [esi + 0x10] (Human*)
        g_asm.Emit("\x85\xc0", 2);                                               // test eax, eax
        size_t s_n1 = g_asm.EmitJccShort(0x74);                                  // je pop_orig
        g_asm.Emit("\x8b\x40\x0c", 3);                                           // mov eax, [eax + 0x0C] (Entity*)
        g_asm.Emit("\x85\xc0", 2);                                               // test eax, eax
        size_t s_n2 = g_asm.EmitJccShort(0x74);                                  // je pop_orig
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);                // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);                                  // jne pop_orig
        g_asm.Db(0x58);                                                          // pop eax
        g_asm.Db(0x9D);                                                          // popfd
        g_asm.Emit("\xc6\x46\x0b\x01\xc6\x46\x05\x00\xc6\x46\x06\x01", 12);      // [esi+0xB]=1, [esi+5]=0, [esi+6]=1 (calm brake!)
        g_asm.Jmp(g_base + 0x16FF1D5);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);                                                          // pop eax
        g_asm.Db(0x9D);                                                          // popfd
        g_asm.Emit("\xc6\x46\x05\x00\xc6\x46\x06\x01", 8);                       // orig [esi+5]=0, [esi+6]=1
        g_asm.Jmp(g_base + 0x16FF19C + 8);
        WriteHookOrRecord(0x16FF19C, 8, stub);
    }
    {   // 18) #25 manual_ledge_grab @ +0x0677F20 (5B: e8 bb dd fe ff)
        uintptr_t stub = g_asm.Cur();
        g_asm.MovBytePtrAbs(&g_st.instant_swingoff_f, 1);
        g_asm.Call(g_base + 0x0665CE0);
        g_asm.Jmp(g_base + 0x0677F20 + 5);
        WriteHookOrRecord(0x0677F20, 5, stub);
    }
    {   // 19) #25 drop_to_hang @ +0x06838B4 (5B: e8 27 23 ff ff)
        uintptr_t stub = g_asm.Cur();
        g_asm.MovBytePtrAbs(&g_st.instant_swingoff_f, 1);
        g_asm.Call(g_base + 0x0675BE0);
        g_asm.Jmp(g_base + 0x06838B4 + 5);
        WriteHookOrRecord(0x06838B4, 5, stub);
    }
    {   // 20) #25 drop_to_hang_2 @ +0x0677EC3 (5B: e8 68 3c ff ff)
        uintptr_t stub = g_asm.Cur();
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&CheckInstantSwingoffStickHelper), 0xFF);
        g_asm.Call(g_base + 0x066BB30);
        g_asm.Jmp(g_base + 0x0677EC3 + 5);
        WriteHookOrRecord(0x0677EC3, 5, stub);
    }
    {   // 21) #25 drop_to_hang_3 @ +0x0688BA7 (6B: 8a 86 d5 0b 00 00)
        uintptr_t stub = g_asm.Cur();
        g_asm.MovBytePtrAbs(&g_st.instant_swingoff_f, 0);
        g_asm.Emit("\x8a\x86\xd5\x0b\x00\x00", 6);
        g_asm.Jmp(g_base + 0x0688BA7 + 6);
        WriteHookOrRecord(0x0688BA7, 6, stub);
    }
    {   // 22) #37 enhanced_direction @ +0x01E9098 (5B: 8b 48 08 85 c9)
        // v6.17 (Pass 96D): For +0x16FF33C swing search/open-launch (ret_addr == +0x16FF341), writes our
        // shoulder-clamped ResolveSwingAim2D vector DIRECTLY to Vec4* out_dir ([ebx+8]) and returns via
        // +0x01E90AE WITHOUT mutating Entity's live WorldMatrix (eliminates half-rotation on the hang point!).
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                   // pushfd
        g_asm.Db(0x60);                                                   // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x53);                                                   // push ebx (arg3 = frame_ebx)
        g_asm.Db(0x50);                                                   // push eax (arg2 = ent_mat / Entity*)
        g_asm.Db(0x51);                                                   // push ecx (arg1 = ent_ecx / Entity*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ApplyEnhancedDirectionHelper));
        g_asm.Emit("\x83\xC4\x0C", 3);                                    // add esp, 12
        g_asm.RestoreAllXmm();                                            // preserves eax
        g_asm.Emit("\x85\xC0", 2);                                        // test eax, eax
        g_asm.Db(0x61);                                                   // popad (preserves EFLAGS!)
        size_t s_orig = g_asm.EmitJccShort(0x74);                         // je orig_continue
        g_asm.Db(0x9D);                                                   // popfd
        g_asm.Emit("\x8B\x43\x08", 3);                                    // mov eax, [ebx + 8] (match vanilla return = out_dir)
        g_asm.Jmp(g_base + 0x01E90AE);                                    // clean epilogue of Entity::GetForwardVector
        g_asm.PatchRel8(s_orig);
        g_asm.Db(0x9D);                                                   // popfd
        g_asm.Emit("\x8b\x48\x08\x85\xc9", 5);                            // original: mov ecx, [eax+8]; test ecx, ecx
        g_asm.Jmp(g_base + 0x01E9098 + 5);
        WriteHookOrRecord(0x01E9098, 5, stub);
    }
    {   // 23) #37 enhanced_direction_2 @ +0x015FB7F (11B: 0f 29 00 0f 28 42 10 0f 29 40 10)
        // v4.43 / v6.17 (Pass 96D): Applies smooth 360-deg crouch yaw steering when crouch_steer_active==1.
        // Retired legacy swing_diag_f Entity::SetWorldMatrix freeze — swing aim now writes directly to [ebp-0xC0]
        // in Hook #22 without ever twisting or freezing Ezio's hanging skeleton on the bar!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        g_asm.Emit("\x3b\x0d", 2); g_asm.Ptr(&g_st.pEntity);
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ent = g_asm.pos; g_asm.Dd(0);  // jne rel32 -> orig
        size_t s_cs  = g_asm.CmpByteAbsRel32(&g_st.crouch_steer_active, 1, 0x85);  // jne rel32 -> orig
        g_asm.Db(0x9D);
        g_asm.CallCDeclTwoRegs(reinterpret_cast<void*>(&ApplyCrouchSteerMatHelper), 0x50, 0x51);
        g_asm.Jmp(g_base + 0x015FB7F + 11);
        g_asm.PatchRel32(s_ent);
        g_asm.PatchRel32(s_cs);
        g_asm.Db(0x9D);
        g_asm.Emit("\x0f\x29\x00\x0f\x28\x42\x10\x0f\x29\x40\x10", 11);
        g_asm.Jmp(g_base + 0x015FB7F + 11);
        WriteHookOrRecord(0x015FB7F, 11, stub);
    }
    HookSimpleState(0x16F85B7, "83 45 fc 3c 40", [] {
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 0);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_landing_far_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_landing_low_f, 0);
        g_asm.MovBytePtrAbs(&g_st.self_swing_f, 0);
    });

    HookSimpleState(0x16F8566, "03 75 fc 66 8b 46 0a", [] {
        size_t w2 = g_asm.CmpByteAbs(&g_st.swing_nso_enable, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.self_swing_f, 1);
        g_asm.PatchRel8(w2);
        size_t s1 = g_asm.CmpByteAbs(&g_st.vault_landing_far_enable, 1, 0x75);
        size_t s2 = g_asm.CmpByteAbs(&g_st.on_vault_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.vault_landing_far_f, 1);
        g_asm.PatchRel8(s1);
        g_asm.PatchRel8(s2);
        size_t s3 = g_asm.CmpByteAbs(&g_st.vault_landing_low_enable, 1, 0x75);
        size_t s4 = g_asm.CmpByteAbs(&g_st.on_vault_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.vault_landing_low_f, 1);
        g_asm.PatchRel8(s3);
        g_asm.PatchRel8(s4);
    });

    // v4.20 CT #43 Prescriptive Breakout Guard @ +0x0BB3C08 (6B: 0f 86 4b 01 00 00)
    // Bypass early prescriptive breakout (+0x0BB3D59) for vaults AND 0x80 Force-Grab dives so deep
    // 0x0121A149/51 dive-to-catch trajectories never kick Ezio into HumanInAir freefall mid-flight!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        size_t s_v   = g_asm.CmpByteAbs(&g_st.vault_enable, 1, 0x74);
        size_t s_o   = g_asm.CmpByteAbs(&g_st.on_vault_f, 1, 0x74);
        size_t s_db  = g_asm.CmpByteAbs(&g_st.dive_beam_f, 1, 0x74);
        size_t s_fh  = g_asm.CmpByteAbs(&g_st.forced_hang_enable, 1, 0x74);
        size_t s_dbe = g_asm.CmpByteAbs(&g_st.dive_beam_enable, 1, 0x74);
        size_t s_dbf = g_asm.CmpByteAbs(&g_st.dive_beam_far_enable, 1, 0x75);
        g_asm.PatchRel8(s_v);
        g_asm.PatchRel8(s_o);
        g_asm.PatchRel8(s_db);
        g_asm.PatchRel8(s_fh);
        g_asm.PatchRel8(s_dbe);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x0BB3D59);
        g_asm.PatchRel8(s_dbf);
        g_asm.Db(0x9D);
        g_asm.Jcc(0x86, g_base + 0x0BB3D59);
        g_asm.Jmp(g_base + 0x0BB3C08 + 6);
        WriteHookOrRecord(0x0BB3C08, 6, stub);
    }

    // R4 Chosen Target Vector Capture & Open-Jump LT/RT Scale @ +0x062DB23 (7B: 0f 29 06 0f 28 47 10)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.CallCDeclTwoRegs(reinterpret_cast<void*>(&CaptureTargetHelper), 0x53, 0x57);  // push ebx, push edi -> CaptureTargetHelper(edi, ebx)
        g_asm.Emit("\x0f\x28\x07\x0f\x29\x06\x0f\x28\x47\x10", 10);  // movaps xmm0, [edi]; movaps [esi], xmm0; movaps xmm0, [edi+0x10]
        g_asm.Jmp(g_base + 0x062DB23 + 7);
        WriteHookOrRecord(0x062DB23, 7, stub);
    }

    // R3 SubmitAction Alias Router @ +0x0180D30 (6B: 55 8b ec 8b 41 08)
    {
        uintptr_t orig_tramp = g_asm.Cur();
        g_asm.Emit("\x55\x8b\xec\x8b\x41\x08", 6);
        g_asm.Jmp(g_base + 0x0180D30 + 6);

        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.Emit("\x8D\x54\x24\x24", 4);  // lea edx, [esp+0x24] (entry_esp)
        g_asm.Emit("\x8B\x41\x08", 3);      // mov eax, [ecx+0x08] (owner_entity, identical to +0x0180D33)
        g_asm.SaveAllXmm();
        g_asm.Db(0x55);  // push ebp (caller_ebp)
        g_asm.Db(0x52);  // push edx (entry_esp)
        g_asm.Db(0x50);  // push eax (owner_entity)
        g_asm.Db(0x51);  // push ecx (ActionComponent*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&RouteSubmittedAliasStackHelper));
        g_asm.Emit("\x83\xC4\x10", 3);  // add esp, 16
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Db(0x9D);  // popfd
        size_t s_skip = g_asm.CmpByteAbs(&g_st.skip_submit, 1, 0x75);   // jne -> bridge check
        g_asm.MovBytePtrAbs(&g_st.skip_submit, 0);
        g_asm.Emit("\xC2\x10\x00", 3);                                  // ret 0x10 (SubmitAction is void, 4 stack args): drop this submit
        g_asm.PatchRel8(s_skip);
        g_asm.Jmp(orig_tramp);
        WriteHookOrRecord(0x0180D30, 6, stub);
    }

    // R3 A->B Pre-Solve Stage1 Swap @ +0x0BBCF69 (6B: 8b 4d cc 8b 51 08)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&PrepareArcFlipStage1Helper), 0x55);
        g_asm.Emit("\x8b\x4d\xcc\x8b\x51\x08", 6);
        g_asm.Jmp(g_base + 0x0BBCF69 + 6);
        WriteHookOrRecord(0x0BBCF69, 6, stub);
    }

    // R3 A->B Arc Flip Duration Sync @ +0x0BBD6C1 (8B: 8b 75 dc f3 0f 11 45 ec)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8b\x75\xdc\xf3\x0f\x11\x45\xec", 8);
        g_asm.CallCDeclTwoRegs(reinterpret_cast<void*>(&SyncArcFlipDurationHelper), 0x55, 0x57);
        g_asm.Jmp(g_base + 0x0BBD6C1 + 8);
        WriteHookOrRecord(0x0BBD6C1, 8, stub);
    }

    // R3 A->B Stage-2 Flip Duration Hook @ +0x06D7E70 (5B: e9 7e 09 00 00 -> jmp +0x06D87F3)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.CallCDeclTwoRegs(reinterpret_cast<void*>(&ApplyArcFlipStage2DurationHelper), 0x55, 0x56);
        g_asm.Jmp(g_base + 0x06D87F3);
        WriteHookOrRecord(0x06D7E70, 5, stub);
    }

    // R3 SampleActionRoot Redirect @ +0x01B47E0 (6B: 53 8b dc 83 ec 08) -> feed saved vanilla Stage-2 Action & weights
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.Emit("\x8D\x54\x24\x24", 4);  // lea edx, [esp + 0x24] (entry_esp)
        g_asm.Emit("\x8D\x44\x24\x18", 4);  // lea eax, [esp + 0x18] (&saved_ecx in pushad frame)
        g_asm.SaveAllXmm();
        g_asm.Db(0x52);  // push edx
        g_asm.Db(0x50);  // push eax
        g_asm.Call(reinterpret_cast<uintptr_t>(&RouteSampleActionRootHelper));
        g_asm.Emit("\x83\xC4\x08", 3);  // add esp, 8
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x53\x8b\xdc\x83\xec\x08", 6);
        g_asm.Jmp(g_base + 0x01B47E0 + 6);
        WriteHookOrRecord(0x01B47E0, 6, stub);
    }

    // R3 HumanInAir::Tick Wall-Clock Stage-2 Sync @ +0x06D68FB (9B: 8b 46 10 8b 88 80 03 00 00)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.CallCDeclTwoRegs(reinterpret_cast<void*>(&SyncArcStage2TickHelper), 0x55, 0x56);
        g_asm.Emit("\x8b\x46\x10\x8b\x88\x80\x03\x00\x00", 9);
        g_asm.Jmp(g_base + 0x06D68FB + 9);
        WriteHookOrRecord(0x06D68FB, 9, stub);
    }

    // R3 HumanGround Pre-Jump Impulsion Bypass (#49 +0x0600DF0, #50 +0x05ED110) -> tail-jmp +0x05BC1B0
    auto EmitImpulsionBypassHook = [&](uint32_t rva) {
        uintptr_t stub = g_asm.Cur();
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&CheckBypassGroundImpulsionHelper), 0x51);  // push ecx
        g_asm.Db(0x9C);  // pushfd
        size_t s_orig = g_asm.CmpByteAbs(&g_st.impulsion_bypass_now_f, 1, 0x75);  // jne s_orig
        g_asm.MovBytePtrAbs(&g_st.impulsion_bypass_now_f, 0);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x05BC1B0);
        g_asm.PatchRel8(s_orig);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x55\x8b\xec\x56\x8b\xf1", 6);
        g_asm.Jmp(g_base + rva + 6);
        WriteHookOrRecord(rva, 6, stub);
    };
    EmitImpulsionBypassHook(0x0600DF0);
    EmitImpulsionBypassHook(0x05ED110);

    // R3 A->B Single-Action Frame-0 Flip Launch @ +0x0BBD81B (7B: 81 7d e8 a3 0c c3 7e)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.CallCDeclThreeRegs(reinterpret_cast<void*>(&LaunchArcFlipFrame0Helper), 0x55, 0x56, 0x57);  // push ebp; push esi; push edi -> (human_edi, action_comp_esi, frame_ebp)
        g_asm.Emit("\x81\x7d\xe8\xa3\x0c\xc3\x7e", 7);
        g_asm.Jmp(g_base + 0x0BBD81B + 7);
        WriteHookOrRecord(0x0BBD81B, 7, stub);
    }

    // #52 Ground Sprint (RT) / Controlled Jog Lock (LT+RB) @ +0x15D9632 (5B: 88 45 cc 84 c0, player-guarded)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);
        size_t s_ne = g_asm.EmitJccShort(0x75);
        size_t s_sp = g_asm.CmpByteAbs(&g_st.ground_sprint_only_f, 1, 0x75);
        g_asm.Emit("\xB0\x01", 2);  // mov al, 1
        size_t s_done = g_asm.EmitJmpShort();
        g_asm.PatchRel8(s_sp);
        size_t s_jg = g_asm.CmpByteAbs(&g_st.lt_jog_lock_f, 1, 0x75);
        g_asm.Emit("\x30\xC0", 2);  // xor al, al (keep LT+RB in controlled Jog!)
        g_asm.PatchRel8(s_jg);
        g_asm.PatchRel8(s_done);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x88\x45\xCC\x84\xC0", 5);
        g_asm.Jmp(g_base + 0x15D9632 + 5);
        WriteHookOrRecord(0x15D9632, 5, stub);
    }

    // #53 Ground Sprint flag write @ +0x15D891F (9B: 8b 55 cc 88 82 eb 08 00 00, player-guarded)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8B\x55\xCC", 3);              // mov edx, [ebp - 0x34] (Human*)
        g_asm.Db(0x9C);  // pushfd
        g_asm.Emit("\x85\xD2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x51);  // push ecx
        g_asm.Emit("\x8B\x4A\x0C", 3);              // mov ecx, [edx + 0x0C] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        size_t s_ne = g_asm.EmitJccShort(0x75);
        size_t s_sp = g_asm.CmpByteAbs(&g_st.ground_sprint_only_f, 1, 0x75);
        g_asm.Emit("\xB0\x01", 2);  // mov al, 1
        size_t s_done = g_asm.EmitJmpShort();
        g_asm.PatchRel8(s_sp);
        size_t s_jg = g_asm.CmpByteAbs(&g_st.lt_jog_lock_f, 1, 0x75);
        g_asm.Emit("\x30\xC0", 2);  // xor al, al (keep LT+RB in controlled Jog!)
        g_asm.PatchRel8(s_jg);
        g_asm.PatchRel8(s_done);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x88\x82\xEB\x08\x00\x00", 6);
        g_asm.Jmp(g_base + 0x15D891F + 9);
        WriteHookOrRecord(0x15D891F, 9, stub);
    }

    // #54 Ground Sprint mode branch @ +0x15D96CA (6B: 0f 85 6b 01 00 00 -> jne +0x15D983B, player-guarded)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_orig = g_asm.CmpByteAbs(&g_st.ground_sprint_only_f, 1, 0x75);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15D983B);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_orig);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x85, g_base + 0x15D983B);
        g_asm.Jmp(g_base + 0x15D96CA + 6);
        WriteHookOrRecord(0x15D96CA, 6, stub);
    }

    // #55 Initial 5s passive ground mount gate on Block 2 @ +0x15DABC5 (6B: 0f 84 3e 03 00 00 -> je +0x15DAF09, player-guarded)
    //     v4.16: Narrowed from block_uncommanded_climb_f (which wrongly skipped ALL targeted edge jumps vt+0x18,
    //     beam catches 0x800, and open leaps vt+0x1C!) to block_passive_ground_mount_f && !allow_untargeted_edge_leap_f.
    //     Wall-climb Action 0x3E is now gated cleanly on its own branch (#131 @ +0x15DAD62)!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd (preserve ZF from cmp byte [ebp-0x13], 0)
        size_t s_nb = g_asm.CmpByteAbs(&g_st.block_passive_ground_mount_f, 1, 0x75);  // jne orig
        size_t s_al = g_asm.CmpByteAbs(&g_st.allow_untargeted_edge_leap_f, 1, 0x74);  // je orig (RT / X / A-tap / Trick exempt!)
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394] (Human*)
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15DAF09u);             // Initial 5s gate on non-RT/non-X -> skip Block 2
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_nb);
        g_asm.PatchRel8(s_al);
        g_asm.Db(0x9D);  // popfd (restores original ZF!)
        g_asm.Jcc(0x84, g_base + 0x15DAF09u);       // original je +0x15DAF09
        g_asm.Jmp(g_base + 0x15DABC5u + 6u);
        WriteHookOrRecord(0x15DABC5u, 6, stub);
    }

    // #56 HumanInAir Mid-Air Graze Check @ +0x06D6370 (6B: 0f 86 06 01 00 00 -> jbe +0x06D647C)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_not_jbe = g_asm.EmitJccShort(0x77);  // ja (not CF|ZF) -> test flip graze filter
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06D647C);
        g_asm.PatchRel8(s_not_jbe);
        g_asm.Db(0x9D);  // popfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanInAir*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldSkipFlipMidAirGrazeHelper));
        g_asm.Emit("\x83\xC4\x04", 3);  // add esp, 4
        g_asm.Emit("\x85\xC0", 2);      // test eax, eax
        size_t s_orig = g_asm.EmitJccShort(0x74);  // je s_orig
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Jmp(g_base + 0x06D647C);
        g_asm.PatchRel8(s_orig);
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Jmp(g_base + 0x06D6376);
        WriteHookOrRecord(0x06D6370, 6, stub);
    }

    // --- v3.163 Step 1b: 17 new ASLR-safe hooks (total 116/116) ---
    // 1) Engine V1+V2+V3 candidate eligibility tracker @ +0x1590018 (10B: 0f 28 06 0f 29 85 a0 fe ff ff)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x51);  // push ecx
        g_asm.Emit("\x81\xff\x80\x00\x00\x00", 6);  // cmp edi, 128
        size_t s_ge = g_asm.EmitJccShort(0x73);     // jae skip
        g_asm.Emit("\x89\xf8", 2);                  // mov eax, edi
        g_asm.Emit("\xc1\xe8\x05", 3);              // shr eax, 5
        g_asm.Emit("\x89\xf9", 2);                  // mov ecx, edi
        g_asm.Emit("\x83\xe1\x1f", 3);              // and ecx, 31
        g_asm.Emit("\x0f\xab\x0c\x85", 4);          // bts dword ptr [eax*4 + cand_passed_bits], ecx
        g_asm.Ptr(&g_st.cand_passed_bits[0]);
        g_asm.PatchRel8(s_ge);
        g_asm.Db(0x59);  // pop ecx
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x0f\x28\x06\x0f\x29\x85\xa0\xfe\xff\xff", 10);
        g_asm.Jmp(g_base + 0x1590018 + 10);
        WriteHookOrRecord(0x1590018, 10, stub);
    }

    // 2) Passive no-RB ground box/post mount blocker @ +0x15D9D08 (6B: 83 c4 24 83 f8 ff)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x83\xc4\x24", 3);  // original add esp, 0x24
        size_t s_blk = g_asm.CmpByteAbs(&g_st.block_passive_ground_mount_f, 1, 0x75);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\x83\xc8\xff", 3);              // or eax, -1
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_blk);
        g_asm.Emit("\x83\xf8\xff", 3);              // original cmp eax, -1
        g_asm.Jmp(g_base + 0x15D9D08 + 6);
        WriteHookOrRecord(0x15D9D08, 6, stub);
    }

    // 3 & 4) HumanGround spatial query origin shifts + v4.28 LT search_mode=1 rewrite (+0x15D9B51, +0x15DAAAA, +0x15DAC48, +0x15DB58C)
    auto EmitGroundQueryOriginHook = [&](uint32_t rva, uint8_t is_autostep) {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.Emit("\x8d\x54\x24\x1c", 4);  // lea edx, [esp + 0x1C] (&saved_eax)
        g_asm.Emit("\x8d\x44\x24\x28", 4);  // lea eax, [esp + 0x28] (&search_mode on caller stack)
        g_asm.SaveAllXmm();
        g_asm.Db(0x50);                         // push eax (&search_mode)
        g_asm.Db(0x6A); g_asm.Db(is_autostep);  // push is_autostep
        g_asm.Db(0x55);                         // push ebp
        g_asm.Db(0x56);                         // push esi
        g_asm.Db(0x52);                         // push edx (&saved_eax)
        g_asm.Call(reinterpret_cast<uintptr_t>(&GetGroundQueryOriginHelper));
        g_asm.Emit("\x83\xc4\x14", 3);          // add esp, 20
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad (loads updated eax)
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + rva + 6);
        WriteHookOrRecord(rva, 6, stub);
    };
    EmitGroundQueryOriginHook(0x15D9B51, 1);
    EmitGroundQueryOriginHook(0x15DAAAA, 0);
    EmitGroundQueryOriginHook(0x15DAC48, 0);
    EmitGroundQueryOriginHook(0x15DB58C, 1);

    // 5 & 6) Wall-Hang Eject (+0x17001D4) & Wall-Run Eject (+0x162C49B) search-origin shifts (coords_context=3)
    auto EmitEjectCoordsHook = [&](uint32_t rva) {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);  // cmp ecx, [g_st.pEntity]
        size_t s_np = g_asm.EmitJccShort(0x75);
        size_t s_m  = g_asm.CmpByteAbs(&g_st.target_rank_mode, 0, 0x74);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 3);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 1);
        g_asm.PatchRel8(s_m);
        g_asm.PatchRel8(s_np);
        g_asm.Db(0x9D);
        g_asm.Call(g_base + 0x7700);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 0);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 0);
        g_asm.Jmp(g_base + rva + 5);
        WriteHookOrRecord(rva, 5, stub);
    };
    EmitEjectCoordsHook(0x17001D4);
    EmitEjectCoordsHook(0x162C49B);

    // 7) NSO Run player state refresh @ +0x1703FA9 (6B: 8b 8e f4 00 00 00)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8b\x8e\xf4\x00\x00\x00", 6);  // original mov ecx, [esi + 0xF4]
        g_asm.Db(0x9C);
        g_asm.Emit("\x85\xc9", 2);                  // test ecx, ecx
        size_t s_z = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x50);                             // push eax
        g_asm.Emit("\x8b\x41\x0c", 3);              // mov eax, [ecx + 0x0C]
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);
        g_asm.Db(0x58);                             // pop eax (flags preserved)
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.on_nso_f, 1);
        g_asm.MovBytePtrAbs(&g_st.on_ground_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_air_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_free_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_hang_wall_f, 0);
        g_asm.MovBytePtrAbs(&g_st.on_vault_f, 0);
        g_asm.MovBytePtrAbs(&g_st.player_wall_hang_latch, 0);
        g_asm.PatchRel8(s_z);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x1703FA9 + 6);
        WriteHookOrRecord(0x1703FA9, 6, stub);
    }

    // 8) v3.165 NSO Run call +0x7700 @ +0x1703FF5 (5B: e8 06 37 90 fe): CT #46 self-swing ONLY (LT/RT jump-query shift moved to non-mutating +0x1704900)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);
        size_t s_np = g_asm.EmitJccShort(0x75);
        size_t b0 = g_asm.CmpByteAbs(&g_st.nso_idle_f, 1, 0x75);
        size_t b1 = g_asm.CmpByteAbs(&g_st.swing_nso_enable, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.self_swing_f, 1);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 4);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 1);
        size_t b2 = g_asm.EmitJmpShort();
        g_asm.PatchRel8(b1);
        g_asm.MovBytePtrAbs(&g_st.nso_idle_f, 0);
        g_asm.PatchRel8(b0);
        g_asm.PatchRel8(b2);
        g_asm.PatchRel8(s_np);
        g_asm.Db(0x9D);
        g_asm.Call(g_base + 0x7700);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 0);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 0);
        g_asm.Jmp(g_base + 0x1703FF5 + 5);
        WriteHookOrRecord(0x1703FF5, 5, stub);
    }

    // 9) CT #09 LT/RT Roof-High Drop / Action 0x5A Gate + v5.35 Height-Aware Edge Roll @ +0x15DB6F1 (8B: 84 c0 74 31 83 7d 9c 01 -> +0x15DB726)
    //    - v5.34/v5.35 ([A-24]): When roll_active > 0 at a detected roof lip, EvaluateRollAtEdgeHelper(esi, edi, ebp) checks
    //      exact lip drop_h: >= RollEdgeHangMinDrop (2.75m) -> ret 1 -> +0x15DB97A (native 180-deg Action 0x5B DoDropToHang!);
    //      < RollEdgeHangMinDrop (or approaching lip) -> arms vault_land_smooth_f & ret 2 -> +0x15DB932 (skips BOTH Action 0x5A
    //      AND HumanGround::CanStepOff->DoStepOff @ +0x15DB758..+0x15DB7B8 so Ezio physically completes the tucked roll over the
    //      lip into a smooth landing blend instead of getting cut off mid-dive and shot forward!).
    //    - v4.29/v4.31/v5.04: Bypass >5.0m Action 0x5A on all LT camera bands (lt_edge_mode != 0), active RT/FG/X/A-tap/Trick
    //      ground edge leaps (allow_untargeted_edge_leap_f == 1), RB roof-lip vaults (vault_enable == 1), Parkour Down
    //      drop-to-hang (parkour_down_edge_hang_f == 1), and inner-ledge vaults; Roam/Combat/Chase/NPCs stay safe!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x66); g_asm.Db(0x83); g_asm.Db(0x3D); g_asm.Ptr(&g_st.roll_active); g_asm.Db(0x00);  // cmp word ptr [roll_active], 0
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_not_roll = g_asm.pos; g_asm.Dd(0);                    // je not_rolling
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax (preserve al from +0x15DB6EF)
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x55);  // push ebp (arg3: frame_ebp)
        g_asm.Db(0x57);  // push edi (arg2: HumanGround*)
        g_asm.Db(0x56);  // push esi (arg1: AssassinTaskGround*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&EvaluateRollAtEdgeHelper));
        g_asm.Emit("\x83\xC4\x0C", 3);                                                                  // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x59);  // pop ecx
        g_asm.Emit("\x83\xF8\x01", 3);                                                                  // cmp eax, 1 (180_grab)
        size_t s_not_grab = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15DB97Au);                                                                 // Native Action 0x5B DoDropToHang!
        g_asm.PatchRel8(s_not_grab);
        g_asm.Emit("\x83\xF8\x02", 3);                                                                  // cmp eax, 2 (skip Action 0x5A + DoStepOff!)
        size_t s_not_skip = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15DB932u);                                                                 // Skip Action 0x5A + DoStepOff + EnterEdgeStop cleanly!
        g_asm.PatchRel8(s_not_skip);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.PatchRel32(s_not_roll);
        size_t s_lt = g_asm.CmpByteAbs(&g_st.lt_edge_mode, 0, 0x75);
        size_t s_al = g_asm.CmpByteAbs(&g_st.allow_untargeted_edge_leap_f, 1, 0x74);
        size_t s_ve = g_asm.CmpByteAbs(&g_st.vault_enable, 1, 0x74);
        size_t s_pd = g_asm.CmpByteAbs(&g_st.parkour_down_edge_hang_f, 1, 0x74);
        size_t s_vl = g_asm.CmpByteAbs(&g_st.vault_inner_ledge_f, 1, 0x75);
        g_asm.PatchRel8(s_lt);
        g_asm.PatchRel8(s_al);
        g_asm.PatchRel8(s_ve);
        g_asm.PatchRel8(s_pd);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Jmp(g_base + 0x15DB726);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_vl);
        g_asm.Emit("\x84\xc0", 2);                  // test al, al
        g_asm.Jcc(0x84, g_base + 0x15DB726);        // je +0x15DB726
        g_asm.Emit("\x83\x7d\x9c\x01", 4);          // cmp dword ptr [ebp - 0x64], 1
        g_asm.Jmp(g_base + 0x15DB6F1 + 8);
        WriteHookOrRecord(0x15DB6F1, 8, stub);
    }

    // 10 & 11) v5.11: Single-owner HumanNSO Jump & Direct-Vault Controller @ +0x170637E (Idle) & +0x17046FE (Run)
    //     Replaces edge-only +0x1706220 / +0x17045A3 with unconditional post-guard hooks (10B each, 0 relocs):
    //       - ret==1: Direct Perch Vault fired -> clean SEH exit (+0x1706DAE Idle / +0x1704A7A Run)
    //       - ret==2: Explicit jump command (A tap / X Freeform / LB Flip) -> unlocked search_mode & open_jump_type
    //                 anywhere on perch/beam/tightrope (even >80-deg sideways!), skips beam-walk/step-off/connected-rail
    //                 directly to +0x17064DA (Idle) / +0x1704864 (Run)!
    //       - ret==0: Original cmp dword ptr [ebp-0x18/-0x20], 7; je skip_7_rva (preserving at-edge LT/RT bands,
    //                 mid-rope A/B target search, and passive AutoJump=0 beam-walk / rooftop step-off untouched).
    auto EmitNsoPrepareHook = [&](uint32_t rva, uint8_t mode_disp, uint32_t skip_7_rva,
                                  uint32_t direct_vault_exit_rva, uint32_t explicit_jump_rva, uint8_t is_run) {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x50);                                         // push eax
        g_asm.Db(0x51);                                         // push ecx
        g_asm.Db(0x52);                                         // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x6A); g_asm.Db(is_run);                       // push is_run
        g_asm.Db(0x55);                                         // push ebp
        g_asm.Db(0x56);                                         // push esi
        g_asm.Call(reinterpret_cast<uintptr_t>(&PrepareNsoJumpOrDirectVaultHelper));
        g_asm.Emit("\x83\xc4\x0c", 3);                          // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Db(0x5A);                                         // pop edx
        g_asm.Db(0x59);                                         // pop ecx
        g_asm.Emit("\x83\xf8\x01", 3);                          // cmp eax, 1
        size_t s_not_v = g_asm.EmitJccShort(0x75);              // jne check_jump
        g_asm.Db(0x58);                                         // pop eax
        g_asm.Jmp(g_base + direct_vault_exit_rva);              // clean SEH exit (+0x1706DAE / +0x1704A7A)
        g_asm.PatchRel8(s_not_v);
        g_asm.Emit("\x83\xf8\x02", 3);                          // cmp eax, 2
        size_t s_not_j = g_asm.EmitJccShort(0x75);              // jne orig
        g_asm.Db(0x58);                                         // pop eax
        g_asm.Jmp(g_base + explicit_jump_rva);                  // skip beam-walk/step-off (+0x17064DA / +0x1704864)
        g_asm.PatchRel8(s_not_j);
        g_asm.Db(0x58);                                         // pop eax
        g_asm.Db(0x83); g_asm.Db(0x7D); g_asm.Db(mode_disp); g_asm.Db(0x07);  // cmp dword ptr [ebp+mode_disp], 7
        g_asm.Jcc(0x84, g_base + skip_7_rva);                   // original je skip_7_rva
        g_asm.Jmp(g_base + rva + 10u);
        WriteHookOrRecord(rva, 10, stub);
    };
    EmitNsoPrepareHook(0x170637Eu, 0xE8u, 0x170686Eu, 0x1706DAEu, 0x17064DAu, 0u);
    EmitNsoPrepareHook(0x17046FEu, 0xE0u, 0x1704B5Cu, 0x1704A7Au, 0x1704864u, 1u);

    // 12) CT #15 Crouch Wall-Hang Diagonal Eject @ +0x16FE97B (6B: 76 1b 0f 28 45 a0)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_off = g_asm.CmpByteAbsRel32(&g_st.diagonal_eject_enable, 1, 0x85);
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x8b\x46\x10", 3);              // mov eax, [esi + 0x10]
        g_asm.Emit("\x85\xc0", 2);
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_p1 = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x8b\x40\x0c", 3);              // mov eax, [eax + 0x0C]
        g_asm.Emit("\x85\xc0", 2);
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_p2 = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jne_p = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        // Active CT #15 crouch_eject:
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClimbLeap236);           // comiss xmm0, [2.36f]
        g_asm.Db(0x0F); g_asm.Db(0x83); size_t jae_cl = g_asm.pos; g_asm.Dd(0); // jae crouch_climb_leap_code
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagHorizClamp155);          // comiss xmm0, [1.55f]
        g_asm.Jcc(0x82, g_base + 0x16FEA27);                                    // jb +0x16FEA27
        g_asm.Emit("\xf3\x0f\x10\x4d\xd8", 5);                                  // movss xmm1, [ebp - 0x28]
        g_asm.Emit("\x0f\x2f\x0d", 3); g_asm.Ptr(&kDiagZero);                   // comiss xmm1, [0.0f]
        g_asm.Db(0x0F); g_asm.Db(0x87); size_t ja_left = g_asm.pos; g_asm.Dd(0);// ja crouch_eject_left
        // Right diagonal:
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClamp190);               // comiss xmm0, [1.90f]
        g_asm.Jcc(0x82, g_base + 0x16FE9AA);                                    // jb +0x16FE9AA
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngle160);                   // fld dword [1.60f]
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.forced_hang_enable); g_asm.Db(0x01);
        g_asm.Jcc(0x85, g_base + 0x16FE9B0);                                    // jne +0x16FE9B0
        g_asm.Emit("\xdd\xd8", 2);                                              // fstp st(0)
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngleHang170);               // fld dword [1.70f]
        g_asm.Jmp(g_base + 0x16FE9B0);
        // Left diagonal:
        g_asm.PatchRel32(ja_left);
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClamp190);
        g_asm.Jcc(0x82, g_base + 0x16FE9EA);                                    // jb +0x16FE9EA
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngle160);
        g_asm.Emit("\xd9\xe0", 2);                                              // fchs
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.forced_hang_enable); g_asm.Db(0x01);
        g_asm.Jcc(0x85, g_base + 0x16FE9F0);                                    // jne +0x16FE9F0
        g_asm.Emit("\xdd\xd8", 2);
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngleHang170);
        g_asm.Emit("\xd9\xe0", 2);
        g_asm.Jmp(g_base + 0x16FE9F0);
        // Climb leap (v4.50: LT single-step mode blocks big climb leap -> skip via orig +0x16FE998):
        g_asm.PatchRel32(jae_cl);
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.lt_single_step_climb_f); g_asm.Db(0x01);
        g_asm.Jcc(0x84, g_base + 0x16FE998);
        g_asm.Emit("\x0f\x28\x45\xa0", 4);                                      // movaps xmm0, [ebp - 0x60]
        g_asm.Jmp(g_base + 0x16FE981);
        // Orig fallback:
        g_asm.PatchRel32(jz_p1);
        g_asm.PatchRel32(jz_p2);
        g_asm.PatchRel32(jne_p);
        g_asm.Db(0x58);  // pop eax
        g_asm.PatchRel32(s_off);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x86, g_base + 0x16FE998);                                    // orig jbe +0x16FE998
        g_asm.Emit("\x0f\x28\x45\xa0", 4);                                      // orig movaps xmm0, [ebp - 0x60]
        g_asm.Jmp(g_base + 0x16FE981);
        WriteHookOrRecord(0x16FE97B, 6, stub);
    }

    // 13) CT #15 Stand Wall-Hang Diagonal Eject @ +0x17003EC (6B: 76 1b 0f 28 45 90)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_off = g_asm.CmpByteAbsRel32(&g_st.diagonal_eject_enable, 1, 0x85);
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x8b\x46\x08", 3);              // mov eax, [esi + 0x08]
        g_asm.Emit("\x85\xc0", 2);
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_p1 = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x8b\x40\x0c", 3);              // mov eax, [eax + 0x0C]
        g_asm.Emit("\x85\xc0", 2);
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_p2 = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jne_p = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        // Active CT #15 stand_eject:
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClimbLeap236);
        g_asm.Db(0x0F); g_asm.Db(0x83); size_t jae_cl = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagHorizClamp155);
        g_asm.Jcc(0x82, g_base + 0x170049E);                                    // jb +0x170049E
        g_asm.Emit("\xf3\x0f\x10\x4d\xcc", 5);                                  // movss xmm1, [ebp - 0x34]
        g_asm.Emit("\x0f\x2f\x0d", 3); g_asm.Ptr(&kDiagZero);
        g_asm.Db(0x0F); g_asm.Db(0x87); size_t ja_left = g_asm.pos; g_asm.Dd(0);
        // Right diagonal:
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClamp190);
        g_asm.Jcc(0x82, g_base + 0x170041B);                                    // jb +0x170041B
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngle160);
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.forced_hang_enable); g_asm.Db(0x01);
        g_asm.Jcc(0x85, g_base + 0x1700421);                                    // jne +0x1700421
        g_asm.Emit("\xdd\xd8", 2);
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngleHang170);
        g_asm.Jmp(g_base + 0x1700421);
        // Left diagonal:
        g_asm.PatchRel32(ja_left);
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClamp190);
        g_asm.Jcc(0x82, g_base + 0x170045E);                                    // jb +0x170045E
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngle160);
        g_asm.Emit("\xd9\xe0", 2);
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.forced_hang_enable); g_asm.Db(0x01);
        g_asm.Jcc(0x85, g_base + 0x1700464);                                    // jne +0x1700464
        g_asm.Emit("\xdd\xd8", 2);
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngleHang170);
        g_asm.Emit("\xd9\xe0", 2);
        g_asm.Jmp(g_base + 0x1700464);
        // Climb leap (v4.50: LT single-step mode blocks big climb leap -> skip via orig +0x1700409):
        g_asm.PatchRel32(jae_cl);
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.lt_single_step_climb_f); g_asm.Db(0x01);
        g_asm.Jcc(0x84, g_base + 0x1700409);
        g_asm.Emit("\x0f\x28\x45\x90", 4);                                      // movaps xmm0, [ebp - 0x70]
        g_asm.Jmp(g_base + 0x17003F2);
        // Orig fallback:
        g_asm.PatchRel32(jz_p1);
        g_asm.PatchRel32(jz_p2);
        g_asm.PatchRel32(jne_p);
        g_asm.Db(0x58);  // pop eax
        g_asm.PatchRel32(s_off);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x86, g_base + 0x1700409);                                    // orig jbe +0x1700409
        g_asm.Emit("\x0f\x28\x45\x90", 4);                                      // orig movaps xmm0, [ebp - 0x70]
        g_asm.Jmp(g_base + 0x17003F2);
        WriteHookOrRecord(0x17003EC, 6, stub);
    }

    // 14) CT #15 Wall-Run Diagonal Eject @ +0x162C532 (6B: d9 45 e8 83 c4 0c)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_off = g_asm.CmpByteAbsRel32(&g_st.diagonal_eject_enable, 1, 0x85);
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x8b\x45\xe4", 3);              // mov eax, [ebp - 0x1C]
        g_asm.Emit("\x85\xc0", 2);
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_p = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jne_p = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        // Active CT #15 wallrun_eject:
        g_asm.Emit("\x83\xc4\x0c", 3);                                          // add esp, 0x0C
        g_asm.Emit("\xf3\x0f\x10\x4d\xe8", 5);                                  // movss xmm1, [ebp - 0x18]
        g_asm.Emit("\xf2\x0f\x10\x15", 4); g_asm.Ptr(&kDiagAbsDoubleMask[0]);   // movsd xmm2, [abs_mask]
        g_asm.Emit("\x0f\x5a\xc1", 3);                                          // cvtps2pd xmm0, xmm1
        g_asm.Emit("\x66\x0f\x54\xc2", 4);                                      // andpd xmm0, xmm2
        g_asm.Emit("\xf2\x0f\x5a\xc0", 4);                                      // cvtsd2ss xmm0, xmm0
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagHorizClamp155);
        g_asm.Jcc(0x82, g_base + 0x162C599);                                    // jb +0x162C599
        g_asm.Emit("\x0f\x2f\x0d", 3); g_asm.Ptr(&kDiagZero);
        g_asm.Db(0x0F); g_asm.Db(0x87); size_t ja_left = g_asm.pos; g_asm.Dd(0);
        // Right diagonal:
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClamp190);
        g_asm.Jcc(0x82, g_base + 0x162C544);                                    // jb +0x162C544
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngle160);
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.forced_hang_enable); g_asm.Db(0x01);
        g_asm.Jcc(0x85, g_base + 0x162C564);                                    // jne +0x162C564
        g_asm.Emit("\xdd\xd8", 2);
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngleHang170);
        g_asm.Jmp(g_base + 0x162C564);
        // Left diagonal:
        g_asm.PatchRel32(ja_left);
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClamp190);
        g_asm.Jcc(0x82, g_base + 0x162C55E);                                    // jb +0x162C55E
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngle160);
        g_asm.Emit("\xd9\xe0", 2);
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.forced_hang_enable); g_asm.Db(0x01);
        g_asm.Jcc(0x85, g_base + 0x162C564);                                    // jne +0x162C564
        g_asm.Emit("\xdd\xd8", 2);
        g_asm.Emit("\xd9\x05", 2); g_asm.Ptr(&kDiagAngleHang170);
        g_asm.Emit("\xd9\xe0", 2);
        g_asm.Jmp(g_base + 0x162C564);
        // Orig fallback:
        g_asm.PatchRel32(jz_p);
        g_asm.PatchRel32(jne_p);
        g_asm.Db(0x58);  // pop eax
        g_asm.PatchRel32(s_off);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\xd9\x45\xe8\x83\xc4\x0c", 6);                              // orig fld [ebp-0x18]; add esp, 0x0C
        g_asm.Jmp(g_base + 0x162C532 + 6);
        WriteHookOrRecord(0x162C532, 6, stub);
    }

    // 15) CT #15 Wall-Run Eject Execution Diagonal Vector @ +0x17013CA (5B: 0f 2f d0 76 35)
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_off = g_asm.CmpByteAbs(&g_st.diagonal_eject_enable, 1, 0x75);
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x8b\x46\x34", 3);              // mov eax, [esi + 0x34]
        g_asm.Emit("\x85\xc0", 2);
        size_t s_z1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x0c", 3);              // mov eax, [eax + 0x0C]
        g_asm.Emit("\x85\xc0", 2);
        size_t s_z2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x58);  // pop eax
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagWallrunBack078);         // comiss xmm0, [0.78f]
        size_t s_ja = g_asm.EmitJccShort(0x77);                                 // ja wallrun_code_2
        g_asm.Jmp(g_base + 0x17014F8);
        g_asm.PatchRel8(s_ja);
        g_asm.Emit("\xf3\x0f\x11\x4d\xec", 5);                                  // movss [ebp - 0x14], xmm1
        g_asm.Jmp(g_base + 0x1701443);
        g_asm.PatchRel8(s_z1);
        g_asm.PatchRel8(s_z2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);  // pop eax
        g_asm.PatchRel8(s_off);
        g_asm.Emit("\x0f\x2f\xd0", 3);                                          // orig comiss xmm2, xmm0
        g_asm.Jcc(0x86, g_base + 0x1701404);                                    // orig jbe +0x1701404
        g_asm.Jmp(g_base + 0x17013CA + 5);
        WriteHookOrRecord(0x17013CA, 5, stub);
    }

    // 16 & 17) CT #15 Crouch (+0x16FE836) & Stand (+0x17002A5) Climb-Leap Boundary (2.36f)
    auto EmitClimbLeapHook = [&](uint32_t rva, uint8_t human_off, uint32_t jbe_target) {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_off = g_asm.CmpByteAbs(&g_st.diagonal_eject_enable, 1, 0x75);
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x8B); g_asm.Db(0x46); g_asm.Db(human_off);                    // mov eax, [esi + human_off]
        g_asm.Emit("\x85\xc0", 2);
        size_t s_z1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x0c", 3);                                          // mov eax, [eax + 0x0C]
        g_asm.Emit("\x85\xc0", 2);
        size_t s_z2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        // v4.50: LT single-step wall climbing ALWAYS bypasses big Climb-Leap!
        g_asm.Db(0x80); g_asm.Db(0x3D); g_asm.Ptr(&g_st.lt_single_step_climb_f); g_asm.Db(0x01);
        g_asm.Jcc(0x84, g_base + jbe_target);
        g_asm.Emit("\x0f\x2f\x05", 3); g_asm.Ptr(&kDiagClimbLeap236);           // comiss xmm0, [2.36f]
        g_asm.Jcc(0x86, g_base + jbe_target);
        g_asm.Jmp(g_base + rva + 6);
        g_asm.PatchRel8(s_z1);
        g_asm.PatchRel8(s_z2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);  // pop eax
        g_asm.PatchRel8(s_off);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x86, g_base + jbe_target);                                   // orig jbe
        g_asm.Jmp(g_base + rva + 6);
        WriteHookOrRecord(rva, 6, stub);
    };
    EmitClimbLeapHook(0x16FE836, 0x10, 0x16FE95E);
    EmitClimbLeapHook(0x17002A5, 0x08, 0x17003CD);

    // --- v3.164: 4 additional ASLR-safe camera, unbent-aim, partial-stick & search-sphere hooks (total 122/122) ---
    // 119) Live 3D Camera Forward Capture @ +0x01E8312 (8B: 0f 28 45 80 0f 29 45 f0)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x0f\x28\x45\x80\x0f\x29\x45\xf0", 8);
        g_asm.Emit("\x0f\x11\x05", 3); g_asm.Ptr(&g_st.cam_forward);
        g_asm.Jmp(g_base + 0x01E8312 + 8);
        WriteHookOrRecord(0x01E8312, 8, stub);
    }

    // 120) Player Spline-Magnet Bypass @ +0x132B637 (6B: 0f 29 00 8b 49 0c; opt-in via BypassParkourSplines=1, default 0 keeps Ubisoft +0x132B610 straight-line corridor alignment active)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x0f\x29\x00\x8b\x49\x0c", 6);
        g_asm.Db(0x9C);
        size_t s_bps = g_asm.CmpByteAbs(reinterpret_cast<uint8_t*>(&g_cfg.bypass_parkour_splines), 0, 0x74);
        g_asm.Emit("\x85\xc9", 2);
        size_t s_z = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\x83\x7b\x10\x00", 4);
        size_t s_zip = g_asm.EmitJccShort(0x75);
        size_t s_rm = g_asm.CmpByteAbs(&g_st.target_rank_mode, 0, 0x74);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x132B6DD);
        g_asm.PatchRel8(s_bps);
        g_asm.PatchRel8(s_z);
        g_asm.PatchRel8(s_ne);
        g_asm.PatchRel8(s_zip);
        g_asm.PatchRel8(s_rm);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x132B637 + 6);
        WriteHookOrRecord(0x132B637, 6, stub);
    }

    // 121) HumanGround 0.35..0.75 Partial-Stick & Unbent [Human+0x890] Sync @ +0x15DA540 (6B: 8b 8e 94 03 00 00)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8b\x8e\x94\x03\x00\x00", 6);
        g_asm.Db(0x9C);
        g_asm.Emit("\x85\xc9", 2);
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t jz_c = g_asm.pos; g_asm.Dd(0);
        size_t je_rm = g_asm.CmpByteAbsRel32(&g_st.target_rank_mode, 0, 0x84);
        g_asm.Db(0x9D);
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&SyncPlayerGroundAimHelper), 0x51);
        g_asm.Jmp(g_base + 0x15DA540 + 6);
        g_asm.PatchRel32(jz_c);
        g_asm.PatchRel32(je_rm);
        g_asm.Db(0x9D);
        g_asm.Jmp(g_base + 0x15DA540 + 6);
        WriteHookOrRecord(0x15DA540, 6, stub);
    }

    // 122) Player-Scoped Search-Sphere Origin Shift inside +0x79DA80 @ +0x079DAE9 (5B: e8 12 9c 86 ff -> call +0x7700)
    // v3.166: zero shift on normal LT/RT ground/roof-edge (matching CT #43); shift only on Swing, Opt-In Vault, or LT+RT Deep-Drop
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity);
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t jnz_np = g_asm.pos; g_asm.Dd(0);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 4);
        size_t s_hw = g_asm.CmpByteAbs(&g_st.on_hang_wall_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 3);
        g_asm.PatchRel8(s_hw);
        size_t s_hf = g_asm.CmpByteAbs(&g_st.on_hang_free_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 1);
        g_asm.PatchRel8(s_hf);
        size_t s_vf = g_asm.CmpByteAbs(&g_st.on_vault_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 2);
        g_asm.PatchRel8(s_vf);
        size_t s_vl = g_asm.CmpByteAbs(&g_st.vault_landing_far_f, 1, 0x74);
        size_t s_df = g_asm.CmpByteAbs(&g_st.dive_beam_far_enable, 1, 0x74);
        size_t s_hf_off = g_asm.CmpByteAbs(&g_st.on_hang_free_f, 1, 0x75);
        size_t s_rm_off = g_asm.CmpByteAbs(&g_st.target_rank_mode, 0, 0x74);
        g_asm.PatchRel8(s_vl);
        g_asm.PatchRel8(s_df);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 1);
        g_asm.PatchRel8(s_hf_off);
        g_asm.PatchRel8(s_rm_off);
        g_asm.PatchRel32(jnz_np);
        g_asm.Db(0x9D);
        g_asm.Call(g_base + 0x7700);
        g_asm.MovBytePtrAbs(&g_st.coords_mod_f, 0);
        g_asm.MovBytePtrAbs(&g_st.coords_context, 0);
        g_asm.Jmp(g_base + 0x079DAE9 + 5);
        WriteHookOrRecord(0x079DAE9, 5, stub);
    }

    // --- v3.165: 5 new ASLR-safe NSO query-origin, NSO no-RB stay, & roof-edge stay hooks (total 127/127) ---
    // 123 & 124) Non-mutating NSO Idle (+0x1706579, ebp-0xE0) & NSO Run (+0x1704900, ebp-0xA0) vfunc[+0x44] query origins
    auto EmitNsoQueryOriginHook = [&](uint32_t rva, uint32_t neg_ebp_off) {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.Emit("\x8d\x54\x24\x1c", 4);  // lea edx, [esp + 0x1C] (&saved_eax)
        g_asm.SaveAllXmm();
        g_asm.Db(0x68); g_asm.Dd(neg_ebp_off);  // push imm32 (positive 0xE0 / 0xA0)
        g_asm.Db(0x55);                         // push ebp
        g_asm.Db(0x56);                         // push esi
        g_asm.Db(0x52);                         // push edx
        g_asm.Call(reinterpret_cast<uintptr_t>(&GetNsoQueryOriginHelper));
        g_asm.Emit("\x83\xc4\x10", 3);          // add esp, 16
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad (loads updated eax)
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + rva + 6);
        WriteHookOrRecord(rva, 6, stub);
    };
    EmitNsoQueryOriginHook(0x1706579, 0xE0u);
    EmitNsoQueryOriginHook(0x1704900, 0xA0u);

    // 125 & 126) v3.172/v5.03 ([A-14]) Passive no-RB Perch (+0x170658D -> stay +0x1706771) & Beam-End (+0x1704911 -> stay +0x1704B50) stay gate
    // Placed AFTER 0x1702b10 (beam walk), 0x1338220 (step off perch onto flat rooftop surface!), and 0x17038a0 (connected rail) so perches on roof edges never trap Ezio!
    // v5.03 fix: jump directly to clean dtor stay_exit_rva (+0x1706771 / +0x1704B50, identical SEH=4) instead of +0x1706684/+0x1704A9D
    // (which fell straight into the untargeted 7.50m open-jump fallback!) and cover search_mode 0..3 (cmp eax, 3).
    auto EmitNsoStayWithoutRbHook = [&](uint32_t rva, uint8_t mode_disp, uint32_t orig_je_rva, uint32_t stay_exit_rva) {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x84\xc0", 2);                                            // original test al, al
        g_asm.Jcc(0x84, g_base + orig_je_rva);                                // original je orig_je_rva (0 candidates -> haystack/#175/#176)
        g_asm.Db(0x9C);  // pushfd
        size_t s_blk = g_asm.CmpByteAbs(&g_st.block_passive_nso_jump_f, 1, 0x75);
        size_t s_sw  = g_asm.CmpByteAbs(&g_st.swing_nso_enable, 0, 0x75);
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\xf4\x00\x00\x00", 6);          // mov edx, [esi + 0xF4] (Human*)
        g_asm.Emit("\x85\xd2", 2);                          // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x42\x0c", 3);                      // mov eax, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xc0", 2);                          // test eax, eax
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);  // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\x80\xba\x29\x20\x00\x00\x00", 7);      // cmp byte [edx + 0x2029], 0 (live Legs)
        size_t s_l1 = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\x80\xba\x2a\x20\x00\x00\x00", 7);      // cmp byte [edx + 0x202A], 0 (buffered Legs tap)
        size_t s_l2 = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x8B); g_asm.Db(0x45); g_asm.Db(mode_disp);// mov eax, [ebp + mode_disp]
        g_asm.Emit("\x83\xf8\x03", 3);                      // cmp eax, 3 (modes 0, 1, 2, 3)
        size_t s_gt = g_asm.EmitJccShort(0x77);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + stay_exit_rva);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.PatchRel8(s_l1);
        g_asm.PatchRel8(s_l2);
        g_asm.PatchRel8(s_gt);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x58);  // pop eax
        g_asm.PatchRel8(s_blk);
        g_asm.PatchRel8(s_sw);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + rva + 8);
        WriteHookOrRecord(rva, 8, stub);
    };
    EmitNsoStayWithoutRbHook(0x170658D, 0xE8u, 0x1706684u, 0x1706771u);
    EmitNsoStayWithoutRbHook(0x1704911, 0xE0u, 0x1704A9Du, 0x1704B50u);

    // 127) Passive no-RB roof-edge auto-hop blocker @ +0x15DB5C9 (6B: 83 c4 24 83 f8 ff)
    //      v5.63: Single-owner on block_passive_ground_mount_f (exempting active lt_edge_mode!=0); dead rt_roof_edge_leap_f retired!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x83\xc4\x24", 3);  // original add esp, 0x24
        size_t s_lt  = g_asm.CmpByteAbs(&g_st.lt_edge_mode, 0, 0x75);
        size_t s_blk = g_asm.CmpByteAbs(&g_st.block_passive_ground_mount_f, 1, 0x75);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\x83\xc8\xff", 3);              // or eax, -1
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_lt);
        g_asm.PatchRel8(s_blk);
        g_asm.Emit("\x83\xf8\xff", 3);              // original cmp eax, -1
        g_asm.Jmp(g_base + 0x15DB5C9 + 6);
        WriteHookOrRecord(0x15DB5C9, 6, stub);
    }

    // --- v3.171: 4 new ASLR-safe Vault Fence-Spline Sync & CT #04 Vault hooks (total 131/131) ---

    // 125) CT #05 Forced Freeform Leap-of-Faith Suppress @ +0x1542762 (6B: 0f 86 40 04 00 00 -> jbe +0x1542BA8)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_off = g_asm.CmpByteAbs(&g_st.freeform_enable, 1, 0x75);  // jne orig
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x1542BA8u);  // skip Leap of Faith when (LT|RT)+X Freeform is held
        g_asm.PatchRel8(s_off);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x86, g_base + 0x1542BA8u);  // original jbe +0x1542BA8
        g_asm.Jmp(g_base + 0x1542762u + 6u);
        WriteHookOrRecord(0x1542762u, 6, stub);
    }

    // 126) CT #05 Forced Freeform & Mid-Wall-Run A-Eject Wall-Run Auto-Grab Suppress @ +0x162D245 (8B: 84 c0 0f 84 04 01 00 00)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_xf = g_asm.CmpByteAbs(&g_st.freeform_enable, 1, 0x74);             // je skip_grab
        size_t s_wr = g_asm.CmpByteAbs(&g_st.wallrun_eject_skip_grab_f, 1, 0x75);   // jne orig
        g_asm.PatchRel8(s_xf);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x162D351u);  // skip wall-run auto-grab on Freeform OR explicit mid-wall-run A eject!
        g_asm.PatchRel8(s_wr);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x84\xc0", 2);           // original test al, al
        g_asm.Jcc(0x84, g_base + 0x162D351u);  // original je +0x162D351
        g_asm.Jmp(g_base + 0x162D245u + 8u);
        WriteHookOrRecord(0x162D245u, 8, stub);
    }

    // 127) v4.09 / v5.50 CT #14 Disable Snap on NSO Landing #2 @ +0x06D2679 (5B: 74 65 8b 4e 08, player-guarded via [ebp-0x3C]==pEntity)
    //      Single-owner ShouldBlockAirNsoSnapHelper (plus fast-path forced_hang_enable / freeform_enable) blocks
    //      HumanNSO c8=3 perch snaps during Force-Grab, Freeform, Flips, Vault Dive/Carry, Armed Air-Vault, and mid-flight targeted jumps!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd (preserve ZF from test al, al)
        g_asm.Db(0x51);  // push ecx
        g_asm.Emit("\x8b\x4d\xc4", 3);                            // mov ecx, [ebp - 0x3C] (entity ptr)
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity); // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x59);  // pop ecx (preserves flags)
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_np = g_asm.pos; g_asm.Dd(0);  // jne orig (NPCs unaffected, Rel32 safe!)
        size_t s_fh = g_asm.CmpByteAbs(&g_st.forced_hang_enable, 1, 0x74);     // Force-Grab -> clean dtor exit (+0x06D27CB)
        size_t s_ff = g_asm.CmpByteAbs(&g_st.freeform_enable, 1, 0x75);        // Freeform -> clean dtor exit (+0x06D27CB)
        g_asm.PatchRel8(s_fh);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06D27CBu);  // destroy [ebp-0x128] & restore SEH 0x0e -> +0x06D303C (al=0)
        g_asm.PatchRel8(s_ff);
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanInAir*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldBlockAirNsoSnapHelper));
        g_asm.Emit("\x83\xc4\x04", 3);   // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);       // test eax, eax
        size_t s_skip_nso = g_asm.EmitJccShort(0x75);  // jne do_skip_nso
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x59);  // pop ecx
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0xEB); size_t s_to_orig = g_asm.pos; g_asm.Db(0);  // jmp orig
        g_asm.PatchRel8(s_skip_nso);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x59);  // pop ecx
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06D27CBu);  // clean [ebp-0x128] dtor + SEH restore -> +0x06D303C (al=0)
        g_asm.PatchRel32(s_np);
        g_asm.PatchRel8(s_to_orig);
        g_asm.Db(0x9D);  // popfd (restores ZF from test al, al)
        g_asm.Jcc(0x84, g_base + 0x06D26E0u);  // original je +0x06D26E0
        g_asm.Emit("\x8b\x4e\x08", 3);         // original mov ecx, [esi + 0x08]
        g_asm.Jmp(g_base + 0x06D2679u + 5u);
        WriteHookOrRecord(0x06D2679u, 5, stub);
    }

    // 180) v5.50 (Stage 1B-2b): Disable Mid-Air Rail/Beam Perch Snap #1 (0xFCB070 -> 0x2F3E9E0C -> HumanNSO c8=4)
    //      @ +0x06D24EA (8B: 84 c0 0f 84 22 01 00 00, 0 relocs, player-guarded via [ebp-0x3C]==pEntity)
    //      Runs inside HumanInAir::0x00AD0580 BEFORE #127 (+0x06D2679) and BEFORE CheckArrival (#179/#177)!
    //      Previously unhooked, causing armed air-vaults (0x40000 rails/beams), VAULT_CARRY_ARC, Flips, Force-Grab,
    //      and mid-flight Step-2 jumps over rails/beams to snap violently into HumanNSO perch (0x2F3E9E0C + 0x9AACD0)!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x84\xc0", 2);                             // original test al, al
        g_asm.Jcc(0x84, g_base + 0x06D2614u);                  // original je +0x06D2614 (99.9% fast exit!)
        g_asm.Db(0x51);                                        // push ecx
        g_asm.Emit("\x8b\x4d\xc4", 3);                         // mov ecx, [ebp - 0x3C] (entity ptr)
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity); // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x59);                                        // pop ecx (preserves flags)
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_np = g_asm.pos; g_asm.Dd(0);  // jne orig (NPCs unaffected)
        g_asm.Db(0x50);                                        // push eax (preserve al=1)
        g_asm.Db(0x51);                                        // push ecx
        g_asm.Db(0x52);                                        // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);                                        // push esi (HumanInAir*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldBlockAirNsoSnapHelper));
        g_asm.Emit("\x83\xc4\x04", 3);                         // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                             // test eax, eax
        size_t s_skip = g_asm.EmitJccShort(0x75);              // jne do_skip
        g_asm.Db(0x5A);                                        // pop edx
        g_asm.Db(0x59);                                        // pop ecx
        g_asm.Db(0x58);                                        // pop eax
        g_asm.PatchRel32(s_np);
        g_asm.Jmp(g_base + 0x06D24EAu + 8u);                   // resume +0x06D24F2 (vanilla perch snap)
        g_asm.PatchRel8(s_skip);
        g_asm.Db(0x5A);                                        // pop edx
        g_asm.Db(0x59);                                        // pop ecx
        g_asm.Db(0x58);                                        // pop eax
        g_asm.Jmp(g_base + 0x06D2614u);                        // skip 0x2F3E9E0C / 0x9AACD0 / HumanNSO c8=4!
        WriteHookOrRecord(0x06D24EAu, 8, stub);
    }

    // 128) v4.09 CT #13 Disable Stumble @ +0x06D26E4 (6B: 0f 84 17 02 00 00, global when DisableStumble=1)
    //      Blocks roof-edge hangknee stumble (xx_fall_tr_hangknee_{min,max}_{a,b}) globally (making #5981/#5982/#4907/#4908 safe sacrificial hosts)
    //      AND jumps cleanly to +0x06D27CB (destroys [ebp-0x128] & restores SEH try-level 0x0e -> +0x06D303C al=0 exit, zero leak)!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd (preserve ZF from cmp byte [ebx+0xC], 0)
        size_t s_off = g_asm.CmpByteAbs(&g_st.disable_stumble_f, 0, 0x74);  // je orig (when DisableStumble=0)
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06D27CBu);  // clean [ebp-0x128] dtor + SEH restore -> +0x06D303C (al=0)
        g_asm.PatchRel8(s_off);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x84, g_base + 0x06D2901u);  // original je +0x06D2901
        g_asm.Jmp(g_base + 0x06D26E4u + 6u);
        WriteHookOrRecord(0x06D26E4u, 6, stub);
    }

    // 129) v4.16/v4.29/v5.04 Roof-Edge Stumble Bypass @ +0x15DB82F (8B: 84 c0 0f 84 04 01 00 00, player-guarded via [esi+0x394]->[+0x0C]==pEntity)
    //      When allow_untargeted_edge_leap_f==1 OR lt_edge_mode!=0 OR parkour_down_edge_hang_f==1, route roof edges
    //      through ACR's 70-deg outward-stick check (+0x15DB837) instead of EnterEdgeStop stumble (@ +0x15DB93B).
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_lt  = g_asm.CmpByteAbs(&g_st.lt_edge_mode, 0, 0x75);                  // jne check_player
        size_t s_pd  = g_asm.CmpByteAbs(&g_st.parkour_down_edge_hang_f, 1, 0x74);      // je check_player
        size_t s_off = g_asm.CmpByteAbs(&g_st.allow_untargeted_edge_leap_f, 1, 0x75);  // jne orig
        g_asm.PatchRel8(s_lt);
        g_asm.PatchRel8(s_pd);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Jmp(g_base + 0x15DB82Fu + 8u);        // RT / LT short-hop / X / A-tap / Trick -> enter 70-deg check (+0x15DB837)!
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_off);
        g_asm.Emit("\x84\xc0", 2);                  // original test al, al
        g_asm.Jcc(0x84, g_base + 0x15DB93Bu);       // original je +0x15DB93B
        g_asm.Jmp(g_base + 0x15DB82Fu + 8u);
        WriteHookOrRecord(0x15DB82Fu, 8, stub);
    }

    // 130) v4.16/v4.29/v5.04 Roof-Edge Auto-Hang Bypass @ +0x15DB86D (6B: 0f 87 07 01 00 00, player-guarded via [esi+0x394]->[+0x0C]==pEntity)
    //      When ACR confirms stick_mag > 0.35f AND angle(stick, edge_normal) < 70 deg (ja taken):
    //      - parkour_down_edge_hang_f==1: take native +0x15DB97A Action 0x5B DoDropToHang smoothly onto the roof lip!
    //      - allow_untargeted_edge_leap_f==1 OR lt_edge_mode!=0: skip Action 0x5B auto-hang cleanly (+0x15DB873)
    //        so momentum carries straight into Block 2's camera-band open jump (DOWN=1.0m, FWD=3.0m, UP/RT=full)!
    //      - Roam / Chase / Combat / Standstill / NPCs: take original +0x15DB97A (safe auto-drop-to-hang Action 0x5B)!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Jcc(0x86, g_base + 0x15DB86Du + 6u);  // jbe +0x15DB873 (not pushing outward toward edge -> original!)
        size_t s_pd  = g_asm.CmpByteAbs(&g_st.parkour_down_edge_hang_f, 1, 0x74);      // je orig_hang (Parkour Down -> Action 0x5B!)
        size_t s_lt  = g_asm.CmpByteAbs(&g_st.lt_edge_mode, 0, 0x75);                  // jne check_player
        size_t s_off = g_asm.CmpByteAbs(&g_st.allow_untargeted_edge_leap_f, 1, 0x75);  // jne orig_hang
        g_asm.PatchRel8(s_lt);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Jmp(g_base + 0x15DB86Du + 6u);        // RT / LT short-hop / X / A-tap / Trick -> skip Action 0x5B cleanly!
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_pd);
        g_asm.PatchRel8(s_off);
        g_asm.Jmp(g_base + 0x15DB97Au);             // Original safe auto-drop-to-hang (Action 0x5B)
        WriteHookOrRecord(0x15DB86Du, 6, stub);
    }

    // 131) v4.16 Narrowed Action 0x3E Wall-Climb Gate @ +0x15DAD62 (6B: 0f 84 d8 00 00 00 -> je +0x15DAE40, player-guarded)
    //      Gates ONLY the wall-climb branch (0x019DAD68..0x019DAE3D) on block_uncommanded_climb_f==1 (SEH try-level 7 preserved),
    //      leaving targeted gap jumps (vt+0x18), beam catches (0x800), and open leaps (vt+0x1C) completely unobstructed!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd (preserve ZF from cmp byte [ebp-0x1A], 0)
        size_t s_nb = g_asm.CmpByteAbs(&g_st.block_uncommanded_climb_f, 1, 0x75);  // jne orig
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15DAE40u);             // Skip ONLY Action 0x3E wall-climb (exact same SEH=7 / esp!)
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_nb);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x84, g_base + 0x15DAE40u);       // original je +0x15DAE40
        g_asm.Jmp(g_base + 0x15DAD62u + 6u);
        WriteHookOrRecord(0x15DAD62u, 6, stub);
    }

    // 132) v4.16/v4.29/v5.04 Block 2 Untargeted Open Edge Leap / Lip Vault-Down / Camera-Band LT Takeoff Gate @ +0x15DAE66
    //      (8B: 83 7d e8 ff 6a 00 74 35, player-guarded, stack-balanced across all exits):
    //      - [ebp-0x18] != -1 (valid target): push 0; jmp +0x15DAE6E (vt+0x18 targeted jump on ALL primers!)
    //      - [ebp-0x18] == -1 (sheer drop / no target):
    //          * Player && vault_enable==1: roof-lip vault already handled pre-Block-1 @ +0x15DA9BD -> skip blind leap!
    //          * Player && lt_edge_mode==1 (LT + DOWN): if parkour_down_edge_hang_f==1 && sheer drop > 3.80m ([A-02]),
    //            skip blind open_jump_type=1 -> jmp +0x15DAEFD so #129/#130 enter Action 0x5B DoDropToHang!
    //            Otherwise push 1 -> jmp +0x15DAEB3 (1.0m Low-Profile short hop-down!).
    //          * Player && lt_edge_mode==2 (LT + FWD) : push 2 -> jmp +0x15DAEB3 (3.0m medium gap takeoff!)
    //          * Player && lt_edge_mode==3 (LT + UP)  : push 0; jmp +0x15DAEA3 (open_jump_type=0 full height arc!)
    //          * Player && allow_untargeted_edge_leap_f==1 (RT, Freeform X, A-tap, Trick) OR Vanilla/NPC:
    //            push 0; jmp +0x15DAEA3 (real vt+0x1C open_jump_type=0 untargeted open edge leap!)
    //          * Player && neither flag set (standstill / drop / roll / Force-Grab sheer drop):
    //            NO push 0; jmp +0x15DAEFD (clean -0x58(%ebp) dtor + SEH restore 1!)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x83\x7d\xe8\xff", 4);          // original cmp dword ptr [ebp - 0x18], -1
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_unt = g_asm.pos; g_asm.Dd(0);  // je is_untargeted (rel32!)
        // v5.05 (Design 2): Direct close-obstacle Block-2 HumanVault entry (ZERO HumanInAir Entry arc!)
        size_t s_not_dv2 = g_asm.CmpByteAbsRel32(&g_st.rt_vault_convert_f, 1, 0x85);
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x55);  // push ebp (arg2)
        g_asm.Db(0x56);  // push esi (arg1)
        g_asm.Call(reinterpret_cast<uintptr_t>(&TryDirectBlock2CandVaultHelper));
        g_asm.Emit("\x83\xC4\x08", 3);                         // add esp, 8
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                             // test eax, eax
        g_asm.Db(0x61);  // popad (preserves ZF)
        size_t s_dv2_fail = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15DAE85u);                        // Clean Block-2 exit (ZERO HumanInAir!)
        g_asm.PatchRel8(s_dv2_fail);
        g_asm.Db(0x9D);  // popfd
        g_asm.PatchRel32(s_not_dv2);
        g_asm.Emit("\x6a\x00", 2);                  // push 0 (arg3 for vt+0x18)
        g_asm.Jmp(g_base + 0x15DAE6Eu);             // Valid target -> vt+0x18 targeted jump!
        g_asm.PatchRel32(s_unt);
        size_t s_m0 = g_asm.CmpByteAbsRel32(&g_st.target_rank_mode, 0, 0x84);    // je do_untargeted (vanilla)
        size_t s_vn = g_asm.CmpByteAbsRel32(&g_st.v4_vanilla_target_f, 0, 0x85); // jne do_untargeted (vanilla)
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_n1 = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_n2 = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ne = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x5A);  // pop edx (player match!)

        // v6.11 (Pass 95C+): ONLY LT fires roof-lip vault fallback; RT + vault_enable==1 routes directly
        // into SelectGroundOpenJumpTypeHelper so RT ALWAYS triggers the open jump off roof lips (never lip-vault)!
        size_t s_nv_skip  = g_asm.CmpByteAbsRel32(&g_st.vault_enable, 1, 0x85);
        size_t s_vrt_open = g_asm.CmpByteAbsRel32(&g_st.target_rank_mode, 2, 0x84);            // je eval_open (RT lip jump!)
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x55);  // push ebp (arg2)
        g_asm.Db(0x56);  // push esi (arg1)
        g_asm.Call(reinterpret_cast<uintptr_t>(&TryDirectRoofLipVaultFallbackHelper));
        g_asm.Emit("\x83\xC4\x08", 3);                         // add esp, 8
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15DAEFDu);
        g_asm.PatchRel32(s_nv_skip);
        // v5.53 ([A-27]): Single-owner Block-2 untargeted open-jump selector (flat ground vs real drop edge vs B Force-Dive!)
        // Fast-path: if neither lt_edge_mode nor allow_untargeted_edge_leap_f is active, clean dtor immediately!
        size_t s_has_lt = g_asm.CmpByteAbsRel32(&g_st.lt_edge_mode, 0, 0x85);                // jne eval_open
        size_t s_no_al  = g_asm.CmpByteAbsRel32(&g_st.allow_untargeted_edge_leap_f, 1, 0x85); // jne skip_open
        g_asm.PatchRel32(s_has_lt);
        g_asm.PatchRel32(s_vrt_open);
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x55);  // push ebp (arg1)
        g_asm.Call(reinterpret_cast<uintptr_t>(&SelectGroundOpenJumpTypeHelper));
        g_asm.Emit("\x83\xC4\x04", 3);                         // add esp, 4
        g_asm.Emit("\x89\x84\x24\x9C\x00\x00\x00", 7);         // mov [esp + 0x9C], eax (write return value into popad EAX!)
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x85\xc0", 2);                             // test eax, eax
        g_asm.Jcc(0x88, g_base + 0x15DAEFDu);                  // js +0x15DAEFD (eax < 0 -> clean dtor, NO push 0!)
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_t0 = g_asm.pos; g_asm.Dd(0);  // je do_untargeted (eax == 0 -> type 0!)
        g_asm.Emit("\x83\xf8\x01", 3);                         // cmp eax, 1
        size_t s_t2 = g_asm.EmitJccShort(0x75);                // jne push_type2
        g_asm.Emit("\x6a\x00", 2);                             // push 0 (arg4 for vt+0x54)
        g_asm.Emit("\x8b\x86\x94\x03\x00\x00", 6);             // mov eax, [esi + 0x394]
        g_asm.Emit("\x8b\x4d\xd4", 3);                         // mov ecx, [ebp - 0x2C]
        g_asm.Emit("\x8b\x11", 2);                             // mov edx, [ecx]
        g_asm.Emit("\x8b\x52\x54", 3);                         // mov edx, [edx + 0x54]
        g_asm.Emit("\x6a\x01", 2);                             // push 1 (open_jump_type=1: 1.0m fwd, -3.0m down Low-Profile drop!)
        g_asm.Jmp(g_base + 0x15DAEB3u);                        // -> add eax, 0x890; ... call vt+0x54 -> vt+0x1C!
        g_asm.PatchRel8(s_t2);
        g_asm.Emit("\x6a\x00", 2);                             // push 0 (arg4 for vt+0x54)
        g_asm.Emit("\x8b\x86\x94\x03\x00\x00", 6);             // mov eax, [esi + 0x394]
        g_asm.Emit("\x8b\x4d\xd4", 3);                         // mov ecx, [ebp - 0x2C]
        g_asm.Emit("\x8b\x11", 2);                             // mov edx, [ecx]
        g_asm.Emit("\x8b\x52\x54", 3);                         // mov edx, [edx + 0x54]
        g_asm.Emit("\x6a\x02", 2);                             // push 2 (open_jump_type=2: 3.0m fwd, -3.0m down medium gap!)
        g_asm.Jmp(g_base + 0x15DAEB3u);                        // -> add eax, 0x890; ... call vt+0x54 -> vt+0x1C!
        g_asm.PatchRel32(s_no_al);
        g_asm.Jmp(g_base + 0x15DAEFDu);                        // Clean dtor (NO push 0!)
        g_asm.PatchRel32(s_n1);
        g_asm.PatchRel32(s_n2);
        g_asm.PatchRel32(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel32(s_m0);
        g_asm.PatchRel32(s_vn);
        g_asm.PatchRel32(s_t0);
        g_asm.Emit("\x6a\x00", 2);                  // push 0 (arg4 for vt+0x54)
        g_asm.Jmp(g_base + 0x15DAEA3u);             // Real vt+0x1C untargeted open jump (open_jump_type=0)!
        WriteHookOrRecord(0x15DAE66u, 8, stub);
    }

    // 133) v4.16 Action 0x3F EnterJumpImpulsion Crouch-Prime Suppress @ +0x15DB9C5 (5B: 8b 17 8b 42 30, player-guarded, 0 relocs)
    //      Kills BOTH the 200ms [ebp-0x13] edge bob loop (+0x15DB92A) AND the 0.18..0.35 light-stick standing jump-prime
    //      trap (+0x15DB8C3 -> +0x15DB992) on passive parkour holds (block_edge_prime_loop_f==1).
    //      Explicit (LT|RT)+A taps (manual_jump_pulse_ticks > 0), Flips/Vaults (trick_driving), Roam, Chase, Combat,
    //      and NPCs all keep block_edge_prime_loop_f==0 -> 100% preserved!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_nb = g_asm.CmpByteAbs(&g_st.block_edge_prime_loop_f, 1, 0x75);  // jne orig
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394] (edx is dead before +0x15DB9C5 / +0x15DBA0E)
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Jmp(g_base + 0x15DBA0Eu);             // Skip Action 0x3F crouch-prime cleanly!
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.PatchRel8(s_nb);
        g_asm.Emit("\x8b\x17\x8b\x42\x30", 5);      // original mov edx, [edi]; mov eax, [edx + 0x30]
        g_asm.Jmp(g_base + 0x15DB9C5u + 5u);
        WriteHookOrRecord(0x15DB9C5u, 5, stub);
    }

    // 134) v4.20 CT #19 Disable Staggered Ledge Grab @ +0x06D1FB7 (6B: 0f 86 a1 01 00 00, player-guarded via [ebp-0x3C]==pEntity)
    //      Prevents Force-Grab / 0x80 dive-catch wall arrivals from triggering ACR's staggered catch (+0x06D215E);
    //      preserves live ecx (=esi for call +0x06B4F20) and EFLAGS (from comiss xmm0, [ebp-0x34]).
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd (preserve CF/ZF from comiss)
        g_asm.Db(0x51);  // push ecx (preserve live this=esi!)
        g_asm.Emit("\x8b\x4d\xc4", 3);                            // mov ecx, [ebp - 0x3C] (entity ptr)
        g_asm.Db(0x3B); g_asm.Db(0x0D); g_asm.Ptr(&g_st.pEntity); // cmp ecx, [g_st.pEntity]
        g_asm.Db(0x59);  // pop ecx (restores ecx, preserves flags from cmp)
        size_t s_np = g_asm.EmitJccShort(0x75);                   // jne orig (NPCs unaffected)
        size_t s_db = g_asm.CmpByteAbs(&g_st.dive_beam_f, 1, 0x74);        // je bypass_stagger
        size_t s_fh = g_asm.CmpByteAbs(&g_st.forced_hang_enable, 1, 0x75); // jne orig
        g_asm.PatchRel8(s_db);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06D1FB7u + 6u);  // +0x06D1FBD: clean two-hand catch!
        g_asm.PatchRel8(s_np);
        g_asm.PatchRel8(s_fh);
        g_asm.Db(0x9D);  // popfd (restores CF/ZF from comiss)
        g_asm.Jcc(0x86, g_base + 0x06D215Eu); // original jbe +0x06D215E (staggered grab)
        g_asm.Jmp(g_base + 0x06D1FB7u + 6u);  // +0x06D1FBD
        WriteHookOrRecord(0x06D1FB7u, 6, stub);
    }

    // 135) v4.21/v4.96: Mid-Air Wall-Slam Rebound Tightening & Grab-Lockout Guard @ +0x16FCDEF
    //      (6B: 84 c0 74 15 8b 07, player-guarded via [esi+0x88]->[+0x0C]==pEntity)
    //      Fast-path jumps to +0x16FCE08 when CanWallRebound returned 0; when 1 for the player,
    //      delegates to ShouldSkipAirWallReboundHelper(HumanInAir* edi, const Vec4* [ebp-0x120]):
    //        - NEVER bounces Ezio 180 deg away or wipes [human+0x219/21A] grabs when ANY grab/catch/dive/vault is active;
    //        - Requires AirWallReboundMinSpeed (6.50 m/s vs vanilla 2.00 m/s) & head-on <= AirWallReboundMaxAngleDeg (25 deg vs 60 deg).
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x84\xc0", 2);                                  // test al, al
        g_asm.Jcc(0x84, g_base + 0x16FCE08u);                       // je +0x16FCE08 (fast-path when CanWallRebound==0)
        g_asm.Db(0x52);                                             // push edx
        g_asm.Emit("\x8b\x96\x88\x00\x00\x00", 6);                  // mov edx, [esi + 0x88] (Human*)
        g_asm.Emit("\x85\xd2", 2);                                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);                     // jz non_player
        g_asm.Emit("\x8b\x52\x0c", 3);                              // mov edx, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);                     // jz non_player
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);   // cmp edx, [g_st.pEntity]
        size_t s_pl = g_asm.EmitJccShort(0x74);                     // je player_path
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.Db(0x5A);                                             // pop edx (non-player!)
        g_asm.Emit("\x8b\x07", 2);                                  // original mov eax, [edi]
        g_asm.Jmp(g_base + 0x16FCDEFu + 6u);                        // resume +0x16FCDF5
        g_asm.PatchRel8(s_pl);
        g_asm.Db(0x5A);                                             // pop edx (player match & al!=0!)
        g_asm.Db(0x51);                                             // push ecx
        g_asm.Db(0x52);                                             // push edx
        g_asm.SaveAllXmm();
        g_asm.Emit("\x8d\x85\xe0\xfe\xff\xff", 6);                  // lea eax, [ebp - 0x120] (const Vec4* wall_normal)
        g_asm.Db(0x50);                                             // push eax (arg2: wall_normal)
        g_asm.Db(0x57);                                             // push edi (arg1: HumanInAir*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldSkipAirWallReboundHelper));
        g_asm.Emit("\x83\xc4\x08", 3);                              // add esp, 8
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                                  // test eax, eax
        g_asm.Db(0x5A);                                             // pop edx (preserves ZF)
        g_asm.Db(0x59);                                             // pop ecx (preserves ZF)
        size_t s_allow = g_asm.EmitJccShort(0x74);                  // jz allow_rebound (eax==0)
        g_asm.Emit("\x31\xc0", 2);                                  // xor eax, eax (al=0 matching vanilla je +0x16FCE08)
        g_asm.Jmp(g_base + 0x16FCE08u);                             // skip DoWallRebound -> +0x16FCE08!
        g_asm.PatchRel8(s_allow);
        g_asm.Emit("\x8b\x07", 2);                                  // original mov eax, [edi]
        g_asm.Jmp(g_base + 0x16FCDEFu + 6u);                        // resume +0x16FCDF5
        WriteHookOrRecord(0x16FCDEFu, 6, stub);
    }

    // 136) v4.28 Pass A: Action 0x58 Low-Profile Short-Hop Distance Force @ +0x15DB779 (7B: 80 b8 30 20 00 00 00, 0 relocs, player-guarded)
    //      Forces Action 0x58's push float arg to fldz (0.0f -> dist = 1.0 + 2.0*speed*0.0 = 1.0m outward, -3.0m down)
    //      when lt_edge_mode==1 (even while HighProfile [eax+0x2030]==1 for jogging/auto-freerun!).
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_lt = g_asm.CmpByteAbs(&g_st.lt_edge_mode, 1, 0x75);  // jne orig
        g_asm.Emit("\x85\xc0", 2);                  // test eax, eax (eax = Human* from +0x15DB773)
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x50\x0c", 3);              // mov edx, [eax + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx (player match!)
        g_asm.Db(0x51);  // push ecx (exact stack slot allocation from +0x15DB780 before fldz!)
        g_asm.Jmp(g_base + 0x15DB783u);             // -> fldz (0.0f = 1.0m Low-Profile short hop-down!)
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_lt);
        g_asm.Emit("\x80\xb8\x30\x20\x00\x00\x00", 7);  // original cmp byte ptr [eax + 0x2030], 0
        g_asm.Jmp(g_base + 0x15DB779u + 7u);            // -> +0x15DB780 (push ecx; jne fld1; fldz)
        WriteHookOrRecord(0x15DB779u, 7, stub);
    }

    // 137) v4.31/v5.04/v6.03: HumanGround HighProfile Drop-Prevent Collision Barrier Bypass @ +0x15DA3A2
    //      (8B: f3 0f 10 85 a0 fe ff ff, 0 relocs, player-guarded via [esi+0x394]->[+0x0C]==pEntity)
    //      - v6.03 (Pass 89): Passive RT keeps vanilla > 5.0m hard-stop barrier ON (stops cleanly at tall drops while
    //        <= 5.0m safe drops stay OFF & Block 1/2 full-reach RT targeted auto-jumps still fire naturally!).
    //        Explicit A/X/LB jump overrides (allow_untargeted_edge_leap_f), LT zero-stall 180 drop-to-hang
    //        (parkour_down_edge_hang_f), LT+A band hops (lt_edge_mode), RB vaults (vault_enable), and Chase
    //        bypass cleanly -> +0x15DA400 (vt+0x70(0) barrier OFF)!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_ch = g_asm.CmpByteAbs(&g_st.active_layer, LAYER_CHASE, 0x74);        // je check_pl_bypass (LT+RT Chase!)
        size_t s_al = g_asm.CmpByteAbs(&g_st.allow_untargeted_edge_leap_f, 1, 0x74);  // je check_pl_bypass (A/X/LB jump override!)
        size_t s_ve = g_asm.CmpByteAbs(&g_st.vault_enable, 1, 0x74);                  // je check_pl_bypass
        size_t s_pd = g_asm.CmpByteAbs(&g_st.parkour_down_edge_hang_f, 1, 0x74);      // je check_pl_bypass (LT zero-stall 180 hang!)
        size_t s_lt = g_asm.CmpByteAbs(&g_st.lt_edge_mode, 0, 0x75);                  // jne check_pl_bypass
        g_asm.Emit("\xf3\x0f\x10\x85\xa0\xfe\xff\xff", 8);  // original movss xmm0, [ebp - 0x160]
        g_asm.Jmp(g_base + 0x15DA3A2u + 8u);                // -> +0x15DA3AA (vanilla comiss xmm0, 5.0f)

        // Player-only bypass check_pl_bypass:
        g_asm.PatchRel8(s_ch);
        g_asm.PatchRel8(s_al);
        g_asm.PatchRel8(s_ve);
        g_asm.PatchRel8(s_pd);
        g_asm.PatchRel8(s_lt);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);  // mov edx, [esi + 0x394] (Human*)
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);              // mov edx, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                  // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);  // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx (player match!)
        g_asm.Jmp(g_base + 0x15DA400u);             // skip barrier -> vt+0x70(0) barrier OFF!
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Emit("\xf3\x0f\x10\x85\xa0\xfe\xff\xff", 8);  // original movss xmm0, [ebp - 0x160]
        g_asm.Jmp(g_base + 0x15DA3A2u + 8u);                // -> +0x15DA3AA (vanilla comiss xmm0, 5.0f)
        WriteHookOrRecord(0x15DA3A2u, 8, stub);
    }

    // 138) v4.33/v4.36/v5.66: Expand Player SM4 Spatial AABB box_max + Bypass 1.30m Envelope Polygon @ +0x154670E
    //      (7B: 0f 29 9d a0 f4 ff ff, 0 relocs, single-shot player-guarded via ApplyPlayerSearchBoxes!)
    //      Covers BOTH Ground Block 1 and HumanNSO::Run (+0x1704604 search_mode=4) on EXPLICIT player commands (A/B/RB/LB):
    //      expands box_max to {0.85/1.10, 4.20/5.40, 2.60/5.60} AND sets [ebp-0x55]=1 (c6 45 ab 01).
    //      Passive LT/RT stays strictly vanilla (2.0m x 1.3m, [ebp-0x55]=0) so stairs/awnings/wall-runs stay smooth!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_exp = g_asm.CmpByteAbs(&g_st.rt_block1_expand_f, 1, 0x75);  // jne orig
        g_asm.MovBytePtrAbs(&g_st.rt_block1_expand_f, 0);                    // single-shot clear!
        g_asm.Emit("\x0f\x10\x1d", 3); g_asm.Ptr(&g_st.rt_block1_box_max);   // movups xmm3, [g_st.rt_block1_box_max]
        g_asm.Emit("\xc6\x45\xab\x01", 4);                                   // mov byte ptr [ebp - 0x55], 1 (bypass 1.30m polygon!)
        g_asm.PatchRel8(s_exp);
        g_asm.Emit("\x0f\x29\x9d\xa0\xf4\xff\xff", 7);                       // original movaps [ebp - 0xb60], xmm3
        g_asm.Jmp(g_base + 0x154670Eu + 7u);
        WriteHookOrRecord(0x154670Eu, 7, stub);
    }

    // 139) v4.34: Unlock Multi-Candidate Collection in Player RT Block 1 @ +0x1547621
    //      (6B: 0f 84 af 0a 00 00, 0 relocs, single-shot player-guarded via GetGroundQueryOriginHelper!)
    //      HumanGround::Update Block 1 (+0x15DAA9A) pushes arg7=0 ([ebx+0x34]=0), making +0x1547621 je +0x15480D6
    //      skip the ENTIRE multi-candidate loop (+0x1547627..+0x15480D6) so Block 1 ALWAYS returned cands=1 (Step 1 alone!).
    //      Skipping that branch for player RT Block 1 collects Step 1 + Step 2 together (identical to Block 2 & HumanNSO::Run!).
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd (preserve ZF from +0x154761D cmp byte ptr [ebx+0x34], 0!)
        size_t s_m = g_asm.CmpByteAbs(&g_st.rt_block1_multi_f, 1, 0x75);  // jne orig
        g_asm.MovBytePtrAbs(&g_st.rt_block1_multi_f, 0);                  // single-shot clear!
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x1547621u + 6u);                              // fall through -> +0x1547627 multi-cand loop!
        g_asm.PatchRel8(s_m);
        g_asm.Db(0x9D);  // popfd (restore original ZF!)
        g_asm.Jcc(0x84, g_base + 0x15480D6u);                             // original je +0x15480D6
        g_asm.Jmp(g_base + 0x1547621u + 6u);
        WriteHookOrRecord(0x1547621u, 6, stub);
    }

    // 140) v4.34/v4.37: Expand Player SM0 AABB box_min (CAM_BAND_DOWN z=-9.0m / CAM_BAND_UP y=0.08m) + [ebp-0x55]=1 @ +0x1546836
    //      (7B: 0f 29 9d 70 f5 ff ff, 0 relocs, player-guarded: inline single-shot + hang origin-match fallback for 0x16FEC2E!)
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_dn = g_asm.CmpByteAbs(&g_st.down_box_expand_f, 1, 0x75);  // jne check_hang
        g_asm.MovBytePtrAbs(&g_st.down_box_expand_f, 0);                   // single-shot clear!
        g_asm.Emit("\x0f\x10\x1d", 3); g_asm.Ptr(&g_st.down_box_min);      // movups xmm3, [g_st.down_box_min]
        g_asm.Emit("\xc6\x45\xab\x01", 4);                                 // mov byte ptr [ebp - 0x55], 1
        g_asm.Db(0xE9); size_t j_done = g_asm.pos; g_asm.Dd(0);            // jmp orig_store
        g_asm.PatchRel8(s_dn);
        size_t s_nh = g_asm.CmpByteAbsRel32(&g_st.hang_sm0_box_f, 1, 0x85);// jne orig_store
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x00", 2);                                         // push 0 (is_max=0)
        g_asm.Db(0x53);                                                    // push ebx ([ebx+0x3C]==Entity* exact player guard!)
        g_asm.Call(reinterpret_cast<uintptr_t>(&PrepareSearchMode0BoxHelper));
        g_asm.Emit("\x83\xc4\x08", 3);                                     // add esp, 8
        g_asm.Emit("\xa2", 1); g_asm.Ptr(&g_st.sm0_box_hit_f);             // mov [g_st.sm0_box_hit_f], al
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Db(0x9D);  // popfd
        size_t s_miss = g_asm.CmpByteAbs(&g_st.sm0_box_hit_f, 1, 0x75);    // jne orig_store
        g_asm.Emit("\x0f\x10\x1d", 3); g_asm.Ptr(&g_st.sm0_box_tmp);       // movups xmm3, [g_st.sm0_box_tmp]
        g_asm.Emit("\xc6\x45\xab\x01", 4);                                 // mov byte ptr [ebp - 0x55], 1
        g_asm.PatchRel32(j_done);
        g_asm.PatchRel32(s_nh);
        g_asm.PatchRel8(s_miss);
        g_asm.Emit("\x0f\x29\x9d\x70\xf5\xff\xff", 7);                     // original movaps [ebp - 0xa90], xmm3
        g_asm.Jmp(g_base + 0x1546836u + 7u);
        WriteHookOrRecord(0x1546836u, 7, stub);
    }

    // 141) v4.34/v4.36: Expand Player CAM_BAND_DOWN Depth AABB box_min.z + Bypass -5.0m Polygon (search_mode==1/2, LT DOWN) @ +0x1546921
    //      (7B: 0f 29 a5 d0 fa ff ff, 0 relocs, single-shot player-guarded!)
    //      Mirrors #140 for Low-Profile search_mode=1 (used by LT + CAM_BAND_DOWN) so LT steep look-down also sees below -5.0m.
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_dn = g_asm.CmpByteAbs(&g_st.down_box_expand_f, 1, 0x75);  // jne orig
        g_asm.MovBytePtrAbs(&g_st.down_box_expand_f, 0);                   // single-shot clear!
        g_asm.Emit("\x0f\x10\x25", 3); g_asm.Ptr(&g_st.down_box_min);      // movups xmm4, [g_st.down_box_min]
        g_asm.Emit("\xc6\x45\xab\x01", 4);                                 // mov byte ptr [ebp - 0x55], 1 (bypass -5.0m polygon!)
        g_asm.PatchRel8(s_dn);
        g_asm.Emit("\x0f\x29\xa5\xd0\xfa\xff\xff", 7);                     // original movaps [ebp - 0x530], xmm4
        g_asm.Jmp(g_base + 0x1546921u + 7u);
        WriteHookOrRecord(0x1546921u, 7, stub);
    }

    // 142) v4.37: Expand Player CAM_BAND_UP SM0 AABB box_max.z (+3.0m -> +4.45m) + [ebp-0x55]=1 @ +0x1546873
    //      (7B: 0f 29 9d 20 f8 ff ff, 0 relocs, player-guarded: inline single-shot + hang origin-match fallback for 0x16FEC2E!)
    //      Unlocks close high overhead swing bars & swing-to-swing jumps (+3.0..+4.25m) on Ground/NSO/Wall/Swing!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_up = g_asm.CmpByteAbs(&g_st.up_box_expand_f, 1, 0x75);    // jne check_hang
        g_asm.MovBytePtrAbs(&g_st.up_box_expand_f, 0);                     // single-shot clear!
        g_asm.Emit("\x0f\x10\x1d", 3); g_asm.Ptr(&g_st.up_box_max);        // movups xmm3, [g_st.up_box_max]
        g_asm.Emit("\xc6\x45\xab\x01", 4);                                 // mov byte ptr [ebp - 0x55], 1
        g_asm.Db(0xE9); size_t j_done = g_asm.pos; g_asm.Dd(0);            // jmp orig_store
        g_asm.PatchRel8(s_up);
        size_t s_nh = g_asm.CmpByteAbsRel32(&g_st.hang_sm0_box_f, 1, 0x85);// jne orig_store
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x01", 2);                                         // push 1 (is_max=1)
        g_asm.Db(0x53);                                                    // push ebx ([ebx+0x3C]==Entity* exact player guard!)
        g_asm.Call(reinterpret_cast<uintptr_t>(&PrepareSearchMode0BoxHelper));
        g_asm.Emit("\x83\xc4\x08", 3);                                     // add esp, 8
        g_asm.Emit("\xa2", 1); g_asm.Ptr(&g_st.sm0_box_hit_f);             // mov [g_st.sm0_box_hit_f], al
        g_asm.RestoreAllXmm();
        g_asm.Db(0x61);  // popad
        g_asm.Db(0x9D);  // popfd
        size_t s_miss = g_asm.CmpByteAbs(&g_st.sm0_box_hit_f, 1, 0x75);    // jne orig_store
        g_asm.Emit("\x0f\x10\x1d", 3); g_asm.Ptr(&g_st.sm0_box_tmp);       // movups xmm3, [g_st.sm0_box_tmp]
        g_asm.Emit("\xc6\x45\xab\x01", 4);                                 // mov byte ptr [ebp - 0x55], 1
        g_asm.PatchRel32(j_done);
        g_asm.PatchRel32(s_nh);
        g_asm.PatchRel8(s_miss);
        g_asm.Emit("\x0f\x29\x9d\x20\xf8\xff\xff", 7);                     // original movaps [ebp - 0x7e0], xmm3
        g_asm.Jmp(g_base + 0x1546873u + 7u);
        WriteHookOrRecord(0x1546873u, 7, stub);
    }

    // 145) v4.47 Pass 2: HumanGround::Update Haybale Flip Priority @ +0x15DAC90 (6B: 0f 85 c8 00 00 00, 0 relocs)
    //      Vanilla skips the vt+0x5C haystack scan whenever FindBestParkourTarget found a normal target (eax != -1).
    //      When a Flip is armed (flip_haybale_priority_f==1) on the player, fall through into the native vt+0x5C
    //      haystack scanner FIRST: if a 0x0800 haybale is in view/range it commits 0x0800; if none is found,
    //      +0x15DAD4F destroys the haystack query and lands cleanly at +0x15DAD5E with [ebp-0x18] intact!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Jcc(0x84, g_base + 0x15DAC96u);                               // eax == -1 -> original fallthrough (haystack scan)
        size_t s_flp = g_asm.CmpByteAbs(&g_st.flip_haybale_priority_f, 1, 0x75);  // jne orig_taken
        g_asm.Db(0x52);                                                     // push edx
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);                          // mov edx, [esi + 0x394] (Human*)
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);                                      // mov edx, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);           // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.Jmp(g_base + 0x15DAC96u);                                     // Flip armed -> run native vt+0x5C haystack scan first!
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.PatchRel8(s_flp);
        g_asm.Jmp(g_base + 0x15DAD5Eu);                                     // original jne +0x15DAD5E
        WriteHookOrRecord(0x15DAC90u, 6, stub);
    }

    // 146) v4.47 Pass 2 + v5.11: HumanNSO::Run Direct Close-Obstacle Vault & Haybale Flip Priority @ +0x1704A37 (5B: 83 f8 ff 74 52, 0 relocs)
    //      - v5.11: When rt_vault_convert_f==1, enters HumanVault (State 7) directly via TryDirectNsoCandVaultHelper & exits via +0x1704A52!
    //      - When a Flip is armed on a beam/parapet run and a normal target was also found (eax != -1),
    //        invoke native HumanNSO::TryHaystackJump (+0x1702E30, __thiscall ret 0x18) first.
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x83\xf8\xff", 3);                                      // original cmp eax, -1
        g_asm.Jcc(0x84, g_base + 0x1704A8Eu);                               // original je +0x1704A8E
        size_t s_not_nv = g_asm.CmpByteAbsRel32(&g_st.rt_vault_convert_f, 1, 0x85);
        g_asm.Db(0x50);                                                     // push eax (save winner idx)
        g_asm.Db(0x51);                                                     // push ecx
        g_asm.Db(0x52);                                                     // push edx
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x01", 2);                                          // push 1 (is_run=1)
        g_asm.Db(0x50);                                                     // push eax (win_idx)
        g_asm.Db(0x55);                                                     // push ebp
        g_asm.Db(0x56);                                                     // push esi
        g_asm.Call(reinterpret_cast<uintptr_t>(&TryDirectNsoCandVaultHelper));
        g_asm.Emit("\x83\xc4\x10", 3);                                      // add esp, 16
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax
        g_asm.Db(0x5A);                                                     // pop edx (preserves ZF)
        g_asm.Db(0x59);                                                     // pop ecx (preserves ZF)
        g_asm.Db(0x58);                                                     // pop eax (preserves ZF)
        g_asm.Jcc(0x85, g_base + 0x1704A52u);                               // jne +0x1704A52 (clean all 3 SEH objects & return!)
        g_asm.PatchRel32(s_not_nv);
        size_t s_flp = g_asm.CmpByteAbs(&g_st.flip_haybale_priority_f, 1, 0x75);
        g_asm.Emit("\x83\x7d\x80\x01", 4);                                  // cmp dword ptr [ebp - 0x80], 1
        size_t s_m1 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x52);                                                     // push edx
        g_asm.Emit("\x8b\x96\xf4\x00\x00\x00", 6);                          // mov edx, [esi + 0xF4] (Human*)
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);                                      // mov edx, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);           // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.Db(0x50);                                                     // push eax (save winner idx)
        g_asm.Emit("\x8b\x55\xe0", 3);                                      // mov edx, [ebp - 0x20]
        g_asm.Emit("\x8b\x45\xd8", 3);                                      // mov eax, [ebp - 0x28]
        g_asm.Emit("\x8d\x8d\x70\xff\xff\xff", 6);                          // lea ecx, [ebp - 0x90]
        g_asm.Db(0x51);                                                     // push ecx
        g_asm.Emit("\x8b\x4d\xe8", 3);                                      // mov ecx, [ebp - 0x18]
        g_asm.Db(0x52);                                                     // push edx
        g_asm.Db(0x50);                                                     // push eax
        g_asm.Db(0x57);                                                     // push edi
        g_asm.Db(0x51);                                                     // push ecx
        g_asm.Emit("\x6a\x01", 2);                                          // push 1
        g_asm.Emit("\x8b\xce", 2);                                          // mov ecx, esi
        g_asm.Call(g_base + 0x1702E30u);                                    // HumanNSO::TryHaystackJump
        g_asm.Emit("\x84\xc0", 2);                                          // test al, al
        size_t s_miss = g_asm.EmitJccShort(0x74);                           // jz restore_eax
        g_asm.Emit("\x83\xc4\x04", 3);                                      // add esp, 4 (discard saved eax)
        g_asm.Jmp(g_base + 0x1704A52u);                                     // clean all 3 SEH objects & return
        g_asm.PatchRel8(s_miss);
        g_asm.Db(0x58);                                                     // pop eax (restore winner idx)
        g_asm.Jmp(g_base + 0x1704A3Cu);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.PatchRel8(s_flp);
        g_asm.PatchRel8(s_m1);
        g_asm.Jmp(g_base + 0x1704A3Cu);
        WriteHookOrRecord(0x1704A37u, 5, stub);
    }

    // 147) v4.47 Pass 2 + v5.11: HumanNSO::Idle Direct Close-Obstacle Vault & Haybale Flip Priority @ +0x17065E3 (6B: 0f 84 9b 00 00 00, 0 relocs)
    //      - v5.11: When rt_vault_convert_f==1, enters HumanVault (State 7) directly via TryDirectNsoCandVaultHelper & exits via +0x1706670!
    //      - Mirror of #146 for perched/idle NSO (beams, chimneys, viewpoints).
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Jcc(0x84, g_base + 0x1706684u);                               // original je +0x1706684 (eax == -1)
        size_t s_not_nv = g_asm.CmpByteAbsRel32(&g_st.rt_vault_convert_f, 1, 0x85);
        g_asm.Db(0x50);                                                     // push eax (save winner idx)
        g_asm.Db(0x51);                                                     // push ecx
        g_asm.Db(0x52);                                                     // push edx
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x00", 2);                                          // push 0 (is_run=0)
        g_asm.Db(0x50);                                                     // push eax (win_idx)
        g_asm.Db(0x55);                                                     // push ebp
        g_asm.Db(0x56);                                                     // push esi
        g_asm.Call(reinterpret_cast<uintptr_t>(&TryDirectNsoCandVaultHelper));
        g_asm.Emit("\x83\xc4\x10", 3);                                      // add esp, 16
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax
        g_asm.Db(0x5A);                                                     // pop edx (preserves ZF)
        g_asm.Db(0x59);                                                     // pop ecx (preserves ZF)
        g_asm.Db(0x58);                                                     // pop eax (preserves ZF)
        g_asm.Jcc(0x85, g_base + 0x1706670u);                               // jne +0x1706670 (clean [ebp-0x30] & return!)
        g_asm.PatchRel32(s_not_nv);
        size_t s_flp = g_asm.CmpByteAbs(&g_st.flip_haybale_priority_f, 1, 0x75);
        g_asm.Emit("\x83\xbd\x34\xff\xff\xff\x01", 7);                      // cmp dword ptr [ebp - 0xCC], 1
        size_t s_m1 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x52);                                                     // push edx
        g_asm.Emit("\x8b\x96\xf4\x00\x00\x00", 6);                          // mov edx, [esi + 0xF4] (Human*)
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);                                      // mov edx, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);           // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.Emit("\x8b\x55\xe8", 3);                                      // mov edx, [ebp - 0x18]
        g_asm.Emit("\x8b\x45\xd8", 3);                                      // mov eax, [ebp - 0x28]
        g_asm.Emit("\x8d\x8d\x10\xff\xff\xff", 6);                          // lea ecx, [ebp - 0xF0]
        g_asm.Db(0x51);                                                     // push ecx
        g_asm.Emit("\x8b\x4d\xe0", 3);                                      // mov ecx, [ebp - 0x20]
        g_asm.Db(0x52);                                                     // push edx
        g_asm.Db(0x50);                                                     // push eax
        g_asm.Db(0x57);                                                     // push edi
        g_asm.Db(0x51);                                                     // push ecx
        g_asm.Emit("\x6a\x00", 2);                                          // push 0
        g_asm.Emit("\x8b\xce", 2);                                          // mov ecx, esi
        g_asm.Call(g_base + 0x1702E30u);                                    // HumanNSO::TryHaystackJump
        g_asm.Emit("\x84\xc0", 2);                                          // test al, al
        g_asm.Jcc(0x85, g_base + 0x1706670u);                               // jne +0x1706670 (clean [ebp-0x30] & return)
        g_asm.Jmp(g_base + 0x17065E9u);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.PatchRel8(s_flp);
        g_asm.PatchRel8(s_m1);
        g_asm.Jmp(g_base + 0x17065E9u);
        WriteHookOrRecord(0x17065E3u, 6, stub);
    }

    // 148) v4.47 Pass 2: Human::CommitHaystackTarget Latch @ +0x1333320 (7B: 55 8b ec 56 57 8b f9, 0 relocs)
    //      Universal latch covering all 5 haystack launchers (Ground, NSO, Swing Bar, Wall Hang, Air):
    //      sets g_st.haybale_arc_latch_ticks = 12 for the player so SyncArcFlipDurationHelper never treats a
    //      committed 0x0800 haystack drop as untargeted open air!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x85\xc9", 2);                                          // test ecx, ecx (Human*)
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x50);                                                     // push eax
        g_asm.Emit("\x8b\x41\x0c", 3);                                      // mov eax, [ecx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);           // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.haybale_arc_latch_ticks, 12);             // latch committed haystack arc!
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);                                                     // pop eax
        g_asm.PatchRel8(s_n1);
        g_asm.Emit("\x55\x8b\xec\x56\x57\x8b\xf9", 7);                      // original prologue (7B)
        g_asm.Jmp(g_base + 0x1333320u + 7u);
        WriteHookOrRecord(0x1333320u, 7, stub);
    }

    // 149) v4.51 A3: Crouch Wall-Hang Gate #1 On-Wall Step Style @ +0x16FE50B (6B: 38 81 30 20 00 00, 0 relocs)
    //      ecx = Human*, eax = 0; original cmp byte ptr [ecx+0x2030], al -> ZF=1 pushes 0 (single-step), ZF=0 pushes 1 (big reach).
    //      When player + g_st.lt_single_step_climb_f == 1 (LT on wall), force ZF=1 (cmp al, al) -> true single-step climb!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_off = g_asm.CmpByteAbs(&g_st.lt_single_step_climb_f, 1, 0x75);  // jne orig
        g_asm.Emit("\x85\xc9", 2);                                               // test ecx, ecx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x52);                                                          // push edx
        g_asm.Emit("\x8b\x51\x0c", 3);                                           // mov edx, [ecx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                               // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);                // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);                                                          // pop edx
        g_asm.Emit("\x38\xc0", 2);                                               // cmp al, al -> ZF=1 cleanly (push 0 single-step!)
        g_asm.Jmp(g_base + 0x16FE50Bu + 6u);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                          // pop edx
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_off);
        g_asm.Emit("\x38\x81\x30\x20\x00\x00", 6);                               // orig cmp byte ptr [ecx + 0x2030], al
        g_asm.Jmp(g_base + 0x16FE50Bu + 6u);
        WriteHookOrRecord(0x16FE50Bu, 6, stub);
    }

    // 150) v4.51 A3: Stand Wall-Hang Gate #1 On-Wall Step Style @ +0x1700094 (7B: 0f b6 b8 30 20 00 00, 0 relocs)
    //      eax = Human*; original movzx edi, byte ptr [eax+0x2030] -> neg/sbb/and 0x29 (0x00 single-step vs 0x29 big reach).
    //      When player + g_st.lt_single_step_climb_f == 1 (LT on wall), force edi=0 -> true single-step climb!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                          // pushfd
        size_t s_off = g_asm.CmpByteAbs(&g_st.lt_single_step_climb_f, 1, 0x75);  // jne orig
        g_asm.Emit("\x85\xc0", 2);                                               // test eax, eax
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x52);                                                          // push edx
        g_asm.Emit("\x8b\x50\x0c", 3);                                           // mov edx, [eax + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                               // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);                // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);                                                          // pop edx
        g_asm.Emit("\x33\xff", 2);                                               // xor edi, edi (single-step 0x00!)
        g_asm.Db(0x9D);                                                          // popfd
        g_asm.Jmp(g_base + 0x1700094u + 7u);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                          // pop edx
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_off);
        g_asm.Db(0x9D);                                                          // popfd
        g_asm.Emit("\x0f\xb6\xb8\x30\x20\x00\x00", 7);                           // orig movzx edi, byte ptr [eax + 0x2030]
        g_asm.Jmp(g_base + 0x1700094u + 7u);
        WriteHookOrRecord(0x1700094u, 7, stub);
    }

    // 151 & 152) v4.51 A3: Crouch (+0x16FEB3B -> skip +0x16FED9D) & Stand (+0x17005B5 -> skip +0x1700793)
    //      Gate #3 Literal Wall Eject OFF Wall (7B: 80 b9 2a 20 00 00 00, 0 relocs).
    //      Strictly gated on g_st.wall_eject_armed_f == 1 in Parkour/Flip/Vault (v4_vanilla_target_f == 0):
    //      sustained RT/LT climb sticks NEVER accidentally eject off the wall or fire blind 0x01157C6B leaps;
    //      ONLY calibrated 3-signal stick flicks, explicit A press/tap/hold, or wall tricks open Gate #3!
    auto EmitWallEjectGate3Hook = [&](uint32_t rva, uint32_t skip_target) {
        uintptr_t stub = g_asm.Cur();
        size_t s_van = g_asm.CmpByteAbs(&g_st.v4_vanilla_target_f, 0, 0x75);     // jne orig (Roam/Combat/Chase untouched)
        size_t s_arm = g_asm.CmpByteAbs(&g_st.wall_eject_armed_f, 0, 0x75);      // jne orig (armed -> run native wall eject!)
        g_asm.Emit("\x85\xc9", 2);                                               // test ecx, ecx (Human*)
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x52);                                                          // push edx
        g_asm.Emit("\x8b\x51\x0c", 3);                                           // mov edx, [ecx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                               // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);                // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);                                                          // pop edx
        g_asm.Emit("\xc6\x81\x2a\x20\x00\x00\x00", 7);                           // v4.51g: flush stale [Human+0x202A]=0 (zero 18-frame bleed!)
        g_asm.Jmp(g_base + skip_target);                                         // unarmed -> skip literal off-wall eject!
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                          // pop edx
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_arm);
        g_asm.PatchRel8(s_van);
        g_asm.Emit("\x80\xb9\x2a\x20\x00\x00\x00", 7);                           // orig cmp byte ptr [ecx + 0x202a], 0
        g_asm.Jmp(g_base + rva + 7u);
        WriteHookOrRecord(rva, 7, stub);
    };
    EmitWallEjectGate3Hook(0x16FEB3Bu, 0x16FED9Du);
    EmitWallEjectGate3Hook(0x17005B5u, 0x1700793u);

    // 175 & 176) v5.15/v5.63/v6.03: Crouch (+0x16FED33 -> +0x16FED6B) & Stand (+0x170073D -> +0x1700775) HumanHang Gate #3
    //      Height-Safe & Look-Gated Untargeted Open Wall-Eject Gates (5B each, 0 relocs, player-guarded).
    //      When SolveParkourTarget returns -1, calls ShouldAllowOpenWallEjectHelper(&[ebp - dir_neg_off]):
    //        - X Freeform / LB Flip -> always allowed.
    //        - A / off-wall flick -> allowed ONLY when looking outward & Havok fn_drop confirms safe ground <= WallEjectMaxGroundDrop!
    //        - High up / abyss / blind behind-back -> skip vt+0x54->vt+0x1C cleanly (stay on wall, zero death ejects!).
    auto EmitWallEjectFgOpenGateHook = [&](uint32_t rva, uint32_t dtor_exit, uint8_t human_off, uint8_t dir_neg_off, const char* orig_bytes, size_t orig_len) {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                          // pushfd
        size_t s_van = g_asm.CmpByteAbsRel32(&g_st.v4_vanilla_target_f, 0, 0x85);// jne orig (Roam/Combat/Chase untouched)
        g_asm.Db(0x50);                                                          // push eax
        g_asm.Db(0x8B); g_asm.Db(0x46); g_asm.Db(human_off);                     // mov eax, [esi + human_off] (Human*)
        g_asm.Emit("\x85\xc0", 2);                                               // test eax, eax
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_n1 = g_asm.pos; g_asm.Dd(0);    // je orig_pop
        g_asm.Emit("\x8b\x40\x0c", 3);                                           // mov eax, [eax + 0x0C] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);                // cmp eax, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ne = g_asm.pos; g_asm.Dd(0);    // jne orig_pop
        g_asm.Db(0x58);                                                          // pop eax (restore eax before pushad)
        g_asm.Db(0x60);                                                          // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x8D); g_asm.Db(0x85); g_asm.Dd(static_cast<uint32_t>(-static_cast<int32_t>(dir_neg_off)));  // lea eax, [ebp - dir_neg_off]
        g_asm.Db(0x50);                                                          // push eax (arg1: const Vec4* eject_dir)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldAllowOpenWallEjectHelper));
        g_asm.Emit("\x83\xc4\x04", 3);                                           // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                                               // test eax, eax
        g_asm.Db(0x61);                                                          // popad (preserves ZF!)
        size_t s_allow = g_asm.EmitJccShort(0x75);                               // jnz orig (eax != 0 -> allow eject!)
        g_asm.Db(0x9D);                                                          // popfd
        g_asm.Jmp(g_base + dtor_exit);                                           // Clean SEH=1 vector dtor + stay on wall!
        g_asm.PatchRel32(s_n1);
        g_asm.PatchRel32(s_ne);
        g_asm.Db(0x58);                                                          // pop eax
        g_asm.PatchRel32(s_van);
        g_asm.PatchRel8(s_allow);
        g_asm.Db(0x9D);                                                          // popfd
        g_asm.Emit(orig_bytes, orig_len);
        g_asm.Jmp(g_base + rva + static_cast<uint32_t>(orig_len));
        WriteHookOrRecord(rva, orig_len, stub);
    };
    EmitWallEjectFgOpenGateHook(0x16FED33u, 0x16FED6Bu, 0x10u, 0x80u, "\x8b\x4d\xe8\x8b\x11", 5);  // Crouch: mov ecx,[ebp-0x18]; mov edx,[ecx]
    EmitWallEjectFgOpenGateHook(0x170073Du, 0x1700775u, 0x08u, 0x60u, "\x8b\x17\x8b\x52\x54", 5);  // Stand:  mov edx,[edi]; mov edx,[edx+0x54]

    // 153) v4.51e: Crouch HumanHang HangController Climb Suppress @ +0x16FE694 (5B: f3 0f 10 45 d0, 0 relocs)
    //      When player + wall_bypass_climb_f==1 (armed off-wall eject or 1-frame sharp rising-edge pre-flick),
    //      jump to native idle-stick zero-climb branch (+0x16FE6DA -> HangController->vt[0x04](0.0f)) while leaving
    //      [ebp-0x30] (stick_mag) & [ebp-0xf0] (world-space camera-relative stick) 100% intact for Gate #3!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_van = g_asm.CmpByteAbs(&g_st.v4_vanilla_target_f, 0, 0x75);  // jne orig
        size_t s_byp = g_asm.CmpByteAbs(&g_st.wall_bypass_climb_f, 0, 0x74);  // je orig
        g_asm.Db(0x50);                                                       // push eax
        g_asm.Emit("\x8b\x46\x10", 3);                                        // mov eax, [esi + 0x10] (Human*)
        g_asm.Emit("\x85\xc0", 2);                                            // test eax, eax
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x0c", 3);                                        // mov eax, [eax + 0x0C] (Entity*)
        g_asm.Emit("\x85\xc0", 2);                                            // test eax, eax
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);             // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x58);                                                       // pop eax
        g_asm.Jmp(g_base + 0x16FE6DAu);                                       // zero-climb branch!
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);                                                       // pop eax
        g_asm.PatchRel8(s_byp);
        g_asm.PatchRel8(s_van);
        g_asm.Emit("\xf3\x0f\x10\x45\xd0", 5);                                // orig movss xmm0, [ebp - 0x30]
        g_asm.Jmp(g_base + 0x16FE694u + 5u);
        WriteHookOrRecord(0x16FE694u, 5, stub);
    }

    // 154) v4.51e: Stand HumanHang HangController Climb Suppress @ +0x1700171 (6B: 8b 4d e8 d9 45 cc, 0 relocs)
    //      When player + wall_bypass_climb_f==1, zeroes climb speed [ebp-0x34] and screen-space wall climb dir
    //      [ebp-0x80..0x74] while preserving [ebp-0x24] (stick_mag) & [ebp-0xb0] (world-space camera-relative stick)!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_van = g_asm.CmpByteAbs(&g_st.v4_vanilla_target_f, 0, 0x75);  // jne orig
        size_t s_byp = g_asm.CmpByteAbs(&g_st.wall_bypass_climb_f, 0, 0x74);  // je orig
        g_asm.Db(0x50);                                                       // push eax
        g_asm.Emit("\x8b\x46\x08", 3);                                        // mov eax, [esi + 0x08] (Human*)
        g_asm.Emit("\x85\xc0", 2);                                            // test eax, eax
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x0c", 3);                                        // mov eax, [eax + 0x0C] (Entity*)
        g_asm.Emit("\x85\xc0", 2);                                            // test eax, eax
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);             // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\x33\xc0", 2);                                            // xor eax, eax
        g_asm.Emit("\x89\x45\xcc", 3);                                        // mov [ebp - 0x34], eax (climb speed = 0)
        g_asm.Emit("\x89\x45\x80", 3);                                        // mov [ebp - 0x80], eax (wall climb dir = 0)
        g_asm.Emit("\x89\x45\x84", 3);                                        // mov [ebp - 0x7c], eax
        g_asm.Emit("\x89\x45\x88", 3);                                        // mov [ebp - 0x78], eax
        g_asm.Emit("\x89\x45\x8c", 3);                                        // mov [ebp - 0x74], eax
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);                                                       // pop eax
        g_asm.PatchRel8(s_byp);
        g_asm.PatchRel8(s_van);
        g_asm.Emit("\x8b\x4d\xe8\xd9\x45\xcc", 6);                            // orig mov ecx, [ebp-0x18]; fld [ebp-0x34]
        g_asm.Jmp(g_base + 0x1700171u + 6u);
        WriteHookOrRecord(0x1700171u, 6, stub);
    }

    // 155..158) v4.51e: Pre-Gate-3 WallHang On-Wall Climb/Mantle/Shimmy/Corner Bypass Hooks (0 relocs each)
    //      Bypasses 0x133EB10 (screen-space wall climb), 0x133ED20 (mantle/transfer), 0x1338220 (same-wall climb-jump),
    //      and 0x133F0E0 (corner/adjacent step) strictly when player + v4_vanilla_target_f==0 + wall_bypass_climb_f==1
    //      so looking behind Ezio + flicking UP (0,+1) and sideways flicks NEVER get hijacked before Gate #3!
    auto EmitWallClimbFuncBypassHook = [&](uint32_t rva, const char* orig6, uint16_t ret_bytes) {
        uintptr_t stub = g_asm.Cur();
        size_t s_van = g_asm.CmpByteAbs(&g_st.v4_vanilla_target_f, 0, 0x75);  // jne orig
        size_t s_byp = g_asm.CmpByteAbs(&g_st.wall_bypass_climb_f, 0, 0x74);  // je orig
        g_asm.Emit("\x85\xc9", 2);                                            // test ecx, ecx (Human*)
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x41\x0c", 3);                                        // mov eax, [ecx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xc0", 2);                                            // test eax, eax
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);             // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\x33\xc0", 2);                                            // xor eax, eax (return false!)
        g_asm.Db(0xC2);                                                       // ret imm16
        g_asm.Db(static_cast<uint8_t>(ret_bytes & 0xFFu));
        g_asm.Db(static_cast<uint8_t>((ret_bytes >> 8) & 0xFFu));
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.PatchRel8(s_byp);
        g_asm.PatchRel8(s_van);
        g_asm.Emit(orig6, 6);
        g_asm.Jmp(g_base + rva + 6u);
        WriteHookOrRecord(rva, 6, stub);
    };
    EmitWallClimbFuncBypassHook(0x133EB10u, "\x55\x8b\xec\x83\xec\x18", 0x14u); // #155 On-wall climb/handhold trigger
    EmitWallClimbFuncBypassHook(0x133ED20u, "\x53\x8b\xdc\x83\xec\x08", 0x24u); // #156 Pre-Gate-3 wall mantle/transfer
    EmitWallClimbFuncBypassHook(0x1338220u, "\x53\x8b\xdc\x83\xec\x08", 0x2Cu); // #157 Pre-Gate-3 same-wall climb-jump
    EmitWallClimbFuncBypassHook(0x133F0E0u, "\x53\x8b\xdc\x83\xec\x08", 0x1Cu); // #158 Pre-Gate-3 wall corner/adjacent step

    // =========================================================================
    // v4.55 Pass A: 12 verified ASLR-safe Native 2-Phase 0x02 Passover Hub hooks
    // (#159..#170, total 170/170 sites)
    // =========================================================================

    // #159 Action 8 Hub Gate @ +0x16FEFDD (8B: 84 c0 0f 84 8f 00 00 00 -> test al, al; je +0x16FF074)
    // v5.32 (Pure Design 2): ZERO VAULT_EXIT_ARC and ZERO mid-vault perch cut!
    // Action 8 ONLY runs for fresh manual Jump Intercept / RT Carry (vault_jump_interrupt_f==1).
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        // 1) Hold B / Stick-Release Hang (entry or 180 back-lip hang) -> skip Action 8 immediately
        size_t s_not_180 = g_asm.CmpByteAbs(&g_st.force_outer_hang_180_f, 1, 0x75);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x16FF074u);
        g_asm.PatchRel8(s_not_180);
        // 2) Pure Design 2 Gate: Strictly fresh manual Jump Intercept / RT Carry ONLY!
        size_t s_allow_ji  = g_asm.CmpByteAbs(&g_st.vault_jump_interrupt_f, 1, 0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x16FF074u);
        g_asm.PatchRel8(s_allow_ji);
        // Freeform X Jump Intercept skips target solve straight to real open jump synthesis
        size_t s_ff_go = g_asm.CmpByteAbs(&g_st.freeform_enable, 1, 0x74);
        // Targeted Jump Intercept: if al != 0 proceed to SolveParkourTarget (+0x16FEFE5)
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x84\xc0", 2);  // test al, al
        g_asm.Jcc(0x85, g_base + 0x16FEFDD + 8);  // jne +0x16FEFE5
        g_asm.Db(0x9C);  // pushfd
        g_asm.PatchRel8(s_ff_go);
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x01", 2);  // push 1 (call_mode=1: jump_cut / double_kong)
        g_asm.Db(0x55);  // push ebp
        g_asm.Db(0x57);  // push edi
        g_asm.Call(reinterpret_cast<uintptr_t>(&EvaluateVaultHubExitHelper));
        g_asm.Emit("\x83\xc4\x0c", 3);  // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);  // test eax, eax
        g_asm.Db(0x5A);  // pop edx (preserves ZF)
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        size_t s_no_synth = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Db(0xB8); g_asm.Ptr(&g_vault_open_cand[0]);  // mov eax, &g_vault_open_cand
        g_asm.Emit("\xb9\x01\x00\x00\x00", 5);             // mov ecx, 1 (HumanInAir real jump launch!)
        g_asm.Jmp(g_base + 0x16FF048u);
        g_asm.PatchRel8(s_no_synth);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x16FF074u);
        WriteHookOrRecord(0x16FEFDD, 8, stub);
    }

    // #160 Action 8 Post-Solve == -1 Open-Space / Freeform / Jump-Interrupt Router @ +0x16FF03A (5B: 83 f8 ff 74 35)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x83\xf8\xff", 3);                    // original cmp eax, -1
        g_asm.Jcc(0x85, g_base + 0x16FF03A + 5);          // jne +0x16FF03F (target found!)
        g_asm.Db(0x9C);  // pushfd
        // v5.32: Only 180 back-lip / entry-side hang bails to +0x16FF074!
        // Mid-Vault A Jump-Interrupt, RT+B gap-carry, Freeform, and Open-Space ALL synthesize Half-2 HumanInAir impulse!
        size_t s_h180 = g_asm.CmpByteAbsRel32(&g_st.force_outer_hang_180_f, 1, 0x84);
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x01", 2);  // push 1 (call_mode=1)
        g_asm.Db(0x55);  // push ebp
        g_asm.Db(0x57);  // push edi
        g_asm.Call(reinterpret_cast<uintptr_t>(&EvaluateVaultHubExitHelper));
        g_asm.Emit("\x83\xc4\x0c", 3);  // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);  // test eax, eax
        g_asm.Db(0x5A);  // pop edx (preserves ZF)
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        size_t s_no_synth = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Db(0xB8); g_asm.Ptr(&g_vault_open_cand[0]);  // mov eax, &g_vault_open_cand
        g_asm.Emit("\xb9\x01\x00\x00\x00", 5);             // mov ecx, 1
        g_asm.Jmp(g_base + 0x16FF048u);
        g_asm.PatchRel32(s_h180);
        g_asm.PatchRel8(s_no_synth);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x16FF074u);
        WriteHookOrRecord(0x16FF03A, 5, stub);
    }

    // #161 CT #04 vault_to_hang_2 @ +0x06699DA (5B: e8 c1 ec 55 00 -> call +0x0BC86A0)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Call(g_base + 0x0BC86A0);
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x56\x08", 3);                                      // mov edx, [esi + 0x08] (Human*)
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_np1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x92\x08\x01\x00\x00", 6);                          // mov edx, [edx + 0x108]
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_np2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x04", 3);                                      // mov edx, [edx + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);           // cmp edx, [g_st.pEntity]
        size_t s_np3 = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\x84\xc0", 2);                                          // test al, al
        size_t s_clr = g_asm.EmitJccShort(0x75);                            // jnz clear_ahead
        g_asm.MovBytePtrAbs(&g_st.vault_inner_ledge_f, 0);
        g_asm.MovBytePtrAbs(&g_st.vault_wide_blocked_f, 1);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06699DA + 5);
        g_asm.PatchRel8(s_np1);
        g_asm.PatchRel8(s_np2);
        g_asm.PatchRel8(s_np3);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06699DA + 5);
        g_asm.PatchRel8(s_clr);
        size_t s_not_h180 = g_asm.CmpByteAbsRel32(&g_st.force_outer_hang_180_f, 1, 0x85);
        g_asm.Db(0x50);  // push eax (preserve al!=0)
        g_asm.Db(0x51);  // push ecx
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x00", 2);  // push 0 (check_clearance=0, already verified al!=0)
        g_asm.Db(0x56);             // push esi
        g_asm.Call(reinterpret_cast<uintptr_t>(&CheckHoldVault180OkHelper));
        g_asm.Emit("\x83\xc4\x08", 3);  // add esp, 8
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);  // test eax, eax
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        g_asm.Db(0x58);  // pop eax (restores original al!=0, preserves ZF)
        size_t s_not_ok = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0669A1Cu);
        g_asm.PatchRel32(s_not_h180);
        g_asm.PatchRel8(s_not_ok);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        // v4.60: Player NEVER auto-grabs outer lip on big vault exit drops (+0x06699E3..A1C)!
        // Return 0 (+0x0669A27: pop edi; xor al,al; ... ret) unless deliberate LT+RB+B (force_outer_hang_180_f==1).
        g_asm.Jmp(g_base + 0x0669A27u);
        WriteHookOrRecord(0x06699DA, 5, stub);
    }

    // #162 CT #04 vault_inner_ledge @ +0x15901FB (6B: 83 7e 54 01 75 2d)
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_np = g_asm.CmpByteAbs(&g_st.solve_is_player_f, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.vault_inner_ledge_f, 0);
        size_t s_en = g_asm.CmpByteAbs(&g_st.vault_inner_ledge_enable, 1, 0x75);
        g_asm.MovBytePtrAbs(&g_st.vault_inner_ledge_f, 1);
        g_asm.PatchRel8(s_np);
        g_asm.PatchRel8(s_en);
        g_asm.Emit("\x83\x7e\x54\x01", 4);
        g_asm.Jcc(0x85, g_base + 0x159022E);
        g_asm.Jmp(g_base + 0x15901FB + 6);
        WriteHookOrRecord(0x15901FB, 6, stub);
    }

    // #163 CT #04 vault_inner_ledge_2 @ +0x06ADB40 (7B: f6 81 d1 01 00 00 02)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_il = g_asm.CmpByteAbs(&g_st.vault_inner_ledge_f, 1, 0x75);
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x8b\x41\x08", 3);                                      // mov eax, [ecx + 0x08] (Human*)
        g_asm.Emit("\x85\xc0", 2);
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x80\x08\x01\x00\x00", 6);                          // mov eax, [eax + 0x108]
        g_asm.Emit("\x85\xc0", 2);
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x04", 3);                                      // mov eax, [eax + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06ADB52u);                                     // return 0 (no mid-ledge NSO snap during wide-ledge 180!)
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x58);  // pop eax
        g_asm.PatchRel8(s_il);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\xf6\x81\xd1\x01\x00\x00\x02", 7);                      // original test byte ptr [ecx + 0x1D1], 2
        g_asm.Jmp(g_base + 0x06ADB40 + 7);
        WriteHookOrRecord(0x06ADB40, 7, stub);
    }

    // #164 CT #04 vault_inner_ledge_3 & v5.10 Native 180-deg Vault-to-Hang Gate @ +0x0669945 (8B: 85 c0 0f 84 da 00 00 00)
    // Calls ShouldEnterVaultToHangNowHelper(esi):
    //   1 -> jmp +0x0669A1C (mov al, 1; ret -> +0x068396D calls +0x0681590 native 180-deg Vault-to-Hang!)
    //  -1 -> jmp +0x0669A27 (xor al, al; ret -> wait for halfway+ or cancel cleanly when drop < 1.05m)
    //   0 -> original test eax, eax; je +0x0669A27; jmp +0x066994D (NPC / non-hang180 passthrough)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax (preserve IsThinFence result for vanilla path)
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanVault*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldEnterVaultToHangNowHelper));
        g_asm.Emit("\x83\xc4\x04", 3);                                      // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x83\xf8\x01", 3);                                      // cmp eax, 1
        size_t s_not1 = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x59);  // pop ecx
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0669A1Cu);                                     // return AL=1 -> +0x0681590 native 180 hang!
        g_asm.PatchRel8(s_not1);
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax (0 = vanilla, -1 = return 0)
        size_t s_van = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x59);  // pop ecx
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0669A27u);                                     // return AL=0 (wait / no hang room)
        g_asm.PatchRel8(s_van);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x59);  // pop ecx
        g_asm.Db(0x58);  // pop eax (restores original IsThinFence eax!)
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x85\xc0", 2);                                          // original test eax, eax
        g_asm.Jcc(0x84, g_base + 0x0669A27u);                               // original je +0x0669A27
        g_asm.Jmp(g_base + 0x066994Du);
        WriteHookOrRecord(0x0669945, 8, stub);
    }

    // #165 CT #04 vault_inner_ledge_4 @ +0x067D604 (6B: 0f 28 00 0f 58 c1)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_il = g_asm.CmpByteAbs(&g_st.vault_inner_ledge_f, 1, 0x74);
        size_t s_skip = g_asm.CmpByteAbsRel32(&g_st.force_outer_hang_180_f, 1, 0x85);
        g_asm.PatchRel8(s_il);
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanVault*)
        g_asm.Db(0x52);  // push edx (far_norm)
        g_asm.Db(0x50);  // push eax (far_pos)
        g_asm.Call(reinterpret_cast<uintptr_t>(&PopulateWideLedgeFencePassoverHelper));
        g_asm.Emit("\x83\xc4\x0c", 3);                                      // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax
        g_asm.Db(0x5A);  // pop edx (preserves ZF)
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        g_asm.Db(0x58);  // pop eax (preserves ZF)
        size_t s_noreload = g_asm.EmitJccShort(0x74);                       // jz skip xmm1 reload
        g_asm.Emit("\x0f\x28\x0a", 3);                                      // movaps xmm1, [edx]
        g_asm.Emit("\xf3\x0f\x10\x45\x84", 5);                              // movss xmm0, [ebp - 0x7C] (0.50f)
        g_asm.Emit("\x0f\xc6\xc0\x00", 4);                                  // shufps xmm0, xmm0, 0
        g_asm.Emit("\x0f\x59\xc8", 3);                                      // mulps xmm1, xmm0
        g_asm.PatchRel8(s_noreload);
        g_asm.PatchRel32(s_skip);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x0f\x28\x00\x0f\x58\xc1", 6);                          // original movaps xmm0, [eax]; addps xmm0, xmm1
        g_asm.Jmp(g_base + 0x067D604 + 6);
        WriteHookOrRecord(0x067D604, 6, stub);
    }

    // #167 CT #04 vault_to_fall @ +0x0683980 (7B: 8b ce e8 89 dc ff ff)
    // v5.08 (Pure Design 2): Releases directly into native gravity fall (+0x0681610) when Stage-2/3 finishes (#166/+0x06C6A67 retired!)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanLedgeClimb*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldDeferVaultToFallHelper));
        g_asm.Emit("\x83\xc4\x04", 3);  // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);  // test eax, eax
        g_asm.Db(0x5A);  // pop edx (preserves ZF)
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        g_asm.Db(0x58);  // pop eax (preserves ZF)
        size_t s_fall_now = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0683987u);  // Defer vault_to_fall this tick -> return cleanly so Action 8 runs!
        g_asm.PatchRel8(s_fall_now);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x8b\xce", 2);        // original mov ecx, esi
        g_asm.Call(g_base + 0x0681610u);  // original call vault_to_fall
        g_asm.Jmp(g_base + 0x0683980 + 7);
        WriteHookOrRecord(0x0683980, 7, stub);
    }

    // #168 CT #04 vault_to_breakout & v4.84 Pass B Wide-Surface Vault-to-Feet Playthrough @ +0x0683954 (7B: 8b ce e8 25 eb fe ff)
    // Defers +0x0672480 clean mount via ShouldDeferVaultWideMountHelper(esi) for contact hold, 180 back-lip hang,
    // mid-vault A jump-cut / flat-obstacle Kong replay Action-8 handoff, and wide-surface Stage-3 Vault-to-Feet playthrough!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanVault*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldDeferVaultWideMountHelper));
        g_asm.Emit("\x83\xc4\x04", 3);  // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);      // test eax, eax
        g_asm.Db(0x5A);  // pop edx (preserves ZF)
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        g_asm.Db(0x58);  // pop eax (preserves ZF)
        size_t s_mount = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0683960u);  // defer +0x0672480 clean mount (playthrough / breakout / hold)
        g_asm.PatchRel8(s_mount);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x8b\xce", 2);        // original mov ecx, esi
        g_asm.Call(g_base + 0x0672480u);  // original call (clean stand/mount on wide wall -> HumanGround!)
        g_asm.Jmp(g_base + 0x0683954 + 7);
        WriteHookOrRecord(0x0683954, 7, stub);
    }

    // #169 ground_landings_drop @ +0x06C3751 (6B: 0f 86 00 02 00 00 -> jbe +0x06C3957)
    // v5.33 ([A-22]): Captures drop_height AND skips vanilla >3.0m auto-roll (0x010DD70B / 0x256801CC)
    // into +0x06C3957 when landing from a vault (<= VaultLandHeight+1.50m) or an L3-armed / active custom roll!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x56\x08", 3);                                      // mov edx, [esi + 0x08] (Human*)
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x92\x08\x01\x00\x00", 6);                          // mov edx, [edx + 0x108]
        g_asm.Emit("\x85\xd2", 2);                                          // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x04", 3);                                      // mov edx, [edx + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);           // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\xf3\x0f\x11\x05", 4); g_asm.Ptr(&g_st.drop_height);    // movss [g_st.drop_height], xmm0
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Jcc(0x86, g_base + 0x06C3957u);                               // original jbe +0x06C3957 (drop_height <= 3.0m)
        // Fall-through ONLY when drop_height > 3.0m (about to enter vanilla auto-roll / damage block!):
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanInAir*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldSkipVanillaAutoRollHelper));
        g_asm.Emit("\x83\xc4\x04", 3);  // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);  // test eax, eax
        g_asm.Db(0x5A);  // pop edx (preserves ZF)
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        g_asm.Db(0x58);  // pop eax (preserves ZF)
        size_t s_orig = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06C3957u);                                     // Skip vanilla auto-roll -> smooth/normal land!
        g_asm.PatchRel8(s_orig);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06C3751 + 6);
        WriteHookOrRecord(0x06C3751, 6, stub);
    }

    // #170 Smooth Vault Ground Landing @ +0x06C39CB (5B: 75 35 8b 4e 08 -> jne +0x06C3A02; mov ecx, [esi+8])
    // v5.33 ([A-22]): Shallow landings take original jne +0x06C3A02 immediately; steep landings ([ebp-0x14]==1)
    // check CheckSmoothVaultLandingHelper for ALL vault exits (VAULT_RT_CARRY + lip_fall) and custom rolls!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Jcc(0x85, g_base + 0x06C3A02u);  // original jne +0x06C3A02 (already smooth!)
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (HumanInAir*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&CheckSmoothVaultLandingHelper));
        g_asm.Emit("\x83\xc4\x04", 3);  // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);  // test eax, eax
        g_asm.Db(0x5A);  // pop edx (preserves ZF)
        g_asm.Db(0x59);  // pop ecx (preserves ZF)
        g_asm.Db(0x58);  // pop eax (preserves ZF)
        size_t s_hard = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x06C3A02u);  // Smooth Vault Ground Landing!
        g_asm.PatchRel8(s_hard);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x8b\x4e\x08", 3);         // original mov ecx, [esi + 0x08]
        g_asm.Jmp(g_base + 0x06C39CB + 5);
        WriteHookOrRecord(0x06C39CB, 5, stub);
    }

    // =========================================================================
    // v4.62: 3 verified ASLR-safe Half-2 Vault Action 8 Early Jump-Cut & Camera Steering hooks
    // (#171..#173, total 173/173 sites)
    // =========================================================================

    // #171 CanDoAction(8) Early Mid-Vault A/X Jump Intercept & Wide-Surface Playthrough Gate @ +0x0675547 (5B: e8 24 bb b0 ff -> call +0x0181070)
    //   1) vault_anim_hold_ticks > 0     -> xor al, al (minimum hand-contact playtime)
    //   2) vault_jump_interrupt_f == 1   -> mov al, 1  (early mid-vault A/X real jump intercept)
    //   3) vault_wide_finish_phase != 0  -> xor al, al (close Action 8 during Stage-3 Vault-to-Feet playthrough)
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Call(g_base + 0x0181070u);  // original IsChannelBreakoutOpen(0) (consumes push 0)
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x56\x08", 3);                                      // mov edx, [esi + 0x08] (Human*)
        g_asm.Emit("\x85\xd2", 2);
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x92\x08\x01\x00\x00", 6);                          // mov edx, [edx + 0x108]
        g_asm.Emit("\x85\xd2", 2);
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x04", 3);                                      // mov edx, [edx + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);           // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        size_t s_no_hold = g_asm.CmpByteAbs(&g_st.vault_anim_hold_ticks, 0, 0x74);
        g_asm.Emit("\x30\xc0", 2);                                          // xor al, al
        size_t s_done1 = g_asm.EmitJmpShort();
        g_asm.PatchRel8(s_no_hold);
        size_t s_no_ji = g_asm.CmpByteAbs(&g_st.vault_jump_interrupt_f, 1, 0x75);
        g_asm.Emit("\xb0\x01", 2);                                          // mov al, 1
        size_t s_done2 = g_asm.EmitJmpShort();
        g_asm.PatchRel8(s_no_ji);
        size_t s_no_wf = g_asm.CmpByteAbs(&g_st.vault_wide_finish_phase, 0, 0x74);
        g_asm.Emit("\x30\xc0", 2);                                          // xor al, al
        g_asm.PatchRel8(s_no_wf);
        g_asm.PatchRel8(s_done1);
        g_asm.PatchRel8(s_done2);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0675547 + 5);
        WriteHookOrRecord(0x0675547, 5, stub);
    }

    // #172 VaultJumpCB_Can Early Mid-Vault A/X Jump Intercept Gate @ +0x0663690 (7B: 8b 41 10 83 78 60 01)
    // Allows DoAction(8) (+0x0675990 -> 0x00A8CE80 -> 0x00663690) to commit early mid-passover into 0x00FBC820!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x8b\x41\x10\x83\x78\x60\x01", 7);                      // original mov eax, [ecx+0x10]; cmp [eax+0x60], 1
        g_asm.Db(0x9C);  // pushfd
        size_t s_not_p1 = g_asm.EmitJccShort(0x75);                         // jne orig (still in Phase 0 hand-plant)
        size_t s_ji1 = g_asm.CmpByteAbs(&g_st.vault_jump_interrupt_f, 1, 0x74);
        size_t s_no_p = g_asm.CmpByteAbs(&g_st.vault_ji_commit_pending_f, 1, 0x75);
        g_asm.PatchRel8(s_ji1);
        g_asm.Db(0x52);  // push edx
        g_asm.Emit("\x8b\x51\x08", 3);                                      // mov edx, [ecx + 0x08] (Human*)
        g_asm.Emit("\x85\xd2", 2);
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x92\x08\x01\x00\x00", 6);                          // mov edx, [edx + 0x108]
        g_asm.Emit("\x85\xd2", 2);
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x04", 3);                                      // mov edx, [edx + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);           // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.vault_ji_commit_pending_f, 0);
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\xb8\x02\x00\x00\x00\xc2\x08\x00", 8);                  // mov eax, 2; ret 8 (READY!)
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);  // pop edx
        g_asm.PatchRel8(s_no_p);
        g_asm.PatchRel8(s_not_p1);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x0663690 + 7);
        WriteHookOrRecord(0x0663690, 7, stub);
    }

    // #173 Action 8 Query & Solve Camera/Stick Steering @ +0x16FEF9B (5B: e8 90 85 93 fe -> call +0x0037530)
    // Steers [ebp-0xD0] (ParkourWorldQuery dir) and [ebp-0xE0] (SolveParkourTarget dir) to live Stick / Camera Forward!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Call(g_base + 0x0037530u);  // original normalize([ebp-0xD0])
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Db(0x51);  // push ecx
        g_asm.Db(0x52);  // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x55);  // push ebp
        g_asm.Db(0x57);  // push edi
        g_asm.Call(reinterpret_cast<uintptr_t>(&SteerVaultExitQueryDirHelper));
        g_asm.Emit("\x83\xc4\x08", 3);  // add esp, 8
        g_asm.RestoreAllXmm();
        g_asm.Db(0x5A);  // pop edx
        g_asm.Db(0x59);  // pop ecx
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x16FEF9B + 5);
        WriteHookOrRecord(0x16FEF9B, 5, stub);
    }

    // #176 VaultJumpCB_Exec Real Running Jump Kind @ +0x0663783 (8B: 6a 04 8d 85 70 ff ff ff -> push 4; lea eax, [ebp-0x90])
    // v4.81: On Mid-Vault A Jump-Interrupt (vault_ji_real_jump_f==1, player only), switch 0x00FBC820 takeoff_kind
    // from 4 (Vault Passover 0x0A4C8B06/07) to 1 (REAL Running Jump 0x0112B589/AC + 0x00FAACC0 momentum)!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        size_t s_not_ji = g_asm.CmpByteAbs(&g_st.vault_ji_real_jump_f, 1, 0x75);
        g_asm.Emit("\x85\xc9", 2);                                          // test ecx, ecx (Human*)
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x81\x08\x01\x00\x00", 6);                          // mov eax, [ecx + 0x108]
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x40\x04", 3);                                      // mov eax, [eax + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);           // cmp eax, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.MovBytePtrAbs(&g_st.vault_ji_real_jump_f, 0);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x6a\x01", 2);                                          // push 1 (REAL Running Jump!)
        g_asm.Emit("\x8d\x85\x70\xff\xff\xff", 6);                          // lea eax, [ebp - 0x90]
        g_asm.Jmp(g_base + 0x0663783u + 8u);
        g_asm.PatchRel8(s_not_ji);
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x6a\x04", 2);                                          // original push 4 (Vault Passover)
        g_asm.Emit("\x8d\x85\x70\xff\xff\xff", 6);                          // original lea eax, [ebp - 0x90]
        g_asm.Jmp(g_base + 0x0663783u + 8u);
        WriteHookOrRecord(0x0663783, 8, stub);
    }

    // #177 Free-Air -> HumanVault / Mid-Air Dive -> Hang Direct Arrival Conversion @ +0x06D3CB0 (9B: 83 f8 01 0f 84 71 11 00 00)
    // v4.89 / v5.04 / v5.26:
    //   - ret==1: Converts targeted 0x01 / 0x40000 / 0x1000 / standable 0x80 (sub50==2 parapet/roof lip) arrivals
    //     into native case 0x02 (+0x06D3CD8 -> HumanVault State 7, mode 0xC) on RB vault timing/fresh hold.
    //   - ret==2 (v5.26): Converts targeted 0x01 / 0x40000 / 0x1000 foot arrivals into native 0x80 Dive-to-Hang/Swing
    //     arrival (+0x06D3E0D) when midair_dive_active==1 or forced_hang_enable==1 on a real grab-capable ledge/beam/bar!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                     // pushfd
        g_asm.Emit("\x83\xf8\x01", 3);                                      // cmp eax, 1
        size_t s_m1 = g_asm.EmitJccShort(0x74);                             // je check_arm
        g_asm.Emit("\x3d\x00\x00\x04\x00", 5);                              // cmp eax, 0x40000
        size_t s_m4 = g_asm.EmitJccShort(0x74);                             // je check_arm
        g_asm.Emit("\x3d\x00\x10\x00\x00", 5);                              // cmp eax, 0x1000
        size_t s_m1k = g_asm.EmitJccShort(0x74);                            // je check_arm
        g_asm.Emit("\x3d\x80\x00\x00\x00", 5);                              // cmp eax, 0x80 (standable sub50==2 roof/parapet lip!)
        size_t s_m80 = g_asm.EmitJccShort(0x74);                            // je check_arm
        g_asm.Db(0xE9); size_t s_skip_mask = g_asm.pos; g_asm.Dd(0);        // jmp orig_path (Rel32 safe!)

        g_asm.PatchRel8(s_m1);
        g_asm.PatchRel8(s_m4);
        g_asm.PatchRel8(s_m1k);
        g_asm.PatchRel8(s_m80);
        size_t s_arm0 = g_asm.CmpByteAbs(&g_st.arc_is_vault_f, 1, 0x74);             // je call_helper (v5.30: active Mode-1 RT Dive-to-Vault!)
        size_t s_arm1 = g_asm.CmpByteAbs(&g_st.v4_air_vault_timing_ticks, 0, 0x75);  // jne call_helper
        size_t s_arm2 = g_asm.CmpByteAbs(&g_st.air_rb_fresh_f, 0, 0x75);             // jne call_helper
        size_t s_arm3 = g_asm.CmpByteAbs(&g_st.midair_dive_active, 0, 0x75);         // jne call_helper
        size_t s_no_arm = g_asm.CmpByteAbsRel32(&g_st.forced_hang_enable, 0, 0x84);  // je orig_path (Rel32 safe!)

        g_asm.PatchRel8(s_arm0);
        g_asm.PatchRel8(s_arm1);
        g_asm.PatchRel8(s_arm2);
        g_asm.PatchRel8(s_arm3);
        g_asm.Db(0x50);                                                     // push eax
        g_asm.Db(0x51);                                                     // push ecx
        g_asm.Db(0x52);                                                     // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x50);                                                     // push eax (arrival_mask)
        g_asm.Db(0x55);                                                     // push ebp (frame_ebp)
        g_asm.Db(0x56);                                                     // push esi (HumanInAir*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ConvertAirArrivalToVaultHelper));
        g_asm.Emit("\x83\xc4\x0c", 3);                                      // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x83\xf8\x01", 3);                                      // cmp eax, 1 (Vault 0x02?)
        size_t s_is_vault = g_asm.EmitJccShort(0x74);                       // je do_vault
        g_asm.Emit("\x83\xf8\x02", 3);                                      // cmp eax, 2 (Mid-Air Dive -> Hang/Grab 0x80?)
        size_t s_is_grab = g_asm.EmitJccShort(0x74);                        // je do_grab
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.Db(0x59);                                                     // pop ecx
        g_asm.Db(0x58);                                                     // pop eax
        g_asm.Db(0xE9); size_t s_not_conv = g_asm.pos; g_asm.Dd(0);         // jmp orig_path (Rel32 safe!)

        g_asm.PatchRel8(s_is_vault);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.Db(0x59);                                                     // pop ecx
        g_asm.Db(0x58);                                                     // pop eax
        g_asm.Db(0x9D);                                                     // popfd
        g_asm.Emit("\xb8\x02\x00\x00\x00", 5);                              // mov eax, 2
        g_asm.Emit("\xc7\x45\xdc\x02\x00\x00\x00", 7);                      // mov dword ptr [ebp - 0x24], 2
        g_asm.Jmp(g_base + 0x06D3CD8u);                                     // enter native case 0x02 (HumanVault!)

        g_asm.PatchRel8(s_is_grab);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.Db(0x59);                                                     // pop ecx
        g_asm.Db(0x58);                                                     // pop eax
        g_asm.Db(0x9D);                                                     // popfd
        g_asm.Emit("\xb8\x80\x00\x00\x00", 5);                              // mov eax, 0x80
        g_asm.Emit("\xc7\x45\xdc\x80\x00\x00\x00", 7);                      // mov dword ptr [ebp - 0x24], 0x80
        g_asm.Jmp(g_base + 0x06D3E0Du);                                     // enter native 0x80 Dive-to-Hang/Swing arrival!

        g_asm.PatchRel32(s_skip_mask);
        g_asm.PatchRel32(s_no_arm);
        g_asm.PatchRel32(s_not_conv);
        g_asm.Db(0x9D);                                                     // popfd
        g_asm.Emit("\x83\xf8\x01", 3);                                      // original cmp eax, 1
        g_asm.Jcc(0x84, g_base + 0x06D4E2Au);                               // original je g_base + 0x06D4E2A
        g_asm.Jmp(g_base + 0x06D3CB0u + 9u);                                // resume at +0x06D3CB9
        WriteHookOrRecord(0x06D3CB0, 9, stub);
    }

    // #179 v5.46 (Stage 1B-1b): Skip Early HumanInAir::CheckArrival NSO Bailout When Mid-Air Vault Is Armed
    //      @ +0x06D34CD (9B: 8b 46 08 8b 88 08 01 00 00, 0 relocs)
    //      Vanilla CheckArrival bails out early to OnLand(NSO) (+0x06D34A9) on HasSurfaceType(8) beams/chimneys/railings
    //      before reaching #177 (+0x06D3CB0). When mid-air RB vault is armed, jump to +0x06D34E9 so #177 enters HumanVault!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                     // pushfd
        size_t s_a0 = g_asm.CmpByteAbs(&g_st.arc_is_vault_f, 1, 0x74);             // je call_helper
        size_t s_a1 = g_asm.CmpByteAbs(&g_st.v4_air_vault_timing_ticks, 0, 0x75);  // jne call_helper
        size_t s_no = g_asm.CmpByteAbsRel32(&g_st.air_rb_fresh_f, 0, 0x84);        // je orig_path (Rel32 safe!)

        g_asm.PatchRel8(s_a0);
        g_asm.PatchRel8(s_a1);
        g_asm.Db(0x50);                                                     // push eax
        g_asm.Db(0x51);                                                     // push ecx
        g_asm.Db(0x52);                                                     // push edx
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);                                                     // push esi (HumanInAir*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldSkipAirNsoBailoutForVaultHelper));
        g_asm.Emit("\x83\xc4\x04", 3);                                      // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                                          // test eax, eax
        size_t s_skip_nso = g_asm.EmitJccShort(0x75);                       // jne do_skip_nso
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.Db(0x59);                                                     // pop ecx
        g_asm.Db(0x58);                                                     // pop eax
        g_asm.Db(0xE9); size_t s_orig_jmp = g_asm.pos; g_asm.Dd(0);         // jmp orig_path (Rel32 safe!)

        g_asm.PatchRel8(s_skip_nso);
        g_asm.Db(0x5A);                                                     // pop edx
        g_asm.Db(0x59);                                                     // pop ecx
        g_asm.Db(0x58);                                                     // pop eax
        g_asm.Db(0x9D);                                                     // popfd
        g_asm.Jmp(g_base + 0x06D34E9u);                                     // bypass NSO bailout -> reach #177 (+0x06D3CB0)!

        g_asm.PatchRel32(s_no);
        g_asm.PatchRel32(s_orig_jmp);
        g_asm.Db(0x9D);                                                     // popfd
        g_asm.Emit("\x8b\x46\x08\x8b\x88\x08\x01\x00\x00", 9);              // original mov eax,[esi+8]; mov ecx,[eax+0x108]
        g_asm.Jmp(g_base + 0x06D34CDu + 9u);                                // resume +0x06D34D6
        WriteHookOrRecord(0x06D34CD, 9, stub);
    }

    // #178 v5.26: Block Leap of Faith on Force-Grab (B) and Force-Foot (A) @ IsLeapOfFaithAllowed (+0x134A3F0, 6B: 8b 41 08 8b 49 0c, 0 relocs)
    //      ALL 9 Leap of Faith / Haystack launchers in ACRSP.exe (Ground, NSO, Crouch/Stand Wall-Hang, Bar-Swing, Air)
    //      query +0x076B9F0(IsLeapOfFaithAllowed = +0x134A3F0). When Force-Grab or Force-Foot is active (and no LB Flip
    //      is prioritizing a haystack), return 0 (xor al, al; ret) so Ezio is NEVER ripped into a Leap of Faith!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_flp = g_asm.CmpByteAbs(&g_st.flip_haybale_priority_f, 1, 0x74);  // je orig (LB Flip keeps haybales!)
        size_t s_fg  = g_asm.CmpByteAbs(&g_st.forced_hang_enable, 1, 0x74);       // je deny_lof
        size_t s_ff  = g_asm.CmpByteAbs(&g_st.forced_step_enable, 1, 0x75);       // jne orig
        g_asm.PatchRel8(s_fg);
        g_asm.Emit("\x32\xc0\xc3", 3);                                            // xor al, al; ret (block Leap of Faith!)
        g_asm.PatchRel8(s_flp);
        g_asm.PatchRel8(s_ff);
        g_asm.Emit("\x8b\x41\x08\x8b\x49\x0c", 6);                                // original mov eax,[ecx+8]; mov ecx,[ecx+0xc]
        g_asm.Jmp(g_base + 0x134A3F0u + 6u);
        WriteHookOrRecord(0x134A3F0u, 6, stub);
    }

    // #173 v4.96 Pass 3: Ground Sprint Wall-Bump Max Scan Distance @ +0x15DAD85 (7B: 51 0f 28 c8 d9 1c 24, 0 relocs, player-guarded)
    //      Replaces vanilla 2.00m obstacle-collision scan arg pushed by AssassinTaskGround with F10-tunable
    //      g_st.ground_wall_bump_dist (default 0.85m, clamped 0.25..2.00m) for player only ([esi+0x394]->[+0x0C]==pEntity).
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\x51\x0f\x28\xc8\xd9\x1c\x24", 7);                         // original push ecx; movaps xmm1, xmm0; fstp dword ptr [esp]
        g_asm.Db(0x52);                                                        // push edx (original [esp] is now [esp+4])
        g_asm.Emit("\x8b\x96\x94\x03\x00\x00", 6);                             // mov edx, [esi + 0x394]
        g_asm.Emit("\x85\xd2", 2);                                             // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x0c", 3);                                         // mov edx, [edx + 0x0C]
        g_asm.Emit("\x85\xd2", 2);                                             // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);              // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Db(0x8B); g_asm.Db(0x15); g_asm.Ptr(&g_st.ground_wall_bump_dist);// mov edx, [g_st.ground_wall_bump_dist]
        g_asm.Emit("\x89\x54\x24\x04", 4);                                     // mov [esp + 4], edx
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                        // pop edx
        g_asm.Jmp(g_base + 0x15DAD85u + 7u);                                   // resume +0x15DAD8C
        WriteHookOrRecord(0x15DAD85u, 7, stub);
    }

    // #174 v4.96 Pass 3: Ground Wall-Bump Push-Off Standoff @ +0x05E4483 (5B: f3 0f 10 4d ec, 0 relocs, player-guarded)
    //      Replaces vanilla 0.40m wall-rebound standoff (loaded into xmm0 @ +0x05E447B) inside HumanGround::EnterObstacleCollision_impl
    //      with F10-tunable g_st.ground_wall_bump_off (default 0.20m, clamped 0.05..0.40m) for player only ([[[esi+8]+0x108]+4]==pEntity).
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                        // pushfd
        g_asm.Db(0x52);                                                        // push edx
        g_asm.Emit("\x8b\x56\x08", 3);                                         // mov edx, [esi + 0x08] (Human*)
        g_asm.Emit("\x85\xd2", 2);                                             // test edx, edx
        size_t s_n1 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x92\x08\x01\x00\x00", 6);                             // mov edx, [edx + 0x108]
        g_asm.Emit("\x85\xd2", 2);                                             // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);
        g_asm.Emit("\x8b\x52\x04", 3);                                         // mov edx, [edx + 0x04] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);              // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);
        g_asm.Emit("\xf3\x0f\x10\x05", 4); g_asm.Ptr(&g_st.ground_wall_bump_off); // movss xmm0, [g_st.ground_wall_bump_off]
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                        // pop edx
        g_asm.Db(0x9D);                                                        // popfd
        g_asm.Emit("\xf3\x0f\x10\x4d\xec", 5);                                 // original movss xmm1, [ebp - 0x14]
        g_asm.Jmp(g_base + 0x05E4483u + 5u);                                   // resume +0x05E4488
        WriteHookOrRecord(0x05E4483u, 5, stub);
    }

    // #175 & #176 v5.03 ([A-14]): HumanNSO Run (+0x1704AC4 -> +0x1704B50) & HumanNSO Idle (+0x17066AE -> +0x1706771)
    //      Untargeted Open-Jump Fallback Gates (10B each, 0 relocs, player-guarded, exact mirror of HumanGround #132!).
    //      Runs strictly AFTER real targeted NSO jumps (vt+0x18) and Haystack jumps (TryHaystackJump +0x1702E30):
    //      - When player is in active Parkour/Flip/Vault AND nso_open_edge_leap_f==0 && lt_edge_mode==0
    //        (Force-Grab B, B-tap catch, Vaults, passive AutoJump=0, or post-landing touchdown carry):
    //        skip directly to clean SEH=4 dtor stay exit (+0x1704B50 / +0x1706771) — ZERO 7.50m phantom leap!
    //      - Intentional NSO open jumps (nso_open_edge_leap_f==1 || lt_edge_mode!=0), Vanilla, Roam/Chase/Combat,
    //        and NPCs run original cmp dword ptr [ebp-0x1c], 7; je skip_rva!
    auto EmitNsoOpenJumpGateHook = [&](uint32_t rva, uint32_t skip_rva) {
        uintptr_t stub = g_asm.Cur();
        size_t s_m0 = g_asm.CmpByteAbsRel32(&g_st.target_rank_mode, 0, 0x84);    // je orig (vanilla)
        size_t s_vn = g_asm.CmpByteAbsRel32(&g_st.v4_vanilla_target_f, 0, 0x85); // jne orig (Roam/Chase/Combat)
        g_asm.Db(0x52);                                                          // push edx
        g_asm.Emit("\x8b\x96\xf4\x00\x00\x00", 6);                               // mov edx, [esi + 0xF4] (Human*)
        g_asm.Emit("\x85\xd2", 2);                                               // test edx, edx
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_n1 = g_asm.pos; g_asm.Dd(0);
        g_asm.Emit("\x8b\x52\x0c", 3);                                           // mov edx, [edx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                               // test edx, edx
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_n2 = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);                // cmp edx, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ne = g_asm.pos; g_asm.Dd(0);
        g_asm.Db(0x5A);                                                          // pop edx (player match!)
        // v5.39: On RT+RB perched with stick pushed and no Point B in SolveParkourTarget, allow aimed forward
        // open jump off the perch (VAULT_AIR_CARRY arms #177 air-vault) — NEVER auto-vault the current perch!
        // On LT (already handled upfront) or neutral stick, skip cleanly to stay on perch (zero phantom leap).
        size_t s_nv = g_asm.CmpByteAbsRel32(&g_st.vault_enable, 1, 0x85);
        size_t s_vrt = g_asm.CmpByteAbsRel32(&g_st.target_rank_mode, 2, 0x85);
        size_t s_vst = g_asm.CmpByteAbsRel32(&g_st.stick_pushed_f, 0, 0x84);
        g_asm.Db(0xE9); size_t s_vgo = g_asm.pos; g_asm.Dd(0);                   // RT + stick pushed -> orig open jump!
        g_asm.PatchRel32(s_vrt);
        g_asm.PatchRel32(s_vst);
        g_asm.Jmp(g_base + skip_rva);                                            // LT or neutral stick -> stay cleanly on perch!
        g_asm.PatchRel32(s_nv);
        size_t s_ns = g_asm.CmpByteAbsRel32(&g_st.nso_open_edge_leap_f, 1, 0x84); // je orig (deliberate NSO open jump)
        size_t s_lt = g_asm.CmpByteAbsRel32(&g_st.lt_edge_mode, 0, 0x85);        // jne orig (deliberate LT band takeoff)
        g_asm.Jmp(g_base + skip_rva);                                            // Clean SEH=4 stay exit (NO 7.50m phantom leap!)
        g_asm.PatchRel32(s_n1);
        g_asm.PatchRel32(s_n2);
        g_asm.PatchRel32(s_ne);
        g_asm.Db(0x5A);                                                          // pop edx
        g_asm.PatchRel32(s_m0);
        g_asm.PatchRel32(s_vn);
        g_asm.PatchRel32(s_vgo);
        g_asm.PatchRel32(s_ns);
        g_asm.PatchRel32(s_lt);
        g_asm.Emit("\x83\x7d\xe4\x07", 4);                                       // original cmp dword ptr [ebp - 0x1c], 7
        g_asm.Jcc(0x84, g_base + skip_rva);                                      // original je skip_rva
        g_asm.Jmp(g_base + rva + 10u);
        WriteHookOrRecord(rva, 10, stub);
    };
    EmitNsoOpenJumpGateHook(0x1704AC4u, 0x1704B50u);
    EmitNsoOpenJumpGateHook(0x17066AEu, 0x1706771u);

    // #177 v5.05 (Design 2): Block-1 Close-Obstacle Direct HumanVault Entry @ +0x15DAAFB (7B: 8b 17 8b 52 18 6a 00, 0 relocs)
    // Intercepts close on-foot obstacle vaults (h <= 1.55m, rt_vault_convert_f==1) BEFORE vt+0x18 so Ezio enters
    // HumanVault (State 7, mode 0xC) directly on foot with ZERO HumanInAir Entry arc!
    {
        uintptr_t stub = g_asm.Cur();
        size_t s_not_dv1 = g_asm.CmpByteAbsRel32(&g_st.rt_vault_convert_f, 1, 0x85);
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x01", 2);                             // push 1 (block_id = 1)
        g_asm.Db(0x55);                                        // push ebp (frame_ebp -> [ebp-0x2C]=HumanMovement+0x10C!)
        g_asm.Db(0x50);                                        // push eax (ParkourCandidate*)
        g_asm.Db(0x56);                                        // push esi (AssassinTaskGround*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&TryDirectGroundCandVaultHelper));
        g_asm.Emit("\x83\xC4\x10", 3);                         // add esp, 16
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                             // test eax, eax (sets ZF)
        g_asm.Db(0x61);  // popad (preserves ZF & restores eax=cand, ecx=mask, edi, esi!)
        size_t s_dv1_fail = g_asm.EmitJccShort(0x74);
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x15DAB08u);                        // Clean Block-1 exit ([human+0x202A]=0, dtor [ebp-0x58]!)
        g_asm.PatchRel8(s_dv1_fail);
        g_asm.Db(0x9D);  // popfd
        g_asm.PatchRel32(s_not_dv1);
        g_asm.Emit("\x8b\x17\x8b\x52\x18\x6a\x00", 7);         // original mov edx,[edi]; mov edx,[edx+0x18]; push 0
        g_asm.Jmp(g_base + 0x15DAAFB + 7);
        WriteHookOrRecord(0x15DAAFBu, 7, stub);
    }

    // #169 (+0x168EFAB, 7B: c7 45 fc 00 00 00 00) — v5.68 (Clean Pass 3): Dynamic Idle-vs-Input HumanLookAt Head/Eye Tracking
    // Inside HumanLookAt::ApplyTargetsToBoneModifier (+0x168EEE0) after all 4 native safety checks pass:
    //   esi=HumanLookAt*, edi=LookAtBoneModifier*, [ebp-4]=Entity* (right before loop overwrites [ebp-4]=0).
    // Player-only -> ApplyDynamicHeadLookAtHelper(esi, edi); if override_f==1 -> clean epilogue +0x168F119!
    {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x50);  // push eax
        g_asm.Emit("\x8b\x45\xfc", 3);                                    // mov eax, [ebp - 4] (Entity*)
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);         // cmp eax, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ne = g_asm.pos; g_asm.Dd(0);  // jne rel32 orig_pop (NPCs: zero overhead!)
        g_asm.Db(0x58);  // pop eax
        g_asm.Db(0x9D);  // popfd
        g_asm.CallCDeclTwoRegs(reinterpret_cast<void*>(&ApplyDynamicHeadLookAtHelper), 0x57, 0x56);  // push edi; push esi
        g_asm.Db(0x9C);  // pushfd
        size_t s_van = g_asm.CmpByteAbs(&g_st.dynamic_head_lookat_override_f, 1, 0x75);  // jne orig_no_pop
        g_asm.Db(0x9D);  // popfd
        g_asm.Jmp(g_base + 0x168F119u);                                   // Handled! Clean epilogue (pop edi; pop esi; ...)
        g_asm.PatchRel32(s_ne);
        g_asm.Db(0x58);  // pop eax
        g_asm.PatchRel8(s_van);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\xc7\x45\xfc\x00\x00\x00\x00", 7);                    // original: mov dword ptr [ebp - 4], 0
        g_asm.Jmp(g_base + 0x168EFABu + 7);
        WriteHookOrRecord(0x168EFABu, 7, stub);
    }

    // #170 & #171 (+0x17068FF Idle & +0x1704C01 Run, 5B: 8b 17 8b 42 30, 0 relocs) —
    // v5.69 (Pass A): Gate IHumanNSO::CanJumpImpulsion (vt+0x30 -> vt+0x34 EnterJumpImpulsionStart 0x5288EF5C)
    // so synthesized passive LT/RT Auto-Flow (Legs=1 with NO explicit A press/hold) NEVER triggers
    // handrail snap-around / 0ms-16ms 0x28A3A8E2 stutter / 0x516D52E7 pogo hop; falls cleanly through
    // to native smooth rail walk/run (+0x170693B Idle / +0x1704C49 Run)!
    auto EmitNsoJumpImpulsionGateStub = [&](uint32_t rva, uint32_t skip_rva) -> uintptr_t {
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);  // pushfd
        g_asm.Db(0x60);  // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x56);  // push esi (AssassinTaskNSO*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&ShouldBlockNsoJumpImpulsionHelper));
        g_asm.Emit("\x83\xC4\x04", 3);                                    // add esp, 4
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xC0", 2);                                        // test eax, eax (sets ZF)
        g_asm.Db(0x61);  // popad (preserves ZF!)
        size_t s_allow = g_asm.EmitJccShort(0x74);                        // je allow (ret == 0)
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x33\xC0", 2);                                        // xor eax, eax (identical al=0 as CanJumpImpulsion==false)
        g_asm.Jmp(g_base + skip_rva);                                     // skip StartJumpImpulsion -> smooth rail walk/run!
        g_asm.PatchRel8(s_allow);
        g_asm.Db(0x9D);  // popfd
        g_asm.Emit("\x8b\x17\x8b\x42\x30", 5);                            // original: mov edx, [edi]; mov eax, [edx + 0x30]
        g_asm.Jmp(g_base + rva + 5u);
        return stub;
    };
    WriteHookOrRecord(0x17068FFu, 5, EmitNsoJumpImpulsionGateStub(0x17068FFu, 0x170693Bu));
    WriteHookOrRecord(0x1704C01u, 5, EmitNsoJumpImpulsionGateStub(0x1704C01u, 0x1704C49u));

    // v5.78 (Pass 69D): Single-Owner ASLR-safe 0-reloc 0-interior-branch HumanGround Turn Hook (#172/172)
    // Hooks the SINGLE writer of [HumanGround+0x96C] at +0x05C913F (9B: d9 9e 6c 09 00 00 83 c4 0c), 3 instructions
    // before HumanGround::UpdateDirection (+0x05CA310 -> Entity::SetDirection +0x15FE30)!
    // Player check uses verified [[[esi+8]+0x108]+4] == g_st.pEntity chain (fixes v5.77 [Human+0x0C] mismatch -> 0 hits!).
    {   // 172) UpdateTurnAngleDiff @ +0x05C913F (9B: d9 9e 6c 09 00 00 83 c4 0c -> fstp [esi+0x96c]; add esp, 0xc)
        uintptr_t stub = g_asm.Cur();
        g_asm.Emit("\xd9\x9e\x6c\x09\x00\x00\x83\xc4\x0c", 9);                  // original fstp [esi+0x96c]; add esp, 0xc
        g_asm.Emit("\x8b\x46\x08", 3);                                          // mov eax, [esi + 8] (Human*; void fn epilogue)
        g_asm.Emit("\x85\xc0", 2);                                              // test eax, eax
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_n1 = g_asm.pos; g_asm.Dd(0);   // je rel32 done
        g_asm.Emit("\x8b\x80\x08\x01\x00\x00", 6);                              // mov eax, [eax + 0x108] (HumanMovement owner)
        g_asm.Emit("\x85\xc0", 2);                                              // test eax, eax
        g_asm.Db(0x0F); g_asm.Db(0x84); size_t s_n2 = g_asm.pos; g_asm.Dd(0);   // je rel32 done
        g_asm.Emit("\x8b\x40\x04", 3);                                          // mov eax, [eax + 4] (Entity*)
        g_asm.Emit("\x3b\x05", 2); g_asm.Ptr(&g_st.pEntity);                    // cmp eax, [g_st.pEntity]
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ne = g_asm.pos; g_asm.Dd(0);   // jne rel32 done (NPCs: zero call overhead!)
        g_asm.CallCDeclReg(reinterpret_cast<void*>(&TuneHumanGroundTurnHelper), 0x56);  // push esi (saves all regs+flags+xmm)
        g_asm.PatchRel32(s_n1);
        g_asm.PatchRel32(s_n2);
        g_asm.PatchRel32(s_ne);
        g_asm.Jmp(g_base + 0x05C913Fu + 9u);                                    // -> +0x05C9148 clean epilogue!
        WriteHookOrRecord(0x05C913Fu, 9, stub);
    }

    {   // 173) v6.19 (Pass 96M): AssassinTaskWallRun::Update Gate #3 @ +0x17012BB (7B: 80 b9 2a 20 00 00 00, 0 relocs)
        //      Identical to Wall-Hang Gate #3 (#151/+0x16FEB3B & #152/+0x17005B5): ACR's HumanController (+0x133F76C)
        //      latches [Human+0x202A]=1 for 0.300s (18 frames) after ANY ground A press/hold! When unarmed
        //      (wall_eject_armed_f==0 in Parkour), flush stale [Human+0x202A]=0 before running orig `cmp [ecx+0x202a], 0`
        //      so early ground A holds/taps running at a wall NEVER fire an involuntary 180-deg back-eject, while fresh
        //      mid-wall-run A presses or off-wall stick flicks (wall_eject_armed_f==1) still interrupt immediately!
        uintptr_t stub = g_asm.Cur();
        size_t s_van = g_asm.CmpByteAbs(&g_st.v4_vanilla_target_f, 0, 0x75);  // jne orig (Roam/Combat/Chase untouched)
        size_t s_arm = g_asm.CmpByteAbs(&g_st.wall_eject_armed_f, 0, 0x75);   // jne orig (armed -> run WallRunEject!)
        g_asm.Emit("\x85\xc9", 2);                                            // test ecx, ecx (Human*)
        size_t s_n1 = g_asm.EmitJccShort(0x74);                               // je orig
        g_asm.Db(0x52);                                                       // push edx
        g_asm.Emit("\x8b\x51\x0c", 3);                                        // mov edx, [ecx + 0x0C] (Entity*)
        g_asm.Emit("\x85\xd2", 2);                                            // test edx, edx
        size_t s_n2 = g_asm.EmitJccShort(0x74);                               // je pop_edx
        g_asm.Db(0x3B); g_asm.Db(0x15); g_asm.Ptr(&g_st.pEntity);             // cmp edx, [g_st.pEntity]
        size_t s_ne = g_asm.EmitJccShort(0x75);                               // jne pop_edx
        g_asm.Emit("\xc6\x81\x2a\x20\x00\x00\x00", 7);                        // mov byte ptr [ecx + 0x202a], 0 (flush 0.300s bleed!)
        g_asm.PatchRel8(s_n2);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x5A);                                                       // pop edx
        g_asm.PatchRel8(s_n1);
        g_asm.PatchRel8(s_arm);
        g_asm.PatchRel8(s_van);
        g_asm.Emit("\x80\xb9\x2a\x20\x00\x00\x00", 7);                        // orig cmp byte ptr [ecx + 0x202a], 0
        g_asm.Jmp(g_base + 0x17012BBu + 7u);
        WriteHookOrRecord(0x17012BBu, 7, stub);
    }

    {   // 174) v6.23 (Pass 96Q): HumanLedge Substate [0x1064] CanAcceptCommand(cmd=1) @ +0x0669FBC (5B: e8 ef fb ff ff, 0 relocs)
        //      True root owner of wall-catch settle eject lockout: HumanLedge::CanEjectNow (+0x0669BB0) rejects
        //      cmd==1 whenever ActionItem->flags & 0x20 (Uninterruptible) is set on catch-impact clips (350-1066ms).
        //      When vanilla returns 0 AND player explicitly armed a wall eject (wall_eject_armed_f==1) past physical
        //      hand contact (85ms), override al=1 so AssassinTaskHang immediately fires LaunchWallEject (+0x066A930)
        //      with Anvil's native 0.20s AROLLBROLL BlendIn (crisp hand-touch -> weight-shift -> instant eject!).
        uintptr_t stub = g_asm.Cur();
        g_asm.Call(g_base + 0x0669BB0u);                                      // orig HumanLedge::CanEjectNow(ecx=esi)
        g_asm.Emit("\x84\xc0", 2);                                            // test al, al
        g_asm.Db(0x0F); g_asm.Db(0x85); size_t s_ok = g_asm.pos; g_asm.Dd(0); // jnz rel32 done (vanilla already allows!)
        g_asm.Db(0x9C);                                                       // pushfd
        size_t s_van = g_asm.CmpByteAbsRel32(&g_st.v4_vanilla_target_f, 0, 0x85);  // jne rel32 popfd_done
        size_t s_arm = g_asm.CmpByteAbsRel32(&g_st.wall_eject_armed_f, 0, 0x84);   // je  rel32 popfd_done
        g_asm.Db(0x60);                                                       // pushad
        g_asm.SaveAllXmm();
        g_asm.Emit("\x6a\x00", 2);                                            // push 0 (ret_addr unused for [0x1064])
        g_asm.Emit("\x6a\x00", 2);                                            // push 0 (is_climb_substate = 0)
        g_asm.Db(0x56);                                                       // push esi (HumanLedge*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&CanEarlyBreakWallCatchSettleHelper));
        g_asm.Emit("\x83\xc4\x0c", 3);                                        // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                                            // test eax, eax
        g_asm.Db(0x61);                                                       // popad (preserves ZF!)
        size_t s_no  = g_asm.EmitJccShort(0x74);                              // jz  popfd_done
        g_asm.Db(0x9D);                                                       // popfd
        g_asm.Emit("\xb0\x01", 2);                                            // mov al, 1 (break settle -> ALLOW EJECT!)
        g_asm.Jmp(g_base + 0x0669FBCu + 5u);
        g_asm.PatchRel32(s_van);
        g_asm.PatchRel32(s_arm);
        g_asm.PatchRel8(s_no);
        g_asm.Db(0x9D);                                                       // popfd
        g_asm.PatchRel32(s_ok);
        g_asm.Jmp(g_base + 0x0669FBCu + 5u);
        WriteHookOrRecord(0x0669FBCu, 5, stub);
    }

    {   // 175) v6.23 (Pass 96Q): HumanLedge Substate [0x1076] CanEjectDuringClimb @ +0x0662D00 (7B: 55 8b ec 51 8b 41 08, 0 relocs)
        //      True root owner of intermediate grab-to-grab climb-step eject lockout: vanilla blocks cmd==1 until
        //      remaining_time < 0.25s (485ms dead lock on 735ms climb steps!). Strictly whitelists the two cmd==1
        //      callers (+0x0678048 / +0x0668A55, never cmd==0x12!) and allows breakout past 120ms hand contact!
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                       // pushfd ([esp]=eflags, [esp+4]=ret_addr)
        size_t s_van = g_asm.CmpByteAbsRel32(&g_st.v4_vanilla_target_f, 0, 0x85);  // jne rel32 orig_popfd
        size_t s_arm = g_asm.CmpByteAbsRel32(&g_st.wall_eject_armed_f, 0, 0x84);   // je  rel32 orig_popfd
        g_asm.Emit("\x8b\x44\x24\x04", 4);                                    // mov eax, [esp + 4] (caller ret_addr)
        g_asm.Db(0x60);                                                       // pushad
        g_asm.SaveAllXmm();
        g_asm.Db(0x50);                                                       // push eax (ret_addr)
        g_asm.Emit("\x6a\x01", 2);                                            // push 1 (is_climb_substate = 1)
        g_asm.Db(0x51);                                                       // push ecx (HumanLedge*)
        g_asm.Call(reinterpret_cast<uintptr_t>(&CanEarlyBreakWallCatchSettleHelper));
        g_asm.Emit("\x83\xc4\x0c", 3);                                        // add esp, 12
        g_asm.RestoreAllXmm();
        g_asm.Emit("\x85\xc0", 2);                                            // test eax, eax
        g_asm.Db(0x61);                                                       // popad (preserves ZF!)
        size_t s_no  = g_asm.EmitJccShort(0x74);                              // jz  orig_popfd
        g_asm.Db(0x9D);                                                       // popfd
        g_asm.Emit("\xb0\x01\xc3", 3);                                        // mov al, 1; ret (__thiscall 0 args)
        g_asm.PatchRel32(s_van);
        g_asm.PatchRel32(s_arm);
        g_asm.PatchRel8(s_no);
        g_asm.Db(0x9D);                                                       // popfd
        g_asm.Emit("\x55\x8b\xec\x51\x8b\x41\x08", 7);                        // orig push ebp; mov ebp,esp; push ecx; mov eax,[ecx+8]
        g_asm.Jmp(g_base + 0x0662D00u + 7u);
        WriteHookOrRecord(0x0662D00u, 7, stub);
    }

    {   // 176) v6.24 (Pass 96R): Heavy Feet-Dropping Drop-Grab Height Gate @ +0x0BBEB2D (9B: 0f 2f c8 0f 86 b2 00 00 00, 0 relocs)
        //      Vanilla (+0x0BBEB25) compares drop_h (xmm0) against 2.50m (xmm1) and jumps to +0x0BBEBE8
        //      (0x0121A8B1/0x516D52DC -> 0x0121B072 -> hangwallfree_wait 0x0106F2E9: drops feet loose off the wall
        //      AND locks [Human+0x78]=1!). Raise player's threshold in Parkour/Flip/Vault to 5.50m (extreme ~2-story+
        //      drops only) so normal 2.5-5.5m parkour drops plant feet cleanly on the wall (0x01271631/0x01271639)!
        static const float kHeavyDropGrabMinH = 5.50f;
        uintptr_t stub = g_asm.Cur();
        g_asm.Db(0x9C);                                                       // pushfd
        size_t s_van = g_asm.CmpByteAbs(&g_st.v4_vanilla_target_f, 0, 0x75);  // jne orig_popfd (Roam/Combat untouched)
        g_asm.Db(0x50);                                                       // push eax
        g_asm.Emit("\x8b\x85\x2c\xff\xff\xff", 6);                            // mov eax, [ebp - 0xD4] (Entity* @ +0x0BBE885!)
        g_asm.Db(0x3B); g_asm.Db(0x05); g_asm.Ptr(&g_st.pEntity);             // cmp eax, [g_st.pEntity]
        g_asm.Db(0x58);                                                       // pop eax (preserves EFLAGS!)
        size_t s_ne  = g_asm.EmitJccShort(0x75);                              // jne orig_popfd (NPCs untouched)
        g_asm.Emit("\xf3\x0f\x10\x0d", 4); g_asm.Ptr(&kHeavyDropGrabMinH);    // movss xmm1, [kHeavyDropGrabMinH] (5.50f!)
        g_asm.PatchRel8(s_van);
        g_asm.PatchRel8(s_ne);
        g_asm.Db(0x9D);                                                       // popfd
        g_asm.Emit("\x0f\x2f\xc8", 3);                                        // orig comiss xmm1, xmm0
        g_asm.Jcc(0x86, g_base + 0x0BBEBE8u);                                 // orig jbe +0x0BBEBE8 (heavy drop-feet grab)
        g_asm.Jmp(g_base + 0x0BBEB2Du + 9u);                                  // -> +0x0BBEB36 (clean feet-on-wall grab!)
        WriteHookOrRecord(0x0BBEB2Du, 9, stub);
    }

    if (out_site_count) *out_site_count = sites;
    return g_asm.ok;
}

#ifndef ACR_UNIT_TEST_ONLY

static uint8_t* g_cave = nullptr;

static bool VerifySiteBytes(uint32_t rva, const char* hex_orig, bool add_patch = true) {
    std::vector<uint8_t> want;
    if (!ParseHex(hex_orig, want) || want.size() < 5) return false;
    const uint8_t* mem = reinterpret_cast<const uint8_t*>(g_base + rva);
    if (std::memcmp(mem, want.data(), want.size()) != 0) {
        LogLine("VERIFY FAIL at +0x%X (len=%u): found %02X %02X %02X %02X %02X != expected %s",
                rva, static_cast<unsigned>(want.size()), mem[0], mem[1], mem[2], mem[3], mem[4], hex_orig);
        return false;
    }
    if (add_patch) {
        PatchRec rec{};
        rec.rva = rva;
        rec.orig = want;
        g_patches.push_back(rec);
    }
    return true;
}

static void UninstallAllHooks() {
    for (auto& pr : g_patches) {
        if (!pr.applied) continue;
        uint8_t* dst = reinterpret_cast<uint8_t*>(g_base + pr.rva);
        DWORD oldp = 0;
        if (VirtualProtect(dst, pr.orig.size(), PAGE_EXECUTE_READWRITE, &oldp)) {
            std::memcpy(dst, pr.orig.data(), pr.orig.size());
            DWORD tmp = 0;
            VirtualProtect(dst, pr.orig.size(), oldp, &tmp);
            FlushInstructionCache(GetCurrentProcess(), dst, pr.orig.size());
        }
        pr.applied = false;
    }
    if (g_cave) {
        VirtualFree(g_cave, 0, MEM_RELEASE);
        g_cave = nullptr;
    }
}

#define CHECK_HOOK(RVA, HEXBYTES) do { if (!VerifySiteBytes((RVA), (HEXBYTES), true)) return false; } while (0)

static bool VerifyAllHookSites() {
    g_patches.clear();
    if (*reinterpret_cast<const uint32_t*>(g_base + 0xBBC866) != 0xFF602516u) {
        LogLine("Signature mismatch at +0xBBC866 (expected 0xFF602516, got 0x%08X)",
                *reinterpret_cast<const uint32_t*>(g_base + 0xBBC866));
        return false;
    }
    if (!VerifySiteBytes(0x017ECE0, "55 8b ec 80 7d 0c", false)) return false;
    if (!VerifySiteBytes(0x017F160, "55 8b ec 83 79 50 00", false)) return false;
    if (!VerifySiteBytes(0x017F810, "55 8b ec 83 79 50 00", false)) return false;
    if (!VerifySiteBytes(0x0181400, "55 8b ec 51 8d 45 08", false)) return false;
    if (!VerifySiteBytes(0x0181500, "55 8b ec 51 8d 45 08", false)) return false;
    if (!VerifySiteBytes(0x08380D0, "8b 41 20 05 00 04 00 00", false)) return false;
    if (!VerifySiteBytes(0x01BED80, "8b 41 04 85 c0", false)) return false;
    if (!VerifySiteBytes(0x0188820, "55 8b ec 51 53", false)) return false;
    if (!VerifySiteBytes(0x017FA30, "55 8b ec f3 0f 10", false)) return false;
    if (!VerifySiteBytes(0x017FB10, "55 8b ec 5d e9 b7", false)) return false;
    if (!VerifySiteBytes(0x05BC1B0, "55 8b ec 83 ec 10", false)) return false;
    if (!VerifySiteBytes(0x01BEDA0, "8b 41 04 85 c0 74 0a", false)) return false;
    if (!VerifySiteBytes(0x019C040, "53 8b dc 83 ec 08", false)) return false;
    if (!VerifySiteBytes(0x019C0C0, "55 8b ec 8a 45 08", false)) return false;
    if (!VerifySiteBytes(0x019B500, "55 8b ec 8b 01 f3 0f 10 45 08", false)) return false;
    if (!VerifySiteBytes(0x019B520, "55 8b ec 8b 01 f3 0f 10 45 08", false)) return false;
    if (!VerifySiteBytes(0x019B540, "53 8b dc 83 ec 08 83 e4 f0", false)) return false;
    if (!VerifySiteBytes(0x01814C0, "55 8b ec 51 8d 45 08", false)) return false;
    if (!VerifySiteBytes(0x0BC86A0, "53 8b dc 83 ec 08 83", false)) return false;
    if (!VerifySiteBytes(0x0BAC1D0, "53 8b dc 83 ec 08 83", false)) return false;
    if (!VerifySiteBytes(0x1702E30, "53 8b dc 83 ec 08", false)) return false;
    if (!VerifySiteBytes(0x0068B90, "55 8b ec 0f b6 81 00 01 00 00", false)) return false;
    if (!VerifySiteBytes(0x062DB00, "53 8b dc 83 ec 08 83 e4 f0 83", false)) return false;
    if (!VerifySiteBytes(0x08380F0, "8b 41 20 05 90 0b 00 00 c3", false)) return false;
    if (!VerifySiteBytes(0x042D820, "55 8b ec 8a 41 0c", false)) return false;
    if (!VerifySiteBytes(0x0BC6370, "55 8b ec 64 a1 00 00 00 00 6a", false)) return false;
    if (!VerifySiteBytes(0x006D3130, "53 8b dc 83 ec 08 83 e4 f0 83 c4 04 55 8b 6b 04", false)) return false;
    if (!VerifySiteBytes(0x004BAF10, "53 8b dc 83 ec 08 83 e4", false)) return false;
    if (!VerifySiteBytes(0x004BAAA0, "55 8b ec 53 33 db 38 99", false)) return false;

    // 38 core hooks (v1) + 5 v2 hooks + 8 v2.6..v3.5 + 4 v3.6 + 1 v3.8 mid-air graze hook = 56 sites
    CHECK_HOOK(0x0531431, "8b 4e 0c 85 c9");
    CHECK_HOOK(0x133F54D, "8b 46 08 8b 48 08");
    CHECK_HOOK(0x182932B, "66 0f d6 46 20");
    CHECK_HOOK(0x133F903, "0f 29 86 c0 23 00 00");
    CHECK_HOOK(0x0665785, "8b 4f 10 8b 51 78");
    CHECK_HOOK(0x16FFFBD, "8b 6b 04 89 6c 24 04");
    CHECK_HOOK(0x15E0C30, "55 8b ec 8b 45 10");
    CHECK_HOOK(0x06C34A4, "8b 46 08 8b 90 0c 01 00 00");
    CHECK_HOOK(0x1707070, "55 8b ec 8b 45 10");
    CHECK_HOOK(0x06D058D, "8b 6b 04 89 6c 24 04");
    CHECK_HOOK(0x0677F11, "8b ec 83 7d 08 00");
    CHECK_HOOK(0x15DA9DF, "8b 17 8b 82 d8 07 00 00");
    CHECK_HOOK(0x158FB1D, "8b 6b 04 89 6c 24 04");
    CHECK_HOOK(0x0683910, "55 8b ec 83 7d 08 00");
    CHECK_HOOK(0x1708700, "55 8b ec 8b 45 10");
    CHECK_HOOK(0x1794EDB, "0f b6 91 31 20 02 00");
    CHECK_HOOK(0x182933F, "66 0f d6 86 90 01 00 00");
    CHECK_HOOK(0x1327B18, "74 28 8b 4e 18");
    CHECK_HOOK(0x1590423, "0f 85 75 01 00 00");
    CHECK_HOOK(0x16FF032, "e8 d9 0a e9 ff");
    CHECK_HOOK(0x15DA9BD, "80 b8 30 20 00 00 00");
    CHECK_HOOK(0x068392A, "8d 8e b0 08 00 00");
    CHECK_HOOK(0x06893E4, "84 c0 0f 85 f0 05 00 00");
    CHECK_HOOK(0x16FF12B, "84 c0 74 0a 8b 42 44");
    CHECK_HOOK(0x06D113F, "0f 84 75 12 00 00");
    CHECK_HOOK(0x06D08DF, "f6 86 d0 01 00 00 40");
    CHECK_HOOK(0x06D0908, "88 45 c8 c6 45 d8 00");
    CHECK_HOOK(0x06D066E, "f6 86 d0 01 00 00 80");
    CHECK_HOOK(0x0007730, "0f 28 50 30 8b 43 08");
    CHECK_HOOK(0x16FF32B, "8b 4e 10 8d 95 40 ff ff ff");
    CHECK_HOOK(0x16FF648, "74 5c 8b 4d e8");
    CHECK_HOOK(0x16FF2E9, "0f 86 cb 03 00 00");
    CHECK_HOOK(0x6781A9, "33 c9 8d 55 f8");
    CHECK_HOOK(0x67820F, "74 63 8d 8e 54 0f 00 00");
    CHECK_HOOK(0x16F85B7, "83 45 fc 3c 40");
    CHECK_HOOK(0x16FE33C, "e8 bf 93 90 fe");
    CHECK_HOOK(0x1705401, "8b 8e f4 00 00 00");
    CHECK_HOOK(0x1705429, "e8 d2 22 90 fe");
    CHECK_HOOK(0x1705D72, "88 45 ec 76 09");
    CHECK_HOOK(0x1706299, "76 30 83 7d d4 02");
    CHECK_HOOK(0x1706125, "0f 84 cf 00 00 00");
    CHECK_HOOK(0x1705E67, "0f 84 26 01 00 00");
    CHECK_HOOK(0x133F9E2, "d9 9e 9c 23 00 00");
    CHECK_HOOK(0x1548925, "8b 45 b4 83 f8 04");
    CHECK_HOOK(0x0664141, "75 eb 83 be b0 0b 00 00 03");
    CHECK_HOOK(0x0689431, "0f 84 a5 05 00 00");
    CHECK_HOOK(0x0663CC5, "0f 85 28 01 00 00");
    CHECK_HOOK(0x0663DE8, "0f 87 31 ff ff ff");
    CHECK_HOOK(0x06644B1, "b8 03 00 00 00");
    CHECK_HOOK(0x06644BC, "75 08 39 86 b0 0b 00 00");
    CHECK_HOOK(0x066B63A, "74 09 83 be b0 0b 00 00 03");
    CHECK_HOOK(0x066416A, "f6 86 d5 0b 00 00 40");
    CHECK_HOOK(0x16FF0EC, "0f 86 8d 00 00 00");
    CHECK_HOOK(0x16FF19C, "c6 46 05 00 c6 46 06 01");
    CHECK_HOOK(0x0677F20, "e8 bb dd fe ff");
    CHECK_HOOK(0x06838B4, "e8 27 23 ff ff");
    CHECK_HOOK(0x0677EC3, "e8 68 3c ff ff");
    CHECK_HOOK(0x0688BA7, "8a 86 d5 0b 00 00");
    CHECK_HOOK(0x01E9098, "8b 48 08 85 c9");
    CHECK_HOOK(0x015FB7F, "0f 29 00 0f 28 42 10 0f 29 40 10");
    CHECK_HOOK(0x16F8566, "03 75 fc 66 8b 46 0a");
    CHECK_HOOK(0x0BB3C08, "0f 86 4b 01 00 00");

    CHECK_HOOK(0x0180D30, "55 8b ec 8b 41 08");
    CHECK_HOOK(0x062DB23, "0f 29 06 0f 28 47 10");
    CHECK_HOOK(0x1590419, "83 7b 18 02 8b 53 10");
    CHECK_HOOK(0x0BBCD3E, "8b d0 8b 43 08");
    CHECK_HOOK(0x0BBCF69, "8b 4d cc 8b 51 08");
    CHECK_HOOK(0x0BBD6C1, "8b 75 dc f3 0f 11 45 ec");
    CHECK_HOOK(0x06D7E70, "e9 7e 09 00 00");
    CHECK_HOOK(0x01B47E0, "53 8b dc 83 ec 08");
    CHECK_HOOK(0x06D68FB, "8b 46 10 8b 88 80 03 00 00");
    CHECK_HOOK(0x0600DF0, "55 8b ec 56 8b f1");
    CHECK_HOOK(0x05ED110, "55 8b ec 56 8b f1");
    CHECK_HOOK(0x0BBD81B, "81 7d e8 a3 0c c3 7e");
    CHECK_HOOK(0x15D9632, "88 45 cc 84 c0");
    CHECK_HOOK(0x15D891F, "8b 55 cc 88 82 eb 08 00 00");
    CHECK_HOOK(0x15D96CA, "0f 85 6b 01 00 00");
    CHECK_HOOK(0x15DABC5, "0f 84 3e 03 00 00");
    CHECK_HOOK(0x06D6370, "0f 86 06 01 00 00");

    // v3.163 Step 1b: 17 new ASLR-safe hook sites (total 116/116)
    CHECK_HOOK(0x1590018, "0f 28 06 0f 29 85 a0 fe ff ff");
    CHECK_HOOK(0x15D9D08, "83 c4 24 83 f8 ff");
    CHECK_HOOK(0x15D9B51, "8d 85 50 ff ff ff");
    CHECK_HOOK(0x15DAAAA, "8d 85 50 ff ff ff");
    CHECK_HOOK(0x17001D4, "e8 27 75 90 fe");
    CHECK_HOOK(0x162C49B, "e8 60 b2 9d fe");
    CHECK_HOOK(0x1703FA9, "8b 8e f4 00 00 00");
    CHECK_HOOK(0x1703FF5, "e8 06 37 90 fe");
    CHECK_HOOK(0x15DB6F1, "84 c0 74 31 83 7d 9c 01");
    CHECK_HOOK(0x170637E, "83 7d e8 07 0f 84 e6 04 00 00");
    CHECK_HOOK(0x17046FE, "83 7d e0 07 0f 84 54 04 00 00");
    CHECK_HOOK(0x16FE97B, "76 1b 0f 28 45 a0");
    CHECK_HOOK(0x17003EC, "76 1b 0f 28 45 90");
    CHECK_HOOK(0x162C532, "d9 45 e8 83 c4 0c");
    CHECK_HOOK(0x17013CA, "0f 2f d0 76 35");
    CHECK_HOOK(0x16FE836, "0f 86 22 01 00 00");
    CHECK_HOOK(0x17002A5, "0f 86 22 01 00 00");

    // v3.164: 6 new ASLR-safe hooks (total 122/122)
    CHECK_HOOK(0x15DAC48, "8d 85 50 ff ff ff");
    CHECK_HOOK(0x15DB58C, "8d 85 50 ff ff ff");
    CHECK_HOOK(0x01E8312, "0f 28 45 80 0f 29 45 f0");
    CHECK_HOOK(0x132B637, "0f 29 00 8b 49 0c");
    CHECK_HOOK(0x15DA540, "8b 8e 94 03 00 00");
    CHECK_HOOK(0x079DAE9, "e8 12 9c 86 ff");

    // v3.172: NSO query-origin, post-flat-step NSO no-RB open-air stay, & roof-edge stay hooks
    CHECK_HOOK(0x1706579, "8d 85 20 ff ff ff");
    CHECK_HOOK(0x1704900, "8d 85 60 ff ff ff");
    CHECK_HOOK(0x170658D, "84 c0 0f 84 ef 00 00 00");
    CHECK_HOOK(0x1704911, "84 c0 0f 84 84 01 00 00");
    CHECK_HOOK(0x15DB5C9, "83 c4 24 83 f8 ff");

    // v4.0: 2 new ASLR-safe CT #05 Forced Freeform hooks (total 126/126)
    CHECK_HOOK(0x1542762, "0f 86 40 04 00 00");
    CHECK_HOOK(0x162D245, "84 c0 0f 84 04 01 00 00");

    // v4.09 Pass 2h: 2 new ASLR-safe CT #14 NSO Snap & CT #13 Disable Stumble hooks (total 128/128)
    CHECK_HOOK(0x06D2679, "74 65 8b 4e 08");
    CHECK_HOOK(0x06D26E4, "0f 84 17 02 00 00");

    // v4.14 Pass 2: 2 ASLR-safe Roof-Edge Bypass hooks (updated in v4.16)
    CHECK_HOOK(0x15DB82F, "84 c0 0f 84 04 01 00 00");
    CHECK_HOOK(0x15DB86D, "0f 87 07 01 00 00");

    // v4.16: 3 new ASLR-safe HumanGround::Update Edge-Prime & Untargeted Open Edge Leap hooks (total 133/133)
    CHECK_HOOK(0x15DAD62, "0f 84 d8 00 00 00");
    CHECK_HOOK(0x15DAE66, "83 7d e8 ff 6a 00 74 35");
    CHECK_HOOK(0x15DB9C5, "8b 17 8b 42 30");

    // v4.20 Pass 1: 1 new ASLR-safe CT #19 Disable Staggered Ledge Grab hook (total 134/134)
    CHECK_HOOK(0x06D1FB7, "0f 86 a1 01 00 00");

    // v4.21 Pass 1b: 1 new ASLR-safe CT #18 Disable Wall Rebound hook (total 135/135)
    CHECK_HOOK(0x16FCDEF, "84 c0 74 15 8b 07");

    // v4.28 Pass A: 1 new ASLR-safe Action 0x58 Low-Profile Short-Hop Distance Force hook (total 136/136)
    CHECK_HOOK(0x15DB779, "80 b8 30 20 00 00 00");

    // v4.31 Pass 3B: 1 new ASLR-safe HumanGround >5.0m HighProfile Drop-Prevent Barrier Bypass hook (total 137/137)
    CHECK_HOOK(0x15DA3A2, "f3 0f 10 85 a0 fe ff ff");

    // v4.33/v4.34/v4.37/v5.66: 5 ASLR-safe FindBestParkourTarget AABB & Multi-Candidate hooks (retired #138a @ +0x15466D1)
    CHECK_HOOK(0x154670E, "0f 29 9d a0 f4 ff ff");
    CHECK_HOOK(0x1547621, "0f 84 af 0a 00 00");
    CHECK_HOOK(0x1546836, "0f 29 9d 70 f5 ff ff");
    CHECK_HOOK(0x1546921, "0f 29 a5 d0 fa ff ff");
    CHECK_HOOK(0x1546873, "0f 29 9d 20 f8 ff ff");

    // v4.40 Pass 2: 1 new ASLR-safe HumanLedgeFreeHang [esi+9] untargeted swing-peak eject unlock (total 143/143)
    CHECK_HOOK(0x16FF634, "80 7e 09 00 75 6c");

    // v4.47 Pass 2: 4 new ASLR-safe Haybale Flip Targeting hooks (Ground, NSO Run/Idle priority + CommitHaystackTarget latch, total 148/148)
    CHECK_HOOK(0x15DAC90, "0f 85 c8 00 00 00");
    CHECK_HOOK(0x1704A37, "83 f8 ff 74 52");
    CHECK_HOOK(0x17065E3, "0f 84 9b 00 00 00");
    CHECK_HOOK(0x1333320, "55 8b ec 56 57 8b f9");

    // v4.51 Section A3: 4 new ASLR-safe 3-Gate WallHang Split hooks (Gate #1 step style + Gate #3 literal wall eject)
    CHECK_HOOK(0x16FE50B, "38 81 30 20 00 00");
    CHECK_HOOK(0x1700094, "0f b6 b8 30 20 00 00");
    CHECK_HOOK(0x16FEB3B, "80 b9 2a 20 00 00 00");
    CHECK_HOOK(0x17005B5, "80 b9 2a 20 00 00 00");

    // v4.51e: 6 new ASLR-safe Pre-Gate-3 HumanHang Climb-Bypass hooks (HangController + 0x133EB10/ED20/8220/F0E0, total 158/158)
    CHECK_HOOK(0x16FE694, "f3 0f 10 45 d0");
    CHECK_HOOK(0x1700171, "8b 4d e8 d9 45 cc");
    CHECK_HOOK(0x133EB10, "55 8b ec 83 ec 18");
    CHECK_HOOK(0x133ED20, "53 8b dc 83 ec 08");
    CHECK_HOOK(0x1338220, "53 8b dc 83 ec 08");
    CHECK_HOOK(0x133F0E0, "53 8b dc 83 ec 08");

    // v4.55 Pass A: 12 verified ASLR-safe Native 2-Phase 0x02 Passover Hub hooks (total 170/170)
    CHECK_HOOK(0x16FEFDD, "84 c0 0f 84 8f 00 00 00");
    CHECK_HOOK(0x16FF03A, "83 f8 ff 74 35");
    CHECK_HOOK(0x06699DA, "e8 c1 ec 55 00");
    CHECK_HOOK(0x15901FB, "83 7e 54 01 75 2d");
    CHECK_HOOK(0x06ADB40, "f6 81 d1 01 00 00 02");
    CHECK_HOOK(0x0669945, "85 c0 0f 84 da 00 00 00");
    CHECK_HOOK(0x067D604, "0f 28 00 0f 58 c1");
    CHECK_HOOK(0x0683980, "8b ce e8 89 dc ff ff");
    CHECK_HOOK(0x0683954, "8b ce e8 25 eb fe ff");
    CHECK_HOOK(0x06C3751, "0f 86 00 02 00 00");
    CHECK_HOOK(0x06C39CB, "75 35 8b 4e 08");

    // v4.62: 3 verified ASLR-safe Half-2 Vault Action 8 Early Jump-Cut & Camera Steering hooks (total 173/173)
    CHECK_HOOK(0x0675547, "e8 24 bb b0 ff");
    CHECK_HOOK(0x0663690, "8b 41 10 83 78 60 01");
    CHECK_HOOK(0x16FEF9B, "e8 90 85 93 fe");

    // v4.77: 2 verified ASLR-safe Hiding Spot state hooks (AssassinTaskHayStack & AssassinTaskKiosk, total 175/175)
    CHECK_HOOK(0x1718470, "55 8b ec 8b 45 10");
    CHECK_HOOK(0x1716520, "55 8b ec 8b 45 10");

    // v4.81: 1 verified ASLR-safe Mid-Vault Real Running Jump takeoff_kind hook (VaultJumpCB_Exec)
    CHECK_HOOK(0x0663783, "6a 04 8d 85 70 ff ff ff");

    // v4.89: 1 verified ASLR-safe Free-Air -> HumanVault Direct Arrival hook (HumanInAir::CheckArrival)
    CHECK_HOOK(0x06D3CB0, "83 f8 01 0f 84 71 11 00 00");

    // v4.96: 2 verified ASLR-safe Ground Wall-Bump Tightening hooks (AssassinTaskGround +0x15DAD85 & EnterObstacleCollision_impl +0x05E4483)
    CHECK_HOOK(0x15DAD85, "51 0f 28 c8 d9 1c 24");
    CHECK_HOOK(0x05E4483, "f3 0f 10 4d ec");

    // v5.03 ([A-14]): 2 verified ASLR-safe HumanNSO Run/Idle Untargeted Open-Jump Fallback Gates
    CHECK_HOOK(0x1704AC4, "83 7d e4 07 0f 84 82 00 00 00");
    CHECK_HOOK(0x17066AE, "83 7d e4 07 0f 84 b9 00 00 00");

    // v5.08 (Pure Design 2 Everywhere): Block-1 Direct Close-Obstacle HumanVault Hook (+0x06C6A67/#166/#178 retired)
    CHECK_HOOK(0x15DAAFB, "8b 17 8b 52 18 6a 00");

    // v5.15: 2 verified ASLR-safe HumanHang Crouch/Stand Force-Grab Untargeted Wall-Eject Gates
    CHECK_HOOK(0x16FED33, "8b 4d e8 8b 11");
    CHECK_HOOK(0x170073D, "8b 17 8b 52 54");

    // v5.26 / v5.29: 1 verified ASLR-safe universal Leap-of-Faith block on Force-Grab & Force-Foot
    CHECK_HOOK(0x134A3F0, "8b 41 08 8b 49 0c");

    // v5.46 (Stage 1B-1b): 1 verified ASLR-safe HumanInAir::CheckArrival NSO early-bailout bypass for Mid-Air Vault
    CHECK_HOOK(0x06D34CD, "8b 46 08 8b 88 08 01 00 00");

    // v5.50/v5.67: HumanInAir mid-air rail/beam perch-snap #1 bypass
    CHECK_HOOK(0x06D24EA, "84 c0 0f 84 22 01 00 00");

    // v5.68 (Clean Pass 3): Dynamic Idle-vs-Input HumanLookAt Head/Eye Tracking
    CHECK_HOOK(0x168EFAB, "c7 45 fc 00 00 00 00");

    // v5.69 (Pass A): HumanNSO Idle & Run JumpImpulsion (0x5288EF5C) passive auto-flow gates
    CHECK_HOOK(0x17068FF, "8b 17 8b 42 30");
    CHECK_HOOK(0x1704C01, "8b 17 8b 42 30");

    // v5.77 (Pass 69C): Single-Owner ASLR-safe 0-reloc 0-interior-branch HumanGround Turn Hook
    CHECK_HOOK(0x05C913F, "d9 9e 6c 09 00 00 83 c4 0c");

    // v6.19 (Pass 96M): AssassinTaskWallRun::Update Gate #3 (+0x17012BB) — flush 0.300s ground [Human+0x202A] bleed
    CHECK_HOOK(0x17012BB, "80 b9 2a 20 00 00 00");

    // v6.23 (Pass 96Q): HumanLedge cmd==1 Wall-Catch Settle ([0x1064] +0x0669FBC) & Climb-Step ([0x1076] +0x0662D00)
    CHECK_HOOK(0x0669FBC, "e8 ef fb ff ff");
    CHECK_HOOK(0x0662D00, "55 8b ec 51 8b 41 08");

    // v6.24 (Pass 96R): Heavy Feet-Dropping Drop-Grab Height Gate (+0x0BBEB2D, 2.50m -> 5.50m, total 176/176)
    CHECK_HOOK(0x0BBEB2D, "0f 2f c8 0f 86 b2 00 00 00");
    return true;
}

#endif  // !ACR_UNIT_TEST_ONLY
