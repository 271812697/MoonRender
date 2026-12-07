#include "Ecs/PostProcessManager.h"

#include <utils/debug.h>

namespace Ecs
{
	namespace
	{
		constexpr size_t STACK = 0;
	}

	PostProcessManager::~PostProcessManager() noexcept
	{
		for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
		{
			delete At<STACK>(i);
		}
	}

	void PostProcessManager::Create(Entity e)
	{
		if (UTILS_UNLIKELY(mManager.hasComponent(e)))
		{
			Destroy(e);
		}

		Instance const i = mManager.addComponent(e);
		if (i)
		{
			At<STACK>(i) = new ::Core::Rendering::PostProcess::PostProcessStack();
		}
	}

	void PostProcessManager::Destroy(Entity e) noexcept
	{
		Instance const i = mManager.getInstance(e);
		if (!i)
		{
			return;
		}

		delete At<STACK>(i);
		At<STACK>(i) = nullptr;

		// swap-with-last: the row that moves in keeps its own stack pointer
		mManager.removeComponent(e);
	}

	void PostProcessManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](Entity dead)
		{
			Destroy(dead);
		});
	}

	bool PostProcessManager::HasComponent(Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	PostProcessManager::Instance PostProcessManager::GetInstance(Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t PostProcessManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	Entity PostProcessManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	Entity const* PostProcessManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	::Core::Rendering::PostProcess::PostProcessStack& PostProcessManager::GetStack(Instance i) const noexcept
	{
		return *At<STACK>(i);
	}
}
