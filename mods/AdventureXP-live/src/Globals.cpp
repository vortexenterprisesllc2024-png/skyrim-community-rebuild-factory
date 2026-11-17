#include "AdventureXP/PCH.h"
#include "AdventureXP/Globals.h"

namespace AdventureXP
{
    namespace
    {
        RE::TESGlobal* g_percent{ nullptr };

        RE::TESGlobal* LookupPercent()
        {
            if (g_percent) {
                return g_percent;
            }
            g_percent = RE::TESForm::LookupByEditorID<RE::TESGlobal>("AdventureXP_Percent");
            return g_percent;
        }
    }

    void BindGlobals()
    {
        if (LookupPercent()) {
            logger::info("Bound TESGlobal AdventureXP_Percent from AdventureXP.esl");
        } else {
            logger::warn("AdventureXP_Percent global not found — ESL missing or not loaded. Plugin still awards XP.");
        }
    }

    void SetPercentGlobal(float)
    {
        // Do not write AdventureXP_Percent. SyncGlobal used to store the level-bar
        // percent here, and ProgressPercent clamps that at 100 while a level is
        // waiting (Survival sleep-to-level, xp past the threshold). The next award
        // then forced the global back to 100, wiping a lower value set for testing.
        // The XP scale is fGlobalXPPercent / the MCM Global XP slider, not this global.
    }
}
