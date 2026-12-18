#pragma once
#include "core/geometry/GeometryCompletion.h"
#include "core/geometry/FeatureStore.h"
#include "core/geometry/GeometryResults.h"

#include <Maths/FVector3.h>
#include <TopoDS_Shape.hxx>
#include <base/Matrix.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace MOON
{
	class Feature;
}

namespace MOON::Geometry
{
	struct GeometryDispatcher;

	/** The geometry task system itself: methods, state and the geometry work.
	 *
	 * Only the geometry backend thread calls the command methods. Feature objects are owned by
	 * FeatureStore (CreateFeature/DestroyFeature commands); the driver resolves handles through
	 * it. The sketch editing object stays on the business side; only its final TopoShape is
	 * handed to the feature system. Background commands never capture Feature pointers:
	 * tessellation commands carry an OCCT shape handle instead. */
	class GeometryDriver
	{
	public:
		GeometryDriver(
			FeatureStore& p_features,
			GeometryResultTable& p_results);
		GeometryDriver(const GeometryDriver&) = delete;
		GeometryDriver& operator=(const GeometryDriver&) = delete;

		/** Function-pointer table the recording side copies when it constructs a GeometryCommandStream. */
		GeometryDispatcher GetDispatcher() const;

		/** Batch wrapper hook (Filament's Driver::execute): the consumer walks a batch inside it. */
		template <typename Fn>
		void ExecuteBatch(Fn&& p_batch)
		{
			p_batch();
		}

		/** Results of tessellation commands are reported here (set by GeometryService). */
		void SetTessellationHandler(TessellationHandler p_handler, void* p_context);
		/** Feature commit notifications (shape copy + prepared entity generation). */
		void SetFeatureCommitHandler(FeatureCommitHandler p_handler, void* p_context);
		/** Parameter snapshot notifications (complete parameter model after a mutation). */
		void SetFeatureSnapshotHandler(FeatureSnapshotHandler p_handler, void* p_context);
		void SetStopping(bool p_stopping);

		/** Captures the feature's parameter model and hands it to the snapshot handler. Runs on
		 * the geometry thread (or inline when the service is not running). Also used by the
		 * inline command paths in GeometryService, which execute a feature without a command
		 * record; not a queue entry itself. */
		void PublishFeatureSnapshot(FeatureHandle p_feature);

#define DECL_GEOMETRY_API(methodName, paramsDecl, params) void methodName paramsDecl;
#include "core/geometry/GeometryDriverAPI.inc"

	private:
		Feature* ResolveFeature(FeatureHandle p_handle, GeometryResultHandle p_result);
		void CompleteBool(GeometryResultHandle p_result, bool p_ok);
		void CompleteShape(GeometryResultHandle p_result, Part::TopoShape p_shape);
		void CompleteResult(GeometryResultHandle p_result, GeometryResult p_value);
		void Fail(GeometryResultHandle p_result, std::exception_ptr p_error);
		void NotifyFeatureCommit(
			FeatureHandle p_feature,
			uint64_t p_entityTag,
			uint64_t p_generation,
			const TopoDS_Shape& p_shape);
		void BuildTessellationShape(
			Part::TopoShape p_shape,
			uint64_t p_entityTag,
			uint64_t p_generation,
			bool p_keepSourceShape);

		FeatureStore& m_features;
		GeometryResultTable& m_results;
		mutable std::mutex m_handlerMutex;
		TessellationHandler m_tessellationHandler = nullptr;
		void* m_tessellationContext = nullptr;
		FeatureCommitHandler m_featureCommitHandler = nullptr;
		void* m_featureCommitContext = nullptr;
		FeatureSnapshotHandler m_featureSnapshotHandler = nullptr;
		void* m_featureSnapshotContext = nullptr;
		uint64_t m_snapshotRevision = 0;
		std::atomic<bool> m_stopping{ false };
	};
}
