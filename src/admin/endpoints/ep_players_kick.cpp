#include "ep_players_kick.h"
#include "../admin_json.h"
#include "../session/session_store.h"
#include "../admin_gamethread.h"
#include "kick_via_ops.h"

#if defined(MODLOADER_SERVER_BUILD) || defined(MODLOADER_CLIENT_BUILD)
#  include "../../rcon/listed_players.h"
#  define KICK_HAS_SDK 1
#else
#  define KICK_HAS_SDK 0
#endif

namespace Ep_PlayersKick
{
	void Handle(const PluginHttpRequest* req, PluginHttpResponse* resp)
	{
		std::string body;

		if (!AdminJson::RequirePost(req, resp, body)) return;

		const std::string token = AdminJson::ExtractString(req->body, req->bodyLen, "session_token");
		if (!AdminSessionStore::Get().ValidateSession(token))
		{
			AdminJson::SetError(resp, 401, "unauthorized", body);
			return;
		}

		// The player is named by player_id, or by player_index plus player_name; see rcon/listed_players.h.
		const std::string listedId   = AdminJson::ExtractString(req->body, req->bodyLen, "player_id");
		const std::string listedName = AdminJson::ExtractString(req->body, req->bodyLen, "player_name");
		const int playerIndex = AdminJson::ExtractInt(req->body, req->bodyLen, "player_index");
		if (listedId.empty() && playerIndex < 0)
		{
			AdminJson::SetError(resp, 400, "player_id or player_index required", body);
			return;
		}

		const std::string result = AdminGT::Dispatch([playerIndex, listedId, listedName]() -> std::string
		{
#if KICK_HAS_SDK
			PlayerInfo listed;
			int position = 0;
			std::string refusal;
			if (!ListedPlayers::Resolve(playerIndex, listedId, listedName, listed, position, refusal))
				return "{\"ok\":false,\"error\":\"" + AdminJson::Escape(refusal) + "\"}";

			const std::string error = KickViaOps::Kick(position, listed, "kick");
			return error.empty() ? std::string(R"({"ok":true})") : KickViaOps::ErrorJson(error);
#else
			return R"({"ok":false,"error":"SDK not available in this build"})";
#endif
		});

		body = result;
		resp->statusCode  = 200;
		resp->contentType = "application/json";
		resp->body        = body.c_str();
		resp->bodyLen     = body.size();
	}
}
