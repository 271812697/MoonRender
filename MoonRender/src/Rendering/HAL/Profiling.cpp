// The recording half of the GPU profiling zones: see Profiling.h. The executor half - the
// Tracy scope itself - is OpenGLDriver::BeginGpuZone/EndGpuZone, where GL is allowed.

#include <Rendering/HAL/Profiling.h>

#include <Rendering/Context/Driver.h>

namespace Rendering::HAL
{
	GpuZone::GpuZone(const void* p_sourceLocation)
		: m_sourceLocation(p_sourceLocation)
	{
		Rendering::Context::Driver::Get().EnqueueBeginGpuZone(m_sourceLocation);
	}

	GpuZone::~GpuZone()
	{
		Rendering::Context::Driver::Get().EnqueueEndGpuZone(m_sourceLocation);
	}
}
