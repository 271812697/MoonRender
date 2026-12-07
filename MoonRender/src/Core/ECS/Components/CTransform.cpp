#include "Core/ECS/Components/CTransform.h"

#include "Core/ECS/Actor.h"
#include "Core/SceneSystem/Scene.h"

#include <utils/Entity.h>

Core::ECS::Components::CTransform::CTransform(ECS::Actor& p_owner, Maths::FVector3 p_localPosition, Maths::FQuaternion p_localRotation, Maths::FVector3 p_localScale) :
	AComponent(p_owner)
{
	m_transform.GenerateMatricesLocal(p_localPosition, p_localRotation, p_localScale);
}

Core::ECS::Components::CTransform::~CTransform()
{
	Detach();
}

void Core::ECS::Components::CTransform::OnAttachToScene(Core::SceneSystem::Scene& p_scene)
{
	Attach(p_scene.GetTransformManager(), owner.GetEntity());
}

void Core::ECS::Components::CTransform::OnDetachFromScene()
{
	Detach();
}

void Core::ECS::Components::CTransform::Attach(Core::ECS::TransformManager& p_manager, utils::Entity p_entity)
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

		// Seed the new row from the staged local transform. Deliberately NOT inside an
		// Open/CommitLocalTransformTransaction block: committing a transaction calls
		// ComputeAllWorldTransforms(), which walks every row, so attaching N actors one by one
		// was O(N^2) (measured at 20k actors: 0.86us for the actor, 475us for the attach).
		// The row was just created and has no children, so each setter only recomputes this
		// one node's world transform.
		p_manager.SetLocalPosition(m_instance, m_transform.GetLocalPosition());
		p_manager.SetLocalRotation(m_instance, m_transform.GetLocalRotation());
		p_manager.SetLocalScale(m_instance, m_transform.GetLocalScale());
	}
}

void Core::ECS::Components::CTransform::Detach()
{
	if (!m_manager)
	{
		return;
	}

	if (m_instance)
	{
		// keep the pose in the staged transform: the actor may outlive its scene membership
		m_transform.GenerateMatricesLocal(
			m_manager->GetLocalPosition(m_instance),
			m_manager->GetLocalRotation(m_instance),
			m_manager->GetLocalScale(m_instance));

		utils::Entity const entity = m_manager->GetEntity(m_instance);
		m_manager->Destroy(entity);
	}

	m_manager = nullptr;
	m_instance = 0;
}

bool Core::ECS::Components::CTransform::IsAttached() const
{
	return m_manager != nullptr && m_instance != 0;
}

std::string Core::ECS::Components::CTransform::GetName()
{
	return "Transform";
}

void Core::ECS::Components::CTransform::SetParent(CTransform& p_parent)
{
	if (m_manager && m_manager == p_parent.m_manager)
	{
		m_manager->SetParent(m_instance, p_parent.m_instance);
		return;
	}

	m_transform.SetParent(p_parent.m_transform);
}

bool Core::ECS::Components::CTransform::RemoveParent()
{
	if (m_manager)
	{
		bool const hadParent = m_manager->GetParent(m_instance) != 0;
		m_manager->SetParent(m_instance, 0);
		return hadParent;
	}

	return m_transform.RemoveParent();
}

bool Core::ECS::Components::CTransform::HasParent() const
{
	if (m_manager)
	{
		return m_manager->GetParent(m_instance) != 0;
	}

	return m_transform.HasParent();
}

void Core::ECS::Components::CTransform::SetMatrix(float data[4][4])
{
	Maths::FMatrix4 mat;
	int k = 0;
	for (int i = 0; i < 4; i++)
	{
		for (int j = 0; j < 4; j++)
		{
			mat.data[k++] = data[j][i];
		}
	}
	SetLocalMatrix(mat);
}

void Core::ECS::Components::CTransform::SetMatrix(float data[16])
{
	Maths::FMatrix4 mat;
	for (int i = 0; i < 16; i++)
	{
		mat.data[i] = data[i];
	}
	SetLocalMatrix(mat);
}

void Core::ECS::Components::CTransform::SetLocalMatrix(const Maths::FMatrix4& p_matrix)
{
	if (m_manager)
	{
		m_manager->SetLocalTransform(m_instance, p_matrix);
		return;
	}

	m_transform.SetLocalMatrix(p_matrix);
}

void Core::ECS::Components::CTransform::SetLocalPosition(const Maths::FVector3& p_newPosition)
{
	if (m_manager)
	{
		m_manager->SetLocalPosition(m_instance, p_newPosition);
		return;
	}

	m_transform.SetLocalPosition(p_newPosition);
}

void Core::ECS::Components::CTransform::SetLocalRotation(const Maths::FQuaternion& p_newRotation)
{
	if (m_manager)
	{
		m_manager->SetLocalRotation(m_instance, p_newRotation);
		return;
	}

	m_transform.SetLocalRotation(p_newRotation);
}

void Core::ECS::Components::CTransform::SetLocalScale(const Maths::FVector3& p_newScale)
{
	if (m_manager)
	{
		m_manager->SetLocalScale(m_instance, p_newScale);
		return;
	}

	m_transform.SetLocalScale(p_newScale);
}

void Core::ECS::Components::CTransform::SetWorldPosition(const Maths::FVector3& p_newPosition)
{
	if (m_manager)
	{
		m_manager->SetWorldPosition(m_instance, p_newPosition);
		return;
	}

	m_transform.SetWorldPosition(p_newPosition);
}

