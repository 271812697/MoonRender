#pragma once
#include <Rendering/HAL/Common/TBackend.h>

namespace Rendering::HAL
{
	/** The context state the GL backend keeps. The Tracy GPU context is thread-local, and
	 * which thread has it is tracked by Rendering::HAL::TracyGpuContextOnThisThread() (see
	 * Profiling.h); nothing here has to remember it. */
	struct GLBackendContext
	{
	};
	using GLBackend = TBackend<Settings::EGraphicsBackend::OPENGL, GLBackendContext>;
}
