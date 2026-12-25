// Respawn Map 1.0.0 - SKSE plugin for Skyrim AE 1.7.104. Author: shazarburnt.
//
// Shows on the world map whether a place you have been to has respawned.
//
// The rule is the engine's own, read from SkyrimSE.exe 1.7.104:
//  - An encounter zone remembers when you left it (detachTime, in game hours). On your next visit it resets if more than
//    iHoursToRespawnCell hours have passed, or iHoursToRespawnCellCleared if its location is marked cleared (ID 19086, 18195).
//    Zones flagged "Never Resets" never do.
//  - A cell without a zone follows the same rule with its own detach time (ID 19084).
//  - All of that is in the save already, so the answer is right for places visited long before this plugin was installed.
//  - "Cleared" on the map comes from a flag that is never taken back (BGSLocation::everCleared); that is why it says nothing.
//
// On the map: a line under the marker's name, a tinted icon, and "(Respawned)" behind the name in the map's search list.
// Nothing is written to the save and no plugin slot is used.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
    // ---------------------------------------------------------------- settings
    struct Settings {
        bool line = true, tint = true, search = true, towns = false;
        std::uint32_t cReady = 0x5AFF5A, cPartly = 0xFFD24A;
        std::string tReady = "Respawned", tPartly = "Partly respawned, all in", tWait = "Respawns in", tNever = "Never respawns", tHere = "You are here",
                    tDay = "day", tDays = "days", tHour = "hour", tHours = "hours";
    } g_set;

    void ReadIni() {
        g_set = {};
        std::ifstream f("Data/SKSE/Plugins/RespawnMap.ini");
        std::string line;
        while (std::getline(f, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto eq = line.find('=');
            if (eq == std::string::npos || line[0] == ';' || line[0] == '#') continue;
            const auto trim = [](std::string s) {
                const auto a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
                return a == std::string::npos ? std::string{} : s.substr(a, b - a + 1);
            };
            const auto k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
            const auto flag = [&](const char* n, bool& o) { if (k == n) o = v != "0"; };
            const auto text = [&](const char* n, std::string& o) { if (k == n && !v.empty()) o = v; };
            const auto color = [&](const char* n, std::uint32_t& o) { if (k == n && !v.empty()) o = static_cast<std::uint32_t>(std::strtoul(v.c_str(), nullptr, 16)); };
            flag("bShowLine", g_set.line);
            flag("bTintIcons", g_set.tint);
            flag("bSearchList", g_set.search);
            flag("bCitiesAndTowns", g_set.towns);
            color("cRespawned", g_set.cReady);
            color("cPartly", g_set.cPartly);
            text("sRespawned", g_set.tReady);
            text("sPartly", g_set.tPartly);
            text("sRespawnsIn", g_set.tWait);
            text("sNever", g_set.tNever);
            text("sHere", g_set.tHere);
            text("sDay", g_set.tDay);
            text("sDays", g_set.tDays);
            text("sHour", g_set.tHour);
            text("sHours", g_set.tHours);
        }
    }

    // ---------------------------------------------------------------- what belongs to which location
    struct Unit {
        RE::BGSEncounterZone* zone = nullptr;  // either a zone ...
        RE::TESObjectCELL* cell = nullptr;     // ... or an interior cell without one
        RE::BGSLocation* loc = nullptr;
    };
    std::vector<Unit> g_units;

    void BuildUnits() {
        g_units.clear();
        auto* dh = RE::TESDataHandler::GetSingleton();
        std::size_t zones = 0, cells = 0;
        for (auto* z : dh->GetFormArray<RE::BGSEncounterZone>()) {
            if (z && z->data.location) {
                g_units.push_back({ z, nullptr, z->data.location });
                ++zones;
            }
        }
        for (auto* c : dh->interiorCells) {
            if (!c) continue;
            auto* x = c->extraList.GetByType<RE::ExtraEncounterZone>();
            if (x && x->zone && x->zone->data.location) continue;  // the zone speaks for it
            if (auto* l = c->GetLocation()) {
                g_units.push_back({ nullptr, c, l });
                ++cells;
            }
        }
        SKSE::log::info("{} encounter zones and {} interior cells without a zone belong to a location", zones, cells);
    }

    // ---------------------------------------------------------------- the rule
    enum class State { kNone, kReady, kPartly, kWait, kNever, kHere };
    struct Status {
        State state = State::kNone;
        std::uint32_t hoursLeft = 0;  // until the whole place is back
        int ready = 0, wait = 0, never = 0, loaded = 0;
    };

    std::uint32_t Hours(const char* name, std::uint32_t def) {
        auto* c = RE::GameSettingCollection::GetSingleton();
        auto* s = c ? c->GetSetting(name) : nullptr;
        return s && s->data.i > 0 ? static_cast<std::uint32_t>(s->data.i) : def;
    }

    struct Clock {
        std::uint32_t now, limit, limitCleared;
    };

    void Add(Status& s, const Clock& t, std::uint32_t left, bool cleared) {
        const std::uint32_t limit = cleared ? t.limitCleared : t.limit;
        const std::uint32_t gone = t.now > left ? t.now - left : 0;
        if (gone > limit) {
            ++s.ready;
        } else {
            ++s.wait;
            s.hoursLeft = std::max(s.hoursLeft, limit - gone + 1);
        }
    }

    void Judge(Status& s, const Clock& t, const Unit& u) {
        if (u.zone) {
            const auto& g = u.zone->gameData;
            if (!g.attachTime && !g.detachTime && !g.zoneLevel) return;  // never been there
            if (u.zone->data.flags.any(RE::ENCOUNTER_ZONE_DATA::Flag::kNeverResets)) {
                ++s.never;
            } else if (!g.detachTime || g.attachTime > g.detachTime) {
                ++s.loaded;  // not left yet
            } else {
                Add(s, t, g.detachTime, u.loc->cleared);
            }
        } else {
            auto* x = u.cell->extraList.GetByType<RE::ExtraDetachTime>();
            if (!x || !x->time) return;  // never been there
            if (x->time == 0xFFFFFFFF) ++s.ready;
            else Add(s, t, x->time, u.loc->cleared);
        }
    }

    void Close(Status& s, bool here) {
        if (here) s.state = State::kHere;
        else if (s.ready && s.wait) s.state = State::kPartly;
        else if (s.ready) s.state = State::kReady;
        else if (s.wait) s.state = State::kWait;
        else if (s.never) s.state = State::kNever;
    }

    std::string Line(const Status& s) {
        const auto span = [&]() {
            const auto h = s.hoursLeft;
            if (h < 24) return std::to_string(h) + " " + (h == 1 ? g_set.tHour : g_set.tHours);
            const auto d = (h + 23) / 24;
            return std::to_string(d) + " " + (d == 1 ? g_set.tDay : g_set.tDays);
        };
        switch (s.state) {
        case State::kReady: return g_set.tReady;
        case State::kPartly: return g_set.tPartly + " " + span();
        case State::kWait: return g_set.tWait + " " + span();
        case State::kNever: return g_set.tNever;
        case State::kHere: return g_set.tHere;
        default: return {};
        }
    }

    // ---------------------------------------------------------------- the open map
    std::vector<Status> g_status;  // one per map marker
    std::int32_t g_lastSelected = -1;
    std::uint32_t g_painted = 0;   // markers whose clip has been handled
    bool g_paintDone = true;
    bool g_open = false;

    RE::BGSLocation* Usable(RE::BGSLocation* l) {
        if (!l) return nullptr;
        constexpr RE::FormID kHold = 0x16771, kCity = 0x13168, kTown = 0x13166, kPlayerHouse = 0xFC1A3;
        if (l->HasKeywordID(kHold) || l->HasKeywordID(kPlayerHouse)) return nullptr;
        if (!g_set.towns && (l->HasKeywordID(kCity) || l->HasKeywordID(kTown))) return nullptr;
        return l;
    }

    void Evaluate(RE::MapMenu::RUNTIME_DATA2* d) {
        const auto n = d->mapMarkers.size();
        g_status.assign(n, {});
        g_lastSelected = -1;
        g_painted = 0;
        g_paintDone = false;

        auto* cal = RE::Calendar::GetSingleton();
        if (!cal || !cal->gameDaysPassed) return;
        const Clock t{ static_cast<std::uint32_t>(cal->gameDaysPassed->value * 24.0f), Hours("iHoursToRespawnCell", 240), Hours("iHoursToRespawnCellCleared", 720) };

        // marker -> location: the location that names this marker as its own, else the location the marker stands in
        std::unordered_map<RE::RefHandle, RE::BGSLocation*> own;
        for (auto* l : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
            if (!l) continue;
            if (const auto h = l->worldLocMarker.native_handle()) own.emplace(h, l);
        }
        std::unordered_map<RE::BGSLocation*, std::vector<std::uint32_t>> at;
        int places = 0, byOwn = 0;
        std::vector<std::uint32_t> second;
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto& m = d->mapMarkers[i];
            if (m.type != 0 || !m.ref) continue;
            ++places;
            if (const auto it = own.find(m.ref); it != own.end()) {
                ++byOwn;
                if (Usable(it->second)) at[it->second].push_back(i);
            } else {
                second.push_back(i);
            }
        }
        for (const auto i : second) {
            auto ref = RE::TESObjectREFR::LookupByHandle(d->mapMarkers[i].ref);
            auto* l = ref ? Usable(ref->GetCurrentLocation()) : nullptr;
            if (l) at[l].push_back(i);
        }

        const auto climb = [&](RE::BGSLocation* l) -> const std::vector<std::uint32_t>* {
            for (int k = 0; l && k < 16; ++k, l = l->parentLoc)
                if (const auto it = at.find(l); it != at.end()) return &it->second;
            return nullptr;
        };
        for (const auto& u : g_units)
            if (const auto* v = climb(u.loc))
                for (const auto i : *v) Judge(g_status[i], t, u);

        // places the game gives neither a zone nor an interior (dragon lairs, some camps): the outdoor cell under the marker
        int outdoor = 0;
        if (d->worldSpace) {
            for (const auto& [l, v] : at) {
                for (const auto i : v) {
                    auto& s = g_status[i];
                    if (s.ready || s.wait || s.never || s.loaded) continue;
                    auto ref = RE::TESObjectREFR::LookupByHandle(d->mapMarkers[i].ref);
                    if (!ref) continue;
                    const auto p = ref->GetPosition();
                    const RE::CellID id(static_cast<std::int16_t>(std::floor(p.y / 4096.0f)), static_cast<std::int16_t>(std::floor(p.x / 4096.0f)));
                    const auto it = d->worldSpace->cellMap.find(id);
                    if (it == d->worldSpace->cellMap.end() || !it->second) continue;
                    auto* z = it->second->extraList.GetByType<RE::ExtraEncounterZone>();
                    if (z && z->zone) Judge(s, t, { z->zone, nullptr, l });
                    else Judge(s, t, { nullptr, it->second, l });
                    if (s.ready || s.wait || s.never || s.loaded) ++outdoor;
                }
            }
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto* here = player ? climb(player->GetCurrentLocation()) : nullptr;
        for (std::uint32_t i = 0; i < n; ++i)
            Close(g_status[i], here && std::ranges::find(*here, i) != here->end());

        int c[6]{};
        for (const auto& s : g_status) ++c[static_cast<int>(s.state)];
        SKSE::log::info("Map: game hour {}, respawn after {} h ({} h if cleared). {} places on the map, {} by their own marker, {} usable locations, {} by the outdoor cell",
            t.now, t.limit, t.limitCleared, places, byOwn, at.size(), outdoor);
        SKSE::log::info("Map: respawned {}, partly {}, waiting {}, never {}, here {}", c[1], c[2], c[3], c[4], c[5]);
        static bool listed = false;  // the full list once per session is enough to check against
        if (listed) return;
        listed = true;
        for (std::uint32_t i = 0; i < n; ++i) {
            const auto& s = g_status[i];
            if (s.state == State::kNone) continue;
            const auto* fn = d->mapMarkers[i].fullName;
            SKSE::log::debug("  {} - {} (parts: {} back, {} waiting, {} never, {} loaded)", fn ? fn->GetFullName() : "?", Line(s), s.ready, s.wait, s.never, s.loaded);
        }
    }

    void Tint(RE::GFxValue& clip, std::uint32_t rgb) {
        RE::GFxValue icon;
        if (!clip.GetMember("IconClip", &icon) || !icon.IsDisplayObject()) return;
        RE::GRenderer::Cxform cx;
        if (!icon.GetCxform(&cx)) return;
        cx.matrix[0][0] = ((rgb >> 16) & 0xFF) / 255.0f;
        cx.matrix[1][0] = ((rgb >> 8) & 0xFF) / 255.0f;
        cx.matrix[2][0] = (rgb & 0xFF) / 255.0f;
        icon.SetCxform(cx);  // alpha (row 3) stays as the map animates it
    }

    // The map's movie makes its marker clips a few per frame. Follow behind it.
    void Paint(RE::GFxMovieView* mv) {
        RE::GFxValue list;
        if (!mv->GetVariable(&list, "WorldMap._markerList") || !list.IsArray()) return;
        const auto size = std::min<std::uint32_t>(list.GetArraySize(), static_cast<std::uint32_t>(g_status.size()));
        while (g_painted < size) {
            RE::GFxValue clip;
            if (!list.GetElement(g_painted, &clip) || !clip.IsDisplayObject()) return;  // not made yet
            const auto& s = g_status[g_painted++];
            const bool ready = s.state == State::kReady, partly = s.state == State::kPartly;
            if (!ready && !partly) continue;
            if (g_set.tint) Tint(clip, ready ? g_set.cReady : g_set.cPartly);
            if (g_set.search) {
                RE::GFxValue label;
                if (clip.GetMember("_label", &label) && label.IsString()) {
                    const std::string name = std::string(label.GetString()) + " (" + (ready ? g_set.tReady : g_set.tPartly.substr(0, g_set.tPartly.find(','))) + ")";
                    clip.SetMember("_label", RE::GFxValue(name.c_str()));
                }
            }
        }
        g_paintDone = true;
        if (g_set.search) mv->Invoke("WorldMap._locationFinder.list.InvalidateData", nullptr, nullptr, 0);
        SKSE::log::debug("Map: {} marker icons done", g_painted);
    }

    // The marker's name plate: keep what is on it, add one line.
    void Describe(RE::GFxMovieView* mv, const Status& s) {
        const auto line = Line(s);
        if (line.empty()) return;
        RE::GFxValue title;
        if (!mv->GetVariable(&title, "WorldMap.MarkerDescriptionObj.Title.text") || !title.IsString()) return;
        const std::string name = title.GetString();
        RE::GFxValue lines;
        mv->CreateArray(&lines);
        const auto push = [&](const std::string& item, const std::string& value) {
            RE::GFxValue o, i, v;
            mv->CreateObject(&o);
            mv->CreateString(&i, item.c_str());
            mv->CreateString(&v, value.c_str());
            o.SetMember("Item", i);
            o.SetMember("Value", v);
            lines.PushBack(o);
        };
        for (int k = 0; k < 8; ++k) {
            const auto base = "WorldMap.MarkerDescriptionObj.LineItem" + std::to_string(k);
            RE::GFxValue vis, item, value;
            if (!mv->GetVariable(&vis, (base + "._visible").c_str()) || !vis.IsBool() || !vis.GetBool()) break;
            mv->GetVariable(&item, (base + ".Item.text").c_str());
            mv->GetVariable(&value, (base + ".Value.text").c_str());
            std::string it = item.IsString() ? item.GetString() : "", va = value.IsString() ? value.GetString() : "";
            if (it.ends_with(": ")) it.resize(it.size() - 2);
            if (!it.empty() || !va.empty()) push(it, va);
        }
        push("", line);
        RE::GFxValue args[2];
        mv->CreateString(&args[0], name.c_str());
        args[1] = lines;
        const bool ok = mv->Invoke("WorldMap.MarkerDescriptionObj.SetDescription", nullptr, args, 2);
        static int logged = 0;
        if (logged < 5) {
            ++logged;
            SKSE::log::info("Name plate: {} | {} ({})", name, line, ok ? "shown" : "NOT shown");
        }
    }

    void AfterFrame(RE::MapMenu* menu) {
        auto* d = menu->GetRuntimeData2();
        auto* mv = menu->uiMovie.get();
        if (!d || !mv || d->mapMarkers.empty()) return;
        // a fresh marker list (map just opened, or rebuilt after a marker was placed): _nextCreateIndex starts over
        RE::GFxValue next;
        const int at = mv->GetVariable(&next, "WorldMap._nextCreateIndex") && next.IsNumber() ? static_cast<int>(next.GetNumber()) : -1;
        if (!g_open || d->mapMarkers.size() != g_status.size() || (at >= 0 && static_cast<std::uint32_t>(at) < g_painted)) {
            if (!g_open) ReadIni();
            g_open = true;
            Evaluate(d);
        }
        if (!g_paintDone && (g_set.tint || g_set.search)) Paint(mv);
        if (d->selectedMarker != g_lastSelected) {
            g_lastSelected = d->selectedMarker;
            if (g_set.line && g_lastSelected >= 0 && static_cast<std::size_t>(g_lastSelected) < g_status.size())
                Describe(mv, g_status[g_lastSelected]);
        }
    }

    struct AdvanceMovie {
        static void thunk(RE::MapMenu* menu, float interval, std::uint32_t time) {
            func(menu, interval, time);
            AfterFrame(menu);
        }
        static inline REL::Relocation<decltype(thunk)> func;
    };

    class MenuSink : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
    public:
        RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* e, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
            if (e && !e->opening && e->menuName == RE::MapMenu::MENU_NAME) g_open = false;
            return RE::BSEventNotifyControl::kContinue;
        }
        static MenuSink* Get() {
            static MenuSink s;
            return &s;
        }
    };

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (!m || m->type != SKSE::MessagingInterface::kDataLoaded) return;
        BuildUnits();
        if (auto* ui = RE::UI::GetSingleton()) ui->AddEventSink<RE::MenuOpenCloseEvent>(MenuSink::Get());
        REL::Relocation<std::uintptr_t> vt{ RE::VTABLE_MapMenu[0] };
        AdvanceMovie::func = vt.write_vfunc(0x5, AdvanceMovie::thunk);
        SKSE::log::info("Ready");
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse) {
    SKSE::Init(skse);
    spdlog::set_level(spdlog::level::debug);
    SKSE::log::info("Respawn Map 1.0.0 loaded.");
    if (!REL::Module::IsAE()) {
        SKSE::log::warn("Made for Skyrim AE; doing nothing on this version");
        return true;
    }
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
