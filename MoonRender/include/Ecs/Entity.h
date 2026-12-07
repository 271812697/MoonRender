#pragma once

// The identity of everything in the new ECS.
//
// It is *only* an id: a 32-bit index plus a generation counter (utils::Entity / EntityManager,
// vendored from filament). There is no object behind an entity - no Actor, no component list.
// What an entity "has" is rows in the component managers, and the only way to reach them is
// through those managers (Entity -> Instance -> row).
//
// An id is reused after its entity is destroyed, with a bumped generation, so a stale id is
// detectable (Entity::isAlive() / Entity::isNull()).

#include <utils/Entity.h>
#include <utils/EntityManager.h>

namespace Ecs
{
	using Entity = utils::Entity;

	/// The process-wide allocator of entity ids.
	inline utils::EntityManager& GetEntityManager() noexcept
	{
		return utils::EntityManager::get();
	}

	/// Whether the id still refers to a live entity (generation check).
	inline bool IsAlive(Entity e) noexcept
	{
		return e.isNull() ? false : GetEntityManager().isAlive(e);
	}

	/// The entity index: the low bits of the id, unique among the live entities of a process (the
	/// high bits are the generation). utils::EntityManager keeps 17 bits for it; the mask is
	/// spelled out here because the manager does not expose it. Only used where an entity has to
	/// travel through a narrower channel - the picking target stores it in its 24-bit id colour,
	/// and Scene resolves it back with GetActorByEntityIndex().
	inline constexpr uint32_t kEntityIndexMask = (1u << 17) - 1u;

	inline uint32_t GetEntityIndex(Entity e) noexcept
	{
		return e.getId() & kEntityIndexMask;
	}
}
