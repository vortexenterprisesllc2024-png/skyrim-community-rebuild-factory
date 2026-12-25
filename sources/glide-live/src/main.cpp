// Glide Live 1.0.0 - an SKSE plugin for Skyrim AE 1.7.104, companion to Animated Wings Ultimate. Author: shazarburnt.
//
// Animated Wings Ultimate glides by lowering one engine setting, fInAirFallingCharGravityMult:Havok, while Jump is held.
// It does that from a Papyrus script. When the script engine is busy (combat, cloaks, many followers) the script gets its
// Jump-down, its updates and its Jump-up seconds late and in the wrong order, and the glide drops out.
//
// Read from SkyrimSE.exe 1.7.104: the in-air physics step (ID 80098) does, every step while falling,
//     velocity += thatSetting * controllerGravity * dt
// so every moment the setting is back at normal adds fall speed that stays for the rest of the glide.
//
// This plugin does the same job inside the engine, every frame:
//   Jump held for the mod's own activation delay + wings on + in the air + not flying / riding / swimming
//     -> the setting is held at (normal x the mod's own glide percentage), whatever the late script writes;
//   the fall speed already built up is eased down to a glide sink speed, so pressing Jump in mid-fall catches;
//   Jump released, landed, wings off -> normal gravity at once.
// The mod's MCM values are used live (glide on/off, glide gravity %, activation delay). Its script stays in charge of flight.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <string>

namespace {
    using clk = std::chrono::steady_clock;
    constexpr auto kAWU = "Animated Wings Ultimate.esp"sv;
    constexpr auto kRing = "P1FlyingRing.esp"sv;

    RE::TESGlobal* g_off = nullptr;     // AFW_GlideEffectDisabled
    RE::TESGlobal* g_mod = nullptr;     // AFW_GlideGravityModifier (percent)
    RE::TESGlobal* g_delay = nullptr;   // AFW_GlideActivationDelay (seconds)
    RE::TESGlobal* g_flying = nullptr;  // FlyingToggle
    RE::Setting* g_grav = nullptr;
    float g_base = 1.35f;

    // INI
    float g_maxSink = 4.0f;      // metres per second (1 m = 70 units); 0 = leave the fall speed alone
    float g_catchRate = 3.0f;    // how quickly extra fall speed fades, per second
    float g_airDelay = 0.15f;    // activation delay when Jump is pressed while already in the air

    // Jump key, written by the input sink on the main thread
    bool g_jump = false;
    bool g_pressedInAir = false;
    clk::time_point g_downAt{};
    clk::time_point g_lastSeen{};

    // glide state
    bool g_gliding = false;
    bool g_checkedWings = false;
    bool g_wings = false;
    clk::time_point g_start{};
    float g_startZ = 0.0f;
    float g_startSink = 0.0f;
    float g_ground = 0.0f;  // seconds without being in the air
    int g_overwrites = 0;

    float Secs(clk::time_point a, clk::time_point b) { return std::chrono::duration<float>(b - a).count(); }

    void ReadIni() {
        std::ifstream f("Data/SKSE/Plugins/GlideLive.ini");
        std::string line;
        while (std::getline(f, line)) {
            const auto eq = line.find('=');
            if (eq == std::string::npos || line[0] == ';' || line[0] == '#') continue;
            auto key = line.substr(0, eq);
            std::erase_if(key, [](char c) { return c == ' ' || c == '\t'; });
            float v = 0.0f;
            try { v = std::stof(line.substr(eq + 1)); } catch (...) { continue; }
            if (key == "fMaxSinkSpeed") g_maxSink = std::clamp(v, 0.0f, 100.0f);
            else if (key == "fCatchRate") g_catchRate = std::clamp(v, 0.1f, 50.0f);
            else if (key == "fMidAirDelay") g_airDelay = std::clamp(v, 0.0f, 5.0f);
        }
        SKSE::log::info("Settings: max sink {} m/s, catch rate {}/s, mid-air delay {} s", g_maxSink, g_catchRate, g_airDelay);
    }

    bool InAir(RE::PlayerCharacter* p) {
        if (p->IsInMidair()) return true;
        bool jump = false;
        return p->GetGraphVariableBool("bInJumpState", jump) && jump;
    }

