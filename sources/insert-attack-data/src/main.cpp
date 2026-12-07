// Insert Attack Data 1.0.8 (clean rebuild) - SKSE plugin for Skyrim AE (Address Library)
//
// Same job and same JSON format as InsertAttackData (tktk11, MIT): on TESRace::LoadForm, add or
// change BGSAttackData records from Data/Meshes/AttackData/*.json. Keys: behavior graph path,
// race editor id, or "<plugin name> <6 hex form id>".
//
// Why this rebuild exists: the 1.0.5 CommonLibNG build crashed Skyrim 1.7.104 at startup
// (EngineFixes tbbmalloc getTLS, free-list pointer overwritten with the text "attackSt", on the
// same thread right after the plugin's last "Created NEW attack data" line). This version only
// touches the game's map through CommonLib's BSTHashMap and the game's own BGSAttackData ctor.
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <map>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <vector>

namespace {
    using json = nlohmann::json;
    using EventMap = std::map<std::string, json>;
    std::unordered_map<std::string, EventMap> g_settings;

    std::string Lower(std::string s) {
        for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
    }

    bool LoadJsonFiles() {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path dir{ "Data/Meshes/AttackData" };
        fs::directory_iterator it(dir, ec);
        if (ec) {
            SKSE::log::warn("JSON directory not found ({}); nothing to do.", dir.string());
            return false;
        }
        for (const auto& entry : it) {
            std::error_code fec;
            if (!entry.is_regular_file(fec)) continue;
            if (Lower(entry.path().extension().string()) != ".json") continue;
            std::ifstream in(entry.path());
            if (!in) { SKSE::log::error("Cannot read {}", entry.path().string()); continue; }
            const json root = json::parse(in, nullptr, false, true);
            if (root.is_discarded() || !root.is_object()) {
                SKSE::log::error("Invalid JSON in {}; file skipped.", entry.path().string());
                continue;
            }
            std::size_t events = 0;
            for (const auto& [key, evs] : root.items()) {
                if (key.empty() || !evs.is_object()) continue;
                auto& out = g_settings[Lower(key)];
                for (const auto& [evName, fields] : evs.items()) {
                    if (evName.empty() || !fields.is_object()) continue;
                    out[evName] = fields;
                    ++events;
                }
            }
            SKSE::log::info("{}: {} attack events", entry.path().filename().string(), events);
        }
        return !g_settings.empty();
    }

    void SetFlag(RE::AttackData& d, RE::AttackData::AttackFlag f, bool on) {
        if (on) d.flags.set(f); else d.flags.reset(f);
    }

    void Apply(RE::BGSAttackData* ad, const json& fields) {
        using F = RE::AttackData::AttackFlag;
        auto& d = ad->data;
        for (const auto& [rawName, v] : fields.items()) {
            const auto n = Lower(rawName);
            if (v.is_number()) {
                const auto f = v.get<float>();
                if (n == "damagemult") d.damageMult = f;
                else if (n == "attackchance") d.attackChance = f;
                else if (n == "attackangle") d.attackAngle = f;
                else if (n == "strikeangle") d.strikeAngle = f;
                else if (n == "stagger") d.staggerOffset = f;
                else if (n == "knockdown") d.knockDown = f;
                else if (n == "recoverytime") d.recoveryTime = f;
                else if (n == "staminamult") d.staminaMult = f;
                else SKSE::log::warn("Unknown number field \"{}\"", rawName);
            } else if (v.is_boolean()) {
                const auto b = v.get<bool>();
                if (n == "ignoreweapon") SetFlag(d, F::kIgnoreWeapon, b);
                else if (n == "bashattack") SetFlag(d, F::kBashAttack, b);
                else if (n == "powerattack") SetFlag(d, F::kPowerAttack, b);
                else if (n == "leftattack") SetFlag(d, F::kChargeAttack, b);  // bit 3, "leftAttack" in the JSON format
                else if (n == "rotatingattack") SetFlag(d, F::kRotatingAttack, b);
                else SKSE::log::warn("Unknown true/false field \"{}\"", rawName);
            } else {
                SKSE::log::warn("Field \"{}\" is neither a number nor true/false; skipped.", rawName);
            }
        }
    }

