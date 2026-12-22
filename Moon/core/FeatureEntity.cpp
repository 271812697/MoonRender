#include "core/FeatureEntity.h"

#include "core/EcsContext.h"
#include "core/component/TopoShapePresentation.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureManager.h"
#include "renderer/Context.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "core/log.h"

#include <Core/Engine.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/SceneSystem/SceneUtils.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>

namespace MOON
{
	namespace FeatureEntity
	{
		::Ecs::Entity EntityOf(Feature const& p_feature)
		{
			return EcsContext::Instance().GetFeatureManager().FindEntity(&p_feature);
		}

		Feature* FeatureOfEntity(::Ecs::Entity p_entity)
		{
			if (p_entity.isNull())
			{
				return nullptr;
			}
			return EcsContext::Instance().GetFeatureManager().Find(p_entity);
		}

		Part::TopoShape const* FindShape(Feature const& p_feature)
		{
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return nullptr;
			}
			CTopoShape const* const component
				= EcsContext::Instance().GetTopoShapeManager().Find(entity);
			return component != nullptr ? &component->GetTopoShape() : nullptr;
		}

		void CommitPendingShape(Feature& p_feature)
		{
			if (!p_feature.HasPendingShape())
			{
				return;
			}
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				// No entity means no CTopoShape row can own the committed shape. The pending
				// scratch stays available for detached construction until it gets an entity.
				return;
			}
			CTopoShape* const component
				= EcsContext::Instance().GetTopoShapeManager().Attach(
					entity, p_feature.GetPendingShape());
			if (component != nullptr)
			{
				p_feature.ClearPendingShape();
			}
		}

		Ecs::Scene* CurrentScene()
		{
			if (!Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>())
			{
				return nullptr;
			}
			return GetService(Editor::Core::Context).sceneManager.GetCurrentScene();
		}

		::Ecs::Entity Create(Feature& p_feature)
		{
			::Ecs::Entity existing = EntityOf(p_feature);
			if (!existing.isNull())
			{
				return existing;
			}
			if (!Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>())
			{
				return {};
			}
			auto& context = GetService(Editor::Core::Context);
			Ecs::Scene* scene = context.sceneManager.GetCurrentScene();
			if (scene == nullptr)
			{
				return {};
			}

			Core::Engine& engine = context.engine;
			::Ecs::Entity const entity
				= engine.CreateEntity(p_feature.GetName(), p_feature.GetTag());
			scene->AddEntity(entity);
			EcsContext::Instance().GetFeatureManager().Attach(entity, &p_feature);
			// The shape row exists before the view: presentation and the tree may ask for the
			// shape as soon as the entity is visible. A feature starts with an empty shape.
			TopoShapeManager& shapes = EcsContext::Instance().GetTopoShapeManager();
			shapes.Attach(entity);
			if (p_feature.HasPendingShape())
			{
				// A feature computed while detached already has its pending result; adopting it
				// into the new row keeps that work instead of silently dropping it.
				shapes.Attach(entity, p_feature.GetPendingShape());
				p_feature.ClearPendingShape();
			}

			if (FeatureBody* body = p_feature.getBody())
			{
				if (::Ecs::Entity const bodyNode = body->GetEntity(); !bodyNode.isNull())
				{
					::Ecs::SetParent(*scene, entity, bodyNode);
				}
			}

			TopoShapePresentation::Instance().Ensure(
				engine, *scene, entity, p_feature.GetName());
			GetTreeViewSync.Add(entity);
			SyncPose(p_feature);
			return entity;
		}

		void RemoveFromScene(Feature& p_feature)
		{
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			GetTreeViewSync.Remove(entity);
			if (Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>())
			{
				auto& context = GetService(Editor::Core::Context);
				if (Ecs::Scene* scene = context.sceneManager.GetCurrentScene();
					scene != nullptr && scene->HasEntity(entity))
				{
					Core::SceneSystem::DestroyEntityTree(context.engine, *scene, entity);
				}
			}
			// Moon-side ownership is outside the ECS managers: the feature deletion path
			// releases the presentation handle and the manager row explicitly.
			TopoShapePresentation::Instance().Release(entity);
			EcsContext::Instance().GetTopoShapeManager().Remove(entity);
			EcsContext::Instance().GetFeatureManager().Detach(entity);
		}

		void Destroy(Feature* p_feature)
		{
			if (p_feature == nullptr)
			{
				return;
			}
			RemoveFromScene(*p_feature);
			delete p_feature;
		}

		void ClearBody(FeatureBody& p_body)
		{
			const std::vector<Feature*> features = p_body.getFeatures();
			for (Feature* feature : features)
			{
				if (feature != nullptr)
				{
					RemoveFromScene(*feature);
				}
			}
			for (Feature* feature : features)
			{
				delete feature;
			}
		}

		bool IsSelfActive(Feature const& p_feature)
		{
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return true;
			}
			Ecs::Scene* scene = CurrentScene();
			if (scene == nullptr)
			{
				return true;
			}
			return scene->GetManagers().GetEntityInfoManager().IsActiveSelf(entity);
		}

		bool IsActive(Feature const& p_feature)
		{
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return true;
			}
			Ecs::Scene* scene = CurrentScene();
			if (scene == nullptr)
			{
				return true;
			}
			return scene->GetManagers().GetEntityInfoManager().IsActive(entity);
		}

		void SetActive(Feature& p_feature, bool p_active)
		{
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			if (Ecs::Scene* scene = CurrentScene())
			{
				::Ecs::SetActiveRecursive(*scene, entity, p_active);
			}
		}

		void SetName(Feature& p_feature, const std::string& p_name)
		{
			p_feature.SetName(p_name);
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			if (Ecs::Scene* scene = CurrentScene())
			{
				::Ecs::EntityInfoManager& infos
					= scene->GetManagers().GetEntityInfoManager();
				if (infos.HasComponent(entity))
				{
					infos.SetName(entity, p_name);
				}
			}
		}

		void SetTag(Feature& p_feature, const std::string& p_tag)
		{
			p_feature.SetTag(p_tag);
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			if (Ecs::Scene* scene = CurrentScene())
			{
				::Ecs::EntityInfoManager& infos
					= scene->GetManagers().GetEntityInfoManager();
				if (infos.HasComponent(entity))
				{
					infos.SetTag(entity, p_tag);
				}
			}
		}

		void SyncPose(Feature& p_feature)
		{
			p_feature.transform.Reset();
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			Ecs::Scene* scene = CurrentScene();
			if (scene == nullptr)
			{
				return;
			}
			Ecs::TransformManager& transforms = scene->GetManagers().GetTransformManager();
			if (!transforms.HasComponent(entity))
			{
				return;
			}
			const Ecs::TransformManager::Instance instance = transforms.GetInstance(entity);
			p_feature.transform.SetLocalMatrix(transforms.GetLocalMatrix(instance));
			p_feature.transform.SetLocalPosition(transforms.GetLocalPosition(instance));
			p_feature.transform.SetWorldPose(
				transforms.GetWorldPosition(instance),
				transforms.GetWorldForward(instance),
				transforms.GetWorldRight(instance),
				transforms.GetWorldUp(instance));
		}

		void SyncPoseForEntity(::Ecs::Entity p_entity)
		{
			if (Feature* feature = FeatureOfEntity(p_entity))
			{
				SyncPose(*feature);
			}
		}

		void SyncAllPoses()
		{
			for (FeatureBody* body : FeatureBody::All())
			{
				if (body == nullptr)
				{
					continue;
				}
				for (Feature* feature : body->getFeatures())
				{
					if (feature != nullptr)
					{
						SyncPose(*feature);
					}
				}
			}
		}

		void RefreshPresentation(Feature const& p_feature)
		{
			if (::Ecs::Entity const entity = EntityOf(p_feature); !entity.isNull())
			{
				TopoShapePresentation::Instance().Refresh(entity);
			}
		}
	}
}
