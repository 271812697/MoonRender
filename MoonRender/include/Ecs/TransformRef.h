#pragma once

// A non-owning view of an entity's transform row, in the shape the rendering side wants
// (Rendering::Entities::ITransform).
//
// The camera and light payloads in the rendering library read their pose through ITransform.
// In the new ECS the pose lives in a StructureOfArrays column, so this adapter connects the two:
// the payloads keep asking for a world position/rotation, and every access resolves the entity
// to its row and reads the column.
//
// It holds the *entity*, not the instance: rows move when another row is destroyed
// (swap-with-last), so an instance cached here would go stale. Resolving is one hash lookup,
// and a camera/light reads a handful of values per frame.

#include <Ecs/Entity.h>
#include <Ecs/TransformManager.h>

#include <Rendering/Entities/ITransform.h>

#include <Maths/FQuaternion.h>
#include <Maths/FVector3.h>

namespace Ecs
{
	class TransformRef final : public ::Rendering::Entities::ITransform
	{
	public:
		TransformRef(TransformManager& p_manager, Entity p_entity) noexcept
			: m_manager(&p_manager), m_entity(p_entity)
		{
		}

		void Rebind(Entity p_entity) noexcept { m_entity = p_entity; }

		Entity GetEntity() const noexcept { return m_entity; }

		Maths::FVector3 const& GetWorldPosition() const override
		{
			TransformManager::Instance const i = Instance();
			return i ? m_manager->GetWorldPosition(i) : m_fallbackPosition;
		}

		Maths::FQuaternion const& GetWorldRotation() const override
		{
			TransformManager::Instance const i = Instance();
			return i ? m_manager->GetWorldRotation(i) : m_fallbackRotation;
		}

		Maths::FVector3 GetWorldForward() const override
		{
			TransformManager::Instance const i = Instance();
			return i ? m_manager->GetWorldForward(i) : m_fallbackRotation * Maths::FVector3{ 0.0f, 0.0f, -1.0f };
		}

		Maths::FVector3 GetWorldUp() const override
		{
			TransformManager::Instance const i = Instance();
			return i ? m_manager->GetWorldUp(i) : m_fallbackRotation * Maths::FVector3{ 0.0f, 1.0f, 0.0f };
		}

		Maths::FVector3 GetWorldRight() const override
		{
			TransformManager::Instance const i = Instance();
			return i ? m_manager->GetWorldRight(i) : m_fallbackRotation * Maths::FVector3{ 1.0f, 0.0f, 0.0f };
		}

		void SetWorldPosition(Maths::FVector3 const& p_position) override
		{
			TransformManager::Instance const i = Instance();
			if (i) m_manager->SetWorldPosition(i, p_position);
		}

		void SetWorldRotation(Maths::FQuaternion const& p_rotation) override
		{
			TransformManager::Instance const i = Instance();
			if (i) m_manager->SetWorldRotation(i, p_rotation);
		}

		void SetLocalPosition(Maths::FVector3 const& p_position) override
		{
			TransformManager::Instance const i = Instance();
			if (i) m_manager->SetLocalPosition(i, p_position);
		}

		void SetLocalRotation(Maths::FQuaternion const& p_rotation) override
		{
			TransformManager::Instance const i = Instance();
			if (i) m_manager->SetLocalRotation(i, p_rotation);
		}

	private:
		TransformManager::Instance Instance() const noexcept { return m_manager->GetInstance(m_entity); }

		TransformManager* m_manager;
		Entity m_entity;
		/// Valid references have to be handed out even when the row is gone (the payload may ask
		/// while its entity is being torn down).
		mutable Maths::FVector3 m_fallbackPosition{};
		mutable Maths::FQuaternion m_fallbackRotation;
	};
}
