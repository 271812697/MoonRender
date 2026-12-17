#pragma once

// TopoShapePresentation: the external presentation layer of topology shapes.
//
// It owns the CTopoShape handles keyed by entity and drives their per-frame update (domain
// colours, hover/selection overlays). The asynchronous tessellation and the topology/mesh
// installation live in FeatureEntity's job, which takes FeatureEntity::SceneLock while it
// touches these handles. A feature entity's shape is read from its
// Feature through FeatureManager; an entity without a Feature (a preview or other loose shape)
// uses the CTopoShape's own loose shape. The ECS itself and EcsContext know nothing about
// shapes or tessellation: the only feature↔entity link stored there is FeatureManager.
//
//   auto* handle = TopoShapePresentation::Instance().Ensure(engine, scene, entity, name);
//   handle = TopoShapePresentation::Instance().Find(entity);
//   TopoShapePresentation::Instance().Refresh(entity);
//   TopoShapePresentation::Instance().Update(dt);   // once per frame, from the viewport

#include <Ecs/Entity.h>
#include <utils/Entity.h>

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Core { class Engine; }
namespace Ecs { class Scene; }
namespace Core::ECS::Components { class CTopoShape; }

namespace MOON
{
	class TopoShapePresentation
	{
	public:
		static TopoShapePresentation& Instance();

		TopoShapePresentation(TopoShapePresentation const&) = delete;
		TopoShapePresentation& operator=(TopoShapePresentation const&) = delete;

		/** Makes the presentation handle and the three render anchors of p_entity, if they
		 * are not there yet. Idempotent. Installs the engine's entity-removed hook on first
		 * use so a removed entity takes its presentation handle and FeatureManager row with
		 * it. */
		Core::ECS::Components::CTopoShape* Ensure(
			Core::Engine& p_engine,
			Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			const std::string& p_name);

		/** The handle of p_entity, or nullptr when it has none. */
		Core::ECS::Components::CTopoShape* Find(::Ecs::Entity p_entity) const;

		/** Drops the handle of p_entity. Topology child entities are the scene's and go with
		 * the owner's entity tree. */
		void Release(::Ecs::Entity p_entity);

		/** Requests a fresh asynchronous rebuild of p_entity's current shape. */
		void Refresh(::Ecs::Entity p_entity);

		/** Runs the per-frame update of every handle (domain colours, hover/selection overlays). */
		void Update(float p_deltaTime);

		size_t Count() const noexcept { return m_handles.size(); }

	private:
		TopoShapePresentation() = default;

		std::unordered_map<
			::Ecs::Entity,
			std::unique_ptr<Core::ECS::Components::CTopoShape>,
			utils::Entity::Hasher>
			m_handles;
	};
}
