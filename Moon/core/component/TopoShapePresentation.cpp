#include "core/component/TopoShapePresentation.h"

#include "core/component/TopoShapeView.h"
#include "core/component/TopoRenderAnchor.h"

#include <Core/Engine.h>
#include <Ecs/Scene.h>

namespace MOON
{
	TopoShapePresentation& TopoShapePresentation::Instance()
	{
		static TopoShapePresentation presentation;
		return presentation;
	}

	Core::ECS::Components::TopoShapeView* TopoShapePresentation::Ensure(
		Core::Engine& p_engine,
		Ecs::Scene& p_scene,
		::Ecs::Entity p_entity,
		const std::string& p_name)
	{
		if (p_entity.isNull() || !p_scene.HasEntity(p_entity))
		{
			return nullptr;
		}
		if (auto it = m_handles.find(p_entity); it != m_handles.end())
		{
			return it->second.get();
		}

		// The view is inserted before the render anchors are made: making them applies the
		// shape's colour, which asks for the view of the entity.
		auto handle = std::make_unique<Core::ECS::Components::TopoShapeView>(
			p_entity, &p_engine, &p_scene);
		Core::ECS::Components::TopoShapeView* raw = handle.get();
		m_handles[p_entity] = std::move(handle);
		raw->OnStart();
		TopoRenderAnchor::EnsureForEntity(p_engine, p_scene, p_entity, p_name);

		return raw;
	}

	Core::ECS::Components::TopoShapeView* TopoShapePresentation::Find(::Ecs::Entity p_entity) const
	{
		auto it = m_handles.find(p_entity);
		return it != m_handles.end() ? it->second.get() : nullptr;
	}

	void TopoShapePresentation::Release(::Ecs::Entity p_entity)
	{
		if (p_entity.isNull())
		{
			return;
		}
		if (auto it = m_handles.find(p_entity); it != m_handles.end())
		{
			m_handles.erase(it);
		}
	}

	void TopoShapePresentation::Refresh(::Ecs::Entity p_entity)
	{
		if (auto* handle = Find(p_entity))
		{
			// SyncShape() rebuilds when the CTopoShape revision changed; an explicit refresh of
			// the same shape still rebuilds once for callers that edit presentation state.
			if (!handle->SyncShape())
			{
				handle->discretizationShape();
			}
		}
	}

	void TopoShapePresentation::Update(float p_deltaTime)
	{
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
			Core::ECS::Components::TopoShapeView* handle = Find(entity);
			if (handle == nullptr)
			{
				continue;
			}
			handle->SyncShape();
			handle->OnUpdate(p_deltaTime);
		}
	}
}

namespace MOON
{
	Core::ECS::Components::TopoShapeView* TopoShapeHandleOf(
		Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
	{
		(void)p_scene;
		return TopoShapePresentation::Instance().Find(p_entity);
	}
}
