#include "feature/Feature.h"

#include "renderer/Context.h"

#include "editor/UI/TreeViewPanel/treesync.h"
#include "core/component/CTopoShape.h"
#include "core/component/TopoShapeManager.h"
#include <Core/Engine.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/SceneSystem/SceneUtils.h>
#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/FeatureBaseProfile.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureManager.h"
#include "feature/SketcherFeature.h"
#include "feature/SubShapeRef.h"
#include "Sketcher/SketcherObj.h"
#include "Sketcher/SketcherObjManager.h"
#include "TopoShape.h"

#include <Ecs/Scene.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/TransformManager.h>

#include <Standard_Failure.hxx>

#include <algorithm>
#include <cmath>

namespace
{
	Ecs::TransformManager const* TransformRowsOf(MOON::Feature const& p_feature)
	{
		Ecs::Scene* scene = p_feature.GetScene();
		if (scene == nullptr)
		{
			return nullptr;
		}
		return &scene->GetManagers().GetTransformManager();
	}

	Ecs::TransformManager::Instance TransformInstanceOf(
		MOON::Feature const& p_feature, Ecs::TransformManager const* p_manager)
	{
		if (p_manager == nullptr || !p_manager->HasComponent(p_feature.GetEntity()))
		{
			return 0;
		}
		return p_manager->GetInstance(p_feature.GetEntity());
	}
}

Maths::FMatrix4 MOON::FeatureTransform::GetLocalMatrix() const
{
	Ecs::TransformManager const* manager = m_owner != nullptr ? TransformRowsOf(*m_owner) : nullptr;
	Ecs::TransformManager::Instance const instance =
		m_owner != nullptr ? TransformInstanceOf(*m_owner, manager) : 0;
	return instance != 0 ? manager->GetLocalMatrix(instance) : Maths::FMatrix4::Identity;
}

Maths::FVector3 MOON::FeatureTransform::GetLocalPosition() const
{
	Ecs::TransformManager const* manager = m_owner != nullptr ? TransformRowsOf(*m_owner) : nullptr;
	Ecs::TransformManager::Instance const instance =
		m_owner != nullptr ? TransformInstanceOf(*m_owner, manager) : 0;
	return instance != 0 ? manager->GetLocalPosition(instance) : Maths::FVector3{};
}

Maths::FVector3 MOON::FeatureTransform::GetWorldPosition() const
{
	Ecs::TransformManager const* manager = m_owner != nullptr ? TransformRowsOf(*m_owner) : nullptr;
	Ecs::TransformManager::Instance const instance =
		m_owner != nullptr ? TransformInstanceOf(*m_owner, manager) : 0;
	return instance != 0 ? manager->GetWorldPosition(instance) : Maths::FVector3{};
}

Maths::FVector3 MOON::FeatureTransform::GetWorldForward() const
{
	Ecs::TransformManager const* manager = m_owner != nullptr ? TransformRowsOf(*m_owner) : nullptr;
	Ecs::TransformManager::Instance const instance =
		m_owner != nullptr ? TransformInstanceOf(*m_owner, manager) : 0;
	return instance != 0
		? manager->GetWorldForward(instance)
		: Maths::FVector3{ 0.0f, 0.0f, -1.0f };
}

Maths::FVector3 MOON::FeatureTransform::GetWorldRight() const
{
	Ecs::TransformManager const* manager = m_owner != nullptr ? TransformRowsOf(*m_owner) : nullptr;
	Ecs::TransformManager::Instance const instance =
		m_owner != nullptr ? TransformInstanceOf(*m_owner, manager) : 0;
	return instance != 0
		? manager->GetWorldRight(instance)
		: Maths::FVector3{ 1.0f, 0.0f, 0.0f };
}

