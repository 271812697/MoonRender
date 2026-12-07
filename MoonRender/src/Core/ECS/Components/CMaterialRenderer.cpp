#include <tinyxml2.h>
#include <Core/ECS/Actor.h>
#include <Core/ECS/Components/CMaterialRenderer.h>
#include <Core/ECS/Components/CModelRenderer.h>
#include <Core/SceneSystem/Scene.h>
#include <Core/Resources/MaterialAsset.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/ResourceManagement/MaterialManager.h>

#include <Tools/Utils/PathParser.h>

Core::ECS::Components::CMaterialRenderer::CMaterialRenderer(ECS::Actor& p_owner) : AComponent(p_owner)
{
	UpdateMaterialList();
}

Core::ECS::Components::CMaterialRenderer::~CMaterialRenderer()
{
	Detach();
}

void Core::ECS::Components::CMaterialRenderer::OnAttachToScene(Core::SceneSystem::Scene& p_scene)
{
	Attach(p_scene.GetMaterialRendererManager(), owner.GetEntity());
}

void Core::ECS::Components::CMaterialRenderer::OnDetachFromScene()
{
	Detach();
}

void Core::ECS::Components::CMaterialRenderer::Attach(::Core::ECS::MaterialRendererManager& p_manager, utils::Entity p_entity)
{
	if (m_manager == &p_manager)
	{
		return;
	}

	Detach();

	m_manager = &p_manager;
	m_manager->Create(p_entity);
	m_instance = m_manager->GetInstance(p_entity);

	::Core::ECS::MaterialRendererData& data = m_manager->Get(m_instance);
	data.materials = m_data.materials;
	data.ownedInstances = std::move(m_data.ownedInstances);
	data.userMatrix = m_data.userMatrix;
	data.visibilityFlags = m_data.visibilityFlags;
}

void Core::ECS::Components::CMaterialRenderer::Detach()
{
	if (!m_manager)
	{
		return;
	}

	if (m_instance)
	{
		::Core::ECS::MaterialRendererData& data = m_manager->Get(m_instance);
		m_data.materials = data.materials;
		m_data.ownedInstances = std::move(data.ownedInstances);
		m_data.userMatrix = data.userMatrix;
		m_data.visibilityFlags = data.visibilityFlags;

		utils::Entity const entity = m_manager->GetEntity(m_instance);
		m_manager->Destroy(entity);
	}

	m_manager = nullptr;
	m_instance = 0;
}

std::string Core::ECS::Components::CMaterialRenderer::GetName()
{
	return "Material Renderer";
}

void Core::ECS::Components::CMaterialRenderer::FillWithMaterial(::Rendering::Data::MaterialInstance& p_material)
{
	for (uint8_t i = 0; i < D().materials.size(); ++i)
		D().materials[i] = &p_material;
}

void Core::ECS::Components::CMaterialRenderer::SetMaterialAtIndex(uint8_t p_index, ::Rendering::Data::MaterialInstance& p_material)
{
	D().materials[p_index] = &p_material;
}

void Core::ECS::Components::CMaterialRenderer::SetMaterialInstanceAtIndex(uint8_t p_index,
	std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance)
{
	if (p_index >= D().materials.size() || p_instance == nullptr)
	{
		return;
	}

	D().materials[p_index] = p_instance.get();
	D().ownedInstances.push_back(std::move(p_instance));
}

void Core::ECS::Components::CMaterialRenderer::FillWithMaterialInstance(
	std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance)
{
	if (p_instance == nullptr)
	{
		return;
	}

	::Rendering::Data::MaterialInstance* instance = p_instance.get();
	D().ownedInstances.push_back(std::move(p_instance));

	for (uint8_t i = 0; i < D().materials.size(); ++i)
	{
		D().materials[i] = instance;
	}
}

::Rendering::Data::MaterialInstance* Core::ECS::Components::CMaterialRenderer::GetMaterialAtIndex(uint8_t p_index)
{
	return D().materials.at(p_index);
}

void Core::ECS::Components::CMaterialRenderer::RemoveMaterialAtIndex(uint8_t p_index)
{
	if (p_index < D().materials.size())
	{
		D().materials[p_index] = nullptr;
	}
}

