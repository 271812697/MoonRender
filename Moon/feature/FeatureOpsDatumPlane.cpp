// The datum plane, as an operation instead of a class.
//
// Same treatment as the datum line (see FeatureOpsDatumLine.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature3D whose row says
// "DatumPlaneFeature", and this file is what that type does. Its nine parameters are read and
// written through the functions below - the panel and the document use them too - and the
// modes themselves live in feature/DatumPlaneMode.h.

#include "TopoShape.h"

#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/DatumPlaneMode.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParams.h"
#include "base/BoundBox.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRep_Tool.hxx>
#include <GeomAPI_ProjectPointOnCurve.hxx>
#include <Geom_Curve.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>
#include <TopAbs.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Ax3.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;

			Maths::FVector3 fromGp(const gp_Pnt& p_point)
			{
				return Maths::FVector3(
					static_cast<float>(p_point.X()),
					static_cast<float>(p_point.Y()),
					static_cast<float>(p_point.Z()));
			}

			Maths::FVector3 fromGp(const gp_Dir& p_direction)
			{
				return Maths::FVector3(
					static_cast<float>(p_direction.X()),
					static_cast<float>(p_direction.Y()),
					static_cast<float>(p_direction.Z()));
			}

			/** An X axis for a plane whose normal is given: the world Z projected onto the
			 * plane, or the world X when the normal is (nearly) vertical.
			 *
			 * A plane that three picked points or an edge define has no natural X direction,
			 * and letting one come out of the numbers would make the plane - and any sketch
			 * later put on it - spin with every recompute. FreeCAD makes the same choice for
			 * its "make Y vertical" attachment. */
			Maths::FVector3 stableXAxis(const Maths::FVector3& p_normal)
			{
				const Maths::FVector3 worldZ(0.0f, 0.0f, 1.0f);
				Maths::FVector3 axis
					= worldZ - p_normal * Maths::FVector3::Dot(worldZ, p_normal);
				if (Maths::FVector3::Length(axis) < 1.0e-4f) {
					const Maths::FVector3 worldX(1.0f, 0.0f, 0.0f);
					axis = worldX - p_normal * Maths::FVector3::Dot(worldX, p_normal);
				}
				return Maths::FVector3::Normalize(axis);
			}

			/** The points a reference stands for: a vertex is its own point, an edge gives its
			 * two ends - the reading FreeCAD's three-point attachment does. */
			void appendReferencePoints(
				const Part::TopoShape& p_reference,
				std::vector<gp_Pnt>& p_points)
			{
				if (p_reference.isNull()) {
					return;
				}
				switch (p_reference.getShape().ShapeType()) {
				case TopAbs_VERTEX:
					p_points.push_back(
						BRep_Tool::Pnt(TopoDS::Vertex(p_reference.getShape())));
					break;
				case TopAbs_EDGE: {
					BRepAdaptor_Curve curve(TopoDS::Edge(p_reference.getShape()));
					double first = curve.FirstParameter();
					double last = curve.LastParameter();
					if (Precision::IsInfinite(first) || Precision::IsInfinite(last)) {
						first = 0.0;
						last = 1.0;
					}
					p_points.push_back(curve.Value(first));
					p_points.push_back(curve.Value(last));
					break;
				}
				default:
					break;
				}
			}

			/// One of the nine parameters, under its key and with its default.

			/** The origin of the shape below: what the "parallel to a global plane" modes pass
			 * through. The world origin when there is nothing below. */
			Maths::FVector3 BaseOrigin(Feature& p_feature)
			{
				if (Feature* base = p_feature.getBaseFeature()) {
					// The pose of the shape below: the global-parallel modes go through the
					// origin of the body they are attached to, the way FreeCAD's ObjectXY/
					// XZ/YZ do, rather than through the world origin. It is read inside the
					// body - the placement of the body node is not part of the chain - and it
					// comes out of the entity's transform row, not off an actor.
					Maths::FVector3 position(0.0f, 0.0f, 0.0f);
					Maths::FQuaternion rotation;
					Maths::FVector3 scale(1.0f, 1.0f, 1.0f);
					FeatureLocalPose(*base, position, rotation, scale);
					return position;
				}
				return Maths::FVector3(0.0f, 0.0f, 0.0f);
			}

			/** The attachment of the current mode.
			 * @return false when the references do not describe it - wrong kind, too few of
			 * them, or a degenerate configuration - which leaves the plane where it was. */
			bool ResolveAttachment(
				Feature& p_feature,
				Maths::FVector3& p_origin,
				Maths::FVector3& p_normal,
				Maths::FVector3& p_xAxis)
			{
				// Read off the row once: the switch below is the whole point of the function.
				const DatumPlaneMapMode mapMode = DatumPlaneMapModeOf(p_feature);
				switch (mapMode) {
				case DatumPlaneMapMode::Deactivated:
					// Nothing to attach to: the plane is the global XY plane, moved by the
					// offset (which is what the panel's placement fields are for).
					p_origin = Maths::FVector3(0.0f, 0.0f, 0.0f);
					p_normal = Maths::FVector3(0.0f, 0.0f, 1.0f);
					p_xAxis = Maths::FVector3(1.0f, 0.0f, 0.0f);
					return true;
				case DatumPlaneMapMode::ObjectXY:
				case DatumPlaneMapMode::ObjectXZ:
				case DatumPlaneMapMode::ObjectYZ: {
					p_origin = BaseOrigin(p_feature);
					if (mapMode == DatumPlaneMapMode::ObjectXY) {
						p_normal = Maths::FVector3(0.0f, 0.0f, 1.0f);
						p_xAxis = Maths::FVector3(1.0f, 0.0f, 0.0f);
					}
					else if (mapMode == DatumPlaneMapMode::ObjectXZ) {
						p_normal = Maths::FVector3(0.0f, 1.0f, 0.0f);
						p_xAxis = Maths::FVector3(1.0f, 0.0f, 0.0f);
					}
					else {
						p_normal = Maths::FVector3(1.0f, 0.0f, 0.0f);
						p_xAxis = Maths::FVector3(0.0f, 1.0f, 0.0f);
					}
					return true;
				}
				case DatumPlaneMapMode::FlatFace: {
					Part::TopoShape faceShape = p_feature.getBaseTopoFaceShape();
					if (faceShape.isNull()
						|| faceShape.getShape().ShapeType() != TopAbs_FACE) {
						CORE_ERROR(
							"{0}: 'Flat face' needs one face as its support",
							p_feature.GetName());
						return false;
					}
					gp_Pln plane;
					if (!faceShape.findPlane(plane)) {
						CORE_ERROR(
							"{0}: the face it is attached to is not flat",
							p_feature.GetName());
						return false;
					}
					const gp_Ax3 position = plane.Position();
					p_origin = fromGp(position.Location());
					p_normal = fromGp(position.Direction());
					p_xAxis = fromGp(position.XDirection());
					if (faceShape.getShape().Orientation() == TopAbs_REVERSED) {
						// A face can be oriented against its own surface (the inside of a
						// pocket is); the plane then faces the other way, like FreeCAD.
						p_normal = -p_normal;
					}
					return true;
				}
				case DatumPlaneMapMode::ThreePoints: {
					std::vector<gp_Pnt> points;
					for (const Part::TopoShape& reference
						: p_feature.getBaseTopoFaceShapes()) {
						appendReferencePoints(reference, points);
						if (points.size() >= 3) {
							break;
						}
					}
					if (points.size() < 3) {
						CORE_ERROR(
							"{0}: 'Three points' needs three points as its support (a "
							"vertex is one, an edge counts as two)",
							p_feature.GetName());
						return false;
					}
					const gp_Vec first(points[0], points[1]);
					const gp_Vec second(points[0], points[2]);
					if (first.Magnitude() < Precision::Confusion()
						|| second.Magnitude() < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: two of the three points are the same",
							p_feature.GetName());
						return false;
					}
					gp_Vec planeNormal = first.Crossed(second);
					if (planeNormal.Magnitude() < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the three points lie on one line, they do not make a "
							"plane",
							p_feature.GetName());
						return false;
					}
					planeNormal.Normalize();
					p_origin = fromGp(points[0]);
					p_normal = Maths::FVector3(
						static_cast<float>(planeNormal.X()),
						static_cast<float>(planeNormal.Y()),
						static_cast<float>(planeNormal.Z()));
					p_xAxis = Maths::FVector3::Normalize(fromGp(first.Normalized()));
					return true;
				}
				case DatumPlaneMapMode::NormalToEdge: {
					Part::TopoShape edgeShape = p_feature.getBaseTopoEdgeShape();
					if (edgeShape.isNull()
						|| edgeShape.getShape().ShapeType() != TopAbs_EDGE) {
						CORE_ERROR(
							"{0}: 'Normal to edge' needs one edge as its support",
							p_feature.GetName());
						return false;
					}
					BRepAdaptor_Curve curve(TopoDS::Edge(edgeShape.getShape()));
					double parameter = curve.FirstParameter();
					gp_Pnt point = curve.Value(parameter);

					// A second reference - a vertex - says *where* along the edge the plane
					// stands; without one it stands at the start of the edge.
					if (p_feature.getSubValues().size() > 1) {
						const Part::TopoShape vertexShape
							= p_feature.resolveBaseSubShape(1);
						if (!vertexShape.isNull()
							&& vertexShape.getShape().ShapeType() == TopAbs_VERTEX) {
							const gp_Pnt vertexPoint = BRep_Tool::Pnt(
								TopoDS::Vertex(vertexShape.getShape()));
							// The projection gives a parameter on the *curve*, which for a
							// trimmed edge can sit outside the part the edge covers, so it is
							// clamped back into the edge before it is used.
							double first = 0.0;
							double last = 0.0;
							const Handle(Geom_Curve) curveHandle = BRep_Tool::Curve(
								TopoDS::Edge(edgeShape.getShape()), first, last);
							if (!curveHandle.IsNull()) {
								GeomAPI_ProjectPointOnCurve projector(
									vertexPoint, curveHandle);
								if (projector.NbPoints() > 0) {
									parameter = std::clamp(
										projector.LowerDistanceParameter(),
										curve.FirstParameter(),
										curve.LastParameter());
									point = curve.Value(parameter);
								}
							}
						}
					}

					gp_Pnt onCurve;
					gp_Vec tangent;
					curve.D1(parameter, onCurve, tangent);
					if (tangent.Magnitude() < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the edge it is attached to has no direction there",
							p_feature.GetName());
						return false;
					}
					tangent.Normalize();
					p_origin = fromGp(point);
					p_normal = Maths::FVector3(
						static_cast<float>(tangent.X()),
						static_cast<float>(tangent.Y()),
						static_cast<float>(tangent.Z()));
					p_xAxis = stableXAxis(p_normal);
					return true;
				}
				}
				return false;
			}
		}

		void CreateDatumPlane(Feature& p_feature)
		{
			// The defaults are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A
			// key that is already there is left alone (a document being read fills the row in
			// right after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has("mapMode")) {
					data->SetInteger(
						"mapMode", static_cast<int>(DatumPlaneMapMode::ObjectXY));
				}
				if (!has("offset")) {
					data->SetVector("offset", Maths::FVector3(0.0f, 0.0f, 0.0f));
				}
				if (!has("rotation")) {
					data->SetNumber("rotation", 0.0);
				}
				if (!has("automaticSize")) {
					data->SetFlag("automaticSize", true);
				}
				if (!has("length")) {
					data->SetNumber("length", 40.0);
				}
				if (!has("width")) {
					data->SetNumber("width", 40.0);
				}
				// The placement the last attachment produced. It starts on the world XY
				// plane, which is where a plane that has never been attached stands.
				if (!has("origin")) {
					data->SetVector("origin", Maths::FVector3(0.0f, 0.0f, 0.0f));
				}
				if (!has("normal")) {
					data->SetVector("normal", Maths::FVector3(0.0f, 0.0f, 1.0f));
				}
				if (!has("xAxis")) {
					data->SetVector("xAxis", Maths::FVector3(1.0f, 0.0f, 0.0f));
				}
			}
		}

		DatumPlaneMapMode DatumPlaneMapModeOf(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<DatumPlaneMapMode>(data != nullptr
				? data->Integer("mapMode", static_cast<int>(DatumPlaneMapMode::ObjectXY))
				: static_cast<int>(DatumPlaneMapMode::ObjectXY));
		}

		void SetDatumPlaneMapMode(Feature& p_feature, DatumPlaneMapMode p_map_mode)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("mapMode", static_cast<int>(p_map_mode));
			}
		}

		Maths::FVector3 DatumPlaneOffset(Feature const& p_feature)
		{
			return VectorOf(p_feature, "offset", Maths::FVector3(0.0f, 0.0f, 0.0f));
		}

		void SetDatumPlaneOffset(Feature& p_feature, const Maths::FVector3& p_offset)
		{
			SetVectorOf(p_feature, "offset", p_offset);
		}

		float DatumPlaneRotation(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("rotation", 0.0) : 0.0);
		}

		void SetDatumPlaneRotation(Feature& p_feature, float p_rotation)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("rotation", static_cast<double>(p_rotation));
			}
		}

		bool DatumPlaneAutomaticSize(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data == nullptr || data->Flag("automaticSize", true);
		}

		void SetDatumPlaneAutomaticSize(Feature& p_feature, bool p_automatic_size)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetFlag("automaticSize", p_automatic_size);
			}
		}

		float DatumPlaneLength(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("length", 40.0) : 40.0);
		}

		void SetDatumPlaneLength(Feature& p_feature, float p_length)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("length", static_cast<double>(p_length));
			}
		}

		float DatumPlaneWidth(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("width", 40.0) : 40.0);
		}

		void SetDatumPlaneWidth(Feature& p_feature, float p_width)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("width", static_cast<double>(p_width));
			}
		}

		Maths::FVector3 DatumPlaneOrigin(Feature const& p_feature)
		{
			return VectorOf(p_feature, "origin", Maths::FVector3(0.0f, 0.0f, 0.0f));
		}

		void SetDatumPlaneOrigin(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			SetVectorOf(p_feature, "origin", p_origin);
		}

		Maths::FVector3 DatumPlaneNormal(Feature const& p_feature)
		{
			return VectorOf(p_feature, "normal", Maths::FVector3(0.0f, 0.0f, 1.0f));
		}

		void SetDatumPlaneNormal(Feature& p_feature, const Maths::FVector3& p_normal)
		{
			SetVectorOf(p_feature, "normal", p_normal);
		}

		Maths::FVector3 DatumPlaneXAxis(Feature const& p_feature)
		{
			return VectorOf(p_feature, "xAxis", Maths::FVector3(1.0f, 0.0f, 0.0f));
		}

		void SetDatumPlaneXAxis(Feature& p_feature, const Maths::FVector3& p_x_axis)
		{
			SetVectorOf(p_feature, "xAxis", p_x_axis);
		}

		bool ExecuteDatumPlane(Feature& p_feature)
		{
			// Read off the row once: this runs on every recompute of the chain. The placement
			// (origin/normal/xAxis) and, in the automatic mode, the size are also what this
			// function *writes* back into the row at the end.
			const DatumPlaneMapMode mapMode = DatumPlaneMapModeOf(p_feature);
			const bool automaticSize = DatumPlaneAutomaticSize(p_feature);
			const Maths::FVector3 offset = DatumPlaneOffset(p_feature);
			const float rotation = DatumPlaneRotation(p_feature);
			float length = DatumPlaneLength(p_feature);
			float width = DatumPlaneWidth(p_feature);
			try {
				// The attachment first: it is what decides where the plane lies. A reference
				// that cannot be resolved any more (the face was deleted, a shape changed
				// under it) leaves the plane where it was, which is better than snapping it
				// back to the world origin.
				Maths::FVector3 planeOrigin = DatumPlaneOrigin(p_feature);
				Maths::FVector3 planeNormal = DatumPlaneNormal(p_feature);
				Maths::FVector3 planeXAxis = DatumPlaneXAxis(p_feature);
				Maths::FVector3 attachedOrigin;
				Maths::FVector3 attachedNormal;
				Maths::FVector3 attachedXAxis;
				if (ResolveAttachment(
					p_feature, attachedOrigin, attachedNormal, attachedXAxis)) {
					planeOrigin = attachedOrigin;
					planeNormal = attachedNormal;
					planeXAxis = attachedXAxis;
				}
				else if (DatumPlaneRequiredReferenceCount(mapMode) > 0) {
					CORE_WARN(
						"{0}: the attachment '{1}' cannot be resolved; the plane keeps the "
						"placement it had",
						p_feature.GetName(),
						DatumPlaneMapModeName(mapMode));
				}

				// The frame the offset and the rotation are applied in: the normal is what
				// the mode fixed, so the axes are rebuilt from it to keep them perpendicular
				// even when the attachment was only roughly orthogonal.
				Maths::FVector3 normalAxis = Maths::FVector3::Normalize(planeNormal);
				Maths::FVector3 xAxisInPlane = planeXAxis
					- normalAxis * Maths::FVector3::Dot(planeXAxis, normalAxis);
				if (Maths::FVector3::Length(xAxisInPlane) < 1.0e-4f) {
					xAxisInPlane = stableXAxis(normalAxis);
				}
				xAxisInPlane = Maths::FVector3::Normalize(xAxisInPlane);
				Maths::FVector3 yAxisInPlane = Maths::FVector3::Normalize(
					Maths::FVector3::Cross(normalAxis, xAxisInPlane));

				const double turn = static_cast<double>(rotation) * M_PI / 180.0;
				const float cosTurn = static_cast<float>(std::cos(turn));
				const float sinTurn = static_cast<float>(std::sin(turn));
				const Maths::FVector3 turnedX
					= xAxisInPlane * cosTurn + yAxisInPlane * sinTurn;
				const Maths::FVector3 turnedY
					= yAxisInPlane * cosTurn - xAxisInPlane * sinTurn;

				const Maths::FVector3 centre = planeOrigin
					+ turnedX * offset.x + turnedY * offset.y + normalAxis * offset.z;

				// The size: automatic follows the shape below, so the plane is visible
				// without the user typing a size, and manual is what the panel offers when
				// they want a particular one.
				if (automaticSize) {
					double extent = 0.0;
					if (p_feature.getBaseFeature() != nullptr) {
						const Part::TopoShape baseShape = p_feature.getBaseTopoShape();
						if (!baseShape.isNull()) {
							extent
								= baseShape.getBoundBoxOptimal().CalcDiagonalLength() * 0.6;
						}
					}
					if (extent < 1.0) {
						extent = 40.0;
					}
					length = static_cast<float>(extent);
					width = static_cast<float>(extent);
					// Written back where the members used to be assigned: a document read
					// later has to carry the size the plane was last drawn with.
					SetDatumPlaneLength(p_feature, length);
					SetDatumPlaneWidth(p_feature, width);
				}
				const double halfWidth = std::max(static_cast<double>(width) * 0.5, 0.01);
				const double halfLength = std::max(static_cast<double>(length) * 0.5, 0.01);

				// The frame is built first and the plane taken from it: gp_Pln has no
				// "point, normal, x axis" constructor, gp_Ax3 has.
				const gp_Ax3 frame(
					gp_Pnt(centre.x, centre.y, centre.z),
					gp_Dir(normalAxis.x, normalAxis.y, normalAxis.z),
					gp_Dir(turnedX.x, turnedX.y, turnedX.z));
				const gp_Pln plane(frame);
				BRepBuilderAPI_MakeFace faceMaker(
					plane, -halfWidth, halfWidth, -halfLength, halfLength);
				if (!faceMaker.IsDone()) {
					CORE_ERROR(
						"{0}: the plane could not be built", p_feature.GetName());
					return false;
				}

				const TopoDS_Shape face = faceMaker.Face();
				// A datum has nothing below it to be named after, so - like the datum line -
				// it hands on a bare shape and skips setResultShape(), which would warn about
				// the missing element map on every recompute.
				FeatureShape(p_feature).setShape(face);
				p_feature.getPreviewShape().setShape(face);

				// The placement this pass produced: kept in the row so the panel shows it and
				// so the plane can fall back on it when its references go stale.
				SetDatumPlaneOrigin(p_feature, planeOrigin);
				SetDatumPlaneNormal(p_feature, normalAxis);
				SetDatumPlaneXAxis(p_feature, turnedX);
				return true;
			}
			catch (const Standard_Failure& e) {
				CORE_ERROR("DatumPlane execute failed: {}", e.GetMessageString());
				return false;
			}
		}
	}
}
