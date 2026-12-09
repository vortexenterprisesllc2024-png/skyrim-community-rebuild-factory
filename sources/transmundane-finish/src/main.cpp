// Transmundane Finish 1.0.0 - SKSE plugin for Skyrim AE 1.7.104
//
// Jo, Dec 9 2026: at Septimus Signus's Outpost, "Discerning the Transmundane" (DA04, Skyrim.esm 0x2D512)
// would not finish - Hermaeus Mora's voice never came. This plugin logs the quest's live state every few
// seconds (stage, stage flags, Septimus, the Oghma Infinium, the quest script's flags) and moves it along
// the way the game's own scripts would, only at the points where the vanilla quest is known to stick:
//   stage 40, all five bloods taken but stage 50 not set      -> SetStage 50          (DA04QuestScript.GotBlood)
//   stage 50, box opened, Septimus alive and never vanished   -> Septimus dies        (DA04SeptimusScript.OnDeath -> 55)
//   stage 55, player already holds the Oghma Infinium         -> SetStage 60          (Hermaeus Mora appears and speaks)
//   stage 60, still not done 90 s later, no dialogue open     -> SetStage 100 + EnableHM(false)  (quest done; book readable)
#include <chrono>
#include <thread>
#include <atomic>

namespace {
    constexpr RE::FormID kQuest = 0x0002D512;  // DA04, Skyrim.esm
    std::atomic<bool> g_ready{ false };
    std::uint16_t g_lastLogged = 0xFFFF;
    std::chrono::steady_clock::time_point g_seen60{};
    bool g_have60 = false;
    bool g_acted50 = false, g_acted55 = false, g_acted60 = false, g_acted40 = false;

    std::int32_t CountOf(RE::TESObjectREFR* who, RE::TESBoundObject* item) {
        if (!who || !item) return 0;
        std::int32_t n = 0;
        for (auto& [obj, data] : who->GetInventoryCounts()) if (obj == item) n += data;
        return n;
    }

    RE::TESObjectREFR* Alias(RE::TESQuest* q, std::string_view name) {
        for (auto* a : q->aliases) {
            if (a && a->aliasName.c_str() && name == a->aliasName.c_str()) {
                auto h = q->GetAliasedRef(a->aliasID);
                return h.get().get();
            }
        }
        return nullptr;
    }

