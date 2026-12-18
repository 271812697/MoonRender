#pragma once
#include "core/geometry/GeometryCommandStream.h"
#include "core/geometry/GeometryCompletion.h"
#include "core/geometry/GeometryDriver.h"
#include "core/geometry/FeatureStore.h"
#include "core/geometry/GeometryResults.h"

#include <Core/Command/CommandBufferQueue.h>

#include <TopoDS_Shape.hxx>
#include <TopoShape.h>

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace MOON
{
	class Feature;
}

namespace MOON::Geometry
{
	/** The geometry task system owner.
	 *
	 * Owns the generic command transport (CircularBuffer + CommandBufferQueue), the concrete
	 * GeometryCommandStream, the GeometryDriver and the single backend thread. The producer
	 * side (main thread / frontend handles) only talks to this service with FeatureHandle
	 * and TopoDS_Shape values; the backend runs GeometryDriver methods in order.
	 *
	 * The recording side follows Filament's S/R split: a result-producing method allocates a
	 * GeometryResultHandle immediately (S), records the command carrying that handle (R), and
	 * returns the handle without waiting. Commands that consume a previous result take that
	 * GeometryResultHandle as input; the recording wrapper retains it for the command and the
	 * Driver releases it after reading. Waiting is an explicit caller decision
	 * (WaitResult/TakeResult/TakeShape), not part of recording.
	 *
	 * There is one FIFO command stream. Feature/sketch commands, queries, primitive/export
	 * operations and BuildTessellation are all recorded into it in the order the serialized
	 * geometry work would have run on the editor thread; the consumer executes them in exactly
	 * that order. SceneLock guards the scene/ECS and the apply of tessellation results, it does
	 * not decide where geometry commands go in the stream.
	 *
	 * Ownership: Feature model objects live in FeatureStore on the backend and are created and
	 * destroyed by commands; FeatureHandle is allocated there. The sketch editing object is
	 * business-side data; the feature system only receives the final TopoShape through
	 * SetSketchResult. The tessellation command only carries an OCCT shape handle and the entity
	 * tag/generation, never a Feature pointer. */
	class GeometryService final
	{
	public:
		static GeometryService& Get();

		/** Starts the single geometry backend thread. Call once at start-up. */
		void Init();
		/** Stops the geometry thread: drops pending commands and joins it. Call after the last
		 * feature has been torn down. */
		void Shutdown();

		bool IsRunning() const;
		bool IsGeometryThread() const;
		bool IsStopping() const;

