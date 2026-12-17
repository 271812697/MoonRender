#include <Rendering/Data/BufferObject.h>

#include <cstdint>

#include <Rendering/Backend/BufferDescriptor.h>
#include <Rendering/Backend/HandleAllocator.h>
#include <Rendering/Context/Driver.h>

namespace Rendering::Data
{
	namespace
	{
		/** Records the backend destruction on the running driver, where it is ordered after every
		 * draw that still names the buffer. If the module (and with it the context) is already
		 * gone, there is no GPU object left to delete: the handle record is released directly. */
		void ReleaseBuffer(
			Rendering::Backend::ResourceHandle<Rendering::Backend::HwBufferObject> p_handle)
		{
			if (!static_cast<bool>(p_handle))
			{
				return;
			}
			if (Rendering::Context::Driver* const driver = Rendering::Context::Driver::TryGet())
			{
				driver->DestroyBufferObject(p_handle);
			}
			else
			{
				Rendering::Backend::GetHandleAllocator().Deallocate(p_handle);
			}
		}
	}

	BufferObject::BufferObject(Settings::EBufferType p_type) : m_type(p_type)
	{
		// Filament's createBufferObject: the driver reserves the handle and records the command that
		// constructs the backend object in its slot (createBufferObjectS / createBufferObjectR). The
		// handle is usable for anything recorded after this.
		m_handle = Rendering::Context::Driver::Get().CreateBufferObject(p_type);
	}

	BufferObject::~BufferObject()
	{
		// One recorded command: the executor frees the handle and its GL name where the context is,
		// after the draws that were recorded before this point. Deleting a mesh on the main or a
		// job thread therefore needs no wait for the render thread.
		ReleaseBuffer(m_handle);
	}

	BufferObject::BufferObject(BufferObject&& p_other) noexcept
		: m_handle(p_other.m_handle)
		, m_type(p_other.m_type)
		, m_size(p_other.m_size)
	{
		p_other.m_handle.clear();
		p_other.m_size = 0;
	}

	BufferObject& BufferObject::operator=(BufferObject&& p_other) noexcept
	{
		if (this != &p_other)
		{
			ReleaseBuffer(m_handle);

			m_handle = p_other.m_handle;
			m_type = p_other.m_type;
			m_size = p_other.m_size;

			p_other.m_handle.clear();
			p_other.m_size = 0;
		}
		return *this;
	}

	uint64_t BufferObject::Allocate(uint64_t p_size, Settings::EAccessSpecifier p_usage)
	{
		Rendering::Context::Driver::Get().AllocateBufferObject(m_handle, p_size, p_usage);
		return m_size = p_size;
	}

	void BufferObject::Upload(const void* p_data, std::optional<Rendering::HAL::BufferMemoryRange> p_range)
	{
		const uint64_t offset = p_range.has_value() ? p_range->offset : 0;
		const uint64_t size = p_range.has_value() ? p_range->size : m_size;
		// The bytes are copied into the descriptor, so the command owns them from here on
		// (Filament's BufferDescriptor): the caller's memory may be gone when the batch runs.
		Rendering::Context::Driver::Get().UpdateBufferObject(
			m_handle, Rendering::Backend::BufferDescriptor::Own(p_data, size), offset);
	}

	void BufferObject::Bind(std::optional<uint32_t> p_index) const
	{
		Rendering::Context::Driver::Get().BindBufferObject(m_handle, m_type, p_index);
	}

	void BufferObject::BindRange(uint32_t p_index, uint64_t p_offset, uint64_t p_size) const
	{
		Rendering::Context::Driver::Get().BindBufferObjectRange(m_handle, p_index, p_offset, p_size);
	}

	void BufferObject::Unbind() const
	{
		Rendering::Context::Driver::Get().UnbindBufferObject(m_type);
	}

	void BufferObject::Download(
		uint64_t p_offset,
		uint64_t p_size,
		std::shared_ptr<std::vector<uint8_t>> p_data,
		std::function<void(bool)> p_onDone) const
	{
		// One recorded command: the fence check and the copy both happen where the context is, and a
		// "not yet" answer comes back through the callback (see the HZB readback).
		Rendering::Context::Driver::Get().DownloadBufferObject(
			m_handle, p_offset, p_size, std::move(p_data), std::move(p_onDone));
	}

	void BufferObject::Unmap()
	{
		Rendering::Context::Driver::Get().UnmapBufferObject(m_handle);
	}

	void BufferObject::InsertFence()
	{
		Rendering::Context::Driver::Get().InsertBufferFence(m_handle);
	}

	void BufferObject::ClearFence()
	{
		Rendering::Context::Driver::Get().ClearBufferFence(m_handle);
	}
}
