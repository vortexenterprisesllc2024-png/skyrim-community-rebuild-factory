// Pathing Null Fix 1.0.0 - SKSE plugin for Skyrim AE (Address Library)
//
// Crash it fixes (Skyrim AE 1.7.104):
//   EXCEPTION_ACCESS_VIOLATION at SkyrimSE.exe+11CC0B2  test byte ptr [rbx+0x82], 0x02
//   [0] 90654+0x12  <- [1] 90853+0x3A, with an NPC running a travel package
//   (MovementPathManagerArbiter / PathingRequest / BGSProcedureTravel on the stack).
//
// 90853 reads a path pointer and passes it to 90654 ("is this path usable?") without
// checking it. When the path is gone the pointer is null and 90654 reads address 0x82.
// 90853 is the only caller. This plugin wraps that one call: a null path answers
// "not usable", which sends 90853 down its own existing not-ready branch (unlock and
// return false). Every non-null path goes to the game's function unchanged.

#include <atomic>

namespace {
    std::atomic<std::uint32_t> g_caught{ 0 };

    struct PathUsableCheck {
        static bool thunk(void* a_path) {
            if (!a_path) {
                const auto n = ++g_caught;
                if (n <= 20 || n % 1000 == 0) {
                    SKSE::log::warn("Caught null path #{} (would have crashed at 90654+0x12).", n);
                }
                return false;
            }
            return func(a_path);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    bool Install() {
        const REL::Relocation<std::uintptr_t> site{ REL::ID(90853), 0x35 };
        const REL::Relocation<std::uintptr_t> target{ REL::ID(90654) };
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(site.address());
        if (bytes[0] != 0xE8) {
            SKSE::log::error("Call site 90853+0x35 is not a call (0x{:02X}). Game version not supported; no change made.", bytes[0]);
            return false;
        }
        const auto rel = *reinterpret_cast<const std::int32_t*>(bytes + 1);
        const auto dest = site.address() + 5 + static_cast<std::intptr_t>(rel);
        if (dest != target.address()) {
            SKSE::log::error("Call at 90853+0x35 goes to 0x{:X}, not 90654 (0x{:X}). Already patched by another mod or unsupported version; no change made.",
                dest, target.address());
            return false;
        }
        SKSE::AllocTrampoline(14);
        PathUsableCheck::func = SKSE::GetTrampoline().write_call<5>(site.address(), PathUsableCheck::thunk);
        SKSE::log::info("Hooked 90853+0x35 -> null-safe path check.");
        return true;
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Pathing Null Fix 1.0.0 loaded.");
    Install();
    return true;
}
