#include <Ecs/RenderableOps.h>

#include <Core/ECS/Actor.h>
#include <Core/SceneSystem/Scene.h>
#include <Ecs/TransformManager.h>
#include <Rendering/Resources/Model.h>

namespace Ecs
{
	RenderableManager::Instance EnsureRenderable(Core::ECS::Actor& p_actor)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		if (scene == nullptr)
		{
			return 0;
		}
		RenderableManager& renderables = scene->GetRenderableManager();
		const utils::Entity entity = p_actor.GetEntity();
		if (!renderables.HasComponent(entity))
		{
			renderables.Create(entity);
		}
		return renderables.GetInstance(entity);
	}

	::Rendering::Resources::Model* ModelOf(Core::ECS::Actor& p_actor)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		if (scene == nullptr)
		{
			return nullptr;
		}
		RenderableManager& renderables = scene->GetRenderableManager();
		const RenderableManager::Instance instance = renderables.GetInstance(p_actor.GetEntity());
		return instance != 0 ? renderables.GetModel(instance) : nullptr;
	}

	void SetModel(Core::ECS::Actor& p_actor, ::Rendering::Resources::Model* p_model)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		if (scene == nullptr)
		{
			return;
		}
		const RenderableManager::Instance instance = EnsureRenderable(p_actor);
		if (instance != 0)
		{
			scene->GetRenderableManager().SetModel(instance, p_model);
		}
	}

	void SetFrustumBehaviour(
		Core::ECS::Actor& p_actor,
		RenderableManager::EFrustumBehaviour p_behaviour)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		if (scene == nullptr)
		{
			return;
		}
		const RenderableManager::Instance instance = EnsureRenderable(p_actor);
		if (instance != 0)
		{
			scene->GetRenderableManager().SetFrustumBehaviour(instance, p_behaviour);
		}
	}

	::Rendering::Geometry::bbox ModelBoundingBox(Core::ECS::Actor& p_actor)
	{
		::Rendering::Resources::Model* model = ModelOf(p_actor);
		if (model == nullptr)
		{
			return ::Rendering::Geometry::bbox{};
		}
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		if (scene == nullptr)
		{
			return model->GetBoundingBox();
		}
		// The box the actor is shown as: the model's own, placed by the pose of its entity.
		TransformManager& transforms = scene->GetTransformManager();
		const TransformManager::Instance instance = transforms.GetInstance(p_actor.GetEntity());
		if (instance == 0)
		{
			return model->GetBoundingBox();
		}
		return model->GetBoundingBox().transform(transforms.GetWorldMatrix(instance));
	}
}
