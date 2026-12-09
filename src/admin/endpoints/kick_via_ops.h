#pragma once

// A panel kick (and the kick a ban makes) goes through AdminOps like every
// other admin change, so it gets the same checks, the audit line and the
// revision bump. Game thread only: call it from inside AdminGT::Dispatch.

#include "../admin_json.h"
#include "../../host_rules/admin_ops.h"

#include <string>

#if defined(MODLOADER_SERVER_BUILD) || defined(MODLOADER_CLIENT_BUILD)
#  include "SDK/Engine_classes.hpp"
#  include "plugin_map.h"
#  include "../../rcon/listed_players.h"
#  include "../../host_rules/removal.h"
#  define KICK_VIA_OPS_HAS_SDK 1
#else
#  define KICK_VIA_OPS_HAS_SDK 0
#endif

namespace KickViaOps
{
#if KICK_VIA_OPS_HAS_SDK
	// No C++ objects with destructors in this frame, so SEH is legal.
	// position is the player's index in the players/list; expectedName and
	// expectedId are what the list showed there. Returns nullptr and sets pc,
	// or an error text.
	inline const char* FindController(int position, const wchar_t* expectedName, const char* expectedId,
	                                  SDK::APlayerController*& pc, const char* exceptionText)
	{
		__try
		{
			auto* world = static_cast<SDK::UWorld*>(PluginSdkRuntime::GetWorld());
			if (!world) return "world unavailable";

			if (!ServerUtilityFields::PlayerActions.On()) return "player actions unavailable";

			SDK::AGameStateBase* gs = ListedPlayers::GameStateOf(world);
			if (!gs) return "game state unavailable";

			SDK::APlayerState* ps = ListedPlayers::Find(gs, position, expectedName, expectedId);
			if (!ps) return "player not found";

			pc = static_cast<SDK::APlayerController*>(ListedPlayers::OwnerOf(ps));
			if (!pc) return "player controller unavailable";
			return nullptr;
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
			return exceptionText;
		}
	}

	// Kept out of the __try frame: the empty reason is a std::string.
	inline void KickDirect(SDK::APlayerController* pc)
	{
		Removal::Kick(pc, std::string());
	}

	// Empty on success; otherwise the error text. position and listed come from
	// ListedPlayers::Resolve. verb ("kick" or "ban") only words the error for an
	// exception.
	inline std::string Kick(int position, const PlayerInfo& listed, const char* verb)
	{
		const std::wstring expectedName = ListedPlayers::ToWide(listed.name);
		const std::string exceptionText = std::string("exception during ") + verb;

		SDK::APlayerController* pc = nullptr;
		if (const char* error = FindController(position, expectedName.c_str(), listed.id.c_str(), pc, exceptionText.c_str()))
			return error;

		// A listed player whose ID cannot be read yet has none to give AdminOps,
		// so it is kicked the way the panel always did.
		if (listed.id.empty())
		{
			KickDirect(pc);
			return std::string();
		}

		const AdminOps::Result r = AdminOps::Run(AdminOps::Caller::FromPanel(),
		                                         AdminOps::Op{ "player.kick", { listed.id, std::string() } });
		return r.ok ? std::string() : r.text;
	}
#endif

	inline std::string ErrorJson(const std::string& text)
	{
		return "{\"ok\":false,\"error\":\"" + AdminJson::Escape(text) + "\"}";
	}
}
