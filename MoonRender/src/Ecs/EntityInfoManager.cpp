#include "Ecs/EntityInfoManager.h"

#include <utils/debug.h>

namespace Ecs
{
	namespace
	{
		constexpr size_t INFO = 0;

		std::string const& EmptyString() noexcept
		{
			static std::string const empty;
			return empty;
		}
	}

	EntityInfoManager::EntityInfoManager(TransformManager& p_transforms) noexcept
		: m_transforms(&p_transforms)
	{
	}

	EntityInfoManager::~EntityInfoManager() noexcept
	{
		for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
		{
			delete At<INFO>(i);
		}
	}

	void EntityInfoManager::Create(Entity e, std::string_view p_name, std::string_view p_tag, bool p_activeSelf)
	{
		if (UTILS_UNLIKELY(mManager.hasComponent(e)))
		{
			Destroy(e);
		}

		Instance const i = mManager.addComponent(e);
		if (i)
		{
			At<INFO>(i) = new EntityInfo{ std::string(p_name), std::string(p_tag), p_activeSelf };
		}
	}

	void EntityInfoManager::Destroy(Entity e) noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (!i)
		{
			return;
		}

		delete At<INFO>(i);
		At<INFO>(i) = nullptr;

		// swap-with-last: the row that moves in keeps its own info pointer
		mManager.removeComponent(e);
	}

	void EntityInfoManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](Entity dead)
		{
			Destroy(dead);
		});
	}

	bool EntityInfoManager::HasComponent(Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	EntityInfoManager::Instance EntityInfoManager::GetInstance(Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t EntityInfoManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	Entity EntityInfoManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	Entity const* EntityInfoManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	EntityInfo& EntityInfoManager::Get(Instance i) const noexcept
	{
		return *At<INFO>(i);
	}

	std::string const& EntityInfoManager::GetName(Entity e) const noexcept
	{
		Instance const i = mManager.getInstance(e);
		return i ? At<INFO>(i)->name : EmptyString();
	}

	std::string const& EntityInfoManager::GetTag(Entity e) const noexcept
	{
		Instance const i = mManager.getInstance(e);
		return i ? At<INFO>(i)->tag : EmptyString();
	}

	void EntityInfoManager::SetName(Entity e, std::string_view p_name)
	{
		Instance const i = mManager.getInstance(e);
		if (i)
		{
			At<INFO>(i)->name = p_name;
		}
	}

	void EntityInfoManager::SetTag(Entity e, std::string_view p_tag)
	{
		Instance const i = mManager.getInstance(e);
		if (i)
		{
			At<INFO>(i)->tag = p_tag;
		}
	}

	bool EntityInfoManager::IsActiveSelf(Entity e) const noexcept
	{
		Instance const i = mManager.getInstance(e);
		return i ? At<INFO>(i)->activeSelf : true;
	}

	void EntityInfoManager::SetActiveSelf(Entity e, bool p_activeSelf) noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (i)
		{
			At<INFO>(i)->activeSelf = p_activeSelf;
		}
	}

	bool EntityInfoManager::IsActive(Entity e) const noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (!i)
		{
			return true; // not tracked here: nothing to suppress
		}
		if (!At<INFO>(i)->activeSelf)
		{
			return false;
		}

		// The transform hierarchy is the parent chain everything else already walks. A parent
		// without an info row (an entity from another scene, a helper) cannot be inactive.
		TransformManager::Instance transform = m_transforms->GetInstance(e);
		while (transform != 0)
		{
			TransformManager::Instance const parent = m_transforms->GetParent(transform);
			if (parent == 0)
			{
				break;
			}

			Instance const parentInfo = mManager.getInstance(m_transforms->GetEntity(parent));
			if (parentInfo != 0 && !At<INFO>(parentInfo)->activeSelf)
			{
				return false;
			}

			transform = parent;
		}

		return true;
	}
}
