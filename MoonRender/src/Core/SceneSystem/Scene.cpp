#include <algorithm>
#include <string>
#include <tinyxml2.h>
#include <tracy/Tracy.hpp>
#include <Ecs/MaterialOps.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/ResourceManagement/MaterialManager.h>
#include <Core/ResourceManagement/ModelManager.h>
#include <Core/SceneSystem/Scene.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/RenderableOps.h>
#include <Core/SceneSystem/BvhService.h>


Core::SceneSystem::Scene::Scene(Ecs::ManagerSet& p_managers) : m_managers(p_managers), m_ecsScene(p_managers)
{
	bvhService = new BvhService(this);
}

Core::SceneSystem::Scene::~Scene()
{
	// Nothing is owned here any more: the rows belong to the ManagerSet and the ids to the
	// EntityManager. What is left is what the Moon side still holds for these entities - the
	// topology shapes, keyed by entity - which has to be released before the rows stop answering
	// (stage C of docs/FeatureRebuild.md).
	if (m_entityRemovedHook)
	{
		for (::Ecs::Entity const entity : m_ecsScene.GetEntities())
		{
			m_entityRemovedHook(entity);
		}
	}
	for (::Ecs::Entity const entity : m_ecsScene.GetEntities())
	{
		m_managers.DestroyEntity(entity);
	}
	m_ecsScene.Clear();
	m_entityByIndex.clear();
	m_delayEntities.clear();
	delete bvhService;
}

void Core::SceneSystem::Scene::AddDefaultCamera()
{
	::Ecs::Entity const camera = CreateEntity("Main Camera");
	// The camera is a row of the scene's CameraManager, keyed by the entity (stage S6 of
	// docs/FeatureRebuild.md): the component object that used to make one is gone.
	GetCameraManager().Create(camera, GetTransformManager());
	Ecs::TransformManager& transforms = GetTransformManager();
	Ecs::TransformManager::Instance const instance = transforms.GetInstance(camera);
	transforms.SetLocalPosition(instance, { 0.0f, 3.0f, 8.0f });
	transforms.SetLocalRotation(instance, Maths::FQuaternion({ 20.0f, 180.0f, 0.0f }));
}

void Core::SceneSystem::Scene::AddDefaultLights()
{
	::Ecs::Entity const directionalLight = CreateEntity("Directional Light", "DirectionalLight");
	// The light is a row of the scene's LightManager, and the kind of light it is is a field of
	// that row (stage S6 of docs/FeatureRebuild.md): the component class it used to be is gone,
	// and with it the object that carried the type.
	GetLightManager().Create(directionalLight, GetTransformManager());
	::Rendering::Entities::Light& light =
		GetLightManager().GetLight(GetLightManager().GetInstance(directionalLight));
	light.type = ::Rendering::Settings::ELightType::DIRECTIONAL;
	light.intensity = 1.0f;
	Ecs::TransformManager& transforms = GetTransformManager();
	Ecs::TransformManager::Instance const instance = transforms.GetInstance(directionalLight);
	transforms.SetLocalPosition(instance, { 0.0f, 10.0f, 0.0f });
	transforms.SetLocalRotation(instance, Maths::FQuaternion({ 120.0f, -40.0f, 0.0f }));
}

void Core::SceneSystem::Scene::AddDefaultReflections()
{
	::Ecs::Entity const reflectionProbe = CreateEntity("Reflection Probe");
	// The probe is a row of the scene's ReflectionProbeManager (stage S6), not a component.
	GetReflectionProbeManager().Create(reflectionProbe);
	Ecs::TransformManager& transforms = GetTransformManager();
	transforms.SetLocalPosition(transforms.GetInstance(reflectionProbe), { 0.0f, 3.0f, 0.0f });
}

void Core::SceneSystem::Scene::AddDefaultPostProcessStack()
{
	::Ecs::Entity const postProcessStack = CreateEntity("Post Process Stack", "PostProcessStack");
	// The stack is a row of the scene's PostProcessManager (stage S6), made by the manager.
	GetPostProcessManager().Create(postProcessStack);
}

