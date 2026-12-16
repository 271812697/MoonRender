#include <Ecs/RenderableOps.h>

#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>
#include <Rendering/Resources/Model.h>

namespace Ecs
{
	RenderableManager::Instance EnsureRenderable(Ecs::Scene& p_scene, Entity p_entity)
	{
		RenderableManager& renderables = p_scene.GetManagers().GetRenderableManager();
		if (!renderables.HasComponent(p_entity))
		{
			renderables.Create(p_entity);
		}
		return renderables.GetInstance(p_entity);
	}

	::Rendering::Resources::Model* ModelOf(Ecs::Scene& p_scene, Entity p_entity)
	{
		RenderableManager& renderables = p_scene.GetManagers().GetRenderableManager();
		const RenderableManager::Instance instance = renderables.GetInstance(p_entity);
		return instance != 0 ? renderables.GetModel(instance) : nullptr;
	}

	void SetModel(
		Ecs::Scene& p_scene,
		Entity p_entity,
		::Rendering::Resources::Model* p_model)
	{
		const RenderableManager::Instance instance = EnsureRenderable(p_scene, p_entity);
		if (instance != 0)
		{
			p_scene.GetManagers().GetRenderableManager().SetModel(instance, p_model);
		}
	}

	void SetFrustumBehaviour(
		Ecs::Scene& p_scene,
		Entity p_entity,
		RenderableManager::EFrustumBehaviour p_behaviour)
	{
		const RenderableManager::Instance instance = EnsureRenderable(p_scene, p_entity);
		if (instance != 0)
		{
			p_scene.GetManagers().GetRenderableManager().SetFrustumBehaviour(instance, p_behaviour);
		}
	}

	::Rendering::Geometry::bbox ModelBoundingBox(
		Ecs::Scene& p_scene,
		Entity p_entity)
	{
		::Rendering::Resources::Model* model = ModelOf(p_scene, p_entity);
		if (model == nullptr)
		{
			return ::Rendering::Geometry::bbox{};
		}
		// The box the entity is shown as: the model's own, placed by the pose of its entity.
		TransformManager& transforms = p_scene.GetManagers().GetTransformManager();
		const TransformManager::Instance instance = transforms.GetInstance(p_entity);
		if (instance == 0)
		{
			return model->GetBoundingBox();
		}
		return model->GetBoundingBox().transform(transforms.GetWorldMatrix(instance));
	}
}
