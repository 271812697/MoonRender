#pragma once

// The editor-facing facts of an entity, as free functions on rows.
//
// The name, the tag and the active flag are the EntityInfoManager's row; the parent/children are
// the TransformManager's. Actor::Get/Set existed for both and is on its way out (stage C of
// docs/FeatureRebuild.md), so the calls that only need the rows come here.

#include <Ecs/Entity.h>

#include <vector>

namespace Core::SceneSystem { class Scene; }

namespace Ecs
{
	/** The parent entity, or a null entity when the entity has none / is not in the scene. */
	Entity ParentOf(Core::SceneSystem::Scene& p_scene, Entity p_entity);

	/// The child entities, in the order the TransformManager keeps them.
	std::vector<Entity> ChildrenOf(Core::SceneSystem::Scene& p_scene, Entity p_entity);

	/** Makes p_child a child of p_parent (a null parent makes it a root node), through the
	 * TransformManager row - the same call Actor::SetParent forwarded to. */
	void SetParent(Core::SceneSystem::Scene& p_scene, Entity p_child, Entity p_parent);

	/** Writes the entity's own active flag and the same flag on every descendant - what
	 * Actor::SetActive used to do: switching a node off takes what hangs under it with it. The
	 * hierarchy is the TransformManager's, so nothing here needs an editor object. */
	void SetActiveRecursive(Core::SceneSystem::Scene& p_scene, Entity p_entity, bool p_active);
}
