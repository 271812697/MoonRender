#pragma once

// Engine: the owner of the ECS storage and the entity lifecycle.
//
// This is the project's FEngine: it owns the Ecs::ManagerSet and is the place an entity is
// created and destroyed. A scene is only a set of entities (Ecs::Scene); it adds and removes
// membership, and never creates or destroys the entity itself.
//
//   Core::Engine engine;
//   Ecs::Scene scene(engine.GetManagers());
//
//   Ecs::Entity e = engine.CreateEntity("Wall", "Geometry"); // id + transform row + info row
//   scene.AddEntity(e);
//
//   scene.RemoveEntity(e);                                    // membership only
//   engine.DestroyEntity(e);                                 // every row, then the id
//
// Entities can belong to several scenes: the rows live in the engine's managers, the scenes
// only list which ids they contain. DestroyEntity therefore does not touch any scene (the scene
// drops the dead member on its next Gc(); HasEntity already reports false).

#include <Ecs/Entity.h>
#include <Ecs/ManagerSet.h>

#include <cstdint>
#include <functional>
#include <string_view>
#include <vector>

namespace Core
{
	class Engine
	{
	public:
		explicit Engine(utils::EntityManager& p_entityManager = utils::EntityManager::get());
		~Engine();

		Engine(Engine const&) = delete;
		Engine& operator=(Engine const&) = delete;

		// --- entity lifecycle ------------------------------------------------------------

		/// Allocates an entity id. No component rows are made.
		Ecs::Entity CreateEntity();

		/// Allocates an entity id and its transform row (the common case: something placed
		/// in space).
		Ecs::Entity CreateEntityWithTransform();

		/** Creates an engine entity: an id, a transform row and the editor-facing info row
		 * (name, tag, active). p_name empty means "the next available number".
		 *
		 * The entity is not added to any scene; the caller adds it where it belongs. */
		Ecs::Entity CreateEntity(std::string_view p_name, std::string_view p_tag = std::string_view{});

		/// Destroys every component row of the entity, then its id. Its transform children
		/// become root nodes and stay alive (Filament's destroy semantics). The zone-removal
		/// hook, when set, runs after the rows are gone.
		void DestroyEntity(Ecs::Entity p_entity);

		/// Destroys p_entity and every entity under it in the transform hierarchy. Same
		/// semantics as DestroyEntity for each; the children are collected before the first row
		/// goes.
		void DestroyEntityTree(Ecs::Entity p_entity);

		/// Queues the entity for a tree destroy on the next Update(). Used when the caller
		/// may still be walking the scene.
		void DelayDestroyEntity(Ecs::Entity p_entity);
		void DelayDestroyEntities(std::vector<Ecs::Entity> const& p_entities);

		/// Servicing of the deferred destroys. Systems that tick the editor call this once per
		/// frame (see SceneView::Update); p_deltaTime is accepted for the call sites of the old
		/// Scene::Update and is otherwise unused.
		void Update(float p_deltaTime = 0.0f);

		/// Lets the managers drop rows whose entity died through the EntityManager directly.
		void Gc();

		/// Called once for every entity this engine destroys, right after its rows are gone.
		void SetEntityRemovedHook(std::function<void(Ecs::Entity)> p_hook);

		// --- managers ----------------------------------------------------------------------

		Ecs::ManagerSet& GetManagers() noexcept { return m_managers; }
		Ecs::ManagerSet const& GetManagers() const noexcept { return m_managers; }

		utils::EntityManager& GetEntityManager() noexcept { return m_managers.GetEntityManager(); }
		utils::EntityManager const& GetEntityManager() const noexcept { return m_managers.GetEntityManager(); }

		Ecs::TransformManager& GetTransformManager() noexcept { return m_managers.GetTransformManager(); }
		Ecs::TransformManager const& GetTransformManager() const noexcept { return m_managers.GetTransformManager(); }

		Ecs::RenderableManager& GetRenderableManager() noexcept { return m_managers.GetRenderableManager(); }
		Ecs::RenderableManager const& GetRenderableManager() const noexcept { return m_managers.GetRenderableManager(); }

		Ecs::LightManager& GetLightManager() noexcept { return m_managers.GetLightManager(); }
		Ecs::LightManager const& GetLightManager() const noexcept { return m_managers.GetLightManager(); }

		Ecs::CameraManager& GetCameraManager() noexcept { return m_managers.GetCameraManager(); }
		Ecs::CameraManager const& GetCameraManager() const noexcept { return m_managers.GetCameraManager(); }

		Ecs::MaterialManager& GetMaterialManager() noexcept { return m_managers.GetMaterialManager(); }
		Ecs::MaterialManager const& GetMaterialManager() const noexcept { return m_managers.GetMaterialManager(); }

		Ecs::PostProcessManager& GetPostProcessManager() noexcept { return m_managers.GetPostProcessManager(); }
		Ecs::PostProcessManager const& GetPostProcessManager() const noexcept { return m_managers.GetPostProcessManager(); }

		Ecs::ReflectionProbeManager& GetReflectionProbeManager() noexcept { return m_managers.GetReflectionProbeManager(); }
		Ecs::ReflectionProbeManager const& GetReflectionProbeManager() const noexcept { return m_managers.GetReflectionProbeManager(); }

		Ecs::EntityInfoManager& GetEntityInfoManager() noexcept { return m_managers.GetEntityInfoManager(); }
		Ecs::EntityInfoManager const& GetEntityInfoManager() const noexcept { return m_managers.GetEntityInfoManager(); }

	private:
		void NotifyRemoved(Ecs::Entity p_entity);

		Ecs::ManagerSet m_managers;
		std::vector<Ecs::Entity> m_delayEntities;
		std::function<void(Ecs::Entity)> m_entityRemovedHook;
		uint64_t m_nextDefaultName = 1;
	};
}
