#include <Core/SceneSystem/SceneDefaults.h>

#include <Core/Engine.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/ResourceManagement/MaterialManager.h>
#include <Core/ResourceManagement/ModelManager.h>
#include <Ecs/MaterialOps.h>
#include <Ecs/RenderableOps.h>
#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>

namespace
{
	/// Creates an entity through the engine and enters it in the scene.
	Ecs::Entity CreateEntity(Core::Engine& p_engine, Ecs::Scene& p_scene,
			const std::string& p_name, const std::string& p_tag = {})
	{
		Ecs::Entity const entity = p_engine.CreateEntity(p_name, p_tag);
		p_scene.AddEntity(entity);
		return entity;
	}
}

void Core::SceneSystem::AddDefaultCamera(Core::Engine& p_engine, Ecs::Scene& p_scene)
{
	Ecs::Entity const camera = CreateEntity(p_engine, p_scene, "Main Camera");
	Ecs::TransformManager& transforms = p_engine.GetManagers().GetTransformManager();
	p_engine.GetManagers().GetCameraManager().Create(camera, transforms);
	Ecs::TransformManager::Instance const instance = transforms.GetInstance(camera);
	transforms.SetLocalPosition(instance, { 0.0f, 3.0f, 8.0f });
	transforms.SetLocalRotation(instance, Maths::FQuaternion({ 20.0f, 180.0f, 0.0f }));
}

void Core::SceneSystem::AddDefaultLights(Core::Engine& p_engine, Ecs::Scene& p_scene)
{
	Ecs::Entity const directionalLight = CreateEntity(
		p_engine, p_scene, "Directional Light", "DirectionalLight");
	Ecs::TransformManager& transforms = p_engine.GetManagers().GetTransformManager();
	p_engine.GetManagers().GetLightManager().Create(directionalLight, transforms);
	::Rendering::Entities::Light& light =
		p_engine.GetManagers().GetLightManager().GetLight(p_engine.GetManagers().GetLightManager().GetInstance(directionalLight));
	light.type = ::Rendering::Settings::ELightType::DIRECTIONAL;
	light.intensity = 1.0f;
	Ecs::TransformManager::Instance const instance = transforms.GetInstance(directionalLight);
	transforms.SetLocalPosition(instance, { 0.0f, 10.0f, 0.0f });
	transforms.SetLocalRotation(instance, Maths::FQuaternion({ 120.0f, -40.0f, 0.0f }));
}

void Core::SceneSystem::AddDefaultReflections(Core::Engine& p_engine, Ecs::Scene& p_scene)
{
	Ecs::Entity const reflectionProbe = CreateEntity(p_engine, p_scene, "Reflection Probe");
	p_engine.GetManagers().GetReflectionProbeManager().Create(reflectionProbe);
	Ecs::TransformManager& transforms = p_engine.GetManagers().GetTransformManager();
	transforms.SetLocalPosition(transforms.GetInstance(reflectionProbe), { 0.0f, 3.0f, 0.0f });
}

void Core::SceneSystem::AddDefaultPostProcessStack(Core::Engine& p_engine, Ecs::Scene& p_scene)
{
	Ecs::Entity const postProcessStack = CreateEntity(
		p_engine, p_scene, "Post Process Stack", "PostProcessStack");
	p_engine.GetManagers().GetPostProcessManager().Create(postProcessStack);
}

void Core::SceneSystem::AddDefaultSkysphere(Core::Engine& p_engine, Ecs::Scene& p_scene)
{
	Ecs::Entity const skysphere = CreateEntity(p_engine, p_scene, "Skysphere", "SkyBox");
	Ecs::SetFrustumBehaviour(p_scene, skysphere, Ecs::RenderableManager::EFrustumBehaviour::DISABLED);

	auto skysphereMaterial = Global::ServiceLocator::Get<ResourceManagement::MaterialManager>().GetResource(":Materials\\Skysphere.mat");
	auto sphereModel = Global::ServiceLocator::Get<ResourceManagement::ModelManager>().GetResource(":Models\\Sphere.fbx");

	if (skysphereMaterial)
	{
		Ecs::SetMaterialAtIndex(p_scene, skysphere, 0, skysphereMaterial->DefaultInstance());
	}

	if (sphereModel)
	{
		Ecs::SetModel(p_scene, skysphere, sphereModel);
	}
}

void Core::SceneSystem::AddDefaultAtmosphere(Core::Engine& p_engine, Ecs::Scene& p_scene)
{
	Ecs::Entity const atmosphere = CreateEntity(p_engine, p_scene, "Atmoshpere");
	Ecs::SetFrustumBehaviour(p_scene, atmosphere, Ecs::RenderableManager::EFrustumBehaviour::DISABLED);

	auto atmosphereMaterial = Global::ServiceLocator::Get<ResourceManagement::MaterialManager>().GetResource(":Materials\\Atmosphere.mat");
	auto sphereModel = Global::ServiceLocator::Get<ResourceManagement::ModelManager>().GetResource(":Models\\Sphere.fbx");

	if (atmosphereMaterial)
	{
		Ecs::SetMaterialAtIndex(p_scene, atmosphere, 0, atmosphereMaterial->DefaultInstance());
	}

	if (sphereModel)
	{
		Ecs::SetModel(p_scene, atmosphere, sphereModel);
	}
}
