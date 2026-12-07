#pragma once

// The renderable row of an actor, as free functions.
//
// These are what the CModelRenderer component used to be: a handle over the entity's
// RenderableManager row (the model pointer, the frustum behaviour, the custom bounds). The row
// is the truth - the component only mirrored it, staged the values while the actor was out of a
// scene, and forwarded - so the call sites ask here instead, and stage S6 of
// docs/FeatureRebuild.md can delete the component. Nothing is staged: an actor that is not in a
// scene has no row, and whoever puts it back gives it its model again (the same rule the other
// component deletions follow).

#include <Ecs/Entity.h>
#include <Ecs/RenderableManager.h>

#include <Rendering/Geometry/bbox.h>
#include <Rendering/Geometry/BoundingSphere.h>

namespace Rendering::Resources { class Model; }
namespace Core::ECS { class Actor; }

namespace Ecs
{
	/** The actor's renderable row, made on demand - what the component used to make when it was
	 * added to an actor that is in a scene.
	 * @return 0 when the actor is not in a scene. */
	RenderableManager::Instance EnsureRenderable(Core::ECS::Actor& p_actor);

	/// The actor's model, or nullptr when it has no row or no model.
	::Rendering::Resources::Model* ModelOf(Core::ECS::Actor& p_actor);

	/// Puts a model on the actor's renderable row, making the row when there is none.
	void SetModel(Core::ECS::Actor& p_actor, ::Rendering::Resources::Model* p_model);

	void SetFrustumBehaviour(
		Core::ECS::Actor& p_actor,
		RenderableManager::EFrustumBehaviour p_behaviour);

	/// The model's bounding box in world space (what the inspector showed), or an empty box when
	/// there is no model.
	::Rendering::Geometry::bbox ModelBoundingBox(Core::ECS::Actor& p_actor);
}
