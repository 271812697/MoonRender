#include "core/component/TopoShapePresentation.h"

#include "core/component/CTopoShape.h"
#include "core/component/TopoRenderAnchor.h"
#include "core/EcsContext.h"
#include "core/FeatureEntity.h"
#include "feature/FeatureManager.h"

#include <Core/Engine.h>
#include <Ecs/Scene.h>

namespace MOON
{
	TopoShapePresentation& TopoShapePresentation::Instance()
	{
		static TopoShapePresentation presentation;
		return presentation;
	}

	Core::ECS::Components::CTopoShape* TopoShapePresentation::Ensure(
		Core::Engine& p_engine,
		Ecs::Scene& p_scene,
		::Ecs::Entity p_entity,
		const std::string& p_name)
	{
		FeatureEntity::SceneLock lock;
		if (p_entity.isNull() || !p_scene.HasEntity(p_entity))
		{
			return nullptr;
		}
		if (auto it = m_handles.find(p_entity); it != m_handles.end())
		{
			return it->second.get();
		}

		// The handle is inserted before the render anchors are made: making them applies the
		// shape's colour, which asks for the handle of the entity.
		auto handle = std::make_unique<Core::ECS::Components::CTopoShape>(
			p_entity, &p_engine, &p_scene);
		Core::ECS::Components::CTopoShape* raw = handle.get();
		m_handles[p_entity] = std::move(handle);
		raw->OnStart();
		TopoRenderAnchor::EnsureForEntity(p_engine, p_scene, p_entity, p_name);

		// Every entity with a presentation handle takes it with it when the scene/engine
		// removes it. The FeatureManager row is dropped on the same event: an entity that no
		// longer exists must not be looked up as a feature. The hook runs after the entity's
		// rows are gone; it is reached from the editor thread or from a discretization job,
		// and both hold SceneLock, so the maps here are safe to touch.
		p_engine.SetEntityRemovedHook(
			[](::Ecs::Entity p_removed)
			{
				TopoShapePresentation::Instance().Release(p_removed);
				EcsContext::Instance().GetFeatureManager().Detach(p_removed);
			});
		return raw;
	}

	Core::ECS::Components::CTopoShape* TopoShapePresentation::Find(::Ecs::Entity p_entity) const
	{
		FeatureEntity::SceneLock lock;
		auto it = m_handles.find(p_entity);
		return it != m_handles.end() ? it->second.get() : nullptr;
	}

	void TopoShapePresentation::Release(::Ecs::Entity p_entity)
	{
		FeatureEntity::SceneLock lock;
		if (p_entity.isNull())
		{
			return;
		}
		// Drop any pending discretization/visibility state of the entity.
		FeatureEntity::CancelDiscretization(p_entity);
		if (auto it = m_handles.find(p_entity); it != m_handles.end())
		{
			m_handles.erase(it);
		}
	}

	void TopoShapePresentation::Refresh(::Ecs::Entity p_entity)
	{
		FeatureEntity::SceneLock lock;
		if (auto* handle = Find(p_entity))
		{
			handle->discretizationShape();
		}
	}

	void TopoShapePresentation::Update(float p_deltaTime)
	{
		FeatureEntity::SceneLock lock;
		// Over a copy: an update may create topology entities (and the scene's removal hook
		// may erase a handle while we are walking).
		std::vector<::Ecs::Entity> entities;
		entities.reserve(m_handles.size());
		for (auto const& entry : m_handles)
		{
			entities.push_back(entry.first);
		}
		for (const ::Ecs::Entity entity : entities)
		{
			Core::ECS::Components::CTopoShape* handle = Find(entity);
			if (handle == nullptr)
			{
				continue;
			}
			handle->OnUpdate(p_deltaTime);
		}
	}
}

namespace MOON
{
	Core::ECS::Components::CTopoShape* TopoShapeHandleOf(
		Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
	{
		(void)p_scene;
		return TopoShapePresentation::Instance().Find(p_entity);
	}
}