void Core::ECS::Components::CMaterialRenderer::RemoveMaterialByInstance(::Rendering::Data::MaterialInstance& p_instance)
{
	for (uint8_t i = 0; i < D().materials.size(); ++i)
	{
		if (D().materials[i] == &p_instance)
		{
			D().materials[i] = nullptr;
		}
	}
}

void Core::ECS::Components::CMaterialRenderer::RemoveAllMaterials()
{
	for (uint8_t i = 0; i < D().materials.size(); ++i)
	{
		D().materials[i] = nullptr;
	}
}

const Maths::FMatrix4& Core::ECS::Components::CMaterialRenderer::GetUserMatrix() const
{
	return D().userMatrix;
}

const Core::ECS::Components::CMaterialRenderer::MaterialList& Core::ECS::Components::CMaterialRenderer::GetMaterials() const
{
	return D().materials;
}

void Core::ECS::Components::CMaterialRenderer::SetVisibilityFlags(Core::Rendering::EVisibilityFlags p_flags)
{
	D().visibilityFlags = p_flags;
}

Core::Rendering::EVisibilityFlags Core::ECS::Components::CMaterialRenderer::GetVisibilityFlags() const
{
	return D().visibilityFlags;
}

bool Core::ECS::Components::CMaterialRenderer::HasVisibilityFlags(Core::Rendering::EVisibilityFlags p_flags) const
{
	return Core::Rendering::SatisfiesVisibility(D().visibilityFlags, p_flags);
}

void Core::ECS::Components::CMaterialRenderer::OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node)
{
	tinyxml2::XMLNode* materialsNode = p_doc.NewElement("materials");
	p_node->InsertEndChild(materialsNode);

	auto modelRenderer = owner.GetComponent<CModelRenderer>();
	if (modelRenderer == nullptr || modelRenderer->GetModel() == nullptr)
	{
		return;
	}

	uint8_t const matnum = static_cast<uint8_t>(modelRenderer->GetModel()->GetMaterialNames().size());
	uint8_t const elementsToSerialize = std::min(matnum, kMaxMaterialCount);

	for (uint8_t i = 0; i < elementsToSerialize; ++i)
	{
		// Only a material asset (a definition) has a path to serialize. A per-actor instance is
		// rebuilt by whoever created it, so it is skipped rather than written as a dangling name.
		if (auto* asset = dynamic_cast<Core::Resources::MaterialAsset*>(D().materials[i]))
		{
			Core::Helpers::Serializer::SerializeMaterial(p_doc, materialsNode, "material", asset);
		}
	}

	Core::Helpers::Serializer::SerializeUint32(p_doc, p_node, "visibility_flags", reinterpret_cast<uint32_t&>(D().visibilityFlags));
}

void Core::ECS::Components::CMaterialRenderer::OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node)
{
	tinyxml2::XMLNode* materialsRoot = p_node->FirstChildElement("materials");
	if (materialsRoot)
	{
		tinyxml2::XMLElement* currentMaterial = materialsRoot->FirstChildElement("material");

		uint8_t materialIndex = 0;

		while (currentMaterial)
		{
			if (auto material = Global::ServiceLocator::Get<ResourceManagement::MaterialManager>()[currentMaterial->GetText()])
			{
				D().materials[materialIndex] = material->DefaultInstancePtr();
			}

			currentMaterial = currentMaterial->NextSiblingElement("material");
			++materialIndex;
		}
	}

	UpdateMaterialList();

	Core::Helpers::Serializer::DeserializeUint32(p_doc, p_node, "visibility_flags", reinterpret_cast<uint32_t&>(D().visibilityFlags));
}

void Core::ECS::Components::CMaterialRenderer::UpdateMaterialList()
{
	// The list used to be mirrored into a 255-entry std::string array that nothing ever read.
	// The materials themselves are set by the model/material drop and by deserialization.
}

void Core::ECS::Components::CMaterialRenderer::SetUserMatrixElement(uint32_t p_row, uint32_t p_column, float p_value)
{
	if (p_row < 4 && p_column < 4)
		D().userMatrix.data[4 * p_row + p_column] = p_value;
}

float Core::ECS::Components::CMaterialRenderer::GetUserMatrixElement(uint32_t p_row, uint32_t p_column) const
{
	if (p_row < 4 && p_column < 4)
		return D().userMatrix.data[4 * p_row + p_column];

	return 0.0f;
}
