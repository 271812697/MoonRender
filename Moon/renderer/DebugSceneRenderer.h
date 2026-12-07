#pragma once
#include <Core/Rendering/SceneRenderer.h>

#include <Ecs/Entity.h>

#include "GizmoBehaviour.h"

#include <optional>

namespace Editor::Panels { class AView; }

namespace Editor::Rendering
{
	/** The scene renderer of the viewport: the engine's renderer, plus the descriptor the
	 * editor's passes read. It carries entities - the passes resolve the rows they draw
	 * from the scene themselves (see docs/ECS-Handoff.md §8), so nothing here needs an
	 * editor object. */
	class DebugSceneRenderer : public ::Core::Rendering::SceneRenderer
	{
	public:
		struct DebugSceneDescriptor
		{
			Editor::Core::EGizmoOperation gizmoOperation;
			/// What the cursor is over and what is selected - entities. The passes resolve the
			/// rows they draw from (PointRenderPass reads the renderable/transform columns);
			/// the gizmo drags the selected entity's transform row.
			::Ecs::Entity highlightedEntity;
			::Ecs::Entity selectedEntity;
			std::optional<Editor::Core::GizmoBehaviour::EDirection> highlightedGizmoDirection;
		};
		DebugSceneRenderer(::Rendering::Context::Driver& p_driver);
	};
}
