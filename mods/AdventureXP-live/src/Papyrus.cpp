#include "AdventureXP/PCH.h"
#include "AdventureXP/Papyrus.h"
#include "AdventureXP/Config.h"
#include "AdventureXP/Presets.h"
#include "AdventureXP/Version.h"
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace AdventureXP::Papyrus
{
    namespace
    {
        RE::BSFixedString GetVersion(RE::StaticFunctionTag*)
        {
            return ADVENTUREXP_VERSION_STRING;
        }

        std::int32_t GetPresetCount(RE::StaticFunctionTag*)
        {
            return static_cast<std::int32_t>(kPlayStylePackCount);
        }

        RE::BSFixedString GetPresetId(RE::StaticFunctionTag*, std::int32_t index)
        {
            const auto* pack = PackAt(static_cast<std::size_t>(index));
            return pack ? pack->id : "";
        }

        RE::BSFixedString GetPresetName(RE::StaticFunctionTag*, std::int32_t index)
        {
            const auto* pack = PackAt(static_cast<std::size_t>(index));
            return pack ? pack->displayName : "";
        }

        RE::BSFixedString GetActivePreset(RE::StaticFunctionTag*)
        {
            return Config::Get().presetId;
        }

        bool ApplyPreset(RE::StaticFunctionTag*, RE::BSFixedString id)
        {
            const bool ok = Config::Get().ApplyPreset(id.c_str());
            if (ok) {
                logger::info("Papyrus applied play-style pack '{}'", Config::Get().presetId);
            }
            return ok;
        }

        float* WeightPtr(std::string_view category)
        {
            auto& w = Config::Get().weights;
            if (CompareIgnoreCase(category, "quests") == 0 || CompareIgnoreCase(category, "quest") == 0) {
                return &w.quests;
            }
            if (CompareIgnoreCase(category, "discovery") == 0 || CompareIgnoreCase(category, "explore") == 0) {
                return &w.discovery;
            }
            if (CompareIgnoreCase(category, "clears") == 0 || CompareIgnoreCase(category, "clear") == 0) {
                return &w.clears;
            }
            if (CompareIgnoreCase(category, "combat") == 0 || CompareIgnoreCase(category, "kills") == 0) {
                return &w.combat;
            }
            if (CompareIgnoreCase(category, "reading") == 0) {
                return &w.reading;
            }
            if (CompareIgnoreCase(category, "crafting") == 0) {
                return &w.crafting;
            }
            if (CompareIgnoreCase(category, "skillups") == 0 || CompareIgnoreCase(category, "skill") == 0) {
                return &w.skillups;
            }
            return nullptr;
        }

        float GetCategoryWeight(RE::StaticFunctionTag*, RE::BSFixedString category)
        {
            if (const auto* ptr = WeightPtr(category.c_str())) {
                return *ptr;
            }
            return 0.0f;
        }

        void SetCategoryWeight(RE::StaticFunctionTag*, RE::BSFixedString category, float weight)
        {
            if (auto* ptr = WeightPtr(category.c_str())) {
                *ptr = Math::ClampPercent(weight);
                Config::Get().presetId = "custom";
            }
        }

        float GetGlobalXPPercent(RE::StaticFunctionTag*)
        {
            return Config::Get().globalXPPercent;
        }

        void SetGlobalXPPercent(RE::StaticFunctionTag*, float percent)
        {
            auto& cfg = Config::Get();
            const float clamped = Math::ClampPercent(percent);
            cfg.globalXPPercent = clamped;
            // Same store as the other MCM settings: AdventureXP.ini next to the DLL.
            // Cosave only tracks awarded ids. Without this write, the next
            // kDataLoaded reloads fGlobalXPPercent=100 over a lower slider value.
            cfg.WriteFloat("General", "fGlobalXPPercent", clamped);
            logger::info("Global XP slider {:.4g}% (wrote fGlobalXPPercent)", clamped);
        }

        bool GetEnabled(RE::StaticFunctionTag*)
        {
            return Config::Get().enabled;
        }

        void SetEnabled(RE::StaticFunctionTag*, bool enabled)
        {
            Config::Get().enabled = enabled;
        }

        float* QuestTypePtr(std::string_view name)
        {
            auto& q = Config::Get().questTypes;
            if (CompareIgnoreCase(name, "main") == 0) {
                return &q.main;
            }
            if (CompareIgnoreCase(name, "guild") == 0) {
                return &q.guild;
            }
            if (CompareIgnoreCase(name, "daedric") == 0) {
                return &q.daedric;
            }
            if (CompareIgnoreCase(name, "side") == 0) {
                return &q.side;
            }
            if (CompareIgnoreCase(name, "misc") == 0) {
                return &q.misc;
            }
            if (CompareIgnoreCase(name, "civilwar") == 0) {
                return &q.civilWar;
            }
            if (CompareIgnoreCase(name, "dlc") == 0) {
                return &q.dlc;
            }
            if (CompareIgnoreCase(name, "other") == 0) {
                return &q.other;
            }
            return nullptr;
        }

        float* PlaceTypePtr(std::string_view name)
        {
            auto& p = Config::Get().placeTypes;
            if (CompareIgnoreCase(name, "default") == 0) {
                return &p.def;
            }
            if (CompareIgnoreCase(name, "city") == 0) {
                return &p.city;
            }
            if (CompareIgnoreCase(name, "dungeon") == 0) {
                return &p.dungeon;
            }
            if (CompareIgnoreCase(name, "cave") == 0) {
                return &p.cave;
            }
            if (CompareIgnoreCase(name, "nordic") == 0) {
                return &p.nordic;
            }
            if (CompareIgnoreCase(name, "dwemer") == 0) {
                return &p.dwemer;
            }
            if (CompareIgnoreCase(name, "fort") == 0) {
                return &p.fort;
            }
            if (CompareIgnoreCase(name, "camp") == 0) {
                return &p.camp;
            }
            if (CompareIgnoreCase(name, "dragon") == 0 || CompareIgnoreCase(name, "dragonlair") == 0) {
                return &p.dragon;
            }
            if (CompareIgnoreCase(name, "mine") == 0) {
                return &p.mine;
            }
            return nullptr;
        }

        float GetQuestTypeWeight(RE::StaticFunctionTag*, RE::BSFixedString name)
        {
            if (const auto* ptr = QuestTypePtr(name.c_str())) {
                return *ptr;
            }
            return 0.0f;
        }

        void SetQuestTypeWeight(RE::StaticFunctionTag*, RE::BSFixedString name, float weight)
        {
            if (auto* ptr = QuestTypePtr(name.c_str())) {
                *ptr = Math::ClampPercent(weight);
            }
        }

        float GetPlaceTypeWeight(RE::StaticFunctionTag*, RE::BSFixedString name)
        {
            if (const auto* ptr = PlaceTypePtr(name.c_str())) {
                return *ptr;
            }
            return 0.0f;
        }

        void SetPlaceTypeWeight(RE::StaticFunctionTag*, RE::BSFixedString name, float weight)
        {
            if (auto* ptr = PlaceTypePtr(name.c_str())) {
                *ptr = Math::ClampPercent(weight);
            }
        }
        std::vector<std::pair<std::string, int>>& QuestRows()
        {
            static std::vector<std::pair<std::string, int>> rows;
            return rows;
        }

        std::vector<std::pair<std::string, int>>& DiscoveryRows()
        {
            static std::vector<std::pair<std::string, int>> rows;
            return rows;
        }

        std::vector<std::pair<std::string, int>>& ClearRows()
        {
            static std::vector<std::pair<std::string, int>> rows;
            return rows;
        }

        std::vector<std::pair<std::string, float>>& SkillRows()
        {
            static std::vector<std::pair<std::string, float>> rows;
            return rows;
        }

        int FindStoredInt(const std::vector<std::pair<std::string, int>>& rows, std::string_view key, int fallback)
        {
            for (const auto& row : rows) {
                if (CompareIgnoreCase(row.first, key) == 0) {
                    return row.second;
                }
            }
            return fallback;
        }

        void StoreInt(std::vector<std::pair<std::string, int>>& rows, std::string_view key, int value)
        {
            for (auto& row : rows) {
                if (CompareIgnoreCase(row.first, key) == 0) {
                    row.second = value;
                    return;
                }
            }
            rows.emplace_back(std::string(key), value);
        }

        float FindStoredFloat(const std::vector<std::pair<std::string, float>>& rows, std::string_view key, float fallback)
        {
            for (const auto& row : rows) {
                if (CompareIgnoreCase(row.first, key) == 0) {
                    return row.second;
                }
            }
            return fallback;
        }

        void StoreFloat(std::vector<std::pair<std::string, float>>& rows, std::string_view key, float value)
        {
            for (auto& row : rows) {
                if (CompareIgnoreCase(row.first, key) == 0) {
                    row.second = value;
                    return;
                }
            }
            rows.emplace_back(std::string(key), value);
        }

        int DefaultQuestAmount(std::string_view key)
        {
            if (CompareIgnoreCase(key, "Objectives") == 0) return 12;
            if (CompareIgnoreCase(key, "None") == 0) return 80;
            if (CompareIgnoreCase(key, "Main") == 0) return 120;
            if (CompareIgnoreCase(key, "Misc") == 0) return 50;
            if (CompareIgnoreCase(key, "Daedric") == 0) return 100;
            if (CompareIgnoreCase(key, "Dawnguard") == 0 || CompareIgnoreCase(key, "Dragonborn") == 0) return 90;
            return 80;
        }

        int DefaultDiscoveryAmount(std::string_view key)
        {
            if (CompareIgnoreCase(key, "City") == 0 || CompareIgnoreCase(key, "DragonLair") == 0 || CompareIgnoreCase(key, "CastleKarstaag") == 0 || CompareIgnoreCase(key, "MiraakTemple") == 0) return 40;
            if (CompareIgnoreCase(key, "Castle") == 0 || CompareIgnoreCase(key, "DwemerRuin") == 0 || CompareIgnoreCase(key, "TelvanniTower") == 0) return 35;
            if (CompareIgnoreCase(key, "Cave") == 0 || CompareIgnoreCase(key, "Default") == 0 || CompareIgnoreCase(key, "DaedricShrine") == 0 || CompareIgnoreCase(key, "Fort") == 0 || CompareIgnoreCase(key, "NordicRuin") == 0 || CompareIgnoreCase(key, "NordicTower") == 0 || CompareIgnoreCase(key, "OrcStronghold") == 0 || CompareIgnoreCase(key, "Town") == 0) return 30;
            if (CompareIgnoreCase(key, "Altar") == 0 || CompareIgnoreCase(key, "Docks") == 0 || CompareIgnoreCase(key, "Doomstone") == 0 || CompareIgnoreCase(key, "GiantCamp") == 0 || CompareIgnoreCase(key, "ImperialTower") == 0 || CompareIgnoreCase(key, "Lighthouse") == 0 || CompareIgnoreCase(key, "Mine") == 0 || CompareIgnoreCase(key, "NordicDwelling") == 0 || CompareIgnoreCase(key, "Shipwreck") == 0 || CompareIgnoreCase(key, "StandingStone") == 0 || CompareIgnoreCase(key, "Settlement") == 0) return 25;
            if (CompareIgnoreCase(key, "Camp") == 0 || CompareIgnoreCase(key, "Clearing") == 0 || CompareIgnoreCase(key, "Grove") == 0 || CompareIgnoreCase(key, "Landmark") == 0 || CompareIgnoreCase(key, "MilitaryCamp") == 0 || CompareIgnoreCase(key, "Pass") == 0) return 20;
            return 15;
        }

        int DefaultClearAmount(std::string_view key)
        {
            if (CompareIgnoreCase(key, "DragonLair") == 0) return 150;
            if (CompareIgnoreCase(key, "MiraakTemple") == 0) return 140;
            if (CompareIgnoreCase(key, "CastleKarstaag") == 0 || CompareIgnoreCase(key, "DwemerRuin") == 0) return 120;
            if (CompareIgnoreCase(key, "Fort") == 0 || CompareIgnoreCase(key, "NordicRuin") == 0 || CompareIgnoreCase(key, "TelvanniTower") == 0) return 110;
            if (CompareIgnoreCase(key, "Cave") == 0 || CompareIgnoreCase(key, "Default") == 0 || CompareIgnoreCase(key, "NordicTower") == 0 || CompareIgnoreCase(key, "OrcStronghold") == 0) return 100;
            if (CompareIgnoreCase(key, "GiantCamp") == 0 || CompareIgnoreCase(key, "Mine") == 0) return 90;
            if (CompareIgnoreCase(key, "DaedricShrine") == 0 || CompareIgnoreCase(key, "ImperialTower") == 0 || CompareIgnoreCase(key, "MilitaryCamp") == 0 || CompareIgnoreCase(key, "NordicDwelling") == 0 || CompareIgnoreCase(key, "Shipwreck") == 0) return 80;
            if (CompareIgnoreCase(key, "Grove") == 0) return 70;
            if (CompareIgnoreCase(key, "Camp") == 0) return 60;
            if (CompareIgnoreCase(key, "Pass") == 0) return 50;
            if (CompareIgnoreCase(key, "Clearing") == 0) return 40;
            return 0;
        }

        void MirrorQuestAmount(std::string_view key, int amount)
        {
            auto& cfg = Config::Get();
            const float pct = static_cast<float>((std::max)(0, (std::min)(amount, 100)));
            if (CompareIgnoreCase(key, "Main") == 0) cfg.questTypes.main = pct;
            else if (CompareIgnoreCase(key, "Daedric") == 0) cfg.questTypes.daedric = pct;
            else if (CompareIgnoreCase(key, "Side") == 0) cfg.questTypes.side = pct;
            else if (CompareIgnoreCase(key, "Misc") == 0) cfg.questTypes.misc = pct;
            else if (CompareIgnoreCase(key, "CivilWar") == 0) cfg.questTypes.civilWar = pct;
            else if (CompareIgnoreCase(key, "College") == 0 || CompareIgnoreCase(key, "Thieves") == 0 || CompareIgnoreCase(key, "Brotherhood") == 0 || CompareIgnoreCase(key, "Companions") == 0) cfg.questTypes.guild = pct;
            else if (CompareIgnoreCase(key, "Dawnguard") == 0 || CompareIgnoreCase(key, "Dragonborn") == 0) cfg.questTypes.dlc = pct;
            else if (CompareIgnoreCase(key, "Objectives") == 0) cfg.questStageXP = static_cast<float>(amount);
            else if (CompareIgnoreCase(key, "None") == 0) cfg.questCompleteXP = static_cast<float>(amount);
        }

        bool GetShowMessages(RE::StaticFunctionTag*)
        {
            return Config::Get().showXPMessages;
        }

        void SetShowMessages(RE::StaticFunctionTag*, bool show)
        {
            Config::Get().showXPMessages = show;
            Config::Get().WriteBool("General", "bShowXPMessages", show);
        }

        bool GetAwardKilling(RE::StaticFunctionTag*)
        {
            return Config::Get().awardKilling;
        }

        void SetAwardKilling(RE::StaticFunctionTag*, bool enabled)
        {
            Config::Get().awardKilling = enabled;
            Config::Get().WriteBool("General", "bAwardKilling", enabled);
        }

        bool GetAwardReading(RE::StaticFunctionTag*)
        {
            return Config::Get().awardReading;
        }

        void SetAwardReading(RE::StaticFunctionTag*, bool enabled)
        {
            Config::Get().awardReading = enabled;
            Config::Get().WriteBool("General", "bAwardReading", enabled);
        }

        std::int32_t GetQuestXP(RE::StaticFunctionTag*, RE::BSFixedString name)
        {
            const std::string_view key = name.c_str();
            return FindStoredInt(QuestRows(), key, DefaultQuestAmount(key));
        }

        void SetQuestXP(RE::StaticFunctionTag*, RE::BSFixedString name, std::int32_t amount)
        {
            const std::string_view key = name.c_str();
            StoreInt(QuestRows(), key, amount);
            MirrorQuestAmount(key, amount);
        }

        std::int32_t GetDiscoveryXP(RE::StaticFunctionTag*, RE::BSFixedString name)
        {
            const std::string_view key = name.c_str();
            return FindStoredInt(DiscoveryRows(), key, DefaultDiscoveryAmount(key));
        }

        void SetDiscoveryXP(RE::StaticFunctionTag*, RE::BSFixedString name, std::int32_t amount)
        {
            StoreInt(DiscoveryRows(), name.c_str(), amount);
        }

        std::int32_t GetClearXP(RE::StaticFunctionTag*, RE::BSFixedString name)
        {
            const std::string_view key = name.c_str();
            return FindStoredInt(ClearRows(), key, DefaultClearAmount(key));
        }

        void SetClearXP(RE::StaticFunctionTag*, RE::BSFixedString name, std::int32_t amount)
        {
            StoreInt(ClearRows(), name.c_str(), amount);
        }

        float GetSkillWeight(RE::StaticFunctionTag*, RE::BSFixedString name)
        {
            return FindStoredFloat(SkillRows(), name.c_str(), 100.0f);
        }

        void SetSkillWeight(RE::StaticFunctionTag*, RE::BSFixedString name, float weight)
        {
            StoreFloat(SkillRows(), name.c_str(), weight);
        }

    }

    bool Register(RE::BSScript::IVirtualMachine* vm)
    {
        if (!vm) {
            return false;
        }
        vm->RegisterFunction("GetVersion", "AdventureXP", GetVersion);
        vm->RegisterFunction("GetPresetCount", "AdventureXP", GetPresetCount);
        vm->RegisterFunction("GetPresetId", "AdventureXP", GetPresetId);
        vm->RegisterFunction("GetPresetName", "AdventureXP", GetPresetName);
        vm->RegisterFunction("GetActivePreset", "AdventureXP", GetActivePreset);
        vm->RegisterFunction("ApplyPreset", "AdventureXP", ApplyPreset);
        vm->RegisterFunction("GetCategoryWeight", "AdventureXP", GetCategoryWeight);
        vm->RegisterFunction("SetCategoryWeight", "AdventureXP", SetCategoryWeight);
        vm->RegisterFunction("GetGlobalXPPercent", "AdventureXP", GetGlobalXPPercent);
        vm->RegisterFunction("SetGlobalXPPercent", "AdventureXP", SetGlobalXPPercent);
        vm->RegisterFunction("GetEnabled", "AdventureXP", GetEnabled);
        vm->RegisterFunction("SetEnabled", "AdventureXP", SetEnabled);
        vm->RegisterFunction("GetQuestTypeWeight", "AdventureXP", GetQuestTypeWeight);
        vm->RegisterFunction("SetQuestTypeWeight", "AdventureXP", SetQuestTypeWeight);
        vm->RegisterFunction("GetPlaceTypeWeight", "AdventureXP", GetPlaceTypeWeight);
        vm->RegisterFunction("SetPlaceTypeWeight", "AdventureXP", SetPlaceTypeWeight);
        vm->RegisterFunction("GetShowMessages", "AdventureXP", GetShowMessages);
        vm->RegisterFunction("SetShowMessages", "AdventureXP", SetShowMessages);
        vm->RegisterFunction("GetAwardKilling", "AdventureXP", GetAwardKilling);
        vm->RegisterFunction("SetAwardKilling", "AdventureXP", SetAwardKilling);
        vm->RegisterFunction("GetAwardReading", "AdventureXP", GetAwardReading);
        vm->RegisterFunction("SetAwardReading", "AdventureXP", SetAwardReading);
        vm->RegisterFunction("GetQuestXP", "AdventureXP", GetQuestXP);
        vm->RegisterFunction("SetQuestXP", "AdventureXP", SetQuestXP);
        vm->RegisterFunction("GetDiscoveryXP", "AdventureXP", GetDiscoveryXP);
        vm->RegisterFunction("SetDiscoveryXP", "AdventureXP", SetDiscoveryXP);
        vm->RegisterFunction("GetClearXP", "AdventureXP", GetClearXP);
        vm->RegisterFunction("SetClearXP", "AdventureXP", SetClearXP);
        vm->RegisterFunction("GetSkillWeight", "AdventureXP", GetSkillWeight);
        vm->RegisterFunction("SetSkillWeight", "AdventureXP", SetSkillWeight);
        logger::info("Registered AdventureXP Papyrus API (own natives — not zax Experience)");
        return true;
    }
}