Maths::FVector3 MOON::FeatureTransform::GetWorldUp() const
{
	Ecs::TransformManager const* manager = m_owner != nullptr ? TransformRowsOf(*m_owner) : nullptr;
	Ecs::TransformManager::Instance const instance =
		m_owner != nullptr ? TransformInstanceOf(*m_owner, manager) : 0;
	return instance != 0
		? manager->GetWorldUp(instance)
		: Maths::FVector3{ 0.0f, 1.0f, 0.0f };
}

namespace MOON
{
	Feature::Feature(const std::string& p_name, const std::string& p_tag)
	{
		transform.Bind(this);

		auto& context = GetService(Editor::Core::Context);
		m_scene = context.sceneManager.GetCurrentScene();
		m_engine = &context.engine;
		if (m_scene != nullptr)
		{
			m_entity = m_engine->CreateEntity(p_name, p_tag);
			m_scene->AddEntity(m_entity);
			EcsContext::Instance().EnsureTopoShape(*m_engine, *m_scene, m_entity, p_name);
			EcsContext::Instance().GetFeatureManager().Attach(m_entity, this);
		}

		// A feature is made into the body that is active, and hangs under that body's node in
		// the scene: that is what lets a scene hold several bodies without every panel having
		// to be told which one it is editing.
		m_body = FeatureBody::Active();
		if (m_body != nullptr)
		{
			m_body->addFeature(this);
			if (::Ecs::Entity const bodyNode = m_body->GetEntity();
				m_scene != nullptr && !bodyNode.isNull())
			{
				::Ecs::SetParent(*m_scene, m_entity, bodyNode);
			}
		}
		else
		{
			CORE_WARN(
				"[Feature] {0} was made without a body, so it belongs to no chain", p_name);
		}
	}

	Feature::~Feature()
	{
		// The render object goes with the entity - unless RemoveFromScene() already took it.
		// Destroying the entity fires the engine's removed hook, which is also what drops the
		// FeatureManager row (EcsContext::EnsureTopoShape installs it). The manager is not
		// touched from here on purpose: a feature can be torn down while the editor's context
		// is already going, and the EcsContext singleton's destruction order is not specified.
		if (m_scene != nullptr && m_engine != nullptr && m_scene->HasEntity(m_entity))
		{
			Core::SceneSystem::DestroyEntityTree(*m_engine, *m_scene, m_entity);
		}
		if (m_body != nullptr)
		{
			m_body->removeFeature(this);
			m_body = nullptr;
		}
	}

	const std::string& Feature::GetName() const
	{
		if (m_scene != nullptr)
		{
			::Ecs::EntityInfoManager& infos = m_scene->GetManagers().GetEntityInfoManager();
			if (infos.HasComponent(m_entity))
			{
				return infos.GetName(m_entity);
			}
		}
		static const std::string kNoName;
		return kNoName;
	}

	const std::string& Feature::GetTag() const
	{
		if (m_scene != nullptr)
		{
			::Ecs::EntityInfoManager& infos = m_scene->GetManagers().GetEntityInfoManager();
			if (infos.HasComponent(m_entity))
			{
				return infos.GetTag(m_entity);
			}
		}
		static const std::string kNoTag;
		return kNoTag;
	}

	void Feature::SetName(const std::string& p_name)
	{
		if (m_scene == nullptr)
		{
			return;
		}
		::Ecs::EntityInfoManager& infos = m_scene->GetManagers().GetEntityInfoManager();
		if (infos.HasComponent(m_entity))
		{
			infos.SetName(m_entity, p_name);
		}
	}

	void Feature::SetTag(const std::string& p_tag)
	{
		if (m_scene == nullptr)
		{
			return;
		}
		::Ecs::EntityInfoManager& infos = m_scene->GetManagers().GetEntityInfoManager();
		if (infos.HasComponent(m_entity))
		{
			infos.SetTag(m_entity, p_tag);
		}
	}

	bool Feature::IsSelfActive() const
	{
		if (m_scene == nullptr)
		{
			return true;
		}
		return m_scene->GetManagers().GetEntityInfoManager().IsActiveSelf(m_entity);
	}

