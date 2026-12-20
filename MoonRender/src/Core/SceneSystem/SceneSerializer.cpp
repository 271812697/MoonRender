#include <Core/SceneSystem/SceneSerializer.h>

#include <Core/Engine.h>
#include <Core/Helpers/Serializer.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>

#include <tinyxml2.h>

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

void Core::SceneSystem::SceneSerializer::Serialize(
	Ecs::Scene const& p_scene, tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_root)
{
	tinyxml2::XMLElement* sceneNode = p_doc.NewElement("scene");
	sceneNode->SetAttribute("version", 2);
	p_root->InsertEndChild(sceneNode);

	tinyxml2::XMLNode* actorsNode = p_doc.NewElement("actors");
	sceneNode->InsertEndChild(actorsNode);

	std::vector<Ecs::Entity> const& entities = p_scene.GetEntities();
	// The document's own key for an actor is its position in the list below, not its entity id:
	// an id is an index plus a generation that the EntityManager hands out again, and a scene
	// file has to be readable in a process that never saw those entities. version="2" is that
	// format; a reader that does not see it cannot trust <parent>.
	std::unordered_map<Ecs::Entity, int64_t, Ecs::Entity::Hasher> documentIds;
	documentIds.reserve(entities.size());
	for (size_t i = 0; i < entities.size(); ++i)
	{
		documentIds[entities[i]] = static_cast<int64_t>(i);
	}

	Ecs::EntityInfoManager const& infos = p_scene.GetManagers().GetEntityInfoManager();
	Ecs::TransformManager const& transforms = p_scene.GetManagers().GetTransformManager();

	for (Ecs::Entity const entity : entities)
	{
		tinyxml2::XMLNode* actorNode = p_doc.NewElement("actor");
		actorsNode->InsertEndChild(actorNode);

		Core::Helpers::Serializer::SerializeString(p_doc, actorNode, "name", infos.GetName(entity));
		Core::Helpers::Serializer::SerializeString(p_doc, actorNode, "tag", infos.GetTag(entity));
		Core::Helpers::Serializer::SerializeBoolean(p_doc, actorNode, "active", infos.IsActiveSelf(entity));
		Core::Helpers::Serializer::SerializeInt64(p_doc, actorNode, "id", documentIds[entity]);
		// A document id, not a parent's own: 0 is the root of the document (no parent).
		int64_t parentId = 0;
		if (Ecs::Entity const parent = Ecs::ParentOf(p_scene, entity); !parent.isNull())
		{
			auto const found = documentIds.find(parent);
			if (found != documentIds.end())
			{
				parentId = found->second + 1;
			}
		}
		Core::Helpers::Serializer::SerializeInt64(p_doc, actorNode, "parent", parentId);

		tinyxml2::XMLNode* componentsNode = p_doc.NewElement("components");
		actorNode->InsertEndChild(componentsNode);

		/* The pose is the entity's transform row. */
		{
			tinyxml2::XMLNode* componentNode = p_doc.NewElement("component");
			componentsNode->InsertEndChild(componentNode);
			Core::Helpers::Serializer::SerializeString(p_doc, componentNode, "type", "Transform");
			tinyxml2::XMLElement* data = p_doc.NewElement("data");
			componentNode->InsertEndChild(data);
			Ecs::TransformManager::Instance const instance = transforms.GetInstance(entity);
			Core::Helpers::Serializer::SerializeVec3(p_doc, data, "position", transforms.GetLocalPosition(instance));
			Core::Helpers::Serializer::SerializeQuat(p_doc, data, "rotation", transforms.GetLocalRotation(instance));
			Core::Helpers::Serializer::SerializeVec3(p_doc, data, "scale", transforms.GetLocalScale(instance));
		}

		tinyxml2::XMLNode* behavioursNode = p_doc.NewElement("behaviours");
		actorNode->InsertEndChild(behavioursNode);
	}
}

