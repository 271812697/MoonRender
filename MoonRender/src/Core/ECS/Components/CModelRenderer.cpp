#include "Core/Global/ServiceLocator.h"
#include "Core/ResourceManagement/TextureManager.h"
#include "Core/ResourceManagement/ModelManager.h"
#include "Core/ResourceManagement/ShaderManager.h"
#include "Core/ECS/Components/CModelRenderer.h"
#include "Core/ECS/Components/CMaterialRenderer.h"
#include "Core/ECS/Actor.h"
#include "Core/SceneSystem/Scene.h"

Core::ECS::Components::CModelRenderer::CModelRenderer(ECS::Actor& p_owner) : AComponent(p_owner)
{
}

Core::ECS::Components::CModelRenderer::~CModelRenderer()
{
	Detach();
}

void Core::ECS::Components::CModelRenderer::OnAttachToScene(Core::SceneSystem::Scene& p_scene)
{
	Attach(p_scene.GetRenderableManager(), owner.GetEntity());
}

void Core::ECS::Components::CModelRenderer::OnDetachFromScene()
{
	Detach();
}

void Core::ECS::Components::CModelRenderer::Attach(Core::ECS::RenderableManager& p_manager, utils::Entity p_entity)
{
	if (m_manager == &p_manager)
	{
		return;
	}

	Detach();

	m_manager = &p_manager;
	m_instance = p_manager.GetInstance(p_entity);
	if (!m_instance)
	{
		p_manager.Create(p_entity);
		m_instance = p_manager.GetInstance(p_entity);

		// seed the new row from the staged values
		p_manager.SetModel(m_instance, m_model);
		p_manager.SetFrustumBehaviour(m_instance, m_frustumBehaviour);
		p_manager.SetCustomBoundingSphere(m_instance, m_customBoundingSphere);
	}
}

void Core::ECS::Components::CModelRenderer::Detach()
{
	if (!m_manager)
	{
		return;
	}

	if (m_instance)
	{
		m_model = m_manager->GetModel(m_instance);
		m_frustumBehaviour = m_manager->GetFrustumBehaviour(m_instance);
		m_customBoundingSphere = m_manager->GetCustomBoundingSphere(m_instance);

		utils::Entity const entity = m_manager->GetEntity(m_instance);
		m_manager->Destroy(entity);
	}

	m_manager = nullptr;
	m_instance = 0;
}

std::string Core::ECS::Components::CModelRenderer::GetName()
{
	return "Model Renderer";
}

void Core::ECS::Components::CModelRenderer::SetModel(::Rendering::Resources::Model* p_model)
{
	if (m_manager)
	{
		m_manager->SetModel(m_instance, p_model);
	}
	else
	{
		m_model = p_model;
	}

	if (auto materialRenderer = owner.GetComponent<CMaterialRenderer>())
	{
		materialRenderer->UpdateMaterialList();
	}
}

::Rendering::Resources::Model* Core::ECS::Components::CModelRenderer::GetModel() const
{
	return m_manager ? m_manager->GetModel(m_instance) : m_model;
}

void Core::ECS::Components::CModelRenderer::SetFrustumBehaviour(EFrustumBehaviour p_boundingMode)
{
	if (m_manager)
	{
		m_manager->SetFrustumBehaviour(m_instance, p_boundingMode);
	}
	else
	{
		m_frustumBehaviour = p_boundingMode;
	}
}

Core::ECS::Components::CModelRenderer::EFrustumBehaviour Core::ECS::Components::CModelRenderer::GetFrustumBehaviour() const
{
	return m_manager ? m_manager->GetFrustumBehaviour(m_instance) : m_frustumBehaviour;
}

const Rendering::Geometry::BoundingSphere& Core::ECS::Components::CModelRenderer::GetCustomBoundingSphere() const
{
	if (m_manager)
	{
		return m_manager->GetCustomBoundingSphere(m_instance);
	}

	return m_customBoundingSphere;
}

const::Rendering::Geometry::bbox Core::ECS::Components::CModelRenderer::GetBoundingBox() const
{
	if (auto model = GetModel())
	{
		return model->GetBoundingBox().transform(owner.transform.GetWorldMatrix());
	}
	static ::Rendering::Geometry::bbox emptyBox;
	return emptyBox;
}

void Core::ECS::Components::CModelRenderer::SetCustomBoundingSphere(const ::Rendering::Geometry::BoundingSphere& p_boundingSphere)
{
	if (m_manager)
	{
		m_manager->SetCustomBoundingSphere(m_instance, p_boundingSphere);
	}
	else
	{
		m_customBoundingSphere = p_boundingSphere;
	}
}

void Core::ECS::Components::CModelRenderer::OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node)
{
	::Rendering::Geometry::BoundingSphere const& bounds = GetCustomBoundingSphere();

	Core::Helpers::Serializer::SerializeModel(p_doc, p_node, "model", GetModel());
	Core::Helpers::Serializer::SerializeInt(p_doc, p_node, "frustum_behaviour", static_cast<int>(GetFrustumBehaviour()));
	Core::Helpers::Serializer::SerializeVec3(p_doc, p_node, "custom_bounding_sphere_position", bounds.position);
	Core::Helpers::Serializer::SerializeFloat(p_doc, p_node, "custom_bounding_sphere_radius", bounds.radius);
}

void Core::ECS::Components::CModelRenderer::OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node)
{
	::Rendering::Geometry::BoundingSphere bounds;
	bounds.position = Core::Helpers::Serializer::DeserializeVec3(p_doc, p_node, "custom_bounding_sphere_position");
	bounds.radius = Core::Helpers::Serializer::DeserializeFloat(p_doc, p_node, "custom_bounding_sphere_radius");

	SetModel(Core::Helpers::Serializer::DeserializeModel(p_doc, p_node, "model"));
	SetFrustumBehaviour(static_cast<EFrustumBehaviour>(
		Core::Helpers::Serializer::DeserializeInt(p_doc, p_node, "frustum_behaviour")));
	SetCustomBoundingSphere(bounds);
}