#pragma once
#include <Core/API/ISerializable.h>
#include <functional>
#include <memory>
#include <string_view>
#include <typeindex>
#include <unordered_map>
#include <Core/ECS/Actor.h>
#include <Ecs/ManagerSet.h>
#include <Ecs/Scene.h>
#include <Core/ECS/Managers/TransformManager.h>
#include <Core/ECS/Managers/RenderableManager.h>
#include <Core/ECS/Managers/CameraManager.h>
#include <Core/ECS/Managers/LightManager.h>
#include <Core/ECS/Managers/MaterialRendererManager.h>
#include <Core/ECS/Managers/ReflectionProbeManager.h>

#include <Core/SceneSystem/BvhService.h>
#include <Core/SceneSystem/Intersection.h>
#include <Rendering/Geometry/bbox.h>
#include <Rendering/Geometry/bvh.h>
#include <Rendering/Geometry/ray.h>

namespace Core::SceneSystem
{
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
		ECS::Actor& CreateActor();
		ECS::Actor& CreateActor(const std::string& p_name, const std::string& p_tag = "");
		/** Creates the entity (and the editor object that still stands for it) and returns the
		 * entity - what a caller that only needs an entity asks for (stage C of
		 * docs/FeatureRebuild.md). */
		ECS::Entity CreateEntity(const std::string& p_name, const std::string& p_tag = "");
		void RemoveActor(ECS::Actor* p_target);
		/** Removes the entity from the scene and destroys the editor object behind it - what a
		 * consumer that only has an entity (the tree, a pick, a document) needs. Stage C of
		 * docs/FeatureRebuild.md: this is the door that has to work once there is no Actor.
		 * @return false when the scene does not know the entity. */
		bool RemoveEntity(ECS::Entity p_entity);
		/** Called once for every entity that leaves the scene, right after its rows are gone. The
		 * Moon side holds state keyed by entity that the engine cannot know about (the topology
		 * shape, stage C of docs/FeatureRebuild.md), and this is how it hears about a removal now
		 * that the editor object is no longer the owner of that state. */
		void SetEntityRemovedHook(std::function<void(ECS::Entity)> p_hook);

		void AddActor(ECS::Actor* p_target);
		bool DestroyActor(ECS::Actor& p_target);
		bool DelayDestroyActor(ECS::Actor& p_target);
		bool DelayDestroyActor(const std::vector<ECS::Actor*>& p_target);
		/** Defers the removal of an entity to the next frame: the caller may still be walking it
		 * (stage C of docs/FeatureRebuild.md - removal is the scene's, not an object's). */
		bool DelayDestroyEntity(ECS::Entity p_entity);
		bool DelayDestroyEntities(const std::vector<ECS::Entity>& p_entities);
		void CollectGarbages();
		ECS::Actor* FindActorByName(const std::string& p_name) const;
		ECS::Actor* FindActorByTag(const std::string& p_tag) const;
		/// The entity whose editor name is p_name, or a null entity. The name lives in the
		/// ManagerSet's info manager, which is what everything entity-first reads.
		ECS::Entity FindEntityByName(std::string_view p_name) const;
		ECS::Actor* FindActorByID(int64_t p_id) const;
		int64_t GetAvailableID();
		std::vector<std::reference_wrapper<ECS::Actor>> FindActorsByName(const std::string& p_name) const;
		std::vector<std::reference_wrapper<ECS::Actor>> FindActorsByTag(const std::string& p_tag) const;
		/// The active camera payload (a CameraManager row), or null. Not a component handle: the
		/// camera data is the manager's.
		::Rendering::Entities::Camera* FindMainCamera() const;

		/// The actors that exist, built from the entity list. The entity list is the truth; the
		/// editor objects are looked up per entity (stage C of docs/FeatureRebuild.md).
		std::vector<Core::ECS::Actor*> GetActors() const;
		/// The actor that owns an entity, or null. This is the bridge the editor and the
		/// renderer use while they still speak Actor*: the ECS side only knows entities.
		Core::ECS::Actor* GetActor(ECS::Entity p_entity) const;
		/// The actor whose entity index is p_index. The picking target carries the entity index
		/// (17 bits, see Ecs::GetEntityIndex) in its id pixel, so this is how a decoded pick goes
		/// back to the editor object; it is only meaningful together with the liveness of the
		/// entity, which the caller checks by using the actor it gets.
		Core::ECS::Actor* GetActorByEntityIndex(uint32_t p_index) const;
		/** The entity whose index is p_index - what a decoded pick names, without the editor object
		 * (stage C of docs/FeatureRebuild.md). A null entity when nothing live has that index. */
		ECS::Entity EntityOfEntityIndex(uint32_t p_index) const;
		/// The members, from the ECS scene's own table (Ecs/Scene.h). In creation order until
		/// something is removed: removal there is swap-with-last, so the order is not a
		/// contract.
		std::vector<ECS::Entity> const& GetEntities() const;


