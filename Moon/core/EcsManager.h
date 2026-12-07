#pragma once

// EcsManager<T>: the Moon-side component manager, in the shape the engine's managers have.
//
// It is the same contract as Ecs/ReflectionProbeManager and the rest of Ecs/ManagerSet.h:
//
//   Entity --(one hash)--> Instance --(index)--> row
//
// and the payload of a row is a heap-allocated T, so a big object (a shape, a feature's
// parameters, a body's chain) only moves a pointer when a row is swapped. Rows are created and
// destroyed by their component's attach/detach, exactly like CCamera's (see
// docs/ECS-Handoff.md §5): the manager is the storage, not the policy.
//
// It exists so Moon-side managers (TopoShape, Feature, Body, ...) do not each repeat the same
// thirty lines; Part::TopoShapeManager predates it and can be moved onto it.

#include <Ecs/Entity.h>

#include <utils/SingleInstanceComponentManager.h>

#include <cstddef>
#include <utility>

namespace MOON
{
	template<typename T>
	class EcsManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		EcsManager() noexcept = default;
		~EcsManager() noexcept
		{
			// row 0 is the manager's reserved dummy row
			for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
			{
				delete At<0>(i);
			}
		}

		EcsManager(EcsManager const&) = delete;
		EcsManager& operator=(EcsManager const&) = delete;

		/// Creates the row for an entity, replacing the one it had.
		template<typename... ARGS>
		Instance Create(::Ecs::Entity e, ARGS&&... p_args)
		{
			Destroy(e);

			Instance const i = mManager.addComponent(e);
			if (!i)
			{
				return 0;
			}

			At<0>(i) = new T(std::forward<ARGS>(p_args)...);
			return i;
		}

		void Destroy(::Ecs::Entity e) noexcept
		{
			Instance const i = mManager.getInstance(e);
			if (!i)
			{
				return;
			}

			delete At<0>(i);
			At<0>(i) = nullptr;
			mManager.removeComponent(e);
		}

		/// Drops the rows of entities that are no longer alive in the EntityManager.
		void Gc(utils::EntityManager& p_entityManager) noexcept
		{
			mManager.gc(p_entityManager, [this](::Ecs::Entity dead)
			{
				Destroy(dead);
			});
		}

		bool HasComponent(::Ecs::Entity e) const noexcept { return mManager.hasComponent(e); }
		Instance GetInstance(::Ecs::Entity e) const noexcept { return mManager.getInstance(e); }
		size_t GetComponentCount() const noexcept { return mManager.getComponentCount(); }
		::Ecs::Entity GetEntity(Instance i) const noexcept { return mManager.getEntity(i); }
		::Ecs::Entity const* GetEntities() const noexcept { return mManager.getEntities(); }

		T& GetData(Instance i) const noexcept { return *At<0>(i); }

		/// The row of an entity, or null when it has none.
		T* Find(::Ecs::Entity e) const noexcept
		{
			Instance const i = mManager.getInstance(e);
			return i ? At<0>(i) : nullptr;
		}

	private:
		using Base = utils::SingleInstanceComponentManager<T*>;

		struct Sim : public Base
		{
			using Base::gc;
			typename Base::SoA& GetSoA() { return this->mData; }
			typename Base::SoA const& GetSoA() const { return this->mData; }
		};

		template<size_t E>
		decltype(auto) At(Instance i) noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		template<size_t E>
		decltype(auto) At(Instance i) const noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		Sim mManager;
	};
}
