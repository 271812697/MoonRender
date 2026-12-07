#include "Maths/FTransform.h"

Maths::FTransform::FTransform(FVector3 p_localPosition, FQuaternion p_localRotation, FVector3 p_localScale) :
	m_notificationHandlerID(-1),
	m_parent(nullptr)
{
	GenerateMatricesLocal(p_localPosition, p_localRotation, p_localScale);
}

Maths::FTransform::~FTransform()
{
	m_notifier.NotifyChildren(Internal::TransformNotifier::ENotification::TRANSFORM_DESTROYED);
}

Maths::FTransform::FTransform(const FTransform& p_other) :
	FTransform(p_other.m_worldPosition, p_other.m_worldRotation, p_other.m_worldScale)
{
}

Maths::FTransform& Maths::FTransform::operator=(const FTransform& p_other)
{
	GenerateMatricesWorld(
		p_other.m_worldPosition,
		p_other.m_worldRotation,
		p_other.m_worldScale
	);

	return *this;
}

void Maths::FTransform::NotificationHandler(Internal::TransformNotifier::ENotification p_notification)
{
	switch (p_notification)
	{
	case Internal::TransformNotifier::ENotification::TRANSFORM_CHANGED:
		UpdateWorldMatrix();
		break;

	case Internal::TransformNotifier::ENotification::TRANSFORM_DESTROYED:
		/*
		* RemeParent() is not called here because it is unsafe to reme a notification handler
		* while the parent is iterating on his notification handlers (Segfault otherwise)
		*/
		GenerateMatricesLocal(m_worldPosition, m_worldRotation, m_worldScale);
		m_parent = nullptr;
		UpdateWorldMatrix();
		break;
	}
}

void Maths::FTransform::SetParent(FTransform& p_parent)
{
	m_parent = &p_parent;

	m_notificationHandlerID = m_parent->m_notifier.AddNotificationHandler(std::bind(&FTransform::NotificationHandler, this, std::placeholders::_1));

	UpdateWorldMatrix();
}

bool Maths::FTransform::RemoveParent()
{
	if (m_parent != nullptr)
	{
		m_parent->m_notifier.RemoveNotificationHandler(m_notificationHandlerID);
		m_parent = nullptr;
		UpdateWorldMatrix();

		return true;
	}

	return false;
}

bool Maths::FTransform::HasParent() const
{
	return m_parent != nullptr;
}

void Maths::FTransform::GenerateMatricesLocal(FVector3 p_position, FQuaternion p_rotation, FVector3 p_scale)
{
	m_localMatrix = FMatrix4::Translation(p_position) * FQuaternion::ToMatrix4(FQuaternion::Normalize(p_rotation)) * FMatrix4::Scaling(p_scale);
	m_localPosition = p_position;
	m_localRotation = p_rotation;
	m_localScale = p_scale;

	UpdateWorldMatrix();
}

void Maths::FTransform::GenerateMatricesWorld(FVector3 p_position, FQuaternion p_rotation, FVector3 p_scale)
{
	m_worldMatrix = FMatrix4::Translation(p_position) * FQuaternion::ToMatrix4(FQuaternion::Normalize(p_rotation)) * FMatrix4::Scaling(p_scale);
	m_worldPosition = p_position;
	m_worldRotation = p_rotation;
	m_worldScale = p_scale;

	UpdateLocalMatrix();
}

void Maths::FTransform::UpdateWorldMatrix()
{
	m_worldMatrix = HasParent() ? m_parent->m_worldMatrix * m_localMatrix : m_localMatrix;
	PreDecomposeWorldMatrix();

	m_notifier.NotifyChildren(Internal::TransformNotifier::ENotification::TRANSFORM_CHANGED);
}
void Maths::FTransform::SetLocalMatrix(const FMatrix4& mat)
{
	m_localMatrix = mat;
	UpdateWorldMatrix();
}
void Maths::FTransform::UpdateLocalMatrix()
{
	m_localMatrix = HasParent() ? FMatrix4::Inverse(m_parent->m_worldMatrix) * m_worldMatrix : m_worldMatrix;
	PreDecomposeLocalMatrix();

	m_notifier.NotifyChildren(Internal::TransformNotifier::ENotification::TRANSFORM_CHANGED);
}

