#include "AdventureXP/PCH.h"

#include "AdventureXP/PlayerXp.h"
#include "AdventureXP/Config.h"
#include "AdventureXP/Globals.h"
#include "AdventureXP/Messages.h"
#include "AdventureXP/XpMath.h"

// 4.2.12 â€” level-up integrity. Written against CommonLibSSE-NG v8.0.1 (d13d10a0).
//
// THE BUG (Jo lost level 25 to it, 2026-09-23): the old TryLevelUp called
// AdvanceLevel(true) the instant xp crossed the threshold, then UNCONDITIONALLY wrote
// data->xp = leftover and played the fanfare â€” never checking that GetLevel() moved.
// Under Survival Mode the engine defers the level until sleep, so AdvanceLevel did not
// take, the XP was already burned to leftover, and Jo woke at 24 with the bar at ~20%.
//
// THE FIX: the engine already owns level-ups and already watches xp >= levelThreshold
// (Survival's own "sleep to level" prompt fired off XP this plugin wrote). So by default
// we feed XP, announce once that a level is waiting, and get out of the way. The engine
// applies it on sleep (Survival) or via the skills menu (vanilla) and subtracts the
// threshold itself, so leftover is preserved without us touching anything.
//
// bAutoLevelUp (default OFF) keeps instant leveling for vanilla players who want it â€”
// guarded: never under Survival, and XP is consumed only if GetLevel() provably rose.
//
// Jo's rule: no free level-25 restore. This file fixes the mod; it does not hand out XP.

namespace AdventureXP
{
	const char* ToString(AwardSource source)
	{
		switch (source) {
		case AwardSource::QuestStage:    return "quest stage";
		case AwardSource::QuestComplete: return "quest complete";
		case AwardSource::Discovery:     return "discovery";
		case AwardSource::DungeonClear:  return "cleared";
		case AwardSource::Kill:          return "defeat";
		case AwardSource::Reading:       return "reading";
		case AwardSource::Crafting:      return "crafting";
		case AwardSource::SkillUp:       return "training";
		}
		return "adventure";
	}

	namespace
	{
		float WeightFor(AwardSource source, const Config& cfg)
		{
			switch (source) {
			case AwardSource::QuestStage:
			case AwardSource::QuestComplete: return cfg.weights.quests;
			case AwardSource::Discovery:     return cfg.weights.discovery;
			case AwardSource::DungeonClear:  return cfg.weights.clears;
			case AwardSource::Kill:          return cfg.weights.combat;
			case AwardSource::Reading:       return cfg.weights.reading;
			case AwardSource::Crafting:      return cfg.weights.crafting;
			case AwardSource::SkillUp:       return cfg.weights.skillups;
			}
			return 100.0f;
		}

		// Survival Mode (Creation Club) exposes a global; 1 = on. If the lookup fails we
		// treat Survival as OFF and say so once. VERIFY the EditorID in xEdit â€” if it is
		// wrong, the only effect is that auto-level (default off anyway) would not
		// self-disable under Survival.
		bool SurvivalModeOn()
		{
			static RE::TESGlobal* glob = RE::TESForm::LookupByEditorID<RE::TESGlobal>("Survival_ModeEnabled");
			static bool warned = false;
			if (!glob) {
				if (!warned) {
					logger::info("Survival_ModeEnabled global not found; treating Survival Mode as OFF");
					warned = true;
				}
				return false;
			}
			return glob->value > 0.5f;
		}

		// Level we last announced "ready" for, so the toast fires once per crossing
		// rather than on every award after it.
		std::uint16_t g_announcedForLevel = 0;
	}

	PlayerXp& PlayerXp::Get()
	{
		static PlayerXp instance;
		return instance;
	}

