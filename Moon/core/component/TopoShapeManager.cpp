#include "core/component/TopoShapeManager.h"

namespace Part
{
	TopoShapeManager::~TopoShapeManager() noexcept
	{
		// row 0 is the reserved dummy row
		for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
		{
			delete At<0>(i);
		}
	}

	TopoShapeManager::Instance TopoShapeManager::Create(::Ecs::Entity e, TopoShapeData const& p_data)
	{
		if (TopoShapeData* existing = GetInstance(e) != 0 ? At<0>(GetInstance(e)) : nullptr)
		{
			*existing = p_data;
			return GetInstance(e);
		}

		Instance const i = mManager.addComponent(e);
		if (!i)
		{
			return 0;
		}

		At<0>(i) = new TopoShapeData(p_data);
		return i;
	}

	void TopoShapeManager::Destroy(::Ecs::Entity e) noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (!i)
		{
			return;
		}

		delete At<0>(i);
		At<0>(i) = nullptr;
		mManager.removeComponent(e);
	}

	void TopoShapeManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](::Ecs::Entity dead)
		{
			Destroy(dead);
		});
	}

	bool TopoShapeManager::HasComponent(::Ecs::Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	TopoShapeManager::Instance TopoShapeManager::GetInstance(::Ecs::Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t TopoShapeManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	::Ecs::Entity TopoShapeManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	::Ecs::Entity const* TopoShapeManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	TopoShapeData& TopoShapeManager::GetData(Instance i) const noexcept
	{
		return *At<0>(i);
	}
}
