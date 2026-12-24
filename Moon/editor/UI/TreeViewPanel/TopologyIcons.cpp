#include "editor/UI/TreeViewPanel/TopologyIcons.h"

#include "editor/Theme.h"

namespace MOON::TopologyIcons
{
	namespace
	{
		QIcon Themed(const char* p_path)
		{
			return Theme::Icon(QString::fromLatin1(p_path));
		}
	}

	QIcon Solid()
	{
		return Themed(":/widgets/icons/topology32/Topo_Solid.svg");
	}

	QIcon Shell()
	{
		return Themed(":/widgets/icons/topology32/Topo_Shell.svg");
	}

	QIcon Faces()
	{
		return Themed(":/widgets/icons/topology32/Topo_Faces.svg");
	}

	QIcon Edges()
	{
		return Themed(":/widgets/icons/topology32/Topo_Edges.svg");
	}

	QIcon Vertices()
	{
		return Themed(":/widgets/icons/topology32/Topo_Vertices.svg");
	}

	QIcon Face()
	{
		return Themed(":/widgets/icons/topology32/Topo_Face.svg");
	}

	QIcon Edge()
	{
		return Themed(":/widgets/icons/topology32/Topo_Edge.svg");
	}

	QIcon Vertex()
	{
		return Themed(":/widgets/icons/topology32/Topo_Vertex.svg");
	}

	QIcon ForTag(const std::string& p_tag, const std::string& p_name)
	{
		if (p_tag == "Solid") {
			return Solid();
		}
		if (p_tag == "Shell") {
			return Shell();
		}
		if (p_tag == "TopoGroup" || p_tag.empty()) {
			if (p_name == "Faces") {
				return Faces();
			}
			if (p_name == "Edges") {
				return Edges();
			}
			if (p_name == "Vertices") {
				return Vertices();
			}
			if (p_tag == "TopoGroup") {
				return Faces();
			}
		}
		if (p_tag == "TopoFace") {
			return Face();
		}
		if (p_tag == "TopoEdge") {
			return Edge();
		}
		if (p_tag == "TopoVertex") {
			return Vertex();
		}
		return {};
	}

	QIcon ForShapeType(TopAbs_ShapeEnum p_type)
	{
		switch (p_type) {
		case TopAbs_SOLID:
		case TopAbs_COMPSOLID:
			return Solid();
		case TopAbs_SHELL:
			return Shell();
		case TopAbs_FACE:
			return Face();
		case TopAbs_WIRE:
			return Edges();
		case TopAbs_EDGE:
			return Edge();
		case TopAbs_VERTEX:
			return Vertex();
		case TopAbs_COMPOUND:
			return Faces();
		default:
			return {};
		}
	}
}
