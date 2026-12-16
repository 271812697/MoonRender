#include "core/EcsContext.h"

#include "core/component/CTopoShape.h"
#include "core/component/TopoRenderAnchor.h"

#include <Core/Engine.h>
#include <Ecs/Scene.h>

#include <vector>

namespace MOON
{
	EcsContext& EcsContext::Instance()
	{
		// Process-lifetime, built on first use: a topology actor can be made while a scene is
		// being created, which is before (and independently of) the editor's services.
		static EcsContext context;
		return context;
	}

	Core::ECS::Components::CTopoShape* EcsContext::EnsureTopoShape(
		Core::Engine& p_engine,
		Ecs::Scene& p_scene,
		::Ecs::Entity p_entity,
		const std::string& p_name)
	{
		if (p_entity.isNull()) {
			return nullptr;
		}
		auto it = m_topoShapes.find(p_entity);
		if (it != m_topoShapes.end()) {
			return it->second.get();
		}
		auto handle = std::make_unique<Core::ECS::Components::CTopoShape>(p_entity, &p_engine, &p_scene);
		handle->OnAttachToScene(p_scene);
		// The shape used to be a component, and adding it started it; a sketch is coloured by its
		// start, so it happens here, once, with the handle.
		handle->OnStart();
		Core::ECS::Components::CTopoShape* raw = handle.get();
		m_topoShapes[p_entity] = std::move(handle);
		// An entity that leaves the scene takes its shape with it: the context hears about the
		// removal from the scene (the engine cannot know about a Moon-side handle). Idempotent, so
		// every ensure can set it.
		p_engine.SetEntityRemovedHook(
			[](::Ecs::Entity p_removed)
			{
				EcsContext& context = EcsContext::Instance();
				context.ReleaseTopoShape(p_removed);
				context.GetFeatureManager().Detach(p_removed);
			});
		// The three render anchors the shape is drawn through (AllFaces / AllEdges / AllVertices).
		TopoRenderAnchor::EnsureForEntity(p_engine, p_scene, p_entity, p_name);
		return raw;
	}

	void EcsContext::ReleaseTopoShape(::Ecs::Entity p_entity)
	{
		auto it = m_topoShapes.find(p_entity);
		if (it == m_topoShapes.end()) {
			return;
		}
		if (it->second != nullptr) {
			// The row goes back to the manager before the handle is freed, like the old detach.
			it->second->OnDetachFromScene();
		}
		m_topoShapes.erase(it);
	}

	Core::ECS::Components::CTopoShape* EcsContext::FindTopoShape(::Ecs::Entity p_entity) const
	{
		auto it = m_topoShapes.find(p_entity);
		return it != m_topoShapes.end() ? it->second.get() : nullptr;
	}

	void EcsContext::UpdateTopoShapes(float p_deltaTime)
	{
		// Over a copy: a shape's update may add or drop handles (a feature recomputing while it is
		// drawn), and iterating the map being changed is not worth the risk.
		std::vector<Core::ECS::Components::CTopoShape*> shapes;
		shapes.reserve(m_topoShapes.size());
		for (auto const& entry : m_topoShapes) {
			shapes.push_back(entry.second.get());
		}
		for (Core::ECS::Components::CTopoShape* shape : shapes) {
			if (shape != nullptr) {
				shape->OnUpdate(p_deltaTime);
			}
		}
	}
}
