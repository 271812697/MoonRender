#include "core/geometry/GeometryQueries.h"

#include "App/GizmoHelper.h"
#include "TopoShape.h"
#include "base/BoundBox.h"
#include "base/Exception.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
#include <BRepGProp.hxx>
#include <BRepGProp_Face.hxx>
#include <BRepIntCurveSurface_Inter.hxx>
#include <BRepLProp_SLProps.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCone.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRep_Tool.hxx>
#include <GeomAbs_CurveType.hxx>
#include <GeomAbs_Shape.hxx>
#include <GProp_GProps.hxx>
#include <Precision.hxx>
#include <TopAbs.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopoDS.hxx>
#include <gp_Dir.hxx>
#include <gp_Lin.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>
#include <gce_MakeDir.hxx>
#include <gce_MakeLin.hxx>

#include <cmath>
#include <vector>

namespace MOON::Geometry
{
	namespace
	{
		Part::TopoShape AsFace(const TopoDS_Shape& p_shape)
		{
			Part::TopoShape shape(p_shape);
			if (shape.isNull())
			{
				return {};
			}
			if (shape.getShape().ShapeType() == TopAbs_FACE)
			{
				return shape;
			}
			if (!shape.hasSubShape(TopAbs_FACE))
			{
				return {};
			}
			return shape.getSubTopoShape(TopAbs_FACE, 1);
		}

		struct CutFace
		{
			Part::TopoShape face;
			double distsq = 0.0;
		};

		std::vector<CutFace> FindAllFacesCutBy(
			const Part::TopoShape& p_shape,
			const Part::TopoShape& p_face,
			const gp_Dir& p_dir)
		{
			GProp_GProps props;
			BRepGProp::SurfaceProperties(p_face.getShape(), props);
			const gp_Pnt cog = props.CentreOfMass();
			const gp_Lin line = gce_MakeLin(cog, p_dir);

			std::vector<CutFace> result;
			BRepIntCurveSurface_Inter section;
			for (section.Init(p_shape.getShape(), line, Precision::Confusion());
				section.More(); section.Next())
			{
				const gp_Pnt point = section.Pnt();
				const double dsq = cog.SquareDistance(point);
				if (dsq < Precision::Confusion())
				{
					continue;
				}
				const gce_MakeDir makeDir(cog, point);
				if (!makeDir.IsDone())
				{
					continue;
				}
				if (makeDir.Value().IsOpposite(p_dir, Precision::Confusion()))
				{
					continue;
				}
				CutFace face;
				face.face = section.Face();
				face.face.mapSubElement(p_shape);
				face.distsq = dsq;
				result.push_back(std::move(face));
			}
			return result;
		}

		Maths::FVector3 ToVector(const gp_Dir& p_dir)
		{
			return { static_cast<float>(p_dir.X()), static_cast<float>(p_dir.Y()),
				static_cast<float>(p_dir.Z()) };
		}

		Maths::FVector3 ToVector(const gp_Pnt& p_point)
		{
			return { static_cast<float>(p_point.X()), static_cast<float>(p_point.Y()),
				static_cast<float>(p_point.Z()) };
		}
	}

	GeometryResult QuerySubShapeInline(
		const TopoDS_Shape& p_shape, int32_t p_type, int32_t p_index)
	{
		Part::TopoShape shape(p_shape);
		if (shape.isNull() || p_index <= 0)
		{
			return {};
		}
		Part::TopoShape sub = shape.getSubTopoShape(
			static_cast<TopAbs_ShapeEnum>(p_type), p_index);
		if (sub.isNull())
		{
			return {};
		}
		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		result.shape = std::move(sub);
		return result;
	}

	GeometryResult MeasureShapeInline(
		const TopoDS_Shape& p_shape, ShapeMeasureKind p_kind)
	{
		if (p_shape.IsNull())
		{
			return {};
		}
		GeometryResult result;
		switch (p_kind)
		{
		case ShapeMeasureKind::Linear:
		{
			GProp_GProps props;
			BRepGProp::LinearProperties(p_shape, props);
			result.ok = true;
			result.value = props.Mass();
			break;
		}
		case ShapeMeasureKind::Surface:
		{
			GProp_GProps props;
			BRepGProp::SurfaceProperties(p_shape, props);
			result.ok = true;
			result.value = props.Mass();
			result.hasPoint = true;
			result.point = ToVector(props.CentreOfMass());
			break;
		}
		case ShapeMeasureKind::BoxDiagonal:
		{
			Part::TopoShape shape(p_shape);
			result.ok = true;
			result.value = shape.getBoundBoxOptimal().CalcDiagonalLength();
			break;
		}
		default:
			break;
		}
		return result;
	}