void Core::ECS::Components::CTransform::SetWorldRotation(const Maths::FQuaternion& p_newRotation)
{
	if (m_manager)
	{
		m_manager->SetWorldRotation(m_instance, p_newRotation);
		return;
	}

	m_transform.SetWorldRotation(p_newRotation);
}

void Core::ECS::Components::CTransform::SetWorldScale(const Maths::FVector3& p_newScale)
{
	if (m_manager)
	{
		m_manager->SetWorldScale(m_instance, p_newScale);
		return;
	}

	m_transform.SetWorldScale(p_newScale);
}

void Core::ECS::Components::CTransform::TranslateLocal(const Maths::FVector3& p_translation)
{
	if (m_manager)
	{
		m_manager->TranslateLocal(m_instance, p_translation);
		return;
	}

	m_transform.TranslateLocal(p_translation);
}

void Core::ECS::Components::CTransform::RotateLocal(const Maths::FQuaternion& p_rotation)
{
	if (m_manager)
	{
		m_manager->RotateLocal(m_instance, p_rotation);
		return;
	}

	m_transform.RotateLocal(p_rotation);
}

void Core::ECS::Components::CTransform::ScaleLocal(const Maths::FVector3& p_scale)
{
	if (m_manager)
	{
		m_manager->ScaleLocal(m_instance, p_scale);
		return;
	}

	m_transform.ScaleLocal(p_scale);
}

const Maths::FVector3& Core::ECS::Components::CTransform::GetLocalPosition() const
{
	if (m_manager)
	{
		return m_manager->GetLocalPosition(m_instance);
	}

	return m_transform.GetLocalPosition();
}

const Maths::FQuaternion& Core::ECS::Components::CTransform::GetLocalRotation() const
{
	if (m_manager)
	{
		return m_manager->GetLocalRotation(m_instance);
	}

	return m_transform.GetLocalRotation();
}

const Maths::FVector3& Core::ECS::Components::CTransform::GetLocalScale() const
{
	if (m_manager)
	{
		return m_manager->GetLocalScale(m_instance);
	}

	return m_transform.GetLocalScale();
}

const Maths::FVector3& Core::ECS::Components::CTransform::GetWorldPosition() const
{
	if (m_manager)
	{
		return m_manager->GetWorldPosition(m_instance);
	}

	return m_transform.GetWorldPosition();
}

const Maths::FQuaternion& Core::ECS::Components::CTransform::GetWorldRotation() const
{
	if (m_manager)
	{
		return m_manager->GetWorldRotation(m_instance);
	}

	return m_transform.GetWorldRotation();
}

const Maths::FVector3& Core::ECS::Components::CTransform::GetWorldScale() const
{
	if (m_manager)
	{
		return m_manager->GetWorldScale(m_instance);
	}

	return m_transform.GetWorldScale();
}

const Maths::FMatrix4& Core::ECS::Components::CTransform::GetLocalMatrix() const
{
	if (m_manager)
	{
		return m_manager->GetLocalMatrix(m_instance);
	}

	return m_transform.GetLocalMatrix();
}

const Maths::FMatrix4& Core::ECS::Components::CTransform::GetWorldMatrix() const
{
	if (m_manager)
	{
		return m_manager->GetWorldMatrix(m_instance);
	}

	return m_transform.GetWorldMatrix();
}

Maths::FVector3 Core::ECS::Components::CTransform::GetWorldForward() const
{
	if (m_manager)
	{
		return m_manager->GetWorldForward(m_instance);
	}

	return m_transform.GetWorldForward();
}

Maths::FVector3 Core::ECS::Components::CTransform::GetWorldUp() const
{
	if (m_manager)
	{
		return m_manager->GetWorldUp(m_instance);
	}

	return m_transform.GetWorldUp();
}

Maths::FVector3 Core::ECS::Components::CTransform::GetWorldRight() const
{
	if (m_manager)
	{
		return m_manager->GetWorldRight(m_instance);
	}

	return m_transform.GetWorldRight();
}

Maths::FVector3 Core::ECS::Components::CTransform::GetLocalForward() const
{
	if (m_manager)
	{
		return GetLocalRotation() * Maths::FVector3::Forward;
	}

	return m_transform.GetLocalForward();
}

Maths::FVector3 Core::ECS::Components::CTransform::GetLocalUp() const
{
	if (m_manager)
	{
		return GetLocalRotation() * Maths::FVector3::Up;
	}

	return m_transform.GetLocalUp();
}

Maths::FVector3 Core::ECS::Components::CTransform::GetLocalRight() const
{
	if (m_manager)
	{
		return GetLocalRotation() * Maths::FVector3::Right;
	}

	return m_transform.GetLocalRight();
}

void Core::ECS::Components::CTransform::OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node)
{
	Core::Helpers::Serializer::SerializeVec3(p_doc, p_node, "position", GetLocalPosition());
	Core::Helpers::Serializer::SerializeQuat(p_doc, p_node, "rotation", GetLocalRotation());
	Core::Helpers::Serializer::SerializeVec3(p_doc, p_node, "scale", GetLocalScale());
}

void Core::ECS::Components::CTransform::OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node)
{
	Maths::FVector3 const position = Core::Helpers::Serializer::DeserializeVec3(p_doc, p_node, "position");
	Maths::FQuaternion const rotation = Core::Helpers::Serializer::DeserializeQuat(p_doc, p_node, "rotation");
	Maths::FVector3 const scale = Core::Helpers::Serializer::DeserializeVec3(p_doc, p_node, "scale");

	SetLocalPosition(position);
	SetLocalRotation(rotation);
	SetLocalScale(scale);
}
