#include "Ecs/CameraManager.h"

#include <utils/debug.h>

namespace Ecs
{
	namespace
	{
		constexpr size_t CAMERA = 0;
	}

	CameraManager::~CameraManager() noexcept
	{
		for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
		{
			delete At<CAMERA>(i);
		}
	}

	void CameraManager::Create(Entity e, TransformManager& p_transforms)
	{
		if (UTILS_UNLIKELY(mManager.hasComponent(e)))
		{
			Destroy(e);
		}

		Instance const i = mManager.addComponent(e);
		if (i)
		{
			At<CAMERA>(i) = new Slot(p_transforms, e);
		}
	}

	void CameraManager::Destroy(Entity e) noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (!i)
		{
			return;
		}

		delete At<CAMERA>(i);
		At<CAMERA>(i) = nullptr;

		// swap-with-last: the row that moves in keeps its own slot pointer
		mManager.removeComponent(e);
	}

	void CameraManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](Entity dead)
		{
			Destroy(dead);
		});
	}
	bool CameraManager::HasComponent(Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	CameraManager::Instance CameraManager::GetInstance(Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t CameraManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	Entity CameraManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	Entity const* CameraManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	::Rendering::Entities::Camera& CameraManager::GetCamera(Instance i) const noexcept
	{
		return At<CAMERA>(i)->camera;
	}

	CameraManager::Slot& CameraManager::GetSlot(Instance i) noexcept
	{
		return *At<CAMERA>(i);
	}

	CameraManager::Slot const& CameraManager::GetSlot(Instance i) const noexcept
	{
		return *At<CAMERA>(i);
	}
}