		/// The ECS storage: the managers live in the ManagerSet, not in the scene (an entity can
		/// be in several scenes and they must all see the same rows). It is owned by the engine.
		Ecs::ManagerSet& GetManagers() { return m_managers; }
		Ecs::ManagerSet const& GetManagers() const { return m_managers; }
		/// The transform storage (SoA columns). Actors are attached to it when they join the
		/// scene, detached when they leave it.
		ECS::TransformManager& GetTransformManager() { return m_managers.GetTransformManager(); }
		ECS::TransformManager const& GetTransformManager() const { return m_managers.GetTransformManager(); }
		/// SoA storage of the model renderer components (model pointer, bounds, frustum mode).
		ECS::RenderableManager& GetRenderableManager() { return m_managers.GetRenderableManager(); }
		ECS::RenderableManager const& GetRenderableManager() const { return m_managers.GetRenderableManager(); }
		/// Storage of the camera components (one Rendering::Entities::Camera per row).
		ECS::CameraManager& GetCameraManager() { return m_managers.GetCameraManager(); }
		ECS::CameraManager const& GetCameraManager() const { return m_managers.GetCameraManager(); }
		/// Storage of the light components (one Rendering::Entities::Light per row).
		ECS::LightManager& GetLightManager() { return m_managers.GetLightManager(); }
		ECS::LightManager const& GetLightManager() const { return m_managers.GetLightManager(); }
		/// Storage of the material renderer components (one MaterialRendererData per row).
		ECS::MaterialRendererManager& GetMaterialRendererManager() { return m_managers.GetMaterialManager(); }
		ECS::MaterialRendererManager const& GetMaterialRendererManager() const { return m_managers.GetMaterialManager(); }
		/// Storage of the reflection probe components (one ReflectionProbeData per row).
		ECS::ReflectionProbeManager& GetReflectionProbeManager() { return m_managers.GetReflectionProbeManager(); }
		ECS::ReflectionProbeManager const& GetReflectionProbeManager() const { return m_managers.GetReflectionProbeManager(); }
		/// Storage of the post-process stacks (one PostProcessStack per row). The passes read the
		/// rows, not a component handle.
		Ecs::PostProcessManager& GetPostProcessManager() { return m_managers.GetPostProcessManager(); }
		Ecs::PostProcessManager const& GetPostProcessManager() const { return m_managers.GetPostProcessManager(); }
		/// The editor-facing data of the entities: name, tag, active (one EntityInfo per row).
		/// This is what Actor's name/tag/active forward to; the render loops read it directly.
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
		void ForgetEntity(ECS::Entity p_entity);
	private:
		int64_t m_availableID = 1;
		bool m_isPlaying = false;
		/// Owns the component managers (Transform/Renderable/Light/Camera/Material). The scene
		/// itself only lists entities; the same entity can belong to several scenes.
		Ecs::ManagerSet& m_managers;
		/// The membership table: which entities belong to this scene. The component rows of
		/// those entities live in the managers (see Ecs/Scene.h), not here.
		Ecs::Scene m_ecsScene;
		/// entity -> the editor object, and the owner of those objects. There is no second list:
		/// GetActors() builds one from the entity list, and this table is what it looks the
		/// objects up in (stage C of docs/FeatureRebuild.md).
		std::unordered_map<ECS::Entity, ECS::Actor*, ECS::Entity::Hasher> m_actorByEntity;
		/// entity index -> actor, maintained with m_actorByEntity: the picking target stores the
		/// index (it has 24 bits, an entity id has 32), so decoding a pick resolves through this.
		std::unordered_map<uint32_t, ECS::Actor*> m_actorByEntityIndex;
		/// entity index -> entity: what a decoded pick actually names. Kept next to the actor table
		/// while the editor object is still around (stage C of docs/FeatureRebuild.md).
		std::unordered_map<uint32_t, ECS::Entity> m_entityByIndex;
		/// The entities whose removal was deferred to the next frame (the caller may still be walking
		/// them). Entities, not objects: removal is the scene's, not an object's.
		std::vector<ECS::Entity> m_delayEntities;
		std::unordered_map<int64_t, ECS::Actor*> m_actorIdMap;
		/** What the Moon side wants to hear about an entity leaving (see SetEntityRemovedHook). */
		std::function<void(ECS::Entity)> m_entityRemovedHook;
		BvhService*bvhService=nullptr;
		::Rendering::Geometry::bbox m_sceneBoundingBox;
	};
}