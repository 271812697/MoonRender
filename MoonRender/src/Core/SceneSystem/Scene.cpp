#include <algorithm>
#include <string>
#include <tinyxml2.h>
#include <tracy/Tracy.hpp>
#include <Ecs/MaterialOps.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/ResourceManagement/MaterialManager.h>
#include <Core/ResourceManagement/ModelManager.h>
#include <Core/SceneSystem/Scene.h>
#include <Ecs/RenderableOps.h>
#include <Core/SceneSystem/BvhService.h>


Core::SceneSystem::Scene::Scene(Ecs::ManagerSet& p_managers) : m_managers(p_managers), m_ecsScene(p_managers)
{
	bvhService = new BvhService(this);
}

Core::SceneSystem::Scene::~Scene()
{
	// Detach first, then delete: detaching takes each actor's transform column out of the manager and
	// drops its info row, so the destructor's own "detach from parent" has nothing left to call.
	// Deleting straight away left it calling into manager rows that were already gone, which tripped
	// the node assertions in a debug build (stage C of docs/FeatureRebuild.md).
	for (auto const& owned : m_actorByEntity)
	{
		if (owned.second != nullptr)
		{
			owned.second->DetachFromScene();
		}
	}
	for (auto const& owned : m_actorByEntity)
	{
		delete owned.second;
	}
	m_actorByEntity.clear();
	m_actorByEntityIndex.clear();
	m_entityByIndex.clear();
	m_actorIdMap.clear();
	delete bvhService;
}

void Core::SceneSystem::Scene::AddDefaultCamera()
{
	auto& camera = CreateActor("Main Camera");
	// The camera is a row of the scene's CameraManager, keyed by the entity (stage S6 of
	// docs/FeatureRebuild.md): the component object that used to make one is gone.
	GetCameraManager().Create(camera.GetEntity(), GetTransformManager());
	camera.transform.SetLocalPosition({ 0.0f, 3.0f, 8.0f });
	camera.transform.SetLocalRotation(Maths::FQuaternion({ 20.0f, 180.0f, 0.0f }));
}

void Core::SceneSystem::Scene::AddDefaultLights()
{
	auto& directionalLight = CreateActor("Directional Light");
	directionalLight.SetTag("DirectionalLight");
	// The light is a row of the scene's LightManager, and the kind of light it is is a field of
	// that row (stage S6 of docs/FeatureRebuild.md): the component class it used to be is gone,
	// and with it the object that carried the type.
	GetLightManager().Create(directionalLight.GetEntity(), GetTransformManager());
	::Rendering::Entities::Light& light =
		GetLightManager().GetLight(GetLightManager().GetInstance(directionalLight.GetEntity()));
	light.type = ::Rendering::Settings::ELightType::DIRECTIONAL;
	light.intensity = 1.0f;
	directionalLight.transform.SetLocalPosition({ 0.0f, 10.0f, 0.0f });
	directionalLight.transform.SetLocalRotation(Maths::FQuaternion({ 120.0f, -40.0f, 0.0f }));
}

void Core::SceneSystem::Scene::AddDefaultReflections()
{
	auto& reflectionProbe = CreateActor("Reflection Probe");
	// The probe is a row of the scene's ReflectionProbeManager (stage S6), not a component.
	GetReflectionProbeManager().Create(reflectionProbe.GetEntity());
	reflectionProbe.transform.SetLocalPosition({ 0.0f, 3.0f, 0.0f });
}

void Core::SceneSystem::Scene::AddDefaultPostProcessStack()
{
	auto& postProcessStack = CreateActor("Post Process Stack");
	postProcessStack.SetTag("PostProcessStack");
	// The stack is a row of the scene's PostProcessManager (stage S6), made by the manager.
	GetPostProcessManager().Create(postProcessStack.GetEntity());
}

void Core::SceneSystem::Scene::AddDefaultSkysphere()
{
	auto& skysphere = CreateActor("Skysphere");
	skysphere.SetTag("SkyBox");

	// The renderable is a row of the scene's RenderableManager now (stage S6 of
	// docs/FeatureRebuild.md): no component object, nothing staged.
	Ecs::SetFrustumBehaviour(skysphere, Ecs::RenderableManager::EFrustumBehaviour::DISABLED);

	auto skysphereMaterial = Global::ServiceLocator::Get<ResourceManagement::MaterialManager>().GetResource(":Materials\\Skysphere.mat");
	auto sphereModel = Global::ServiceLocator::Get<ResourceManagement::ModelManager>().GetResource(":Models\\Sphere.fbx");
	
	if (skysphereMaterial)
	{
		Ecs::SetMaterialAtIndex(skysphere, 0, skysphereMaterial->DefaultInstance());
	}

	if (sphereModel)
	{
		Ecs::SetModel(skysphere, sphereModel);
	}
}

