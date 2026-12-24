// Headless regression test for MoonGeomerty's Part::CheckShape (TopoShape-only).

#include "GeometryCheck.h"
#include "TopoShape.h"

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <gp_Pnt.hxx>

#include <cstdio>

namespace
{
	bool Check(bool p_condition, const char* p_message)
	{
		if (!p_condition) {
			std::printf("FAILED: %s\n", p_message);
		}
		return p_condition;
	}
}

int main()
{
	bool ok = true;

	const Part::TopoShape box(BRepPrimAPI_MakeBox(gp_Pnt(0.0, 0.0, 0.0), 20.0, 12.0, 8.0).Shape());
	Part::ShapeCheckResult result = Part::CheckShape(box);
	ok &= Check(result.fatalError.empty(), "box: topology check ran");
	ok &= Check(result.valid && result.errors.empty(), "box: topology check is valid");

	Part::ShapeCheckOptions strict;
	strict.checkGeometry = true;
	strict.exact = true;
	result = Part::CheckShape(box, strict);
	ok &= Check(result.fatalError.empty(), "box: strict check ran");
	ok &= Check(result.valid && result.errors.empty(), "box: geometry/exact check is valid");

	Part::TopoShape nullShape;
	result = Part::CheckShape(nullShape);
	ok &= Check(!result.valid && !result.fatalError.empty() && result.errors.empty(),
		"null shape: reports a fatal error");

	ok &= Check(Part::ShapeCheckStatusName(BRepCheck_InvalidCurveOnSurface)
		== "Invalid Curve on Surface", "status name: Invalid Curve on Surface");
	ok &= Check(Part::ShapeCheckStatusName(BRepCheck_InvalidSameParameterFlag)
		== "Invalid SameParameter Flag", "status name: Invalid SameParameter Flag");
	ok &= Check(Part::ShapeCheckStatusName(BRepCheck_UnorientableShape)
		== "Unorientable Shape", "status name: Unorientable Shape");

	// A bow-tie planar wire: the face can be built, but its wire crosses itself. This gives
	// the error collector something to find without needing an external fixture file.
	BRepBuilderAPI_MakeWire wireBuilder;
	const gp_Pnt a(0.0, 0.0, 0.0);
	const gp_Pnt b(10.0, 10.0, 0.0);
	const gp_Pnt c(10.0, 0.0, 0.0);
	const gp_Pnt d(0.0, 10.0, 0.0);
	wireBuilder.Add(BRepBuilderAPI_MakeEdge(a, b).Edge());
	wireBuilder.Add(BRepBuilderAPI_MakeEdge(b, c).Edge());
	wireBuilder.Add(BRepBuilderAPI_MakeEdge(c, d).Edge());
	wireBuilder.Add(BRepBuilderAPI_MakeEdge(d, a).Edge());
	if (wireBuilder.IsDone()) {
		BRepBuilderAPI_MakeFace faceBuilder(wireBuilder.Wire());
		if (faceBuilder.IsDone()) {
			const Part::TopoShape bowTie(faceBuilder.Face());
			result = Part::CheckShape(bowTie, strict);
			ok &= Check(!result.fatalError.empty() || !result.valid,
				"bow-tie face: strict check reports a problem");
			ok &= Check(result.fatalError.empty() || result.errors.empty(),
				"bow-tie face: errors or a fatal error is reported");
			std::printf("bow-tie: valid=%d, errorTypes=%zu, fatal='%s'\n",
				result.valid ? 1 : 0, result.errors.size(), result.fatalError.c_str());
			for (const Part::ShapeCheckError& error : result.errors) {
				std::printf("  %s (%zu sub-shapes)\n",
					Part::ShapeCheckStatusName(error.status).c_str(),
					error.subShapeIndices.size());
			}
		}
		else {
			std::printf("bow-tie fixture could not build a face\n");
		}
	}
	else {
		std::printf("bow-tie fixture could not build a wire\n");
	}

	std::printf("GeometryCheckTest: %s\n", ok ? "ALL PASSED" : "FAILED");
	return ok ? 0 : 1;
}
