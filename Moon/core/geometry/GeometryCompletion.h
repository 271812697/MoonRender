#pragma once
#include "core/geometry/GeometryHandles.h"
#include "feature/FeatureSnapshot.h"

#include <TopoDS_Shape.hxx>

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

	/** One feature that RebuildDependents rebuilds, with the commit slot already prepared on
	 * the editor thread. */
	struct FeatureCommitTarget
	{
		FeatureHandle feature;
		uint64_t entityTag = 0;
		uint64_t generation = 0;
	};

	/** Called by the geometry thread when a feature commit command has finished its geometry
	 * work. The handler owns the shape copy and must hand it to the editor/apply side; it must
	 * not touch the scene directly. p_feature is the committed feature; p_entityTag is the
	 * commit slot prepared by the editor, or 0 for a dependent rebuilt by the backend (which
	 * resolves its entity from the feature handle). */
	using FeatureCommitHandler = void (*)(
		void* p_context,
		FeatureHandle p_feature,
		uint64_t p_entityTag,
		uint64_t p_generation,
		TopoDS_Shape p_shape);

	/** Called by the geometry thread after a command changed a feature's parameter model
	 * (or executed it, which may write derived parameters). The snapshot is a complete copy
	 * of the model and is applied synchronously to the editor-side FeatureSnapshotStore;
	 * the handler must not touch the scene or take SceneLock. */
	using FeatureSnapshotHandler = void (*)(
		void* p_context,
		FeatureParameters::FeatureSnapshot p_snapshot);

}