void Core::SceneSystem::Scene::AddDefaultAtmosphere()
{
	auto& atmosphere = CreateActor("Atmoshpere");

	Ecs::SetFrustumBehaviour(atmosphere, Ecs::RenderableManager::EFrustumBehaviour::DISABLED);

	auto atmosphereMaterial = Global::ServiceLocator::Get<ResourceManagement::MaterialManager>().GetResource(":Materials\\Atmosphere.mat");
	auto sphereModel = Global::ServiceLocator::Get<ResourceManagement::ModelManager>().GetResource(":Models\\Sphere.fbx");

	if (atmosphereMaterial)
	{
		Ecs::SetMaterialAtIndex(atmosphere, 0, atmosphereMaterial->DefaultInstance());
	}

	if (sphereModel)
	{
		Ecs::SetModel(atmosphere, sphereModel);
	}
}

void Core::SceneSystem::Scene::Play()
{
	m_isPlaying = true;
	std::vector<ECS::Actor*> const actors = GetActors();

	/* Wake up actors to allow them to react to OnEnable, OnDisable and OnDestroy, */
	std::for_each(actors.begin(), actors.end(), [](ECS::Actor * p_element) { p_element->SetSleeping(false); });

	std::for_each(actors.begin(), actors.end(), [](ECS::Actor * p_element) { if (p_element->IsActive()) p_element->OnAwake(); });
	std::for_each(actors.begin(), actors.end(), [](ECS::Actor * p_element) { if (p_element->IsActive()) p_element->OnEnable(); });
	std::for_each(actors.begin(), actors.end(), [](ECS::Actor * p_element) { if (p_element->IsActive()) p_element->OnStart(); });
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

Core::ECS::Actor& Core::SceneSystem::Scene::CreateActor()
{
	return CreateActor("New Actor");
}

Core::ECS::Entity Core::SceneSystem::Scene::CreateEntity(const std::string& p_name, const std::string& p_tag)
{
	return CreateActor(p_name, p_tag).GetEntity();
}

Core::ECS::Actor& Core::SceneSystem::Scene::CreateActor(const std::string& p_name, const std::string& p_tag)
{
	Core::ECS::Actor* actor = new Core::ECS::Actor(m_availableID++, p_name != "" ? p_name : std::to_string(m_availableID), p_tag, m_isPlaying);
	m_actorIdMap[actor->GetID()] = actor;
	ECS::Actor& instance = *actor;
	instance.SetScene(*this);
	m_ecsScene.AddEntity(instance.GetEntity());
	m_actorByEntity[instance.GetEntity()] = actor;
	m_actorByEntityIndex[::Ecs::GetEntityIndex(instance.GetEntity())] = actor;
	m_entityByIndex[::Ecs::GetEntityIndex(instance.GetEntity())] = instance.GetEntity();

	if (m_isPlaying)
	{
		instance.SetSleeping(false);
		if (instance.IsActive())
		{
			instance.OnAwake();
			instance.OnEnable();
			instance.OnStart();
		}
	}
	return instance;
}
void Core::SceneSystem::Scene::RemoveActor(ECS::Actor* p_target)
{
	if (p_target == nullptr || GetActor(p_target->GetEntity()) != p_target)
	{
		return;
	}

	m_actorIdMap.erase(p_target->GetID());
	// The children come from the transform rows, so they have to be read before the detach
	// destroys this actor row (stage C of docs/FeatureRebuild.md).
	std::vector<Core::ECS::Actor*> const childs = p_target->GetChildren();
	::Ecs::Entity const removed = p_target->GetEntity();
	ForgetEntity(removed);
	p_target->DetachFromScene();
	// The Moon side keeps state keyed by entity that the engine cannot know about (the topology
	// shape): it hears about the removal here, once the rows are gone.
	if (m_entityRemovedHook)
	{
		m_entityRemovedHook(removed);
	}
	for (Core::ECS::Actor* child : childs)
	{
		RemoveActor(child);
	}
	for (Core::ECS::Actor* child : childs)
	{
		delete child;
	}
}

void Core::SceneSystem::Scene::SetEntityRemovedHook(std::function<void(ECS::Entity)> p_hook)
{
	m_entityRemovedHook = std::move(p_hook);
}

bool Core::SceneSystem::Scene::RemoveEntity(ECS::Entity p_entity)
{

	// What a consumer that only has an entity needs (stage C of docs/FeatureRebuild.md): remove the
	// entity from the scene, then destroy the editor object that stood for it.
	Core::ECS::Actor* actor = GetActor(p_entity);
	if (actor == nullptr)
	{
		return false;
	}
	RemoveActor(actor);
	delete actor;
	return true;
}

void Core::SceneSystem::Scene::AddActor(ECS::Actor* p_target)
{
	if (p_target != nullptr) {
		m_actorIdMap[p_target->GetID()] = p_target;
		ECS::Actor& instance = *p_target;
		instance.SetScene(*this);
		m_ecsScene.AddEntity(instance.GetEntity());
		m_actorByEntity[instance.GetEntity()] = p_target;
		m_actorByEntityIndex[::Ecs::GetEntityIndex(instance.GetEntity())] = p_target;
		m_entityByIndex[::Ecs::GetEntityIndex(instance.GetEntity())] = instance.GetEntity();

		if (m_isPlaying)
		{
			instance.SetSleeping(false);
			if (instance.IsActive())
			{
				instance.OnAwake();
				instance.OnEnable();
				instance.OnStart();
			}
		}
	}
}

bool Core::SceneSystem::Scene::DestroyActor(ECS::Actor& p_target)
{
	if (GetActor(p_target.GetEntity()) != &p_target)
	{
		return false;
	}

	m_actorIdMap.erase(p_target.GetID());
	ECS::Entity const entity = p_target.GetEntity();
	delete &p_target;
	ForgetEntity(entity);
	return true;
}

bool Core::SceneSystem::Scene::DelayDestroyActor(ECS::Actor& p_target)
{
	return DelayDestroyEntity(p_target.GetEntity());
}

bool Core::SceneSystem::Scene::DelayDestroyActor(const std::vector<ECS::Actor*>& p_target)
{
	std::vector<::Ecs::Entity> entities;
	entities.reserve(p_target.size());
	for (ECS::Actor* actor : p_target) {
		if (actor != nullptr) {
			entities.push_back(actor->GetEntity());
		}
	}
	return DelayDestroyEntities(entities);
}

bool Core::SceneSystem::Scene::DelayDestroyEntity(ECS::Entity p_entity)
{
	if (!p_entity.isNull()) {
		m_delayEntities.push_back(p_entity);
	}
	return true;
}

bool Core::SceneSystem::Scene::DelayDestroyEntities(const std::vector<ECS::Entity>& p_entities)
{
	m_delayEntities.insert(m_delayEntities.end(), p_entities.begin(), p_entities.end());
	return true;
}

void Core::SceneSystem::Scene::CollectGarbages()
{
	for (ECS::Actor* actor : GetActors())
	{
		if (!actor->IsAlive())
		{
			ForgetEntity(actor->GetEntity());
			delete actor;
		}
	}

	// Belt and braces: the membership table is the ECS scene's, and it drops members whose
	// entity died without going through ForgetEntity (a delayed destroy, say).
	m_ecsScene.Gc();
}

void Core::SceneSystem::Scene::ForgetEntity(ECS::Entity p_entity)
{
	m_ecsScene.RemoveEntity(p_entity);
	m_actorByEntity.erase(p_entity);
	m_actorByEntityIndex.erase(::Ecs::GetEntityIndex(p_entity));
	m_entityByIndex.erase(::Ecs::GetEntityIndex(p_entity));
}

Core::ECS::Actor* Core::SceneSystem::Scene::GetActor(ECS::Entity p_entity) const
{
	auto const it = m_actorByEntity.find(p_entity);
	return it != m_actorByEntity.end() ? it->second : nullptr;
}

Core::ECS::Actor* Core::SceneSystem::Scene::GetActorByEntityIndex(uint32_t p_index) const
{
	auto const it = m_actorByEntityIndex.find(p_index);
	return it != m_actorByEntityIndex.end() ? it->second : nullptr;
}

Core::ECS::Entity Core::SceneSystem::Scene::EntityOfEntityIndex(uint32_t p_index) const
{
	// The index is what travels through the picking target (17 bits, see Ecs::GetEntityIndex), and
	// the table answers with the entity itself: decoding a pick no longer needs an editor object
	// (stage C of docs/FeatureRebuild.md).
	auto const it = m_entityByIndex.find(p_index);
	return it != m_entityByIndex.end() ? it->second : Core::ECS::Entity{};
}

std::vector<Core::ECS::Entity> const& Core::SceneSystem::Scene::GetEntities() const
{
	return m_ecsScene.GetEntities();
}

Core::ECS::Actor* Core::SceneSystem::Scene::FindActorByName(const std::string& p_name) const
{
	// By the info manager row, not by walking editor objects (stage C).
	return GetActor(FindEntityByName(p_name));
}

Core::ECS::Entity Core::SceneSystem::Scene::FindEntityByName(std::string_view p_name) const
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

Core::ECS::Actor* Core::SceneSystem::Scene::FindActorByTag(const std::string & p_tag) const{
	// By the info manager row, not by walking editor objects (stage C).
	::Ecs::EntityInfoManager const& infos = m_managers.GetEntityInfoManager();
	for (ECS::Entity const entity : m_ecsScene.GetEntities())
	{
		if (infos.HasComponent(entity) && infos.GetTag(entity) == p_tag)
		{
			return GetActor(entity);
		}
	}
	return nullptr;
}

Core::ECS::Actor* Core::SceneSystem::Scene::FindActorByID(int64_t p_id) const
{
	if (m_actorIdMap.find(p_id) != m_actorIdMap.end()) {
		return m_actorIdMap.at(p_id);
	}
    return nullptr;
}


int64_t Core::SceneSystem::Scene::GetAvailableID() 
{
	return m_availableID++;
}

std::vector<std::reference_wrapper<Core::ECS::Actor>> Core::SceneSystem::Scene::FindActorsByName(const std::string & p_name) const
{
	std::vector<std::reference_wrapper<Core::ECS::Actor>> actors;

	for (ECS::Actor* actor : GetActors())
	{
		if (actor->GetName() == p_name)
			actors.push_back(std::ref(*actor));
	}

	return actors;
}

std::vector<std::reference_wrapper<Core::ECS::Actor>> Core::SceneSystem::Scene::FindActorsByTag(const std::string & p_tag) const
{
	std::vector<std::reference_wrapper<Core::ECS::Actor>> actors;

	for (ECS::Actor* actor : GetActors())
	{
		if (actor->GetTag() == p_tag)
			actors.push_back(std::ref(*actor));
	}

	return actors;
}

::Rendering::Entities::Camera* Core::SceneSystem::Scene::FindMainCamera() const
{
	// entity-first: the camera storage is the CameraManager now, not a component pointer list
	for (Core::ECS::Entity entity : m_ecsScene.GetEntities())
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

std::vector<Core::ECS::Actor*> Core::SceneSystem::Scene::GetActors() const
{
	// The entity list is the truth (stage C of docs/FeatureRebuild.md); the actor objects are a
	// lookup per entity, not a second list to be kept in step.
	std::vector<Core::ECS::Actor*> actors;
	actors.reserve(m_ecsScene.GetEntities().size());
	for (ECS::Entity const entity : m_ecsScene.GetEntities())
	{
		if (Core::ECS::Actor* actor = GetActor(entity))
		{
			actors.push_back(actor);
		}
	}
	return actors;
}


void Core::SceneSystem::Scene::OnSerialize(tinyxml2::XMLDocument & p_doc, tinyxml2::XMLNode * p_root)
{
	tinyxml2::XMLNode* sceneNode = p_doc.NewElement("scene");
	p_root->InsertEndChild(sceneNode);

	tinyxml2::XMLNode* actorsNode = p_doc.NewElement("actors");
	sceneNode->InsertEndChild(actorsNode);

	for (ECS::Actor* actor : GetActors())
	{
		actor->OnSerialize(p_doc, actorsNode);
	}
}

void Core::SceneSystem::Scene::OnDeserialize(tinyxml2::XMLDocument & p_doc, tinyxml2::XMLNode * p_root)
{
	tinyxml2::XMLNode* actorsRoot = p_root->FirstChildElement("actors");

	if (actorsRoot)
	{
		tinyxml2::XMLElement* currentActor = actorsRoot->FirstChildElement("actor");

		int64_t maxID = 1;

		while (currentActor)
		{
			auto& actor = CreateActor();
			actor.OnDeserialize(p_doc, currentActor);
			maxID = std::max(actor.GetID() + 1, maxID);
			currentActor = currentActor->NextSiblingElement("actor");
		}

		m_availableID = maxID;

		/* We recreate the hierarchy of the scene by attaching children to their parents */
		for (ECS::Actor* actor : GetActors())
		{
			if (actor->GetParentID() > 0)
			{
				if (auto found = FindActorByID(actor->GetParentID()); found)
					actor->SetParent(*found);
			}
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
	for (Core::ECS::Entity entity : m_ecsScene.GetEntities())
	{
		auto const renderable = m_managers.GetRenderableManager().GetInstance(entity);
		if (!renderable)
		{
			continue;
		}

		Core::ECS::Actor* actor = GetActor(entity);
		if (actor == nullptr)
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
						MeshInstance meshInstance(actor->GetEntity(), actor, meshId, matrix, materialId);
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
		for (Core::ECS::Entity entity : m_ecsScene.GetEntities())
		{
			auto const renderable = m_managers.GetRenderableManager().GetInstance(entity);
			if (!renderable)
			{
				continue;
			}

			Core::ECS::Actor* actor = GetActor(entity);
			if (actor != nullptr && m_managers.GetEntityInfoManager().IsActive(entity))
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