void Core::SceneSystem::Scene::AddDefaultSkysphere()
{
	::Ecs::Entity const skysphere = CreateEntity("Skysphere", "SkyBox");

	// The renderable is a row of the scene's RenderableManager now (stage S6 of
	// docs/FeatureRebuild.md): no component object, nothing staged.
	Ecs::SetFrustumBehaviour(*this, skysphere, Ecs::RenderableManager::EFrustumBehaviour::DISABLED);

	auto skysphereMaterial = Global::ServiceLocator::Get<ResourceManagement::MaterialManager>().GetResource(":Materials\\Skysphere.mat");
	auto sphereModel = Global::ServiceLocator::Get<ResourceManagement::ModelManager>().GetResource(":Models\\Sphere.fbx");
	
	if (skysphereMaterial)
	{
		Ecs::SetMaterialAtIndex(*this, skysphere, 0, skysphereMaterial->DefaultInstance());
	}

	if (sphereModel)
	{
		Ecs::SetModel(*this, skysphere, sphereModel);
	}
}

void Core::SceneSystem::Scene::AddDefaultAtmosphere()
{
	::Ecs::Entity const atmosphere = CreateEntity("Atmoshpere");

	Ecs::SetFrustumBehaviour(*this, atmosphere, Ecs::RenderableManager::EFrustumBehaviour::DISABLED);

	auto atmosphereMaterial = Global::ServiceLocator::Get<ResourceManagement::MaterialManager>().GetResource(":Materials\\Atmosphere.mat");
	auto sphereModel = Global::ServiceLocator::Get<ResourceManagement::ModelManager>().GetResource(":Models\\Sphere.fbx");

	if (atmosphereMaterial)
	{
		Ecs::SetMaterialAtIndex(*this, atmosphere, 0, atmosphereMaterial->DefaultInstance());
	}

	if (sphereModel)
	{
		Ecs::SetModel(*this, atmosphere, sphereModel);
	}
}

void Core::SceneSystem::Scene::Play()
{
	m_isPlaying = true;
	// There is no per-object wake-up loop any more: the callbacks it drove (OnAwake / OnEnable /
	// OnStart) were empty on every actor, and every behaviour is a manager row (stage C of
	// docs/FeatureRebuild.md).
}

bool Core::SceneSystem::Scene::IsPlaying() const
{
	return m_isPlaying;
}

void Core::SceneSystem::Scene::Update(float p_deltaTime)
{
	ZoneScoped;
	// No per-object update loop any more: Actor's update callbacks are empty and nothing overrides
	// them (every behaviour is a manager row), so the loop that used to walk the actors is gone -
	// what is left of the frame is the delayed destroys (stage C of docs/FeatureRebuild.md).
	(void)p_deltaTime;
	{
		ZoneScopedN("DestoryEntities");
		for (::Ecs::Entity const entity : m_delayEntities) {
			RemoveEntity(entity);
		}
		m_delayEntities.clear();
	}
}

void Core::SceneSystem::Scene::FixedUpdate(float p_deltaTime)
{
	ZoneScoped;
	// See Update: there is no per-object fixed update left.
	(void)p_deltaTime;
}

void Core::SceneSystem::Scene::LateUpdate(float p_deltaTime)
{
	ZoneScoped;
	// See Update: there is no per-object late update left.
	(void)p_deltaTime;
}

Ecs::Entity Core::SceneSystem::Scene::CreateEntity(const std::string& p_name, const std::string& p_tag)
{
	// An entity is an id and its rows: the transform (the pose every placed thing has) and the
	// info row the editor reads (name, tag, active). Nothing is allocated for it (stage C of
	// docs/FeatureRebuild.md).
	::Ecs::Entity const entity = m_managers.CreateEntityWithTransform();
	// The name defaults to the creation order, the way the editor object it replaces named
	// itself: a nameless node in the tree is worse than a number.
	++m_availableID;
	std::string const name = !p_name.empty() ? p_name : std::to_string(m_availableID);
	GetEntityInfoManager().Create(entity, name, p_tag, true);
	m_ecsScene.AddEntity(entity);
	m_entityByIndex[::Ecs::GetEntityIndex(entity)] = entity;
	return entity;
}

void Core::SceneSystem::Scene::SetEntityRemovedHook(std::function<void(Ecs::Entity)> p_hook)
{
	m_entityRemovedHook = std::move(p_hook);
}

bool Core::SceneSystem::Scene::RemoveEntity(Ecs::Entity p_entity)
{
	if (!m_ecsScene.HasEntity(p_entity))
	{
		return false;
	}
	// The children come from the transform rows, so they are read before the parent's row goes:
	// destroying it makes them root nodes, and then nothing points at them any more (stage C of
	// docs/FeatureRebuild.md).
	std::vector<::Ecs::Entity> const children = Ecs::ChildrenOf(*this, p_entity);
	m_ecsScene.RemoveEntity(p_entity);
	m_entityByIndex.erase(::Ecs::GetEntityIndex(p_entity));
	DestroyEntityRows(p_entity);
	for (::Ecs::Entity const child : children)
	{
		RemoveEntity(child);
	}
	return true;
}

