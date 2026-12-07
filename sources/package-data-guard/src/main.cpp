// Package Data Guard 1.0.0 - SKSE plugin for Skyrim AE 1.7.104 (Address Library)
//
// Crash fixed: SkyrimSE.exe+45C19F (Address Library 28181+0x12F), "call [r8+8]" on a garbage vtable.
// 28181 fetches a package data entry for a procedure (seen: BGSProcedurePursue on Belethor running a
// runtime-made package, crash-2026-12-07-07-29-55 and -12-22-06), converts it to its primary base with
// "lea rbx,[rax-8]" and calls a virtual on it. When the entry is a different data type (seen: a
// BGSPackageDataBool), rax-8 is not an object and the game crashes.
//
// Fix: at 28181+0xF7 the fetched entry is checked first. If the object at entry-8 does not carry a vtable
// that lives in SkyrimSE.exe, the entry is treated as missing (the game's own "no data" path).
namespace {
    std::uintptr_t g_imgLo = 0, g_imgHi = 0;
    std::atomic<std::uint32_t> g_caught{ 0 };

    bool InImage(std::uintptr_t a) { return a >= g_imgLo && a < g_imgHi; }

    std::uintptr_t ReadPtr(std::uintptr_t a, bool& ok) {
        __try { ok = true; return *reinterpret_cast<std::uintptr_t*>(a); }
        __except (EXCEPTION_EXECUTE_HANDLER) { ok = false; return 0; }
    }

    // Called from the stub with the fetched entry in rcx; returns it, or 0 if unusable.
    std::uintptr_t __cdecl Validate(std::uintptr_t a_entry) {
        if (!a_entry) return 0;
        bool ok = false;
        const auto vtbl = ReadPtr(a_entry - 8, ok);
        if (ok && InImage(vtbl)) {
            const auto fn = ReadPtr(vtbl + 8, ok);
            if (ok && InImage(fn)) return a_entry;
        }
        const auto n = ++g_caught;
        if (n <= 20 || n % 1000 == 0)
            SKSE::log::info("Caught package data of the wrong type (#{}, entry {:X}); treated as missing.", n, a_entry);
        return 0;
    }

    bool Install() {
        const auto base = REL::Module::get().base();
        g_imgLo = base;
        // exact image size from the PE header
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
        g_imgHi = base + nt->OptionalHeader.SizeOfImage;

        const REL::Relocation<std::uintptr_t> fn{ REL::ID(28181) };
        const auto site = fn.address() + 0xF7;
        static constexpr std::uint8_t expected[]{ 0x48, 0x85, 0xC0, 0x48, 0x8D, 0x58, 0xF8, 0x49, 0x0F, 0x44, 0xDC };
        if (std::memcmp(reinterpret_cast<const void*>(site), expected, sizeof(expected)) != 0) {
            SKSE::log::error("28181+0xF7 does not look as expected; not hooking (game is unchanged).");
            return false;
        }
        SKSE::AllocTrampoline(128);
        auto& tr = SKSE::GetTrampoline();
        // stub: save volatiles, rcx=rax, call Validate, restore, redo "test rax,rax; lea rbx,[rax-8]", jump back
        static constexpr std::uint8_t pre[]{
            0x51, 0x52, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53,  // push rcx rdx r8 r9 r10 r11
            0x48, 0x83, 0xEC, 0x20,                                      // sub rsp,20h (keeps 16-byte alignment)
            0x48, 0x89, 0xC1,                                            // mov rcx,rax
            0x48, 0xB8 };                                                // mov rax, imm64
        static constexpr std::uint8_t post[]{
            0xFF, 0xD0,                                                  // call rax
            0x48, 0x83, 0xC4, 0x20,                                      // add rsp,20h
            0x41, 0x5B, 0x41, 0x5A, 0x41, 0x59, 0x41, 0x58, 0x5A, 0x59,  // pop r11 r10 r9 r8 rdx rcx
            0x48, 0x85, 0xC0,                                            // test rax,rax
            0x48, 0x8D, 0x58, 0xF8,                                      // lea rbx,[rax-8]
            0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 };                        // jmp [rip+0]
        const std::size_t len = sizeof(pre) + 8 + sizeof(post) + 8;
        auto* stub = static_cast<std::uint8_t*>(tr.allocate(len));
        std::size_t o = 0;
        std::memcpy(stub + o, pre, sizeof(pre)); o += sizeof(pre);
        const auto fnAddr = reinterpret_cast<std::uint64_t>(&Validate);
        std::memcpy(stub + o, &fnAddr, 8); o += 8;
        std::memcpy(stub + o, post, sizeof(post)); o += sizeof(post);
        const std::uint64_t back = site + 7;  // the cmove
        std::memcpy(stub + o, &back, 8);
        tr.write_branch<5>(site, reinterpret_cast<std::uintptr_t>(stub));
        REL::safe_fill(site + 5, 0x90, 2);
        SKSE::log::info("Hooked 28181+0xF7 -> package data entries are type-checked.");
        return true;
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Package Data Guard 1.0.0 loaded.");
    Install();
    return true;
}
