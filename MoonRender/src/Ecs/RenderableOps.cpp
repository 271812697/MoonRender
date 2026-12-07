#include <Ecs/RenderableOps.h>

#include <Core/ECS/Actor.h>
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

	RenderableManager::Instance EnsureRenderable(Core::ECS::Actor& p_actor)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		return scene != nullptr ? EnsureRenderable(*scene, p_actor.GetEntity()) : 0;
	}

	::Rendering::Resources::Model* ModelOf(Core::ECS::Actor& p_actor)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		return scene != nullptr ? ModelOf(*scene, p_actor.GetEntity()) : nullptr;
	}

	void SetModel(Core::ECS::Actor& p_actor, ::Rendering::Resources::Model* p_model)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		if (scene != nullptr)
		{
			SetModel(*scene, p_actor.GetEntity(), p_model);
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
		const RenderableManager::Instance instance = EnsureRenderable(*scene, p_actor.GetEntity());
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
