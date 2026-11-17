#include "AdventureXP/PCH.h"
#include "AdventureXP/Messages.h"

#include <RE/S/SendHUDMessage.h>

namespace AdventureXP
{
	void Notify(std::string_view text)
	{
		if (text.empty()) {
			return;
		}

		// The stock HUD toast — same channel as "You discovered X" / skill-up text.
		// RE::DebugNotification no longer exists in CommonLibSSE-NG 8.x (build error
		// C2039 on 2026-09-23). RE::SendHUDMessage::ShowHUDMessage is the same engine
		// call with the same three arguments; Jo's factory documented the swap in
		// ci/build-oif.ps1 and it is confirmed present in the d13d10a0 checkout.
		const std::string copy{ text };
		SKSE::GetTaskInterface()->AddTask([copy]() {
			RE::SendHUDMessage::ShowHUDMessage(copy.c_str(), nullptr, true);
		});
	}
}
