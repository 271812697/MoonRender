#include "GeometryStructure.h"

#include <BRep_CurveRepresentation.hxx>
#include <BRep_ListOfCurveRepresentation.hxx>
#include <BRep_ListOfPointRepresentation.hxx>
#include <BRep_PointRepresentation.hxx>
#include <BRep_TEdge.hxx>
#include <BRep_TFace.hxx>
#include <BRep_Tool.hxx>
#include <BRep_TVertex.hxx>
#include <Geom_Surface.hxx>
#include <Standard_Type.hxx>
#include <TopExp.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>

#include <functional>
#include <map>
#include <unordered_set>
#include <utility>

namespace Part
{
	namespace
	{
		int CountType(const TopoDS_Shape& p_shape, TopAbs_ShapeEnum p_type)
		{
			TopTools_IndexedMapOfShape shapes;
			TopExp::MapShapes(p_shape, p_type, shapes);
			return shapes.Extent();
		}

		void AddLinks(
			const TopoDS_Shape& p_shape,
			TopAbs_ShapeEnum p_parentType,
			TopAbs_ShapeEnum p_childType,
			std::vector<ShapeStructureLink>& p_links)
		{
			TopTools_IndexedMapOfShape parents;
			TopTools_IndexedMapOfShape children;
			TopExp::MapShapes(p_shape, p_parentType, parents);
			TopExp::MapShapes(p_shape, p_childType, children);

			TopTools_IndexedDataMapOfShapeListOfShape childToParents;
			TopExp::MapShapesAndAncestors(p_shape, p_childType, p_parentType, childToParents);
			for (int childIndex = 1; childIndex <= children.Extent(); ++childIndex) {
				const TopoDS_Shape& child = children(childIndex);
				if (!childToParents.Contains(child)) {
					continue;
				}
				const TopTools_ListOfShape& parentList = childToParents.FindFromKey(child);
				std::unordered_set<int> seenParents;
				for (TopTools_ListIteratorOfListOfShape it(parentList); it.More(); it.Next()) {
					const int parentIndex = parents.FindIndex(it.Value());
					if (parentIndex > 0 && seenParents.insert(parentIndex).second) {
						p_links.push_back(ShapeStructureLink{
							p_parentType, parentIndex, p_childType, childIndex });
					}
				}
			}
		}
	}

