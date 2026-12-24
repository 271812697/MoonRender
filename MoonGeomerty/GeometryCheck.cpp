// SPDX-License-Identifier: LGPL-2.1-or-later

#include "GeometryCheck.h"

#include "TopoShape.h"

#include <BRepCheck_Analyzer.hxx>
#include <BRepCheck_ListIteratorOfListOfStatus.hxx>
#include <BRepCheck_Result.hxx>
#include <Standard_Failure.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_DataMapIteratorOfDataMapOfIntegerListOfShape.hxx>
#include <TopTools_DataMapOfIntegerListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopTools_MapOfShape.hxx>
#include <TopoDS_Iterator.hxx>

#include <algorithm>

namespace Part
{
	namespace
	{
		// The error collection below follows SALOME's common_geometry_lib
		// (src/GeomAnaTool/GeomAnaTool_Tools.cxx, LGPL-2.1-or-later): walk the shape,
		// collect BRepCheck statuses per sub-shape, then group them by status and map the
		// incriminated shapes to their 1-based TopExp::MapShapes indices.
		void FillErrorsSub(
			const BRepCheck_Analyzer& p_analyzer,
			const TopoDS_Shape& p_shape,
			TopAbs_ShapeEnum p_subType,
			TopTools_DataMapOfIntegerListOfShape& p_mapErrors)
		{
			TopExp_Explorer explorer(p_shape, p_subType);
			TopTools_MapOfShape seen;
			for (; explorer.More(); explorer.Next()) {
				const TopoDS_Shape& subShape = explorer.Current();
				if (!seen.Add(subShape)) {
					continue;
				}
				const Handle(BRepCheck_Result) result = p_analyzer.Result(subShape);
				if (result.IsNull()) {
					continue;
				}
				for (result->InitContextIterator();
					result->MoreShapeInContext();
					result->NextShapeInContext()) {
					if (!result->ContextualShape().IsSame(p_shape)) {
						continue;
					}
					BRepCheck_ListIteratorOfListOfStatus it(result->StatusOnShape());
					while (it.More()) {
						const BRepCheck_Status status = it.Value();
						if (status != BRepCheck_NoError) {
							const int key = static_cast<int>(status);
							if (!p_mapErrors.IsBound(key)) {
								p_mapErrors.Bind(key, TopTools_ListOfShape());
							}
							TopTools_ListOfShape& shapes = p_mapErrors.ChangeFind(key);
							shapes.Append(subShape);
							shapes.Append(p_shape);
						}
						it.Next();
					}
					break;
				}
			}
		}

		void CollectErrors(
			const BRepCheck_Analyzer& p_analyzer,
			const TopoDS_Shape& p_shape,
			TopTools_DataMapOfIntegerListOfShape& p_mapErrors,
			TopTools_MapOfShape& p_seen)
		{
			if (!p_seen.Add(p_shape)) {
				return;
			}
			for (TopoDS_Iterator it(p_shape); it.More(); it.Next()) {
				CollectErrors(p_analyzer, it.Value(), p_mapErrors, p_seen);
			}
			const Handle(BRepCheck_Result) result = p_analyzer.Result(p_shape);
			if (!result.IsNull()) {
				BRepCheck_ListIteratorOfListOfStatus it(result->Status());
				while (it.More()) {
					const BRepCheck_Status status = it.Value();
					if (status != BRepCheck_NoError) {
						const int key = static_cast<int>(status);
						if (!p_mapErrors.IsBound(key)) {
							p_mapErrors.Bind(key, TopTools_ListOfShape());
						}
						p_mapErrors.ChangeFind(key).Append(p_shape);
					}
					it.Next();
				}
			}
			switch (p_shape.ShapeType()) {
			case TopAbs_EDGE:
				FillErrorsSub(p_analyzer, p_shape, TopAbs_VERTEX, p_mapErrors);
				break;
			case TopAbs_FACE:
				FillErrorsSub(p_analyzer, p_shape, TopAbs_WIRE, p_mapErrors);
				FillErrorsSub(p_analyzer, p_shape, TopAbs_EDGE, p_mapErrors);
				FillErrorsSub(p_analyzer, p_shape, TopAbs_VERTEX, p_mapErrors);
				break;
			case TopAbs_SOLID:
				FillErrorsSub(p_analyzer, p_shape, TopAbs_SHELL, p_mapErrors);
				break;
			default:
				break;
			}
		}
	}

