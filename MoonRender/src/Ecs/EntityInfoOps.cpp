#include <Ecs/EntityInfoOps.h>

#include <Ecs/EntityInfoManager.h>
#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>

#include <vector>

namespace Ecs
{
	std::string NameOf(Scene const& p_scene, Entity p_entity)
	{
		if (p_entity.isNull())
		{
			return {};
		}
		EntityInfoManager const& infos = p_scene.GetManagers().GetEntityInfoManager();
		if (!infos.HasComponent(p_entity))
		{
			return {};
		}
		return infos.Get(infos.GetInstance(p_entity)).name;
	}

	std::string TagOf(Scene const& p_scene, Entity p_entity)
	{
		if (p_entity.isNull())
		{
			return {};
		}
		EntityInfoManager const& infos = p_scene.GetManagers().GetEntityInfoManager();
		if (!infos.HasComponent(p_entity))
		{
			return {};
		}
		return infos.Get(infos.GetInstance(p_entity)).tag;
	}

	Entity ChildEntityByName(Scene const& p_scene, Entity p_entity, const char* p_name)
	{
		if (p_entity.isNull() || p_name == nullptr)
		{
			return {};
		}
		EntityInfoManager const& infos = p_scene.GetManagers().GetEntityInfoManager();
		for (Entity const child : ChildrenOf(p_scene, p_entity))
		{
			if (infos.HasComponent(child) && infos.Get(infos.GetInstance(child)).name == p_name)
			{
				return child;
			}
		}
		return {};
	}

	Entity ParentOf(Scene const& p_scene, Entity p_entity)
	{
		if (p_entity.isNull())
		{
			return {};
		}
		TransformManager const& transforms = p_scene.GetManagers().GetTransformManager();
		TransformManager::Instance const instance = transforms.GetInstance(p_entity);
		if (instance == 0)
		{
			return {};
		}
		TransformManager::Instance const parent = transforms.GetParent(instance);
		return parent != 0 ? transforms.GetEntity(parent) : Entity{};
	}

	std::vector<Entity> ChildrenOf(Scene const& p_scene, Entity p_entity)
	{
		std::vector<Entity> children;
		if (p_entity.isNull())
		{
			return children;
		}
		TransformManager const& transforms = p_scene.GetManagers().GetTransformManager();
		TransformManager::Instance const instance = transforms.GetInstance(p_entity);
		if (instance == 0)
		{
			return children;
		}
		size_t const count = transforms.GetChildCount(instance);
		if (count == 0)
		{
			return children;
		}
		children.resize(count);
		children.resize(transforms.GetChildren(instance, children.data(), count));
		return children;
	}

	void SetParent(Scene& p_scene, Entity p_child, Entity p_parent)
	{
		if (p_child.isNull())
		{
			return;
		}
		TransformManager& transforms = p_scene.GetManagers().GetTransformManager();
		TransformManager::Instance const child = transforms.GetInstance(p_child);
		TransformManager::Instance const parent =
			p_parent.isNull() ? 0 : transforms.GetInstance(p_parent);
		if (child != 0)
		{
			transforms.SetParent(child, parent);
		}
	}

	void SetActiveRecursive(Scene& p_scene, Entity p_entity, bool p_active)
	{
		EntityInfoManager& infos = p_scene.GetManagers().GetEntityInfoManager();
		TransformManager& transforms = p_scene.GetManagers().GetTransformManager();

		std::vector<Entity> stack;
		std::vector<Entity> children;
		stack.push_back(p_entity);
		while (!stack.empty())
		{
			Entity const current = stack.back();
			stack.pop_back();
			if (current.isNull())
			{
				continue;
			}
			if (infos.HasComponent(current))
			{
				infos.SetActiveSelf(current, p_active);
			}

			TransformManager::Instance const instance = transforms.GetInstance(current);
			if (instance == 0)
			{
				continue;
			}
			size_t const count = transforms.GetChildCount(instance);
			if (count == 0)
			{
				continue;
			}
			children.resize(count);
			size_t const written = transforms.GetChildren(instance, children.data(), count);
			for (size_t i = 0; i < written; ++i)
			{
				stack.push_back(children[i]);
			}
		}
	}
}
