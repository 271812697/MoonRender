#include "core/FeatureComputeService.h"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <memory>

namespace MOON
{
	namespace
	{
		struct SyncState
		{
			std::mutex mutex;
			std::condition_variable condition;
			bool done = false;
			std::exception_ptr error;
		};
	}

	FeatureComputeService& FeatureComputeService::Get()
	{
		static FeatureComputeService service;
		return service;
	}

	FeatureComputeService::~FeatureComputeService()
	{
		if (mWorkerThread.joinable())
		{
			Shutdown();
		}
	}

	void FeatureComputeService::Init()
	{
		std::unique_lock lock(mQueueMutex);
		if (mRunning.load(std::memory_order_acquire) || mWorkerThread.joinable())
		{
			return;
		}
		mJobQueue.clear();
		mStopping.store(false, std::memory_order_release);
		mWorkerThread = std::thread(&FeatureComputeService::WorkerLoop, this);
		mQueueCondition.wait(lock, [this]() {
			return mRunning.load(std::memory_order_acquire);
		});
	}

	void FeatureComputeService::Shutdown()
	{
		{
			std::lock_guard lock(mQueueMutex);
			if (!mWorkerThread.joinable())
			{
				return;
			}
			mStopping.store(true, std::memory_order_release);
			// Background builds are queued work nobody waits for; foreground jobs may have a
			// caller waiting for them, so they are allowed to finish.
			mJobQueue.erase(
				std::remove_if(mJobQueue.begin(), mJobQueue.end(), [](Job const& p_job) {
					return p_job.priority == JobPriority::Background;
				}),
				mJobQueue.end());
		}
		mQueueCondition.notify_all();
		if (mWorkerThread.joinable())
		{
			mWorkerThread.join();
		}
		mStopping.store(false, std::memory_order_release);
	}

	void FeatureComputeService::EnterForeground()
	{
		mForegroundDepth.fetch_add(1, std::memory_order_acq_rel);
	}

	void FeatureComputeService::LeaveForeground()
	{
		if (mForegroundDepth.fetch_sub(1, std::memory_order_acq_rel) == 1)
		{
			{
				std::lock_guard lock(mQueueMutex);
				mQueueCondition.notify_all();
			}
		}
	}

	bool FeatureComputeService::IsCurrentThread() const
	{
		std::lock_guard lock(mQueueMutex);
		return mRunning.load(std::memory_order_acquire)
			&& std::this_thread::get_id() == mWorkerThreadId;
	}

	bool FeatureComputeService::IsStopping() const
	{
		return mStopping.load(std::memory_order_acquire);
	}

	bool FeatureComputeService::HasForegroundJobLocked() const
	{
		return std::any_of(mJobQueue.begin(), mJobQueue.end(), [](Job const& p_job) {
			return p_job.priority == JobPriority::Foreground;
		});
	}

	void FeatureComputeService::RunJob(const std::function<void()>& p_work)
	{
		try
		{
			p_work();
		}
		catch (const std::exception& p_error)
		{
			std::fprintf(stderr, "[FeatureComputeService] job threw: %s\n", p_error.what());
			std::fflush(stderr);
		}
		catch (...)
		{
			std::fprintf(stderr, "[FeatureComputeService] job threw a non-std exception\n");
			std::fflush(stderr);
		}
	}

	void FeatureComputeService::WorkerLoop()
	{
		{
			std::lock_guard lock(mQueueMutex);
			mWorkerThreadId = std::this_thread::get_id();
			mRunning.store(true, std::memory_order_release);
		}
		mQueueCondition.notify_all();

		for (;;)
		{
			Job job;
			{
				std::unique_lock lock(mQueueMutex);
				mQueueCondition.wait(lock, [this]() {
					return mStopping.load(std::memory_order_acquire)
						|| HasForegroundJobLocked()
						|| (!mJobQueue.empty()
							&& mForegroundDepth.load(std::memory_order_acquire) == 0);
				});
				if (mStopping.load(std::memory_order_acquire) && !HasForegroundJobLocked())
				{
					mRunning.store(false, std::memory_order_release);
					mWorkerThreadId = std::thread::id{};
					break;
				}

				const auto foreground = std::find_if(
					mJobQueue.begin(), mJobQueue.end(), [](Job const& p_job) {
						return p_job.priority == JobPriority::Foreground;
					});
				if (foreground != mJobQueue.end())
				{
					job = std::move(*foreground);
					mJobQueue.erase(foreground);
				}
				else
				{
					job = std::move(mJobQueue.front());
					mJobQueue.pop_front();
				}
			}
			RunJob(job.work);
		}
	}

	void FeatureComputeService::RunSync(const std::function<void()>& p_work)
	{
		if (IsCurrentThread() || !mRunning.load(std::memory_order_acquire))
		{
			p_work();
			return;
		}

		auto state = std::make_shared<SyncState>();
		bool runInline = false;
		{
			std::lock_guard lock(mQueueMutex);
			if (!mRunning.load(std::memory_order_acquire))
			{
				runInline = true;
			}
			else
			{
				mJobQueue.push_back(Job{
					[state, p_work]() {
						try
						{
							p_work();
						}
						catch (...)
						{
							state->error = std::current_exception();
						}
						{
							std::lock_guard doneLock(state->mutex);
							state->done = true;
						}
						state->condition.notify_one();
					},
					JobPriority::Foreground,
				});
			}
		}
		if (runInline)
		{
			p_work();
			return;
		}
		mQueueCondition.notify_one();

		std::unique_lock lock(state->mutex);
		state->condition.wait(lock, [&state]() { return state->done; });
		if (state->error != nullptr)
		{
			std::rethrow_exception(state->error);
		}
	}

	void FeatureComputeService::Enqueue(std::function<void()> p_work)
	{
		bool runInline = false;
		{
			std::lock_guard lock(mQueueMutex);
			if (mStopping.load(std::memory_order_acquire))
			{
				return; // shutting down: drop queued builds
			}
			if (!mRunning.load(std::memory_order_acquire))
			{
				runInline = true;
			}
			else
			{
				mJobQueue.push_back(Job{ std::move(p_work), JobPriority::Background });
			}
		}
		if (runInline)
		{
			RunJob(p_work);
			return;
		}
		mQueueCondition.notify_one();
	}
}
