// Goldbrand Return 1.0.0 - SKSE plugin for Skyrim AE 1.7.104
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

    void Check() {
        auto* dh = RE::TESDataHandler::GetSingleton();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!dh || !player) return;
        auto* ref = dh->LookupForm<RE::TESObjectREFR>(kRef, kPlugin);
        auto* weap = dh->LookupForm<RE::TESObjectWEAP>(kWeap, kPlugin);
        auto* quest = dh->LookupForm<RE::TESQuest>(kQuest, kPlugin);
        auto* cell = dh->LookupForm<RE::TESObjectCELL>(kCell, kPlugin);
        if (!ref || !weap) { SKSE::log::error("Goldbrand forms not found (is {} active?)", kPlugin); return; }

        std::int32_t owned = 0;
        for (auto& [obj, data] : player->GetInventoryCounts()) if (obj == weap) owned += data;
        auto* where = ref->GetParentCell();
        const auto pos = ref->GetPosition();
        const auto stage = quest ? quest->GetCurrentStageID() : 0;
        SKSE::log::info("Goldbrand ref {:08X}: disabled={} deleted={} cell={:08X} pos=({:.0f},{:.0f},{:.0f}) base={:08X}; player owns {}; quest stage {}; player cell {:08X}",
            ref->GetFormID(), ref->IsDisabled(), ref->IsMarkedForDeletion(), where ? where->GetFormID() : 0, pos.x, pos.y, pos.z,
            ref->GetBaseObject() ? ref->GetBaseObject()->GetFormID() : 0, owned, stage,
            player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0);

        if (owned > 0) { SKSE::log::info("Player already has Goldbrand; nothing to do."); return; }
        if (quest && quest->IsCompleted()) { SKSE::log::info("Quest already completed; nothing to do."); return; }
        if (!cell || player->GetParentCell() != cell) { SKSE::log::info("Player is not in the Goldbrand dungeon; nothing done this load."); return; }
        if (ref->IsMarkedForDeletion()) { SKSE::log::warn("The Goldbrand reference is deleted; cannot restore it."); return; }

        const bool atTable = where == cell && pos.GetDistance(kTablePos) < 60.0f;
        if (ref->IsDisabled()) ref->Enable(false);
        if (where == cell) {
            if (!atTable) { ref->SetPosition(kTablePos); ref->SetAngle(kTableRot); }
            SKSE::log::info("Goldbrand enabled and set on its table.");
        } else {
            ref->MoveTo(player);
            SKSE::log::info("Goldbrand was in another cell; moved to the player.");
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
    SKSE::log::info("Goldbrand Return 1.0.0 loaded.");
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
