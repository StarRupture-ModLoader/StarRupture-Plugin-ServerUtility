#pragma once

// A panel kick (and the kick a ban makes) goes through AdminOps like every
// other admin change, so it gets the same checks, the audit line and the
// revision bump. Game thread only: call it from inside AdminGT::Dispatch.

#include "../admin_json.h"
#include "../../host_rules/admin_ops.h"

#include <string>

namespace KickViaOps
{
	// Empty on success; otherwise the error text. id is the ID of a player the
	// panel named (ListedPlayers::Resolve).
	inline std::string Kick(const std::string& id)
	{
		if (id.empty()) return "player ID cannot be read yet";
		const AdminOps::Result r = AdminOps::Run(AdminOps::Caller::FromPanel(),
		                                         AdminOps::Op{ "player.kick", { id, std::string() } });
		return r.ok ? std::string() : r.text;
	}

	inline std::string ErrorJson(const std::string& text)
	{
		return "{\"ok\":false,\"error\":\"" + AdminJson::Escape(text) + "\"}";
	}
}
