// Null Light Fix 1.0.0 - SKSE plugin for Skyrim AE 1.7.104 (Address Library)
//
// Crash fixed: SkyrimSE.exe+150E437 (Address Library 106342+0x37), "test byte ptr [rax+0xF4], 1" with rax = 0.
// The shadow scene's light pass (106335 and 7 other callers) hands each BSLight to 106342, which reads
// BSLight::light (NiLight*, +0x48) and uses it without a null check. A BSLight whose NiLight was already
// released (seen when an NPC died, crash-2026-12-05-16-08-02) crashes the render thread.
//
// Fix: detour the function entry; a BSLight with no NiLight is skipped for that frame.
namespace {
    using Fn = std::uintptr_t(void*, void*);
    Fn* g_original = nullptr;
    std::atomic<std::uint32_t> g_caught{ 0 };

    std::uintptr_t Thunk(void* a_scene, void* a_bsLight) {
        if (!a_bsLight || !*reinterpret_cast<void**>(static_cast<std::uint8_t*>(a_bsLight) + 0x48)) {
            const auto n = ++g_caught;
            if (n <= 20 || n % 1000 == 0) SKSE::log::info("Caught light with no NiLight (#{}); skipped.", n);
            return 0;
        }
        return g_original(a_scene, a_bsLight);
    }

    bool Install() {
        const REL::Relocation<std::uintptr_t> fn{ REL::ID(106342) };
        const auto entry = fn.address();
        static constexpr std::uint8_t expected[]{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20 };
        static constexpr std::uint8_t expectedUse[]{ 0x48, 0x8B, 0x43, 0x48, 0xF6, 0x80, 0xF4, 0x00, 0x00, 0x00, 0x01 };
        if (std::memcmp(reinterpret_cast<const void*>(entry), expected, sizeof(expected)) != 0 ||
            std::memcmp(reinterpret_cast<const void*>(entry + 0x33), expectedUse, sizeof(expectedUse)) != 0) {
            SKSE::log::error("106342 does not look as expected; not hooking (game is unchanged).");
            return false;
        }
        SKSE::AllocTrampoline(64);
        auto& tr = SKSE::GetTrampoline();
        auto* stub = static_cast<std::uint8_t*>(tr.allocate(19));
        std::memcpy(stub, reinterpret_cast<const void*>(entry), 5);  // mov [rsp+10h], rbx
        stub[5] = 0xFF; stub[6] = 0x25;                               // jmp qword ptr [rip+0]
        std::memset(stub + 7, 0, 4);
        const std::uint64_t back = entry + 5;
        std::memcpy(stub + 11, &back, sizeof(back));
        g_original = reinterpret_cast<Fn*>(stub);
        tr.write_branch<5>(entry, reinterpret_cast<std::uintptr_t>(&Thunk));
        SKSE::log::info("Hooked 106342 entry -> lights with no NiLight are skipped.");
        return true;
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Null Light Fix 1.0.0 loaded.");
    Install();
    return true;
}
