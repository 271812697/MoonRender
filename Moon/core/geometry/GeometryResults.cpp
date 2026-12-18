#include "core/geometry/GeometryResults.h"

#include <stdexcept>

namespace MOON::Geometry
{
	GeometryResultHandle GeometryResultTable::Allocate()
	{
		Entry entry;
		entry.slot = std::make_shared<Slot>();
		std::lock_guard lock(m_lock);
		const uint64_t id = m_next++;
		m_slots.emplace(id, std::move(entry));
		return GeometryResultHandle{ id };
	}

	std::shared_ptr<GeometryResultTable::Slot> GeometryResultTable::Find(
		GeometryResultHandle p_handle) const
	{
		std::lock_guard lock(m_lock);
		const auto it = m_slots.find(p_handle.value);
		return it != m_slots.end() ? it->second.slot : nullptr;
	}

	void GeometryResultTable::Retain(GeometryResultHandle p_handle)
	{
		std::lock_guard lock(m_lock);
		const auto it = m_slots.find(p_handle.value);
		if (it != m_slots.end())
		{
			++it->second.references;
		}
	}

	void GeometryResultTable::Release(GeometryResultHandle p_handle)
	{
		std::lock_guard lock(m_lock);
		const auto it = m_slots.find(p_handle.value);
		if (it == m_slots.end())
		{
			return;
		}
		if (--it->second.references == 0)
		{
			m_slots.erase(it);
		}
	}

	void GeometryResultTable::Complete(GeometryResultHandle p_handle, GeometryResult p_result)
	{
		const std::shared_ptr<Slot> slot = Find(p_handle);
		if (!slot)
		{
			return;
		}
		{
			std::lock_guard lock(slot->mutex);
			slot->result = std::move(p_result);
			slot->done = true;
		}
		slot->condition.notify_all();
		NotifyCompletion(p_handle);
	}

	void GeometryResultTable::Fail(GeometryResultHandle p_handle, std::exception_ptr p_error)
	{
		const std::shared_ptr<Slot> slot = Find(p_handle);
		if (!slot)
		{
			return;
		}
		{
			std::lock_guard lock(slot->mutex);
			slot->error = std::move(p_error);
			slot->done = true;
		}
		slot->condition.notify_all();
		NotifyCompletion(p_handle);
	}

	GeometryResult GeometryResultTable::Wait(GeometryResultHandle p_handle)
	{
		const std::shared_ptr<Slot> slot = Find(p_handle);
		if (!slot)
		{
			throw std::runtime_error("geometry result handle is not valid");
		}
		std::unique_lock lock(slot->mutex);
		slot->condition.wait(lock, [&slot]() { return slot->done; });
		if (slot->error != nullptr)
		{
			std::rethrow_exception(slot->error);
		}
		return slot->result;
	}

	bool GeometryResultTable::IsDone(GeometryResultHandle p_handle) const
	{
		const std::shared_ptr<Slot> slot = Find(p_handle);
		if (!slot)
		{
			return false;
		}
		std::lock_guard lock(slot->mutex);
		return slot->done;
	}

	bool GeometryResultTable::TryRead(
		GeometryResultHandle p_handle, GeometryResult& p_result) const
	{
		const std::shared_ptr<Slot> slot = Find(p_handle);
		if (!slot)
		{
			return false;
		}
		std::lock_guard lock(slot->mutex);
		if (!slot->done || slot->error != nullptr)
		{
			return false;
		}
		p_result = slot->result;
		return true;
	}

	void GeometryResultTable::FailAll(std::exception_ptr p_error)
	{
		std::vector<GeometryResultHandle> failed;
		{
			std::lock_guard lock(m_lock);
			for (auto& [id, entry] : m_slots)
			{
				Slot& slot = *entry.slot;
				bool completed = false;
				{
					std::lock_guard slotLock(slot.mutex);
					if (!slot.done)
					{
						slot.error = p_error;
						slot.done = true;
						completed = true;
					}
				}
				if (completed)
				{
					slot.condition.notify_all();
					failed.emplace_back(id);
				}
			}
		}
		for (GeometryResultHandle handle : failed)
		{
			NotifyCompletion(handle);
		}
	}

	void GeometryResultTable::SetCompletionHandler(
		CompletionHandler p_handler, void* p_context)
	{
		std::lock_guard lock(m_lock);
		m_completionHandler = p_handler;
		m_completionContext = p_context;
	}

	void GeometryResultTable::NotifyCompletion(GeometryResultHandle p_handle) const
	{
		CompletionHandler handler = nullptr;
		void* context = nullptr;
		{
			std::lock_guard lock(m_lock);
			handler = m_completionHandler;
			context = m_completionContext;
		}
		if (handler != nullptr)
		{
			handler(context, p_handle);
		}
	}
}
