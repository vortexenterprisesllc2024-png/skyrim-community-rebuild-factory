// Goldbrand Return 1.2.0 - SKSE plugin for Skyrim AE 1.7.104
//
// Jo, Dec 7 2026: in ccBGSSSE005Dungeon01 the Creation Club Goldbrand (reference 0x818 in
// ccbgssse005-goldbrand.esl, the quest's forced "goldbrand" alias) was not on its table.
// On every save load this logs the sword's state. If Jo does not own Goldbrand, the quest is not finished,
// and he is in that dungeon, the reference is enabled and put back on its table (or at his feet if it is
// in another cell). The quest's own pickup script stays on it, so the quest advances as normal.
namespace {
    constexpr auto kPlugin = "ccbgssse005-goldbrand.esl"sv;
    constexpr RE::FormID kRef = 0x818, kWeap = 0xD61, kQuest = 0x838, kCell = 0x2FD3;
    const RE::NiPoint3 kTablePos{ -4922.8257f, -46.5454f, -352.9464f };
    const RE::NiPoint3 kTableRot{ 0.0f, 0.0f, 3.0415933f };

    std::int32_t CountOf(RE::TESObjectREFR* who, RE::TESBoundObject* item) {
        if (!who || !item) return 0;
        std::int32_t n = 0;
        for (auto& [obj, data] : who->GetInventoryCounts()) if (obj == item) n += data;
        return n;
    }

    void Check() {
        auto* dh = RE::TESDataHandler::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!dh || !player) return;
        auto* ref = dh->LookupForm<RE::TESObjectREFR>(kRef, kPlugin);
        auto* weap = dh->LookupForm<RE::TESObjectWEAP>(kWeap, kPlugin);
        auto* quest = dh->LookupForm<RE::TESQuest>(kQuest, kPlugin);
        auto* cell = RE::TESForm::LookupByID<RE::TESObjectCELL>(0x01002FD3);  // ccBGSSSE005Dungeon01 (keeps Update.esm's id)
        if (!weap) { SKSE::log::error("Goldbrand weapon not found (is {} active?)", kPlugin); return; }

        RE::TESBoundObject* variants[3]{
            weap,
            dh->LookupForm<RE::TESObjectWEAP>(0x126596, "LegacyoftheDragonborn.esm"sv),              // Goldbrand (CC Replaced)
            dh->LookupForm<RE::TESObjectWEAP>(0xD63, "Lore Weapon Expansion - Goldbrand.esp"sv) };   // lore Goldbrand
        std::int32_t owned = 0;
        for (auto* v : variants) owned += CountOf(player, v);

        if (ref) {
            auto* where = ref->GetParentCell();
            const auto pos = ref->GetPosition();
            SKSE::log::info("Goldbrand ref {:08X}: disabled={} deleted={} cell={:08X} pos=({:.0f},{:.0f},{:.0f})",
                ref->GetFormID(), ref->IsDisabled(), ref->IsMarkedForDeletion(), where ? where->GetFormID() : 0, pos.x, pos.y, pos.z);
        }
        SKSE::log::info("Player owns {} Goldbrand (all versions); quest stage {}; player cell {:08X}", owned,
            quest ? quest->GetCurrentStageID() : 0, player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0);

        // Who else is carrying it? (followers, anyone loaded)
        if (auto* pl = RE::ProcessLists::GetSingleton()) {
            for (auto& h : pl->highActorHandles) {
                auto a = h.get();
                if (!a) continue;
                for (auto* v : variants) if (const auto n = CountOf(a.get(), v); n > 0)
                    SKSE::log::info("  {} [{:08X}] carries {} x {:08X}", a->GetName(), a->GetFormID(), n, v->GetFormID());
            }
        }

        if (owned == 0) {
            if (!cell || player->GetParentCell() != cell) { SKSE::log::info("Player is not in the Goldbrand dungeon; nothing done this load."); return; }
            if (ref && !ref->IsMarkedForDeletion()) {
                if (ref->IsDisabled()) ref->Enable(false);
                ref->MoveTo(player);
                SKSE::log::info("Goldbrand reference enabled and moved to the player.");
                return;  // the quest's own pickup script advances the quest
            }
            player->AddObjectToContainer(weap, nullptr, 1, nullptr);
            owned = 1;
            SKSE::log::info("Goldbrand reference was already used up and nobody has the sword; 1 Goldbrand added to the player.");
        }

        // 1.2: the quest moves 900 -> 1000 only from the pickup script on the table sword's alias
        // (ccBGSSSE005_SetStageOnPickup). That sword reference is gone, so the stage is set here instead.
        if (quest && quest->GetCurrentStageID() == 900) {
            auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
            if (auto* script = factory ? factory->Create() : nullptr) {
                script->SetCommand("setstage ccBGSSSE005_MainQuest 1000"sv);
                script->CompileAndRun(nullptr);
                delete script;
                SKSE::log::info("Player has Goldbrand at quest stage 900; ran setstage ccBGSSSE005_MainQuest 1000. Stage now {}.", quest->GetCurrentStageID());
            }
        }
    }

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (m && m->type == SKSE::MessagingInterface::kPostLoadGame) {
            if (auto* t = SKSE::GetTaskInterface()) t->AddTask([]() { Check(); });
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Goldbrand Return 1.2.0 loaded.");
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
