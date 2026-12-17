#pragma once
#include "core/geometry/GeometryDispatcher.h"
#include "core/geometry/GeometryDriver.h"

#include <Core/Command/CircularBuffer.h>

#include <cstdint>

namespace MOON::Geometry
{
	/** The geometry system's recording API.
	 *
	 * Concrete to the geometry task system: it includes GeometryDriverAPI.inc, holds the
	 * GeometryDriver reference and its Dispatcher copy, and turns every Driver API call into a
	 * Command<GeometryDriver::method> allocated in the circular buffer. It does not own the
	 * Driver, the queue or the ring; GeometryService owns them. The consumer runs batches
	 * through Execute(). */
	class GeometryCommandStream
	{
	public:
		GeometryCommandStream(
			GeometryDriver& p_driver,
			Core::Command::CircularBuffer& p_buffer) noexcept;

		GeometryCommandStream(const GeometryCommandStream&) = delete;
		GeometryCommandStream& operator=(const GeometryCommandStream&) = delete;

		/** Runs one published batch: walks its commands from begin up to end. The batch range
		 * comes from CommandBufferQueue; no terminator command is stored in the ring. */
		void Execute(void* p_begin, void* p_end);

#define DECL_GEOMETRY_API(methodName, paramsDecl, params) void methodName paramsDecl;
#include "core/geometry/GeometryDriverAPI.inc"

	private:
		GeometryDriver& m_driver;
		Core::Command::CircularBuffer& m_buffer;
		GeometryDispatcher m_dispatcher;
	};
}
