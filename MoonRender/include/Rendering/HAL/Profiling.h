#pragma once

#if defined(GRAPHICS_API_OPENGL)
#include <glad/glad.h>
#include <tracy/TracyOpenGL.hpp>
#else
#undef TRACY_ENABLE // Disable tracy GPU profiling if not using OpenGL
#include <tracy/TracyOpenGL.hpp>
#endif // defined(GRAPHICS_API_OPENGL)

namespace Rendering::HAL
{
	/** Whether this thread created Tracy's GPU context - the flag collecting them is gated on.
	 * Set once, by GLBackend::Init. */
	inline bool& TracyGpuContextOnThisThread()
	{
		static thread_local bool present = false;
		return present;
	}

	/** One GPU profiling zone, recorded as a pair of commands rather than as a Tracy scope.
	 *
	 * A Tracy GPU scope takes its timestamps with `glQueryCounter` and writes them into the GPU
	 * context of *the thread that makes the call*. That thread has to be the one the GL work
	 * runs on - the executor's - and not the one the pass was recorded on, which in render-thread
	 * mode never touches GL. Opening a scope there dereferences that thread's (null) context, and
	 * only once a profiler is connected, because that is when a zone is active: that was the
	 * crash inside `GpuCtx::NextQueryId()`.
	 *
	 * So a zone is two commands (BeginGpuZone / EndGpuZone, see DriverAPI.inc): the recording
	 * side only names it, and the executor opens a real `tracy::GpuCtxScope` when it gets there.
	 * The span therefore covers exactly the GL the pass issued, in either mode. */
	class GpuZone
	{
	public:
		explicit GpuZone(const void* p_sourceLocation);
		~GpuZone();

		GpuZone(const GpuZone&) = delete;
		GpuZone& operator=(const GpuZone&) = delete;

	private:
		const void* m_sourceLocation;
	};
}

#if defined(TRACY_ENABLE)
// A pass keeps `TracyGpuZone("Name");` at its top: it now records the pair of commands above.
#undef TracyGpuZone
#define TracyGpuZone( name ) \
	static constexpr tracy::SourceLocationData TracyConcat( __moon_gpu_source_location, TracyLine ) \
		{ name, TracyFunction, TracyFile, (uint32_t)TracyLine, 0 }; \
	::Rendering::HAL::GpuZone TracyConcat( __moon_gpu_zone, TracyLine )( \
		&TracyConcat( __moon_gpu_source_location, TracyLine ) )
#endif // defined(TRACY_ENABLE)
