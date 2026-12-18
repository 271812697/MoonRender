#pragma once
#include "core/geometry/GeometryResults.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace MOON
{
	/** The value an async geometry query callback receives. ok is false for a failed command
	 * (the failure text is in error) or for one whose result was cancelled before delivery. */
	struct AsyncGeometryResult
	{
		bool ok = false;
		Geometry::GeometryResult result;
		std::string error;
	};

	/** Turns a GeometryResultHandle into a one-shot callback on the editor thread.
	 *
	 * WhenReady() takes ownership of the caller's result reference and registers a continuation.
	 * The geometry result table calls the completion handler on the completing thread; this
	 * dispatcher only posts to the Qt event loop (the callback then runs on the editor thread
	 * under SceneLock, where it may update panels and scene state). Cancel() drops a pending or
	 * already-queued continuation without calling it and releases its result handle.
	 * There is one callback per result handle; a query with two consumers needs two handles. */
	class GeometryResultCallbacks final
	{
	public:
		static GeometryResultCallbacks& Get();
		using Callback = std::function<void(AsyncGeometryResult)>;

		/** Consumes one reference of p_result. Returns an id usable with Cancel(). */
		uint64_t WhenReady(
			Geometry::GeometryResultHandle p_result, Callback p_callback);
		/** Drops the callback for p_id (no call) and releases the result reference. */
		void Cancel(uint64_t p_id);
		/** Drops every pending callback (document close / shutdown). */
		void CancelAll();

	private:
		GeometryResultCallbacks();
		GeometryResultCallbacks(const GeometryResultCallbacks&) = delete;
		GeometryResultCallbacks& operator=(const GeometryResultCallbacks&) = delete;

		struct State
		{
			uint64_t id = 0;
			Geometry::GeometryResultHandle handle;
			Callback callback;
			bool cancelled = false;
			bool queued = false;
		};

		static void OnResultCompleted(
			void* p_context, Geometry::GeometryResultHandle p_handle);
		void Notify(Geometry::GeometryResultHandle p_handle);
		void QueueFinish(std::shared_ptr<State> p_state);
		void Finish(std::shared_ptr<State> p_state);

		std::mutex m_lock;
		std::unordered_map<uint64_t, std::shared_ptr<State>> m_byId;
		std::unordered_map<uint64_t, std::shared_ptr<State>> m_byHandle;
		std::atomic<uint32_t> m_count{ 0 };
		uint64_t m_nextId = 1;
	};

	/** One pending async query owned by a panel/interaction. Re-arming cancels the previous
	 * query; destroying the owner cancels the pending callback so it can never reach a
	 * destroyed object. Editor thread only. */
	class GeometryQuerySubscription final
	{
	public:
		GeometryQuerySubscription() = default;
		GeometryQuerySubscription(const GeometryQuerySubscription&) = delete;
		GeometryQuerySubscription& operator=(const GeometryQuerySubscription&) = delete;
		~GeometryQuerySubscription() { Cancel(); }

		/** Takes ownership of the result handle reference (see WhenReady). */
		uint64_t WhenReady(
			Geometry::GeometryResultHandle p_result,
			GeometryResultCallbacks::Callback p_callback);
		void Cancel();

	private:
		uint64_t m_id = 0;
	};
}
