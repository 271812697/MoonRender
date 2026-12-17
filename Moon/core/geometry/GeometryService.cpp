#include "core/geometry/GeometryService.h"

#include "core/geometry/GeometryQueries.h"
#include "core/geometry/GeometryTessellation.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureBaseProfile.h"
#include "Sketcher/SketcherObj.h"

#include <TopAbs_ShapeEnum.hxx>

#include <exception>
#include <memory>
#include <new>
#include <stdexcept>
#include <utility>

namespace MOON::Geometry
{
	namespace
	{
		// One recorded geometry command is tiny, and one FIFO ring carries the whole serialized
		// geometry stream: feature/sketch commands, queries, export and BuildTessellation.
		constexpr size_t kRequiredBatchBytes = 64 * 1024;
		constexpr size_t kCommandRingBytes = 1024 * 1024;
	}

	GeometryService& GeometryService::Get()
	{
		// Deliberately never destroyed: Feature destructors may unbind handles while static
		// destruction runs, and the worker is joined explicitly through Shutdown().
		static GeometryService* service = new GeometryService();
		return *service;
	}

	GeometryService::GeometryService()
		: m_bindings(),
		m_results(),
		m_driver(m_bindings, m_results),
		m_queue(kRequiredBatchBytes, kCommandRingBytes),
		m_commands(m_driver, m_queue.GetCircularBuffer())
	{
	}

	GeometryService::~GeometryService() = default;

	void GeometryService::Init()
	{
		std::unique_lock lock(m_stateMutex);
		if (m_thread.joinable())
		{
			return;
		}
		m_ready = false;
		m_stopping.store(false, std::memory_order_release);
		m_driver.SetStopping(false);
		m_thread = std::thread([this]() { WorkerLoop(); });
		m_readyCondition.wait(lock, [this]() { return m_ready; });
	}

	void GeometryService::Shutdown()
	{
		{
			std::lock_guard lock(m_stateMutex);
			if (!m_thread.joinable())
			{
				return;
			}
			m_stopping.store(true, std::memory_order_release);
		}
		m_driver.SetStopping(true);
		m_queue.RequestExit();
		if (m_thread.joinable())
		{
			m_thread.join();
		}
		m_results.FailAll(std::make_exception_ptr(
			std::runtime_error("geometry service stopped")));
		m_bindings.Clear();
	}

	bool GeometryService::IsRunning() const
	{
		std::lock_guard lock(m_stateMutex);
		return m_running;
	}

	bool GeometryService::IsGeometryThread() const
	{
		std::lock_guard lock(m_stateMutex);
		return m_running && std::this_thread::get_id() == m_workerId;
	}

	bool GeometryService::IsStopping() const
	{
		return m_stopping.load(std::memory_order_acquire);
	}

	FeatureHandle GeometryService::BindFeature(Feature& p_feature)
	{
		return m_bindings.BindFeature(p_feature);
	}

	void GeometryService::UnbindFeature(FeatureHandle p_handle)
	{
		m_bindings.UnbindFeature(p_handle);
	}

	SketchHandle GeometryService::BindSketch(SketcherObj& p_sketch)
	{
		return m_bindings.BindSketch(p_sketch);
	}

	void GeometryService::UnbindSketch(SketchHandle p_handle)
	{
		m_bindings.UnbindSketch(p_handle);
	}

	void GeometryService::WorkerLoop()
	{
		{
			std::lock_guard lock(m_stateMutex);
			m_workerId = std::this_thread::get_id();
			m_running = true;
			m_ready = true;
		}
		m_readyCondition.notify_all();

		for (;;)
		{
			// WaitForCommands returns an empty list when exit was requested; it blocks on the
			// queue's own condition otherwise. The consumer simply drains batches in FIFO order.
			const std::vector<Core::Command::CommandBufferQueue::Range> batches
				= m_queue.WaitForCommands();
			if (batches.empty())
			{
				break;
			}
			for (const Core::Command::CommandBufferQueue::Range& range : batches)
			{
				m_commands.Execute(range.begin, range.end);
				m_queue.ReleaseBuffer(range);
			}
			if (m_stopping.load(std::memory_order_acquire))
			{
				break;
			}
		}

		std::lock_guard lock(m_stateMutex);
		m_running = false;
		m_workerId = std::thread::id{};
	}