	GeometryResult QueryFacePlaneInline(const TopoDS_Shape& p_shape)
	{
		Part::TopoShape root(p_shape);
		if (root.isNull())
		{
			return {};
		}
		gp_Pln plane;
		if (root.getShape().ShapeType() == TopAbs_FACE
			|| !root.hasSubShape(TopAbs_FACE))
		{
			// A face or a wire/edge profile (the latter is how a pad can grow from a closed
			// edge picked on the body); findPlane handles both and the "no plane" case.
			if (!root.findPlane(plane))
			{
				return {};
			}
		}
		else
		{
			Part::TopoShape face = AsFace(p_shape);
			if (face.isNull() || !face.findPlane(plane))
			{
				return {};
			}
		}
		GeometryResult result;
		result.ok = true;
		result.hasPoint = true;
		result.point = ToVector(plane.Location());
		result.hasDirection = true;
		result.direction = ToVector(plane.Axis().Direction());
		result.hasXAxis = true;
		result.xAxis = ToVector(plane.XAxis().Direction());
		result.hasYAxis = true;
		result.yAxis = ToVector(plane.YAxis().Direction());
		return result;
	}

	GeometryResult QueryFaceNormalInline(const TopoDS_Shape& p_shape)
	{
		Part::TopoShape face = AsFace(p_shape);
		if (face.isNull())
		{
			return {};
		}
		const TopoDS_Face topoFace = TopoDS::Face(face.getShape());
		BRepAdaptor_Surface adapt(topoFace);
		const double u = adapt.FirstUParameter()
			+ (adapt.LastUParameter() - adapt.FirstUParameter()) / 2.0;
		const double v = adapt.FirstVParameter()
			+ (adapt.LastVParameter() - adapt.FirstVParameter()) / 2.0;
		BRepLProp_SLProps prop(adapt, u, v, 2, Precision::Confusion());
		if (!prop.IsNormalDefined())
		{
			return {};
		}
		gp_Pnt point;
		gp_Vec normal;
		BRepGProp_Face(topoFace).Normal(u, v, point, normal);
		if (normal.Magnitude() <= Precision::Confusion())
		{
			return {};
		}
		GeometryResult result;
		result.ok = true;
		result.hasPoint = true;
		result.point = ToVector(point);
		result.hasDirection = true;
		result.direction = ToVector(gp_Dir(normal));
		return result;
	}

	GeometryResult QueryCurveAxisInline(const TopoDS_Shape& p_shape)
	{
		Part::TopoShape root(p_shape);
		if (root.isNull())
		{
			return {};
		}
		Part::TopoShape edge = root;
		if (root.getShape().ShapeType() != TopAbs_EDGE)
		{
			if (!root.hasSubShape(TopAbs_EDGE))
			{
				return {};
			}
			edge = root.getSubTopoShape(TopAbs_EDGE, 1);
		}
		const TopoDS_Edge topoEdge = TopoDS::Edge(edge.getShape());
		BRepAdaptor_Curve adapt(topoEdge);
		gp_Pnt base;
		gp_Dir direction;
		CurveKind kind = CurveKind::Other;
		switch (adapt.GetType())
		{
		case GeomAbs_Line:
			kind = CurveKind::Line;
			base = adapt.Line().Location();
			direction = adapt.Line().Direction();
			break;
		case GeomAbs_Circle:
			kind = CurveKind::Circle;
			base = adapt.Circle().Location();
			direction = adapt.Circle().Axis().Direction();
			break;
		default:
		{
			const double middle
				= 0.5 * (adapt.FirstParameter() + adapt.LastParameter());
			gp_Vec tangent;
			adapt.D1(middle, base, tangent);
			if (tangent.Magnitude() <= Precision::Confusion())
			{
				return {};
			}
			direction = gp_Dir(tangent);
			break;
		}
		}
		GeometryResult result;
		result.ok = true;
		result.curveKind = static_cast<int32_t>(kind);
		result.hasPoint = true;
		result.point = ToVector(base);
		result.hasDirection = true;
		result.direction = ToVector(direction);
		return result;
	}

