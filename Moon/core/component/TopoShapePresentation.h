#pragma once

// TopoShapePresentation: the external presentation layer of topology shapes.
//
// It owns the TopoShapeView objects keyed by entity and drives their per-frame update. Views
// do not own shapes: they read the entity's CTopoShape row from MOON::TopoShapeManager. That
// manager is the only shape source for feature results, direct edits, imports and previews, so
// this layer never consults FeatureManager or knows whether the shape came from a Feature.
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
namespace Core::ECS::Components { class TopoShapeView; }

namespace MOON
{
	class TopoShapePresentation
	{
	public:
		static TopoShapePresentation& Instance();

		TopoShapePresentation(TopoShapePresentation const&) = delete;
		TopoShapePresentation& operator=(TopoShapePresentation const&) = delete;

		/** Makes the presentation view and the three render anchors of p_entity, if they
		 * are not there yet. Idempotent. The entity's shape row in TopoShapeManager is the
		 * caller's responsibility and should be attached before this call (feature entities and
		 * previews attach it in FeatureEntity::Create / ShapeHelper). The owner of p_entity must
		 * call Release() and TopoShapeManager::Remove() before destroying an entity that has a
		 * presentation view. */
		Core::ECS::Components::TopoShapeView* Ensure(
			Core::Engine& p_engine,
			Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			const std::string& p_name);

		/** The handle of p_entity, or nullptr when it has none. */
		Core::ECS::Components::TopoShapeView* Find(::Ecs::Entity p_entity) const;

		/** Drops the handle of p_entity. Topology child entities are the scene's and go with
		 * the owner's entity tree. */
		void Release(::Ecs::Entity p_entity);

		/** Rebuilds the meshes of p_entity from its current TopoShapeManager row now. */
		void Refresh(::Ecs::Entity p_entity);

		/** Syncs every view against its CTopoShape revision and runs its per-frame update
		 * (domain colours, hover/selection overlays, pending mesh rebuilds). */
		void Update(float p_deltaTime);

		size_t Count() const noexcept { return m_handles.size(); }

	private:
		TopoShapePresentation() = default;

		std::unordered_map<
			::Ecs::Entity,
			std::unique_ptr<Core::ECS::Components::TopoShapeView>,
			utils::Entity::Hasher>
			m_handles;
	};
}
