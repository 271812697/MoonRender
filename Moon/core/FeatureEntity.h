#pragma once

// FeatureEntity: the external bridge between a Feature (feature/Feature.h) and its entity.
//
// The Feature itself keeps no entity, scene, engine or rendering pointer. Everything that
// relates it to the ECS lives here:
//   - entity creation/destruction and the FeatureManager row;
//   - the entity's name/tag row and parent under the FeatureBody node;
//   - the entity's pose, copied into the Feature's FeatureTransform cache;
//   - the presentation handle (TopoShapePresentation) and the tree sync row.
//
// A FeatureManager row is what makes an entity "an entity that owns a TopoShape": Feature
// owns the shape, FeatureManager relates it to the entity, and TopoShapePresentation reads it
// through that relation.

#include <Ecs/Entity.h>

#include <string>

namespace Ecs { class Scene; }
namespace MOON
{
	class Feature;
	class FeatureBody;

	namespace FeatureEntity
	{
		/// The entity p_feature is attached to, or a null entity when it is not attached.
		::Ecs::Entity EntityOf(Feature const& p_feature);
		Feature* FeatureOfEntity(::Ecs::Entity p_entity);
		/// The scene the editor is currently showing, or nullptr.
		Ecs::Scene* CurrentScene();

		/** Creates the entity of p_feature, puts it in the scene under its body's node, attaches
		 * it to FeatureManager, gives it a TopoShapePresentation handle and a tree row, and
		 * copies its pose into the feature. Idempotent: an already attached feature returns
		 * its entity. Returns a null entity when there is no scene. */
		::Ecs::Entity Create(Feature& p_feature);

		/** Takes the entity of p_feature out of the scene and the tree. The Feature object
		 * itself stays alive (the caller deletes it, or Destroy() does). */
		void RemoveFromScene(Feature& p_feature);
		/** RemoveFromScene() followed by deleting the Feature. */
		void Destroy(Feature* p_feature);
		/** Removes and deletes every feature of the body. Used when a body/document goes
		 * away; the FeatureBody itself is not destroyed here. */
		void ClearBody(FeatureBody& p_body);

		bool IsSelfActive(Feature const& p_feature);
		bool IsActive(Feature const& p_feature);
		void SetActive(Feature& p_feature, bool p_active);

		/** Writes the name/tag both on the feature and on its entity's info row. */
		void SetName(Feature& p_feature, const std::string& p_name);
		void SetTag(Feature& p_feature, const std::string& p_tag);

		/** Copies the entity's pose rows into the feature's transform cache. Call before any
		 * modelling that reads a feature pose (or once per frame, see SyncAllPoses). */
		void SyncPose(Feature& p_feature);
		void SyncPoseForEntity(::Ecs::Entity p_entity);
		void SyncAllPoses();

		/** Asks the presentation layer to pick up the feature's new shape now instead of on
		 * the next frame. */
		void RefreshPresentation(Feature const& p_feature);
	}
}
