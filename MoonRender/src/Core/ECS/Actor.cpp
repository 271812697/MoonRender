#include <algorithm>
#include <tinyxml2.h>

#include <Core/ECS/Actor.h>
#include <Core/ECS/Components/CMaterialRenderer.h>
#include <Core/ECS/Components/CModelRenderer.h>

#include <Core/SceneSystem/Scene.h>

Tools::Eventing::Event<Core::ECS::Actor&> Core::ECS::Actor::DestroyedEvent;
Tools::Eventing::Event<Core::ECS::Actor&> Core::ECS::Actor::CreatedEvent;
Tools::Eventing::Event<Core::ECS::Actor&, Core::ECS::Actor&> Core::ECS::Actor::AttachEvent;
Tools::Eventing::Event<Core::ECS::Actor&> Core::ECS::Actor::DettachEvent;

Core::ECS::Actor::Actor(int64_t p_actorID, const std::string& p_name, const std::string& p_tag, bool& p_playing) :
	m_actorID(p_actorID),
	m_entity(utils::EntityManager::get().create()),
	m_name(p_name),
	m_tag(p_tag),
	m_playing(p_playing),
	transform(*this)
{
	CreatedEvent.Invoke(*this);
}

Core::ECS::Actor::~Actor()
{
	if (!m_sleeping)
	{
		if (IsActive())
			OnDisable();

		if (m_awaked && m_started)
			OnDestroy();
	}

	DestroyedEvent.Invoke(*this);

	std::vector<Actor*> toDetach = m_children;

	for (auto child : toDetach)
		child->DetachFromParent();

	toDetach.clear();

	DetachFromParent();

	std::for_each(m_children.begin(), m_children.end(), [](Actor* p_element) { delete p_element; });

	// components: notify the listeners while they are still alive, then delete the objects
	// (their destructors release the manager rows), and only then release the entity id
	if (m_componentRegistry)
	{
		for (Core::ECS::IComponentStore* store : m_componentRegistry->GetComponentStores())
		{
			if (auto* component = store->Get(m_entity))
			{
				ComponentRemovedEvent.Invoke(*component);
			}
		}

		m_componentRegistry->DestroyComponents(m_entity);
		m_componentRegistry = nullptr;
		m_scene = nullptr;
	}

	// the editor data row lives in the world's info manager, not in a component store
	if (m_entityInfo != nullptr)
	{
		m_entityInfo->Destroy(m_entity);
		m_entityInfo = nullptr;
	}

	utils::EntityManager::get().destroy(m_entity);
}

Core::ECS::Entity Core::ECS::Actor::GetEntity() const
{
	return m_entity;
}

void Core::ECS::Actor::SetScene(Core::SceneSystem::Scene& p_scene)
{
	m_scene = &p_scene;
	m_componentRegistry = &p_scene;

	// name/tag/active live in the world's info manager while the actor is attached
	::Ecs::EntityInfoManager& infos = p_scene.GetEntityInfoManager();
	if (m_entityInfo != &infos)
	{
		if (m_entityInfo != nullptr)
		{
			// attached to another world: take the data back before the row goes
			m_name = GetName();
			m_tag = GetTag();
			m_active = IsSelfActive();
			m_entityInfo->Destroy(m_entity);
		}

		m_entityInfo = &infos;
		m_entityInfo->Create(m_entity, m_name, m_tag, m_active);
	}

	// the transform is a member of the actor, not a store entry: attach it explicitly
	transform.OnAttachToScene(p_scene);
	m_componentRegistry->AttachComponents(m_entity, p_scene);
}

void Core::ECS::Actor::DetachFromScene()
{
	if (m_scene)
	{
		// keep the editor data with the actor: it may outlive its scene membership
		if (m_entityInfo != nullptr)
		{
			m_name = GetName();
			m_tag = GetTag();
			m_active = IsSelfActive();
			m_entityInfo->Destroy(m_entity);
			m_entityInfo = nullptr;
		}

		transform.OnDetachFromScene();
		m_componentRegistry->DetachComponents(m_entity);
		m_scene = nullptr;
	}
}

Core::SceneSystem::Scene* Core::ECS::Actor::GetScene() const
{
	return m_scene;
}

