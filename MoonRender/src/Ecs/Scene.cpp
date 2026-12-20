#include "Ecs/Scene.h"

namespace Ecs
{
	Scene::Scene(ManagerSet& p_managers)
		: m_managers(p_managers)
	{
	}

	void Scene::AddEntity(Entity e)
	{
		if (!IsAlive(e) || m_entityIndex.find(e) != m_entityIndex.end())
		{
			return;
		}

		m_entityIndex.emplace(e, m_entities.size());
		m_entities.push_back(e);
	}

	void Scene::RemoveEntity(Entity e)
	{
		auto const found = m_entityIndex.find(e);
		if (found == m_entityIndex.end())
		{
			return;
		}

		// swap-with-last: O(1), the order of m_entities is not part of the contract
		size_t const index = found->second;
		Entity const last = m_entities.back();
		m_entities[index] = last;
		m_entityIndex[last] = index;
		m_entities.pop_back();
		m_entityIndex.erase(e);
	}

	bool Scene::HasEntity(Entity e) const noexcept
	{
		return IsAlive(e) && m_entityIndex.find(e) != m_entityIndex.end();
	}

	Entity Scene::FindEntityByName(std::string_view p_name) const
	{
		EntityInfoManager const& infos = m_managers.GetEntityInfoManager();
		for (Entity const entity : m_entities)
		{
			if (infos.HasComponent(entity) && std::string_view(infos.GetName(entity)) == p_name)
			{
				return entity;
			}
		}
		return {};
	}

	Entity Scene::FindEntityByTag(std::string_view p_tag) const
	{
		EntityInfoManager const& infos = m_managers.GetEntityInfoManager();
		for (Entity const entity : m_entities)
		{
			if (infos.HasComponent(entity) && std::string_view(infos.GetTag(entity)) == p_tag)
			{
				return entity;
			}
		}
		return {};
	}

	::Rendering::Entities::Camera* Scene::FindMainCamera() const
	{
		CameraManager const& cameras = m_managers.GetCameraManager();
		EntityInfoManager const& infos = m_managers.GetEntityInfoManager();
		for (Entity const entity : m_entities)
		{
			CameraManager::Instance const instance = cameras.GetInstance(entity);
			if (instance != 0 && infos.IsActive(entity))
			{
				return &cameras.GetCamera(instance);
			}
		}
		return nullptr;
	}

	Entity Scene::EntityOfEntityIndex(uint32_t p_index) const
	{
		for (Entity const entity : m_entities)
		{
			if (IsAlive(entity) && GetEntityIndex(entity) == p_index)
			{
				return entity;
			}
		}
		return {};
	}

	void Scene::Gc()
	{
		for (size_t i = 0; i < m_entities.size();)
		{
			Entity const e = m_entities[i];
			if (IsAlive(e))
			{
				++i;
				continue;
			}

			Entity const last = m_entities.back();
			m_entities[i] = last;
			m_entityIndex[last] = i;
			m_entities.pop_back();
			m_entityIndex.erase(e);
		}
	}

	void Scene::Clear()
	{
		m_entities.clear();
		m_entityIndex.clear();
	}
}