void Core::SceneSystem::Scene::DestroyEntityRows(Ecs::Entity p_entity)
{
	// Every row of the entity, then its id. The Moon side keeps state keyed by entity that the
	// engine cannot know about (the topology shape), and it hears about the removal here, once
	// the rows are gone.
	m_managers.DestroyEntity(p_entity);
	if (m_entityRemovedHook)
	{
		m_entityRemovedHook(p_entity);
	}
}

bool Core::SceneSystem::Scene::DelayDestroyEntity(Ecs::Entity p_entity)
{
	if (!p_entity.isNull()) {
		m_delayEntities.push_back(p_entity);
	}
	return true;
}

bool Core::SceneSystem::Scene::DelayDestroyEntities(const std::vector<Ecs::Entity>& p_entities)
{
	m_delayEntities.insert(m_delayEntities.end(), p_entities.begin(), p_entities.end());
	return true;
}

void Core::SceneSystem::Scene::CollectGarbages()
{
	// Belt and braces: the membership table is the ECS scene's, and it drops members whose entity
	// died without going through RemoveEntity (destroyed through the ManagerSet, say). The
	// index table follows it: a decoded pick must not name an entity that is not in the scene.
	m_ecsScene.Gc();
	for (auto it = m_entityByIndex.begin(); it != m_entityByIndex.end(); )
	{
		if (m_ecsScene.HasEntity(it->second))
		{
			++it;
		}
		else
		{
			it = m_entityByIndex.erase(it);
		}
	}
}

bool Core::SceneSystem::Scene::HasEntity(Ecs::Entity p_entity) const
{
	// Membership and liveness in one question - what "is this entity still part of the scene"
	// used to be asked by looking the editor object up (stage C of docs/FeatureRebuild.md).
	return m_ecsScene.HasEntity(p_entity);
}

Ecs::Entity Core::SceneSystem::Scene::EntityOfEntityIndex(uint32_t p_index) const
{
	// The index is what travels through the picking target (17 bits, see Ecs::GetEntityIndex), and
	// the table answers with the entity itself: decoding a pick no longer needs an editor object
	// (stage C of docs/FeatureRebuild.md).
	auto const it = m_entityByIndex.find(p_index);
	return it != m_entityByIndex.end() ? it->second : Ecs::Entity{};
}

std::vector<Ecs::Entity> const& Core::SceneSystem::Scene::GetEntities() const
{
	return m_ecsScene.GetEntities();
}

Ecs::Entity Core::SceneSystem::Scene::FindEntityByName(std::string_view p_name) const
{
	// The names live in the world's info manager; the scene only keeps the entities, so
	// this walks them and asks the manager - no editor object is involved.
	::Ecs::EntityInfoManager const& infos = m_managers.GetEntityInfoManager();
	for (::Ecs::Entity const entity : m_ecsScene.GetEntities())
	{
		if (infos.HasComponent(entity) && std::string_view(infos.GetName(entity)) == p_name)
		{
			return entity;
		}
	}
	return ::Ecs::Entity{};
}

Ecs::Entity Core::SceneSystem::Scene::FindEntityByTag(std::string_view p_tag) const
{
	// By the info manager row, the same lookup FindEntityByName does.
	::Ecs::EntityInfoManager const& infos = m_managers.GetEntityInfoManager();
	for (Ecs::Entity const entity : m_ecsScene.GetEntities())
	{
		if (infos.HasComponent(entity) && std::string_view(infos.GetTag(entity)) == p_tag)
		{
			return entity;
		}
	}
	return ::Ecs::Entity{};
}

::Rendering::Entities::Camera* Core::SceneSystem::Scene::FindMainCamera() const
{
	// entity-first: the camera storage is the CameraManager now, not a component pointer list
	for (Ecs::Entity entity : m_ecsScene.GetEntities())
	{
		if (!m_managers.GetCameraManager().GetInstance(entity))
		{
			continue;
		}

		if (m_managers.GetEntityInfoManager().IsActive(entity))
		{
			return &m_managers.GetCameraManager().GetCamera(m_managers.GetCameraManager().GetInstance(entity));
		}
	}

	return nullptr;
}


