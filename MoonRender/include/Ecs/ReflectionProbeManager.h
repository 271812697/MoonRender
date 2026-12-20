#pragma once

// ReflectionProbeManager: the reflection probe components of the new ECS.
//
// The payload (ReflectionProbeData: the cubemaps, the framebuffers they are captured into, the
// probe UBO and the serialized settings) is owned by the manager, one per row, and the row holds
// a pointer - the same shape as PostProcessManager, and the same reason: the object owns GPU
// resources and is move-only.
//
// Create() is the only way in - an entity has a reflection probe because a manager made it one:
//
//   Ecs::Entity e = world.CreateEntityWithTransform();
//   auto& manager = world.GetManagers().GetReflectionProbeManager();
//   manager.Create(e);
//   auto& probe = manager.GetData(manager.GetInstance(e));
//   probe.SetRefreshMode(Ecs::ReflectionProbeData::ERefreshMode::ON_DEMAND);
//
// The row is cheap: the cubemaps and framebuffers are made on first use by a render pass (see
// ReflectionProbeData.h), so a world can be built without a GL context.

#include <Ecs/Entity.h>
#include <Ecs/ReflectionProbeData.h>

#include <utils/SingleInstanceComponentManager.h>

#include <cstddef>

namespace Ecs
{
	class ReflectionProbeManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		ReflectionProbeManager() noexcept = default;
		~ReflectionProbeManager() noexcept;

		ReflectionProbeManager(ReflectionProbeManager const&) = delete;
		ReflectionProbeManager& operator=(ReflectionProbeManager const&) = delete;

		/// Creates the probe row for an entity (replacing the one it has, if any).
		void Create(Entity e);
		void Destroy(Entity e) noexcept;

		/// Drops the rows of entities that are no longer alive in the EntityManager ("destroyed"
		/// outside the scene). Same shape as filament's managers.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

		bool HasComponent(Entity e) const noexcept;
		Instance GetInstance(Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		Entity GetEntity(Instance i) const noexcept;
		Entity const* GetEntities() const noexcept;

		ReflectionProbeData& GetData(Instance i) const noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<ReflectionProbeData*>;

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

		Sim mManager;
	};
}