void Maths::FTransform::SetLocalPosition(FVector3 p_newPosition)
{
	GenerateMatricesLocal(p_newPosition, m_localRotation, m_localScale);
}

void Maths::FTransform::SetLocalRotation(FQuaternion p_newRotation)
{
	GenerateMatricesLocal(m_localPosition, p_newRotation, m_localScale);
}

void Maths::FTransform::SetLocalScale(FVector3 p_newScale)
{
	GenerateMatricesLocal(m_localPosition, m_localRotation, p_newScale);
}

void Maths::FTransform::SetWorldPosition(FVector3 p_newPosition)
{
	GenerateMatricesWorld(p_newPosition, m_worldRotation, m_worldScale);
}

void Maths::FTransform::LookAt(const FVector3& eye, const FVector3& center)
{
	float pi = 3.14159265359f;
	FVector3 forward = FVector3::Normalize(center - eye);
	float angle = Maths::FVector3::AngleBetween(forward, { 0,1,0 });
	FVector3 up = (angle < FLT_EPSILON || abs(angle - pi) < FLT_EPSILON) ? Maths::FVector3(1, 0, 0) : Maths::FVector3(0, 1, 0);

	m_worldPosition = eye;
	m_worldRotation = FQuaternion::LookAt(forward,up);
	m_worldMatrix = FMatrix4::Translation(eye) * FQuaternion::ToMatrix4(FQuaternion::Normalize(m_worldRotation)) * FMatrix4::Scaling(m_worldScale);
	UpdateLocalMatrix();
}

void Maths::FTransform::SetWorldRotation(FQuaternion p_newRotation)
{
	GenerateMatricesWorld(m_worldPosition, p_newRotation, m_worldScale);
}

void Maths::FTransform::SetWorldScale(FVector3 p_newScale)
{
	GenerateMatricesWorld(m_worldPosition, m_worldRotation, p_newScale);
}

void Maths::FTransform::TranslateLocal(const FVector3& p_translation)
{
	SetLocalPosition(m_localPosition + p_translation);
}

void Maths::FTransform::TranslateWorld(const FVector3& p_translation)
{
	SetWorldPosition(m_worldPosition + p_translation);
}

void Maths::FTransform::RotateWorld(const FQuaternion& p_rotation)
{
	SetWorldRotation(p_rotation*m_worldRotation);
}

void Maths::FTransform::RotateLocal(const FQuaternion& p_rotation)
{
	SetLocalRotation(m_localRotation * p_rotation);
}

void Maths::FTransform::ScaleLocal(const FVector3& p_scale)
{
	SetLocalScale(FVector3
	(
		m_localScale.x * p_scale.x,
		m_localScale.y * p_scale.y,
		m_localScale.z * p_scale.z
	));
}

const Maths::FVector3& Maths::FTransform::GetLocalPosition() const
{
	return m_localPosition;
}

const Maths::FQuaternion& Maths::FTransform::GetLocalRotation() const
{
	return m_localRotation;
}

const Maths::FVector3& Maths::FTransform::GetLocalScale() const
{
	return m_localScale;
}

const Maths::FVector3& Maths::FTransform::GetWorldPosition() const
{
	return m_worldPosition;
}

const Maths::FQuaternion& Maths::FTransform::GetWorldRotation() const
{
	return m_worldRotation;
}

const Maths::FVector3& Maths::FTransform::GetWorldScale() const
{
	return m_worldScale;
}

const Maths::FMatrix4& Maths::FTransform::GetLocalMatrix() const
{
	return m_localMatrix;
}

