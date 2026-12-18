#include "editor/UI/TaskPanel/GeometryResultCallbacks.h"

#include "core/geometry/GeometryService.h"
#include "core/log.h"

#include <QCoreApplication>
#include <QMetaObject>

#include <exception>
#include <utility>
#include <vector>

namespace MOON
{
	GeometryResultCallbacks& GeometryResultCallbacks::Get()
	{
		// Never destroyed: result completions can still arrive while the application tears down.
		static GeometryResultCallbacks* instance = new GeometryResultCallbacks();
		return *instance;
	}

	GeometryResultCallbacks::GeometryResultCallbacks()
	{
		GeometryService::Get().SetResultCompletionHandler(&OnResultCompleted, this);
	}

	void GeometryResultCallbacks::OnResultCompleted(
		void* p_context, Geometry::GeometryResultHandle p_handle)
	{
		auto* const self = static_cast<GeometryResultCallbacks*>(p_context);
		if (self == nullptr || self->m_count.load(std::memory_order_acquire) == 0)
		{
			return;
		}
		self->Notify(p_handle);
	}

	void GeometryResultCallbacks::Notify(Geometry::GeometryResultHandle p_handle)
	{
		std::shared_ptr<State> state;
		{
			std::lock_guard lock(m_lock);
			const auto it = m_byHandle.find(p_handle.value);
			if (it == m_byHandle.end())
			{
				return;
			}
			state = it->second;
			if (state->queued || state->cancelled)
			{
				return;
			}
			state->queued = true;
			m_byHandle.erase(it);
		}
		QueueFinish(std::move(state));
	}

	void GeometryResultCallbacks::QueueFinish(std::shared_ptr<State> p_state)
	{
		QCoreApplication* const app = QCoreApplication::instance();
		if (app == nullptr)
		{
			// No Qt event loop (a tool or a test): finish on the calling thread.
			Finish(std::move(p_state));
			return;
		}
		QMetaObject::invokeMethod(
			app,
			[this, state = std::move(p_state)]() mutable { Finish(std::move(state)); },
			Qt::QueuedConnection);
	}

	void GeometryResultCallbacks::Finish(std::shared_ptr<State> p_state)
	{
		Callback callback;
		{
			std::lock_guard lock(m_lock);
			if (p_state->cancelled)
			{
				return;
			}
			const auto it = m_byId.find(p_state->id);
			if (it == m_byId.end() || it->second != p_state)
			{
				return;
			}
			m_byId.erase(it);
			callback = std::move(p_state->callback);
			m_count.fetch_sub(1, std::memory_order_acq_rel);
		}

		AsyncGeometryResult async;
		try
		{
			async.result = GeometryService::Get().TakeResult(p_state->handle);
			async.ok = true;
		}
		catch (const std::exception& e)
		{
			async.ok = false;
			async.error = e.what();
		}
		catch (...)
		{
			async.ok = false;
			async.error = "geometry query failed";
		}
		if (callback)
		{
			try
			{
				callback(std::move(async));
			}
			catch (const std::exception& e)
			{
				CORE_ERROR("[GeometryQuery] async callback failed: {0}", e.what());
			}
			catch (...)
			{
				CORE_ERROR("[GeometryQuery] async callback failed");
			}
		}
	}

	uint64_t GeometryResultCallbacks::WhenReady(
		Geometry::GeometryResultHandle p_result, Callback p_callback)
	{
		auto state = std::make_shared<State>();
		{
			std::lock_guard lock(m_lock);
			state->id = m_nextId++;
			state->handle = p_result;
			state->callback = std::move(p_callback);
			m_byId.emplace(state->id, state);
			m_byHandle[p_result.value] = state;
			m_count.fetch_add(1, std::memory_order_acq_rel);
		}

		// The command may already be finished (inline execution, or a fast geometry thread)
		// before this subscription existed. Notify() is the authority on who queues the
		// callback: only a state still waiting in m_byHandle is queued here.
		if (GeometryService::Get().IsResultDone(p_result))
		{
			bool queue = false;
			{
				std::lock_guard lock(m_lock);
				const auto it = m_byHandle.find(p_result.value);
				if (it != m_byHandle.end() && it->second == state && !state->queued)
				{
					state->queued = true;
					m_byHandle.erase(it);
					queue = true;
				}
			}
			if (queue)
			{
				QueueFinish(std::move(state));
			}
		}
		return state->id;
	}

	void GeometryResultCallbacks::Cancel(uint64_t p_id)
	{
		std::shared_ptr<State> state;
		{
			std::lock_guard lock(m_lock);
			const auto it = m_byId.find(p_id);
			if (it == m_byId.end())
			{
				return;
			}
			state = it->second;
			state->cancelled = true;
			m_byId.erase(it);
			const auto byHandle = m_byHandle.find(state->handle.value);
			if (byHandle != m_byHandle.end() && byHandle->second == state)
			{
				m_byHandle.erase(byHandle);
			}
			m_count.fetch_sub(1, std::memory_order_acq_rel);
		}
		GeometryService::Get().ReleaseResult(state->handle);
	}

	void GeometryResultCallbacks::CancelAll()
	{
		std::vector<std::shared_ptr<State>> states;
		{
			std::lock_guard lock(m_lock);
			states.reserve(m_byId.size());
			for (auto& [id, state] : m_byId)
			{
				state->cancelled = true;
				states.push_back(state);
			}
			m_byId.clear();
			m_byHandle.clear();
			m_count.store(0, std::memory_order_release);
		}
		for (const std::shared_ptr<State>& state : states)
		{
			GeometryService::Get().ReleaseResult(state->handle);
		}
	}

	uint64_t GeometryQuerySubscription::WhenReady(
		Geometry::GeometryResultHandle p_result,
		GeometryResultCallbacks::Callback p_callback)
	{
		Cancel();
		m_id = GeometryResultCallbacks::Get().WhenReady(p_result, std::move(p_callback));
		return m_id;
	}

	void GeometryQuerySubscription::Cancel()
	{
		if (m_id != 0)
		{
			GeometryResultCallbacks::Get().Cancel(m_id);
			m_id = 0;
		}
	}
}
