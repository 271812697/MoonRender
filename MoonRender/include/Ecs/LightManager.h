#pragma once

// LightManager: the light components of the new ECS.
//
// A light is a heavy payload (color, falloff, shadow settings, and a transform view), so unlike
// the transform/renderable columns the row holds a pointer: the manager owns one Slot per row,
// and the slot owns both the payload and the TransformRef the payload reads its pose through.
//
// Create() is the only way in - an entity has a light because a manager made it one:
//
//   Ecs::Entity e = scene.CreateEntity();
//   scene.GetManagers().GetLightManager().Create(e);
//   scene.GetManagers().GetLightManager().GetLight(instance).intensity = 2.f;

#include <Ecs/Entity.h>
#include <Ecs/TransformManager.h>
#include <Ecs/TransformRef.h>

#include <utils/SingleInstanceComponentManager.h>

#include <Rendering/Entities/Light.h>

#include <cstddef>

namespace Ecs
{
	class LightManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		/// One light row.
		struct Slot
		{
			Slot(TransformManager& p_transforms, Entity p_entity)
				: transformRef(p_transforms, p_entity)
			{
				light.transform = ::Rendering::Entities::TransformHandle(transformRef);
			}

			TransformRef transformRef;
			::Rendering::Entities::Light light;
		};

		LightManager() noexcept = default;
		~LightManager() noexcept;

		LightManager(LightManager const&) = delete;
		LightManager& operator=(LightManager const&) = delete;

		/// Creates the light row for an entity (no-op when it already has one).
		void Create(Entity e, TransformManager& p_transforms);
		void Destroy(Entity e) noexcept;

		/// Drops the rows of entities that are no longer alive in the EntityManager ("destroyed"
		/// outside the scene). Same shape as filament's managers.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

		bool HasComponent(Entity e) const noexcept;
		Instance GetInstance(Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		Entity GetEntity(Instance i) const noexcept;
		Entity const* GetEntities() const noexcept;

		::Rendering::Entities::Light& GetLight(Instance i) noexcept;
		::Rendering::Entities::Light const& GetLight(Instance i) const noexcept;
		Slot& GetSlot(Instance i) noexcept;
		Slot const& GetSlot(Instance i) const noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<Slot*>;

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
