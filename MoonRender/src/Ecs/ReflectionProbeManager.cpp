#include "Ecs/ReflectionProbeManager.h"

#include <utils/debug.h>

namespace Ecs
{
	namespace
	{
		constexpr size_t PROBE = 0;
	}

	ReflectionProbeManager::~ReflectionProbeManager() noexcept
	{
		for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
		{
			delete At<PROBE>(i);
		}
	}

	void ReflectionProbeManager::Create(Entity e)
	{
		if (UTILS_UNLIKELY(mManager.hasComponent(e)))
		{
			Destroy(e);
		}

		Instance const i = mManager.addComponent(e);
		if (i)
		{
			At<PROBE>(i) = new ReflectionProbeData();
		}
	}

	void ReflectionProbeManager::Destroy(Entity e) noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (!i)
		{
			return;
		}

		delete At<PROBE>(i);
		At<PROBE>(i) = nullptr;

		// swap-with-last: the row that moves in keeps its own probe pointer
		mManager.removeComponent(e);
	}

	void ReflectionProbeManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](Entity dead)
		{
			Destroy(dead);
		});
	}

	bool ReflectionProbeManager::HasComponent(Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	ReflectionProbeManager::Instance ReflectionProbeManager::GetInstance(Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t ReflectionProbeManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	Entity ReflectionProbeManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	Entity const* ReflectionProbeManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	ReflectionProbeData& ReflectionProbeManager::GetData(Instance i) const noexcept
	{
		return *At<PROBE>(i);
	}
}