void Core::SceneSystem::SceneSerializer::Deserialize(
	Core::Engine& p_engine, Ecs::Scene& p_scene, tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_root)
{
	// What we were handed is either the <scene> element itself or a node that has one (the
	// document root a file is read through), and the actors hang in either.
	tinyxml2::XMLElement* sceneElement = p_root->ToElement();
	if (sceneElement == nullptr || std::string_view(sceneElement->Name()) != "scene")
	{
		sceneElement = p_root->FirstChildElement("scene");
	}
	tinyxml2::XMLNode* actorsRoot = p_root->FirstChildElement("actors");
	if (actorsRoot == nullptr && sceneElement != nullptr)
	{
		actorsRoot = sceneElement->FirstChildElement("actors");
	}
	if (actorsRoot == nullptr)
	{
		return;
	}

	// version 2 parents are document ids (see Serialize); an older file wrote actor ids, which
	// no longer exist. Such a file loads flat rather than under the wrong parent.
	bool const documentIds = sceneElement != nullptr
		&& sceneElement->IntAttribute("version", 1) >= 2;

	std::vector<Ecs::Entity> byDocumentOrder;
	std::vector<int64_t> parents;

	Ecs::EntityInfoManager& infos = p_scene.GetManagers().GetEntityInfoManager();
	Ecs::TransformManager& transforms = p_scene.GetManagers().GetTransformManager();

	for (tinyxml2::XMLElement* currentActor = actorsRoot->FirstChildElement("actor");
		currentActor != nullptr;
		currentActor = currentActor->NextSiblingElement("actor"))
	{
		std::string name;
		Core::Helpers::Serializer::DeserializeString(p_doc, currentActor, "name", name);

		std::string tag;
		Core::Helpers::Serializer::DeserializeString(p_doc, currentActor, "tag", tag);

		Ecs::Entity const entity = p_engine.CreateEntity(name, tag);
		p_scene.AddEntity(entity);

		bool active = true;
		Core::Helpers::Serializer::DeserializeBoolean(p_doc, currentActor, "active", active);
		infos.SetActiveSelf(entity, active);

		int64_t parent = 0;
		Core::Helpers::Serializer::DeserializeInt64(p_doc, currentActor, "parent", parent);
		parents.push_back(documentIds ? parent : 0);

		{
			tinyxml2::XMLNode* componentsRoot = currentActor->FirstChildElement("components");
			if (componentsRoot)
			{
				for (tinyxml2::XMLElement* currentComponent = componentsRoot->FirstChildElement("component");
					currentComponent != nullptr;
					currentComponent = currentComponent->NextSiblingElement("component"))
				{
					tinyxml2::XMLElement* type = currentComponent->FirstChildElement("type");
					tinyxml2::XMLElement* data = currentComponent->FirstChildElement("data");
					// The pose lives in the entity's transform row. Nothing else is read: what a
					// scene carries is the managers' rows.
					if (type != nullptr && type->GetText() != nullptr
						&& std::string_view(type->GetText()) == "Transform"
						&& data != nullptr)
					{
						Ecs::TransformManager::Instance const instance = transforms.GetInstance(entity);
						transforms.SetLocalPosition(
							instance, Core::Helpers::Serializer::DeserializeVec3(p_doc, data, "position"));
						transforms.SetLocalRotation(
							instance, Core::Helpers::Serializer::DeserializeQuat(p_doc, data, "rotation"));
						transforms.SetLocalScale(
							instance, Core::Helpers::Serializer::DeserializeVec3(p_doc, data, "scale"));
					}
				}
			}
		}

		byDocumentOrder.push_back(entity);
	}

	/* We recreate the hierarchy of the scene by attaching children to their parents: the parent
	 * is a 1-based position in this file's actor list, 0 meaning "root". */
	for (size_t i = 0; i < byDocumentOrder.size(); ++i)
	{
		int64_t const parent = parents[i];
		if (parent > 0 && static_cast<size_t>(parent) <= byDocumentOrder.size())
		{
			Ecs::SetParent(p_scene, byDocumentOrder[i], byDocumentOrder[static_cast<size_t>(parent) - 1]);
		}
	}
}
