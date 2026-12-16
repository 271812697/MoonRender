#pragma once

// CameraManager: the camera components of the new ECS.
//
// A camera is a heavy payload (matrices, frustum, cached state) that reads its pose through
// Rendering::Entities::ITransform, so the row holds a pointer and the manager owns one Slot per
// row: the slot owns the Camera and the TransformRef that connects it to the entity's transform
// column. Entity -> Instance still comes from utils::SingleInstanceComponentManager.
//
//   Ecs::Entity e = scene.CreateEntity();
//   scene.GetManagers().GetCameraManager().Create(e);
//   scene.GetManagers().GetCameraManager().GetCamera(instance).CacheViewMatrix();

#include <Ecs/Entity.h>
#include <Ecs/TransformManager.h>
#include <Ecs/TransformRef.h>

#include <utils/SingleInstanceComponentManager.h>

#include <Rendering/Entities/Camera.h>

#include <cstddef>

namespace Ecs
{
	class CameraManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		/// One camera row.
		struct Slot
		{
			Slot(TransformManager& p_transforms, Entity p_entity)
				: transformRef(p_transforms, p_entity)
				, camera(transformRef)
			{
			}

			TransformRef transformRef;
			::Rendering::Entities::Camera camera;
		};

		CameraManager() noexcept = default;
		~CameraManager() noexcept;

		CameraManager(CameraManager const&) = delete;
		CameraManager& operator=(CameraManager const&) = delete;

		/// Creates the camera row for an entity (no-op when it already has one).
		void Create(Entity e, TransformManager& p_transforms);
		void Destroy(Entity e) noexcept;

		/// Drops the rows of entities that are no longer alive in the EntityManager ("destroyed"
		/// outside the scene). Same shape as filament's managers.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

		bool HasComponent(Entity e) const noexcept;
		Instance GetInstance(Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		Entity GetEntity(Instance i) const noexcept;
		Entity const* GetEntities() const noexcept;

		::Rendering::Entities::Camera& GetCamera(Instance i) const noexcept;
		Slot& GetSlot(Instance i) noexcept;
		Slot const& GetSlot(Instance i) const noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<Slot*>;

		struct Sim : public Base
		{
			using Base::gc;
			typename Base::SoA& GetSoA() { return mData; }
			typename Base::SoA const& GetSoA() const { return mData; }
		};

		template<size_t E>
		decltype(auto) At(Instance i) noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		template<size_t E>
		decltype(auto) At(Instance i) const noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		Sim mManager;
	};
}