	GeometryResult QueryDistanceInline(
		const TopoDS_Shape& p_shapeA, const TopoDS_Shape& p_shapeB)
	{
		if (p_shapeA.IsNull() || p_shapeB.IsNull())
		{
			return {};
		}
		BRepExtrema_DistShapeShape distance(p_shapeA, p_shapeB);
		if (!distance.IsDone())
		{
			return {};
		}
		GeometryResult result;
		result.ok = true;
		result.value = distance.Value();
		return result;
	}

	GeometryResult ComputeUpToFaceInline(
		const TopoDS_Shape& p_upToFace,
		const TopoDS_Shape& p_support,
		const TopoDS_Shape& p_sketch,
		const std::string& p_method,
		const Maths::FVector3& p_dir)
	{
		Part::TopoShape support(p_support);
		Part::TopoShape sketch(p_sketch);
		gp_Dir dir(p_dir.x, p_dir.y, p_dir.z);
		Part::TopoShape upToFace(p_upToFace);

		if (p_method == "UpToLast" || p_method == "UpToFirst")
		{
			const std::vector<CutFace> faces = FindAllFacesCutBy(support, sketch, dir);
			if (faces.empty())
			{
				throw Base::ValueError("SketchBased: No faces found in this direction");
			}
			auto nearest = faces.begin();
			auto farthest = faces.begin();
			for (auto it = faces.begin(); it != faces.end(); ++it)
			{
				if (it->distsq > farthest->distsq)
				{
					farthest = it;
				}
				else if (it->distsq < nearest->distsq)
				{
					nearest = it;
				}
			}
			upToFace = (p_method == "UpToLast" ? farthest->face : nearest->face);
		}
		else if (FindAllFacesCutBy(upToFace, sketch, dir).empty())
		{
			dir = -dir;
		}

		if (upToFace.shapeType(true) != TopAbs_FACE)
		{
			if (!upToFace.hasSubShape(TopAbs_FACE))
			{
				throw Base::ValueError("SketchBased: Up to face: No face found");
			}
			upToFace = upToFace.getSubTopoShape(TopAbs_FACE, 1);
		}

		const TopoDS_Face face = TopoDS::Face(upToFace.getShape());
		BRepAdaptor_Surface adapt(face);
		if (adapt.GetType() == GeomAbs_Plane)
		{
			if (dir.IsNormal(adapt.Plane().Axis().Direction(), Precision::Confusion()))
			{
				throw Base::ValueError(
					"SketchBased: Up to face: Must not be parallel to extrusion direction!");
			}
		}

		BRepExtrema_DistShapeShape distance(sketch.getShape(), face);
		if (distance.Value() < Precision::Confusion())
		{
			throw Base::ValueError("SketchBased: Up to face: Must not intersect sketch!");
		}

		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		result.shape = std::move(upToFace);
		result.hasDirection = true;
		result.direction = ToVector(dir);
		return result;
	}

	GeometryResult QueryContinuousEdgesInline(
		const TopoDS_Shape& p_shape, const TopoDS_Shape& p_face)
	{
		Part::TopoShape shape(p_shape);
		Part::TopoShape face(p_face);
		if (shape.isNull() || face.isNull())
		{
			return {};
		}
		GeometryResult result;
		result.ok = true;
		for (TopExp_Explorer explorer(face.getShape(), TopAbs_EDGE);
			explorer.More(); explorer.Next())
		{
			const TopoDS_Shape& edge = explorer.Current();
			const std::vector<TopoDS_Shape> faces
				= shape.findAncestorsShapes(edge, TopAbs_FACE);
			if (faces.size() != 2)
			{
				continue;
			}
			const GeomAbs_Shape continuity = BRep_Tool::Continuity(
				TopoDS::Edge(edge), TopoDS::Face(faces.front()),
				TopoDS::Face(faces.back()));
			if (continuity != GeomAbs_C0)
			{
				continue;
			}
			result.shapes.push_back(Part::TopoShape(edge));
		}
		return result;
	}

