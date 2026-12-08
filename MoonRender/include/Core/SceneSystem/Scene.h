#pragma once
#include <Core/API/ISerializable.h>
#include <functional>
#include <memory>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <Ecs/Entity.h>
#include <Ecs/ManagerSet.h>
#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>
#include <Ecs/RenderableManager.h>
#include <Ecs/CameraManager.h>
#include <Ecs/LightManager.h>
#include <Ecs/MaterialManager.h>
#include <Ecs/ReflectionProbeManager.h>
#include <Ecs/PostProcessManager.h>
#include <Ecs/EntityInfoManager.h>

#include <Core/SceneSystem/BvhService.h>
#include <Core/SceneSystem/Intersection.h>
#include <Rendering/Geometry/bbox.h>
#include <Rendering/Geometry/bvh.h>
#include <Rendering/Geometry/ray.h>

namespace Core::SceneSystem
{
	/** A scene: a set of entities, and nothing else.
	 *
	 * The rows of those entities live in the engine's Ecs::ManagerSet, which the scene only
	 * forwards (see Ecs/Scene.h); the scene keeps the membership list, the delayed removals and
	 * the BVH. There is no editor object behind an entity any more: its name, tag and active flag
	 * are the EntityInfoManager's row, its pose the TransformManager's (stage C of
	 * docs/FeatureRebuild.md).
	 */
	class Scene : public API::ISerializable
	{
	public:

		/// p_managers is where the components of this scene's entities live. It is owned by
		/// the engine (Core::Context), not by the scene: a scene is a set of entities, and the
		/// same entity can be in several of them (see Ecs/ManagerSet.h).
		explicit Scene(Ecs::ManagerSet& p_managers);
		~Scene();
		void AddDefaultCamera();
		void AddDefaultLights();
		void AddDefaultReflections();
		void AddDefaultPostProcessStack();
		void AddDefaultSkysphere();
		void AddDefaultAtmosphere();
		void Play();
		bool IsPlaying() const;
		void Update(float p_deltaTime);
		void FixedUpdate(float p_deltaTime);
		void LateUpdate(float p_deltaTime);

		/** Creates an entity and makes it a member of the scene: it gets a transform row and an
		 * info row (name, tag, active), and the scene hands it out from GetEntities() / the
		 * finders. That is all an entity is (stage C of docs/FeatureRebuild.md).
		 * @param p_name the editor-facing name; empty means "the next available id". */
		Ecs::Entity CreateEntity(const std::string& p_name, const std::string& p_tag = "");

		/** Removes the entity and every entity under it (the transform hierarchy): each one's
		 * rows are destroyed and its id returned to the EntityManager, so the id is dead
		 * afterwards. The Moon side hears about every removal (SetEntityRemovedHook).
		 * @return false when the scene does not know the entity. */
		bool RemoveEntity(Ecs::Entity p_entity);

		/** Called once for every entity that leaves the scene, right after its rows are gone. The
		 * Moon side holds state keyed by entity that the engine cannot know about (the topology
		 * shape, stage C of docs/FeatureRebuild.md), and this is how it hears about a removal. */
		void SetEntityRemovedHook(std::function<void(Ecs::Entity)> p_hook);

		/** Defers the removal of an entity to the next frame: the caller may still be walking it
		 * (stage C of docs/FeatureRebuild.md - removal is the scene's, not an object's). */
		bool DelayDestroyEntity(Ecs::Entity p_entity);
		bool DelayDestroyEntities(const std::vector<Ecs::Entity>& p_entities);
		void CollectGarbages();

		/// The entity whose editor name is p_name, or a null entity. The name lives in the
		/// ManagerSet's info manager, which is what everything entity-first reads.
		Ecs::Entity FindEntityByName(std::string_view p_name) const;
		/// The entity whose tag is p_tag, or a null entity.
		Ecs::Entity FindEntityByTag(std::string_view p_tag) const;
		/// Membership and liveness: false for an entity that was removed, or whose id was
		/// destroyed behind the scene's back.
		bool HasEntity(Ecs::Entity p_entity) const;
		/// The active camera payload (a CameraManager row), or null. Not a component handle: the
		/// camera data is the manager's.
		::Rendering::Entities::Camera* FindMainCamera() const;

		/** The entity whose index is p_index - what a decoded pick names. A null entity when
		 * nothing live has that index. */
		Ecs::Entity EntityOfEntityIndex(uint32_t p_index) const;
		/// The members, from the ECS scene's own table (Ecs/Scene.h). In creation order until
		/// something is removed: removal there is swap-with-last, so the order is not a
		/// contract.
		std::vector<Ecs::Entity> const& GetEntities() const;


