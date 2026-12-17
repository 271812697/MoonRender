#include "core/geometry/GeometryResults.h"

#include <stdexcept>

namespace MOON::Geometry
{
	GeometryResultHandle GeometryResultTable::Allocate()
	{
		auto slot = std::make_shared<Slot>();
		std::lock_guard lock(m_lock);
		const uint64_t id = m_next++;
		m_slots.emplace(id, std::move(slot));
		return GeometryResultHandle{ id };
	}

	std::shared_ptr<GeometryResultTable::Slot> GeometryResultTable::Find(
		GeometryResultHandle p_handle) const
	{
		std::lock_guard lock(m_lock);
		const auto it = m_slots.find(p_handle.value);
		return it != m_slots.end() ? it->second : nullptr;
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

	void GeometryResultTable::Release(GeometryResultHandle p_handle)
	{
		std::lock_guard lock(m_lock);
		m_slots.erase(p_handle.value);
	}

	void GeometryResultTable::FailAll(std::exception_ptr p_error)
	{
		std::lock_guard lock(m_lock);
		for (auto& [id, slot] : m_slots)
		{
			{
				std::lock_guard slotLock(slot->mutex);
				if (!slot->done)
				{
					slot->error = p_error;
					slot->done = true;
				}
			}
			slot->condition.notify_all();
		}
	}
}
