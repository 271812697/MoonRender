#pragma once

// MOON::EcsContext: the Moon-side counterpart of Ecs::ManagerSet.
//
// The engine's ManagerSet (MoonRender/include/Ecs/ManagerSet.h) owns the component managers whose
// payloads are engine types. A payload that is a Moon type - Part::TopoShape, FeatureData - cannot
// go there, because MoonRender must not depend on Moon. So the Moon-side managers are mounted
// here, one level up, next to Part: same role, same lifetime (the process), and reached the same
// way.
//
// It is a function-local singleton rather than a service: TopoActor is built while a scene is
// being created, which can happen before the editor has finished building its services, and a
// lazy static has no construction order to get wrong. Rows are keyed by Ecs::Entity (a
// process-wide id) and are created/destroyed by their component's attach/detach - the same
// contract the engine-side managers follow (see Ecs/ManagerSet.h and CCamera).
//
// What is mounted here today:
//   TopoShapeManager - Part::TopoShapeData, the shape of one entity (used by CTopoShape).
//   FeatureManager   - FeatureData, one modelling feature (see docs/FeatureRebuild.md).
//   BodyManager      - BodyData, one body and its chain.
// The last two are the records the feature system is being rebuilt around; the old Feature /
// FeatureBody classes are still the source of truth until stage S3/S5 of that plan.

#include "core/component/TopoShapeManager.h"
#include "core/EcsManager.h"

#include "feature/BodyData.h"
#include "feature/FeatureData.h"
#include "feature/FeatureGeomData.h"
#include "feature/FeatureLinkData.h"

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

		EcsManager<FeatureData>& GetFeatureManager() noexcept { return m_featureManager; }
		EcsManager<FeatureData> const& GetFeatureManager() const noexcept { return m_featureManager; }

		EcsManager<BodyData>& GetBodyManager() noexcept { return m_bodyManager; }
		EcsManager<BodyData> const& GetBodyManager() const noexcept { return m_bodyManager; }

		// The capability rows (feature/FeatureLinkData.h): a row exists only for the
		// features that actually have that capability.
		EcsManager<RepeatData>& GetRepeatManager() noexcept { return m_repeatManager; }
		EcsManager<SectionsData>& GetSectionsManager() noexcept { return m_sectionsManager; }
		EcsManager<AxisLinkData>& GetAxisLinkManager() noexcept { return m_axisLinkManager; }
		EcsManager<UpToFaceData>& GetUpToFaceManager() noexcept { return m_upToFaceManager; }
		/// The sketch object of a sketch feature (feature/FeatureLinkData.h, SketchData).
		EcsManager<SketchData>& GetSketchManager() noexcept { return m_sketchManager; }

		// The geometry rows (feature/FeatureGeomData.h): a pose or a direction at double
		// precision, kept apart from the parameters because a float vector would round it.
		EcsManager<DirectionData>& GetDirectionManager() noexcept { return m_directionManager; }
		EcsManager<AxisData>& GetAxisManager() noexcept { return m_axisManager; }
		EcsManager<PlaneData>& GetPlaneManager() noexcept { return m_planeManager; }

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
		EcsManager<FeatureData> m_featureManager;
		EcsManager<BodyData> m_bodyManager;
		EcsManager<RepeatData> m_repeatManager;
		EcsManager<SectionsData> m_sectionsManager;
		EcsManager<AxisLinkData> m_axisLinkManager;
		EcsManager<UpToFaceData> m_upToFaceManager;
		EcsManager<SketchData> m_sketchManager;
		EcsManager<DirectionData> m_directionManager;
		EcsManager<AxisData> m_axisManager;
		EcsManager<PlaneData> m_planeManager;
	};
}

/// The Moon-side component storage, wherever it is needed.
#define GetEcsContext ::MOON::EcsContext::Instance()
