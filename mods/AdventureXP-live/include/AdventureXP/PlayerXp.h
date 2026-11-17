#pragma once

#include <cstdint>
#include <string_view>

// CommonLibSSE-NG 8.x (the d13d10a0 / v8.0.1 factory pin) declares PlayerSkills as a
// struct NESTED in PlayerCharacter — RE::PlayerCharacter::PlayerSkills — not at RE
// namespace scope. The old `namespace RE { class PlayerSkills; }` forward declaration
// therefore named a type that is never defined, and every `skills->data` access failed
// with C2027. Pull in the real header and alias the real type.
#include <RE/P/PlayerCharacter.h>

namespace AdventureXP
{
	using PlayerSkills = RE::PlayerCharacter::PlayerSkills;

	enum class AwardSource : std::uint8_t
	{
		QuestStage,
		QuestComplete,
		Discovery,
		DungeonClear,
		Kill,
		Reading,
		Crafting,
		SkillUp
	};

	const char* ToString(AwardSource source);

	class PlayerXp
	{
	public:
		static PlayerXp& Get();

		void Award(AwardSource source, float rawXP, std::string_view detail);
		void SyncGlobal();
		float CurrentPercent() const;

	private:
		PlayerSkills* Skills() const;
		void TryLevelUp(PlayerSkills* skills);
	};
}
