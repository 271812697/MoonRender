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
// A FeatureManager row is what makes an entity "an entity that owns a TopoShape": the
// backend-owned Feature owns the shape, FeatureManager relates the entity to the FeatureHandle,
// and TopoShapePresentation reads it through that relation.

#include <Ecs/Entity.h>
#include "core/geometry/GeometryHandles.h"
#include "feature/FeatureRef.h"

#include <cstdint>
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

		/** Registers FeatureEntity's feature-commit and tessellation completion handlers. Called
		 * once during application start-up, before any feature is built. */
		void Initialize();

		/** Reserves the commit slot for a feature: the entity tag and the generation that will
		 * supersede older tessellation requests. Called on the editor thread when a commit
		 * command is recorded, so generation order follows command recording order. */
		struct CommitToken
		{
			uint64_t entityTag = 0;
			uint64_t generation = 0;
		};
		CommitToken PrepareCommit(FeatureRef p_feature);
		/** Reserves one generation for an operation whose commits are produced entirely on the
		 * geometry side (e.g. a one-way feature recompute with its dependents). Generations
		 * are globally ordered with PrepareCommit/RequestDiscretization, so a later editor
		 * action supersedes the whole operation. */
		uint64_t ReserveGeneration();

		/// The entity p_feature is attached to, or a null entity when it is not attached.
		::Ecs::Entity EntityOf(FeatureRef p_feature);
		::Ecs::Entity EntityOf(Geometry::FeatureHandle p_feature);
		FeatureRef FeatureOfEntity(::Ecs::Entity p_entity);
		/// The scene the editor is currently showing, or nullptr.
		Ecs::Scene* CurrentScene();

		/** Creates the entity of p_feature, puts it in the scene under its body's node, attaches
		 * it to FeatureManager, gives it a TopoShapePresentation handle and a tree row, and
		 * copies its pose into the feature. Idempotent: an already attached feature returns
		 * its entity. Returns a null entity when there is no scene. If the feature already has
		 * a shape when it is created, its asynchronous discretization is requested too. */
		::Ecs::Entity Create(
			Geometry::FeatureHandle p_feature,
			const std::string& p_name,
			const std::string& p_tag,
			FeatureBody* p_body = nullptr);

		/** Takes the entity of p_feature out of the scene and the tree. The backend-owned
		 * Feature object itself stays alive (Destroy() or ClearBody() releases it). */
		void RemoveFromScene(FeatureRef p_feature);
		/** RemoveFromScene(), detaches the feature from its body and sends DestroyFeature to the
		 * geometry backend. The borrowed Feature* must not be used afterwards. */
		void Destroy(FeatureRef p_feature);
		/** Removes every feature of the body from the scene/body and sends DestroyFeature for
		 * each. Used when a body/document goes away; the FeatureBody itself is not destroyed
		 * here. */
		void ClearBody(FeatureBody& p_body);

		bool IsSelfActive(FeatureRef p_feature);
		bool IsActive(FeatureRef p_feature);
		void SetActive(FeatureRef p_feature, bool p_active);

		/** Writes the name/tag on the feature's entity info row (the tree/document view). The
		 * Feature model field itself is written by the SetFeatureText command. */
		void SetEntityName(Geometry::FeatureHandle p_feature, const std::string& p_name);
		void SetEntityTag(Geometry::FeatureHandle p_feature, const std::string& p_tag);
		/** Reads the name/tag from the feature's entity info row. Returns false when the
		 * feature has no entity row. */
		bool NameOf(FeatureRef p_feature, std::string& p_name);
		bool TagOf(FeatureRef p_feature, std::string& p_tag);

		/** Copies the entity's pose rows into the feature's transform cache. Call before any
		 * modelling that reads a feature pose (or once per frame, see SyncAllPoses). */
		void SyncPose(FeatureRef p_feature);
		void SyncPose(Geometry::FeatureHandle p_feature);
		void SyncPoseForEntity(::Ecs::Entity p_entity);
		void SyncAllPoses();

		/** Requests an asynchronous rebuild of the feature's displayed shape. Used for shapes
		 * changed without makeDone() (a cancelled panel restoring its parameters); normal
		 * commits are picked up by the feature commit handler. */
		void RefreshPresentation(FeatureRef p_feature);

		// ---- asynchronous TopoShape discretization ------------------------------------
		// Flow:
		//   feature created with a shape, or a commit command finishes on the geometry thread
		//     -> OnFeatureCommitted(): schedules an apply job with the committed shape copy
		//        and entity tag; the apply job takes SceneLock, bumps the entity's generation and
		//        queues ONE background BuildTessellation command
		//   legacy/refresh paths (RequestDiscretization):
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

		/** Schedules the discretization of p_feature's current shape. Used when a feature is
		 * created with a shape and by the explicit refresh path; normal commits go through the
		 * feature commit handler and the shape copy it carries. */
		void RequestDiscretization(FeatureRef p_feature);
		/** One-way preview update: records a backend recompute of p_feature; the resulting
		 * preview TopoShape is delivered to p_previewEntity asynchronously (loose shape +
		 * tessellation command). The editor does not wait for the shape. */
		void PreviewFeature(FeatureRef p_feature, ::Ecs::Entity p_previewEntity);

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
