#pragma once

// Utility for blocking game-thread dispatch from HTTP connection threads.
//
// Usage:
//   std::string result = AdminGT::Dispatch([]() -> std::string { return R"({"ok":true})"; });
//
// The lambda runs on the game thread; this call blocks (up to 5 s).
// Called from the game thread itself, the lambda runs inline.
// On timeout, returns an error JSON string and the lambda is dropped if it
// has not started yet. After Shutdown() nothing is queued or run.

#include <string>
#include <functional>
#include <chrono>

#include "plugin_interface.h"
#include "../plugin_helpers.h"
#include "gt_jobs.h"

namespace AdminGT
{
	inline Jobs& Queue()
	{
		static Jobs jobs;
		return jobs;
	}

	// Called once from the engine shutdown, before the DLL can go. Retires every
	// queued job (their callers get an error at once) and refuses new ones, so
	// nothing runs after this against plugin code or engine objects. Off the
	// game thread it also waits for a job that is running right now.
	inline void Shutdown()
	{
		auto* hooks = GetHooks();
		const bool onGameThread = hooks && hooks->Engine && hooks->Engine->IsGameThread();
		Queue().Shutdown(!onGameThread, std::chrono::seconds(2));
	}

	inline std::string Dispatch(std::function<std::string()> fn)
	{
		auto* hooks = GetHooks();
		if (!hooks || !hooks->Engine)
			return R"({"ok":false,"error":"engine unavailable"})";

		if (Queue().Stopped())
			return R"({"ok":false,"error":"shutting down"})";

		// Waiting on the game thread for the game thread would block it for
		// the whole timeout.
		if (hooks->Engine->IsGameThread())
			return fn();

		const uint64_t id = Queue().Add(std::move(fn));
		if (id == 0)
			return R"({"ok":false,"error":"shutting down"})";

		// The loader's queue holds only the job number. The loader also drops
		// this plugin's queued tasks when it unloads it.
		hooks->Engine->PostToGameThread([](void* ctx)
		{
			Queue().Run(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(ctx)));
		}, reinterpret_cast<void*>(static_cast<uintptr_t>(id)));

		std::string result;
		switch (Queue().Wait(id, std::chrono::seconds(5), result))
		{
		case Jobs::Outcome::Done:     return result;
		case Jobs::Outcome::ShutDown: return R"({"ok":false,"error":"shutting down"})";
		default:                      return R"({"ok":false,"error":"game thread timeout"})";
		}
	}
}