	bool GeometryService::WaitBool(GeometryResultHandle p_result)
	{
		try
		{
			GeometryResult result = m_results.Wait(p_result);
			m_results.Release(p_result);
			return result.ok;
		}
		catch (...)
		{
			m_results.Release(p_result);
			throw;
		}
	}

	Part::TopoShape GeometryService::WaitShape(GeometryResultHandle p_result)
	{
		try
		{
			GeometryResult result = m_results.Wait(p_result);
			m_results.Release(p_result);
			return std::move(result.shape);
		}
		catch (...)
		{
			m_results.Release(p_result);
			throw;
		}
	}

	GeometryResult GeometryService::WaitResult(GeometryResultHandle p_result)
	{
		try
		{
			GeometryResult result = m_results.Wait(p_result);
			m_results.Release(p_result);
			return result;
		}
		catch (...)
		{
			m_results.Release(p_result);
			throw;
		}
	}

	Part::TopoShape GeometryService::BaseSolidShapeInline(Feature& p_feature) const
	{
		for (Feature* base = p_feature.getBaseFeature(); base != nullptr;
			base = base->getBaseFeature())
		{
			Part::TopoShape shape = base->getWorldTopoShape();
			if (shape.isNull())
			{
				continue;
			}
			if (shape.countSubShapes(TopAbs_SOLID) > 0)
			{
				return shape;
			}
		}
		return {};
	}

