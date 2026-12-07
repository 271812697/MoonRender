#include <algorithm>
#include <tinyxml2.h>

#include <Core/ECS/Actor.h>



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
	transform()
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

	std::vector<Actor*> toDetach = GetChildren();

	for (auto child : toDetach)
		child->DetachFromParent();

	toDetach.clear();

	DetachFromParent();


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
	transform.Attach(p_scene.GetTransformManager(), m_entity);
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

		transform.Detach();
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
	return m_active && (GetParent() != nullptr ? GetParent()->IsActive() : true);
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
	// The hierarchy is the TransformManager's linked list (stage C of docs/FeatureRebuild.md);
	// only the id is kept, because the scene files write it.
	m_parentID = p_parent.GetID();
	transform.SetParent(p_parent.transform);
}

void Core::ECS::Actor::DetachFromParent()
{
	m_parentID = 0;
	transform.RemoveParent();
}

bool Core::ECS::Actor::IsDescendantOf(const Actor* p_actor) const
{
	const Actor* currentParentActor = GetParent();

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
	return transform.HasParent();
}

Core::ECS::Actor* Core::ECS::Actor::GetParent() const
{
	// The parent row is the truth; the editor object behind its entity is what the callers want
	// while they still speak Actor* (stage C of docs/FeatureRebuild.md).
	if (m_scene == nullptr)
	{
		return nullptr;
	}
	return m_scene->GetActor(transform.GetParentEntity());
}

Core::ECS::Actor* Core::ECS::Actor::GetChild(const std::string& p_name) const
{
	for (Actor* child : GetChildren())
	{
		if (child->GetName() == p_name)
		{
			return child;
		}
	}
	return nullptr;
}
int64_t Core::ECS::Actor::GetParentID() const
{
	return m_parentID;
}

std::vector<Core::ECS::Actor*> Core::ECS::Actor::GetChildren() const
{
	// One hop through the row and one through the scene's entity->actor table: the hierarchy is
	// not copied anywhere (stage C of docs/FeatureRebuild.md).
	std::vector<Actor*> children;
	if (m_scene == nullptr)
	{
		return children;
	}
	for (utils::Entity const entity : transform.GetChildEntities())
	{
		if (Actor* child = m_scene->GetActor(entity))
		{
			children.push_back(child);
		}
	}
	return children;
}

void Core::ECS::Actor::MarkAsDestroy()
{
	m_destroyed = true;

	for (Actor* child : GetChildren())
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

}

void Core::ECS::Actor::OnStart()
{
	m_started = true;

}

void Core::ECS::Actor::OnEnable()
{

}

void Core::ECS::Actor::OnDisable()
{

}

void Core::ECS::Actor::OnDestroy()
{

}

void Core::ECS::Actor::OnUpdate(float p_deltaTime)
{
	if (IsActive())
	{
	}
}

void Core::ECS::Actor::OnFixedUpdate(float p_deltaTime)
{
	if (IsActive())
	{

	}
}

void Core::ECS::Actor::OnLateUpdate(float p_deltaTime)
{
	if (IsActive())
	{

	}
}

void Core::ECS::Actor::OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot)
{
	tinyxml2::XMLNode* actorNode = p_doc.NewElement("actor");
	p_actorsRoot->InsertEndChild(actorNode);

	Core::Helpers::Serializer::SerializeString(p_doc, actorNode, "name", GetName());
	Core::Helpers::Serializer::SerializeString(p_doc, actorNode, "tag", GetTag());
	Core::Helpers::Serializer::SerializeBoolean(p_doc, actorNode, "active", IsSelfActive());
	Core::Helpers::Serializer::SerializeInt64(p_doc, actorNode, "id", m_actorID);
	Core::Helpers::Serializer::SerializeInt64(p_doc, actorNode, "parent", GetParentID());

	tinyxml2::XMLNode* componentsNode = p_doc.NewElement("components");
	actorNode->InsertEndChild(componentsNode);

	/* The pose is the entity's transform row (stage S6 of docs/FeatureRebuild.md): written from
	 * the row, because the actor only keeps a handle to it now. */
	{
		tinyxml2::XMLNode* componentNode = p_doc.NewElement("component");
		componentsNode->InsertEndChild(componentNode);
		Core::Helpers::Serializer::SerializeString(p_doc, componentNode, "type", "Transform");
		tinyxml2::XMLElement* data = p_doc.NewElement("data");
		componentNode->InsertEndChild(data);
		Core::Helpers::Serializer::SerializeVec3(p_doc, data, "position", transform.GetLocalPosition());
		Core::Helpers::Serializer::SerializeQuat(p_doc, data, "rotation", transform.GetLocalRotation());
		Core::Helpers::Serializer::SerializeVec3(p_doc, data, "scale", transform.GetLocalScale());
	}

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
				tinyxml2::XMLElement* data = currentComponent->FirstChildElement("data");

				// The pose lives in the entity's transform row (stage S6). Nothing else is read
				// any more: what a scene carries is the managers' rows.
				if (componentType == "Transform" && data != nullptr)
				{
					transform.SetLocalPosition(
						Core::Helpers::Serializer::DeserializeVec3(p_doc, data, "position"));
					transform.SetLocalRotation(
						Core::Helpers::Serializer::DeserializeQuat(p_doc, data, "rotation"));
					transform.SetLocalScale(
						Core::Helpers::Serializer::DeserializeVec3(p_doc, data, "scale"));
				}

				currentComponent = currentComponent->NextSiblingElement("component");
			}
		}
	}
}

void Core::ECS::Actor::RecursiveSetActive(bool flag)
{
	SetActiveSelf(flag);
	for (Actor* child : GetChildren())
	{
		child->RecursiveSetActive(flag);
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

	for (Actor* child : GetChildren())
		child->RecursiveActiveUpdate();
}

void Core::ECS::Actor::RecursiveWasActiveUpdate()
{
	m_wasActive = IsActive();
	for (Actor* child : GetChildren())
		child->RecursiveWasActiveUpdate();
}