	ShapeCheckResult CheckShape(const TopoShape& p_shape, const ShapeCheckOptions& p_options)
	{
		ShapeCheckResult result;
		if (p_shape.isNull()) {
			result.fatalError = "The object has a null shape.";
			return result;
		}
		const TopoDS_Shape& shape = p_shape.getShape();
		if (shape.IsNull()) {
			result.fatalError = "The object has a null shape.";
			return result;
		}

		// Exact checking only makes sense with geometry checks enabled; this is the same
		// rule SALOME applies in GEOMImpl_IMeasureOperations::CheckShape.
		const bool checkGeometry = p_options.checkGeometry || p_options.exact;
		try {
			BRepCheck_Analyzer analyzer(shape, checkGeometry, Standard_False, p_options.exact);
			if (analyzer.IsValid()) {
				result.valid = true;
				return result;
			}

			TopTools_DataMapOfIntegerListOfShape mapErrors;
			TopTools_MapOfShape seen;
			CollectErrors(analyzer, shape, mapErrors, seen);

			TopTools_IndexedMapOfShape indices;
			TopExp::MapShapes(shape, indices);
			for (TopTools_DataMapIteratorOfDataMapOfIntegerListOfShape it(mapErrors);
				it.More();
				it.Next()) {
				ShapeCheckError error;
				error.status = static_cast<BRepCheck_Status>(it.Key());
				TopTools_MapOfShape unique;
				for (TopTools_ListIteratorOfListOfShape shapes(it.Value());
					shapes.More();
					shapes.Next()) {
					const TopoDS_Shape& subShape = shapes.Value();
					if (unique.Add(subShape)) {
						const int index = indices.FindIndex(subShape);
						if (index > 0) {
							error.subShapeIndices.push_back(index);
						}
					}
				}
				if (!error.subShapeIndices.empty()) {
					std::sort(error.subShapeIndices.begin(), error.subShapeIndices.end());
					result.errors.push_back(std::move(error));
				}
			}
			std::sort(result.errors.begin(), result.errors.end(),
				[](const ShapeCheckError& a, const ShapeCheckError& b) {
					return static_cast<int>(a.status) < static_cast<int>(b.status);
				});
			result.valid = false;
			if (result.errors.empty()) {
				result.fatalError = "BRepCheck_Analyzer reported an invalid shape without error details.";
			}
		}
		catch (const Standard_Failure& failure) {
			result.valid = false;
			result.errors.clear();
			result.fatalError = failure.GetMessageString() != nullptr
				? failure.GetMessageString()
				: "OCC shape check failed.";
		}
		return result;
	}

	std::string ShapeCheckStatusName(BRepCheck_Status p_status)
	{
		switch (p_status) {
		case BRepCheck_NoError: return "No Error";
		case BRepCheck_InvalidPointOnCurve: return "Invalid Point on Curve";
		case BRepCheck_InvalidPointOnCurveOnSurface: return "Invalid Point on CurveOnSurface";
		case BRepCheck_InvalidPointOnSurface: return "Invalid Point on Surface";
		case BRepCheck_No3DCurve: return "No 3D Curve";
		case BRepCheck_Multiple3DCurve: return "Multiple 3D Curve";
		case BRepCheck_Invalid3DCurve: return "Invalid 3D Curve";
		case BRepCheck_NoCurveOnSurface: return "No Curve on Surface";
		case BRepCheck_InvalidCurveOnSurface: return "Invalid Curve on Surface";
		case BRepCheck_InvalidCurveOnClosedSurface: return "Invalid Curve on closed Surface";
		case BRepCheck_InvalidSameRangeFlag: return "Invalid SameRange Flag";
		case BRepCheck_InvalidSameParameterFlag: return "Invalid SameParameter Flag";
		case BRepCheck_InvalidDegeneratedFlag: return "Invalid Degenerated Flag";
		case BRepCheck_FreeEdge: return "Free Edge";
		case BRepCheck_InvalidMultiConnexity: return "Invalid MultiConnexity";
		case BRepCheck_InvalidRange: return "Invalid Range";
		case BRepCheck_EmptyWire: return "Empty Wire";
		case BRepCheck_RedundantEdge: return "Redundant Edge";
		case BRepCheck_SelfIntersectingWire: return "Self Intersecting Wire";
		case BRepCheck_NoSurface: return "No Surface";
		case BRepCheck_InvalidWire: return "Invalid Wire";
		case BRepCheck_RedundantWire: return "Redundant Wire";
		case BRepCheck_IntersectingWires: return "Intersecting Wires";
		case BRepCheck_InvalidImbricationOfWires: return "Invalid Imbrication of Wires";
		case BRepCheck_EmptyShell: return "Empty Shell";
		case BRepCheck_RedundantFace: return "Redundant Face";
		case BRepCheck_InvalidImbricationOfShells: return "Invalid Imbrication of Shells";
		case BRepCheck_UnorientableShape: return "Unorientable Shape";
		case BRepCheck_NotClosed: return "Not Closed";
		case BRepCheck_NotConnected: return "Not Connected";
		case BRepCheck_SubshapeNotInShape: return "Sub-shape not in Shape";
		case BRepCheck_BadOrientation: return "Bad Orientation";
		case BRepCheck_BadOrientationOfSubshape: return "Bad Orientation of Sub-shape";
		case BRepCheck_InvalidPolygonOnTriangulation: return "Invalid Polygon on Triangulation";
		case BRepCheck_InvalidToleranceValue: return "Invalid Tolerance Value";
		case BRepCheck_EnclosedRegion: return "Enclosed Region";
		case BRepCheck_CheckFail: return "Check Shape Failure";
		default: return "Unknown Shape Error";
		}
	}
}
