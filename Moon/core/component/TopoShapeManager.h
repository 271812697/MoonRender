#pragma once

// TopoShapeManager: the ECS component manager for entities that own a committed TopoShape.
//
// One optional row per entity: Entity -> CTopoShape. The manager owns the CTopoShape, and the
// CTopoShape owns the Part::TopoShape and its revision. This relation is independent from
// FeatureManager: a parametric Feature entity has both rows, while a geometry-cleanup, direct
// modelling, imported or preview entity only needs the shape row.
//
//   auto& shapes = GetEcsContext.GetTopoShapeManager();
//   shapes.Attach(entity, std::move(result)); // create or replace
//   shapes.ReplaceShape(entity, std::move(next));
//   auto* component = shapes.Find(entity);
//   if (component) use(component->GetTopoShape(), component->GetRevision());
//
// Rows are stored as stable heap-allocated components because Part::TopoShape is large and
// copy-heavy. Removing a row deletes its component; it is not a view and owns no GPU state.

#include "core/component/CTopoShape.h"

#include <Ecs/Entity.h>

#include <utils/SingleInstanceComponentManager.h>

#include <cstddef>

namespace MOON
{
	class TopoShapeManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		TopoShapeManager() noexcept = default;
		~TopoShapeManager() noexcept;

		TopoShapeManager(TopoShapeManager const&) = delete;
		TopoShapeManager& operator=(TopoShapeManager const&) = delete;

		/** Creates the shape row for p_entity or replaces the shape already stored there. The
		 * manager takes a copy/move of p_shape; every call advances the row's revision on
		 * success. Returns null only for a null entity. */
		CTopoShape* Attach(::Ecs::Entity p_entity, Part::TopoShape p_shape = {});

		/** Commits a new shape to an existing row. Returns false when p_entity has no row. */
		bool ReplaceShape(::Ecs::Entity p_entity, Part::TopoShape p_shape);

		/** Deletes the row's CTopoShape and drops the ECS relation. Idempotent. */
		void Remove(::Ecs::Entity p_entity) noexcept;

		CTopoShape* Find(::Ecs::Entity p_entity) noexcept;
		CTopoShape const* Find(::Ecs::Entity p_entity) const noexcept;
		bool HasComponent(::Ecs::Entity p_entity) const noexcept;

		Instance GetInstance(::Ecs::Entity p_entity) const noexcept;
		size_t GetComponentCount() const noexcept { return mManager.getComponentCount(); }
		::Ecs::Entity GetEntity(Instance p_instance) const noexcept { return mManager.getEntity(p_instance); }
		::Ecs::Entity const* GetEntities() const noexcept { return mManager.getEntities(); }

		/// The component of row p_instance, or null for the dummy/invalid row.
		CTopoShape* Get(Instance p_instance) noexcept;
		CTopoShape const* Get(Instance p_instance) const noexcept;

		/** Drops rows of entities that are no longer alive in p_entityManager. */
		void Gc(utils::EntityManager& p_entityManager) noexcept;

	private:
		struct Sim : public utils::SingleInstanceComponentManager<CTopoShape*>
		{
			using Base = utils::SingleInstanceComponentManager<CTopoShape*>;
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
