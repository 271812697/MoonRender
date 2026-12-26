#pragma once

#include "TopoShape.h"

#include <TopAbs_ShapeEnum.hxx>
#include <TopAbs_Orientation.hxx>

#include <string>
#include <vector>

namespace Part
{
	enum class ShapeStructureNodeKind
	{
		TopoDS,
		BRepTEdge,
		BRepTVertex,
		BRepTFace,
		CurveRepresentation,
		PointRepresentation,
		GeomSurface
	};

	/** One adjacent containment relation in a shape's B-Rep hierarchy. Indices are 1-based
	 * in the per-type TopExp::MapShapes(shape, type) enumeration. */
	struct ShapeStructureLink
	{
		TopAbs_ShapeEnum parentType = TopAbs_SHAPE;
		int parentIndex = 0;
		TopAbs_ShapeEnum childType = TopAbs_SHAPE;
		int childIndex = 0;
	};

	/** One occurrence in the TopoDS_Iterator tree. shared sub-shapes (e.g. an edge used
	 * by two faces) appear under each parent occurrence; index is the 1-based unique
	 * per-type TopExp::MapShapes index of that sub-shape. */
	struct ShapeStructureNode
	{
		ShapeStructureNodeKind kind = ShapeStructureNodeKind::TopoDS;
		TopAbs_ShapeEnum type = TopAbs_SHAPE;
		/** Orientation of a TopoDS occurrence; TopAbs_FORWARD for non-TopoDS nodes. */
		TopAbs_Orientation orientation = TopAbs_FORWARD;
		/** BRep_Tool::IsClosed(shape) for TopoDS occurrences. */
		bool closed = false;
		/** Edge-only flags from BRep_TEdge (false for non-edge nodes). */
		bool degenerated = false;
		bool sameRange = false;
		bool sameParameter = false;
		/** TopoDS: 1-based unique per-type TopExp::MapShapes index.
		 * representation: 1-based position in the TEdge/TVertex representation list. */
		int index = 0;
		/** Concrete OCC class name for BRep representation / surface nodes (for
		 * example "BRep_CurveOnSurface", "BRep_PointOnSurface", "Geom_Plane"). */
		std::string typeName;
		std::vector<int> children; // indices into ShapeStructure::nodes
	};

	/** Read-only topology data for a 2D structure viewer: unique sub-shape counts and
	 * Solid -> Shell -> Face -> Wire -> Edge -> Vertex containment links. It does not
	 * compute coordinates or meshes; use TopoShapeView for those. */
	struct ShapeStructure
	{
		bool isNull = true;
		TopAbs_ShapeEnum rootType = TopAbs_SHAPE;
		int solidCount = 0;
		int shellCount = 0;
		int faceCount = 0;
		int wireCount = 0;
		int edgeCount = 0;
		int vertexCount = 0;
		std::vector<ShapeStructureLink> links;
		std::vector<ShapeStructureNode> nodes;
		int rootNode = -1;
	};

	ShapeStructure BuildShapeStructure(const TopoShape& p_shape);
}
