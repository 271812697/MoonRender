#pragma once
#include <Rendering/Geometry/Vertex.h>
#include <Rendering/Resources/Model.h>
#include "Core/ECS/Components/AComponent.h"
#include "Core/ECS/Managers/RenderableManager.h"

namespace Core::ECS { class Actor; }

namespace Core::ECS::Components
{
	/* Model renderer component.
	 *
	 * Like CTransform, this object is only a handle once the actor is in a scene: the data
	 * (model pointer, custom bounds, frustum behaviour) lives in the scene's RenderableManager
	 * SoA columns. While the actor is outside a scene the same values are staged in the members
	 * below, and Attach()/Detach() move them in and out. */
	class CModelRenderer : public AComponent
	{
	public:
		using EFrustumBehaviour = Core::ECS::RenderableManager::EFrustumBehaviour;

		CModelRenderer(ECS::Actor& p_owner);
		~CModelRenderer() override;

		void OnAttachToScene(Core::SceneSystem::Scene& p_scene) override;
		void OnDetachFromScene() override;

		std::string GetName() override;
		void SetModel(::Rendering::Resources::Model* p_model);
		::Rendering::Resources::Model* GetModel() const;
		void SetFrustumBehaviour(EFrustumBehaviour p_boundingMode);
		EFrustumBehaviour GetFrustumBehaviour() const;
		const ::Rendering::Geometry::BoundingSphere& GetCustomBoundingSphere() const;
		const ::Rendering::Geometry::bbox GetBoundingBox() const;

		void SetCustomBoundingSphere(const ::Rendering::Geometry::BoundingSphere& p_boundingSphere);
		virtual void OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node) override;
		virtual void OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node) override;

	private:
		void Attach(Core::ECS::RenderableManager& p_manager, utils::Entity p_entity);
		void Detach();

		Core::ECS::RenderableManager* m_manager = nullptr;
		Core::ECS::RenderableManager::Instance m_instance = 0;

		/* Only used while detached: when attached, the manager's row is the truth. */
		::Rendering::Resources::Model* m_model = nullptr;
		::Rendering::Geometry::BoundingSphere m_customBoundingSphere = { {}, 1.0f };
		EFrustumBehaviour m_frustumBehaviour = EFrustumBehaviour::MESH_BOUNDS;
	};
}
