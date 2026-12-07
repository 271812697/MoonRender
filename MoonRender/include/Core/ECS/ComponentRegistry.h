#pragma once

// ComponentRegistry: the per-type component stores, without any dependency on Actor or Scene.
//
// It lives in its own header so that Actor.inl can create/look up components without including
// Scene.h (Scene includes Actor, so Actor cannot include Scene: that cycle made MSVC's frontend
// crash). Scene derives from it; Actor keeps a pointer to the registry of the scene it is in.

#include "Core/ECS/ComponentStore.h"

#include <memory>
#include <typeindex>
#include <unordered_map>
#include <vector>

namespace Core::SceneSystem { class Scene; }

namespace Core::ECS
{
	class ComponentRegistry
	{
	public:
		ComponentRegistry() = default;
		virtual ~ComponentRegistry() = default;

		ComponentRegistry(ComponentRegistry const&) = delete;
		ComponentRegistry& operator=(ComponentRegistry const&) = delete;

		template<typename T>
		ComponentStore<T>& GetComponentStore()
		{
			std::type_index const key(typeid(T));
			auto it = m_componentStores.find(key);
			if (it == m_componentStores.end())
			{
				auto store = std::make_unique<ComponentStore<T>>();
				ComponentStore<T>* raw = store.get();
				m_componentStores.emplace(key, std::move(store));
				m_componentStoreOrder.push_back(raw);
				return *raw;
			}
			return *static_cast<ComponentStore<T>*>(it->second.get());
		}

		std::vector<IComponentStore*> const& GetComponentStores() const { return m_componentStoreOrder; }

		/// Lifecycle helpers: every store, for one entity.
		void AttachComponents(utils::Entity p_entity, Core::SceneSystem::Scene& p_scene);
		void DetachComponents(utils::Entity p_entity);
		void DestroyComponents(utils::Entity p_entity);

	private:
		std::unordered_map<std::type_index, std::unique_ptr<IComponentStore>> m_componentStores;
		std::vector<IComponentStore*> m_componentStoreOrder;
	};
}