void Core::SceneSystem::Scene::OnSerialize(tinyxml2::XMLDocument & p_doc, tinyxml2::XMLNode * p_root)
{
	tinyxml2::XMLElement* sceneNode = p_doc.NewElement("scene");
	sceneNode->SetAttribute("version", 2);
	p_root->InsertEndChild(sceneNode);

	tinyxml2::XMLNode* actorsNode = p_doc.NewElement("actors");
	sceneNode->InsertEndChild(actorsNode);

	std::vector<Ecs::Entity> const& entities = m_ecsScene.GetEntities();
	// The document's own key for an actor is its position in the list below, not its entity id:
	// an id is an index plus a generation that the EntityManager hands out again, and a scene
	// file has to be readable in a process that never saw those entities (stage C of
	// docs/FeatureRebuild.md). version="2" is that format; a reader that does not see it cannot
	// trust <parent>.
	std::unordered_map<Ecs::Entity, int64_t, Ecs::Entity::Hasher> documentIds;
	documentIds.reserve(entities.size());
	for (size_t i = 0; i < entities.size(); ++i)
	{
		documentIds[entities[i]] = static_cast<int64_t>(i);
	}

	Ecs::EntityInfoManager const& infos = m_managers.GetEntityInfoManager();
	Ecs::TransformManager const& transforms = m_managers.GetTransformManager();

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
		if (::Ecs::Entity const parent = Ecs::ParentOf(*this, entity); !parent.isNull())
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

		/* The pose is the entity's transform row (stage S6 of docs/FeatureRebuild.md). */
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

void Core::SceneSystem::Scene::OnDeserialize(tinyxml2::XMLDocument & p_doc, tinyxml2::XMLNode * p_root)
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

	// version 2 parents are document ids (see OnSerialize); an older file wrote actor ids, which
	// no longer exist. Such a file loads flat rather than under the wrong parent.
	bool const documentIds = sceneElement != nullptr
		&& sceneElement->IntAttribute("version", 1) >= 2;

	std::vector<Ecs::Entity> byDocumentOrder;
	std::vector<int64_t> parents;

	Ecs::EntityInfoManager& infos = m_managers.GetEntityInfoManager();
	Ecs::TransformManager& transforms = m_managers.GetTransformManager();

	for (tinyxml2::XMLElement* currentActor = actorsRoot->FirstChildElement("actor");
		currentActor != nullptr;
		currentActor = currentActor->NextSiblingElement("actor"))
	{
		std::string name;
		Core::Helpers::Serializer::DeserializeString(p_doc, currentActor, "name", name);

		std::string tag;
		Core::Helpers::Serializer::DeserializeString(p_doc, currentActor, "tag", tag);

		::Ecs::Entity const entity = CreateEntity(name, tag);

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
					// The pose lives in the entity's transform row (stage S6). Nothing else is
					// read any more: what a scene carries is the managers' rows.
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

	m_availableID = std::max<int64_t>(m_availableID, static_cast<int64_t>(byDocumentOrder.size()));

	/* We recreate the hierarchy of the scene by attaching children to their parents: the parent
	 * is a 1-based position in this file's actor list, 0 meaning "root". */
	for (size_t i = 0; i < byDocumentOrder.size(); ++i)
	{
		int64_t const parent = parents[i];
		if (parent > 0 && static_cast<size_t>(parent) <= byDocumentOrder.size())
		{
			Ecs::SetParent(*this, byDocumentOrder[i], byDocumentOrder[static_cast<size_t>(parent) - 1]);
		}
	}
}

void Core::SceneSystem::Scene::BuildSceneBvh()
{
	ZoneScoped;
	bvhService->Clear();
	int i = 0;
	std::vector<::Rendering::Geometry::bbox> bounds;
	std::vector<MeshInstance>meshInstances;
	std::vector<::Rendering::Data::MaterialInstance*> matrialLists;
	std::vector<::Rendering::Resources::Mesh*>sceneMeshes;
	for (Ecs::Entity entity : m_ecsScene.GetEntities())
	{
		auto const renderable = m_managers.GetRenderableManager().GetInstance(entity);
		if (!renderable)
		{
			continue;
		}

		if (m_managers.GetEntityInfoManager().IsActive(entity))
		{
			if (m_managers.GetEntityInfoManager().GetName(entity) == "Skysphere") {
				continue;
			}
			
			auto model = m_managers.GetRenderableManager().GetModel(renderable);
			// the material list is a manager row, not a component handle
			auto const materialInstance = m_managers.GetMaterialManager().GetInstance(entity);
			if (model != nullptr && materialInstance != 0) {
				auto const& materials = m_managers.GetMaterialManager().Get(materialInstance).materials;
				auto const& transforms = m_managers.GetTransformManager();
				auto matrix = transforms.GetWorldMatrix(transforms.GetInstance(entity));
				for (auto& m: model->GetMeshes()) {
					bool isTriMesh = m->GetPrimitiveMode() == ::Rendering::Settings::EPrimitiveMode::TRIANGLES;
					auto meshInstaceBox=m->GetBoundingBox().transform(matrix);
					if (isTriMesh&&meshInstaceBox.isValid()) {
						bounds.push_back(meshInstaceBox);

						//figure out  the matId
						int materialId = -1;
						if (isTriMesh) {
							auto meshMat = materials.at(m->GetMaterialIndex()[0]);
							for (int j = 0;j < matrialLists.size();j++) {
								if (matrialLists[j] == meshMat) {
									materialId = j;
									break;
								}
							}
							if (materialId == -1) {
								materialId = static_cast<int>(matrialLists.size());
								matrialLists.push_back(meshMat);
								bvhService->AddMaterial(meshMat);
							}
						}

						//figure out the meshId in the sceneMeshes if not find,push back the mesh to sceneMeshes
						int meshId = -1;
						for (int i = 0;i < sceneMeshes.size();i++) {
							if (sceneMeshes[i] == m) {
								meshId = i;
								break;
							}
						}
						if (meshId == -1) {
							meshId = static_cast<int>(sceneMeshes.size());
							sceneMeshes.push_back(m);
						}
						//push back the mesh instance
						MeshInstance meshInstance(entity, meshId, matrix, materialId);
						meshInstances.push_back(meshInstance);
					}
				}
			}
		}
	}
	// Build BVH
	//
	// Only the scene's own BVHs are built here, from the instance boxes. The per-mesh
	// BVHs - which the path tracer walks for its node array, and which are the expensive
	// half of a load - are built by the ray tracing itself, the first time it runs after
	// the scene changed (see BvhService::BuildTracingData): nothing else needs them.
	if (meshInstances.size()>0) {
		bvhService->Process(bounds, sceneMeshes, meshInstances, /*p_buildTracingData*/ false);
	}
}

bool Core::SceneSystem::Scene::RayHit(const::Rendering::Geometry::Ray& ray, HitRes& outRes)
{
	return bvhService->RayHit(ray, outRes);
}

bool Core::SceneSystem::Scene::ClipRayHit(const::Rendering::Geometry::Ray& ray, const Maths::FVector4& plane, HitRes& outRes)
{
	return bvhService->ClipRayHit(ray,plane, outRes);
}

bool Core::SceneSystem::Scene::RayIteratorHit(const::Rendering::Geometry::Ray& ray,  HitRes& outRes)
{
	return bvhService->RayIteratorHit(ray, outRes);
}

bool Core::SceneSystem::Scene::PointPick(const Maths::FMatrix4& viewPortMatrix, int x, int y, float tolerance, PointPickRes& out)
{
	return bvhService->PointPick(viewPortMatrix,x,y,tolerance,out);
}

::Rendering::Geometry::Bvh* Core::SceneSystem::Scene::GetBvh()
{
	return bvhService->m_sceneBvh;
}

void Core::SceneSystem::Scene::computeBoundingBox()
{
	m_sceneBoundingBox = ::Rendering::Geometry::bbox();
	// The BVH is the cheap answer, but only when it holds bounds: a BVH that was built
	// while the scene had no triangle mesh in it keeps the default (empty) box, and
	// handing that out as the scene box gives every caller infinities to work with.
	if (bvhService->m_sceneBvh && bvhService->m_sceneBvh->m_bounds.isValid()) {
		m_sceneBoundingBox = bvhService->m_sceneBvh->Bounds();
	}
	else
	{
		for (Ecs::Entity entity : m_ecsScene.GetEntities())
		{
			auto const renderable = m_managers.GetRenderableManager().GetInstance(entity);
			if (!renderable)
			{
				continue;
			}

			if (m_managers.GetEntityInfoManager().IsActive(entity))
			{
				auto model = m_managers.GetRenderableManager().GetModel(renderable);
				if (model) {
					auto const& transforms = m_managers.GetTransformManager();
					auto matrix = transforms.GetWorldMatrix(transforms.GetInstance(entity));
					for (auto& m : model->GetMeshes()) {
						m_sceneBoundingBox.grow(m->GetBoundingBox().transform(matrix));
					}
				}
			}
		}
	}
}
