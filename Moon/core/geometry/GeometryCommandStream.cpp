#include "core/geometry/GeometryCommandStream.h"

#include <new>

#define MOON_GEOMETRY_EXPAND(...) __VA_ARGS__

namespace MOON::Geometry
{
	GeometryCommandStream::GeometryCommandStream(
		GeometryDriver& p_driver,
		Core::Command::CircularBuffer& p_buffer) noexcept
		: m_driver(p_driver),
		m_buffer(p_buffer),
		m_dispatcher(p_driver.GetDispatcher())
	{
	}

	void GeometryCommandStream::Execute(void* p_begin, void* p_end)
	{
		m_driver.ExecuteBatch([this, p_begin, p_end]() {
			auto* command = static_cast<GeometryCommandBase*>(p_begin);
			const uintptr_t end = reinterpret_cast<uintptr_t>(p_end);
			while (command != nullptr
				&& reinterpret_cast<uintptr_t>(command) < end)
			{
				command = command->Run(m_driver);
			}
		});
	}

#define DECL_GEOMETRY_API(methodName, paramsDecl, params) \
	void GeometryCommandStream::methodName paramsDecl \
	{ \
		using Command = GEOMETRY_COMMAND_TYPE(methodName); \
		void* const memory = m_buffer.Allocate(GeometryCommandBase::Align(sizeof(Command))); \
		new (memory) Command(m_dispatcher.methodName##_, MOON_GEOMETRY_EXPAND params); \
	}

#include "core/geometry/GeometryDriverAPI.inc"
}
