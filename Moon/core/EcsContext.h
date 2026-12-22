#pragma once

// MOON::EcsContext: the Moon-side counterpart of Ecs::ManagerSet.
//
// The engine's ManagerSet (MoonRender/include/Ecs/ManagerSet.h) owns the component managers whose
// payloads are engine types. A payload that is a Moon type cannot go there, because MoonRender
// must not depend on Moon. So the Moon-side managers are mounted here, one level up, next to
// Part: same role, same lifetime (the process), and reached the same way.
//
// What is mounted here today:
//   FeatureManager   - the Feature* of one entity (an optional parametric-model relation).
//   TopoShapeManager - the CTopoShape of one entity (the committed TopoShape and its revision).
//                      It is independent from FeatureManager: feature results, direct edits,
//                      imports and previews all commit into this row. Presentation reads only
//                      this manager (core/component/TopoShapePresentation.h).
//
// It is a function-local singleton rather than a service: it is touched while a scene is being
// created, which can happen before the editor has finished building its services, and a lazy
// static has no construction order to get wrong. Rows are keyed by Ecs::Entity (a process-wide
// id) and are created/detached by the bridge (core/FeatureEntity.h) when a feature leaves its
// scene.

#include "feature/FeatureManager.h"
#include "core/component/TopoShapeManager.h"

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
		TopoShapeManager& GetTopoShapeManager() noexcept { return m_topoShapeManager; }
		TopoShapeManager const& GetTopoShapeManager() const noexcept { return m_topoShapeManager; }

	private:
		EcsContext() = default;

		FeatureManager m_featureManager;
		TopoShapeManager m_topoShapeManager;
	};
}

/// The Moon-side component storage, wherever it is needed.
#define GetEcsContext ::MOON::EcsContext::Instance()