		/** Non-blocking recording API (S/R). Returns a handle the caller owns one reference to;
		 * no method here waits for the geometry thread. When the service is not running
		 * (tests/tools) the command is executed inline and the returned handle is already
		 * completed. */
		GeometryResultHandle ExecuteFeature(FeatureHandle p_feature);
		/** Executes the feature and returns its preview TopoShape as the result (S/R S side).
		 * A following RequestTessellation(result, entityTag, generation) decides on the
		 * geometry thread whether the preview can be built from it. */
		GeometryResultHandle ExecuteFeaturePreview(FeatureHandle p_feature);
		/** Feature lifecycle: the backend allocates its model object and handle, and destroys
		 * it on request. The editor attaches/detaches body and entity around these commands. */
		GeometryResultHandle CreateFeature(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType);
		GeometryResultHandle DestroyFeature(FeatureHandle p_feature);
		/** The immutable type name ("ExtrudeFeature", ...) of a feature handle. Metadata lookup
		 * in the store; safe from the editor thread and not a geometry command. */
		std::string FeatureType(FeatureHandle p_feature) const;
		/** Whether the feature is a Feature3D (solid-producing), from immutable store
		 * metadata; safe from the editor thread. */
		bool IsFeature3D(FeatureHandle p_feature) const;
		/** Free-model parameter access for the editor: each call records a GetFeature / SetFeature
		 * command and returns its result handle. The backend resolves the property id through the
		 * FeatureParameters table, so the editor never dereferences the Feature object. */
		GeometryResultHandle GetFeatureFloat(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureFloat(
			FeatureHandle p_feature, uint32_t p_property, double p_value);
		GeometryResultHandle GetFeatureDouble(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureDouble(
			FeatureHandle p_feature, uint32_t p_property, double p_value);
		GeometryResultHandle GetFeatureInt(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureInt(
			FeatureHandle p_feature, uint32_t p_property, int32_t p_value);
		GeometryResultHandle GetFeatureBool(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureBool(
			FeatureHandle p_feature, uint32_t p_property, bool p_value);
		GeometryResultHandle GetFeatureVector(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureVector(
			FeatureHandle p_feature, uint32_t p_property, const Maths::FVector3& p_value);
		GeometryResultHandle GetFeatureVec(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureVec(
			FeatureHandle p_feature, uint32_t p_property, const Maths::FVector3& p_direction);
		GeometryResultHandle GetFeatureAxis(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureAxis(
			FeatureHandle p_feature,
			uint32_t p_property,
			const Maths::FVector3& p_origin,
			const Maths::FVector3& p_direction);
		GeometryResultHandle GetFeaturePlane(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeaturePlane(
			FeatureHandle p_feature,
			uint32_t p_property,
			const Maths::FVector3& p_origin,
			const Maths::FVector3& p_normal);
		GeometryResultHandle GetFeatureLink(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureLink(
			FeatureHandle p_feature, uint32_t p_property, FeatureHandle p_linked);
		GeometryResultHandle GetFeatureLinks(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureLinks(
			FeatureHandle p_feature,
			uint32_t p_property,
			const std::vector<FeatureHandle>& p_linked);
		GeometryResultHandle GetFeatureSubValues(FeatureHandle p_feature);
		GeometryResultHandle SetFeatureSubValues(
			FeatureHandle p_feature, const std::vector<std::string>& p_values);
		GeometryResultHandle GetFeatureReferenceNames(FeatureHandle p_feature);
		GeometryResultHandle SetFeatureReferenceNames(
			FeatureHandle p_feature,
			const std::vector<std::vector<std::string>>& p_names);
		GeometryResultHandle GetFeatureText(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureText(
			FeatureHandle p_feature, uint32_t p_property, const std::string& p_value);
		GeometryResultHandle GetFeatureStrings(FeatureHandle p_feature, uint32_t p_property);
		GeometryResultHandle SetFeatureStrings(
			FeatureHandle p_feature,
			uint32_t p_property,
			const std::vector<std::string>& p_value);
		GeometryResultHandle GetFeatureShape(FeatureHandle p_feature);
		GeometryResultHandle GetFeatureToolShape(FeatureHandle p_feature);
		GeometryResultHandle GetFeaturePreviewShape(FeatureHandle p_feature);
		GeometryResultHandle QueryFeatureDependencies(FeatureHandle p_feature);
		GeometryResultHandle QueryDependentFeatures(
			FeatureHandle p_origin,
			const std::vector<FeatureHandle>& p_candidates);
		/** Resolves a sub-shape reference ("Face_3", ...) against the feature's current world
		 * shape on the geometry backend (the sketch external-geometry path). */
		GeometryResultHandle ResolveFeatureSubShape(
			FeatureHandle p_feature, const std::string& p_reference);
		/** Resolves one stored reference ("Face_3", "Edge_1") on the feature's own shape and
		 * returns a derived value computed on the geometry thread (SubShapeQueryKind). The
		 * reference is the same "<Type>_<index>" name a task panel writes into SubValues. */
		GeometryResultHandle QueryFeatureReference(
			FeatureHandle p_feature,
			const std::string& p_reference,
			SubShapeQueryKind p_kind);
		/** Same as MirrorApplyPlaneFromFace, with the face named by a reference on p_base. */
		GeometryResultHandle MirrorApplyPlaneFromReference(
			FeatureHandle p_feature,
			FeatureHandle p_base,
			const std::string& p_reference);
		GeometryResultHandle SetFeatureShape(
			FeatureHandle p_feature, const Part::TopoShape& p_shape);
		/** Receives a sketch feature's final shape and profile face from the sketch business
		 * side. The feature system stores them and never reads the sketch editing object. */
		GeometryResultHandle SetSketchResult(
			FeatureHandle p_feature,
			const Part::TopoShape& p_shape,
			const Part::TopoShape& p_profile_shape);
		/** Fire-and-forget pose-cache update: the editor copies the entity transform row into
		 * the backend-owned Feature through the FIFO, so the model is never written by the
		 * editor thread. */
		void SetFeatureTransform(
			FeatureHandle p_feature,
			const Base::Matrix4D& p_localMatrix,
			const Maths::FVector3& p_localPosition,
			const Maths::FVector3& p_worldPosition,
			const Maths::FVector3& p_worldForward,
			const Maths::FVector3& p_worldRight,
			const Maths::FVector3& p_worldUp);
		/** One-shot model operations that live on the concrete feature classes: the up-to-face
		 * target reference, its picked-face application and the mirror's face-derived plane. */
		GeometryResultHandle SetExtrudeUpToFaceTarget(
			FeatureHandle p_feature,
			FeatureHandle p_target,
			const std::string& p_reference,
			const std::vector<std::string>& p_names);
		GeometryResultHandle ApplyExtrudeUpToFace(
			FeatureHandle p_feature,
			const Part::TopoShape& p_picked,
			FeatureHandle p_target,
			const std::string& p_reference);
		GeometryResultHandle MirrorApplyPlaneFromFace(
			FeatureHandle p_feature, const Part::TopoShape& p_face);
		GeometryResultHandle RefineFeature(FeatureHandle p_feature);
		/** Feature chain pieces: execute, refine, commit (mark + hand the committed shape to the
		 * commit handler), their common composites, and rebuilding the dependent features of a
		 * feature body. Callers compose the pieces they need; RebuildDependents takes the
		 * parent chain's result handle as its condition and skips when it did not succeed. */
		GeometryResultHandle CommitFeature(
			FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation);
		GeometryResultHandle ExecuteRefineCommitFeature(
			FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation);
		GeometryResultHandle MakeDoneFeature(
			FeatureHandle p_feature, uint64_t p_entityTag, uint64_t p_generation);
		GeometryResultHandle RebuildDependents(
			std::vector<FeatureCommitTarget> p_targets,
			GeometryResultHandle p_condition = {});
		/** One-way recompute: execute (optionally) + refine + commit the feature and every
		 * candidate that depends on it, all on the geometry FIFO with one generation. No
		 * result handle: the committed shapes reach the scene through the commit handler. */
		void RecomputeFeature(
			FeatureHandle p_feature,
			uint64_t p_generation,
			bool p_execute,
			const std::vector<FeatureHandle>& p_candidates);
		GeometryResultHandle QueryWorldTopoShape(FeatureHandle p_feature);
		GeometryResultHandle QueryBaseSolidShape(FeatureHandle p_feature);
		GeometryResultHandle QueryBaseSubShapes(FeatureHandle p_feature);
		GeometryResultHandle QueryProfileFace(FeatureHandle p_feature);

		/** Read-only geometry queries used by selection and task panels. The OCCT algorithm runs
		 * on the geometry backend; when the service is not running they run inline. */
		GeometryResultHandle QuerySubShape(
			const TopoDS_Shape& p_shape, int32_t p_type, int32_t p_index);
		GeometryResultHandle MeasureShape(
			const TopoDS_Shape& p_shape, ShapeMeasureKind p_kind);
		GeometryResultHandle QueryFacePlane(const TopoDS_Shape& p_shape);
		GeometryResultHandle QueryFaceNormal(const TopoDS_Shape& p_shape);
		GeometryResultHandle QueryCurveAxis(const TopoDS_Shape& p_shape);
		GeometryResultHandle QueryDistance(
			const TopoDS_Shape& p_shapeA, const TopoDS_Shape& p_shapeB);
		GeometryResultHandle ComputeUpToFace(
			const TopoDS_Shape& p_upToFace,
			const TopoDS_Shape& p_support,
			const TopoDS_Shape& p_sketch,
			const std::string& p_method,
			const Maths::FVector3& p_dir);
		GeometryResultHandle QueryContinuousEdges(
			const TopoDS_Shape& p_shape, const TopoDS_Shape& p_face);
		GeometryResultHandle QueryAdjacentFacesFromEdge(
			const TopoDS_Shape& p_edge, const TopoDS_Shape& p_base);
		GeometryResultHandle QueryDraggerPlacement(
			const TopoDS_Shape& p_edge, const TopoDS_Shape& p_face);
		GeometryResultHandle QueryProfileCenter(const TopoDS_Shape& p_profile);
		/** Placement data for an edge dress-up (fillet/chamfer) feature: the base diagonal and
		 * shortest selected-edge length in values[0..1], and the two handle placements in
		 * points/directions when the first selected edge has two adjacent faces. */
		GeometryResultHandle QueryEdgeDressupPlacement(FeatureHandle p_feature);
		GeometryResultHandle MakeBox(double p_width, double p_depth, double p_height);
		GeometryResultHandle MakeCylinder(double p_radius, double p_height);
		GeometryResultHandle MakeSphere(double p_radius);
		GeometryResultHandle MakeCone(
			double p_radiusBottom, double p_radiusTop, double p_height);
		/** Takes the shape from a previous result handle (S/R dependency) and returns the
		 * transformed shape result. */
		GeometryResultHandle TransformShape(
			GeometryResultHandle p_shape, const Base::Matrix4D& p_matrix);
		/** Side-effect command; no result handle, the caller does not wait. */
		void ExportShape(
			const TopoDS_Shape& p_shape,
			const std::string& p_path,
			ShapeExportFormat p_format);

		/** Records a tessellation of an OCCT shape handle into the same FIFO stream. The caller
		 * does not wait; the result is delivered through the registered TessellationHandler, on
		 * the geometry thread. Since it is a normal command, the next recorded command runs
		 * after it. */
		void RequestTessellation(
			TopoDS_Shape p_shape,
			uint64_t p_entityTag,
			uint64_t p_generation);
		/** Tessellation of a shape produced by a previous result command. */
		void RequestTessellation(
			GeometryResultHandle p_shape,
			uint64_t p_entityTag,
			uint64_t p_generation);
		/** Records a tessellation of the shape the backend-owned Feature currently holds in
		 * the FIFO stream. A feature without a shape is skipped. */
		void RequestFeatureTessellation(
			FeatureHandle p_feature,
			uint64_t p_entityTag,
			uint64_t p_generation);

		/** Result access. WaitResult/TryResult do not release the caller's reference;
		 * TakeResult/TakeOk/TakeShape wait, release it, and return the value (failures rethrow). */
		GeometryResult WaitResult(GeometryResultHandle p_result);
		GeometryResult TakeResult(GeometryResultHandle p_result);
		bool TakeOk(GeometryResultHandle p_result);
		Part::TopoShape TakeShape(GeometryResultHandle p_result);
		bool TryResult(GeometryResultHandle p_result, GeometryResult& p_resultOut) const;
		bool IsResultDone(GeometryResultHandle p_result) const;
		void ReleaseResult(GeometryResultHandle p_result);
		/** Registers the generic result completion notification (called on the completing
		 * thread, before a waiter resumes); the editor's async query dispatcher uses it. */
		void SetResultCompletionHandler(
			GeometryResultTable::CompletionHandler p_handler,
			void* p_context = nullptr);

		void SetTessellationHandler(
			TessellationHandler p_handler,
			void* p_context = nullptr);
		void SetFeatureCommitHandler(
			FeatureCommitHandler p_handler,
			void* p_context = nullptr);
		/** Registers the parameter snapshot handler the driver calls after a feature's model
		 * changed. The editor installs FeatureSnapshotStore::Apply here. */
		void SetFeatureSnapshotHandler(
			FeatureSnapshotHandler p_handler,
			void* p_context = nullptr);

	private:
		GeometryService();
		~GeometryService();
		GeometryService(const GeometryService&) = delete;
		GeometryService& operator=(const GeometryService&) = delete;

		void WorkerLoop();
		GeometryResultHandle CompleteInlineBool(bool p_ok);
		GeometryResultHandle CompleteInlineShape(Part::TopoShape p_shape);
		GeometryResultHandle CompleteInlineResult(GeometryResult p_result);
		GeometryResultHandle FailInline(std::exception_ptr p_error);
		Part::TopoShape BaseSolidShapeInline(Feature& p_feature) const;

		FeatureStore m_features;
		GeometryResultTable m_results;
		GeometryDriver m_driver;
		Core::Command::CommandBufferQueue m_queue;
		GeometryCommandStream m_commands;

		std::mutex m_recordMutex;
		mutable std::mutex m_stateMutex;
		std::condition_variable m_readyCondition;
		std::thread m_thread;
		std::thread::id m_workerId{};
		bool m_ready = false;
		bool m_running = false;
		std::atomic<bool> m_stopping{ false };
	};
}

namespace MOON
{
	// Convenience alias: callers in the editor/feature code live in MOON.
	using Geometry::GeometryService;
}
