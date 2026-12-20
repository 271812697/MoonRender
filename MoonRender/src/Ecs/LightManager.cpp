#include "Ecs/LightManager.h"

#include <utils/debug.h>

namespace Ecs
{
	namespace
	{
		constexpr size_t LIGHT = 0;
	}

	LightManager::~LightManager() noexcept
	{
		for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
		{
			delete At<LIGHT>(i);
		}
	}

	void LightManager::Create(Entity e, TransformManager& p_transforms)
	{
		if (UTILS_UNLIKELY(mManager.hasComponent(e)))
		{
			Destroy(e);
		}

		Instance const i = mManager.addComponent(e);
		if (i)
		{
			At<LIGHT>(i) = new Slot(p_transforms, e);
		}
	}

	void LightManager::Destroy(Entity e) noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (!i)
		{
			return;
		}

		delete At<LIGHT>(i);
		At<LIGHT>(i) = nullptr;

		// swap-with-last: the row that moves in keeps its own slot pointer
		mManager.removeComponent(e);
	}

	void LightManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](Entity dead)
		{
			Destroy(dead);
		});
	}
	bool LightManager::HasComponent(Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	LightManager::Instance LightManager::GetInstance(Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t LightManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	Entity LightManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	Entity const* LightManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	::Rendering::Entities::Light& LightManager::GetLight(Instance i) noexcept
	{
		return At<LIGHT>(i)->light;
	}

	::Rendering::Entities::Light const& LightManager::GetLight(Instance i) const noexcept
	{
		return At<LIGHT>(i)->light;
	}

	LightManager::Slot& LightManager::GetSlot(Instance i) noexcept
	{
		return *At<LIGHT>(i);
	}

	LightManager::Slot const& LightManager::GetSlot(Instance i) const noexcept
	{
		return *At<LIGHT>(i);
	}
}
