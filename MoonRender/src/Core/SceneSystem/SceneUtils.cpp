#include <Core/SceneSystem/SceneUtils.h>

#include <Core/Engine.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/Scene.h>

bool Core::SceneSystem::DestroyEntityTree(
	Core::Engine& p_engine, Ecs::Scene& p_scene, Ecs::Entity p_entity)
{
	if (!p_scene.HasEntity(p_entity))
	{
		return false;
	}

	// The children come from the transform rows, so they are read before the parent's row goes:
	// destroying it makes them root nodes, and then nothing points at them any more.
	std::vector<Ecs::Entity> const children = Ecs::ChildrenOf(p_scene, p_entity);
	p_scene.RemoveEntity(p_entity);
	p_engine.DestroyEntity(p_entity);

	for (Ecs::Entity const child : children)
	{
		if (p_scene.HasEntity(child))
		{
			DestroyEntityTree(p_engine, p_scene, child);
		}
	}
	return true;
}
