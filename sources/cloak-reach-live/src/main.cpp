// Cloak Reach Live 1.1.1 - SKSE plugin for Skyrim AE (1.6+; tested 1.7.104), companion to Control Fire, Flame, Heat & Burn
//
// Dec 9-10 2026: the cloak reach slider must really reach as far as it says - 25 ft, 50 ft, whatever is set.
//
// Read from SkyrimSE.exe 1.7.104 (disassembly, Dec 10):
//  - CloakEffect::Update (ID 34242 -> 34243): every fCloakEffectUpdateInterval seconds it collects every loaded
//    actor whose position is closer (3D, centre to centre) than  GetMagnitude() * 21.3333  units to the caster,
//    and adds the cloak's damage spell to each. No cap on that radius. GetMagnitude reads ActiveEffect+0x78 live.
//  - So the cloak's reach is its own magnitude in feet, and it can be any size.
// CFFHB's slider so far only put a "closer than X" condition on the damage spell (global 0x830, units). A condition
// can only shorten. This plugin makes the cloak itself as big as the slider says:
//  - every 0.25 s the player's active cloak effects that the slider governs get magnitude = (global - 6) / 21.3333,
//    i.e. the cloak scans exactly as far as the condition allows, so the burn lands the moment something walks in;
//  - slider at its top ("No Limit", global >= 100000) = 200 ft;
//  - the cloak scan interval is set to 0.1 s (the float the engine reads inside CloakEffect::Update);
//  - once a second it logs how far away the farthest actor burning from the cloak is.
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>
#include <unordered_map>

namespace {
    constexpr float kUnitsPerFoot = 21.3333f;
    constexpr float kInterval = 0.1f;
    constexpr float kNoLimitFeet = 200.0f;
    std::atomic<bool> g_ready{ false };
    std::unordered_map<RE::ActiveEffect*, float> g_seen;  // cloak effect -> magnitude the game gave it
    float g_lastFeet = -1.0f;
    float g_farthest = 0.0f;
    int g_tick = 0;

    RE::TESGlobal* ReachGlobal() {
        auto* dh = RE::TESDataHandler::GetSingleton();
        return dh ? dh->LookupForm<RE::TESGlobal>(0x830, "ControlFireLightHeatBurn.esl"sv) : nullptr;
    }

    // the damage spell of a cloak the slider governs carries a condition against our global
    bool SpellUsesGlobal(RE::SpellItem* spell, const RE::TESGlobal* g) {
        if (!spell || !g) return false;
        for (auto* e : spell->effects) {
            if (!e) continue;
            for (auto* c = e->conditions.head; c; c = c->next)
                if (c->data.flags.global && c->data.comparisonValue.g == g) return true;
        }
        return false;
    }

    RE::SpellItem* DamageSpell(RE::EffectSetting* m) {
        auto* f = m ? m->data.associatedForm : nullptr;
        return f ? f->As<RE::SpellItem>() : nullptr;
    }

    bool Governed(RE::EffectSetting* m, const RE::TESGlobal* g) {
        if (!m || m->GetArchetype() != RE::EffectSetting::Archetype::kCloak) return false;
        if (SpellUsesGlobal(DamageSpell(m), g)) return true;           // every cloak in CFFHB's reach patch
        return m->data.resistVariable == RE::ActorValue::kResistFire;  // any other fire cloak
    }

    void SetInterval() {
        // 1.1.1: the scan-interval float is located through an AE Address Library ID; on any other runtime only
        // the radius part runs (it uses no game-version offsets).
        if (!REL::Module::IsAE()) {
            SKSE::log::info("Not an AE runtime - cloak scan interval left at the game's default; radius control still active");
            return;
        }
        // the float CloakEffect::Update itself reads:  movss xmm0, [rip+disp]  at function + 0x2F3
        REL::Relocation<std::uintptr_t> fn{ REL::ID(34243) };
        auto* ins = reinterpret_cast<std::uint8_t*>(fn.address() + 0x2F3);
        if (ins[0] == 0xF3 && ins[1] == 0x0F && ins[2] == 0x10 && ins[3] == 0x05) {
            std::int32_t disp;
            std::memcpy(&disp, ins + 4, 4);
            auto* v = reinterpret_cast<float*>(ins + 8 + disp);
            const float old = *v;
            if (old > 0.001f && old < 10.0f) {
                *v = kInterval;
                SKSE::log::info("Cloak scan interval (the engine's own float) {} s -> {} s", old, kInterval);
                return;
            }
            SKSE::log::warn("Cloak scan interval float reads {} - left alone", old);
        } else {
            SKSE::log::warn("CloakEffect::Update bytes differ from 1.7.104 - interval not set through code");
        }
        RE::INISettingCollection* cols[2]{ RE::INISettingCollection::GetSingleton(), RE::INIPrefSettingCollection::GetSingleton() };
        for (auto* col : cols) {
            if (!col) continue;
            if (auto* s = col->GetSetting("fCloakEffectUpdateInterval:General")) {
                const float old = s->GetFloat();
                s->data.f = kInterval;
                SKSE::log::info("fCloakEffectUpdateInterval:General {} -> {} (INI collection)", old, kInterval);
                return;
            }
        }
        SKSE::log::warn("Cloak scan interval not changed");
    }