	bool Feature::IsActive() const
	{
		if (m_scene == nullptr)
		{
			return true;
		}
		return m_scene->GetManagers().GetEntityInfoManager().IsActive(m_entity);
	}

	void Feature::SetActive(bool p_active)
	{
		if (m_scene == nullptr)
		{
			return;
		}
		::Ecs::SetActiveRecursive(*m_scene, m_entity, p_active);
	}

	void Feature::RemoveFromScene()
	{
		GetTreeViewSync.Remove(m_entity);
		if (m_scene != nullptr && m_engine != nullptr && m_scene->HasEntity(m_entity))
		{
			Core::SceneSystem::DestroyEntityTree(*m_engine, *m_scene, m_entity);
		}
	}

	bool Feature::execute()
	{
		return true;
	}

	Part::TopoShape& Feature::GetTopoShape()
	{
		// The shape is the entity's CTopoShape handle: while the entity is in a scene the
		// handle reads the TopoShapeManager row, and when it is rolled out of the scene the
		// handle's staging copy holds it.
		Part::TopoShapeManager& shapes = EcsContext::Instance().GetTopoShapeManager();
		const ::Ecs::Entity entity = GetEntity();
		if (shapes.HasComponent(entity))
		{
			return shapes.GetData(shapes.GetInstance(entity)).mTopoShape;
		}
		if (auto* handle = EcsContext::Instance().FindTopoShape(entity))
		{
			return handle->GetTopoShape();
		}
		shapes.Create(entity, Part::TopoShapeData());
		return shapes.GetData(shapes.GetInstance(entity)).mTopoShape;
	}

	Part::TopoShape const& Feature::GetTopoShape() const
	{
		return const_cast<Feature*>(this)->GetTopoShape();
	}

	void Feature::setTopoShape(Part::TopoShape shape)
	{
		GetTopoShape().setShape(shape);
		if (auto* handle = EcsContext::Instance().FindTopoShape(GetEntity()))
		{
			handle->discretizationShape();
		}
	}

	Part::TopoShape Feature::getWorldTopoShape()
	{
		Part::TopoShape shape = GetTopoShape();
		if (shape.isNull())
		{
			return shape;
		}
		applyWorldTransform(*this, shape);
		return shape;
	}

	void Feature::applyWorldTransform(Feature& p_feature, Part::TopoShape& p_shape)
	{
		if (p_shape.isNull())
		{
			return;
		}
		const Maths::FMatrix4& local = p_feature.transform.GetLocalMatrix();
		bool identity = true;
		for (int i = 0; i < 16 && identity; ++i)
		{
			const float expected = (i % 5 == 0) ? 1.0f : 0.0f;
			identity = std::abs(local.data[i] - expected) < 1.0e-6f;
		}
		if (identity)
		{
			return;
		}

		const Base::Matrix4D matrix(
			local.data[0], local.data[1], local.data[2], local.data[3],
			local.data[4], local.data[5], local.data[6], local.data[7],
			local.data[8], local.data[9], local.data[10], local.data[11],
			local.data[12], local.data[13], local.data[14], local.data[15]
		);
		CORE_INFO(
			"[Feature] {0}: handing its shape out with the transform of the actor",
			p_feature.GetName());
		p_shape.transformShape(matrix, /*copy*/false, /*checkScale*/true);
	}

	Part::TopoShape Feature::getBaseTopoShape()
	{
		if (m_baseFeature == nullptr)
		{
			CORE_WARN(
				"[Feature] {0}: has no base feature to take a shape from",
				GetName());
			return Part::TopoShape();
		}
		return m_baseFeature->getWorldTopoShape();
	}

	void Feature::setResultShape(Part::TopoShape p_shape)
	{
		if (!p_shape.isNull() && !p_shape.hasElementMap())
		{
			CORE_WARN(
				"[Feature] {0}: it hands on a shape without mapped names; a feature "
				"built on it can only reference its elements by index, which a "
				"recompute is free to move",
				GetName());
		}
		GetTopoShape().setShape(p_shape);
	}