const std::string& Core::ECS::Actor::GetName() const
{
	return m_entityInfo != nullptr ? m_entityInfo->GetName(m_entity) : m_name;
}

const std::string& Core::ECS::Actor::GetTag() const
{
	return m_entityInfo != nullptr ? m_entityInfo->GetTag(m_entity) : m_tag;
}

void Core::ECS::Actor::SetName(const std::string& p_name)
{
	if (m_entityInfo != nullptr)
	{
		m_entityInfo->SetName(m_entity, p_name);
	}
	else
	{
		m_name = p_name;
	}
}

void Core::ECS::Actor::SetTag(const std::string& p_tag)
{
	if (m_entityInfo != nullptr)
	{
		m_entityInfo->SetTag(m_entity, p_tag);
	}
	else
	{
		m_tag = p_tag;
	}
}

void Core::ECS::Actor::SetActive(bool p_active)
{
	if (p_active != IsSelfActive())
	{
		RecursiveWasActiveUpdate();
		SetActiveSelf(p_active);
		RecursiveActiveUpdate();
	}
	RecursiveSetActive(p_active);
}

void Core::ECS::Actor::SetActiveSelf(bool p_active)
{
	if (m_entityInfo != nullptr)
	{
		m_entityInfo->SetActiveSelf(m_entity, p_active);
	}
	else
	{
		m_active = p_active;
	}
}

bool Core::ECS::Actor::IsSelfActive() const
{
	return m_entityInfo != nullptr ? m_entityInfo->IsActiveSelf(m_entity) : m_active;
}

bool Core::ECS::Actor::IsActive() const
{
	if (m_entityInfo != nullptr)
	{
		// attached: the world's info manager walks the transform ancestry (the same parent links
		// this used to walk through Actor::m_parent).
		return m_entityInfo->IsActive(m_entity);
	}
	return m_active && (m_parent ? m_parent->IsActive() : true);
}

void Core::ECS::Actor::SetID(int64_t p_id)
{
	m_actorID = p_id;
}

int64_t Core::ECS::Actor::GetID() const
{
	return m_actorID;
}

void Core::ECS::Actor::SetParent(Actor& p_parent)
{
	DetachFromParent();
	/* Define the given parent as the new parent */
	m_parent = &p_parent;
	m_parentID = p_parent.m_actorID;
	transform.SetParent(p_parent.transform);

	/* Store the actor in the parent children list */
	p_parent.m_childrenId[this] = p_parent.m_children.size();
	p_parent.m_children.push_back(this);

	AttachEvent.Invoke(*this, p_parent);
}

void Core::ECS::Actor::DetachFromParent()
{
	DettachEvent.Invoke(*this);

	/* Reme the actor from the parent children list */
	if (m_parent)
	{
		m_parent->m_children.erase(std::remove_if(m_parent->m_children.begin(), m_parent->m_children.end(), [this](Actor* p_element)
			{
				return p_element == this;
			}));
		m_parent->m_childrenId.erase(this);
	}

	m_parent = nullptr;
	m_parentID = 0;

	transform.RemoveParent();
}

bool Core::ECS::Actor::IsDescendantOf(const Actor* p_actor) const
{
	const Actor* currentParentActor = m_parent;

	while (currentParentActor != nullptr)
	{
		if (currentParentActor == p_actor)
		{
			return true;
		}
		currentParentActor = currentParentActor->GetParent();
	}

	return false;
}

bool Core::ECS::Actor::HasParent() const
{
	return m_parent;
}

Core::ECS::Actor* Core::ECS::Actor::GetParent() const
{
	return m_parent;
}
Core::ECS::Actor* Core::ECS::Actor::GetChild(const std::string& p_name) const {
	for (int i = 0; i < m_children.size(); i++) {
		if (m_children[i]->GetName() == p_name) {
			return m_children[i];
		}
	}
	return nullptr;
}
int64_t Core::ECS::Actor::GetParentID() const
{
	return m_parentID;
}

int Core::ECS::Actor::GetChildId( Actor* child) const
{
	//this method is wrong because when we remove an actor from m_children
	//if (m_childrenId.find(child) != m_childrenId.end()) {
	//	return m_childrenId.at(child);
	//}	
	for (int i = 0; i < m_children.size(); i++) {
		if (m_children[i] == child) {
			return i;
		}
	}
	return -1;
}

