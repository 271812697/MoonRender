#pragma once

// ComponentStore<T>: where the component objects live now.
//
// The old model had `Actor::m_components` (a vector of shared_ptr<AComponent>), which made the
// Actor the owner of every component it had, forced a linear dynamic_cast scan per lookup and
// allocated once per component. This is the filament-style replacement:
//
//   Entity --(hash)--> Instance --(index)--> component object*
//
// One store per component type, owned by the Scene (which also owns the data managers). The
// store owns the component objects; for the components whose *data* was moved into a SoA
// manager (transform, model renderer, lights, materials, camera) the object is just a handle.
//
// Actor no longer stores a component list: AddComponent/GetComponent/RemoveComponent all go
// through the scene's stores, keyed by the actor's Entity.

#include "Core/ECS/Components/AComponent.h"

#include <utils/Entity.h>
#include <utils/SingleInstanceComponentManager.h>

#include <typeindex>
#include <typeinfo>
#include <utility>
#include <vector>

namespace tinyxml2 { class XMLDocument; class XMLNode; }

namespace Core::SceneSystem { class Scene; }

namespace Core::ECS
{
	class Actor;

	class IComponentStore
	{
	public:
		virtual ~IComponentStore() = default;

		virtual bool Has(utils::Entity e) const = 0;
		virtual Components::AComponent* Get(utils::Entity e) const = 0;
		virtual void Destroy(utils::Entity e) = 0;
		/// Destroys every component of that entity in this store (used when the actor dies).
		virtual void DestroyAll() = 0;

		virtual std::type_index GetType() const = 0;
		virtual char const* GetTypeName() const = 0;

		virtual void Attach(utils::Entity e, Core::SceneSystem::Scene& scene) = 0;
		virtual void Detach(utils::Entity e) = 0;

		virtual void Serialize(utils::Entity e, tinyxml2::XMLDocument& doc, tinyxml2::XMLNode* node) = 0;
		/// Creates the component (default state) if needed; the caller then deserializes it.
		virtual Components::AComponent* CreateDefault(utils::Entity e, Actor& owner) = 0;

		/// Calls fn(component) for every component of the entity (used by HasComponent-by-name).
		virtual void Visit(utils::Entity e, void (*fn)(Components::AComponent&, void*), void* user) = 0;
	};

	template <typename T>
	class ComponentStore final : public IComponentStore
	{
		static_assert(std::is_base_of_v<Components::AComponent, T>, "T must derive from AComponent");

		using Base = utils::SingleInstanceComponentManager<T*>;

	public:
		ComponentStore() = default;
		~ComponentStore() override
		{
			// row 0 is the reserved dummy row
			for (Instance i = 1; i <= Instance(mManager.getComponentCount()); ++i)
			{
				delete At(i);
			}
		}

		ComponentStore(ComponentStore const&) = delete;
		ComponentStore& operator=(ComponentStore const&) = delete;

		template <typename... ARGS>
		T* Create(utils::Entity e, Actor& owner, ARGS&&... args)
		{
			if (T* existing = Get(e))
			{
				return existing;
			}

			Instance const i = mManager.addComponent(e);
			if (!i)
			{
				return nullptr;
			}

			T* component = new T(owner, std::forward<ARGS>(args)...);
			At(i) = component;
			return component;
		}

		bool Has(utils::Entity e) const override { return mManager.hasComponent(e); }

		// covariant with IComponentStore::Get
		T* Get(utils::Entity e) const override
		{
			Instance const i = mManager.getInstance(e);
			return i ? At(i) : nullptr;
		}

		void Destroy(utils::Entity e) override
		{
			Instance const i = mManager.getInstance(e);
			if (!i)
			{
				return;
			}

			delete At(i);
			At(i) = nullptr;
			mManager.removeComponent(e);
		}

		void DestroyAll() override
		{
			// Removing while iterating: walk from the end so the swap-with-last of
			// removeComponent never pushes an unvisited row behind the cursor.
			for (size_t n = mManager.getComponentCount(); n > 0; --n)
			{
				utils::Entity const entity = mManager.getEntity(Instance(n));
				Destroy(entity);
			}
		}

		std::type_index GetType() const override { return std::type_index(typeid(T)); }
		char const* GetTypeName() const override { return typeid(T).name(); }

		void Attach(utils::Entity e, Core::SceneSystem::Scene& scene) override
		{
			if (T* component = Get(e))
			{
				component->OnAttachToScene(scene);
			}
		}

		void Detach(utils::Entity e) override
		{
			if (T* component = Get(e))
			{
				component->OnDetachFromScene();
			}
		}

		void Serialize(utils::Entity e, tinyxml2::XMLDocument& doc, tinyxml2::XMLNode* node) override
		{
			if (T* component = Get(e))
			{
				component->OnSerialize(doc, node);
			}
		}

		Components::AComponent* CreateDefault(utils::Entity e, Actor& owner) override
		{
			// An abstract component type (CLight is the base of the light classes) is only ever
			// looked up, never created: it cannot be a component of its own.
			if constexpr (std::is_abstract_v<T>)
			{
				(void)e;
				(void)owner;
				return nullptr;
			}
			else
			{
				return Create(e, owner);
			}
		}

		void Visit(utils::Entity e, void (*fn)(Components::AComponent&, void*), void* user) override
		{
			if (T* component = Get(e))
			{
				fn(*component, user);
			}
		}

	private:
		using Instance = typename Base::Instance;

		// instances here are always >= 1 (row 0 is the manager's reserved dummy row)
		T*& At(Instance i) noexcept { return mManager.template elementAt<0>(i); }
		T* const& At(Instance i) const noexcept { return mManager.template elementAt<0>(i); }

		Base mManager;
	};
}
