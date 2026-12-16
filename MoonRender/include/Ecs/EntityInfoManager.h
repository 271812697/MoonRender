#pragma once

// EntityInfoManager: the editor-facing data of an entity - its name, its tag, and whether it is
// active - so the renderer and the editor can ask an entity instead of reaching for the old
// Actor. Same shape as the component managers: Entity -> Instance -> row, and the manager owns
// one EntityInfo per row (a pointer column: a row payload holds strings).
//
// The active flag here is the entity's *own* one; the effective state is that AND every
// ancestor's - IsActive() walks the transform hierarchy, which already holds the parent links.
// That is what Actor::IsActive() has always meant, and it is what every per-frame loop over the
// scene asks (rendering, lights, post-process stack, framing, BVH).
//
//   Ecs::Entity e = ...;
//   auto& infos = world.GetManagers().GetEntityInfoManager();
//   infos.SetName(e, "Wall");
//   infos.SetActiveSelf(e, false);   // e and its descendants stop rendering / updating

#include <Ecs/Entity.h>
#include <Ecs/TransformManager.h>

#include <utils/SingleInstanceComponentManager.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace Ecs
{
	struct EntityInfo
	{
		std::string name;
		std::string tag;
		/// This entity's own flag. The effective state is this AND every ancestor's.
		bool activeSelf = true;
	};

	class EntityInfoManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		explicit EntityInfoManager(TransformManager& p_transforms) noexcept;
		~EntityInfoManager() noexcept;

		EntityInfoManager(EntityInfoManager const&) = delete;
		EntityInfoManager& operator=(EntityInfoManager const&) = delete;

		/// Creates the info row for an entity (replacing the one it has, if any).
		void Create(
			Entity e,
			std::string_view p_name = std::string_view{},
			std::string_view p_tag = std::string_view{},
			bool p_activeSelf = true);
		void Destroy(Entity e) noexcept;

		/// Drops the rows of entities that are no longer alive in the EntityManager.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

		bool HasComponent(Entity e) const noexcept;
		Instance GetInstance(Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		Entity GetEntity(Instance i) const noexcept;
		Entity const* GetEntities() const noexcept;

		EntityInfo& Get(Instance i) const noexcept;

		// --- by entity, which is the shape the render/editor loops want ---------------------
		// (an entity without a row reads as "unnamed, no tag, active"; the setters are no-ops)

		std::string const& GetName(Entity e) const noexcept;
		std::string const& GetTag(Entity e) const noexcept;
		void SetName(Entity e, std::string_view p_name);
		void SetTag(Entity e, std::string_view p_tag);

		bool IsActiveSelf(Entity e) const noexcept;
		void SetActiveSelf(Entity e, bool p_activeSelf) noexcept;

		/// This entity's own flag AND every ancestor's, walking the transform hierarchy.
		bool IsActive(Entity e) const noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<EntityInfo*>;

		struct Sim : public Base
		{
			using Base::gc;
			typename Base::SoA& GetSoA() { return mData; }
			typename Base::SoA const& GetSoA() const { return mData; }
		};

		template<size_t E>
		decltype(auto) At(Instance i) noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		template<size_t E>
		decltype(auto) At(Instance i) const noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		TransformManager* m_transforms;
		Sim mManager;
	};
}
