#pragma once

#include "TopoShape.h"

#include <Ecs/Entity.h>

#include <cstdint>
#include <string>

namespace Ecs
{
	class Scene;
}

namespace MOON::GeometryCleanup
{
	enum class ESelectedGeometryStatus
	{
		Ok,
		WrongSelectionCount,
		NoShapeComponent,
		EmptyShape
	};

	/** Editor-side bridge for geometry-cleanup commands: resolves the one selected Entity
	 * (or its first ancestor with a CTopoShape row) and returns a TopoShape snapshot. It is
	 * deliberately outside MoonGeomerty: the geometry operations only ever see TopoShape. */
	struct SelectedGeometry
	{
		ESelectedGeometryStatus status = ESelectedGeometryStatus::WrongSelectionCount;
		::Ecs::Entity entity;
		std::string entityName;
		Part::TopoShape shape;
		std::uint64_t revision = 0;
		int selectedCount = 0;
	};

	SelectedGeometry ResolveSelectedGeometry(::Ecs::Scene& p_scene);
}