	void Feature::refineResultShape()
	{
		Part::TopoShape& shape = GetTopoShape();
		if (!isRefineActive() || shape.isNull())
		{
			return;
		}
		try
		{
			shape.setShape(shape.makeElementRefine());
		}
		catch (const Standard_Failure& err)
		{
			CORE_ERROR(
				"[Feature] {0}: the shape could not be refined ({1}); it is used as it is",
				GetName(),
				err.GetMessageString());
		}
	}

	SketcherObj* Feature::findBaseSketch()
	{
		for (Feature* f = getBaseFeature(); f != nullptr; f = f->getBaseFeature())
		{
			auto* profile = dynamic_cast<FeatureBaseProfile*>(f);
			if (profile == nullptr || profile->getProfile() == nullptr)
			{
				continue;
			}
			return profile->getProfile()->getSketcherObj();
		}
		return SketcherObjManager::instance().GetCurrentActiveSketcherObj();
	}

	Part::TopoShape Feature::getToolShape()
	{
		return Part::TopoShape();
	}

	Part::TopoShape Feature::resolveBaseSubShape(int p_index)
	{
		if (m_baseFeature == nullptr || p_index < 0
			|| p_index >= static_cast<int>(subValues.size()))
		{
			return Part::TopoShape();
		}
		Part::TopoShape baseShape = m_baseFeature->getWorldTopoShape();
		if (baseShape.isNull())
		{
			return Part::TopoShape();
		}

		if (m_referenceNames.size() < subValues.size())
		{
			m_referenceNames.resize(subValues.size());
		}
		return ResolveSubShapeRef(
			*m_baseFeature, subValues[p_index], m_referenceNames[p_index], GetName());
	}

	Part::TopoShape Feature::getBaseTopoFaceShape()
	{
		return resolveBaseSubShape(0);
	}

	std::vector<Part::TopoShape> Feature::getBaseTopoFaceShapes()
	{
		std::vector<Part::TopoShape> ret;
		ret.reserve(subValues.size());
		for (int i = 0; i < static_cast<int>(subValues.size()); i++)
		{
			ret.push_back(resolveBaseSubShape(i));
		}
		return ret;
	}

	Part::TopoShape Feature::getBaseTopoEdgeShape()
	{
		return resolveBaseSubShape(0);
	}

	std::vector<Part::TopoShape> Feature::getBaseTopoEdgeShapes()
	{
		std::vector<Part::TopoShape> ret;
		ret.reserve(subValues.size());
		for (int i = 0; i < static_cast<int>(subValues.size()); i++)
		{
			ret.push_back(resolveBaseSubShape(i));
		}
		return ret;
	}

	Part::TopoShape& Feature::getPreviewShape()
	{
		return m_previewShape;
	}

	void Feature::forgetBody()
	{
		m_body = nullptr;
	}

	void Feature::makeDone()
	{
		if (!hasInTree)
		{
			GetTreeViewSync.Add(GetEntity());
			hasInTree = true;
		}
		refineResultShape();
		if (auto* handle = EcsContext::Instance().FindTopoShape(GetEntity()))
		{
			handle->discretizationShape();
		}
		if (m_body != nullptr)
		{
			m_body->populateFeature(this);
		}
	}

	Part::TopoShape Feature3D::getToolShape()
	{
		return GetTopoShape();
	}

	bool Feature3D::execute()
	{
		if (m_sourcePath.empty() || !GetTopoShape().isNull())
		{
			return true;
		}
		try
		{
			GetTopoShape().importStep(m_sourcePath.c_str());
		}
		catch (Base::Exception& e)
		{
			CORE_ERROR("[Import] {0} could not be read from {1}: {2}", GetName(), m_sourcePath, e.what());
			return false;
		}
		catch (Standard_Failure& e)
		{
			CORE_ERROR("[Import] {0} could not be read from {1}: {2}", GetName(), m_sourcePath, e.GetMessageString());
			return false;
		}
		return true;
	}
}
