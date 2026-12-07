#include "Ecs/MaterialManager.h"

#include <utils/debug.h>

namespace Ecs
{
	namespace
	{
		constexpr size_t DATA = 0;
	}

	MaterialManager::MaterialManager() noexcept = default;

	MaterialManager::~MaterialManager() noexcept
	{
		for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
		{
			delete At<DATA>(i);
		}
	}

	void MaterialManager::Create(utils::Entity e)
	{
		if (UTILS_UNLIKELY(mManager.hasComponent(e)))
		{
			Destroy(e);
		}

		Instance const i = mManager.addComponent(e);
		if (i)
		{
			At<DATA>(i) = new MaterialData();
		}
	}

	void MaterialManager::Destroy(utils::Entity e) noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (!i)
		{
			return;
		}

		delete At<DATA>(i);
		At<DATA>(i) = nullptr;

		mManager.removeComponent(e);
	}

	void MaterialManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](utils::Entity dead)
		{
			Destroy(dead);
		});
	}
	bool MaterialManager::HasComponent(utils::Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	MaterialManager::Instance MaterialManager::GetInstance(utils::Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t MaterialManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	utils::Entity MaterialManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	utils::Entity const* MaterialManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	MaterialData& MaterialManager::Get(Instance i) const noexcept
	{
		return *At<DATA>(i);
	}
}