    // is a wing effect (the one that carries the AFW_MagicEffect script) active on the player?
    bool WingsOn(RE::PlayerCharacter* p) {
        auto* svm = RE::SkyrimVM::GetSingleton();
        RE::BSScript::IVirtualMachine* vm = svm ? svm->GetVMRuntimeData().impl.get() : nullptr;
        auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
        auto* list = p->AsMagicTarget()->GetActiveEffectList();
        if (!policy || !list) return false;
        for (auto* ae : *list) {
            if (!ae || ae->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled)) continue;
            auto* base = ae->GetBaseObject();
            if (!base || base->GetArchetype() != RE::EffectSetting::Archetype::kScript) continue;
            const auto h = policy->GetHandleForObject(RE::ActiveEffect::VMTYPEID, ae);
            if (h == policy->EmptyHandle()) continue;
            RE::BSTSmartPointer<RE::BSScript::Object> obj;
            if (vm->FindBoundObject(h, "AFW_MagicEffect", obj) && obj) return true;
        }
        return false;
    }

    float Target() { return g_base * std::clamp(g_mod ? g_mod->value : 5.0f, 0.0f, 100.0f) / 100.0f; }

    void End(const char* why, RE::PlayerCharacter* p) {
        const float z = p ? p->GetPositionZ() : 0.0f;
        SKSE::log::info("Glide end after {:.2f} s: {}. Height change {:.0f}; the script changed gravity {} times and was overruled",
            Secs(g_start, clk::now()), why, z - g_startZ, g_overwrites);
        g_gliding = false;
        if (g_grav) g_grav->data.f = g_base;
    }

    void Frame(RE::PlayerCharacter* p, float dt) {
        if (!g_grav || !g_flying || !p) return;
        const auto now = clk::now();
        float& grav = g_grav->data.f;
        const bool flying = g_flying->value != 0.0f;

        if (flying) {  // flight owns gravity
            if (g_gliding) {
                SKSE::log::info("Glide end after {:.2f} s: flight started", Secs(g_start, now));
                g_gliding = false;
            }
            return;
        }
        if (!g_gliding && grav >= 0.5f && std::fabs(grav - g_base) > 0.001f) {
            SKSE::log::info("Normal gravity is {} (was {})", grav, g_base);
            g_base = grav;
        }
        // Held Jump sends an event every frame. Nothing for a while (menu, alt-tab, controls off) = not held.
        if (g_jump && Secs(g_lastSeen, now) > 0.3f) g_jump = false;

        const float target = Target();
        const bool enabled = !g_off || g_off->value == 0.0f;

        if (!g_gliding) {
            // the late script can leave exactly the glide value behind after the glide is over
            if (std::fabs(grav - target) < 0.002f && target < 0.5f) {
                grav = g_base;
            }
            if (!g_jump || !enabled) return;
            const float menuDelay = g_delay && g_delay->value >= 0.05f ? g_delay->value : 0.35f;
            const float need = g_pressedInAir ? std::min(menuDelay, g_airDelay) : menuDelay;
            if (Secs(g_downAt, now) < need) return;
            if (!InAir(p) || p->IsOnMount() || p->AsActorState()->IsSwimming() || p->IsDead()) return;
            if (!g_checkedWings) {
                g_checkedWings = true;
                g_wings = WingsOn(p);
                if (!g_wings) SKSE::log::info("Jump held in the air, but no wing effect is active");
            }
            if (!g_wings) return;
            auto* c = p->GetCharController();
            g_gliding = true;
            g_start = now;
            g_startZ = p->GetPositionZ();
            g_startSink = c ? c->outVelocity.quad.m128_f32[2] : 0.0f;
            g_ground = 0.0f;
            g_overwrites = 0;
            grav = target;
            SKSE::log::info("Glide start: Jump held {:.2f} s{}, vertical speed {:.2f} m/s, gravity {} -> {}, in combat: {}",
                Secs(g_downAt, now), g_pressedInAir ? " (pressed in the air)" : "", g_startSink, g_base, target, p->IsInCombat());
            return;
        }

        // gliding
        if (!g_jump) return End("Jump released", p);
        if (!enabled) return End("glide switched off", p);
        if (p->IsOnMount()) return End("on a mount", p);
        if (p->AsActorState()->IsSwimming()) return End("in water", p);
        if (InAir(p)) {
            g_ground = 0.0f;
        } else if ((g_ground += dt) > 0.15f) {
            g_checkedWings = false;
            return End("landed", p);
        }
        if (std::fabs(grav - target) > 0.0001f) {
            ++g_overwrites;
            grav = target;
        }
        if (g_maxSink > 0.0f) {
            if (auto* c = p->GetCharController()) {
                float& vz = c->outVelocity.quad.m128_f32[2];
                if (vz < -g_maxSink) vz = -g_maxSink + (vz + g_maxSink) * std::exp(-g_catchRate * std::clamp(dt, 0.0f, 0.1f));
            }
        }
    }

    struct PlayerUpdate {
        static void thunk(RE::PlayerCharacter* p, float dt) {
            Frame(p, dt);
            func(p, dt);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    class JumpSink : public RE::BSTEventSink<RE::InputEvent*> {
    public:
        RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* list, RE::BSTEventSource<RE::InputEvent*>*) override {
            auto* ue = RE::UserEvents::GetSingleton();
            if (!list || !ue) return RE::BSEventNotifyControl::kContinue;
            for (auto* e = *list; e; e = e->next) {
                auto* b = e->AsButtonEvent();
                if (!b || b->QUserEvent() != ue->jump) continue;
                const auto now = clk::now();
                if (b->IsPressed()) {
                    g_lastSeen = now;
                    if (!g_jump) {
                        g_jump = true;
                        g_checkedWings = false;
                        const float held = std::clamp(b->HeldDuration(), 0.0f, 60.0f);
                        g_downAt = now - std::chrono::duration_cast<clk::duration>(std::chrono::duration<float>(held));
                        auto* p = RE::PlayerCharacter::GetSingleton();
                        g_pressedInAir = p && p->Is3DLoaded() && InAir(p);
                    }
                } else {
                    g_jump = false;
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
        static JumpSink* Get() {
            static JumpSink s;
            return &s;
        }
    };

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (!m) return;
        if (m->type == SKSE::MessagingInterface::kDataLoaded) {
            ReadIni();
            auto* dh = RE::TESDataHandler::GetSingleton();
            g_off = dh->LookupForm<RE::TESGlobal>(0x867, kAWU);
            g_mod = dh->LookupForm<RE::TESGlobal>(0x868, kAWU);
            g_delay = dh->LookupForm<RE::TESGlobal>(0x86A, kAWU);
            g_flying = dh->LookupForm<RE::TESGlobal>(0x002, kRing);
            if (auto* col = RE::INISettingCollection::GetSingleton()) g_grav = col->GetSetting("fInAirFallingCharGravityMult:Havok");
            if (!g_mod || !g_flying || !g_grav) {
                SKSE::log::warn("Animated Wings Ultimate {}, FlyingToggle {}, gravity setting {} - doing nothing",
                    g_mod ? "found" : "MISSING", g_flying ? "found" : "MISSING", g_grav ? "found" : "MISSING");
                g_grav = nullptr;
                return;
            }
            if (g_grav->data.f >= 0.5f) g_base = g_grav->data.f;
            if (auto* in = RE::BSInputDeviceManager::GetSingleton()) in->PrependEventSink(JumpSink::Get());
            REL::Relocation<std::uintptr_t> vt{ RE::VTABLE_PlayerCharacter[0] };
            PlayerUpdate::func = vt.write_vfunc(0xAD, PlayerUpdate::thunk);
            SKSE::log::info("Ready. Normal gravity {}, glide {}% of it, activation delay {} s", g_base, g_mod->value, g_delay ? g_delay->value : -1.0f);
        }
        if (m->type == SKSE::MessagingInterface::kPreLoadGame || m->type == SKSE::MessagingInterface::kNewGame) {
            if (g_gliding && g_grav) g_grav->data.f = g_base;
            g_gliding = g_jump = g_checkedWings = false;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Glide Live 1.0.0 loaded.");
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
