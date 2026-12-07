#pragma once

// The ECS entity handle: a 32-bit id carrying a generation, allocated by utils::EntityManager.
// This is the "Actor" of the new scene model: it owns nothing, everything else is looked up
// through a component manager.
//
// Matches filament's utils::Entity, which is what makes the whole design work:
//   Entity -> Instance (one hash lookup) -> row inside the manager's SoA.

#include <utils/Entity.h>
#include <utils/EntityManager.h>

namespace Core::ECS
{
	using Entity = utils::Entity;

	/// Returns the process-wide entity allocator. Entities are not tied to a Scene;
	/// the Scene only keeps the list of entities that belong to it.
	inline utils::EntityManager& GetEntityManager() noexcept
	{
		return utils::EntityManager::get();
	}
}
