#include "core/geometry/GeometryDriver.h"

#include "core/geometry/GeometryDispatcher.h"
#include "core/geometry/GeometryQueries.h"
#include "core/geometry/GeometryTessellation.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureBaseProfile.h"
#include "Sketcher/SketcherObj.h"

#include <TopAbs_ShapeEnum.hxx>

#include <exception>
#include <memory>
#include <stdexcept>
#include <utility>

namespace MOON::Geometry
{
	namespace
	{
		template <typename Fn>
		void RunQuery(
			GeometryResultTable& p_results,
			GeometryResultHandle p_result,
			Fn&& p_query)
		{
			try
			{
				p_results.Complete(p_result, p_query());
			}
			catch (...)
			{
				p_results.Fail(p_result, std::current_exception());
			}
		}
	}

	GeometryDriver::GeometryDriver(
		GeometryBindings& p_bindings,
		GeometryResultTable& p_results)
		: m_bindings(p_bindings), m_results(p_results)
	{
	}

	GeometryDispatcher GeometryDriver::GetDispatcher() const
	{
		return ConcreteDispatcher<GeometryDriver>::Make();
	}

	void GeometryDriver::SetTessellationHandler(TessellationHandler p_handler, void* p_context)
	{
		std::lock_guard lock(m_handlerMutex);
		m_tessellationHandler = p_handler;
		m_tessellationContext = p_context;
	}

	void GeometryDriver::SetStopping(bool p_stopping)
	{
		m_stopping.store(p_stopping, std::memory_order_release);
	}

	Feature* GeometryDriver::ResolveFeature(
		FeatureHandle p_handle, GeometryResultHandle p_result)
	{
		Feature* const feature = m_bindings.Find(p_handle);
		if (feature == nullptr)
		{
			Fail(p_result, std::make_exception_ptr(
				std::runtime_error("geometry command used an invalid feature handle")));
		}
		return feature;
	}

	SketcherObj* GeometryDriver::ResolveSketch(
		SketchHandle p_handle, GeometryResultHandle p_result)
	{
		SketcherObj* const sketch = m_bindings.Find(p_handle);
		if (sketch == nullptr)
		{
			Fail(p_result, std::make_exception_ptr(
				std::runtime_error("geometry command used an invalid sketch handle")));
		}
		return sketch;
	}

	void GeometryDriver::CompleteBool(GeometryResultHandle p_result, bool p_ok)
	{
		GeometryResult result;
		result.ok = p_ok;
		m_results.Complete(p_result, std::move(result));
	}

	void GeometryDriver::CompleteShape(GeometryResultHandle p_result, Part::TopoShape p_shape)
	{
		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		result.shape = std::move(p_shape);
		m_results.Complete(p_result, std::move(result));
	}

	void GeometryDriver::CompleteResult(
		GeometryResultHandle p_result, GeometryResult p_value)
	{
		m_results.Complete(p_result, std::move(p_value));
	}

	void GeometryDriver::Fail(GeometryResultHandle p_result, std::exception_ptr p_error)
	{
		m_results.Fail(p_result, std::move(p_error));
	}

