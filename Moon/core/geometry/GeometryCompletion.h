#pragma once
#include <cstdint>
#include <memory>

namespace MOON::Geometry
{
	struct DiscretizationResult;

	/** Called by the geometry backend when a background tessellation finished. The handler runs
	 * on the geometry thread and owns the result; it must not touch the scene directly - it hands
	 * the result to the editor/apply side (e.g. a JobSystem apply job). */
	using TessellationHandler = void (*)(
		void* p_context,
		uint64_t p_entityTag,
		uint64_t p_generation,
		std::shared_ptr<DiscretizationResult> p_result);
}
