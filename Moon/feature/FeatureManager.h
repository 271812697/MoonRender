#pragma once

// FeatureManager: the bridge between the ECS and the feature system.
//
// It is the component manager the feature system hangs on: one row per entity holding the
// Feature* of that entity (null when the entity is not a feature). The feature's own data -
// parameters, links, sub-shapes, behaviour - lives in the Feature class hierarchy, not in any
// ECS column. The committed TopoShape is also not stored here: it lives in the entity's
// CTopoShape row in TopoShapeManager. This manager owns the pointer column only; the Feature
// objects keep the lifetime the feature system has always given them (the body/document owns
// them, and a Feature detaches itself from here when it goes).
//
//   Feature* feature = ...;
//   FeatureManager& features = GetEcsContext.GetFeatureManager();
//   features.Attach(entity, feature);
//   Feature* same = features.Find(entity);
//   features.Detach(entity);
//
// The lookup is what task panels, the tree and the document use instead of asking the scene
// which object an entity used to be.

#include <Ecs/Entity.h>

#include <utils/SingleInstanceComponentManager.h>

#include <cstddef>

namespace MOON
{
	class Feature;

	class FeatureManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		FeatureManager() noexcept = default;
		~FeatureManager() noexcept = default;

		FeatureManager(FeatureManager const&) = delete;
		FeatureManager& operator=(FeatureManager const&) = delete;

		/// Makes p_feature the feature of p_entity (replacing the one it had, if any).
		/// Does not take ownership of the pointer.
		void Attach(::Ecs::Entity p_entity, Feature* p_feature);

		/// Drops the row of p_entity. The Feature itself is not deleted.
		void Detach(::Ecs::Entity p_entity) noexcept;

		/// The feature of p_entity, or null when it is not a feature entity.
		Feature* Find(::Ecs::Entity p_entity) const noexcept;

		/// The entity p_feature is attached to, or a null entity when it has none.
		/// The reverse of Find(): the feature object itself keeps no entity pointer.
		::Ecs::Entity FindEntity(Feature const* p_feature) const noexcept;

		bool HasComponent(::Ecs::Entity p_entity) const noexcept;
		Instance GetInstance(::Ecs::Entity p_entity) const noexcept;
		size_t GetComponentCount() const noexcept;
		::Ecs::Entity GetEntity(Instance p_instance) const noexcept;
		::Ecs::Entity const* GetEntities() const noexcept;

		/// The feature of row p_instance, or null for the dummy row / an empty slot.
		Feature* Get(Instance p_instance) const noexcept;

		/// Drops the rows of entities that are no longer alive in p_entityManager.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<Feature*>;

		struct Sim : public Base
		{
			using Base::gc;

			typename Base::SoA& GetSoA() { return mData; }
			typename Base::SoA const& GetSoA() const { return mData; }
		};

		template<size_t E>
		decltype(auto) At(Instance p_instance) noexcept
		{
			return mManager.GetSoA().template elementAt<E>(p_instance);
		}

		template<size_t E>
		decltype(auto) At(Instance p_instance) const noexcept
		{
			return mManager.GetSoA().template elementAt<E>(p_instance);
		}

		Sim mManager;
	};
}
