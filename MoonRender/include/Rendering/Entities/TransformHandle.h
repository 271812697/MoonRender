#pragma once

#include "Rendering/Entities/ITransform.h"

#include <Maths/FTransform.h>
#include <Tools/Utils/OptRef.h>

#include <utility>

namespace Rendering::Entities
{
	/**
	* A transform owned by the rendering entity itself.
	*
	* Used when no ECS transform is supplied: default cameras (editor navigation, skybox passes)
	* and lights that were not created from an actor. Historically those owned a
	* `Maths::FTransform` inside a ReferenceOrValue; this is the same fallback behind ITransform.
	*/
	class OwnedTransform final : public ITransform
	{
	public:
		OwnedTransform() = default;
		explicit OwnedTransform(Maths::FTransform const& p_transform) : m_transform(p_transform) {}
		explicit OwnedTransform(Maths::FTransform&& p_transform) : m_transform(std::move(p_transform)) {}

		Maths::FVector3 const& GetWorldPosition() const override { return m_transform.GetWorldPosition(); }
		Maths::FQuaternion const& GetWorldRotation() const override { return m_transform.GetWorldRotation(); }
		Maths::FVector3 GetWorldForward() const override { return m_transform.GetWorldForward(); }
		Maths::FVector3 GetWorldUp() const override { return m_transform.GetWorldUp(); }
		Maths::FVector3 GetWorldRight() const override { return m_transform.GetWorldRight(); }

		void SetWorldPosition(Maths::FVector3 const& p_position) override { m_transform.SetWorldPosition(p_position); }
		void SetWorldRotation(Maths::FQuaternion const& p_rotation) override { m_transform.SetWorldRotation(p_rotation); }
		void SetLocalPosition(Maths::FVector3 const& p_position) override { m_transform.SetLocalPosition(p_position); }
		void SetLocalRotation(Maths::FQuaternion const& p_rotation) override { m_transform.SetLocalRotation(p_rotation); }

	private:
		Maths::FTransform m_transform;
	};

	/**
	* Either a view on an external transform (the ECS component) or an owned fallback.
	*
	* `Rendering::Entities::Entity::transform` used to be a ReferenceOrValue<Maths::FTransform>.
	* A ReferenceOrValue is a std::variant<T, T*>, so it cannot hold an abstract type; this is the
	* small equivalent that can. It keeps the `transform->...` / `transform.Get()...` call syntax
	* the rendering code already uses.
	*/
	class TransformHandle
	{
	public:
		TransformHandle() = default;

		TransformHandle(ITransform& p_transform) noexcept : m_ref(&p_transform) {}
		TransformHandle(ITransform* p_transform) noexcept : m_ref(p_transform) {}
		TransformHandle(Tools::Utils::OptRef<ITransform> p_transform) noexcept
			: m_ref(p_transform.has_value() ? &p_transform.value() : nullptr) {}

		ITransform* operator->() noexcept { return &Get(); }
		ITransform const* operator->() const noexcept { return &Get(); }

		ITransform& Get() noexcept { return m_ref ? *m_ref : static_cast<ITransform&>(m_owned); }
		ITransform const& Get() const noexcept { return m_ref ? *m_ref : static_cast<ITransform const&>(m_owned); }

		/// True when this handle refers to an ECS transform rather than the owned fallback.
		bool IsExternal() const noexcept { return m_ref != nullptr; }

	private:
		ITransform* m_ref = nullptr;
		OwnedTransform m_owned;
	};
}