    std::string FormKey(RE::FormID id) {
        const auto index = static_cast<std::uint8_t>(id >> 24);
        if (index == 0) return std::format("{:06x}", id & 0x00FFFFFF);
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh) return {};
        const RE::TESFile* file = index == 0xFE
            ? dh->LookupLoadedLightModByIndex(static_cast<std::uint16_t>((id >> 12) & 0xFFF))
            : dh->LookupLoadedModByIndex(index);
        if (!file) return {};
        return std::format("{} {:06x}", Lower(std::string(file->GetFilename())), index == 0xFE ? (id & 0xFFF) : (id & 0x00FFFFFF));
    }

    void OnRaceLoaded(RE::TESRace* race) {
        if (!race || !race->attackDataMap) return;
        auto& map = race->attackDataMap->attackDataMap;

        std::string keys[3];
        if (const char* model = race->behaviorGraphs[0].GetModel()) keys[0] = Lower(model);
        if (const char* edid = race->formEditorID.c_str()) keys[1] = Lower(edid);
        keys[2] = FormKey(race->GetFormID());

        std::uint32_t added = 0, changed = 0;
        for (const auto& key : keys) {
            if (key.empty()) continue;
            const auto found = g_settings.find(key);
            if (found == g_settings.end()) continue;
            for (const auto& [evName, fields] : found->second) {
                const RE::BSFixedString ev(evName);
                RE::BGSAttackData* ad = nullptr;
                if (const auto it = map.find(ev); it != map.end()) {
                    ad = it->second.get();
                    if (ad) ++changed;
                } else if ((ad = RE::BGSAttackData::Create()) != nullptr) {
                    ad->event = ev;
                    map.insert({ ev, RE::NiPointer<RE::BGSAttackData>(ad) });
                    ++added;
                }
                if (ad) Apply(ad, fields);
            }
        }
        if (added || changed) {
            SKSE::log::info("{} [{:08X}]: {} added, {} changed", race->formEditorID.c_str(), race->GetFormID(), added, changed);
        }
    }

    // 1.0.7: no hook during plugin loading. The 1.0.5 and 1.0.6 builds both changed race tables inside
    // TESRace::LoadForm and the game still crashed at startup (heap free-list overwritten with "attackSt",
    // crash-2026-12-06-16-36-05). All races are now patched once, after every plugin has finished loading.
    // Raw view of a BGSAttackDataMap's hash-table storage (map at +0x10, entries pointer at +0x38).
    void* EntriesOf(RE::BGSAttackDataMap* m) { return m ? *reinterpret_cast<void**>(reinterpret_cast<std::uint8_t*>(m) + 0x38) : nullptr; }

    // SEH wrapper: a race whose table is already damaged is skipped instead of taking the game down.
    bool SafePatch(RE::TESRace* race) {
        __try {
            OnRaceLoaded(race);
            return true;
        } __except (1) {
            return false;
        }
    }

    // 1.0.8: two different attack-data maps that point at the SAME storage are not safe to grow: growing one
    // frees storage the other still uses. Such races are logged and left as they are.
    void PatchAllRaces() {
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh) { SKSE::log::error("No TESDataHandler; nothing patched."); return; }
        auto& races = dh->GetFormArray<RE::TESRace>();

        std::unordered_map<void*, std::vector<RE::BGSAttackDataMap*>> byEntries;
        for (auto* race : races) {
            if (!race || !race->attackDataMap) continue;
            auto* m = race->attackDataMap.get();
            auto& v = byEntries[EntriesOf(m)];
            if (std::find(v.begin(), v.end(), m) == v.end()) v.push_back(m);
        }
        std::unordered_set<RE::BGSAttackDataMap*> unsafe;
        for (auto& [entries, maps] : byEntries) {
            if (entries && maps.size() > 1) for (auto* m : maps) unsafe.insert(m);
        }
        SKSE::log::info("{} distinct attack-data maps; {} share storage with another map.", byEntries.size(), unsafe.size());

        std::uint32_t done = 0, skippedShared = 0, failed = 0;
        for (auto* race : races) {
            if (!race) continue;
            if (race->attackDataMap && unsafe.contains(race->attackDataMap.get())) {
                ++skippedShared;
                SKSE::log::warn("Skipped {} [{:08X}]: its attack-data storage is shared with another race.", race->formEditorID.c_str(), race->GetFormID());
                continue;
            }
            if (SafePatch(race)) ++done;
            else {
                ++failed;
                SKSE::log::error("Race {:08X} {}: attack-data table was already damaged; left as is.", race->GetFormID(), race->formEditorID.c_str());
            }
        }
        SKSE::log::info("Done: {} races checked, {} skipped (shared storage), {} damaged.", done, skippedShared, failed);
    }

    void OnMessage(SKSE::MessagingInterface::Message* a_msg) {
        if (a_msg && a_msg->type == SKSE::MessagingInterface::kDataLoaded) PatchAllRaces();
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("InsertAttackData 1.0.8 (clean rebuild, patches after data load, guarded) loaded.");
    if (!LoadJsonFiles()) return true;
    if (auto* messaging = SKSE::GetMessagingInterface(); !messaging || !messaging->RegisterListener(OnMessage)) {
        SKSE::log::error("Could not register for the data-loaded message; nothing will be patched.");
    } else {
        SKSE::log::info("Waiting for data load; races are patched once all plugins are loaded.");
    }
    return true;
}
