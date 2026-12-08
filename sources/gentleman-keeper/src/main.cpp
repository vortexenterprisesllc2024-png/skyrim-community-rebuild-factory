// Gentleman Keeper 1.0.0 - SKSE plugin for Skyrim AE 1.7.104
//
// Jo, Dec 8 2026: after Flower Girls scenes his character shows a hole where TNG's genitals should be,
// and re-equipping clothes does not bring them back.
// Data: TNG (TheNewGentleman.esp) gives each actor an equipped armor item in slot 52 (TNG_Genital*,
// BOD2 0x00400000). Flower Girls strips actors with UnequipAll (dxAliasActorBase), which also unequips
// that item, and only re-equips the clothes it took off.
// Fix: every 2 seconds, if the player has nothing in the body slot (32) and nothing in slot 52, and a TNG
// slot-52 item is in the inventory but not worn, it is equipped again. Covering clothes are left to TNG.
namespace {
    using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
    std::atomic<bool> g_ready{ false };
    std::atomic<std::uint32_t> g_fixed{ 0 };

    bool FromTNG(RE::TESForm* f) {
        auto* file = f ? f->GetFile(0) : nullptr;
        return file && _stricmp(file->GetFilename().data(), "TheNewGentleman.esp") == 0;
    }

    std::atomic<bool> g_reported{ false };

    void Report(RE::PlayerCharacter* player) {
        auto* body = player->GetWornArmor(Slot::kBody);
        auto* s52 = player->GetWornArmor(Slot::kModPelvisSecondary);
        SKSE::log::info("Player: body slot {:08X}, slot 52 {:08X}", body ? body->GetFormID() : 0, s52 ? s52->GetFormID() : 0);
        std::uint32_t n = 0;
        for (auto& [obj, data] : player->GetInventory()) {
            if (!obj || !FromTNG(obj)) continue;
            ++n;
            SKSE::log::info("  TNG item in inventory: {:08X} x{} worn={}", obj->GetFormID(), data.first, data.second && data.second->IsWorn());
        }
        if (!n) SKSE::log::info("  No TNG items in the player's inventory.");
    }

    void Check() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded()) return;
        if (!g_reported.exchange(true)) Report(player);
        if (player->GetWornArmor(Slot::kBody) || player->GetWornArmor(Slot::kModPelvisSecondary)) return;
        RE::TESObjectARMO* item = nullptr;
        for (auto& [obj, data] : player->GetInventory()) {
            auto* armo = obj ? obj->As<RE::TESObjectARMO>() : nullptr;
            if (!armo || data.first <= 0 || !FromTNG(armo) || !armo->HasPartOf(Slot::kModPelvisSecondary)) continue;
            if ((armo->GetFormID() & 0xFFF) == 0xAFF) continue;  // TNG_GenitalCover
            if (data.second && data.second->IsWorn()) return;    // already worn
            item = armo;
        }
        if (!item) return;
        RE::ActorEquipManager::GetSingleton()->EquipObject(player, item, nullptr, 1, nullptr, false, false, false, true);
        const auto n = ++g_fixed;
        if (n <= 50 || n % 100 == 0) { SKSE::log::info("Re-equipped TNG item {:08X} on the player (#{}).", item->GetFormID(), n); g_reported = false; }
    }

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (m && (m->type == SKSE::MessagingInterface::kPostLoadGame || m->type == SKSE::MessagingInterface::kNewGame)) { g_ready = true; g_reported = false; }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Gentleman Keeper 1.0.0 loaded.");
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    std::thread([]() {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(2));
            if (!g_ready) continue;
            if (auto* t = SKSE::GetTaskInterface()) t->AddTask([]() { Check(); });
        }
    }).detach();
    return true;
}
