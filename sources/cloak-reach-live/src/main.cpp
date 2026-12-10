// Cloak Reach Live 1.0.0 - SKSE plugin for Skyrim AE 1.7.104, companion to Control Fire, Flame, Heat & Burn
//
// Jo, Dec 9 2026: with the cloak reach slider at 25 ft, Mara's Wrath only burns monsters once they are right on
// him, and only after a second or two. The CFFHB reach slider so far only works through a condition on the cloak's
// damage spell (GetDistance to the player <= global 0x830). A condition can only shorten what the cloak already
// reaches, and the game re-checks a spell condition once a second, so anything that arrives while it is false
// waits up to a second. The cloak's real radius is its own magnitude, in feet (Creation Kit: Cloak archetype).
//
// This plugin:
//  - every 0.25 s sets the magnitude of the player's active fire cloak effects to the slider's distance, so the cloak
//    itself reaches exactly that far (a hair inside the condition, so the condition is already true on arrival);
//  - sets the game's cloak scan interval fCloakEffectUpdateInterval:General to 0.1 s;
//  - logs the cloak's own magnitude before the change, so the real numbers are on record.
// Slider at its top ("everywhere", global >= 100000) leaves the cloak's own magnitude alone.
#include <atomic>
#include <cmath>
#include <chrono>
#include <thread>
#include <unordered_map>

namespace {
    constexpr float kUnitsPerFoot = 21.33f;  // the factor CFFHB uses for the slider (CFLHB_Core.ApplyReach)
    constexpr float kInterval = 0.1f;
    std::atomic<bool> g_ready{ false };
    std::unordered_map<RE::ActiveEffect*, float> g_seen;  // effect -> magnitude the game gave it

    bool IsFireCloak(const RE::EffectSetting* m) {
        if (!m || m->GetArchetype() != RE::EffectSetting::Archetype::kCloak) return false;
        if (m->data.resistVariable == RE::ActorValue::kResistFire) return true;
        auto* f = m->GetFile(0);
        return f && f->GetFilename() == "ccbgssse014-spellpack01.esl"sv && (m->GetLocalFormID() == 0x849);  // Mara's Wrath
    }

    void SetInterval() {
        RE::INISettingCollection* cols[2]{ RE::INISettingCollection::GetSingleton(), RE::INIPrefSettingCollection::GetSingleton() };
        for (auto* col : cols) {
            if (!col) continue;
            if (auto* s = col->GetSetting("fCloakEffectUpdateInterval:General")) {
                const float old = s->GetFloat();
                s->data.f = kInterval;
                SKSE::log::info("fCloakEffectUpdateInterval:General {} -> {}", old, kInterval);
                return;
            }
        }
        SKSE::log::warn("fCloakEffectUpdateInterval:General not found in the INI setting collections");
    }

    void Check() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!player || !dh) return;
        auto* g = dh->LookupForm<RE::TESGlobal>(0x830, "ControlFireLightHeatBurn.esl"sv);
        if (!g) return;
        const float units = g->value;
        if (units >= 100000.0f) return;
        const float feet = units / kUnitsPerFoot * 0.97f;
        auto* list = player->AsMagicTarget()->GetActiveEffectList();
        if (!list) return;
        for (auto* ae : *list) {
            if (!ae || ae->flags.any(RE::ActiveEffect::Flag::kDispelled)) continue;
            auto* base = ae->GetBaseObject();
            if (!IsFireCloak(base)) continue;
            if (std::fabs(ae->magnitude - feet) < 0.01f) continue;
            if (!g_seen.contains(ae)) {
                g_seen[ae] = ae->magnitude;
                SKSE::log::info("Fire cloak {} [{:08X}]: game magnitude (radius, ft) {:.1f} -> {:.1f} (slider global {:.0f} units)",
                    base->GetName(), base->GetFormID(), ae->magnitude, feet, units);
            }
            ae->magnitude = feet;
        }
        if (g_seen.size() > 64) g_seen.clear();
    }

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (!m) return;
        if (m->type == SKSE::MessagingInterface::kDataLoaded) SetInterval();
        if (m->type == SKSE::MessagingInterface::kPostLoadGame || m->type == SKSE::MessagingInterface::kNewGame) {
            g_seen.clear();
            SetInterval();
            g_ready = true;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Cloak Reach Live 1.0.0 loaded.");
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
