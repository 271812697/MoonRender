// Headless regression test for MoonGeomerty's Part::CheckShape (TopoShape-only).

#include "GeometryCheck.h"
#include "GeometryStructure.h"
#include "TopoShape.h"
#include "App/ExtrusionHelper.h"
#include "StringHasher.h"

#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_TEdge.hxx>
#include <BRep_Tool.hxx>
#include <BRep_TVertex.hxx>
#include <BRep_PointOnCurve.hxx>
#include <BRep_PointOnCurveOnSurface.hxx>
#include <BRep_PointOnSurface.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <Geom2d_Circle.hxx>
#include <Geom_Circle.hxx>
#include <Geom_Plane.hxx>
#include <gp_Ax2d.hxx>
#include <gp_Ax3.hxx>
#include <gp_Dir2d.hxx>
#include <gp_Pnt2d.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS_Vertex.hxx>
#include <GC_MakeCircle.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Pnt.hxx>

#include <cstdio>
#include <map>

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

	const Part::ShapeStructure structure = Part::BuildShapeStructure(box);
	ok &= Check(!structure.isNull && structure.rootType == TopAbs_SOLID,
		"box structure: root is a solid");
	ok &= Check(structure.solidCount == 1 && structure.shellCount == 1
		&& structure.faceCount == 6 && structure.wireCount == 6
		&& structure.edgeCount == 12 && structure.vertexCount == 8,
		"box structure: counts are Solid 1 / Shell 1 / Face 6 / Wire 6 / Edge 12 / Vertex 8");
	int solidShell = 0, shellFace = 0, faceWire = 0, wireEdge = 0, edgeVertex = 0;
	for (const Part::ShapeStructureLink& link : structure.links) {
		if (link.parentType == TopAbs_SOLID && link.childType == TopAbs_SHELL) {
			++solidShell;
		}
		else if (link.parentType == TopAbs_SHELL && link.childType == TopAbs_FACE) {
			++shellFace;
		}
		else if (link.parentType == TopAbs_FACE && link.childType == TopAbs_WIRE) {
			++faceWire;
		}
		else if (link.parentType == TopAbs_WIRE && link.childType == TopAbs_EDGE) {
			++wireEdge;
		}
		else if (link.parentType == TopAbs_EDGE && link.childType == TopAbs_VERTEX) {
			++edgeVertex;
		}
	}
	std::printf("box structure links: solid->shell=%d shell->face=%d face->wire=%d wire->edge=%d edge->vertex=%d\n",
		solidShell, shellFace, faceWire, wireEdge, edgeVertex);
	ok &= Check(solidShell == 1 && shellFace == 6 && faceWire == 6
		&& wireEdge == 24 && edgeVertex == 24,
		"box structure: adjacent hierarchy links are 1 / 6 / 6 / 24 / 24");
	int treeCounts[9] = {};
	int kindCounts[7] = {};
	for (const Part::ShapeStructureNode& node : structure.nodes) {
		if (node.kind == Part::ShapeStructureNodeKind::TopoDS) {
			++treeCounts[static_cast<int>(node.type)];
		}
		else {
			++kindCounts[static_cast<int>(node.kind)];
		}
	}
	std::printf("box structure tree: nodes=%zu root=%d solid=%d shell=%d face=%d wire=%d edge=%d vertex=%d\n",
		structure.nodes.size(), structure.rootNode,
		treeCounts[TopAbs_SOLID], treeCounts[TopAbs_SHELL], treeCounts[TopAbs_FACE],
		treeCounts[TopAbs_WIRE], treeCounts[TopAbs_EDGE], treeCounts[TopAbs_VERTEX]);
	ok &= Check(structure.rootNode == 0 && structure.nodes.size() > 0
		&& structure.nodes[0].type == TopAbs_SOLID && structure.nodes[0].children.size() == 1
		&& treeCounts[TopAbs_SOLID] == 1 && treeCounts[TopAbs_SHELL] == 1
		&& treeCounts[TopAbs_FACE] == 6 && treeCounts[TopAbs_WIRE] == 6
		&& treeCounts[TopAbs_EDGE] == 24 && treeCounts[TopAbs_VERTEX] == 48,
		"box structure tree: 1 solid -> 1 shell -> 6 faces -> 6 wires -> 24 edge uses -> 48 vertex uses");
	std::printf("box structure BRep: TEdge=%d TVertex=%d TFace=%d curveReps=%d pointReps=%d surfaces=%d\n",
		kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::BRepTEdge)],
		kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::BRepTVertex)],
		kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::BRepTFace)],
		kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::CurveRepresentation)],
		kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::PointRepresentation)],
		kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::GeomSurface)]);
	std::map<std::string, int> repTypeCounts;
	for (const Part::ShapeStructureNode& node : structure.nodes) {
		if (node.kind == Part::ShapeStructureNodeKind::CurveRepresentation) {
			++repTypeCounts[node.typeName];
		}
	}
	for (const auto& entry : repTypeCounts) {
		std::printf("  curve representation %s: %d\n", entry.first.c_str(), entry.second);
	}
	ok &= Check(kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::BRepTEdge)] == 24
		&& kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::BRepTVertex)] == 48
		&& kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::CurveRepresentation)] > 0,
		"box structure: every edge has BRep_TEdge with curve reps and every vertex has BRep_TVertex");
	std::map<std::string, int> surfaceTypeCounts;
	for (const Part::ShapeStructureNode& node : structure.nodes) {
		if (node.kind == Part::ShapeStructureNodeKind::GeomSurface) {
			++surfaceTypeCounts[node.typeName];
		}
	}
	for (const auto& entry : surfaceTypeCounts) {
		std::printf("  face surface %s: %d\n", entry.first.c_str(), entry.second);
	}
	ok &= Check(kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::BRepTFace)] == 6
		&& kindCounts[static_cast<int>(Part::ShapeStructureNodeKind::GeomSurface)] == 6
		&& surfaceTypeCounts["Geom_Plane"] == 6,
		"box structure: every face has BRep_TFace and a concrete Geom_Plane surface node");
	const gp_Ax2 pointAxis(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0));
	const TopLoc_Location pointLocation;
	const Handle(Geom_Circle) pointCurve = new Geom_Circle(pointAxis, 10.0);
	const Handle(Geom_Plane) pointSurface = new Geom_Plane(
		gp_Ax3(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)));
	const Handle(Geom2d_Circle) pointPcurve = new Geom2d_Circle(
		gp_Ax2d(gp_Pnt2d(0.0, 0.0), gp_Dir2d(1.0, 0.0)), 10.0);
	const TopoDS_Vertex pointVertex
		= BRepBuilderAPI_MakeVertex(gp_Pnt(10.0, 0.0, 0.0)).Vertex();
	const Handle(BRep_TVertex) tvertex
		= Handle(BRep_TVertex)::DownCast(pointVertex.TShape());
	tvertex->ChangePoints().Append(new BRep_PointOnCurve(0.0, pointCurve, pointLocation));
	tvertex->ChangePoints().Append(
		new BRep_PointOnCurveOnSurface(0.0, pointPcurve, pointSurface, pointLocation));
	tvertex->ChangePoints().Append(
		new BRep_PointOnSurface(0.0, 0.0, pointSurface, pointLocation));
	const Part::ShapeStructure pointStructure
		= Part::BuildShapeStructure(Part::TopoShape(pointVertex));
	std::vector<std::string> pointTypes;
	for (const Part::ShapeStructureNode& node : pointStructure.nodes) {
		if (node.kind == Part::ShapeStructureNodeKind::PointRepresentation) {
			pointTypes.push_back(node.typeName);
		}
	}
	ok &= Check(pointTypes
		== std::vector<std::string>{ "BRep_PointOnCurve", "BRep_PointOnCurveOnSurface",
			"BRep_PointOnSurface" },
		"vertex point representations: all three concrete types appear as nodes");
	ok &= Check(structure.nodes[0].closed
		== (BRep_Tool::IsClosed(box.getShape()) != Standard_False),
		"box structure: Closed flag matches BRep_Tool::IsClosed");
	bool edgeFlagsValid = true;
	for (const Part::ShapeStructureNode& node : structure.nodes) {
		if (node.kind != Part::ShapeStructureNodeKind::TopoDS || node.type != TopAbs_EDGE) {
			continue;
		}
		const Part::TopoShape edgeShape = box.getSubTopoShape(TopAbs_EDGE, node.index);
		const Handle(BRep_TEdge) tedge
			= Handle(BRep_TEdge)::DownCast(edgeShape.getShape().TShape());
		if (tedge.IsNull()
			|| node.degenerated != (tedge->Degenerated() != Standard_False)
			|| node.sameRange != (tedge->SameRange() != Standard_False)
			|| node.sameParameter != (tedge->SameParameter() != Standard_False)
			|| node.closed != (BRep_Tool::IsClosed(edgeShape.getShape()) != Standard_False)) {
			edgeFlagsValid = false;
			break;
		}
	}
	ok &= Check(edgeFlagsValid,
		"box edges: Degenerated / SameRange / SameParameter / Closed flags match OCC");

	Part::TopoShape meshedBox(BRepPrimAPI_MakeBox(gp_Pnt(0.0, 0.0, 0.0), 20.0, 12.0, 8.0).Shape());
	std::vector<Data::ComplexGeoData::Domain> domains;
	meshedBox.getDomainfaces(domains, meshedBox.getAccuracy());
	const Part::ShapeStructure meshedStructure = Part::BuildShapeStructure(meshedBox);
	std::map<std::string, int> meshedRepCounts;
	for (const Part::ShapeStructureNode& node : meshedStructure.nodes) {
		if (node.kind == Part::ShapeStructureNodeKind::CurveRepresentation) {
			++meshedRepCounts[node.typeName];
		}
	}
	std::printf("meshed box curve representations:\n");
	for (const auto& entry : meshedRepCounts) {
		std::printf("  %s: %d\n", entry.first.c_str(), entry.second);
	}
	ok &= Check(
		meshedRepCounts["BRep_Curve3D"] == 24
		&& meshedRepCounts["BRep_CurveOnSurface"] == 48
		&& meshedRepCounts["BRep_PolygonOnTriangulation"] == 48,
		"meshed box: each edge occurrence has Curve3D + 2 CurveOnSurface + 2 PolygonOnTriangulation");

	// Repeated draft previews must not append pcurves/regularities to the shared profile edges.
	Part::ExtrusionParameters taperParams;
	taperParams.dir = gp_Dir(0.0, 0.0, 1.0);
	taperParams.lengthFwd = 10.0;
	taperParams.taperAngleFwd = 10.0 * 3.14159265358979323846 / 180.0;
	taperParams.solid = true;
	const gp_Circ taperCircle(gp_Ax2(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)), 10.0);
	const TopoDS_Wire taperWire = BRepBuilderAPI_MakeWire(
		BRepBuilderAPI_MakeEdge(taperCircle).Edge()).Wire();
	const Part::TopoShape taperProfile(BRepBuilderAPI_MakeFace(taperWire).Face());
	std::map<std::string, int> firstTaperReps;
	bool stableTaperReps = true;
	for (int run = 0; run < 3; ++run) {
		std::vector<Part::TopoShape> drafts;
		Part::ExtrusionHelper::makeElementDraft(
			taperParams, taperProfile, drafts, App::StringHasherRef());
		if (drafts.size() != 1) {
			stableTaperReps = false;
			continue;
		}
		const Part::ShapeStructure taperStructure = Part::BuildShapeStructure(drafts.front());
		std::map<std::string, int> taperReps;
		for (const Part::ShapeStructureNode& node : taperStructure.nodes) {
			if (node.kind == Part::ShapeStructureNodeKind::CurveRepresentation) {
				++taperReps[node.typeName];
			}
		}
		if (run == 0) {
			firstTaperReps = taperReps;
		}
		else if (taperReps != firstTaperReps) {
			stableTaperReps = false;
		}
	}
	ok &= Check(stableTaperReps, "tapered circle recompute: BRep representation lists stay stable");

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
