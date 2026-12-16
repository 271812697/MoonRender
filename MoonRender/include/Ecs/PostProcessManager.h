#pragma once

// PostProcessManager: the post-process stack components of the new ECS.
//
// The payload (PostProcessStack: four effect setting blocks in a map) is owned by the manager,
// one per row, and the row holds a pointer - the same shape as CameraManager, and the same reason:
// the object is move-only and bigger than a column entry.
//
//   Ecs::Entity e = world.CreateEntity();
//   world.GetManagers().GetPostProcessManager().Create(e);
//   world.GetManagers().GetPostProcessManager().GetStack(instance).Get<BloomEffect, BloomSettings>().enabled = true;

#include <Ecs/Entity.h>

#include <utils/SingleInstanceComponentManager.h>

#include <Core/Rendering/PostProcess/PostProcessStack.h>

#include <cstddef>

namespace Ecs
{
	class PostProcessManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		PostProcessManager() noexcept = default;
		~PostProcessManager() noexcept;

		PostProcessManager(PostProcessManager const&) = delete;
		PostProcessManager& operator=(PostProcessManager const&) = delete;

		/// Creates the stack row for an entity (no-op when it already has one).
		void Create(Entity e);
		void Destroy(Entity e) noexcept;

		/// Drops the rows of entities that are no longer alive in the EntityManager.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

		bool HasComponent(Entity e) const noexcept;
		Instance GetInstance(Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		Entity GetEntity(Instance i) const noexcept;
		Entity const* GetEntities() const noexcept;

		::Core::Rendering::PostProcess::PostProcessStack& GetStack(Instance i) const noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<::Core::Rendering::PostProcess::PostProcessStack*>;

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
