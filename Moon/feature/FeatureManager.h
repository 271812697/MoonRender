#pragma once

// FeatureManager: the bridge between the ECS and the feature system.
//
// It is the component manager the feature system hangs on: one row per entity holding the
// FeatureHandle of that entity (empty when the entity is not a feature). The feature model -
// parameters, links, sub-shapes, behaviour, shape - lives in the backend FeatureStore, not in
// any ECS column and not behind a frontend pointer. The handle is the identity the editor
// keeps and the only thing this manager stores or returns.
//
// The lookup is what task panels, the tree and the document use instead of asking the scene
// which object an entity used to be.

#include <Ecs/Entity.h>
#include "core/geometry/GeometryHandles.h"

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
		void Attach(::Ecs::Entity p_entity, Geometry::FeatureHandle p_feature);

		/// Drops the row of p_entity. The Feature itself is not deleted.
		void Detach(::Ecs::Entity p_entity) noexcept;

		/// The feature handle of p_entity, or an empty handle.
		Geometry::FeatureHandle FindHandle(::Ecs::Entity p_entity) const noexcept;

		/// The entity p_feature is attached to, or a null entity when it has none.
		::Ecs::Entity FindEntity(Geometry::FeatureHandle p_feature) const noexcept;

		bool HasComponent(::Ecs::Entity p_entity) const noexcept;
		Instance GetInstance(::Ecs::Entity p_entity) const noexcept;
		size_t GetComponentCount() const noexcept;
		::Ecs::Entity GetEntity(Instance p_instance) const noexcept;
		::Ecs::Entity const* GetEntities() const noexcept;

		Geometry::FeatureHandle GetHandle(Instance p_instance) const noexcept;

		/// Drops the rows of entities that are no longer alive in p_entityManager.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<Geometry::FeatureHandle>;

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
