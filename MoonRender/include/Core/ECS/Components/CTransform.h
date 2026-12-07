#pragma once
#include "Core/ECS/Managers/TransformManager.h"
#include "Rendering/Entities/ITransform.h"
#include <Maths/FTransform.h>
#include <Maths/FVector3.h>
#include <Maths/FQuaternion.h>
#include <vector>
namespace Core::ECS { class Actor; }
namespace Core::ECS::Components
{
	/* The transform component.
	 *
	 * Two modes:
	 *  - attached (the actor is in a Scene): the data lives in the scene's TransformManager,
	 *    in the SoA columns, and this object is only the handle (manager + instance);
	 *  - detached (the actor was built but not added to a scene yet): the data lives in
	 *    m_transform, and Attach() seeds the manager row from it. Detach() copies the pose back.
	 *
	 * It also implements Rendering::Entities::ITransform, so cameras/lights hold a pointer to
	 * this component instead of a Maths::FTransform&. */
	class CTransform : public ::Rendering::Entities::ITransform
	{
	public:
		CTransform(struct Maths::FVector3 p_localPosition = Maths::FVector3(0.0f, 0.0f, 0.0f), Maths::FQuaternion p_localRotation = Maths::FQuaternion::Identity, struct Maths::FVector3 p_localScale = Maths::FVector3(1.0f, 1.0f, 1.0f));
		~CTransform();

		/* ECS plumbing: the actor calls these when it enters / leaves a scene. */
		void Attach(Core::ECS::TransformManager& p_manager, utils::Entity p_entity);
		void Detach();
		bool IsAttached() const;

		void SetParent(CTransform& p_parent);
		bool RemoveParent();
		bool HasParent() const;
		/** The parent entity, or an entity that is not alive when the row has none. The hierarchy
		 * is the TransformManager linked list (stage C of docs/FeatureRebuild.md: the actor does
		 * not keep a second copy of it any more). */
		utils::Entity GetParentEntity() const;
		/// The children entities, in the order the manager keeps them.
		std::vector<utils::Entity> GetChildEntities() const;
		void SetMatrix(float data[4][4]);
		void SetMatrix(float data[16]);
		void SetLocalPosition(const Maths::FVector3& p_newPosition) override;
		void SetLocalRotation(const Maths::FQuaternion& p_newRotation) override;
		void SetLocalScale(const Maths::FVector3& p_newScale);
		void SetWorldPosition(const Maths::FVector3& p_newPosition) override;
		void SetWorldRotation(const Maths::FQuaternion& p_newRotation) override;
		void SetWorldScale(const Maths::FVector3& p_newScale);
		void TranslateLocal(const struct Maths::FVector3& p_translation);
		void RotateLocal(const Maths::FQuaternion& p_rotation);
		void ScaleLocal(const struct Maths::FVector3& p_scale);
		const Maths::FVector3& GetLocalPosition() const;
		const Maths::FQuaternion& GetLocalRotation() const;
		const Maths::FVector3& GetLocalScale() const;
		const Maths::FVector3& GetWorldPosition() const override;
		const Maths::FQuaternion& GetWorldRotation() const override;
		const Maths::FVector3& GetWorldScale() const;
		const Maths::FMatrix4& GetLocalMatrix() const;
		const Maths::FMatrix4& GetWorldMatrix() const;
		Maths::FVector3 GetWorldForward() const override;
		Maths::FVector3 GetWorldUp() const override;
		Maths::FVector3 GetWorldRight() const override;
		Maths::FVector3 GetLocalForward() const;
		Maths::FVector3 GetLocalUp() const;
		Maths::FVector3 GetLocalRight() const;
	private:
		void SetLocalMatrix(const Maths::FMatrix4& p_matrix);

		Core::ECS::TransformManager* m_manager = nullptr;
		Core::ECS::TransformManager::Instance m_instance = 0;
		/* Only used while detached; when attached the manager's row is the truth. */
		Maths::FTransform m_transform;
	};
}
