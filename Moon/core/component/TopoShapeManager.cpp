#include "core/component/TopoShapeManager.h"

#include <memory>

namespace MOON
{
	namespace
	{
		constexpr size_t SHAPE = 0;
	}

	TopoShapeManager::~TopoShapeManager() noexcept
	{
		for (Instance i = 1; i <= static_cast<Instance>(mManager.getComponentCount()); ++i)
		{
			delete At<SHAPE>(i);
			At<SHAPE>(i) = nullptr;
		}
	}

	CTopoShape* TopoShapeManager::Attach(::Ecs::Entity p_entity, Part::TopoShape p_shape)
	{
		if (p_entity.isNull())
		{
			return nullptr;
		}
		if (CTopoShape* existing = Find(p_entity))
		{
			existing->Replace(std::move(p_shape));
			return existing;
		}

		// The component is large and TopoShape is not cheaply movable, so allocate it before
		// taking a row and let the manager own a stable pointer.
		std::unique_ptr<CTopoShape> component = std::make_unique<CTopoShape>();
		component->Replace(std::move(p_shape));
		Instance const instance = mManager.addComponent(p_entity);
		if (instance == 0)
		{
			return nullptr;
		}
		At<SHAPE>(instance) = component.release();
		return At<SHAPE>(instance);
	}

	bool TopoShapeManager::ReplaceShape(::Ecs::Entity p_entity, Part::TopoShape p_shape)
	{
		CTopoShape* component = Find(p_entity);
		if (component == nullptr)
		{
			return false;
		}
		component->Replace(std::move(p_shape));
		return true;
	}

	void TopoShapeManager::Remove(::Ecs::Entity p_entity) noexcept
	{
		if (p_entity.isNull())
		{
			return;
		}
		Instance const instance = mManager.getInstance(p_entity);
		if (instance == 0)
		{
			return;
		}
		delete At<SHAPE>(instance);
		At<SHAPE>(instance) = nullptr;
		// Swap-with-last: the row moving into this slot keeps its own component pointer.
		mManager.removeComponent(p_entity);
	}

	CTopoShape* TopoShapeManager::Find(::Ecs::Entity p_entity) noexcept
	{
		Instance const instance = mManager.getInstance(p_entity);
		return instance != 0 ? At<SHAPE>(instance) : nullptr;
	}

	CTopoShape const* TopoShapeManager::Find(::Ecs::Entity p_entity) const noexcept
	{
		Instance const instance = mManager.getInstance(p_entity);
		return instance != 0 ? At<SHAPE>(instance) : nullptr;
	}

	bool TopoShapeManager::HasComponent(::Ecs::Entity p_entity) const noexcept
	{
		return mManager.hasComponent(p_entity);
	}

	TopoShapeManager::Instance TopoShapeManager::GetInstance(::Ecs::Entity p_entity) const noexcept
	{
		return mManager.getInstance(p_entity);
	}

	CTopoShape* TopoShapeManager::Get(Instance p_instance) noexcept
	{
		return p_instance != 0 ? At<SHAPE>(p_instance) : nullptr;
	}

	CTopoShape const* TopoShapeManager::Get(Instance p_instance) const noexcept
	{
		return p_instance != 0 ? At<SHAPE>(p_instance) : nullptr;
	}

	void TopoShapeManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](::Ecs::Entity dead)
		{
			Remove(dead);
		});
	}
}
