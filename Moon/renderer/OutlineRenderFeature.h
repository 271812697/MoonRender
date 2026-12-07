#pragma once
#include <Rendering/Data/PipelineState.h>
#include <Rendering/Entities/Camera.h>
#include <Rendering/Features/DebugShapeRenderFeature.h>
#include <Rendering/Core/CompositeRenderer.h>
#include <Core/Resources/MaterialAsset.h>

#include <Ecs/Entity.h>
#include <Ecs/MaterialManager.h>

namespace Core::SceneSystem
{
	class Scene;
}

namespace Editor::Rendering
{
	/**
	* Draws the outline of an entity - and of everything under it in the transform hierarchy.
	*
	* It works off the scene's rows, like the other editor passes: the model comes from the
	* renderable column, the materials from the material manager, the pose from the transform
	* column and "is this switched off" from the info manager. No editor object is involved.
	*/
	class OutlineRenderFeature : public ::Rendering::Features::ARenderFeature
	{
	public:
		/**
		* Constructor
		* @param p_renderer
		* @param p_executionPolicy
		*/
		OutlineRenderFeature(
			::Rendering::Core::CompositeRenderer& p_renderer,
			::Rendering::Features::EFeatureExecutionPolicy p_executionPolicy
		);

		/**
		* Draw an outline around the given entity and its descendants
		* @param p_scene the scene the rows are read from
		* @param p_entity
		* @param p_color
		* @param p_thickness
		*/
		virtual void DrawOutline(::Core::SceneSystem::Scene& p_scene, ::Ecs::Entity p_entity, const Maths::FVector4& p_color, float p_thickness);

	private:
		void DrawStencilPass(::Core::SceneSystem::Scene& p_scene, ::Ecs::Entity p_entity);
		void DrawOutlinePass(::Core::SceneSystem::Scene& p_scene, ::Ecs::Entity p_entity, const Maths::FVector4& p_color, float p_thickness);

		void DrawEntityToStencil(::Rendering::Data::PipelineState p_pso, ::Core::SceneSystem::Scene& p_scene, ::Ecs::Entity p_entity);
		void DrawEntityOutline(::Rendering::Data::PipelineState p_pso, ::Core::SceneSystem::Scene& p_scene, ::Ecs::Entity p_entity, const Maths::FVector4& p_color);
		void DrawModelToStencil(::Rendering::Data::PipelineState p_pso, const Maths::FMatrix4& p_worldMatrix, ::Rendering::Resources::Model& p_model, Tools::Utils::OptRef<const ::Ecs::MaterialData::MaterialList> p_materials = std::nullopt);
		void DrawModelOutline(::Rendering::Data::PipelineState p_pso, const Maths::FMatrix4& p_worldMatrix, ::Rendering::Resources::Model& p_model, const Maths::FVector4& p_color, Tools::Utils::OptRef<const ::Ecs::MaterialData::MaterialList> p_materials = std::nullopt);

	private:
		::Core::Resources::MaterialAsset m_stencilFillMaterial;
		::Core::Resources::MaterialAsset m_outlineMaterial;
	};
}
