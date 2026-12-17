#pragma once

#include <functional>
#include <optional>
#include <type_traits>
#include <utility>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <thread>

namespace MOON
{
	/** The service that computes feature TopoShapes.
	 *
	 * Same shape as Filament's ShaderCompilerService: a process-wide singleton with Init/Shutdown,
	 * one worker thread and a producer-consumer job queue. OCCT shapes share sub-shapes and
	 * operations such as getDomainfaces()/BRepMesh modify them in place, so feature-chain shape
	 * work and discretization are jobs on this one thread instead of being protected by a shape
	 * lock.
	 *
	 * Foreground jobs are shape steps the editor waits for (feature execute/refine, world shape,
	 * STEP import, sketch face building); they take priority over background jobs (discretization
	 * builds). While any SceneLock is held the editor marks the foreground, and background jobs do
	 * not start until it is released, so a build does not run next to editor shape work. */
	class FeatureComputeService final
	{
	public:
		static FeatureComputeService& Get();

		/** Starts the worker thread. Call once at start-up, before any feature is built. */
		void Init();
		/** Stops the worker: lets the running job finish, drops queued background jobs, joins the
		 * worker. Call once after the last feature has been torn down. */
		void Shutdown();

		/** Called by SceneLock: while the foreground depth is above zero, background jobs wait. */
		void EnterForeground();
		void LeaveForeground();

		/** Runs p_work on the service thread and waits for it. Runs inline when the service is not
		 * running or the caller is already on the worker; exceptions are rethrown on the caller. */
		void RunSync(const std::function<void()>& p_work);

		/** Queues a background shape build. Runs on the service thread after foreground jobs and
		 * only while the foreground is idle; runs inline when the service is not running. */
		void Enqueue(std::function<void()> p_work);

		/** Runs a value-returning shape operation on the service thread and returns its result. */
		template <typename F>
		auto RunSyncValue(F&& p_work) -> decltype(std::forward<F>(p_work)())
		{
			using Result = decltype(std::forward<F>(p_work)());
			if constexpr (std::is_void_v<Result>)
			{
				RunSync([&p_work]() { p_work(); });
			}
			else
			{
				std::optional<Result> result;
				RunSync([&p_work, &result]() { result.emplace(p_work()); });
				return std::move(*result);
			}
		}

		bool IsCurrentThread() const;
		bool IsStopping() const;

		FeatureComputeService(const FeatureComputeService&) = delete;
		FeatureComputeService& operator=(const FeatureComputeService&) = delete;

	private:
		enum class JobPriority : uint8_t
		{
			Foreground,
			Background,
		};

		struct Job
		{
			std::function<void()> work;
			JobPriority priority = JobPriority::Background;
		};

		FeatureComputeService() = default;
		~FeatureComputeService();

		void WorkerLoop();
		bool HasForegroundJobLocked() const;
		static void RunJob(const std::function<void()>& p_work);

		mutable std::mutex mQueueMutex;
		std::condition_variable mQueueCondition;
		std::deque<Job> mJobQueue;
		std::thread mWorkerThread;
		std::thread::id mWorkerThreadId{};
		std::atomic<int> mForegroundDepth{ 0 };
		std::atomic<bool> mRunning{ false };
		std::atomic<bool> mStopping{ false };
	};
}