std::vector<Core::ECS::Actor*>& Core::ECS::Actor::GetChildren()
{
	return m_children;
}

void Core::ECS::Actor::MarkAsDestroy()
{
	m_destroyed = true;

	for (auto child : m_children)
		child->MarkAsDestroy();
}

bool Core::ECS::Actor::IsAlive() const
{
	return !m_destroyed;
}

void Core::ECS::Actor::SetSleeping(bool p_sleeping)
{
	m_sleeping = p_sleeping;
}

void Core::ECS::Actor::OnAwake()
{
	m_awaked = true;
	ForEachComponent([](Components::AComponent& component) { component.OnAwake(); });

}

void Core::ECS::Actor::OnStart()
{
	m_started = true;
	ForEachComponent([](Components::AComponent& component) { component.OnStart(); });

}

void Core::ECS::Actor::OnEnable()
{
	ForEachComponent([](Components::AComponent& component) { component.OnEnable(); });

}

void Core::ECS::Actor::OnDisable()
{
	ForEachComponent([](Components::AComponent& component) { component.OnDisable(); });

}

void Core::ECS::Actor::OnDestroy()
{
	ForEachComponent([](Components::AComponent& component) { component.OnDestroy(); });

}

void Core::ECS::Actor::OnUpdate(float p_deltaTime)
{
	if (IsActive())
	{
		ForEachComponent([&](Components::AComponent& component) { component.OnUpdate(p_deltaTime); });
	}
}

void Core::ECS::Actor::OnFixedUpdate(float p_deltaTime)
{
	if (IsActive())
	{
		ForEachComponent([&](Components::AComponent& component) { component.OnFixedUpdate(p_deltaTime); });

	}
}

void Core::ECS::Actor::OnLateUpdate(float p_deltaTime)
{
	if (IsActive())
	{
		ForEachComponent([&](Components::AComponent& component) { component.OnLateUpdate(p_deltaTime); });

	}
}

void Core::ECS::Actor::ForEachComponent(std::function<void(Components::AComponent&)> const& p_fn) const
{
	if (!m_componentRegistry)
	{
		return;
	}

	for (Core::ECS::IComponentStore* store : m_componentRegistry->GetComponentStores())
	{
		if (auto* component = store->Get(m_entity))
		{
			p_fn(*component);
		}
	}
}

bool Core::ECS::Actor::RemoveComponent(Core::ECS::Components::AComponent& p_component)
{
	if (!m_componentRegistry)
	{
		return false;
	}

	for (Core::ECS::IComponentStore* store : m_componentRegistry->GetComponentStores())
	{
		if (store->Get(m_entity) == &p_component)
		{
			ComponentRemovedEvent.Invoke(p_component);
			p_component.OnDetachFromScene();
			store->Destroy(m_entity);
			return true;
		}
	}

	return false;
}

bool Core::ECS::Actor::HasComponent(const std::string& compName)const
{
	// the transform is a member of the actor, not a store entry
	if (const_cast<Components::CTransform&>(transform).GetName() == compName)
	{
		return true;
	}

	bool found = false;
	ForEachComponent([&](Components::AComponent& component)
	{
		if (!found && component.GetName() == compName)
		{
			found = true;
		}
	});
	return found;
}

std::vector<Core::ECS::Components::AComponent*> Core::ECS::Actor::GetComponents()
{
	std::vector<Components::AComponent*> result;
	result.push_back(&transform);
	ForEachComponent([&result](Components::AComponent& component)
	{
		result.push_back(&component);
	});
	return result;
}

