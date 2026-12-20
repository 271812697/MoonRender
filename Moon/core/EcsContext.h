#pragma once

// MOON::EcsContext: the Moon-side counterpart of Ecs::ManagerSet.
//
// The engine's ManagerSet (MoonRender/include/Ecs/ManagerSet.h) owns the component managers whose
// payloads are engine types. A payload that is a Moon type cannot go there, because MoonRender
// must not depend on Moon. So the Moon-side managers are mounted here, one level up, next to
// Part: same role, same lifetime (the process), and reached the same way.
//
// What is mounted here today:
//   FeatureManager - the Feature* of one entity. It is the only ECS-side row the feature system
//                    has: an entity that owns a Feature is an entity that owns a TopoShape. The
//                    TopoShape itself lives on the Feature; presentation (discretization,
//                    render anchors, picking) lives in core/component/TopoShapePresentation.h.
//
// It is a function-local singleton rather than a service: it is touched while a scene is being
// created, which can happen before the editor has finished building its services, and a lazy
// static has no construction order to get wrong. Rows are keyed by Ecs::Entity (a process-wide
// id) and are created/detached by the bridge (core/FeatureEntity.h) when a feature leaves its
// scene.

#include "feature/FeatureManager.h"

#include <Ecs/Entity.h>

namespace MOON
{
	class EcsContext
	{
	public:
		static EcsContext& Instance();

		EcsContext(EcsContext const&) = delete;
		EcsContext& operator=(EcsContext const&) = delete;

		FeatureManager& GetFeatureManager() noexcept { return m_featureManager; }
		FeatureManager const& GetFeatureManager() const noexcept { return m_featureManager; }

	private:
		EcsContext() = default;

		FeatureManager m_featureManager;
	};
}

/// The Moon-side component storage, wherever it is needed.
#define GetEcsContext ::MOON::EcsContext::Instance()
