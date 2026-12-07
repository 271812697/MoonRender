#pragma once
#include <array>
#include <Core/ECS/Components/AComponent.h>
#include <Core/ECS/Managers/MaterialRendererManager.h>
#include <Core/Rendering/EVisibilityFlags.h>
#include <Rendering/Data/MaterialInstance.h>
#include <Rendering/Resources/Mesh.h>

namespace Core::ECS { class Actor; }

namespace Core::ECS::Components
{
	/**
	* A component that handle a material list, necessary for model rendering.
	*
	* Like the other converted components it is a handle once the actor is in a scene: the
	* MaterialRendererData it works on lives in the scene's MaterialRendererManager. While
	* detached it works on the staging member below.
	*/
	class CMaterialRenderer : public AComponent
	{
	public:
		/** What a drawable draws with: an instance, not the material definition. A definition is
		 * shared (one per shader), an instance carries the per-actor parameter overrides. */
		using MaterialList = ::Core::ECS::MaterialRendererData::MaterialList;

		CMaterialRenderer(ECS::Actor& p_owner);
		~CMaterialRenderer() override;

		void OnAttachToScene(Core::SceneSystem::Scene& p_scene) override;
		void OnDetachFromScene() override;

		/**
		* Returns the name of the component
		*/
		std::string GetName() override;

		/**
		* Fill the material renderer with the given material
		* @param p_material
		*/
		void FillWithMaterial(::Rendering::Data::MaterialInstance& p_material);

		/**
		* Defines the material to use for the given index
		* @param p_index
		* @param p_material
		*/
		void SetMaterialAtIndex(uint8_t p_index, ::Rendering::Data::MaterialInstance& p_material);

		/** Takes an instance the component owns and draws with at p_index. */
		void SetMaterialInstanceAtIndex(uint8_t p_index, std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance);

		/** Gives the same instance to every slot the renderer has. */
		void FillWithMaterialInstance(std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance);

		/**
		* Returns the material to use at index
		* @param p_index
		*/
		::Rendering::Data::MaterialInstance* GetMaterialAtIndex(uint8_t p_index);

		/**
		* Remove the material at index
		* @param p_index
		*/
		void RemoveMaterialAtIndex(uint8_t p_index);

		/**
		* Remove the material by instance
		* @param p_instance
		*/
		void RemoveMaterialByInstance(::Rendering::Data::MaterialInstance& p_instance);

		/**
		* Remove every materials
		*/
		void RemoveAllMaterials();

		/**
		* Update the material list by fetching model information
		*/
		void UpdateMaterialList();

		/**
		* Defines an element of the user matrix
		*/
		void SetUserMatrixElement(uint32_t p_row, uint32_t p_column, float p_value);

		/**
		* Returns an element of the user matrix
		*/
		float GetUserMatrixElement(uint32_t p_row, uint32_t p_column) const;

		/**
		* Returns the user matrix
		*/
		const Maths::FMatrix4& GetUserMatrix() const;

		/**
		* Returns the materials
		*/
		const MaterialList& GetMaterials() const;

		/**
		* Sets visibility flags
		*/
		void SetVisibilityFlags(Core::Rendering::EVisibilityFlags p_flags);

		/**
		* Returns the visibility flags
		*/
		Core::Rendering::EVisibilityFlags GetVisibilityFlags() const;

		/**
		* Return true if the component has the given visibility flags
		*/
		bool HasVisibilityFlags(Core::Rendering::EVisibilityFlags p_flags) const;

		virtual void OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node) override;

		virtual void OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_node) override;

	private:
		void Attach(::Core::ECS::MaterialRendererManager& p_manager, utils::Entity p_entity);
		void Detach();

		::Core::ECS::MaterialRendererData& D() { return m_manager ? m_manager->Get(m_instance) : m_data; }
		::Core::ECS::MaterialRendererData const& D() const { return m_manager ? m_manager->Get(m_instance) : m_data; }

		::Core::ECS::MaterialRendererManager* m_manager = nullptr;
		::Core::ECS::MaterialRendererManager::Instance m_instance = 0;
		/* Only used while detached: when attached, the manager owns the data. */
		::Core::ECS::MaterialRendererData m_data;
	};
}