    void Check() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* g = ReachGlobal();
        if (!player || !g) return;
        const float units = g->value;
        const float feet = units >= 100000.0f ? kNoLimitFeet : (units - 6.0f) / kUnitsPerFoot;
        if (feet < 1.0f) return;
        if (std::fabs(feet - g_lastFeet) > 0.05f) {
            g_lastFeet = feet;
            g_farthest = 0.0f;
            SKSE::log::info("Reach slider global = {:.1f} units -> cloak radius {:.1f} ft (centre to centre)", units, feet);
        }
        auto* list = player->AsMagicTarget()->GetActiveEffectList();
        if (!list) return;
        RE::SpellItem* dmg[4]{};
        int n = 0;
        for (auto* ae : *list) {
            if (!ae || ae->flags.any(RE::ActiveEffect::Flag::kDispelled)) continue;
            auto* base = ae->GetBaseObject();
            if (!Governed(base, g)) continue;
            if (n < 4) dmg[n++] = DamageSpell(base);
            if (std::fabs(ae->magnitude - feet) < 0.01f) continue;
            if (!g_seen.contains(ae)) {
                g_seen[ae] = ae->magnitude;
                g_farthest = 0.0f;
                SKSE::log::info("Cloak {} [{:08X}]: the game's own radius {:.1f} ft -> {:.1f} ft", base->GetName(), base->GetFormID(), ae->magnitude, feet);
            }
            ae->magnitude = feet;
        }
        if (g_seen.size() > 64) g_seen.clear();

        // once a second: how far away is the farthest actor burning from this cloak?
        if (n == 0 || (++g_tick % 4) != 0) return;
        auto* pl = RE::ProcessLists::GetSingleton();
        if (!pl) return;
        const auto pos = player->GetPosition();
        int inRange = 0, burning = 0;
        float farDist = 0.0f;
        std::string farName;
        for (auto& h : pl->highActorHandles) {
            auto a = h.get();
            if (!a || a.get() == player || a->IsDead()) continue;
            const float d = pos.GetDistance(a->GetPosition());
            if (d >= feet * kUnitsPerFoot) continue;
            ++inRange;
            auto* fx = a->AsMagicTarget()->GetActiveEffectList();
            if (!fx) continue;
            bool hit = false;
            for (auto* e : *fx) {
                if (!e || e->flags.any(RE::ActiveEffect::Flag::kInactive, RE::ActiveEffect::Flag::kDispelled)) continue;
                if (e->GetCasterActor().get() != player) continue;
                for (int i = 0; i < n; ++i)
                    if (dmg[i] && e->spell == dmg[i]) hit = true;
                if (hit) break;
            }
            if (hit) {
                ++burning;
                if (d > farDist) { farDist = d; farName = a->GetName(); }
            }
        }
        if (burning > 0 && farDist > g_farthest + 10.0f) {
            g_farthest = farDist;
            SKSE::log::info("Burning {} of {} actors inside the radius; farthest: {} at {:.1f} ft ({:.0f} units)", burning, inRange, farName, farDist / kUnitsPerFoot, farDist);
        }
    }

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (!m) return;
        if (m->type == SKSE::MessagingInterface::kDataLoaded) SetInterval();
        if (m->type == SKSE::MessagingInterface::kPostLoadGame || m->type == SKSE::MessagingInterface::kNewGame) {
            g_seen.clear();
            g_lastFeet = -1.0f;
            g_ready = true;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Cloak Reach Live 1.1.1 loaded.");
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    std::thread([]() {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            if (!g_ready) continue;
            if (auto* t = SKSE::GetTaskInterface()) t->AddTask([]() { Check(); });
        }
    }).detach();
    return true;
}
