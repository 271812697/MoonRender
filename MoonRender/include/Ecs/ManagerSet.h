#pragma once

// ManagerSet: the owner of the component managers, and the place entities are created.
//
// It is this layer's FEngine. It owns nothing but the managers - the component data itself
// lives in each manager's StructureOfArrays, in a buffer the manager's own allocator hands
// out; this object is what keeps those managers (and therefore their allocators) alive and
// what hands them out. It has no update loop and no state of its own: its only jobs are
//
//   1. owning the managers, and
//   2. being the one place an entity is destroyed (every row of it released, in the order
//      that keeps the payloads - which read the transform row - safe).
//
// It is process-level, not per-scene: scenes are only sets of entities (see Scene.h), and an
// entity can be in several of them. Core::Engine owns it in this project (the editor-facing
// entity lifecycle lives there), and a Scene holds a reference to it.
//
//   ManagerSet managers;
//   Entity e = managers.CreateEntityWithTransform();
//
//   Scene a(managers), b(managers);
//   a.AddEntity(e);
//   b.AddEntity(e);              // the same entity, in two scenes, one set of components
//
// The managers can also be created stand-alone (a test makes its own ManagerSet, so two
// tests never share rows).

#include <Ecs/Entity.h>
#include <Ecs/TransformManager.h>
#include <Ecs/RenderableManager.h>
#include <Ecs/LightManager.h>
#include <Ecs/CameraManager.h>
#include <Ecs/MaterialManager.h>
#include <Ecs/PostProcessManager.h>
#include <Ecs/ReflectionProbeManager.h>
#include <Ecs/EntityInfoManager.h>

namespace Ecs
{
	class ManagerSet
	{
	public:
		explicit ManagerSet(utils::EntityManager& p_entityManager = utils::EntityManager::get());
		~ManagerSet();

		ManagerSet(ManagerSet const&) = delete;
		ManagerSet& operator=(ManagerSet const&) = delete;

		/// Allocates an entity id. No components: the managers create the rows.
		Entity CreateEntity();

		/// Allocates an entity id and its transform row (the common case: something that is
		/// placed in space).
		Entity CreateEntityWithTransform();

		/// Destroys every component row of the entity, then the id.
		/// Scenes that still list the entity drop it on their next Gc() / RemoveEntity().
		void DestroyEntity(Entity e);

		/// Drops the component rows of entities that are no longer alive in the EntityManager.
		void Gc();

		utils::EntityManager& GetEntityManager() const noexcept { return m_entityManager; }

		// --- managers ----------------------------------------------------------------------

		TransformManager& GetTransformManager() noexcept { return m_transformManager; }
		TransformManager const& GetTransformManager() const noexcept { return m_transformManager; }

		RenderableManager& GetRenderableManager() noexcept { return m_renderableManager; }
		RenderableManager const& GetRenderableManager() const noexcept { return m_renderableManager; }

		LightManager& GetLightManager() noexcept { return m_lightManager; }
		LightManager const& GetLightManager() const noexcept { return m_lightManager; }

		CameraManager& GetCameraManager() noexcept { return m_cameraManager; }
		CameraManager const& GetCameraManager() const noexcept { return m_cameraManager; }

		MaterialManager& GetMaterialManager() noexcept { return m_materialManager; }
		MaterialManager const& GetMaterialManager() const noexcept { return m_materialManager; }

		PostProcessManager& GetPostProcessManager() noexcept { return m_postProcessManager; }
		PostProcessManager const& GetPostProcessManager() const noexcept { return m_postProcessManager; }

		ReflectionProbeManager& GetReflectionProbeManager() noexcept { return m_reflectionProbeManager; }
		ReflectionProbeManager const& GetReflectionProbeManager() const noexcept { return m_reflectionProbeManager; }

		/// The editor-facing data (name, tag, active). Not a component: every entity has it.
		EntityInfoManager& GetEntityInfoManager() noexcept { return m_entityInfoManager; }
		EntityInfoManager const& GetEntityInfoManager() const noexcept { return m_entityInfoManager; }

	private:
		utils::EntityManager& m_entityManager;

		TransformManager m_transformManager;
		RenderableManager m_renderableManager;
		LightManager m_lightManager;
		CameraManager m_cameraManager;
		MaterialManager m_materialManager;
		PostProcessManager m_postProcessManager;
		ReflectionProbeManager m_reflectionProbeManager;
		EntityInfoManager m_entityInfoManager;
	};
}
