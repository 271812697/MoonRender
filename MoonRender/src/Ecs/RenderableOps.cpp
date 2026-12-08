#include <Ecs/RenderableOps.h>

#include <Core/SceneSystem/Scene.h>
#include <Ecs/TransformManager.h>
#include <Rendering/Resources/Model.h>

namespace Ecs
{
	RenderableManager::Instance EnsureRenderable(Core::SceneSystem::Scene& p_scene, Entity p_entity)
	{
		RenderableManager& renderables = p_scene.GetRenderableManager();
		if (!renderables.HasComponent(p_entity))
		{
			renderables.Create(p_entity);
		}
		return renderables.GetInstance(p_entity);
	}

	::Rendering::Resources::Model* ModelOf(Core::SceneSystem::Scene& p_scene, Entity p_entity)
	{
		RenderableManager& renderables = p_scene.GetRenderableManager();
		const RenderableManager::Instance instance = renderables.GetInstance(p_entity);
		return instance != 0 ? renderables.GetModel(instance) : nullptr;
	}

	void SetModel(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		::Rendering::Resources::Model* p_model)
	{
		const RenderableManager::Instance instance = EnsureRenderable(p_scene, p_entity);
		if (instance != 0)
		{
			p_scene.GetRenderableManager().SetModel(instance, p_model);
		}
	}

	void SetFrustumBehaviour(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		RenderableManager::EFrustumBehaviour p_behaviour)
	{
		const RenderableManager::Instance instance = EnsureRenderable(p_scene, p_entity);
		if (instance != 0)
		{
			p_scene.GetRenderableManager().SetFrustumBehaviour(instance, p_behaviour);
		}
	}

	::Rendering::Geometry::bbox ModelBoundingBox(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity)
	{
		::Rendering::Resources::Model* model = ModelOf(p_scene, p_entity);
		if (model == nullptr)
		{
			return ::Rendering::Geometry::bbox{};
		}
		// The box the entity is shown as: the model's own, placed by the pose of its entity.
		TransformManager& transforms = p_scene.GetTransformManager();
		const TransformManager::Instance instance = transforms.GetInstance(p_entity);
		if (instance == 0)
		{
			return model->GetBoundingBox();
		}
		return model->GetBoundingBox().transform(transforms.GetWorldMatrix(instance));
	}
}
