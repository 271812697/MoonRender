#pragma once

// MOON::EcsContext: the Moon-side counterpart of Ecs::ManagerSet.
//
// The engine's ManagerSet (MoonRender/include/Ecs/ManagerSet.h) owns the component managers whose
// payloads are engine types. A payload that is a Moon type - Part::TopoShape, Feature* - cannot
// go there, because MoonRender must not depend on Moon. So the Moon-side managers are mounted
// here, one level up, next to Part: same role, same lifetime (the process), and reached the same
// way.
//
// It is a function-local singleton rather than a service: the shape handles and feature rows are
// touched while a scene is being created, which can happen before the editor has finished
// building its services, and a lazy static has no construction order to get wrong. Rows are
// keyed by Ecs::Entity (a process-wide id) and are created/destroyed by their component's
// attach/detach - the same contract the engine-side managers follow (see Ecs/ManagerSet.h and
// CCamera).
//
// What is mounted here today:
//   TopoShapeManager - Part::TopoShapeData, the shape of one entity (used by CTopoShape).
//   FeatureManager   - the Feature* of one entity; the feature system itself is the class
//                      hierarchy in feature/, independent of the ECS storage.

#include "core/component/TopoShapeManager.h"
#include "core/EcsManager.h"

#include "feature/FeatureManager.h"

#include <Ecs/Entity.h>

#include <memory>
#include <string>
#include <unordered_map>

namespace Core::ECS::Components { class CTopoShape; }
namespace Core { class Engine; }
namespace Ecs { class Scene; }

namespace MOON
{
	class EcsContext
	{
	public:
		static EcsContext& Instance();

		EcsContext(EcsContext const&) = delete;
		EcsContext& operator=(EcsContext const&) = delete;

		Part::TopoShapeManager& GetTopoShapeManager() noexcept { return m_topoShapeManager; }
		Part::TopoShapeManager const& GetTopoShapeManager() const noexcept { return m_topoShapeManager; }

		FeatureManager& GetFeatureManager() noexcept { return m_featureManager; }
		FeatureManager const& GetFeatureManager() const noexcept { return m_featureManager; }

		/** The topology shape of an entity, made (and drawn through its three render anchors) when it
		 * is not there yet. The handle is the context's, keyed by entity: that is what lets the
		 * shape outlive the editor object, and what makes MOON::TopoActor deletable (stage C of
		 * docs/FeatureRebuild.md). */
		Core::ECS::Components::CTopoShape* EnsureTopoShape(
			Core::Engine& p_engine,
			Ecs::Scene& p_scene,
			::Ecs::Entity p_entity,
			const std::string& p_name);
		/** Drops the handle of an entity: detached first, so its row goes back to the manager. */
		void ReleaseTopoShape(::Ecs::Entity p_entity);
		Core::ECS::Components::CTopoShape* FindTopoShape(::Ecs::Entity p_entity) const;

		/** Ticks every topology shape once. The shapes are Moon-side handles, so the engine's
		 * per-actor update cannot reach them: this is the driver, called from the viewport's update
		 * while the scene ticks its actors (stage C of docs/FeatureRebuild.md). */
		void UpdateTopoShapes(float p_deltaTime);

	private:
		EcsContext() = default;

		std::unordered_map<
			::Ecs::Entity,
			std::unique_ptr<Core::ECS::Components::CTopoShape>,
			utils::Entity::Hasher>
			m_topoShapes;

		Part::TopoShapeManager m_topoShapeManager;
		FeatureManager m_featureManager;
	};
}

/// The Moon-side component storage, wherever it is needed.
#define GetEcsContext ::MOON::EcsContext::Instance()
