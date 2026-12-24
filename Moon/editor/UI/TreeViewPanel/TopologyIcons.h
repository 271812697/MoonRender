#pragma once

#include <QIcon>

#include <TopAbs_ShapeEnum.hxx>

#include <string>

namespace MOON::TopologyIcons
{
	// Dedicated tree icons for B-Rep topology rows. All are theme-aware SVGs.
	QIcon Solid();
	QIcon Shell();
	QIcon Faces();
	QIcon Edges();
	QIcon Vertices();
	QIcon Face();
	QIcon Edge();
	QIcon Vertex();

	/** Pick by Entity tag and, for TopoGroup rows, by the group name (Faces / Edges / Vertices). */
	QIcon ForTag(const std::string& p_tag, const std::string& p_name = {});

	/** Pick the single-shape icon corresponding to an OCC sub-shape type. */
	QIcon ForShapeType(TopAbs_ShapeEnum p_type);
}
