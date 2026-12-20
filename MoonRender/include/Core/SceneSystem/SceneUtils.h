#pragma once

#include <Ecs/Entity.h>

namespace Core { class Engine; }
namespace Ecs { class Scene; }

namespace Core::SceneSystem
{
	/** Removes p_entity and every member under it in the transform hierarchy from p_scene, and
	 * destroys their rows and ids through p_engine.
	 *
	 * This is the old Scene::RemoveEntity behaviour, kept as a free function because neither
	 * class owns the other: Ecs::Scene only keeps membership, Core::Engine only owns the rows
	 * and the ids. A member that hangs under an entity but is not in this scene is left alone,
	 * the same way the old RemoveEntity left it.
	 *
	 * @return false when p_entity is not a member of the scene.
	 */
	bool DestroyEntityTree(Core::Engine& p_engine, Ecs::Scene& p_scene, Ecs::Entity p_entity);
}