	ShapeStructure BuildShapeStructure(const TopoShape& p_shape)
	{
		ShapeStructure structure;
		structure.isNull = p_shape.isNull();
		if (structure.isNull) {
			return structure;
		}
		const TopoDS_Shape& shape = p_shape.getShape();
		if (shape.IsNull()) {
			return structure;
		}
		structure.isNull = false;
		structure.rootType = shape.ShapeType();
		structure.solidCount = CountType(shape, TopAbs_SOLID);
		structure.shellCount = CountType(shape, TopAbs_SHELL);
		structure.faceCount = CountType(shape, TopAbs_FACE);
		structure.wireCount = CountType(shape, TopAbs_WIRE);
		structure.edgeCount = CountType(shape, TopAbs_EDGE);
		structure.vertexCount = CountType(shape, TopAbs_VERTEX);
		AddLinks(shape, TopAbs_SOLID, TopAbs_SHELL, structure.links);
		AddLinks(shape, TopAbs_SHELL, TopAbs_FACE, structure.links);
		AddLinks(shape, TopAbs_FACE, TopAbs_WIRE, structure.links);
		AddLinks(shape, TopAbs_WIRE, TopAbs_EDGE, structure.links);
		AddLinks(shape, TopAbs_EDGE, TopAbs_VERTEX, structure.links);

		// The occurrence tree: TopoDS_Iterator gives the direct children (Solid -> Shell ->
		// Face -> Wire -> Edge -> Vertex); a shared edge/vertex is intentionally repeated
		// under each parent occurrence. labels use the unique per-type MapShapes index.
		std::map<TopAbs_ShapeEnum, TopTools_IndexedMapOfShape> indices;
		const TopAbs_ShapeEnum types[] = {
			TopAbs_COMPOUND, TopAbs_COMPSOLID, TopAbs_SOLID, TopAbs_SHELL,
			TopAbs_FACE, TopAbs_WIRE, TopAbs_EDGE, TopAbs_VERTEX
		};
		for (const TopAbs_ShapeEnum type : types) {
			TopExp::MapShapes(shape, type, indices[type]);
		}
		const std::function<int(const TopoDS_Shape&)> addNode =
			[&structure, &indices, &addNode](const TopoDS_Shape& p_subShape) -> int
		{
			const TopAbs_ShapeEnum type = p_subShape.ShapeType();
			const auto found = indices.find(type);
			const int index = found != indices.end() ? found->second.FindIndex(p_subShape) : 0;
			const int node = static_cast<int>(structure.nodes.size());
			ShapeStructureNode shapeNode;
			shapeNode.kind = ShapeStructureNodeKind::TopoDS;
			shapeNode.type = type;
			shapeNode.index = index;
			shapeNode.orientation = p_subShape.Orientation();
			shapeNode.closed = BRep_Tool::IsClosed(p_subShape) != Standard_False;
			structure.nodes.push_back(std::move(shapeNode));
			for (TopoDS_Iterator it(p_subShape); it.More(); it.Next()) {
				const int child = addNode(it.Value());
				structure.nodes[static_cast<std::size_t>(node)].children.push_back(child);
			}
			if (type == TopAbs_EDGE) {
				const Handle(BRep_TEdge) tedge
					= Handle(BRep_TEdge)::DownCast(p_subShape.TShape());
				if (!tedge.IsNull()) {
					structure.nodes[static_cast<std::size_t>(node)].degenerated
						= tedge->Degenerated() != Standard_False;
					structure.nodes[static_cast<std::size_t>(node)].sameRange
						= tedge->SameRange() != Standard_False;
					structure.nodes[static_cast<std::size_t>(node)].sameParameter
						= tedge->SameParameter() != Standard_False;
					const int tedgeNode = static_cast<int>(structure.nodes.size());
					ShapeStructureNode tedgeShapeNode;
					tedgeShapeNode.kind = ShapeStructureNodeKind::BRepTEdge;
					tedgeShapeNode.typeName = "BRep_TEdge";
					structure.nodes.push_back(std::move(tedgeShapeNode));
					structure.nodes[static_cast<std::size_t>(node)].children.push_back(tedgeNode);
					int representationIndex = 0;
					for (BRep_ListIteratorOfListOfCurveRepresentation it(tedge->Curves());
						it.More(); it.Next()) {
						++representationIndex;
						const Handle(BRep_CurveRepresentation)& representation = it.Value();
						if (representation.IsNull()) {
							continue;
						}
						const Handle(Standard_Type) dynamicType = representation->DynamicType();
						ShapeStructureNode representationNode;
						representationNode.kind = ShapeStructureNodeKind::CurveRepresentation;
						representationNode.index = representationIndex;
						representationNode.typeName = dynamicType.IsNull()
							? "BRep_CurveRepresentation" : dynamicType->Name();
						const int representationNodeIndex
							= static_cast<int>(structure.nodes.size());
						structure.nodes.push_back(std::move(representationNode));
						structure.nodes[static_cast<std::size_t>(tedgeNode)]
							.children.push_back(representationNodeIndex);
					}
				}
			}
			else if (type == TopAbs_VERTEX) {
				const Handle(BRep_TVertex) tvertex
					= Handle(BRep_TVertex)::DownCast(p_subShape.TShape());
				if (!tvertex.IsNull()) {
					const int tvertexNode = static_cast<int>(structure.nodes.size());
					ShapeStructureNode tvertexShapeNode;
					tvertexShapeNode.kind = ShapeStructureNodeKind::BRepTVertex;
					tvertexShapeNode.typeName = "BRep_TVertex";
					structure.nodes.push_back(std::move(tvertexShapeNode));
					structure.nodes[static_cast<std::size_t>(node)].children.push_back(tvertexNode);
					int representationIndex = 0;
					for (BRep_ListIteratorOfListOfPointRepresentation it(tvertex->Points());
						it.More(); it.Next()) {
						++representationIndex;
						const Handle(BRep_PointRepresentation)& representation = it.Value();
						if (representation.IsNull()) {
							continue;
						}
						const Handle(Standard_Type) dynamicType = representation->DynamicType();
						ShapeStructureNode representationNode;
						representationNode.kind = ShapeStructureNodeKind::PointRepresentation;
						representationNode.index = representationIndex;
						representationNode.typeName = dynamicType.IsNull()
							? "BRep_PointRepresentation" : dynamicType->Name();
						const int representationNodeIndex
							= static_cast<int>(structure.nodes.size());
						structure.nodes.push_back(std::move(representationNode));
						structure.nodes[static_cast<std::size_t>(tvertexNode)]
							.children.push_back(representationNodeIndex);
					}
				}
			}
			else if (type == TopAbs_FACE) {
				const Handle(BRep_TFace) tface
					= Handle(BRep_TFace)::DownCast(p_subShape.TShape());
				if (!tface.IsNull()) {
					const int tfaceNode = static_cast<int>(structure.nodes.size());
					ShapeStructureNode tfaceShapeNode;
					tfaceShapeNode.kind = ShapeStructureNodeKind::BRepTFace;
					tfaceShapeNode.typeName = "BRep_TFace";
					structure.nodes.push_back(std::move(tfaceShapeNode));
					structure.nodes[static_cast<std::size_t>(node)].children.push_back(tfaceNode);
					const Handle(Geom_Surface)& surface = tface->Surface();
					if (!surface.IsNull()) {
						const Handle(Standard_Type) dynamicType = surface->DynamicType();
						ShapeStructureNode surfaceNode;
						surfaceNode.kind = ShapeStructureNodeKind::GeomSurface;
						surfaceNode.typeName = dynamicType.IsNull()
							? "Geom_Surface" : dynamicType->Name();
						const int surfaceNodeIndex = static_cast<int>(structure.nodes.size());
						structure.nodes.push_back(std::move(surfaceNode));
						structure.nodes[static_cast<std::size_t>(tfaceNode)]
							.children.push_back(surfaceNodeIndex);
					}
				}
			}
			return node;
		};
		structure.rootNode = addNode(shape);
		return structure;
	}
}
