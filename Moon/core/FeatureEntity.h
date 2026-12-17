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
#include <vector>

namespace Ecs { class Scene; }
namespace Core::ECS::Components { class CTopoShape; }
namespace MOON
{
	class Feature;
	class FeatureBody;

	namespace FeatureEntity
	{
		/** Guards the scene, ECS rows, FeatureManager and presentation maps while they are read
		 * or written.
		 *
		 * The editor thread holds it for every UI event and for recording a frame; a
		 * discretization apply job holds it while it installs its result. All geometry commands,
		 * including BuildTessellation, are serialized by the geometry service's FIFO stream; this
		 * lock only guards the scene/ECS and presentation data. The render thread never takes it: draw commands
		 * carry backend resource handles, and resource destruction is a command of its own.
		 * Recursive, so a guarded entry point can call another one. */
		class SceneLock final
		{
		public:
			SceneLock();
			~SceneLock();
			SceneLock(SceneLock const&) = delete;
			SceneLock& operator=(SceneLock const&) = delete;
		};

		/** Registers FeatureEntity as the Feature shape-commit observer. Called once during
		 * application start-up, before any feature is built. */
		void Initialize();

		/// The entity p_feature is attached to, or a null entity when it is not attached.
		::Ecs::Entity EntityOf(Feature const& p_feature);
		Feature* FeatureOfEntity(::Ecs::Entity p_entity);
		/// The scene the editor is currently showing, or nullptr.
		Ecs::Scene* CurrentScene();

		/** Creates the entity of p_feature, puts it in the scene under its body's node, attaches
		 * it to FeatureManager, gives it a TopoShapePresentation handle and a tree row, and
		 * copies its pose into the feature. Idempotent: an already attached feature returns
		 * its entity. Returns a null entity when there is no scene. If the feature already has
		 * a shape when it is created, its asynchronous discretization is requested too. */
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

		/** Requests an asynchronous rebuild of the feature's displayed shape. Used for shapes
		 * changed without makeDone() (a cancelled panel restoring its parameters); normal
		 * commits are picked up by the Feature shape-commit hook. */
		void RefreshPresentation(Feature const& p_feature);

		// ---- asynchronous TopoShape discretization ------------------------------------
		// Flow:
		//   feature created with a shape / makeDone() commits a new TopoShape
		//     -> RequestDiscretization():
		//          bumps the entity's generation and queues ONE background BuildTessellation
		//          command on the geometry backend; the feature chain returns right away
		//   GeometryService/GeometryDriver (the single geometry worker thread):
		//          runs feature execute/refine commands the editor waits for, and between editor
		//          events tessellates the captured OCCT shape handle with no other OCCT work
		//          running beside it; the finished result goes to the tessellation handler
		//   OnGeometryTessellationReady -> the apply job (JobSystem):
		//          takes SceneLock, drops itself if a newer request superseded it, runs the
		//          whole former CTopoShape update (topology child entities, meshes/models, view
		//          data, visible subsets) and releases the lock
		//
		// The editor thread holds SceneLock while it handles events and records frames. The
		// apply job only takes it to install; tessellation itself is shape-thread work, so
		// neither the feature chain nor the UI waits for it. There is no per-frame update step.

		/** Schedules the discretization of p_feature's current shape. Usually called by the
		 * Feature shape-commit hook (makeDone) and when a feature is created with a shape. */
		void RequestDiscretization(Feature& p_feature);

		/** Schedules the discretization of an entity's shape - the Feature's shape for a
		 * feature entity, the loose shape for a preview/annotation entity. */
		void RequestDiscretization(::Ecs::Entity p_entity);

		/** Drops the pending discretization state of an entity that left the scene. */
		void CancelDiscretization(::Ecs::Entity p_entity);

		/** Rebuilds p_handle's visible face/edge/vertex index subsets (eye toggles, SetActive). */
		void RefreshVisibility(Core::ECS::Components::CTopoShape& p_handle);

		/** Restores the document's hidden nodes once the asynchronous topology entities
		 * exist. */
		void SetHiddenActors(
			::Ecs::Entity p_entity, const std::vector<std::string>& p_names);
	}
}
