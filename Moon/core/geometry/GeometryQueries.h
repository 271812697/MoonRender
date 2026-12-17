#pragma once
#include "core/geometry/GeometryResults.h"

#include <Maths/FVector3.h>
#include <base/Matrix.h>
#include <TopoDS_Shape.hxx>

#include <cstdint>
#include <string>

namespace MOON::Geometry
{
	/** Read-only geometry queries used by the editor and task panels.
	 *
	 * The functions run on the geometry backend (or inline when the service is not running);
	 * they are exposed through GeometryDriverAPI.inc commands so the editor never calls an OCCT
	 * algorithm on the UI thread. */
	GeometryResult QuerySubShapeInline(
		const TopoDS_Shape& p_shape, int32_t p_type, int32_t p_index);

	GeometryResult MeasureShapeInline(
		const TopoDS_Shape& p_shape, ShapeMeasureKind p_kind);

	GeometryResult QueryFacePlaneInline(const TopoDS_Shape& p_shape);
	GeometryResult QueryFaceNormalInline(const TopoDS_Shape& p_shape);
	GeometryResult QueryCurveAxisInline(const TopoDS_Shape& p_shape);

	GeometryResult QueryDistanceInline(
		const TopoDS_Shape& p_shapeA, const TopoDS_Shape& p_shapeB);

	GeometryResult ComputeUpToFaceInline(
		const TopoDS_Shape& p_upToFace,
		const TopoDS_Shape& p_support,
		const TopoDS_Shape& p_sketch,
		const std::string& p_method,
		const Maths::FVector3& p_dir);

	GeometryResult QueryContinuousEdgesInline(
		const TopoDS_Shape& p_shape, const TopoDS_Shape& p_face);

	GeometryResult QueryAdjacentFacesFromEdgeInline(
		const TopoDS_Shape& p_edge, const TopoDS_Shape& p_base);

	GeometryResult QueryDraggerPlacementInline(
		const TopoDS_Shape& p_edge, const TopoDS_Shape& p_face);

	GeometryResult QueryProfileCenterInline(const TopoDS_Shape& p_profile);

	GeometryResult MakeBoxInline(double p_width, double p_depth, double p_height);
	GeometryResult MakeCylinderInline(double p_radius, double p_height);
	GeometryResult MakeSphereInline(double p_radius);
	GeometryResult MakeConeInline(
		double p_radiusBottom, double p_radiusTop, double p_height);
	GeometryResult TransformShapeInline(
		const TopoDS_Shape& p_shape, const Base::Matrix4D& p_matrix);
	GeometryResult ExportShapeInline(
		const TopoDS_Shape& p_shape,
		const std::string& p_path,
		ShapeExportFormat p_format);
}