const Maths::FMatrix4& Maths::FTransform::GetWorldMatrix() const
{
	return m_worldMatrix;
}

Maths::FVector3 Maths::FTransform::GetWorldForward() const
{
	return m_worldRotation * FVector3::Forward;
}

Maths::FVector3 Maths::FTransform::GetWorldUp() const
{
	return m_worldRotation * FVector3::Up;
}

Maths::FVector3 Maths::FTransform::GetWorldRight() const
{
	return m_worldRotation * FVector3::Right;
}

Maths::FVector3 Maths::FTransform::GetLocalForward() const
{
	return m_localRotation * FVector3::Forward;
}

Maths::FVector3 Maths::FTransform::GetLocalUp() const
{
	return m_localRotation * FVector3::Up;
}

Maths::FVector3 Maths::FTransform::GetLocalRight() const
{
	return m_localRotation * FVector3::Right;
}

void Maths::FTransform::DecomposeWorldMatrix(const FMatrix4& p_matrix, FVector3& p_position,
	FQuaternion& p_rotation, FVector3& p_scale)
{
	p_position.x = p_matrix(0, 3);
	p_position.y = p_matrix(1, 3);
	p_position.z = p_matrix(2, 3);

	FVector3 columns[3] =
	{
		{ p_matrix(0, 0), p_matrix(1, 0), p_matrix(2, 0)},
		{ p_matrix(0, 1), p_matrix(1, 1), p_matrix(2, 1)},
		{ p_matrix(0, 2), p_matrix(1, 2), p_matrix(2, 2)},
	};

	p_scale.x = FVector3::Length(columns[0]);
	p_scale.y = FVector3::Length(columns[1]);
	p_scale.z = FVector3::Length(columns[2]);

	if (p_scale.x)
	{
		columns[0] /= p_scale.x;
	}
	if (p_scale.y)
	{
		columns[1] /= p_scale.y;
	}
	if (p_scale.z)
	{
		columns[2] /= p_scale.z;
	}

	FMatrix3 rotationMatrix
	(
		columns[0].x, columns[1].x, columns[2].x,
		columns[0].y, columns[1].y, columns[2].y,
		columns[0].z, columns[1].z, columns[2].z
	);

	p_rotation = FQuaternion(rotationMatrix);
}

void Maths::FTransform::PreDecomposeWorldMatrix()
{
	DecomposeWorldMatrix(m_worldMatrix, m_worldPosition, m_worldRotation, m_worldScale);
}
void Maths::FTransform::PreDecomposeLocalMatrix()
{
	m_localPosition.x = m_localMatrix(0, 3);
	m_localPosition.y = m_localMatrix(1, 3);
	m_localPosition.z = m_localMatrix(2, 3);

	FVector3 columns[3] =
	{
		{ m_localMatrix(0, 0), m_localMatrix(1, 0), m_localMatrix(2, 0)},
		{ m_localMatrix(0, 1), m_localMatrix(1, 1), m_localMatrix(2, 1)},
		{ m_localMatrix(0, 2), m_localMatrix(1, 2), m_localMatrix(2, 2)},
	};

	m_localScale.x = FVector3::Length(columns[0]);
	m_localScale.y = FVector3::Length(columns[1]);
	m_localScale.z = FVector3::Length(columns[2]);

	if (m_localScale.x)
	{
		columns[0] /= m_localScale.x;
	}
	if (m_localScale.y)
	{
		columns[1] /= m_localScale.y;
	}
	if (m_localScale.z)
	{
		columns[2] /= m_localScale.z;
	}

	FMatrix3 rotationMatrix
	(
		columns[0].x, columns[1].x, columns[2].x,
		columns[0].y, columns[1].y, columns[2].y,
		columns[0].z, columns[1].z, columns[2].z
	);

	m_localRotation = FQuaternion(rotationMatrix);
}