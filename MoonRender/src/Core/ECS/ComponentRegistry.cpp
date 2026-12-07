#include "Core/ECS/ComponentRegistry.h"

namespace Core::ECS
{
	void ComponentRegistry::AttachComponents(utils::Entity p_entity, Core::SceneSystem::Scene& p_scene)
	{
		for (IComponentStore* store : m_componentStoreOrder)
		{
			store->Attach(p_entity, p_scene);
		}
	}

	void ComponentRegistry::DetachComponents(utils::Entity p_entity)
	{
		for (IComponentStore* store : m_componentStoreOrder)
		{
			store->Detach(p_entity);
		}
	}

	void ComponentRegistry::DestroyComponents(utils::Entity p_entity)
	{
		for (IComponentStore* store : m_componentStoreOrder)
		{
			store->Destroy(p_entity);
		}
	}
}
