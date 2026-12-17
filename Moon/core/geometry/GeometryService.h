#pragma once
#include "core/geometry/GeometryBindings.h"
#include "core/geometry/GeometryCommandStream.h"
#include "core/geometry/GeometryCompletion.h"
#include "core/geometry/GeometryDriver.h"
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
	class SketcherObj;
}

namespace MOON::Geometry
{
	/** The geometry task system owner.
	 *
	 * Owns the generic command transport (CircularBuffer + CommandBufferQueue), the concrete
	 * GeometryCommandStream, the GeometryDriver and the single backend thread. The producer
	 * side (main thread / frontend handles) only talks to this service with FeatureHandle,
	 * SketchHandle and TopoDS_Shape values; the backend runs GeometryDriver methods in order.
	 *
	 * There is one FIFO command stream. Feature/sketch commands, queries, primitive/export
	 * operations and BuildTessellation are all recorded into it in the order the serialized
	 * geometry work would have run on the editor thread; the consumer executes them in exactly
	 * that order. SceneLock guards the scene/ECS and the apply of tessellation results, it does
	 * not decide where geometry commands go in the stream.
	 *
	 * Phase-1 boundary: Feature/Sketcher models are still owned by the editor; their handles are
	 * bindings in GeometryBindings and commands that dereference them are issued from the
	 * editor thread. The tessellation command only carries an OCCT shape handle and the entity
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

		FeatureHandle BindFeature(Feature& p_feature);
		void UnbindFeature(FeatureHandle p_handle);
		SketchHandle BindSketch(SketcherObj& p_sketch);
		void UnbindSketch(SketchHandle p_handle);

		/** Geometry operations. They block the caller until the geometry backend has completed
		 * the command and rethrow failures from the Driver. When the service is not running
		 * (tests/tools) they run inline on the caller. */
		bool ExecuteFeature(FeatureHandle p_feature);
		void RefineFeature(FeatureHandle p_feature);
		void BuildSketch(SketchHandle p_sketch);
		Part::TopoShape QueryWorldTopoShape(FeatureHandle p_feature);
		Part::TopoShape QueryBaseSolidShape(FeatureHandle p_feature);
		std::vector<Part::TopoShape> QueryBaseSubShapes(FeatureHandle p_feature);
		Part::TopoShape QueryProfileFace(FeatureHandle p_feature);

		/** Read-only geometry queries used by selection and task panels. The OCCT algorithm runs
		 * on the geometry backend; when the service is not running they run inline. */
		Part::TopoShape QuerySubShape(
			const TopoDS_Shape& p_shape, int32_t p_type, int32_t p_index);
		GeometryResult MeasureShape(
			const TopoDS_Shape& p_shape, ShapeMeasureKind p_kind);
		GeometryResult QueryFacePlane(const TopoDS_Shape& p_shape);
		GeometryResult QueryFaceNormal(const TopoDS_Shape& p_shape);
		GeometryResult QueryCurveAxis(const TopoDS_Shape& p_shape);
		GeometryResult QueryDistance(
			const TopoDS_Shape& p_shapeA, const TopoDS_Shape& p_shapeB);
		GeometryResult ComputeUpToFace(
			const TopoDS_Shape& p_upToFace,
			const TopoDS_Shape& p_support,
			const TopoDS_Shape& p_sketch,
			const std::string& p_method,
			const Maths::FVector3& p_dir);
		GeometryResult QueryContinuousEdges(
			const TopoDS_Shape& p_shape, const TopoDS_Shape& p_face);
		GeometryResult QueryAdjacentFacesFromEdge(
			const TopoDS_Shape& p_edge, const TopoDS_Shape& p_base);
		GeometryResult QueryDraggerPlacement(
			const TopoDS_Shape& p_edge, const TopoDS_Shape& p_face);
		GeometryResult QueryProfileCenter(const TopoDS_Shape& p_profile);
		GeometryResult MakeBox(double p_width, double p_depth, double p_height);
		GeometryResult MakeCylinder(double p_radius, double p_height);
		GeometryResult MakeSphere(double p_radius);
		GeometryResult MakeCone(
			double p_radiusBottom, double p_radiusTop, double p_height);
		GeometryResult TransformShape(
			const TopoDS_Shape& p_shape, const Base::Matrix4D& p_matrix);
		GeometryResult ExportShape(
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

		void SetTessellationHandler(
			TessellationHandler p_handler,
			void* p_context = nullptr);

	private:
		GeometryService();
		~GeometryService();
		GeometryService(const GeometryService&) = delete;
		GeometryService& operator=(const GeometryService&) = delete;

		void WorkerLoop();
		bool WaitBool(GeometryResultHandle p_result);
		Part::TopoShape WaitShape(GeometryResultHandle p_result);
		GeometryResult WaitResult(GeometryResultHandle p_result);
		Part::TopoShape BaseSolidShapeInline(Feature& p_feature) const;

		GeometryBindings m_bindings;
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