	PlayerSkills* PlayerXp::Skills() const
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		return player ? player->GetPlayerRuntimeData().skills : nullptr;
	}

	void PlayerXp::TryLevelUp(PlayerSkills* skills)
	{
		if (!skills || !skills->data) {
			return;
		}
		auto* data = skills->data;
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (!player) {
			return;
		}

		const auto level = player->GetLevel();
		const auto& cfg = Config::Get();
		if (cfg.curve.maxLevel > 0 && level >= static_cast<std::uint16_t>(cfg.curve.maxLevel)) {
			return;
		}

		if (data->levelThreshold <= 0.0f || data->xp < data->levelThreshold) {
			// Below the bar. If the engine applied a level since we last announced,
			// the level number moved; clear so the next crossing announces again.
			if (g_announcedForLevel != 0 && g_announcedForLevel != level) {
				g_announcedForLevel = 0;
			}
			return;
		}

		// ---- xp >= threshold: a level is waiting ---------------------------------

		const bool survival = SurvivalModeOn();

		if (!cfg.autoLevelUp || survival) {
			// Default path. Hands off: announce once, let the engine level the player.
			if (g_announcedForLevel != level) {
				g_announcedForLevel = level;
				// CanLevelUp() is the engine's own "a level is pending" check â€” logging it
				// shows whether the engine agrees with us, which is the whole diagnosis.
				logger::info("Level {} -> {} READY: xp {:.1f} >= threshold {:.1f}, engine CanLevelUp={}. Leaving it to the engine ({}).",
					level, level + 1, data->xp, data->levelThreshold, skills->CanLevelUp(),
					survival ? "Survival: sleep to level" : "open the skills menu");
				Notify(survival ? "Adventure XP: level up ready - sleep to level."
				                : "Adventure XP: level up ready.");
			}
			return;
		}

		// ---- opt-in auto-level, vanilla only ---------------------------------------
		// The old behaviour, guarded. XP is consumed ONLY if the level provably rose.
		int guard = 0;
		while (data->levelThreshold > 0.0f && data->xp >= data->levelThreshold && guard++ < 16) {
			const auto  before    = player->GetLevel();
			const float xpBefore  = data->xp;
			const float thrBefore = data->levelThreshold;

			skills->AdvanceLevel(true);

			const auto after = player->GetLevel();
			logger::info("AdvanceLevel: level {} -> {}, xp {:.1f} -> {:.1f}, threshold {:.1f} -> {:.1f}",
				before, after, xpBefore, data->xp, thrBefore, data->levelThreshold);

			if (after <= before) {
				// Did not take. Do NOT touch xp â€” the bar stays full and the engine can
				// still apply the level later. This is the write that lost Jo level 25.
				logger::warn("AdvanceLevel did not increase the level; leaving xp untouched at {:.1f}", data->xp);
				Notify("Adventure XP: level up ready.");
				return;
			}

			// Level moved. The engine normally subtracts the threshold itself; only fix
			// up if it visibly did not (xp still >= the OLD threshold).
			if (data->xp >= thrBefore) {
				data->xp = (std::max)(0.0f, xpBefore - thrBefore);
			}
			logger::info("Player leveled up to {} (leftover XP {:.1f})", after, data->xp);
			Notify("You have advanced a level.");
			(RE::PlaySound)("UILevelUp");
		}
		g_announcedForLevel = 0;
	}

	float PlayerXp::CurrentPercent() const
	{
		auto* skills = Skills();
		if (!skills || !skills->data) {
			return 0.0f;
		}
		return Math::ProgressPercent(skills->data->xp, skills->data->levelThreshold);
	}

	void PlayerXp::SyncGlobal()
	{
		SetPercentGlobal(CurrentPercent());
	}

	void PlayerXp::Award(AwardSource source, float rawXP, std::string_view detail)
	{
		const auto& cfg = Config::Get();
		if (!cfg.enabled || rawXP <= 0.0f) {
			return;
		}

		auto* skills = Skills();
		if (!skills || !skills->data) {
			logger::warn("Cannot award XP: PlayerSkills unavailable");
			return;
		}

		const float weight = WeightFor(source, cfg);
		const float amount = Math::ApplyGlobalPercent(
			Math::ApplyGlobalPercent(rawXP, weight),
			cfg.globalXPPercent);
		if (amount <= 0.0f) {
			return;
		}

		skills->data->xp += amount;
		TryLevelUp(skills);
		SyncGlobal();

		const float pct = CurrentPercent();
		auto* pc = RE::PlayerCharacter::GetSingleton();
		const int level = pc ? static_cast<int>(pc->GetLevel()) : 0;
		const std::string label = detail.empty() ? std::string(ToString(source)) : std::string(detail);

		// Full precision, every award. raw x weight x global = final, then the state.
		// 10 placeholders, 10 arguments â€” fmt checks this at compile time.
		logger::info("Awarded {:.3f} XP [{} raw {:.1f} x weight {:.0f}% x global {:.0f}%] ({}) level {} xp {:.1f}/{:.1f} ({:.1f}%)",
			amount,
			ToString(source),
			rawXP,
			weight,
			cfg.globalXPPercent,
			label,
			level,
			skills->data->xp,
			skills->data->levelThreshold,
			pct);

		// Jo's rule: under 1 XP, no toast. Whole numbers on screen; decimals in the log.
		if (cfg.showXPMessages && amount >= 1.0f) {
			Notify(std::format("Adventure XP: +{:.0f} ({}) - {:.0f}%", amount, label, pct));
		}
	}
}