	bool GeometryService::ExecuteFeature(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_bindings.Find(p_feature);
			return feature != nullptr ? feature->execute() : false;
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ExecuteFeature(p_feature, result);
			m_queue.Flush();
		}
		return WaitBool(result);
	}

	void GeometryService::RefineFeature(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			if (Feature* const feature = m_bindings.Find(p_feature))
			{
				feature->refineResultShape();
			}
			return;
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.RefineFeature(p_feature, result);
			m_queue.Flush();
		}
		WaitBool(result);
	}

	void GeometryService::BuildSketch(SketchHandle p_sketch)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			if (SketcherObj* const sketch = m_bindings.Find(p_sketch))
			{
				sketch->makeDone();
			}
			return;
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.BuildSketch(p_sketch, result);
			m_queue.Flush();
		}
		WaitBool(result);
	}

	Part::TopoShape GeometryService::QueryWorldTopoShape(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_bindings.Find(p_feature);
			return feature != nullptr ? feature->getWorldTopoShape() : Part::TopoShape{};
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryWorldTopoShape(p_feature, result);
			m_queue.Flush();
		}
		return WaitShape(result);
	}

	Part::TopoShape GeometryService::QueryBaseSolidShape(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_bindings.Find(p_feature);
			return feature != nullptr ? BaseSolidShapeInline(*feature) : Part::TopoShape{};
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryBaseSolidShape(p_feature, result);
			m_queue.Flush();
		}
		return WaitShape(result);
	}

	std::vector<Part::TopoShape> GeometryService::QueryBaseSubShapes(
		FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_bindings.Find(p_feature);
			return feature != nullptr ? feature->getBaseTopoFaceShapes()
				: std::vector<Part::TopoShape>{};
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryBaseSubShapes(p_feature, result);
			m_queue.Flush();
		}
		return WaitResult(result).shapes;
	}

	Part::TopoShape GeometryService::QueryProfileFace(FeatureHandle p_feature)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			Feature* const feature = m_bindings.Find(p_feature);
			auto* const profile = dynamic_cast<FeatureBaseProfile*>(feature);
			return profile != nullptr ? profile->getProfileFace() : Part::TopoShape{};
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryProfileFace(p_feature, result);
			m_queue.Flush();
		}
		return WaitResult(result).shape;
	}

	Part::TopoShape GeometryService::QuerySubShape(
		const TopoDS_Shape& p_shape, int32_t p_type, int32_t p_index)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QuerySubShapeInline(p_shape, p_type, p_index).shape;
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QuerySubShape(p_shape, p_type, p_index, result);
			m_queue.Flush();
		}
		return WaitResult(result).shape;
	}

	GeometryResult GeometryService::MeasureShape(
		const TopoDS_Shape& p_shape, ShapeMeasureKind p_kind)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return MeasureShapeInline(p_shape, p_kind);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MeasureShape(
				p_shape, static_cast<int32_t>(p_kind), result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::QueryFacePlane(const TopoDS_Shape& p_shape)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QueryFacePlaneInline(p_shape);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryFacePlane(p_shape, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::QueryFaceNormal(const TopoDS_Shape& p_shape)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QueryFaceNormalInline(p_shape);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryFaceNormal(p_shape, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::QueryCurveAxis(const TopoDS_Shape& p_shape)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QueryCurveAxisInline(p_shape);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryCurveAxis(p_shape, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::QueryDistance(
		const TopoDS_Shape& p_shapeA, const TopoDS_Shape& p_shapeB)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QueryDistanceInline(p_shapeA, p_shapeB);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryDistance(p_shapeA, p_shapeB, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::ComputeUpToFace(
		const TopoDS_Shape& p_upToFace,
		const TopoDS_Shape& p_support,
		const TopoDS_Shape& p_sketch,
		const std::string& p_method,
		const Maths::FVector3& p_dir)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return ComputeUpToFaceInline(
				p_upToFace, p_support, p_sketch, p_method, p_dir);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ComputeUpToFace(
				p_upToFace, p_support, p_sketch, p_method, p_dir, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::QueryContinuousEdges(
		const TopoDS_Shape& p_shape, const TopoDS_Shape& p_face)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QueryContinuousEdgesInline(p_shape, p_face);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryContinuousEdges(p_shape, p_face, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::QueryAdjacentFacesFromEdge(
		const TopoDS_Shape& p_edge, const TopoDS_Shape& p_base)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QueryAdjacentFacesFromEdgeInline(p_edge, p_base);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryAdjacentFacesFromEdge(p_edge, p_base, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::QueryDraggerPlacement(
		const TopoDS_Shape& p_edge, const TopoDS_Shape& p_face)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QueryDraggerPlacementInline(p_edge, p_face);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryDraggerPlacement(p_edge, p_face, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::QueryProfileCenter(const TopoDS_Shape& p_profile)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return QueryProfileCenterInline(p_profile);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.QueryProfileCenter(p_profile, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::MakeBox(
		double p_width, double p_depth, double p_height)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return MakeBoxInline(p_width, p_depth, p_height);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeBox(p_width, p_depth, p_height, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::MakeCylinder(double p_radius, double p_height)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return MakeCylinderInline(p_radius, p_height);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeCylinder(p_radius, p_height, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::MakeSphere(double p_radius)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return MakeSphereInline(p_radius);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeSphere(p_radius, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::MakeCone(
		double p_radiusBottom, double p_radiusTop, double p_height)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return MakeConeInline(p_radiusBottom, p_radiusTop, p_height);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.MakeCone(
				p_radiusBottom, p_radiusTop, p_height, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::TransformShape(
		const TopoDS_Shape& p_shape, const Base::Matrix4D& p_matrix)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return TransformShapeInline(p_shape, p_matrix);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.TransformShape(p_shape, p_matrix, result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	GeometryResult GeometryService::ExportShape(
		const TopoDS_Shape& p_shape,
		const std::string& p_path,
		ShapeExportFormat p_format)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			return ExportShapeInline(p_shape, p_path, p_format);
		}
		const GeometryResultHandle result = m_results.Allocate();
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.ExportShape(
				p_shape, p_path, static_cast<int32_t>(p_format), result);
			m_queue.Flush();
		}
		return WaitResult(result);
	}

	void GeometryService::RequestTessellation(
		TopoDS_Shape p_shape, uint64_t p_entityTag, uint64_t p_generation)
	{
		if (!IsRunning() || IsGeometryThread())
		{
			// Only tools/tests without a started service reach the first branch; the normal path
			// records BuildTessellation as a normal command in the geometry FIFO stream.
			m_driver.BuildTessellation(std::move(p_shape), p_entityTag, p_generation);
			return;
		}
		{
			std::lock_guard lock(m_recordMutex);
			m_commands.BuildTessellation(
				std::move(p_shape), p_entityTag, p_generation);
			m_queue.Flush();
		}
	}

	void GeometryService::SetTessellationHandler(TessellationHandler p_handler, void* p_context)
	{
		m_driver.SetTessellationHandler(p_handler, p_context);
	}
}
