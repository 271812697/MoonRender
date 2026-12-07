#pragma once
#include "Core/ECS/Actor.h"
#include "Core/ECS/ComponentRegistry.h"

#include <utils/debug.h>

#include <type_traits>
#include <utility>

namespace Core::ECS
{
	template<typename T, typename ...Args>
	inline T& Core::ECS::Actor::AddComponent(Args&& ...p_args)
	{
		static_assert(std::is_base_of<Components::AComponent, T>::value, "T should derive from AComponent");

		if (auto found = GetComponent<T>(); found)
		{
			return *found;
		}

		// Components are owned by the scene's per-type store; the Actor only keeps the Entity.
		// Every AddComponent call site happens on an actor that is already in a scene (the
		// transform, which is a member, is the only component created before that).
		assert_invariant(m_scene != nullptr && m_componentRegistry != nullptr && "AddComponent requires the actor to be in a scene");

		T* component = m_componentRegistry->GetComponentStore<T>().Create(m_entity, *this, std::forward<Args>(p_args)...);
		component->OnAttachToScene(*m_scene);
		ComponentAddedEvent.Invoke(*component);

		if (m_playing && IsActive())
		{
			component->OnAwake();
			component->OnEnable();
			component->OnStart();
		}

		return *component;
	}

	template<typename T>
	inline bool Core::ECS::Actor::RemoveComponent()
	{
		static_assert(std::is_base_of<Components::AComponent, T>::value, "T should derive from AComponent");
		static_assert(!std::is_same<Components::CTransform, T>::value, "You can't remove a CTransform from an actor");

		T* component = GetComponent<T>();
		if (!component)
		{
			return false;
		}

		ComponentRemovedEvent.Invoke(*component);   // listeners read the component: fire before it dies
		component->OnDetachFromScene();
		m_componentRegistry->GetComponentStore<T>().Destroy(m_entity);
		return true;
	}

	template<typename T>
	inline T* Actor::GetComponent() const
	{
		static_assert(std::is_base_of<Components::AComponent, T>::value, "T should derive from AComponent");

		if constexpr (std::is_same_v<T, Components::CTransform>)
		{
			// the transform is a member of the actor, it has no store
			return const_cast<Components::CTransform*>(&transform);
		}
		else
		{
			return m_componentRegistry ? m_componentRegistry->GetComponentStore<T>().Get(m_entity) : nullptr;
		}
	}
}