	void GeometryDriver::ExecuteFeature(FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			CompleteBool(p_result, feature->execute());
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::RefineFeature(FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			// Runs the refine body directly on this thread (Feature::refineResultShape checks
			// IsGeometryThread() and does not send another command back to the queue).
			feature->refineResultShape();
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::BuildSketch(SketchHandle p_sketch, GeometryResultHandle p_result)
	{
		SketcherObj* const sketch = ResolveSketch(p_sketch, p_result);
		if (sketch == nullptr)
		{
			return;
		}
		try
		{
			// Same as RefineFeature: makeDone() sees it is on the geometry thread and builds
			// the wire/face directly instead of queueing another command.
			sketch->makeDone();
			CompleteBool(p_result, true);
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::QueryWorldTopoShape(FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			CompleteShape(p_result, feature->getWorldTopoShape());
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::QueryBaseSolidShape(FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		try
		{
			Part::TopoShape found;
			for (Feature* base = feature->getBaseFeature(); base != nullptr;
				base = base->getBaseFeature())
			{
				Part::TopoShape shape = base->getWorldTopoShape();
				if (shape.isNull())
				{
					continue;
				}
				if (shape.countSubShapes(TopAbs_SOLID) > 0)
				{
					found = std::move(shape);
					break;
				}
			}
			CompleteShape(p_result, std::move(found));
		}
		catch (...)
		{
			Fail(p_result, std::current_exception());
		}
	}

	void GeometryDriver::QueryBaseSubShapes(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		RunQuery(m_results, p_result, [feature]() {
			GeometryResult result;
			result.ok = true;
			result.shapes = feature->getBaseTopoFaceShapes();
			return result;
		});
	}

	void GeometryDriver::QueryProfileFace(
		FeatureHandle p_feature, GeometryResultHandle p_result)
	{
		Feature* const feature = ResolveFeature(p_feature, p_result);
		if (feature == nullptr)
		{
			return;
		}
		auto* const profile = dynamic_cast<FeatureBaseProfile*>(feature);
		if (profile == nullptr)
		{
			Fail(p_result, std::make_exception_ptr(
				std::runtime_error("geometry command used a non-profile feature")));
			return;
		}
		RunQuery(m_results, p_result, [profile]() {
			GeometryResult result;
			result.ok = true;
			result.shape = profile->getProfileFace();
			result.hasShape = !result.shape.isNull();
			return result;
		});
	}

	void GeometryDriver::QuerySubShape(
		TopoDS_Shape p_shape, int32_t p_type, int32_t p_index,
		GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QuerySubShapeInline(p_shape, p_type, p_index);
		});
	}

	void GeometryDriver::MeasureShape(
		TopoDS_Shape p_shape, int32_t p_kind, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MeasureShapeInline(
				p_shape, static_cast<ShapeMeasureKind>(p_kind));
		});
	}

	void GeometryDriver::QueryFacePlane(
		TopoDS_Shape p_shape, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryFacePlaneInline(p_shape);
		});
	}

	void GeometryDriver::QueryFaceNormal(
		TopoDS_Shape p_shape, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryFaceNormalInline(p_shape);
		});
	}

	void GeometryDriver::QueryCurveAxis(
		TopoDS_Shape p_shape, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryCurveAxisInline(p_shape);
		});
	}

	void GeometryDriver::QueryDistance(
		TopoDS_Shape p_shapeA, TopoDS_Shape p_shapeB, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryDistanceInline(p_shapeA, p_shapeB);
		});
	}

	void GeometryDriver::ComputeUpToFace(
		TopoDS_Shape p_upToFace, TopoDS_Shape p_support, TopoDS_Shape p_sketch,
		std::string p_method, Maths::FVector3 p_dir, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return ComputeUpToFaceInline(
				p_upToFace, p_support, p_sketch, p_method, p_dir);
		});
	}

	void GeometryDriver::QueryContinuousEdges(
		TopoDS_Shape p_shape, TopoDS_Shape p_face, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryContinuousEdgesInline(p_shape, p_face);
		});
	}

	void GeometryDriver::QueryAdjacentFacesFromEdge(
		TopoDS_Shape p_edge, TopoDS_Shape p_base, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryAdjacentFacesFromEdgeInline(p_edge, p_base);
		});
	}

	void GeometryDriver::QueryDraggerPlacement(
		TopoDS_Shape p_edge, TopoDS_Shape p_face, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryDraggerPlacementInline(p_edge, p_face);
		});
	}

	void GeometryDriver::QueryProfileCenter(
		TopoDS_Shape p_profile, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return QueryProfileCenterInline(p_profile);
		});
	}

	void GeometryDriver::MakeBox(
		double p_width, double p_depth, double p_height, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MakeBoxInline(p_width, p_depth, p_height);
		});
	}

	void GeometryDriver::MakeCylinder(
		double p_radius, double p_height, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MakeCylinderInline(p_radius, p_height);
		});
	}

	void GeometryDriver::MakeSphere(double p_radius, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MakeSphereInline(p_radius);
		});
	}

	void GeometryDriver::MakeCone(
		double p_radiusBottom, double p_radiusTop, double p_height,
		GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return MakeConeInline(p_radiusBottom, p_radiusTop, p_height);
		});
	}

	void GeometryDriver::TransformShape(
		TopoDS_Shape p_shape, Base::Matrix4D p_matrix, GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return TransformShapeInline(p_shape, p_matrix);
		});
	}

	void GeometryDriver::ExportShape(
		TopoDS_Shape p_shape, std::string p_path, int32_t p_format,
		GeometryResultHandle p_result)
	{
		RunQuery(m_results, p_result, [&]() {
			return ExportShapeInline(
				p_shape, p_path, static_cast<ShapeExportFormat>(p_format));
		});
	}

	void GeometryDriver::BuildTessellation(
		TopoDS_Shape p_shape, uint64_t p_entityTag, uint64_t p_generation)
	{
		if (m_stopping.load(std::memory_order_acquire))
		{
			return;
		}

		auto result = std::make_shared<DiscretizationResult>();
		try
		{
			Part::TopoShape workShape(std::move(p_shape));
			*result = BuildDiscretization(workShape, workShape.getAccuracy());
		}
		catch (const std::exception& e)
		{
			CORE_ERROR("[Geometry] tessellation failed: {0}", e.what());
			return;
		}
		catch (...)
		{
			CORE_ERROR("[Geometry] tessellation failed");
			return;
		}

		if (m_stopping.load(std::memory_order_acquire))
		{
			return;
		}

		TessellationHandler handler = nullptr;
		void* context = nullptr;
		{
			std::lock_guard lock(m_handlerMutex);
			handler = m_tessellationHandler;
			context = m_tessellationContext;
		}
		if (handler != nullptr)
		{
			handler(context, p_entityTag, p_generation, std::move(result));
		}
	}
}