    int ScriptBool(RE::TESQuest* q, const char* prop) {  // -1 = unreadable
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) return -1;
        auto* policy = vm->GetObjectHandlePolicy();
        if (!policy) return -1;
        const auto handle = policy->GetHandleForObject(RE::TESQuest::FORMTYPE, q);
        RE::BSTSmartPointer<RE::BSScript::Object> obj;
        if (!vm->FindBoundObject(handle, "DA04QuestScript", obj) || !obj) return -1;
        RE::BSScript::Variable v;
        if (!vm->GetPropertyValue(obj, prop, v) || !v.IsBool()) return -1;
        return v.GetBool() ? 1 : 0;
    }

    void Console(const std::string& cmd, RE::TESObjectREFR* target = nullptr) {
        auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::Script>();
        if (auto* script = factory ? factory->Create() : nullptr) {
            script->SetCommand(cmd);
            script->CompileAndRun(target);
            delete script;
        }
    }

    struct NoOp : RE::BSScript::IStackCallbackFunctor {
        void operator()(RE::BSScript::Variable) override {}
        void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}
    };

    void HideHermaeusMora(RE::TESQuest* q) {  // same call the vanilla closing dialogue makes (TIF__0003277B)
        auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
        if (!vm) return;
        const auto handle = vm->GetObjectHandlePolicy()->GetHandleForObject(RE::TESQuest::FORMTYPE, q);
        RE::BSTSmartPointer<RE::BSScript::Object> obj;
        if (!vm->FindBoundObject(handle, "DA04QuestScript", obj) || !obj) return;
        auto args = RE::MakeFunctionArguments(false);
        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> cb{ new NoOp() };
        vm->DispatchMethodCall(obj, "EnableHM", args, cb);
        SKSE::log::info("Called DA04QuestScript.EnableHM(false).");
    }

    void Check() {
        auto* q = RE::TESForm::LookupByID<RE::TESQuest>(kQuest);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!q || !player) return;
        const auto stage = q->GetCurrentStageID();
        const bool done = q->IsCompleted();
        auto* septimus = Alias(q, "Septimus");
        auto* oghmaRef = Alias(q, "OghmaInfinium");
        auto* oghmaBook = RE::TESForm::LookupByID<RE::TESBoundObject>(0x0001A332);  // Oghma Infinium book
        const auto held = CountOf(player, oghmaBook);
        const int boxOpened = ScriptBool(q, "BoxOpened");
        const int vanished = ScriptBool(q, "SeptimusVanished");

        if (stage != g_lastLogged) {
            g_lastLogged = stage;
            std::string flags;
            if (q->executedStages)
                for (auto& s : *q->executedStages)
                    flags += fmt::format(" {}:{:02X}", s.data.index, s.data.flags.underlying());
            std::string objs;
            for (auto* o : q->objectives)
                if (o) objs += fmt::format(" {}:{}", o->index, static_cast<int>(o->state.underlying()));
            auto* sa = septimus ? septimus->As<RE::Actor>() : nullptr;
            auto* cell = player->GetParentCell();
            SKSE::log::info("DA04 stage={} running={} completed={} BoxOpened={} SeptimusVanished={} OghmaHeld={}",
                stage, q->IsRunning(), done, boxOpened, vanished, held);
            SKSE::log::info("  executed stage list (index:flags):{}", flags);
            SKSE::log::info("  objectives (index:state):{}", objs);
            SKSE::log::info("  Septimus ref {:08X} dead={} disabled={} cell={:08X}; Oghma ref {:08X} cell={:08X}; player cell {:08X}",
                septimus ? septimus->GetFormID() : 0, sa ? sa->IsDead() : false, septimus ? septimus->IsDisabled() : false,
                septimus && septimus->GetParentCell() ? septimus->GetParentCell()->GetFormID() : 0,
                oghmaRef ? oghmaRef->GetFormID() : 0, oghmaRef && oghmaRef->GetParentCell() ? oghmaRef->GetParentCell()->GetFormID() : 0,
                cell ? cell->GetFormID() : 0);
        }
        if (done || !q->IsRunning()) return;

        if (stage == 40 && !g_acted40) {  // all five blood objectives (41-45) completed?
            int got = 0;
            for (auto* o : q->objectives)
                if (o && o->index >= 41 && o->index <= 45 && (o->state.get() == RE::QUEST_OBJECTIVE_STATE::kCompletedDisplayed || o->state.get() == RE::QUEST_OBJECTIVE_STATE::kCompleted)) ++got;
            if (got == 5) {
                g_acted40 = true;
                Console("setstage DA04 50");
                SKSE::log::info("All five bloods taken but stage stayed 40: ran setstage DA04 50. Stage now {}.", q->GetCurrentStageID());
            }
        }
        if (stage == 50 && !g_acted50 && boxOpened == 1 && vanished == 0) {
            auto* sa = septimus ? septimus->As<RE::Actor>() : nullptr;
            if (sa && !sa->IsDead()) {
                g_acted50 = true;
                Console("kill", sa);  // vanilla OnDeath with BoxOpened -> SetStage(55)
                SKSE::log::info("Box opened but Septimus never vanished: killed Septimus (vanilla OnDeath sets 55). Stage now {}.", q->GetCurrentStageID());
            }
        }
        if (stage == 55 && !g_acted55 && held > 0) {
            g_acted55 = true;
            Console("setstage DA04 60");
            SKSE::log::info("Player holds the Oghma Infinium at stage 55: ran setstage DA04 60 (Hermaeus Mora appears). Stage now {}.", q->GetCurrentStageID());
        }
        if (stage == 60) {
            const auto now = std::chrono::steady_clock::now();
            if (!g_have60) { g_have60 = true; g_seen60 = now; SKSE::log::info("Stage 60: Hermaeus Mora should be speaking; waiting 90 s for the dialogue to finish the quest."); }
            auto* ui = RE::UI::GetSingleton();
            const bool talking = ui && ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME);
            if (!g_acted60 && !talking && now - g_seen60 > std::chrono::seconds(90)) {
                g_acted60 = true;
                Console("setstage DA04 100");
                HideHermaeusMora(q);
                SKSE::log::info("Stage 60 held 90 s with no dialogue: ran setstage DA04 100. Stage now {} completed={}.", q->GetCurrentStageID(), q->IsCompleted());
            }
        } else {
            g_have60 = false;
        }
    }

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (!m) return;
        if (m->type == SKSE::MessagingInterface::kPostLoadGame || m->type == SKSE::MessagingInterface::kNewGame) {
            g_lastLogged = 0xFFFF;
            g_have60 = false;
            g_acted40 = g_acted50 = g_acted55 = g_acted60 = false;
            g_ready = true;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Transmundane Finish 1.0.0 loaded.");
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    std::thread([]() {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            if (!g_ready) continue;
            if (auto* t = SKSE::GetTaskInterface()) t->AddTask([]() { Check(); });
        }
    }).detach();
    return true;
}
