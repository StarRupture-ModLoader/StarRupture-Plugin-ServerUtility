// Unit tests of the game-thread job table behind AdminGT::Dispatch.
// No project file: from a Visual Studio developer prompt, in the repo root:
//   cl /nologo /EHsc /std:c++17 /Isrc tests\gt_jobs_tests.cpp /Fe:gt_jobs_tests.exe
//   gt_jobs_tests.exe
#include "admin/gt_jobs.h"

#include <atomic>
#include <cstdio>
#include <thread>

static int g_checks = 0, g_failed = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failed; std::printf("FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

using namespace AdminGT;
using std::chrono::milliseconds;

int main()
{
	// A job added by one thread runs on another and returns its result.
	{
		Jobs jobs;
		std::thread gameThread;
		const uint64_t id = jobs.Add([] { return std::string("ran"); });
		CHECK(id != 0);
		gameThread = std::thread([&] { jobs.Run(id); });
		std::string result;
		CHECK(jobs.Wait(id, milliseconds(2000), result) == Jobs::Outcome::Done);
		gameThread.join();
		CHECK(result == "ran");
		CHECK(jobs.Open() == 0);
	}

	// A caller that times out retires its job: a later Run does nothing.
	{
		Jobs jobs;
		std::atomic<int> ran{ 0 };
		const uint64_t id = jobs.Add([&] { ++ran; return std::string(); });
		std::string result;
		CHECK(jobs.Wait(id, milliseconds(20), result) == Jobs::Outcome::TimedOut);
		jobs.Run(id);
		CHECK(ran == 0);
		CHECK(jobs.Open() == 0);
	}

	// Shutdown wakes a waiting caller at once, and its job never runs.
	{
		Jobs jobs;
		std::atomic<int> ran{ 0 };
		const uint64_t id = jobs.Add([&] { ++ran; return std::string(); });
		Jobs::Outcome outcome = Jobs::Outcome::Done;
		std::thread waiter([&] { std::string r; outcome = jobs.Wait(id, milliseconds(5000), r); });
		CHECK(jobs.Shutdown(true, milliseconds(2000)));
		waiter.join();
		CHECK(outcome == Jobs::Outcome::ShutDown);
		jobs.Run(id);
		CHECK(ran == 0);
		CHECK(jobs.Stopped());
		CHECK(jobs.Open() == 0);
	}

	// After Shutdown nothing new is queued, and a stale number runs nothing.
	{
		Jobs jobs;
		CHECK(jobs.Shutdown(false, milliseconds(0)));
		CHECK(jobs.Add([] { return std::string(); }) == 0);
		jobs.Run(1);
		jobs.Run(12345);
	}

	// Shutdown from the game thread (no waiting) retires queued jobs and reports
	// that a caller is still inside until it leaves.
	{
		Jobs jobs;
		const uint64_t id = jobs.Add([] { return std::string(); });
		CHECK(!jobs.Shutdown(false, milliseconds(0)));
		std::string r;
		CHECK(jobs.Wait(id, milliseconds(10), r) == Jobs::Outcome::ShutDown);
		CHECK(jobs.Open() == 0);
	}

	// Shutdown off the game thread waits for a job that is running right now.
	{
		Jobs jobs;
		std::atomic<bool> started{ false }, release{ false }, finished{ false };
		const uint64_t id = jobs.Add([&] { started = true; while (!release) std::this_thread::yield(); finished = true; return std::string("x"); });
		std::thread gameThread([&] { jobs.Run(id); });
		std::string r;
		std::thread waiter([&] { jobs.Wait(id, milliseconds(5000), r); });
		while (!started) std::this_thread::yield();
		std::thread releaser([&] { std::this_thread::sleep_for(milliseconds(50)); release = true; });
		CHECK(jobs.Shutdown(true, milliseconds(3000)));
		CHECK(finished);   // it was not cut off, and it was over before Shutdown returned
		releaser.join(); gameThread.join(); waiter.join();
		CHECK(r == "x");
	}

	// A caller that times out while its job is running leaves; the job still ends cleanly.
	{
		Jobs jobs;
		std::atomic<bool> release{ false };
		const uint64_t id = jobs.Add([&] { while (!release) std::this_thread::yield(); return std::string("late"); });
		std::thread gameThread([&] { jobs.Run(id); });
		std::string r;
		CHECK(jobs.Wait(id, milliseconds(30), r) == Jobs::Outcome::TimedOut);
		release = true;
		gameThread.join();
		CHECK(jobs.Open() == 0);
		CHECK(jobs.Shutdown(true, milliseconds(1000)));
	}

	std::printf("%d checks, %d failed\n", g_checks, g_failed);
	return g_failed ? 1 : 0;
}