void Core::ECS::Actor::OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot)
{
	tinyxml2::XMLNode* actorNode = p_doc.NewElement("actor");
	p_actorsRoot->InsertEndChild(actorNode);

	Core::Helpers::Serializer::SerializeString(p_doc, actorNode, "name", GetName());
	Core::Helpers::Serializer::SerializeString(p_doc, actorNode, "tag", GetTag());
	Core::Helpers::Serializer::SerializeBoolean(p_doc, actorNode, "active", IsSelfActive());
	Core::Helpers::Serializer::SerializeInt64(p_doc, actorNode, "id", m_actorID);
	Core::Helpers::Serializer::SerializeInt64(p_doc, actorNode, "parent", m_parentID);

	tinyxml2::XMLNode* componentsNode = p_doc.NewElement("components");
	actorNode->InsertEndChild(componentsNode);

	/* The transform is a member of the actor (it predates the stores). It is written first so
	 * that the component order of the files stays the same. */
	{
		tinyxml2::XMLNode* componentNode = p_doc.NewElement("component");
		componentsNode->InsertEndChild(componentNode);
		Core::Helpers::Serializer::SerializeString(p_doc, componentNode, "type", typeid(Components::CTransform).name());
		tinyxml2::XMLElement* data = p_doc.NewElement("data");
		componentNode->InsertEndChild(data);
		transform.OnSerialize(p_doc, data);
	}

	ForEachComponent([&](Components::AComponent& component)
	{
		/* Current component root */
		tinyxml2::XMLNode* componentNode = p_doc.NewElement("component");
		componentsNode->InsertEndChild(componentNode);

		/* Component type */
		Core::Helpers::Serializer::SerializeString(p_doc, componentNode, "type", typeid(component).name());

		/* Data node (Will be passed to the component) */
		tinyxml2::XMLElement* data = p_doc.NewElement("data");
		componentNode->InsertEndChild(data);

		/* Data serialization of the component */
		component.OnSerialize(p_doc, data);
	});

	tinyxml2::XMLNode* behavioursNode = p_doc.NewElement("behaviours");
	actorNode->InsertEndChild(behavioursNode);

}

void Core::ECS::Actor::OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot)
{
	// name/tag/active live in the info manager while the actor is in a scene: read into locals,
	// then write through the accessors so the row (not the staging copy) is updated.
	std::string name = GetName();
	Core::Helpers::Serializer::DeserializeString(p_doc, p_actorsRoot, "name", name);
	SetName(name);

	std::string tag = GetTag();
	Core::Helpers::Serializer::DeserializeString(p_doc, p_actorsRoot, "tag", tag);
	SetTag(tag);

	bool active = IsSelfActive();
	Core::Helpers::Serializer::DeserializeBoolean(p_doc, p_actorsRoot, "active", active);
	SetActiveSelf(active);
	Core::Helpers::Serializer::DeserializeInt64(p_doc, p_actorsRoot, "id", m_actorID);
	Core::Helpers::Serializer::DeserializeInt64(p_doc, p_actorsRoot, "parent", m_parentID);

	{
		tinyxml2::XMLNode* componentsRoot = p_actorsRoot->FirstChildElement("components");
		if (componentsRoot)
		{
			tinyxml2::XMLElement* currentComponent = componentsRoot->FirstChildElement("component");

			while (currentComponent)
			{
				std::string componentType = currentComponent->FirstChildElement("type")->GetText();
				Core::ECS::Components::AComponent* component = nullptr;

				// TODO: Use component name instead of typeid (unsafe)
				if (componentType == typeid(Components::CTransform).name())			component = &transform;

				else if (componentType == typeid(Components::CModelRenderer).name())			component = &AddComponent<Core::ECS::Components::CModelRenderer>();
				else if (componentType == typeid(Components::CMaterialRenderer).name())		component = &AddComponent<Core::ECS::Components::CMaterialRenderer>();

				if (component)
					component->OnDeserialize(p_doc, currentComponent->FirstChildElement("data"));

				currentComponent = currentComponent->NextSiblingElement("component");
			}
		}
	}
}

void Core::ECS::Actor::RecursiveSetActive(bool flag)
{
	SetActiveSelf(flag);
	for (int i = 0;i < m_children.size();i++) {
		m_children[i]->RecursiveSetActive(flag);
	}
}

void Core::ECS::Actor::RecursiveActiveUpdate()
{
	bool isActive = IsActive();

	if (!m_sleeping)
	{
		if (!m_wasActive && isActive)
		{
			if (!m_awaked)
				OnAwake();

			OnEnable();

			if (!m_started)
				OnStart();
		}

		if (m_wasActive && !isActive)
			OnDisable();
	}

	for (auto child : m_children)
		child->RecursiveActiveUpdate();
}

void Core::ECS::Actor::RecursiveWasActiveUpdate()
{
	m_wasActive = IsActive();
	for (auto child : m_children)
		child->RecursiveWasActiveUpdate();
}
