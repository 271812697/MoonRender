#include <Core/Engine.h>

#include <Ecs/TransformManager.h>

#include <string>
#include <utility>

namespace
{
	/// Collects p_entity's transform subtree in parent-before-child order. All rows are still
	/// alive here; the caller destroys them afterwards, using the entity ids (never instances,
	/// which move).
	void CollectSubtree(Ecs::TransformManager& p_transforms,
			Ecs::TransformManager::Instance p_instance, std::vector<Ecs::Entity>& p_entities)
	{
		if (p_instance == 0)
		{
			return;
		}
		p_entities.push_back(p_transforms.GetEntity(p_instance));

		size_t const count = p_transforms.GetChildCount(p_instance);
		if (count == 0)
		{
			return;
		}
		std::vector<Ecs::Entity> children(count);
		children.resize(p_transforms.GetChildren(p_instance, children.data(), count));
		for (Ecs::Entity const child : children)
		{
			CollectSubtree(p_transforms, p_transforms.GetInstance(child), p_entities);
		}
	}
}

Core::Engine::Engine(utils::EntityManager& p_entityManager)
	: m_managers(p_entityManager)
{
}

Core::Engine::~Engine() = default;

Ecs::Entity Core::Engine::CreateEntity()
{
	return m_managers.CreateEntity();
}

Ecs::Entity Core::Engine::CreateEntityWithTransform()
{
	return m_managers.CreateEntityWithTransform();
}

Ecs::Entity Core::Engine::CreateEntity(std::string_view p_name, std::string_view p_tag)
{
	Ecs::Entity const entity = m_managers.CreateEntityWithTransform();

	// The name defaults to the creation order, the way the editor's object used to name itself:
	// a nameless node in the tree is worse than a number.
	++m_nextDefaultName;
	std::string const name = !p_name.empty() ? std::string(p_name) : std::to_string(m_nextDefaultName);
	m_managers.GetEntityInfoManager().Create(entity, name, p_tag, true);
	return entity;
}

void Core::Engine::DestroyEntity(Ecs::Entity p_entity)
{
	if (!Ecs::IsAlive(p_entity))
	{
		return;
	}
	m_managers.DestroyEntity(p_entity);
	NotifyRemoved(p_entity);
}

void Core::Engine::DestroyEntityTree(Ecs::Entity p_entity)
{
	if (p_entity.isNull())
	{
		return;
	}

	std::vector<Ecs::Entity> entities;
	Ecs::TransformManager& transforms = m_managers.GetTransformManager();
	Ecs::TransformManager::Instance const instance = transforms.GetInstance(p_entity);
	if (instance != 0)
	{
		CollectSubtree(transforms, instance, entities);
	}
	else
	{
		entities.push_back(p_entity);
	}

	for (Ecs::Entity const entity : entities)
	{
		DestroyEntity(entity);
	}
}

void Core::Engine::DelayDestroyEntity(Ecs::Entity p_entity)
{
	if (!p_entity.isNull())
	{
		m_delayEntities.push_back(p_entity);
	}
}

void Core::Engine::DelayDestroyEntities(std::vector<Ecs::Entity> const& p_entities)
{
	m_delayEntities.insert(m_delayEntities.end(), p_entities.begin(), p_entities.end());
}

void Core::Engine::Update(float p_deltaTime)
{
	(void)p_deltaTime;
	std::vector<Ecs::Entity> const pending = std::move(m_delayEntities);
	m_delayEntities.clear();
	for (Ecs::Entity const entity : pending)
	{
		DestroyEntityTree(entity);
	}
}

void Core::Engine::Gc()
{
	m_managers.Gc();
}

void Core::Engine::SetEntityRemovedHook(std::function<void(Ecs::Entity)> p_hook)
{
	m_entityRemovedHook = std::move(p_hook);
}

void Core::Engine::NotifyRemoved(Ecs::Entity p_entity)
{
	if (m_entityRemovedHook)
	{
		m_entityRemovedHook(p_entity);
	}
}
