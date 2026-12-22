#pragma once

// CTopoShape: the ECS data component for "this entity owns a topological shape".
//
// It owns the committed Part::TopoShape and a revision. Feature results, imported shapes,
// direct-modelling results and previews are all represented by a row in TopoShapeManager;
// a Feature keeps only its parameters, recompute links and preview scratch.
//
// The shape is read-only to callers. A writer computes a new shape and commits it through
// TopoShapeManager::ReplaceShape(), which replaces the value and advances the revision.
// Presentation (TopoShapeView/TopoShapePresentation) watches that revision and derives its
// meshes, child entities and picking maps from the shape it reads here.

#include "TopoShape.h"

#include <cstdint>

namespace MOON
{
	class TopoShapeManager;

	class CTopoShape
	{
	public:
		explicit CTopoShape(Part::TopoShape p_shape = {});
		CTopoShape(CTopoShape const&) = delete;
		CTopoShape& operator=(CTopoShape const&) = delete;
		CTopoShape(CTopoShape&&) = delete;
		CTopoShape& operator=(CTopoShape&&) = delete;

		/// The committed shape. It changes only through TopoShapeManager::ReplaceShape().
		Part::TopoShape const& GetTopoShape() const noexcept { return m_shape; }

		/// Incremented by every committed replacement; starts at zero for a fresh component.
		std::uint64_t GetRevision() const noexcept { return m_revision; }

	private:
		friend class TopoShapeManager;
		void Replace(Part::TopoShape p_shape);

		Part::TopoShape m_shape;
		std::uint64_t m_revision = 0;
	};
}
