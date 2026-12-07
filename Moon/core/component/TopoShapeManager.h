#pragma once

// TopoShapeManager: the topology shape data of the Moon side, one row per entity.
//
// It is the counterpart of the managers in Ecs/ManagerSet.h, and it cannot live there: its
// payload is a Part::TopoShape, which is a Moon type, while Ecs::ManagerSet is in the engine
// (MoonRender must not depend on Moon). So it is mounted on MOON::EcsContext, the Moon-side
// counterpart of the engine's ManagerSet - both process-level, both owned by their context.
//
// Same shape as Ecs::ReflectionProbeManager: the payload is heap-allocated and the row holds a
// pointer, because the payload is a big object (the shape, the meshes it built, the leaf actors)
// that is copied between the row and the component's staging on attach/detach.
//
//   auto& shapes = MOON::EcsContext::Instance().GetTopoShapeManager();
//   shapes.Create(entity);                          // the CTopoShape handle does this
//   shapes.GetData(shapes.GetInstance(entity)).mTopoShape = ...;

#include <Ecs/Entity.h>
#include <utils/SingleInstanceComponentManager.h>

#include "TopoShapeData.h"

#include <cstddef>

namespace Part
{
	class TopoShapeManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		TopoShapeManager() noexcept = default;
		~TopoShapeManager() noexcept;

		TopoShapeManager(TopoShapeManager const&) = delete;
		TopoShapeManager& operator=(TopoShapeManager const&) = delete;

		/// Creates the row for an entity (replacing the one it has, if any).
		Instance Create(::Ecs::Entity e, TopoShapeData const& p_data);
		void Destroy(::Ecs::Entity e) noexcept;

		/// Drops the rows of entities that are no longer alive in the EntityManager.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

		bool HasComponent(::Ecs::Entity e) const noexcept;
		Instance GetInstance(::Ecs::Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		::Ecs::Entity GetEntity(Instance i) const noexcept;
		::Ecs::Entity const* GetEntities() const noexcept;

		TopoShapeData& GetData(Instance i) const noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<TopoShapeData*>;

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
