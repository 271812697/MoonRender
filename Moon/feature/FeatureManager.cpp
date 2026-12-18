#include "feature/FeatureManager.h"

namespace MOON
{
	void FeatureManager::Attach(::Ecs::Entity p_entity, Geometry::FeatureHandle p_feature)
	{
		if (p_entity.isNull() || !p_feature)
		{
			if (!p_entity.isNull())
			{
				Detach(p_entity);
			}
			return;
		}
		Detach(p_entity);
		Instance const instance = mManager.addComponent(p_entity);
		if (instance != 0)
		{
			At<0>(instance) = p_feature;
		}
	}

	void FeatureManager::Detach(::Ecs::Entity p_entity) noexcept
	{
		if (p_entity.isNull())
		{
			return;
		}
		if (mManager.hasComponent(p_entity))
		{
			mManager.removeComponent(p_entity);
		}
	}

	Geometry::FeatureHandle FeatureManager::FindHandle(::Ecs::Entity p_entity) const noexcept
	{
		Instance const instance = mManager.getInstance(p_entity);
		return instance != 0 ? At<0>(instance) : Geometry::FeatureHandle{};
	}

	::Ecs::Entity FeatureManager::FindEntity(Geometry::FeatureHandle p_feature) const noexcept
	{
		if (!p_feature)
		{
			return {};
		}
		const Instance count = static_cast<Instance>(mManager.getComponentCount());
		for (Instance instance = 1; instance <= count; ++instance)
		{
			if (At<0>(instance) == p_feature)
			{
				return mManager.getEntity(instance);
			}
		}
		return {};
	}

	bool FeatureManager::HasComponent(::Ecs::Entity p_entity) const noexcept
	{
		return mManager.hasComponent(p_entity);
	}

	FeatureManager::Instance FeatureManager::GetInstance(::Ecs::Entity p_entity) const noexcept
	{
		return mManager.getInstance(p_entity);
	}

	size_t FeatureManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	::Ecs::Entity FeatureManager::GetEntity(Instance p_instance) const noexcept
	{
		return mManager.getEntity(p_instance);
	}

	::Ecs::Entity const* FeatureManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	Geometry::FeatureHandle FeatureManager::GetHandle(Instance p_instance) const noexcept
	{
		return p_instance != 0 ? At<0>(p_instance) : Geometry::FeatureHandle{};
	}

	void FeatureManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](::Ecs::Entity dead)
		{
			Detach(dead);
		});
	}
}
