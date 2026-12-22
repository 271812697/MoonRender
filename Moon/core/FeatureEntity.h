#pragma once

// FeatureEntity: the external bridge between a Feature (feature/Feature.h) and its entity.
//
// The Feature itself keeps no entity, scene, engine or rendering pointer. Everything that
// relates it to the ECS lives here:
//   - entity creation/destruction, the FeatureManager row and the TopoShapeManager row;
//   - the entity's name/tag row and parent under the FeatureBody node;
//   - the entity's pose, copied into the Feature's FeatureTransform cache;
//   - committing a feature's pending result into its entity's CTopoShape;
//   - the presentation view (TopoShapePresentation) and the tree sync row.
//
// FeatureManager and TopoShapeManager are separate optional relations. A feature entity has
// both; a feature owns only its parameters, recompute links and preview/scratch. Its committed
// shape lives in the CTopoShape row, which is the only shape source the presentation reads.

#include <Ecs/Entity.h>

#include <string>

namespace Ecs { class Scene; }
namespace Part { class TopoShape; }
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
		 * it to FeatureManager and TopoShapeManager (an initially empty CTopoShape), gives it
		 * a TopoShapePresentation view and a tree row, and copies its pose into the feature.
		 * Idempotent: an already attached feature returns its entity. Returns a null entity when
		 * there is no scene. */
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

		/** The committed shape in p_feature's entity CTopoShape row, or null when the feature has
		 * no entity/row. Never returns a preview or the pending scratch. */
		Part::TopoShape const* FindShape(Feature const& p_feature);

		/** Hands p_feature's pending recompute result to its entity's CTopoShape and clears the
		 * pending scratch on success. Does nothing for a feature with no entity. */
		void CommitPendingShape(Feature& p_feature);

		/** Asks the presentation layer to pick up the feature's new shape now instead of on
		 * the next frame. */
		void RefreshPresentation(Feature const& p_feature);
	}
}
