#pragma once

// Scene: a set of entities. Nothing else.
//
// The component managers are *not* here - they belong to the ManagerSet (this layer's FEngine,
// owned by the engine, see ManagerSet.h), because an entity can be in several scenes at once
// and all of them must see the same rows:
//
//   ManagerSet managers;         // owns TransformManager, RenderableManager, LightManager, ...
//   Entity e = managers.CreateEntityWithTransform();
//
//   Scene a(managers), b(managers);
//   a.AddEntity(e);
//   b.AddEntity(e);              // the same entity, in two scenes, one set of components
//
// The scene only tracks membership:
//   - AddEntity / RemoveEntity do not create or destroy any component.
//   - Destroying the entity through the ManagerSet leaves a stale entry here until Gc() (or
//     the entry is removed with RemoveEntity).
//   - HasEntity() checks both the membership and the entity's liveness.

#include <Ecs/Entity.h>
#include <Ecs/ManagerSet.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Rendering::Entities { class Camera; }

namespace Ecs
{
	class Scene
	{
	public:
		explicit Scene(ManagerSet& p_managers);
		~Scene() = default;

		Scene(Scene const&) = delete;
		Scene& operator=(Scene const&) = delete;

		/// Adds an entity to the scene. No-op when it is not alive or already a member.
		void AddEntity(Entity e);

		/// Removes the entity from the scene. It keeps every component, and stays in the other
		/// scenes it belongs to.
		void RemoveEntity(Entity e);

		/// Membership *and* liveness: an entity destroyed through the ManagerSet is reported as
		/// gone even before the next Gc().
		bool HasEntity(Entity e) const noexcept;

		size_t GetEntityCount() const noexcept { return m_entities.size(); }
		std::vector<Entity> const& GetEntities() const noexcept { return m_entities; }

		// --- traversal queries --------------------------------------------------------------
		// These walk the membership table and read the entity's rows; they do not create or
		// destroy anything.

		/// The member whose editor name is p_name, or a null entity.
		Entity FindEntityByName(std::string_view p_name) const;
		/// The member whose tag is p_tag, or a null entity.
		Entity FindEntityByTag(std::string_view p_tag) const;
		/// The active camera payload (a CameraManager row) of a member, or null.
		::Rendering::Entities::Camera* FindMainCamera() const;
		/// The member whose entity index is p_index - what a decoded pick names.
		Entity EntityOfEntityIndex(uint32_t p_index) const;

		/// Drops the entities that died outside the scene (destroyed through the ManagerSet).
		void Gc();

		void Clear();

		/// The managers the scene's entities live in. The scene only forwards them: it does not
		/// own them.
		ManagerSet& GetManagers() const noexcept { return m_managers; }

	private:
		ManagerSet& m_managers;
		std::vector<Entity> m_entities;
		/// entity -> index in m_entities, so removal is swap-with-last instead of a scan.
		std::unordered_map<Entity, size_t, Entity::Hasher> m_entityIndex;
	};
}
