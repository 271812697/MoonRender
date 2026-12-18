#pragma once
#include <Ecs/Entity.h>

#include "feature/FeatureRef.h"

#include <string>

namespace MOON
{
	enum class PickKind
	{
		None,
		Face,
		Edge,
		Vertex,
	};

	/** What a pick in the viewport identified, without any geometry: the picked topology leaf
	 * entity, the feature that owns it, and the same "<Type>_<index>" reference task panels
	 * write into a feature's SubValues. The reference is resolved on the geometry thread (the
	 * same ResolveSubShapeRef the feature execute uses) when a derived value is actually needed;
	 * merely selecting a face or an edge never has to wait for a shape. */
	struct PickReference
	{
		::Ecs::Entity entity;
		FeatureRef owner;
		std::string reference;
		PickKind kind = PickKind::None;

		bool isValid() const
		{
			return kind != PickKind::None && !reference.empty();
		}
	};

	inline PickKind PickKindOfReference(const std::string& p_reference)
	{
		if (p_reference.rfind("Face_", 0) == 0)
		{
			return PickKind::Face;
		}
		if (p_reference.rfind("Edge_", 0) == 0)
		{
			return PickKind::Edge;
		}
		if (p_reference.rfind("Vertex_", 0) == 0)
		{
			return PickKind::Vertex;
		}
		return PickKind::None;
	}
}
