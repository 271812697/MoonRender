#include "Ecs/RenderableManager.h"

#include <utils/debug.h>

#include <cassert>

namespace Ecs
{
	RenderableManager::RenderableManager() noexcept = default;

	RenderableManager::~RenderableManager() noexcept = default;

	void RenderableManager::Create(utils::Entity e)
	{
		if (UTILS_UNLIKELY(mManager.hasComponent(e)))
		{
			Destroy(e);
		}

		Instance const i = mManager.addComponent(e);
		if (i)
		{
			At<MODEL>(i) = nullptr;
			At<CUSTOM_BOUNDING_SPHERE>(i) = ::Rendering::Geometry::BoundingSphere{ {}, 1.0f };
			At<FRUSTUM_BEHAVIOUR>(i) = EFrustumBehaviour::MESH_BOUNDS;
		}
	}

	void RenderableManager::Destroy(utils::Entity e) noexcept
	{
		if (mManager.hasComponent(e))
		{
			mManager.removeComponent(e);
		}
	}

	void RenderableManager::Gc(utils::EntityManager& p_entityManager) noexcept
	{
		mManager.gc(p_entityManager, [this](utils::Entity dead)
		{
			Destroy(dead);
		});
	}
	bool RenderableManager::HasComponent(utils::Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	RenderableManager::Instance RenderableManager::GetInstance(utils::Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t RenderableManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	utils::Entity RenderableManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	utils::Entity const* RenderableManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	void RenderableManager::SetModel(Instance i, ::Rendering::Resources::Model* model)
	{
		if (i)
		{
			At<MODEL>(i) = model;
		}
	}

	::Rendering::Resources::Model* RenderableManager::GetModel(Instance i) const noexcept
	{
		return i ? At<MODEL>(i) : nullptr;
	}

	void RenderableManager::SetFrustumBehaviour(Instance i, EFrustumBehaviour behaviour) noexcept
	{
		if (i)
		{
			At<FRUSTUM_BEHAVIOUR>(i) = behaviour;
		}
	}

	RenderableManager::EFrustumBehaviour RenderableManager::GetFrustumBehaviour(Instance i) const noexcept
	{
		return i ? At<FRUSTUM_BEHAVIOUR>(i) : EFrustumBehaviour::MESH_BOUNDS;
	}

	::Rendering::Geometry::BoundingSphere const& RenderableManager::GetCustomBoundingSphere(Instance i) const noexcept
	{
		return At<CUSTOM_BOUNDING_SPHERE>(i);
	}

	void RenderableManager::SetCustomBoundingSphere(Instance i, ::Rendering::Geometry::BoundingSphere const& sphere) noexcept
	{
		if (i)
		{
			At<CUSTOM_BOUNDING_SPHERE>(i) = sphere;
		}
	}

	utils::Slice<::Rendering::Resources::Model* const> RenderableManager::GetModels() const noexcept
	{
		return mManager.slice<MODEL>();
	}
}
