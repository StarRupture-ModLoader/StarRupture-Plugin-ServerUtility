#pragma once

// The bookkeeping behind AdminGT::Dispatch: jobs that other threads queue for
// the game thread, and a way to retire every one of them before the DLL goes.
//
// The game thread is handed only a job number. A job that was retired (its
// caller gave up, or Shutdown ran) never runs, and no pointer into plugin
// state sits in the loader's queue.
//
// No engine types here, so it is unit tested on its own (tests/gt_jobs_tests.cpp).

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>

namespace AdminGT
{
	class Jobs
	{
	public:
		enum class Outcome { Done, TimedOut, ShutDown };

		// Queue fn. Returns 0 once Shutdown has run; nothing is queued then.
		uint64_t Add(std::function<std::string()> fn)
		{
			std::lock_guard<std::mutex> lk(m_mu);
			if (m_stopped) return 0;
			const uint64_t id = ++m_next;
			Job& j = m_jobs[id];
			j.fn = std::move(fn);
			return id;
		}

		// Game thread. Runs the job with this number if it is still queued.
		// A retired or unknown number does nothing.
		void Run(uint64_t id)
		{
			std::function<std::string()> fn;
			{
				std::lock_guard<std::mutex> lk(m_mu);
				auto it = m_jobs.find(id);
				if (m_stopped || it == m_jobs.end() || it->second.state != State::Queued) return;
				it->second.state = State::Running;
				fn = std::move(it->second.fn);
				++m_running;
			}

			std::string result = fn();
			fn = nullptr;   // free what it captured here, on the game thread

			{
				std::lock_guard<std::mutex> lk(m_mu);
				auto it = m_jobs.find(id);
				if (it != m_jobs.end())
				{
					if (it->second.state == State::Orphaned) m_jobs.erase(it);   // its caller left
					else { it->second.result = std::move(result); it->second.state = State::Done; }
				}
				--m_running;
			}
			m_cv.notify_all();
		}

		// The caller's side: wait for the job, then leave. On a timeout the job
		// is retired, so it does not run later. The id must come from Add.
		Outcome Wait(uint64_t id, std::chrono::milliseconds timeout, std::string& result)
		{
			std::unique_lock<std::mutex> lk(m_mu);
			Job& j = m_jobs[id];
			m_cv.wait_for(lk, timeout, [&] { return j.state == State::Done || j.state == State::Retired; });

			Outcome out = Outcome::TimedOut;
			if (j.state == State::Done) { result = std::move(j.result); out = Outcome::Done; }
			else if (j.state == State::Retired) out = Outcome::ShutDown;
			else if (j.state == State::Queued) j.state = State::Retired;   // gave up before it started: never runs
			// Running at the timeout: the caller leaves, the job finishes on its own.
			if (j.state == State::Running) j.state = State::Orphaned;
			else m_jobs.erase(id);
			lk.unlock();
			m_cv.notify_all();
			return out;
		}

		// Retire every queued job and refuse new ones. Callers waiting on a
		// queued job wake with ShutDown. When waitForIdle is true (not on the
		// game thread) it also waits, up to maxWait, for a running job and for
		// every caller to leave. Returns true when none is left inside.
		bool Shutdown(bool waitForIdle, std::chrono::milliseconds maxWait)
		{
			std::unique_lock<std::mutex> lk(m_mu);
			m_stopped = true;
			for (auto& kv : m_jobs)
				if (kv.second.state == State::Queued) { kv.second.state = State::Retired; kv.second.fn = nullptr; }
			m_cv.notify_all();
			auto idle = [&] { return m_running == 0 && m_jobs.empty(); };
			if (!waitForIdle) return idle();
			return m_cv.wait_for(lk, maxWait, idle);
		}

		bool Stopped() const
		{
			std::lock_guard<std::mutex> lk(m_mu);
			return m_stopped;
		}

		// Jobs added and not yet left by their caller.
		size_t Open() const
		{
			std::lock_guard<std::mutex> lk(m_mu);
			return m_jobs.size();
		}

	private:
		enum class State { Queued, Running, Done, Retired, Orphaned };
		struct Job
		{
			std::function<std::string()> fn;
			std::string                  result;
			State                        state = State::Queued;
		};

		mutable std::mutex      m_mu;
		std::condition_variable m_cv;
		std::map<uint64_t, Job> m_jobs;
		uint64_t                m_next = 0;
		bool                    m_stopped = false;
		int                     m_running = 0;
	};
}