	GeometryResult QueryAdjacentFacesFromEdgeInline(
		const TopoDS_Shape& p_edge, const TopoDS_Shape& p_base)
	{
		Part::TopoShape edge(p_edge);
		Part::TopoShape base(p_base);
		if (edge.isNull() || base.isNull())
		{
			return {};
		}
		TopTools_IndexedDataMapOfShapeListOfShape edgeToFace;
		TopExp::MapShapesAndAncestors(
			base.getShape(), TopAbs_EDGE, TopAbs_FACE, edgeToFace);
		if (!edgeToFace.Contains(edge.getShape()))
		{
			return {};
		}
		const TopTools_ListOfShape& faces = edgeToFace.FindFromKey(edge.getShape());
		if (faces.Extent() < 2)
		{
			return {};
		}
		auto it = faces.begin();
		GeometryResult result;
		result.ok = true;
		result.shapes.push_back(Part::TopoShape(*it++));
		result.shapes.push_back(Part::TopoShape(*it));
		return result;
	}

	GeometryResult QueryDraggerPlacementInline(
		const TopoDS_Shape& p_edge, const TopoDS_Shape& p_face)
	{
		Part::TopoShape edge(p_edge);
		Part::TopoShape face(p_face);
		if (edge.isNull() || face.isNull())
		{
			return {};
		}
		const DraggerPlacementProps props = getDraggerPlacementFromEdgeAndFace(edge, face);
		GeometryResult result;
		result.ok = true;
		result.hasPoint = true;
		result.point = { static_cast<float>(props.position.x),
			static_cast<float>(props.position.y), static_cast<float>(props.position.z) };
		result.hasDirection = true;
		result.direction = { static_cast<float>(props.dir.x),
			static_cast<float>(props.dir.y), static_cast<float>(props.dir.z) };
		return result;
	}

	GeometryResult QueryProfileCenterInline(const TopoDS_Shape& p_profile)
	{
		if (p_profile.IsNull())
		{
			return {};
		}
		Part::TopoShape profile(p_profile);
		Part::TopoShape face = profile.makeElementFace(nullptr, "Part::FaceMakerCheese");
		if (face.isNull() || !face.hasSubShape(TopAbs_FACE))
		{
			return {};
		}
		Part::TopoShape sub = face.getSubTopoShape(TopAbs_FACE, 1);
		GProp_GProps props;
		BRepGProp::SurfaceProperties(sub.getShape(), props);
		GeometryResult result;
		result.ok = true;
		result.hasPoint = true;
		result.point = ToVector(props.CentreOfMass());
		return result;
	}

	GeometryResult MakeBoxInline(double p_width, double p_depth, double p_height)
	{
		BRepPrimAPI_MakeBox maker(p_width, p_depth, p_height);
		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		result.shape = maker.Shape();
		return result;
	}

	GeometryResult MakeCylinderInline(double p_radius, double p_height)
	{
		BRepPrimAPI_MakeCylinder maker(p_radius, p_height);
		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		result.shape = maker.Shape();
		return result;
	}

	GeometryResult MakeSphereInline(double p_radius)
	{
		BRepPrimAPI_MakeSphere maker(p_radius);
		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		result.shape = maker.Shape();
		return result;
	}

	GeometryResult MakeConeInline(
		double p_radiusBottom, double p_radiusTop, double p_height)
	{
		GeometryResult result;
		result.ok = true;
		result.hasShape = true;
		if (std::abs(p_radiusTop - p_radiusBottom) < Precision::Confusion())
		{
			BRepPrimAPI_MakeCylinder maker(p_radiusTop, p_height);
			result.shape = maker.Shape();
		}
		else
		{
			BRepPrimAPI_MakeCone maker(p_radiusBottom, p_radiusTop, p_height);
			result.shape = maker.Shape();
		}
		return result;
	}

	GeometryResult TransformShapeInline(
		const TopoDS_Shape& p_shape, const Base::Matrix4D& p_matrix)
	{
		if (p_shape.IsNull())
		{
			return {};
		}
		Part::TopoShape shape(p_shape);
		shape.setTransform(p_matrix);
		GeometryResult result;
		result.ok = true;
		result.hasShape = !shape.isNull();
		result.shape = std::move(shape);
		return result;
	}

	GeometryResult ExportShapeInline(
		const TopoDS_Shape& p_shape,
		const std::string& p_path,
		ShapeExportFormat p_format)
	{
		if (p_shape.IsNull() || p_path.empty())
		{
			return {};
		}
		Part::TopoShape shape(p_shape);
		if (p_format == ShapeExportFormat::Stl)
		{
			shape.exportStl(p_path.c_str(), true);
		}
		else
		{
			shape.exportStep(p_path.c_str());
		}
		GeometryResult result;
		result.ok = true;
		return result;
	}
}