		/// The ECS storage: the managers live in the ManagerSet, not in the scene (an entity can
		/// be in several scenes and they must all see the same rows). It is owned by the engine.
		Ecs::ManagerSet& GetManagers() { return m_managers; }
		Ecs::ManagerSet const& GetManagers() const { return m_managers; }
		/// The transform storage (SoA columns): created with the entity, destroyed on removal.
		Ecs::TransformManager& GetTransformManager() { return m_managers.GetTransformManager(); }
		Ecs::TransformManager const& GetTransformManager() const { return m_managers.GetTransformManager(); }
		/// SoA storage of the model renderer components (model pointer, bounds, frustum mode).
		Ecs::RenderableManager& GetRenderableManager() { return m_managers.GetRenderableManager(); }
		Ecs::RenderableManager const& GetRenderableManager() const { return m_managers.GetRenderableManager(); }
		/// Storage of the camera components (one Rendering::Entities::Camera per row).
		Ecs::CameraManager& GetCameraManager() { return m_managers.GetCameraManager(); }
		Ecs::CameraManager const& GetCameraManager() const { return m_managers.GetCameraManager(); }
		/// Storage of the light components (one Rendering::Entities::Light per row).
		Ecs::LightManager& GetLightManager() { return m_managers.GetLightManager(); }
		Ecs::LightManager const& GetLightManager() const { return m_managers.GetLightManager(); }
		/// Storage of the material renderer components (one MaterialRendererData per row).
		Ecs::MaterialManager& GetMaterialRendererManager() { return m_managers.GetMaterialManager(); }
		Ecs::MaterialManager const& GetMaterialRendererManager() const { return m_managers.GetMaterialManager(); }
		/// Storage of the reflection probe components (one ReflectionProbeData per row).
		Ecs::ReflectionProbeManager& GetReflectionProbeManager() { return m_managers.GetReflectionProbeManager(); }
		Ecs::ReflectionProbeManager const& GetReflectionProbeManager() const { return m_managers.GetReflectionProbeManager(); }
		/// Storage of the post-process stacks (one PostProcessStack per row). The passes read the
		/// rows, not a component handle.
		Ecs::PostProcessManager& GetPostProcessManager() { return m_managers.GetPostProcessManager(); }
		Ecs::PostProcessManager const& GetPostProcessManager() const { return m_managers.GetPostProcessManager(); }
		/// The editor-facing data of the entities: name, tag, active (one EntityInfo per row).
		/// The render loops and the editor read it directly.
		Ecs::EntityInfoManager& GetEntityInfoManager() { return m_managers.GetEntityInfoManager(); }
		Ecs::EntityInfoManager const& GetEntityInfoManager() const { return m_managers.GetEntityInfoManager(); }
		virtual void OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_root) override;
		virtual void OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_root) override;
		void BuildSceneBvh();
		
		bool RayHit(const ::Rendering::Geometry::Ray& ray, HitRes& outRes);
		bool ClipRayHit(const ::Rendering::Geometry::Ray& ray,const Maths::FVector4&plane ,HitRes& outRes);
		bool RayIteratorHit(const ::Rendering::Geometry::Ray& ray, HitRes& outRes);
		bool PointPick(const Maths::FMatrix4& viewPortMatrix, int x, int y, float tolerance, PointPickRes& out);
		::Rendering::Geometry::Bvh* GetBvh();
		BvhService* GetBvhService() { return bvhService; }
		::Rendering::Geometry::bbox GetSceneBoundingBox(){
			computeBoundingBox();
			return m_sceneBoundingBox;
		}
	private:
		void computeBoundingBox();
		/// Removes one entity's rows and id, and tells the Moon side. The children are read by
		/// the caller, before the transform row goes (a destroyed row makes them root nodes).
		void DestroyEntityRows(Ecs::Entity p_entity);
	private:
		int64_t m_availableID = 1;
		bool m_isPlaying = false;
		/// Owns the component managers (Transform/Renderable/Light/Camera/Material). The scene
		/// itself only lists entities; the same entity can belong to several scenes.
		Ecs::ManagerSet& m_managers;
		/// The membership table: which entities belong to this scene. The component rows of
		/// those entities live in the managers (see Ecs/Scene.h), not here.
		Ecs::Scene m_ecsScene;
		/// entity index -> entity: what a decoded pick actually names. The picking target stores
		/// the index (it has 24 bits, an entity id has 32), so decoding a pick resolves through
		/// this.
		std::unordered_map<uint32_t, Ecs::Entity> m_entityByIndex;
		/// The entities whose removal was deferred to the next frame (the caller may still be walking
		/// them). Entities, not objects: removal is the scene's, not an object's.
		std::vector<Ecs::Entity> m_delayEntities;
		/** What the Moon side wants to hear about an entity leaving (see SetEntityRemovedHook). */
		std::function<void(Ecs::Entity)> m_entityRemovedHook;
		BvhService*bvhService=nullptr;
		::Rendering::Geometry::bbox m_sceneBoundingBox;
	};
}
