// Flower Girls Effects On 1.0.0 - SKSE plugin for Skyrim AE 1.7.104
//
// Jo, Dec 8 2026: in Flower Girls scenes the climax animation plays but no effect appears.
// Flower Girls only shows its climax effect (dxEjaculationEffect, meshes\flowergirls\*.nif) when the global
// dxUseEjaculation (FlowerGirls SE.esm 0x6D5EEE) is 1; it ships as 0. This sets it to 1 on every new game
// and save load, and logs the value it found.
namespace {
    void Apply(const char* when) {
        auto* dh = RE::TESDataHandler::GetSingleton();
        auto* g = dh ? dh->LookupForm<RE::TESGlobal>(0x6D5EEE, "FlowerGirls SE.esm"sv) : nullptr;
        if (!g) { SKSE::log::error("{}: dxUseEjaculation not found (is FlowerGirls SE.esm active?)", when); return; }
        const float before = g->value;
        g->value = 1.0f;
        SKSE::log::info("{}: dxUseEjaculation {} -> 1", when, before);
    }
    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (!m) return;
        if (m->type == SKSE::MessagingInterface::kPostLoadGame) Apply("save loaded");
        else if (m->type == SKSE::MessagingInterface::kNewGame) Apply("new game");
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    SKSE::log::info("Flower Girls Effects On 1.0.0 loaded.");
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
